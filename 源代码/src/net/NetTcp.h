#pragma once
// ===========================================================================
// net/NetTcp.h —— 走中继服务器的 TCP 传输（为 ngrok 准备的）
//
// 和 NetUdp 的关系：同样是 INetSession 的实现，报文结构（NetProtocol.h）
// 一个字节都没改，只是把「直接给对方发 UDP」换成「发给中继服务器，服务器再转给对面」。
//
// 连接过程（三包）：
//   房主 ──CREATE──▶ 服务器        （服务器分配 6 位房间号）
//   房主 ◀─CREATED── 服务器        （带房间号）
//   客机 ──JOIN(码)─▶ 服务器        （服务器通知房主「人来了」）
//   客机 ◀─JOINED── 服务器          （告诉客机：你是 1 号位）
// 之后双方发的每个报文都包一层 DATA 头，由服务器按房间号转给另一个人。
//
// 为什么需要它：ngrok 只转发 TCP，不转发 UDP；而两个人不在一个局域网时，
// 私有地址根本出不了公网。中继是唯一「一定能连上」的做法。
// ===========================================================================

#include "INetSession.h"

#include <winsock2.h>
#include <ws2tcpip.h>
#include <map>
#include <vector>
#include <string>

// 中继服务器默认端口（和 UDP 的 45678 错开，免得撞端口）
static const uint16_t NET_RELAY_PORT = 45679;

// 多久没收到任何字节就认为对面/服务器断了（TCP 有自己的超时，这里给个更快的判断）
static const int NET_TCP_TIMEOUT_MS = 6000;

// 「房间建好了、等对面进来」这一阶段不能用上面那个 6 秒：
// 对面看到房间号、切窗口、敲 6 个字符，随便就超过 6 秒，
// 而中继在建房后不会主动推任何东西，会被误判成「服务器连不上」。
static const int NET_TCP_WAIT_MS = 90000;

// 保活心跳间隔：定期发一个空 DATA，中继收到就回 PONG，
// 一是刷新 lastRecvMs，二是让隧道/防火墙的连接表不因空闲被回收。
static const int NET_TCP_KEEP_MS = 2000;

class NetTcp : public INetSession
{
public:
	NetTcp();
	~NetTcp();

	// 作为房主：连服务器 → 建房间 → 拿房间号
	// 参数：serverAddr —— const char*，"主机:端口" 或 "主机"（省略则用 NET_RELAY_PORT）
	// 返回：bool，true = 已经开始连接（房间号要等 update() 里收到 CREATED 才有）
	bool startRelayHost(const char* serverAddr);

	// 作为客机：连服务器 → 用房间号进房间
	// 参数：serverAddr —— const char*，同上
	//       code       —— const char*，6 位房间号
	// 返回：bool，true = 已经开始连接
	bool startRelayJoin(const char* serverAddr, const char* code);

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
	bool peerAlive() const;

	// 服务器分配的房间号（还没拿到就是空串），菜单直接显示给房主
	const char* roomCode() const { return code; }

	// 清收发缓冲（重开一局前调）：见 INetSession::resetStream 的说明
	void resetStream();
	// 出错原因，菜单/控制台看这个
	const char* lastError() const { return errText; }
	// 出错分类：0 = 网络/服务器连不上，1 = 房间号问题（房间不存在 / 已满 / 对面走了）
	// 菜单要靠这个分别显示「检查隧道地址」和「房间号不存在」，不然用户不知道该改哪儿
	int errorKind() const { return errKind; }

private:
	// ---- 内部状态机 ----
	enum Stage
	{
		ST_IDLE = 0,        // 没启动
		ST_CONNECTING,      // TCP 三次握手进行中
		ST_HANDSHAKE,       // 已连上服务器，CREATE/JOIN 已发出，等回执
		ST_WAITING,         // 房间建好了，等对面进来
		ST_READY,           // 双方都在房间里，可以开局
		ST_ERROR            // 出错
	};

	bool  begin(const char* serverAddr, bool asHost, const char* code);
	bool  resolveAddr(const char* serverAddr);
	void  sendFrame(uint8_t type, const void* payload, int len);
	void  sendPacket(const void* data, int len);      // 包一层 DATA 头
	void  sendInputs();
	void  recvAll();
	void  handlePacket(const char* buf, int n);
	void  fail(const char* why);

	SOCKET sock;
	sockaddr_in srvAddr;
	Stage  stage;
	int    status;                 // 对外状态码：0/1/2/3（与 NetUdp 一致）
	int    mySide;                 // 0 房主 / 1 客机
	bool   isHost;
	char   code[8];                // 6 位房间号 + '\0'
	char   errText[160];
	int    errKind;                // 出错分类，见 errorKind()

	std::vector<char> rxBuf;       // 收包缓冲（TCP 是流，要自己按长度切帧）

	bool   beginFlag;
	bool   beginSent;
	double helloClock;             // 重发 CREATE/JOIN 的节拍（服务器没回就重试）
	double keepClock;              // 保活心跳节拍：定期发空 DATA，中继回 PONG
	double connectStartMs;         // 连接开始时刻，用来判连接超时
	unsigned long long lastRecvMs; // 最后一次收到服务器字节的时刻

	std::map<uint32_t, NetEntry> outBuf;
	std::map<uint32_t, NetEntry> inBuf;
	uint32_t hashTick, hashValue;

	NetSnapshotPkt snapBuf;
	bool snapNew;

	uint8_t rematchRx[8];
	int     rematchCount;

	static bool wsaReady;
	static bool wsaInit();
};