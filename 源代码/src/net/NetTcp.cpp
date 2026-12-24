// ===========================================================================
// net/NetTcp.cpp —— 中继服务器版传输（TCP + 长度前缀）
//
// 这一层只解决「怎么把字节送到对面」：连服务器、建/进房间、收发带长度前缀的帧。
// 报文内容仍然是 NetProtocol.h 里那几套结构，锁步、快照、重赛协商全都不变。
// ===========================================================================
#include "NetTcp.h"

#include <cstring>
#include <cstdio>
#include <cstdlib>

// ---- 与服务器约定的帧类型（见 服务器/relay_server.py 顶部注释）----
static const uint8_t C_CREATE = 1;      // 客户端 → 服务器：建房间
static const uint8_t C_JOIN   = 2;      // 客户端 → 服务器：按房间号进
static const uint8_t C_DATA   = 3;      // 双向：转给对面的报文
static const uint8_t C_LEAVE  = 4;      // 客户端 → 服务器：我走了

static const uint8_t S_CREATED     = 11; // 带 6 字节房间号
static const uint8_t S_JOINED      = 12; // 带 1 字节座位号（0..3）
static const uint8_t S_FULL        = 13;
static const uint8_t S_NOROOM      = 14;
static const uint8_t S_PEER_JOINED = 15; // 带 1 字节座位号
static const uint8_t S_PEER_LEFT   = 16; // 带 1 字节座位号
static const uint8_t S_ERROR       = 17; // 带一句 utf-8 说明
static const uint8_t S_PONG        = 18; // 保活应答：原样带回 PING 的时间戳
static const uint8_t S_ROOM_CLOSED = 19; // 房主把房间关了
static const uint8_t S_ROOM_INFO   = 20; // [BO][人数][座位号...]，刚进房时的一份成员快照

// 心跳探针：DATA 负载以这 4 个字节开头就是心跳，中继不转发、只回 PONG
static const char PING_MAGIC[4] = { 'P', 'I', 'N', 'G' };

bool NetTcp::wsaReady = false;

bool NetTcp::wsaInit()
{
	if (wsaReady) return true;
	WSADATA d;
	if (WSAStartup(MAKEWORD(2, 2), &d) != 0) return false;
	wsaReady = true;
	return true;
}

NetTcp::NetTcp()
	: sock(INVALID_SOCKET), stage(ST_IDLE), status(0), mySlot(-1), boSet(2), isHost(false),
	  errKind(0), beginFlag(false), beginSent(false), helloClock(0.0), keepClock(0.0), connectStartMs(0.0),
	  lastRecvMs(0), rtt(-1), trouble(false), pingStamp(0), hashTick(0), hashValue(0),
	  snapNew(false), roomNew(false), matchAuthoritySlot(0), matchOpponentSlot(-1), matchId(0), hallBackFlag(false),
	  rematchCount(0)
{
	code[0] = '\0';
	errText[0] = '\0';
	memset(&srvAddr, 0, sizeof(srvAddr));
	memset(hallBuf, 0, sizeof(hallBuf));
	for (int i = 0; i < NET_MAX_MEMBERS; i++) hallHas[i] = false;
	memset(rematchRx, 0, sizeof(rematchRx));
	for (int i = 0; i < NET_MAX_MEMBERS; i++) present[i] = false;
}

NetTcp::~NetTcp()
{
	close();
	if (sock != INVALID_SOCKET) {
		closesocket(sock);
		sock = INVALID_SOCKET;
	}
}

// ---------------------------------------------------------------------------
// 解析 "主机:端口"（端口可以省略，默认 NET_RELAY_PORT）
// 参数：serverAddr —— const char*，例如 "127.0.0.1" / "2.tcp.ap.ngrok.io:12345"
// 返回：bool，true = 解析成功
// ---------------------------------------------------------------------------
bool NetTcp::resolveAddr(const char* serverAddr)
{
	if (serverAddr == NULL || serverAddr[0] == '\0') return false;

	char host[192];
	uint16_t port = NET_RELAY_PORT;
	const char* colon = strrchr(serverAddr, ':');
	if (colon != NULL) {
		size_t hl = (size_t)(colon - serverAddr);
		if (hl >= sizeof(host)) return false;
		memcpy(host, serverAddr, hl);
		host[hl] = '\0';
		int p = atoi(colon + 1);
		if (p > 0 && p < 65536) port = (uint16_t)p;
	}
	else {
		strncpy_s(host, sizeof(host), serverAddr, _TRUNCATE);
	}

	// getaddrinfo：ngrok 给的是域名，必须做 DNS 解析（UDP 版只需要点分十进制）
	addrinfo hints;
	memset(&hints, 0, sizeof(hints));
	hints.ai_family = AF_INET;
	hints.ai_socktype = SOCK_STREAM;

	addrinfo* res = NULL;
	if (getaddrinfo(host, NULL, &hints, &res) != 0 || res == NULL) return false;

	memset(&srvAddr, 0, sizeof(srvAddr));
	srvAddr.sin_family = AF_INET;
	srvAddr.sin_addr = ((sockaddr_in*)res->ai_addr)->sin_addr;
	srvAddr.sin_port = htons(port);
	freeaddrinfo(res);
	return true;
}

// ---------------------------------------------------------------------------
// 起一个连接（非阻塞：菜单不会被 DNS/握手卡住）
// 参数：serverAddr —— const char*，服务器地址
//       asHost     —— bool，true = 建房间，false = 按房间号进
//       joinCode   —— const char*，asHost 为 false 时用，6 位房间号
// 返回：bool，true = 已经进入连接流程
// ---------------------------------------------------------------------------
bool NetTcp::begin(const char* serverAddr, bool asHost, const char* joinCode)
{
	close();
	errKind = 0;                       // 每次新连接先把上一次的错误分类清掉
	if (!wsaInit()) { fail("Winsock 初始化失败"); return false; }
	if (!resolveAddr(serverAddr)) { fail("服务器地址解析失败"); return false; }

	sock = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
	if (sock == INVALID_SOCKET) { fail("建 TCP socket 失败"); return false; }

	// 关掉 Nagle：我们这个游戏一个 tick 一个小包，攒包只会加延迟
	BOOL nodelay = TRUE;
	setsockopt(sock, IPPROTO_TCP, TCP_NODELAY, (const char*)&nodelay, sizeof(nodelay));

	u_long nb = 1;
	ioctlsocket(sock, FIONBIO, &nb);

	int r = connect(sock, (sockaddr*)&srvAddr, sizeof(srvAddr));
	int err = WSAGetLastError();
	if (r != 0 && err != WSAEWOULDBLOCK) {
		fail("连接服务器失败");
		return false;
	}

	isHost = asHost;
	mySlot = asHost ? 0 : -1;			// 房主固定 0 号位；客机等服务器 S_JOINED 再告诉它坐几号
	for (int i = 0; i < NET_MAX_MEMBERS; i++) present[i] = false;
	if (asHost) present[0] = true;
	rtt = -1;
	trouble = false;
	stage = ST_CONNECTING;
	status = 1;
	connectStartMs = (double)GetTickCount64();
	lastRecvMs = GetTickCount64();
	helloClock = 0.0;
	keepClock = 0.0;

	if (!asHost && joinCode != NULL) {
		strncpy_s(code, sizeof(code), joinCode, 6);
		code[6] = '\0';
	}
	return true;
}

bool NetTcp::startRelayHost(const char* serverAddr, int bo)
{
	if (bo < 1) bo = 1;
	if (bo > 3) bo = 3;
	boSet = bo;
	return begin(serverAddr, true, NULL);
}

bool NetTcp::startRelayJoin(const char* serverAddr, const char* joinCode)
{
	if (joinCode == NULL || strlen(joinCode) != 6) { fail("房间号要 6 位"); return false; }
	return begin(serverAddr, false, joinCode);
}

// 参数：why —— const char*，一句人话的原因
void NetTcp::fail(const char* why)
{
	stage = ST_ERROR;
	status = 3;
	sprintf_s(errText, sizeof(errText), "%s", why);
	// 控制台也打一行：菜单上只显示笼统的一句，具体原因得能在日志里查到
	printf("[联机] 服务器连接失败：%s\n", why);
	fflush(stdout);
	if (sock != INVALID_SOCKET) {
		closesocket(sock);
		sock = INVALID_SOCKET;
	}
}

// ---------------------------------------------------------------------------
// 发一帧：[4 字节长度][1 字节类型][负载]
// 参数：type —— uint8_t，帧类型
//       payload —— const void*，负载首地址（可以为 NULL）
//       len —— int，负载字节数
// ---------------------------------------------------------------------------
void NetTcp::sendFrame(uint8_t type, const void* payload, int len)
{
	if (sock == INVALID_SOCKET) return;
	if (len < 0) len = 0;
	if (len > 60000) return;

	char buf[60016];
	uint32_t total = (uint32_t)(1 + len);
	memcpy(buf, &total, 4);
	buf[4] = (char)type;
	if (len > 0 && payload != NULL) memcpy(buf + 5, payload, (size_t)len);

	int want = 5 + len;
	int sent = 0;
	// 非阻塞 socket：send 可能只吃下一部分，剩下的留到下次 update 再发（TCP 流没丢过）
	while (sent < want) {
		int n = send(sock, buf + sent, want - sent, 0);
		if (n <= 0) {
			int e = WSAGetLastError();
			if (e == WSAEWOULDBLOCK) break;
			fail("发送失败，连接已断");
			return;
		}
		sent += n;
	}
}

// 包一层 DATA 头，交给服务器转发
void NetTcp::sendPacket(const void* data, int len)
{
	if (status != 2) return;
	sendFrame(C_DATA, data, len);
}

// ---------------------------------------------------------------------------
// 每帧：推进连接状态 → 收帧 → 连上后把最近的输入带出去
// ---------------------------------------------------------------------------
void NetTcp::update()
{
	if (stage == ST_IDLE || stage == ST_ERROR) return;

	double now = (double)GetTickCount64();

	// ---- 1. TCP 握手中：等可写 ----
	if (stage == ST_CONNECTING) {
		fd_set wf, ef;
		FD_ZERO(&wf); FD_ZERO(&ef);
		FD_SET(sock, &wf);
		FD_SET(sock, &ef);
		timeval tv = { 0, 0 };
		int r = select(0, NULL, &wf, &ef, &tv);
		if (r > 0 && FD_ISSET(sock, &wf)) {
			int soErr = 0;
			int sl = sizeof(soErr);
			getsockopt(sock, SOL_SOCKET, SO_ERROR, (char*)&soErr, &sl);
			if (soErr != 0) { fail("连不上服务器（端口不通或被拦）"); return; }
			stage = ST_HANDSHAKE;
			helloClock = 0.0;                 // 立刻发 CREATE / JOIN
		}
		else if (now - connectStartMs > 8000.0) {
			fail("连接服务器超时");
			return;
		}

		// 还没握完就返回：这时 recv 会报 ENOTCONN，别急着当断线
		if (stage == ST_CONNECTING) return;
	}

	recvAll();
	if (stage == ST_ERROR) return;

	// ---- 2. 握手帧：粗发一份，服务器没回就 0.5 秒重发 ----
	if (stage == ST_HANDSHAKE && now - helloClock > 500.0) {
		helloClock = now;
		if (isHost) {
			uint8_t b = (uint8_t)boSet;
			sendFrame(C_CREATE, &b, 1);			// 建房时把赛制一起报给中继（它只记录、不影响玩法）
		}
		else sendFrame(C_JOIN, code, 6);
	}

	// 握手阶段也别无限等：服务器或隧道根本没接上时，转圈转一辈子最难受
	if (stage == ST_HANDSHAKE && now - connectStartMs > 20000.0) {
		fail("服务器没响应（地址打错、隧道没开或中继没起）");
		return;
	}

	// ---- 3. 连上了：把最近的输入带出去 ----
	if (stage == ST_READY) sendInputs();

	// ---- 3.5 保活 + 测速：每秒发一个带时间戳的 PING，中继原样回 PONG ----
	// 房主建房后要干等别人敲房间号，这段时间中继不推任何东西，
	// 不发心跳就会被下面第 4 步当成「失去联系」。
	// 顺带用 PONG 带回的时间戳算 RTT，右上角信号格就是拿它画的。
	if ((stage == ST_WAITING || stage == ST_READY) && now - keepClock > (double)NET_TCP_KEEP_MS) {
		keepClock = now;
		char probe[8];
		memcpy(probe, PING_MAGIC, 4);
		uint32_t ms = (uint32_t)GetTickCount64();
		memcpy(probe + 4, &ms, 4);
		pingStamp = (unsigned long long)ms;
		sendFrame(C_DATA, probe, 8);
	}

	// ---- 4. 心跳：太久没有任何字节，当断线 ----
	if (stage == ST_WAITING) {
		// 等对面进房间：给足时间，90 秒还没人进来才算真的出事
		if (now - (double)lastRecvMs > (double)NET_TCP_WAIT_MS) {
			fail("等了 90 秒没人进房间（中继可能断了，或房间号没发出去）");
		}
	}
	else if (stage == ST_READY) {
		if (now - (double)lastRecvMs > (double)NET_TCP_TIMEOUT_MS) {
			fail("与服务器/对方失去联系");
		}
	}
}

// ---------------------------------------------------------------------------
// 把收到的字节按「长度前缀」切成帧，逐帧处理
// ---------------------------------------------------------------------------
void NetTcp::recvAll()
{
	if (sock == INVALID_SOCKET) return;

	char buf[4096];
	while (true) {
		int n = recv(sock, buf, (int)sizeof(buf), 0);
		if (n == 0) { fail("服务器断开了连接"); return; }
		if (n < 0) {
			int e = WSAGetLastError();
			// EWOULDBLOCK：暂时没数据，正常
			// ENOTCONN：非阻塞 connect 还没握手完就被调用到这里（跨公网 RTT 高时必然发生），
			//           不是错误，等 select 报可写就行。以前漏了这一条，导致「本地能连、异地连不上」
			if (e == WSAEWOULDBLOCK || e == WSAENOTCONN) break;
			fail("接收失败，连接已断");
			return;
		}
		lastRecvMs = GetTickCount64();
		rxBuf.insert(rxBuf.end(), buf, buf + n);
	}

	// 从缓冲里切出完整帧
	size_t off = 0;
	while (rxBuf.size() - off >= 5) {
		uint32_t total = 0;
		memcpy(&total, &rxBuf[off], 4);
		if (total == 0 || total > 60000) { fail("帧长度异常"); return; }
		if (rxBuf.size() - off < 4 + total) break;      // 还没收全

		uint8_t type = (uint8_t)rxBuf[off + 4];
		const char* payload = &rxBuf[off + 5];
		int plen = (int)total - 1;

		switch (type) {
		case S_CREATED:
			if (plen >= 6) {
				memcpy(code, payload, 6);
				code[6] = '\0';
				if (stage == ST_HANDSHAKE) { stage = ST_WAITING; status = 1; }
				printf("[联机] 房间已建好，房间号 %s\n", code);
				fflush(stdout);
			}
			break;
		case S_JOINED:
			if (plen >= 1) {
				mySlot = (int)(uint8_t)payload[0];
				if (mySlot >= 0 && mySlot < NET_MAX_MEMBERS) present[mySlot] = true;
			}
			if (stage == ST_HANDSHAKE) {
				stage = ST_READY;
				status = 2;
				lastRecvMs = GetTickCount64();
			}
			printf("[联机] 已进房，坐在 %d 号位\n", mySlot);
			fflush(stdout);
			break;
		case S_ROOM_INFO:
			// [1 字节 BO][1 字节人数][每人 1 字节座位号]
			if (plen >= 2) {
				int cnt = (int)(uint8_t)payload[1];
				if (cnt > NET_MAX_MEMBERS) cnt = NET_MAX_MEMBERS;
				for (int i = 0; i < cnt; i++) {
					if (2 + i >= plen) break;
					int s = (int)(uint8_t)payload[2 + i];
					if (s >= 0 && s < NET_MAX_MEMBERS) present[s] = true;
				}
			}
			break;
		case S_PEER_JOINED:
			if (plen >= 1) {
				int s = (int)(uint8_t)payload[0];
				if (s >= 0 && s < NET_MAX_MEMBERS) present[s] = true;
				if (stage == ST_WAITING) { stage = ST_READY; status = 2; }
				printf("[联机] %d 号位进来了\n", s);
				fflush(stdout);
			}
			break;
		case S_PONG:
			// 保活应答：带回我们发出去的时间戳，用它算一趟往返要多久
			if (plen >= 8) {
				uint32_t sent = 0;
				memcpy(&sent, payload + 4, 4);
				unsigned long long nowMs = GetTickCount64();
				if (nowMs >= (unsigned long long)sent) {
					int sample = (int)(nowMs - (unsigned long long)sent);
					if (sample >= 0 && sample < 10000)
						rtt = (rtt < 0) ? sample : (rtt * 3 + sample) / 4;	// 平滑，别让一格跳来跳去
				}
			}
			break;
		case S_FULL:
			errKind = 1;               // 房间类问题：菜单显示「房间号不存在或已满」，别让用户去查隧道
			fail("这个房间已经坐满了（最多 6 人）");
			return;
		case S_NOROOM:
			errKind = 1;
			fail("没有这个房间号（房主可能已经关了）");
			return;
		case S_PEER_LEFT:
			// 多人房里有人走是常态，房间还在，绝对不能像 1v1 那样直接断线
			if (plen >= 1) {
				int s = (int)(uint8_t)payload[0];
				if (s >= 0 && s < NET_MAX_MEMBERS) present[s] = false;
				printf("[联机] %d 号位离开了，房里还剩 %d 人\n", s, memberCount());
				fflush(stdout);
			}
			break;
		case S_ROOM_CLOSED:
			errKind = 1;
			fail("房主解散了房间");
			return;
		case S_ERROR:
			{
				char msg[120];
				int m = plen < (int)sizeof(msg) - 1 ? plen : (int)sizeof(msg) - 1;
				memcpy(msg, payload, (size_t)m);
				msg[m] = '\0';
				fail(msg);
				return;
			}
		case C_DATA:
			// 中继转发过来的报文，最前面 1 字节是「这条是谁发的」座位号
			if (plen >= 1) handlePacket(payload + 1, plen - 1, (int)(uint8_t)payload[0]);
			break;
		default:
			break;
		}
		off += 4 + total;
	}
	if (off > 0) rxBuf.erase(rxBuf.begin(), rxBuf.begin() + (long)off);
}

// ---------------------------------------------------------------------------
// 处理中继转发过来的游戏报文
// 参数：buf      —— const char*，报文首地址（已经跳过了发送者座位号那 1 字节）
//       n        —— int，字节数
//       fromSlot —— int，这条报文是谁发的（0..3），主机靠它分辨是哪个客机的按键
// ---------------------------------------------------------------------------
void NetTcp::handlePacket(const char* buf, int n, int fromSlot)
{
	if (n < (int)sizeof(NetPktHeader)) return;
	NetPktHeader* h = (NetPktHeader*)buf;
	if (h->magic != NET_MAGIC) return;
	lastRecvMs = GetTickCount64();

	if (fromSlot < 0 || fromSlot >= NET_MAX_MEMBERS) return;

	switch (h->type) {
	case NETPKT_INPUTS:
		if (matchAuthoritySlot < 0) break;				// 不在对局：别人的对局按键直接丢
		if (matchOpponentSlot >= 0 && fromSlot != matchOpponentSlot) break;
		if (n < (int)sizeof(NetInputPkt)) break;
		{
			NetInputPkt* p = (NetInputPkt*)buf;
			if (matchId != 0 && p->matchId != matchId) break;	// 上一场残留按键
			int cnt = p->count;
			if (cnt > NET_MAX_ENTRIES) cnt = NET_MAX_ENTRIES;
			for (int i = 0; i < cnt; i++) {
				if (fromSlot == mySlot) continue;			// 自己发的绕回来，不要
				inBuf[fromSlot][p->e[i].tick] = p->e[i];
			}
			// 防止长时间不在对局时缓冲越攒越多（只留最近 256 个 tick）
			if (inBuf[fromSlot].size() > 256) inBuf[fromSlot].erase(inBuf[fromSlot].begin());
		}
		break;
	case NETPKT_BEGIN:
		if (fromSlot == 0) beginFlag = true;				// 只有房主能喊开局
		break;
	case NETPKT_SNAP:
		if (matchAuthoritySlot < 0 || fromSlot != matchAuthoritySlot) break;
		if (n < (int)sizeof(NetSnapshotPkt)) break;
		if (matchId != 0 && ((NetSnapshotPkt*)buf)->matchId != matchId) break;	// 上一场残留快照
		snapBuf = *(NetSnapshotPkt*)buf;
		snapNew = true;
		break;
	case NETPKT_ROOM:
		if (fromSlot != 0) break;							// 成员表只认主机
		if (n < (int)sizeof(NetRoomPkt)) break;
		roomBuf = *(NetRoomPkt*)buf;
		roomNew = true;
		break;
	case NETPKT_HALL:
		if (fromSlot == mySlot) break;						// 自己发的不要
		if (fromSlot < 0 || fromSlot >= NET_MAX_MEMBERS) break;
		if (n < (int)sizeof(NetHallPkt)) break;
		hallBuf[fromSlot] = *(NetHallPkt*)buf;
		hallHas[fromSlot] = true;
		break;
	case NETPKT_HALL_BACK:
		if (fromSlot == mySlot) break;
		hallBackFlag = true;
		break;
	case NETPKT_BYE:
		// 有人退出：多人房里这是常态，等中继发 PEER_LEFT 就行，这里不断线
		break;
	case NETPKT_REMATCH:
		if (n < (int)sizeof(NetRematchPkt)) break;
		{
			uint8_t c = ((NetRematchPkt*)buf)->code;
			if (rematchCount < (int)(sizeof(rematchRx) / sizeof(rematchRx[0])))
				rematchRx[rematchCount++] = c;
		}
		break;
	default:
		break;
	}
}

// ---------------------------------------------------------------------------
// 把 outBuf 里最近几个 tick 的输入打包发出去（结构体和 UDP 版完全一致）
// ---------------------------------------------------------------------------
void NetTcp::sendInputs()
{
	if (status != 2) return;

	NetInputPkt p;
	memset(&p, 0, sizeof(p));
	p.h.magic = NET_MAGIC;
	p.h.type = NETPKT_INPUTS;
	p.h.side = (uint16_t)(mySlot < 0 ? 0 : mySlot);
	p.matchId = matchId;
	p.hashTick = hashTick;
	p.hashValue = hashValue;

	if (outBuf.empty()) return;

	p.baseTick = outBuf.rbegin()->first;
	int cnt = 0;
	for (std::map<uint32_t, NetEntry>::reverse_iterator it = outBuf.rbegin();
		 it != outBuf.rend() && cnt < NET_MAX_ENTRIES; ++it) {
		p.e[cnt] = it->second;
		cnt++;
	}
	p.count = (uint8_t)cnt;
	sendPacket(&p, (int)sizeof(p));
}

void NetTcp::submit(uint32_t tick, const NetInput& in, uint32_t hTick, uint32_t hValue)
{
	NetEntry e;
	e.tick = tick;
	e.in = in;
	e.hash = 0;
	outBuf[tick] = e;

	hashTick = hTick;
	hashValue = hValue;

	while (outBuf.size() > 32) outBuf.erase(outBuf.begin());
	sendInputs();                        // 立刻发一次，少一个 tick 的延迟
}

bool NetTcp::remoteInput(uint32_t tick, NetInput& out, uint32_t& hash)
{
	// 1v1 的旧接口：随便找一个「不是自己、且在座」的座位，取它的输入
	for (int s = 0; s < NET_MAX_MEMBERS; s++) {
		if (s == mySlot || !present[s]) continue;
		return remoteInputFrom(s, tick, out, hash);
	}
	hash = 0;
	return false;
}

// 参数：slot —— int，要取哪个座位（0..3）的输入
// 返回：bool，true = 这个 tick 的输入已经到齐
bool NetTcp::remoteInputFrom(int slot, uint32_t tick, NetInput& out, uint32_t& hash)
{
	if (slot < 0 || slot >= NET_MAX_MEMBERS) { hash = 0; return false; }
	std::map<uint32_t, NetEntry>::iterator it = inBuf[slot].find(tick);
	if (it == inBuf[slot].end()) {
		hash = 0;
		return false;
	}
	out = it->second.in;
	hash = it->second.hash;
	return true;
}

void NetTcp::sendBegin()
{
	if (status != 2) return;
	beginSent = true;
	NetPktHeader h;
	h.magic = NET_MAGIC;
	h.type = NETPKT_BEGIN;
	h.side = (uint16_t)(mySlot < 0 ? 0 : mySlot);
	sendPacket(&h, (int)sizeof(h));      // TCP 不丢包，发一份就够
}

bool NetTcp::polledBegin()
{
	bool b = beginFlag;
	beginFlag = false;
	return b;
}

void NetTcp::submitSnapshot(const NetSnapshotPkt& s)
{
	if (status != 2) return;
	NetSnapshotPkt p = s;
	p.h.magic = NET_MAGIC;
	p.h.type = NETPKT_SNAP;
	p.h.side = (uint16_t)(mySlot < 0 ? 0 : mySlot);
	sendPacket(&p, (int)sizeof(p));
}

bool NetTcp::pollSnapshot(NetSnapshotPkt& out)
{
	if (!snapNew) return false;
	out = snapBuf;
	snapNew = false;
	return true;
}

// 主机：把房间成员表广播给房里所有人（包括观战者）
// 参数：r —— const NetRoomPkt&，成员表
void NetTcp::submitRoom(const NetRoomPkt& r)
{
	if (status != 2) return;
	NetRoomPkt p = r;
	p.h.magic = NET_MAGIC;
	p.h.type = NETPKT_ROOM;
	p.h.side = 0;
	sendPacket(&p, (int)sizeof(p));
}

bool NetTcp::pollRoom(NetRoomPkt& out)
{
	if (!roomNew) return false;
	out = roomBuf;
	roomNew = false;
	return true;
}

// 远程大厅：把当前大厅状态包交给中继转发给同房间的其他人
// 参数：p —— const NetHallPkt&，已经填好字段的大厅包
void NetTcp::sendHall(const NetHallPkt& p)
{
	if (status != 2) return;
	NetHallPkt q = p;
	q.h.magic = NET_MAGIC;
	q.h.type = NETPKT_HALL;
	q.h.side = (uint16_t)(mySlot < 0 ? 0 : mySlot);
	sendPacket(&q, (int)sizeof(q));
}

bool NetTcp::pollHall(NetHallPkt& out, int& fromSlot)
{
	for (int s = 0; s < NET_MAX_MEMBERS; s++) {
		if (!hallHas[s]) continue;
		out = hallBuf[s];
		fromSlot = s;
		hallHas[s] = false;
		return true;
	}
	return false;
}

void NetTcp::setMatchPair(int authoritySlot, int opponentSlot)
{
	matchAuthoritySlot = authoritySlot;
	matchOpponentSlot = opponentSlot;
	if (matchAuthoritySlot < 0 || matchAuthoritySlot >= NET_MAX_MEMBERS) matchAuthoritySlot = -1;
	if (matchOpponentSlot < 0 || matchOpponentSlot >= NET_MAX_MEMBERS) matchOpponentSlot = -1;
}

void NetTcp::sendHallBack()
{
	if (status != 2) return;
	NetPktHeader h;
	h.magic = NET_MAGIC;
	h.type = NETPKT_HALL_BACK;
	h.side = (uint16_t)(mySlot < 0 ? 0 : mySlot);
	sendPacket(&h, (int)sizeof(h));
}

bool NetTcp::polledHallBack()
{
	bool b = hallBackFlag;
	hallBackFlag = false;
	return b;
}

void NetTcp::clearMatchBuffers()
{
	outBuf.clear();
	for (int i = 0; i < NET_MAX_MEMBERS; i++) inBuf[i].clear();
	snapNew = false;
	memset(&snapBuf, 0, sizeof(snapBuf));
	beginFlag = false;
	rematchCount = 0;
	memset(rematchRx, 0, sizeof(rematchRx));
	hashTick = 0;
	hashValue = 0;
}

bool NetTcp::memberPresent(int slot) const
{
	if (slot < 0 || slot >= NET_MAX_MEMBERS) return false;
	return present[slot];
}

int NetTcp::memberCount() const
{
	int n = 0;
	for (int i = 0; i < NET_MAX_MEMBERS; i++) if (present[i]) n++;
	return n;
}

void NetTcp::sendRematch(uint8_t c)
{
	if (status != 2) return;
	NetRematchPkt p;
	memset(&p, 0, sizeof(p));
	p.h.magic = NET_MAGIC;
	p.h.type = NETPKT_REMATCH;
	p.h.side = (uint16_t)(mySlot < 0 ? 0 : mySlot);
	p.code = c;
	sendPacket(&p, (int)sizeof(p));
}

bool NetTcp::pollRematch(uint8_t& c)
{
	if (rematchCount <= 0) return false;
	c = rematchRx[0];
	for (int i = 1; i < rematchCount; i++) rematchRx[i - 1] = rematchRx[i];
	rematchCount--;
	return true;
}

bool NetTcp::peerAlive() const
{
	if (status != 2) return true;
	if (lastRecvMs == 0) return true;
	unsigned long long now = GetTickCount64();
	return (now - lastRecvMs) <= (unsigned long long)NET_TCP_TIMEOUT_MS;
}

void NetTcp::close()
{
	if (sock != INVALID_SOCKET) {
		if (stage == ST_READY || stage == ST_WAITING || stage == ST_HANDSHAKE) {
			NetPktHeader h;
			h.magic = NET_MAGIC;
			h.type = NETPKT_BYE;
			h.side = (uint16_t)(mySlot < 0 ? 0 : mySlot);
			sendPacket(&h, (int)sizeof(h));
			sendFrame(C_LEAVE, NULL, 0);
		}
		closesocket(sock);
		sock = INVALID_SOCKET;
	}
	rxBuf.clear();
	outBuf.clear();
	for (int i = 0; i < NET_MAX_MEMBERS; i++) { inBuf[i].clear(); present[i] = false; }
	mySlot = -1;
	rematchCount = 0;
	beginFlag = false;
	roomNew = false;
	for (int i = 0; i < NET_MAX_MEMBERS; i++) hallHas[i] = false;
	hallBackFlag = false;
	if (stage != ST_ERROR) {
		stage = ST_IDLE;
		status = 0;
	}
}

// ---------------------------------------------------------------------------
// 清收发缓冲，但不动连接本身（重开一局时用）
// 上一局留下的 tick 表、最后一张快照、成员表、开局通知、重复的「再来一局」消息，
// 以及内核 TCP 接收缓冲里还没读上来的旧字节，全部一次清干净；
// 不清的话新一局第一帧会先用到上一局的快照 / 按键。
// 说明：调用点都在「再来一局」已经商量完（或本机已经发出 YES）之后，
//       此时清掉 rematch 队列不会丢有效协商消息，只会丢掉多余副本。
// ---------------------------------------------------------------------------
void NetTcp::resetStream()
{
	rxBuf.clear();		// 半截帧：清掉，免得和新一局的字节拼在一起
	outBuf.clear();		// 我还没发出去的旧 tick
	for (int i = 0; i < NET_MAX_MEMBERS; i++) inBuf[i].clear();	// 每个人上一局的 tick 全清
	snapNew = false;	// 上一局最后一张快照，别让新一局第一帧先跳一下
	memset(&snapBuf, 0, sizeof(snapBuf));
	roomNew = false;	// 上一局的旧成员表也别留在新一局里用
	for (int i = 0; i < NET_MAX_MEMBERS; i++) hallHas[i] = false;
	hallBackFlag = false;
	beginFlag = false;
	rematchCount = 0;
	memset(rematchRx, 0, sizeof(rematchRx));
	hashTick = 0;
	hashValue = 0;

	// socket 是非阻塞的：把内核接收缓冲里已经排队的旧字节全部读走丢掉
	if (sock != INVALID_SOCKET) {
		char junk[1024];
		for (int guard = 0; guard < 512; guard++) {
			int n = recv(sock, junk, (int)sizeof(junk), 0);
			if (n <= 0) break;
		}
	}
}