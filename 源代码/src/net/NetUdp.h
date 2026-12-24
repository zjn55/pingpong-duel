#pragma once
// ===========================================================================
// net/NetUdp.h —— Winsock2 裸 UDP 实现（唯一认识 socket 的地方）
//
// 握手（两包就够）：
//   客机 ──HELLO──▶ 主机          （每 0.25 秒重发一次，直到收到回音）
//   客机 ◀─WELCOME─ 主机          （主机记住客机地址，并告诉它「你是 1 号位」）
// 之后双方每帧互发 INPUTS 包：包里带最近 4 个 tick 的输入 + 一个状态指纹。
// 传输层只负责「把字节送到」，不判断丢包顺序，也不重传历史（靠重复携带实现软可靠）。
// ===========================================================================

#include "INetSession.h"

#include <winsock2.h>
#include <ws2tcpip.h>
#include <map>

// 多久没收到对方的包就认为对面已经关了（毫秒）。
// 双方都是每帧至少一个包（60 帧 ≈ 16 ms 一个），4 秒已经是「完全没有包」，
// 留这么宽是为了容忍一次长时间卡顿/切窗口，不至于误判成「对方跑了」。
static const int NET_PEER_TIMEOUT_MS = 4000;

class NetUdp : public INetSession
{
public:
	NetUdp();
	~NetUdp();

	// 作为主机开房间：绑定 NET_PORT，等客机打招呼
	// 参数：table —— int，约好在几号球台开打（0..7；-1 = 不指定，旧流程用）；
	//                握手回 WELCOME 时捎给客机，两边才能把球馆对齐到同一张台
	// 返回：bool，true = 端口绑定成功
	bool startHost(int table = -1);

	// 主机侧：我开局时指定的球台号（-1 = 没指定）
	int hostTable() const { return m_hostTable; }
	// 客机侧：从 WELCOME 里收到的主机球台号（-1 = 没指定 / 还没收到）
	int peerTable() const { return m_peerTable; }

	// 重开一局前清空收发缓冲（旧 tick 不清会被下一局当成有效输入）
	void resetStream() override;

	// 作为客机加入：向 ip:NET_PORT 喊 HELLO
	// 参数：ip —— const char*，对方 IP（点分十进制，例如 "192.168.1.5"）
	// 返回：bool，true = socket 建好、地址解析成功（此时还没连上）
	bool startJoin(const char* ip);

	// ---- INetSession ----
	void update();
	bool ready() const { return status == 2; }
	int  localSide() const { return mySide; }
	void submit(uint32_t tick, const NetInput& in, uint32_t hashTick, uint32_t hash);
	bool remoteInput(uint32_t tick, NetInput& out, uint32_t& hash);
	void sendBegin();
	bool polledBegin();
	void submitSnapshot(const NetSnapshotPkt& s);
	bool pollSnapshot(NetSnapshotPkt& out);
	void sendRematch(uint8_t code) override;
	bool pollRematch(uint8_t& code) override;
	void close();
	int  statusCode() const { return status; }
	// 心跳：超过 NET_PEER_TIMEOUT_MS 没收到对方任何包，就当对面已经关了
	bool peerAlive() const;
	// 到对手的往返延迟（毫秒，平滑后的值）；-1 = 还没测出来
	int rttMs() const { return rtt; }

	const char* lastError() const { return errText; }

private:
	void recvAll();
	void sendInputs();
	void sendToPeer(const void* data, int len);
	void pruneBuffers();

	SOCKET sock;
	sockaddr_in peerAddr;			// 对方地址（主机在收到 HELLO 后才填）
	bool  havePeer;
	bool  isHost;
	int   mySide;					// 0 主机 / 1 客机
	int   status;					// 0 未启动 / 1 连接中 / 2 已连接 / 3 出错
	char  errText[128];

	double helloClock;				// 客机重发 HELLO 的节拍
	bool   beginFlag;				// 本帧收到对面的开局通知
	bool   beginSent;				// 自己按过 Enter（用来重发 BEGIN）

	std::map<uint32_t, NetEntry> outBuf;	// 最近发出的输入（重复携带用）
	std::map<uint32_t, NetEntry> inBuf;		// 收到的输入
	uint32_t hashTick, hashValue;			// 最近一个算完的 tick 的指纹

	// 主机 → 客机的最新一份快照
	NetSnapshotPkt snapBuf;
	bool snapNew;

	// 对面发来的「再来一局」商量消息（很小的环形队列，够用了）
	uint8_t rematchRx[8];
	int     rematchCount;

	// 最近一次收到对方包的时刻（GetTickCount64，毫秒）：peerAlive() 用它判超时
	unsigned long long lastRecvMs;
	// 局域网对局信号（RTT 探针）
	double pingClock;
	int    rtt;

	// 约好的球台号：主机自己记一份，客机从 WELCOME 里收
	int m_hostTable;
	int m_peerTable;

	// 进程内只初始化一次 Winsock
	static bool wsaReady;
	static bool wsaInit();
};