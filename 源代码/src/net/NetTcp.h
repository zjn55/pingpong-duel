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
// 多人房更宽松：一个人先进来坐下、剩下的人慢慢来，都很正常。
static const int NET_TCP_WAIT_MS = 180000;

// 保活心跳间隔：定期发一个 PING，中继原样回 PONG，
// 一是刷新 lastRecvMs，二是让隧道/防火墙的连接表不因空闲被回收，
// 三是拿它当测速探针算 RTT（信号格靠这个）。
static const int NET_TCP_KEEP_MS = 1000;

class NetTcp : public INetSession
{
public:
	NetTcp();
	~NetTcp();

	// 作为房主：连服务器 → 建房间 → 拿房间号
	// 参数：serverAddr —— const char*，"主机:端口" 或 "主机"（省略则用 NET_RELAY_PORT）
	//       bo         —— int，几局几胜（1 = 一局定胜负 / 2 = 三局两胜 / 3 = 五局三胜）
	// 返回：bool，true = 已经开始连接（房间号要等 update() 里收到 CREATED 才有）
	bool startRelayHost(const char* serverAddr, int bo = 2);

	// 作为客机：连服务器 → 用房间号进房间
	// 参数：serverAddr —— const char*，同上
	//       code       —— const char*，6 位房间号
	// 返回：bool，true = 已经开始连接
	bool startRelayJoin(const char* serverAddr, const char* code);

	// ---- INetSession ----
	void update();
	bool ready() const { return status == 2; }
	int  localSide() const { return mySlot; }
	void submit(uint32_t tick, const NetInput& in, uint32_t hashTick, uint32_t hash);
	bool remoteInput(uint32_t tick, NetInput& out, uint32_t& hash);
	bool remoteInputFrom(int slot, uint32_t tick, NetInput& out, uint32_t& hash);
	void sendBegin();
	bool polledBegin();
	void submitSnapshot(const NetSnapshotPkt& s);
	bool pollSnapshot(NetSnapshotPkt& out);
	// 主机：把房间成员表广播给所有人（含观战者）
	void submitRoom(const NetRoomPkt& r);
	// 客户端：取主机发来的最新成员表
	bool pollRoom(NetRoomPkt& out);
	// 远程联机球馆大厅：双向发送/轮询大厅状态包（中继原样转发，不需要改协议）
	void sendHall(const NetHallPkt& p);
	// 参数：out —— NetHallPkt&，收到的某个座位最新大厅包；fromSlot —— int&，发送者座位号
	// 返回：bool，true = 有新包（每个座位各保留最新一条，轮流返回）
	bool pollHall(NetHallPkt& out, int& fromSlot);
	// 球馆 1v1 对局：指定这一场谁算物理、对手坐几号位；-1 = 当前不在对局，丢弃对局报文
	void setMatchPair(int authoritySlot, int opponentSlot);
	void setMatchId(uint32_t id) { matchId = id; }	// 过滤上一场残留在 TCP 流里的按键/快照
	// 某个座位是不是还在房间里（大厅人数与掉线清理用）
	bool slotPresent(int slot) const { return memberPresent(slot); }
	// 通知对面：我从对局回到球馆大厅了
	void sendHallBack();
	bool polledHallBack();
	// 只清对局用的缓冲（输入/快照/开局/重赛），不动 TCP 收包缓冲和房间状态；
	// 远程大厅从对局回球馆时用，避免把同一连接上大厅包拆坏。
	void clearMatchBuffers();
	void sendRematch(uint8_t code) override;
	bool pollRematch(uint8_t& code) override;
	void close();
	int  statusCode() const { return status; }
	bool peerAlive() const;

	// ---- 多人房：座位与成员 ----
	// 本机坐几号位（0 = 房主）；还没分到座位时是 -1
	int  mySlotId() const { return mySlot; }
	// 这个座位现在有没有人（活着、连着）
	// 参数：slot —— int，0..3
	bool memberPresent(int slot) const;
	// 房里一共几个人（含自己）
	int  memberCount() const;
	// 到中继的往返时间（毫秒，平滑后的值）。信号格用它。
	// 返回：int，-1 表示还没测出来
	int  rttMs() const { return rtt; }
	// 最近一段时间有没有掉过线/重连（信号格旁边那个感叹号用）
	bool hadTrouble() const { return trouble; }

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
	void  handlePacket(const char* buf, int n, int fromSlot);
	void  fail(const char* why);

	SOCKET sock;
	sockaddr_in srvAddr;
	Stage  stage;
	int    status;                 // 对外状态码：0/1/2/3（与 NetUdp 一致）
	int    mySlot;                 // 我方座位号 0..3（-1 = 还没分到）
	int    boSet;                  // 建房时的赛制（1/2/3），随 C_CREATE 发给中继
	bool   isHost;
	char   code[8];                // 6 位房间号 + '\0'
	char   errText[160];
	int    errKind;                // 出错分类，见 errorKind()

	std::vector<char> rxBuf;       // 收包缓冲（TCP 是流，要自己按长度切帧）

	bool   beginFlag;
	bool   beginSent;
	double helloClock;             // 重发 CREATE/JOIN 的节拍（服务器没回就重试）
	double keepClock;              // 保活心跳节拍：定期发 PING，中继回 PONG
	double connectStartMs;         // 连接开始时刻，用来判连接超时
	unsigned long long lastRecvMs; // 最后一次收到服务器字节的时刻

	// ---- 多人房 ----
	bool   present[NET_MAX_MEMBERS];   // 各座位有没有人（服务器告诉你谁在）
	int    rtt;                        // 平滑后的往返时间（毫秒），-1 = 还没测出来
	bool   trouble;                    // 这次会话里出现过超时/断流
	unsigned long long pingStamp;      // 最后一次发 PING 的时刻（算 RTT 用）

	// 每个座位一份输入缓冲：主机要分辨「这条按键是 2 号位发的还是 3 号位发的」
	std::map<uint32_t, NetEntry> inBuf[NET_MAX_MEMBERS];

	std::map<uint32_t, NetEntry> outBuf;
	uint32_t hashTick, hashValue;

	NetSnapshotPkt snapBuf;
	bool snapNew;

	NetRoomPkt roomBuf;
	bool roomNew;

	NetHallPkt hallBuf[NET_MAX_MEMBERS];
	bool hallHas[NET_MAX_MEMBERS];
	int  matchAuthoritySlot;			// 这一场谁发快照（-1 = 不在对局）
	int  matchOpponentSlot;				// 这一场对手坐几号位（-1 = 都收）
	uint32_t matchId;					// 本场对局编号（0 = 不校验）
	bool hallBackFlag;

	uint8_t rematchRx[8];
	int     rematchCount;

	static bool wsaReady;
	static bool wsaInit();
};