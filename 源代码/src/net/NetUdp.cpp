// ===========================================================================
// net/NetUdp.cpp —— Winsock2 裸 UDP 实现
//
// 只做四件事：开 socket、握手、每帧把最近几个 tick 的输入发出去、
// 把对面发来的输入存进一张表里。所有玩法相关的东西都不在这里。
// ===========================================================================
#include "NetUdp.h"
#include "../core/Globals.h"			// 握手时要读 itemMode / matchBestOf 发给对面

#include <cstring>
#include <cstdio>

bool NetUdp::wsaReady = false;

// ---------------------------------------------------------------------------
// Winsock 只初始化一次（多开一个实例也不会重复 WSAStartup）
// 返回：bool，true = 可用
// ---------------------------------------------------------------------------
bool NetUdp::wsaInit()
{
	if (wsaReady) return true;
	WSADATA d;
	if (WSAStartup(MAKEWORD(2, 2), &d) != 0) return false;
	wsaReady = true;
	return true;
}

NetUdp::NetUdp()
	: sock(INVALID_SOCKET), havePeer(false), isHost(false), mySide(0),
	  status(0), helloClock(0.0), beginFlag(false), beginSent(false),
	  hashTick(0), hashValue(0), snapNew(false), rematchCount(0), lastRecvMs(0),
	  pingClock(0.0), rtt(-1), m_hostTable(-1), m_peerTable(-1)
{
	errText[0] = '\0';
	memset(&peerAddr, 0, sizeof(peerAddr));
	memset(rematchRx, 0, sizeof(rematchRx));
}

NetUdp::~NetUdp()
{
	close();
	if (sock != INVALID_SOCKET) {
		closesocket(sock);
		sock = INVALID_SOCKET;
	}
}

// ---------------------------------------------------------------------------
// 建 socket 并绑端口（主机）/ 记下对方地址（客机）
// 返回：bool
// ---------------------------------------------------------------------------
bool NetUdp::startHost(int table)
{
	m_hostTable = (table >= 0 && table <= 7) ? table : -1;
	m_peerTable = -1;
	if (!wsaInit()) {
		status = 3;
		sprintf_s(errText, sizeof(errText), "Winsock 初始化失败");
		return false;
	}

	sock = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
	if (sock == INVALID_SOCKET) {
		status = 3;
		sprintf_s(errText, sizeof(errText), "建 UDP socket 失败");
		return false;
	}

	sockaddr_in addr;
	memset(&addr, 0, sizeof(addr));
	addr.sin_family = AF_INET;
	addr.sin_addr.s_addr = INADDR_ANY;
	addr.sin_port = htons(NET_PORT);

	if (bind(sock, (sockaddr*)&addr, sizeof(addr)) != 0) {
		status = 3;
		sprintf_s(errText, sizeof(errText), "端口 %d 绑定失败（可能已经开了一个）", (int)NET_PORT);
		return false;
	}

	// 非阻塞：每帧只把已经到的包收干净，绝不卡住渲染
	u_long nb = 1;
	ioctlsocket(sock, FIONBIO, &nb);

	isHost = true;
	mySide = 0;
	status = 1;					// 连接中（等人进来）
	rtt = -1;
	pingClock = 0.0;
	return true;
}

bool NetUdp::startJoin(const char* ip)
{
	if (!wsaInit()) {
		status = 3;
		sprintf_s(errText, sizeof(errText), "Winsock 初始化失败");
		return false;
	}

	memset(&peerAddr, 0, sizeof(peerAddr));
	peerAddr.sin_family = AF_INET;
	peerAddr.sin_port = htons(NET_PORT);
	if (inet_pton(AF_INET, ip, &peerAddr.sin_addr) != 1) {
		status = 3;
		sprintf_s(errText, sizeof(errText), "IP 格式不对：%s", ip);
		return false;
	}

	sock = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
	if (sock == INVALID_SOCKET) {
		status = 3;
		sprintf_s(errText, sizeof(errText), "建 UDP socket 失败");
		return false;
	}
	u_long nb = 1;
	ioctlsocket(sock, FIONBIO, &nb);

	isHost = false;
	mySide = 1;
	havePeer = true;
	status = 1;
	rtt = -1;
	pingClock = 0.0;
	helloClock = 0.0;			// 下一帧立刻喊第一声
	return true;
}

// ---------------------------------------------------------------------------
// 每帧：收包 → （客机还没连上就重发 HELLO）→ （连上了就发输入）
// ---------------------------------------------------------------------------
void NetUdp::update()
{
	if (status == 0 || status == 3) return;

	recvAll();
	pruneBuffers();

	if (status == 1 && !isHost) {
		// 客机：每 0.25 秒喊一次 HELLO，直到对面回 WELCOME
		double now = (double)GetTickCount64();
		if (now - helloClock > 250.0) {
			helloClock = now;
			NetHelloPkt hello;
			memset(&hello, 0, sizeof(hello));
			hello.h.magic = NET_MAGIC;
			hello.h.type = NETPKT_HELLO;
			hello.h.side = (uint16_t)mySide;
			hello.itemMode = itemMode ? 1 : 0;
			hello.bo = (uint8_t)((matchBestOf == 1 || matchBestOf == 5 || matchBestOf == 7) ? matchBestOf : 3);
			sendToPeer(&hello, sizeof(hello));
		}
		return;
	}

	if (status == 2) {
		// 每 0.5 秒探一次往返延迟，对局右上角网络信号用它
		double now = (double)GetTickCount64();
		if (now - pingClock > 500.0) {
			pingClock = now;
			NetPingPkt pp;
			memset(&pp, 0, sizeof(pp));
			pp.h.magic = NET_MAGIC;
			pp.h.type = NETPKT_PING;
			pp.h.side = (uint16_t)mySide;
			pp.stamp = (uint32_t)GetTickCount64();
			sendToPeer(&pp, (int)sizeof(pp));
		}
		sendInputs();
	}
}

// ---------------------------------------------------------------------------
// 把收到的包全部处理掉（非阻塞，收到 WSAEWOULDBLOCK 就停）
// ---------------------------------------------------------------------------
void NetUdp::recvAll()
{
	if (sock == INVALID_SOCKET) return;

	static char buf[1024];
	while (true) {
		sockaddr_in from;
		int fromLen = (int)sizeof(from);
		int n = recvfrom(sock, buf, (int)sizeof(buf), 0, (sockaddr*)&from, &fromLen);
		if (n <= 0) return;						// 没包了（WSAEWOULDBLOCK）

		if (n < (int)sizeof(NetPktHeader)) continue;
		NetPktHeader* h = (NetPktHeader*)buf;
		if (h->magic != NET_MAGIC) continue;
		lastRecvMs = GetTickCount64();		// 心跳：只要收到对方的包就刷新

		switch (h->type) {
		case NETPKT_HELLO:
			if (!isHost) break;
			peerAddr = from;					// 记住客机地址
			havePeer = true;
			status = 2;
			{
				// 回一个 WELCOME，把自己这边的模式和赛制带过去（以房主为准）
				NetHelloPkt w;
				memset(&w, 0, sizeof(w));
				w.h.magic = NET_MAGIC;
				w.h.type = NETPKT_WELCOME;
				w.h.side = 1;					// 客机是 1 号位
				w.itemMode = itemMode ? 1 : 0;
				w.bo = (uint8_t)((matchBestOf == 1 || matchBestOf == 5 || matchBestOf == 7) ? matchBestOf : 3);
				w.pad[0] = (uint8_t)((m_hostTable >= 0 && m_hostTable <= 7) ? m_hostTable : 0xFF);	// 约好的球台号捎过去
				sendToPeer(&w, sizeof(w));
			}
			break;

		case NETPKT_WELCOME:
			if (isHost) break;
			status = 2;							// 客机连上了
			// 模式和赛制跟房主走，别自己菜单里那套覆盖掉对方的选择
			if (n >= (int)sizeof(NetHelloPkt)) {
				NetHelloPkt* w = (NetHelloPkt*)buf;
				itemMode = (w->itemMode != 0);
				if (w->bo == 1 || w->bo == 3 || w->bo == 5 || w->bo == 7) matchBestOf = w->bo;
				m_peerTable = (w->pad[0] <= 7) ? (int)w->pad[0] : -1;	// 主机约好的球台号
			}
			break;

		case NETPKT_INPUTS:
			if (n < (int)sizeof(NetInputPkt)) break;
			{
				NetInputPkt* p = (NetInputPkt*)buf;
				int cnt = p->count;
				if (cnt > NET_MAX_ENTRIES) cnt = NET_MAX_ENTRIES;
				for (int i = 0; i < cnt; i++) {
					// 只收对面对应位置发来的，避免自己发的包被自己收回来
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
			snapBuf = *(NetSnapshotPkt*)buf;	// 只留最新一份：旧快照没有价值
			snapNew = true;
			break;

		case NETPKT_BYE:
			status = 0;
			sprintf_s(errText, sizeof(errText), "对方已离开");
			break;

		case NETPKT_REMATCH:
			if (n < (int)sizeof(NetRematchPkt)) break;
			{
				// 同一条消息会被重复发 3 份，队列里留几条就够（多了也没用，状态机只看最新意思）
				uint8_t code = ((NetRematchPkt*)buf)->code;
				if (rematchCount < (int)(sizeof(rematchRx) / sizeof(rematchRx[0])))
					rematchRx[rematchCount++] = code;
			}
			break;

		case NETPKT_PING:
			if (n < (int)sizeof(NetPingPkt)) break;
			{
				NetPingPkt pong = *(NetPingPkt*)buf;
				pong.h.type = NETPKT_PONG;
				pong.h.side = (uint16_t)mySide;
				sendToPeer(&pong, (int)sizeof(pong));
			}
			break;

		case NETPKT_PONG:
			if (n < (int)sizeof(NetPingPkt)) break;
			{
				uint32_t stamp = ((NetPingPkt*)buf)->stamp;
				uint32_t now32 = (uint32_t)GetTickCount64();
				int sample = (int)(now32 - stamp);
				if (sample >= 0 && sample < 5000)
					rtt = (rtt < 0) ? sample : (rtt * 3 + sample) / 4;
			}
			break;

		default:
			break;
		}
	}
}

// ---------------------------------------------------------------------------
// 发包：把 outBuf 里最近的几个 tick 一起带出去
// ---------------------------------------------------------------------------
void NetUdp::sendInputs()
{
	if (!havePeer) return;

	NetInputPkt p;
	memset(&p, 0, sizeof(p));
	p.h.magic = NET_MAGIC;
	p.h.type = NETPKT_INPUTS;
	p.h.side = (uint16_t)mySide;
	p.hashTick = hashTick;
	p.hashValue = hashValue;

	if (outBuf.empty()) return;

	uint32_t base = outBuf.rbegin()->first;
	p.baseTick = base;

	// 取最近 NET_MAX_ENTRIES 个 tick（含当前），按 tick 升序塞进包
	int cnt = 0;
	for (std::map<uint32_t, NetEntry>::reverse_iterator it = outBuf.rbegin();
		 it != outBuf.rend() && cnt < NET_MAX_ENTRIES; ++it) {
		p.e[cnt] = it->second;
		cnt++;
	}
	p.count = (uint8_t)cnt;
	sendToPeer(&p, (int)sizeof(p));
}

void NetUdp::sendToPeer(const void* data, int len)
{
	if (sock == INVALID_SOCKET || !havePeer) return;
	sendto(sock, (const char*)data, len, 0, (sockaddr*)&peerAddr, sizeof(peerAddr));
}

// ---------------------------------------------------------------------------
// 本地输入入队（只留最近 32 个 tick，旧的不占内存）
// ---------------------------------------------------------------------------
void NetUdp::submit(uint32_t tick, const NetInput& in, uint32_t hTick, uint32_t hValue)
{
	NetEntry e;
	e.tick = tick;
	e.in = in;
	e.hash = 0;
	outBuf[tick] = e;

	hashTick = hTick;
	hashValue = hValue;

	while (outBuf.size() > 32) outBuf.erase(outBuf.begin());

	// 立即发一次：减少一个 tick 的延迟（下一帧 update 还会再带一次）
	sendInputs();
}

bool NetUdp::remoteInput(uint32_t tick, NetInput& out, uint32_t& hash)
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

// ---------------------------------------------------------------------------
// 开局通知：连发三份，丢一份也还能收到
// ---------------------------------------------------------------------------
void NetUdp::sendBegin()
{
	if (status != 2) return;
	beginSent = true;
	NetPktHeader h;
	h.magic = NET_MAGIC;
	h.type = NETPKT_BEGIN;
	h.side = (uint16_t)mySide;
	for (int i = 0; i < 3; i++) sendToPeer(&h, sizeof(h));
}

bool NetUdp::polledBegin()
{
	bool b = beginFlag;
	beginFlag = false;
	return b;
}

// ---------------------------------------------------------------------------
// 主机发快照：整包直接扔出去，不做重传（下一帧还有新的）
// ---------------------------------------------------------------------------
void NetUdp::submitSnapshot(const NetSnapshotPkt& s)
{
	if (status != 2) return;
	NetSnapshotPkt p = s;
	p.h.magic = NET_MAGIC;
	p.h.type = NETPKT_SNAP;
	p.h.side = 0;
	sendToPeer(&p, (int)sizeof(p));
}

// ---------------------------------------------------------------------------
// 客机取快照：只返回一次（同样的快照不重复应用）
// ---------------------------------------------------------------------------
bool NetUdp::pollSnapshot(NetSnapshotPkt& out)
{
	if (!snapNew) return false;
	out = snapBuf;
	snapNew = false;
	return true;
}

// ---------------------------------------------------------------------------
// 「再来一局」的商量：和开局通知一样连发三份，丢一份也还能收到
// 参数：code —— uint8_t，1 请求 / 2 同意 / 3 拒绝（见 NetRematchCode）
// ---------------------------------------------------------------------------
void NetUdp::sendRematch(uint8_t code)
{
	if (status != 2) return;
	NetRematchPkt p;
	memset(&p, 0, sizeof(p));
	p.h.magic = NET_MAGIC;
	p.h.type = NETPKT_REMATCH;
	p.h.side = (uint16_t)mySide;
	p.code = code;
	for (int i = 0; i < 3; i++) sendToPeer(&p, sizeof(p));
}

// ---------------------------------------------------------------------------
// 取一条对面的商量消息
// 参数：code —— uint8_t&，取到就写进去
// 返回：bool，true = 取到了（队列空返回 false）
// ---------------------------------------------------------------------------
bool NetUdp::pollRematch(uint8_t& code)
{
	if (rematchCount <= 0) return false;
	code = rematchRx[0];
	for (int i = 1; i < rematchCount; i++) rematchRx[i - 1] = rematchRx[i];
	rematchCount--;
	return true;
}

// ---------------------------------------------------------------------------
// 对面还活着吗（心跳）
// 返回：bool，true = 还连着
// 说明：只有「已经连上」才做超时判断；还没握手时当然一个包都没有，
//       那属于「连接中」，由菜单的状态码去显示，不算掉线。
// ---------------------------------------------------------------------------
bool NetUdp::peerAlive() const
{
	if (status != 2) return true;			// 没连上 / 已出错：不归这里管
	if (lastRecvMs == 0) return true;		// 还没收到过第一个包，先当活着
	unsigned long long now = GetTickCount64();
	return (now - lastRecvMs) <= (unsigned long long)NET_PEER_TIMEOUT_MS;
}

void NetUdp::close()
{
	if (sock != INVALID_SOCKET && status == 2) {
		NetPktHeader h;
		h.magic = NET_MAGIC;
		h.type = NETPKT_BYE;
		h.side = (uint16_t)mySide;
		sendToPeer(&h, sizeof(h));
	}
	outBuf.clear();
	inBuf.clear();
	rematchCount = 0;
	status = 0;
}

// ---------------------------------------------------------------------------
// 重开一局前把「上一局留下的东西」一次清干净
// 清的不只是 tick 表：上一局最后一张快照、还没处理的「再来一局」商量消息、
// 开局通知，以及已经躺在 socket 接收队列里、还没被 recvAll 取走的旧包（旧输入 /
// 旧快照 / 连发三份的旧 REMATCH）都要扔掉 —— 不清的话新一局第一帧就会拿旧数据。
// ---------------------------------------------------------------------------
void NetUdp::resetStream()
{
	outBuf.clear();
	inBuf.clear();
	hashTick = 0;
	hashValue = 0;
	beginFlag = false;
	snapNew = false;
	memset(&snapBuf, 0, sizeof(snapBuf));
	rematchCount = 0;
	memset(rematchRx, 0, sizeof(rematchRx));

	// socket 是非阻塞的：把内核接收队列里已经排着的旧包全部读走丢掉
	if (sock != INVALID_SOCKET) {
		char junk[1024];
		for (int guard = 0; guard < 512; guard++) {
			sockaddr_in from;
			int fromLen = (int)sizeof(from);
			int n = recvfrom(sock, junk, (int)sizeof(junk), 0, (sockaddr*)&from, &fromLen);
			if (n <= 0) break;
		}
	}
}

void NetUdp::pruneBuffers()
{
	while (inBuf.size() > 256) inBuf.erase(inBuf.begin());
	while (outBuf.size() > 32) outBuf.erase(outBuf.begin());
}