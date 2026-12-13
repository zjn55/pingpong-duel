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
static const uint8_t S_JOINED      = 12; // 带 1 字节位置
static const uint8_t S_FULL        = 13;
static const uint8_t S_NOROOM      = 14;
static const uint8_t S_PEER_JOINED = 15;
static const uint8_t S_PEER_LEFT   = 16;
static const uint8_t S_ERROR       = 17; // 带一句 utf-8 说明
static const uint8_t S_PONG        = 18; // 保活应答：客户端发空 DATA，服务器回它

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
	: sock(INVALID_SOCKET), stage(ST_IDLE), status(0), mySide(0), isHost(false),
	  errKind(0), beginFlag(false), beginSent(false), helloClock(0.0), keepClock(0.0), connectStartMs(0.0),
	  lastRecvMs(0), hashTick(0), hashValue(0), snapNew(false), rematchCount(0)
{
	code[0] = '\0';
	errText[0] = '\0';
	memset(&srvAddr, 0, sizeof(srvAddr));
	memset(rematchRx, 0, sizeof(rematchRx));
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
	mySide = asHost ? 0 : 1;
	stage = ST_CONNECTING;
	status = 1;
	connectStartMs = (double)GetTickCount64();
	lastRecvMs = GetTickCount64();
	helloClock = 0.0;

	if (!asHost && joinCode != NULL) {
		strncpy_s(code, sizeof(code), joinCode, 6);
		code[6] = '\0';
	}
	return true;
}

bool NetTcp::startRelayHost(const char* serverAddr)
{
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
		if (isHost) sendFrame(C_CREATE, NULL, 0);
		else sendFrame(C_JOIN, code, 6);
	}

	// 握手阶段也别无限等：服务器或隧道根本没接上时，转圈转一辈子最难受
	if (stage == ST_HANDSHAKE && now - connectStartMs > 20000.0) {
		fail("服务器没响应（地址打错、隧道没开或中继没起）");
		return;
	}

	// ---- 3. 连上了：把最近的输入带出去 ----
	if (stage == ST_READY) sendInputs();

	// ---- 3.5 保活：每 2 秒发一个空 DATA，中继回 PONG ----
	// 房主建房后要干等对面敲房间号，这段时间中继不推任何东西，
	// 不发心跳就会被下面第 4 步当成「失去联系」。
	if ((stage == ST_WAITING || stage == ST_READY) && now - keepClock > (double)NET_TCP_KEEP_MS) {
		keepClock = now;
		sendFrame(C_DATA, NULL, 0);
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
			if (stage == ST_HANDSHAKE) {
				stage = ST_READY;
				status = 2;
				lastRecvMs = GetTickCount64();
			}
			break;
		case S_PEER_JOINED:
			if (stage == ST_WAITING) { stage = ST_READY; status = 2; }
			break;
		case S_FULL:
			errKind = 1;               // 房间类问题：菜单显示「房间号不存在或已满」，别让用户去查隧道
			fail("这个房间已经有两个人了");
			return;
		case S_NOROOM:
			errKind = 1;
			fail("没有这个房间号（房主可能已经关了）");
			return;
		case S_PEER_LEFT:
			errKind = 1;
			fail("对方离开了房间");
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
			handlePacket(payload, plen);
			break;
		case S_PONG:
			// 保活应答：不做任何事，lastRecvMs 在 recvAll 里已经刷新过了
			break;
		default:
			break;
		}
		off += 4 + total;
	}
	if (off > 0) rxBuf.erase(rxBuf.begin(), rxBuf.begin() + (long)off);
}

// ---------------------------------------------------------------------------
// 处理对面转发过来的游戏报文（和 UDP 版 recvAll 的 switch 几乎一样，只是没有握手包）
// 参数：buf —— const char*，报文首地址
//       n   —— int，字节数
// ---------------------------------------------------------------------------
void NetTcp::handlePacket(const char* buf, int n)
{
	if (n < (int)sizeof(NetPktHeader)) return;
	NetPktHeader* h = (NetPktHeader*)buf;
	if (h->magic != NET_MAGIC) return;
	lastRecvMs = GetTickCount64();

	switch (h->type) {
	case NETPKT_INPUTS:
		if (n < (int)sizeof(NetInputPkt)) break;
		{
			NetInputPkt* p = (NetInputPkt*)buf;
			int cnt = p->count;
			if (cnt > NET_MAX_ENTRIES) cnt = NET_MAX_ENTRIES;
			for (int i = 0; i < cnt; i++) {
				if (h->side == mySide) continue;
				inBuf[p->e[i].tick] = p->e[i];
			}
		}
		break;
	case NETPKT_BEGIN:
		beginFlag = true;
		break;
	case NETPKT_SNAP:
		if (n < (int)sizeof(NetSnapshotPkt)) break;
		snapBuf = *(NetSnapshotPkt*)buf;
		snapNew = true;
		break;
	case NETPKT_BYE:
		fail("对方已离开");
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
	p.h.side = (uint16_t)mySide;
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
	std::map<uint32_t, NetEntry>::iterator it = inBuf.find(tick);
	if (it == inBuf.end()) {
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
	h.side = (uint16_t)mySide;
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
	p.h.side = 0;
	sendPacket(&p, (int)sizeof(p));
}

bool NetTcp::pollSnapshot(NetSnapshotPkt& out)
{
	if (!snapNew) return false;
	out = snapBuf;
	snapNew = false;
	return true;
}

void NetTcp::sendRematch(uint8_t c)
{
	if (status != 2) return;
	NetRematchPkt p;
	memset(&p, 0, sizeof(p));
	p.h.magic = NET_MAGIC;
	p.h.type = NETPKT_REMATCH;
	p.h.side = (uint16_t)mySide;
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
			h.side = (uint16_t)mySide;
			sendPacket(&h, (int)sizeof(h));
			sendFrame(C_LEAVE, NULL, 0);
		}
		closesocket(sock);
		sock = INVALID_SOCKET;
	}
	rxBuf.clear();
	outBuf.clear();
	inBuf.clear();
	rematchCount = 0;
	beginFlag = false;
	if (stage != ST_ERROR) {
		stage = ST_IDLE;
		status = 0;
	}
}

// ---------------------------------------------------------------------------
// 清收发缓冲，但不动连接本身（重开一局时用）
// 只清「按 tick 编号装的东西」和半截的接收缓冲，TCP 连接和房间保持不变。
// 不清 rematch 队列：那里面可能正压着对方的「同意再来一局」。
// ---------------------------------------------------------------------------
void NetTcp::resetStream()
{
	rxBuf.clear();		// 半截帧：清掉，免得和新一局的字节拼在一起
	outBuf.clear();		// 我还没发出去的旧 tick
	inBuf.clear();		// 对面上一局的 tick：重开后 tick 号从 1 重新数，不清就会被当成新输入
	snapNew = false;	// 上一局最后一张快照，别让新一局第一帧先跳一下
}