// ===========================================================================
// net/LanLobby.cpp —— 联机球馆大厅（最多 6 人；局域网 UDP / 远程 TCP 共用一套逻辑）
// ===========================================================================
#include "LanLobby.h"

#ifndef NET_DISABLED
#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
#include <iphlpapi.h>
#endif

#include "NetGame.h"
#include "ServerHost.h"
#include "../core/Globals.h"

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <cmath>
#include <iostream>

// ---------------------------------------------------------------------------
// 大厅与流程层（app/GameFlow）、外观（Appearance）、球馆（HallWalk）的边界
//
// 方向：流程层 → 大厅（喂数据 / 取事件）。大厅不再 #include HallWalk / Appearance / Menu：
//   · 本机在馆里的位置/朝向/球衣色/头像 → 流程层每帧用 lanLobbySetLocalPresence 喂进来
//   · 「回大厅」「对手外观变了，刷新人物」→ 大厅只置标志，流程层取走后再去调球馆/外观
// ---------------------------------------------------------------------------
static float       locX = 0.0f;			// 本机在球馆里的位置 / 朝向（广播用）
static float       locZ = 0.0f;
static float       locYaw = 0.0f;
static glm::vec3   locBody(0.75f, 0.75f, 0.78f);	// 本机球衣色
static int         locAvatar = 0;		// 本机头像 0..7
static bool        wantHallEnter = false;	// 大厅请流程层「切回球馆（保留房间）」
static bool        wantLookApply = false;	// 对手外观变了：流程层在对局里刷新人物
static bool        remoteLookDirty = false;	// 对手外观有新值待流程层取走
static glm::vec3   remoteBody(0.75f, 0.75f, 0.78f);
static int         remoteAvatar = 0;

// 流程层每帧喂入本机在场数据（位置/朝向/球衣色/头像）
void lanLobbySetLocalPresence(float x, float z, float yawDeg, const glm::vec3& body, int avatar)
{
	locX = x;
	locZ = z;
	locYaw = yawDeg;
	locBody = body;
	locAvatar = avatar;
}

// 取走一次「回大厅」请求（取完清掉）
bool lanLobbyTakeHallEnter()
{
	bool v = wantHallEnter;
	wantHallEnter = false;
	return v;
}

// 取走一次「对手外观变了，需要刷新人物」（取完清掉）
bool lanLobbyTakeLookApply()
{
	bool v = wantLookApply;
	wantLookApply = false;
	return v;
}

// 取走一次对手外观（球衣色 + 头像）；没变过返回 false
bool lanLobbyTakeRemoteLook(glm::vec3& body, int& avatar)
{
	if (!remoteLookDirty) return false;
	body = remoteBody;
	avatar = remoteAvatar;
	remoteLookDirty = false;
	return true;
}

#ifndef NET_DISABLED
// 记下对手外观（球衣色 + 头像）：标脏给流程层取走，并提示刷新
static void setOppLook(const glm::vec3& body, int avatar)
{
	if (avatar < 0) avatar = 0;
	avatar %= 8;
	if (remoteLookDirty && remoteBody == body && remoteAvatar == avatar) return;
	remoteBody = body;
	remoteAvatar = avatar;
	remoteLookDirty = true;
	wantLookApply = true;
}
#endif

#ifndef NET_DISABLED

// 大厅广播端口（和扫描房间的 45680、打球的 45678 错开）
#define LAN_HALL_PORT    45682
#define LAN_HALL_MAGIC   0x50414C50u		// "PLAP"
#define LAN_HALL_VER     4			// 4：6 人房 + 公开邀请 + 昵称/头像同步
#define NICK_MAX         12

// 广播标志位
enum
{
	LAN_FL_INVITE  = 1,		// 我在 inviteTable 发着对战邀请
	LAN_FL_ACCEPT  = 2,		// 我确认了 acceptTable（echo acceptSeq）
	LAN_FL_LEAVE   = 4,		// 我离开大厅了
	LAN_FL_PLAYING = 8,		// 我正在球台上对局
	LAN_FL_AI      = 16		// 我正在和 AI 对练
};

// 大厅广播包（一条 = 我现在的全部状态；每 60ms 一包续命）
struct LanPresencePkt
{
	uint32_t magic;
	uint16_t ver;
	uint16_t flags;
	uint32_t playerId;
	int32_t  inviteTable;
	uint32_t inviteSeq;
	int32_t  acceptTable;
	uint32_t acceptSeq;
	float    x, z;
	float    yaw;
	uint8_t  bodyR, bodyG, bodyB, pad;
	uint32_t inviteTarget;
	uint32_t acceptTarget;
	uint8_t  inviteItem;
	uint8_t  inviteBo;
	uint8_t  myPlaying;
	uint8_t  myPlayingTable;
	uint32_t matchId;
	uint8_t  avatar;
	uint8_t  padAvatar[3];
	char     nick[16];
};

// 大厅阶段
enum LanPhase
{
	LP_OFF = 0,
	LP_HALL,			// 在大厅里逛 / 等队友 / 发邀请
	LP_CONNECTING,		// 局域网：双方已约定桌号，正在做 NetUdp 握手
	LP_STARTING,		// 握手完成 / 远程双方已确认，等主循环把比赛开起来
	LP_MATCH			// 联机对局进行中
};

static const int ROOM_MAX = 6;
static const int PEER_MAX = ROOM_MAX - 1;

// ---- 本机状态 ----
static bool     active = false;
static bool     remoteBackend = false;
static LanPhase phase = LP_OFF;
static SOCKET   sock = INVALID_SOCKET;
static uint32_t myId = 0;
static int      myRemoteSlot = -1;
static float    sendTimer = 0.0f;
static char     myNick[16] = "";	// 玩家自己起的昵称（空 = 界面显示「玩家 N」）

// 昵称过滤：只留字母 / 数字 / '-'，最多 12 个字符；其他字符直接丢掉，避免画出方块
static void sanitizeNick(const char* src, char out[16])
{
	int n = 0;
	if (src != NULL) {
		for (const char* p = src; *p != '\0' && n < NICK_MAX; ++p) {
			char c = *p;
			bool ok = (c >= '0' && c <= '9') || (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || c == '-';
			if (ok) out[n++] = c;
		}
	}
	out[n] = '\0';
}

// 我发出的邀请
static uint32_t matchSeqCounter = 0;	// 每场对局唯一编号（不能重复：否则上一场残留快照会混进下一场）
static int      myInvTable = -1;
static uint32_t myInvSeq = 0;
static uint32_t myInvTargetId = 0;
static bool     myInvItem = false;
static int      myInvBo = 3;
static uint32_t myInvMatchId = 0;
static float    myInvAge = 0.0f;

// 我接受了某人的邀请（对局期间继续广播，保证邀请方一定能收到）
static bool     myAccepting = false;
static int      myAccTable = -1;
static uint32_t myAccSeq = 0;
static uint32_t myAccTargetId = 0;
static bool     myAccItem = false;		// 接受时记住邀请里的模式/赛制/对局号（公开邀请等发起人确认时还要用）
static int      myAccBo = 3;
static uint32_t myAccMatchId = 0;
static bool     myAccPublicWait = false;	// 公开邀请：已接受，等发起人确认选中我
static float    myAccWaitAge = 0.0f;

// 我在打球 / 和 AI 练球
static bool     myPlaying = false;
static int      myPlayingTable = -1;
static bool     myAiPractice = false;
static uint32_t myMatchOpponentId = 0;
static uint32_t myMatchId = 0;
static int      myMatchTable = -1;

// 约定开打的信息
static int      confirmTable = -1;
static uint32_t confirmOppId = 0;
static bool     confirmItem = false;
static int      confirmBo = 3;
static uint32_t confirmMatchId = 0;
static bool     pendingValid = false;
static LobbyStartInfo pendingInfo;
static float    connectWait = 0.0f;

// ---- 房间里的其他玩家（最多 5 个）----
struct PeerState
{
	bool     present;
	uint32_t id;
	int      remoteSlot;		// 远程房间座位号；LAN = -1
	uint32_t ipAddr;			// 局域网来源 IP（网络字节序）
	char     ip[32];
	glm::vec3 rawPos;
	glm::vec3 pos;
	float    yaw;
	float    shownYaw;
	float    lastSeen;
	glm::vec3 body;
	int      avatar;	// 0..7
	char     nick[16];
	// 邀请 / 确认
	int      invTable;
	uint32_t invSeq;
	uint32_t invTarget;
	uint32_t invMatchId;
	bool     invItem;
	int      invBo;
	int      accTable;
	uint32_t accSeq;
	uint32_t accTarget;
	// 状态
	bool     playing;
	int      playingTable;
	bool     aiPractice;
	bool     acceptPending;

	PeerState()
		: present(false), id(0), remoteSlot(-1), ipAddr(0), rawPos(0.0f), pos(0.0f),
		  yaw(0.0f), shownYaw(0.0f), lastSeen(0.0f), body(0.15f, 0.42f, 0.82f), avatar(0),
		  invTable(-1), invSeq(0), invTarget(0), invMatchId(0), invItem(false), invBo(3),
		  accTable(-1), accSeq(0), accTarget(0), playing(false), playingTable(-1),
		  aiPractice(false), acceptPending(false)
	{
		ip[0] = '\0';
		nick[0] = '\0';
	}
};
static PeerState peers[PEER_MAX];

// ---- 网络辅助 ----
static void lanWsaUp()
{
	static bool ready = false;
	if (ready) return;
	WSADATA wsa;
	if (WSAStartup(MAKEWORD(2, 2), &wsa) == 0) ready = true;
}

#define LAN_MAX_TARGETS 8
static sockaddr_in bcastTarget[LAN_MAX_TARGETS];
static int          bcastCount = 0;
static uint32_t directPeerAddr = 0;
static uint32_t replyPeerAddr = 0;
static char     directPeerText[32] = "";

static void addBcastTarget(const sockaddr_in& to)
{
	for (int i = 0; i < bcastCount; i++) {
		if (bcastTarget[i].sin_addr.s_addr == to.sin_addr.s_addr) return;
	}
	if (bcastCount < LAN_MAX_TARGETS) bcastTarget[bcastCount++] = to;
}

static void buildBroadcastTargets()
{
	bcastCount = 0;
	sockaddr_in to;
	memset(&to, 0, sizeof(to));
	to.sin_family = AF_INET;
	to.sin_port = htons(LAN_HALL_PORT);
	to.sin_addr.s_addr = INADDR_BROADCAST;
	addBcastTarget(to);

	ULONG size = 16 * 1024;
	PIP_ADAPTER_ADDRESSES aa = (PIP_ADAPTER_ADDRESSES)malloc(size);
	if (aa != NULL) {
		const ULONG flags = GAA_FLAG_SKIP_ANYCAST | GAA_FLAG_SKIP_MULTICAST | GAA_FLAG_SKIP_DNS_SERVER;
		ULONG ret = GetAdaptersAddresses(AF_INET, flags, NULL, aa, &size);
		if (ret == ERROR_BUFFER_OVERFLOW) {
			free(aa);
			aa = (PIP_ADAPTER_ADDRESSES)malloc(size);
			if (aa != NULL) ret = GetAdaptersAddresses(AF_INET, flags, NULL, aa, &size);
		}
		if (aa != NULL && ret == NO_ERROR) {
			for (PIP_ADAPTER_ADDRESSES p = aa; p != NULL; p = p->Next) {
				if (p->OperStatus != IfOperStatusUp) continue;
				if (p->IfType == IF_TYPE_SOFTWARE_LOOPBACK) continue;
				for (PIP_ADAPTER_UNICAST_ADDRESS u = p->FirstUnicastAddress; u != NULL; u = u->Next) {
					if (u->Address.lpSockaddr == NULL || u->Address.lpSockaddr->sa_family != AF_INET) continue;
					sockaddr_in* sin = (sockaddr_in*)u->Address.lpSockaddr;
					uint32_t ip = ntohl(sin->sin_addr.s_addr);
					unsigned prefix = u->OnLinkPrefixLength;
					if (prefix == 0 || prefix >= 32) continue;
					uint32_t mask = 0xFFFFFFFFu << (32 - prefix);
					uint32_t bc = (ip & mask) | ~mask;
					to.sin_addr.s_addr = htonl(bc);
					addBcastTarget(to);
				}
			}
		}
		if (aa != NULL) free(aa);
	}
	to.sin_addr.s_addr = inet_addr("127.255.255.255");
	addBcastTarget(to);
}

static void sendToUcast(const void* data, int len, uint32_t addr)
{
	if (sock == INVALID_SOCKET || addr == 0) return;
	sockaddr_in to;
	memset(&to, 0, sizeof(to));
	to.sin_family = AF_INET;
	to.sin_port = htons(LAN_HALL_PORT);
	to.sin_addr.s_addr = addr;
	sendto(sock, (const char*)data, len, 0, (sockaddr*)&to, sizeof(to));
}

static uint32_t randPlayerId()
{
	uint32_t v = (uint32_t)GetCurrentProcessId() * 2654435761u
		^ (uint32_t)(GetTickCount64() & 0xFFFFFFFFu)
		^ 0x9E3779B9u;
	if (v == 0) v = 0x13579BDFu;
	return v;
}

static int peerCountActive()
{
	int n = 0;
	for (int i = 0; i < PEER_MAX; i++) if (peers[i].present) n++;
	return n;
}

static int findPeerById(uint32_t id)
{
	for (int i = 0; i < PEER_MAX; i++) {
		if (peers[i].present && peers[i].id == id) return i;
	}
	return -1;
}

static int findPeerBySlot(int slot)
{
	for (int i = 0; i < PEER_MAX; i++) {
		if (peers[i].present && peers[i].remoteSlot == slot) return i;
	}
	return -1;
}

static bool peerBusy(const PeerState& p)
{
	return p.playing || p.aiPractice;
}

static bool localBusy()
{
	return myPlaying || myAiPractice;
}

// 广播当前状态
static void sendPresence(int copies)
{
	if (!active) return;
	if (remoteBackend) {
		if (netStatusCode() != 2) return;		// 房主一个人在房间里时 TCP 还没连上别人
		NetHallPkt hp;
		memset(&hp, 0, sizeof(hp));
		hp.flags = 0;
		if (myInvTable >= 0) hp.flags |= LAN_FL_INVITE;
		if (myAccepting) hp.flags |= LAN_FL_ACCEPT;
		if (myPlaying) hp.flags |= LAN_FL_PLAYING;
		if (myAiPractice) hp.flags |= LAN_FL_AI;
		hp.playerId = myId;
		hp.inviteTable = myInvTable;
		hp.inviteSeq = myInvSeq;
		hp.acceptTable = myAccepting ? myAccTable : -1;
		hp.acceptSeq = myAccSeq;
		hp.x = locX;
		hp.z = locZ;
		hp.yaw = locYaw;
		hp.bodyR = (uint8_t)(locBody.r * 255.0f + 0.5f);
		hp.bodyG = (uint8_t)(locBody.g * 255.0f + 0.5f);
		hp.bodyB = (uint8_t)(locBody.b * 255.0f + 0.5f);
		hp.inviteTarget = (myInvTable >= 0) ? myInvTargetId : 0;
		hp.acceptTarget = myAccepting ? myAccTargetId : 0;
		hp.inviteItem = myInvItem ? 1 : 0;
		hp.inviteBo = (uint8_t)myInvBo;
		hp.myPlaying = myPlaying ? 1 : 0;
		hp.myPlayingTable = (uint8_t)((myPlaying && myPlayingTable >= 0) ? myPlayingTable : 255);
		// 邀请里带了本场对局编号：邀请期间广播邀请编号，对局/空闲时广播当前对局号
		hp.matchId = (myInvTable >= 0) ? myInvMatchId : myMatchId;
		hp.avatar = (uint8_t)(((locAvatar % 8) + 8) % 8);
		memcpy(hp.nick, myNick, sizeof(hp.nick));
		netSendHall(hp);
		return;
	}
	if (sock == INVALID_SOCKET) return;
	LanPresencePkt p;
	memset(&p, 0, sizeof(p));
	p.magic = LAN_HALL_MAGIC;
	p.ver = (uint16_t)LAN_HALL_VER;
	p.flags = 0;
	if (myInvTable >= 0) p.flags |= LAN_FL_INVITE;
	if (myAccepting) p.flags |= LAN_FL_ACCEPT;
	if (myPlaying) p.flags |= LAN_FL_PLAYING;
	if (myAiPractice) p.flags |= LAN_FL_AI;
	p.playerId = myId;
	p.inviteTable = myInvTable;
	p.inviteSeq = myInvSeq;
	p.acceptTable = myAccepting ? myAccTable : -1;
	p.acceptSeq = myAccSeq;
	p.x = locX;
	p.z = locZ;
	p.yaw = locYaw;
	p.bodyR = (uint8_t)(locBody.r * 255.0f + 0.5f);
	p.bodyG = (uint8_t)(locBody.g * 255.0f + 0.5f);
	p.bodyB = (uint8_t)(locBody.b * 255.0f + 0.5f);
	p.inviteTarget = (myInvTable >= 0) ? myInvTargetId : 0;
	p.acceptTarget = myAccepting ? myAccTargetId : 0;
	p.inviteItem = myInvItem ? 1 : 0;
	p.inviteBo = (uint8_t)myInvBo;
	p.myPlaying = myPlaying ? 1 : 0;
	p.myPlayingTable = (uint8_t)((myPlaying && myPlayingTable >= 0) ? myPlayingTable : 255);
	p.matchId = (myInvTable >= 0) ? myInvMatchId : myMatchId;
	p.avatar = (uint8_t)(((locAvatar % 8) + 8) % 8);
	memcpy(p.nick, myNick, sizeof(p.nick));

	for (int c = 0; c < copies; c++) {
		for (int i = 0; i < bcastCount; i++) {
			sendto(sock, (const char*)&p, (int)sizeof(p), 0,
				(sockaddr*)&bcastTarget[i], sizeof(bcastTarget[i]));
		}
		sendToUcast(&p, (int)sizeof(p), directPeerAddr);
		if (replyPeerAddr != 0 && replyPeerAddr != directPeerAddr) {
			sendToUcast(&p, (int)sizeof(p), replyPeerAddr);
		}
		// 跨网段时单播给每个已经认识的玩家
		for (int i = 0; i < PEER_MAX; i++) {
			if (!peers[i].present || peers[i].ipAddr == 0) continue;
			if (peers[i].ipAddr == directPeerAddr) continue;
			sendToUcast(&p, (int)sizeof(p), peers[i].ipAddr);
		}
	}
}

static void sendLeave()
{
	if (remoteBackend) {
		if (netStatusCode() == 2) {
			NetHallPkt hp;
			memset(&hp, 0, sizeof(hp));
			hp.flags = LAN_FL_LEAVE;
			hp.playerId = myId;
			hp.inviteTable = -1;
			hp.acceptTable = -1;
			netSendHall(hp);
		}
		return;
	}
	if (sock == INVALID_SOCKET) return;
	LanPresencePkt p;
	memset(&p, 0, sizeof(p));
	p.magic = LAN_HALL_MAGIC;
	p.ver = (uint16_t)LAN_HALL_VER;
	p.flags = LAN_FL_LEAVE;
	p.playerId = myId;
	p.inviteTable = -1;
	p.acceptTable = -1;
	for (int c = 0; c < 3; c++) {
		for (int i = 0; i < bcastCount; i++) {
			sendto(sock, (const char*)&p, (int)sizeof(p), 0,
				(sockaddr*)&bcastTarget[i], sizeof(bcastTarget[i]));
		}
		sendToUcast(&p, (int)sizeof(p), directPeerAddr);
		if (replyPeerAddr != 0 && replyPeerAddr != directPeerAddr) {
			sendToUcast(&p, (int)sizeof(p), replyPeerAddr);
		}
		for (int i = 0; i < PEER_MAX; i++) {
			if (peers[i].present && peers[i].ipAddr != 0)
				sendToUcast(&p, (int)sizeof(p), peers[i].ipAddr);
		}
	}
}

static void clearMyAccept()
{
	myAccepting = false;
	myAccTable = -1;
	myAccSeq = 0;
	myAccTargetId = 0;
	myAccItem = false;
	myAccBo = 3;
	myAccMatchId = 0;
	myAccPublicWait = false;
	myAccWaitAge = 0.0f;
}

static void clearLocalInvites()
{
	myInvTable = -1;
	myInvSeq = 0;
	myInvTargetId = 0;
	myInvItem = false;
	myInvBo = 3;
	myInvMatchId = 0;
	myInvAge = 0.0f;
	clearMyAccept();
	confirmTable = -1;
	confirmOppId = 0;
	confirmItem = false;
	confirmBo = 3;
	confirmMatchId = 0;
	pendingValid = false;
	connectWait = 0.0f;
}

static float matchPeerGrace = 0.0f;	// 对局里看到对手「没在打球」的持续时长（防止刚开局收到旧包误判）
static bool  matchPeerSeenPlaying = false;	// 本场是否已经见过对手 playing=true（没见过时给更长的开局等待）

// 每次进入新阶段/回大厅都重置
static void resetMatchPeerGrace()
{
	matchPeerGrace = 0.0f;
	matchPeerSeenPlaying = false;
}

static void breakLocalMatchForPeer()
{
	myPlaying = false;
	myPlayingTable = -1;
	myAiPractice = false;
	myMatchOpponentId = 0;
	myMatchId = 0;
	myMatchTable = -1;
	clearMyAccept();
	confirmTable = -1;
	confirmOppId = 0;
	pendingValid = false;
	connectWait = 0.0f;
	phase = LP_HALL;
	resetMatchPeerGrace();
	wantHallEnter = true;			// 请流程层切回球馆（保留房间）
	sendPresence(4);
}

static void removePeerAt(int idx, const char* why, bool notifyMatch)
{
	if (idx < 0 || idx >= PEER_MAX || !peers[idx].present) return;
	uint32_t id = peers[idx].id;
	int slot = peers[idx].remoteSlot;
	std::cout << "[联机大厅] 玩家离开：" << peers[idx].ip << "（id " << id << "）"
		<< (why ? "，" : "") << (why ? why : "") << std::endl;

	// 我邀请的人走了：取消我的邀请
	if (myInvTable >= 0 && myInvTargetId == id) {
		myInvTable = -1;
		myInvSeq = 0;
		myInvTargetId = 0;
		myInvAge = 0.0f;
	}
	// 我正在等这个人的公开邀请确认：发起人走了就取消等待
	if (myAccPublicWait && myAccTargetId == id) {
		clearMyAccept();
		sendPresence(3);
	}
	// 正在等和这个人握手 / 开局
	if ((phase == LP_CONNECTING || phase == LP_STARTING) && confirmOppId == id && !myPlaying) {
		if (!remoteBackend && (netStatusCode() != 0 || netInMatch())) netShutdown();
		confirmTable = -1;
		confirmOppId = 0;
		pendingValid = false;
		connectWait = 0.0f;
		phase = LP_HALL;
		clearMyAccept();
		std::cout << "[联机大厅] 对手离开了，回到大厅继续等" << std::endl;
	}
	// 和我正在对局的人走了：收掉对局回大厅，但房间还在
	if (myPlaying && myMatchOpponentId == id) {
		if (notifyMatch) {
			if (remoteBackend) {
				if (netInMatch()) netEndMatchKeepSession();
			}
			else if (netStatusCode() != 0 || netInMatch()) {
				netShutdown();
			}
			myPlaying = false;
			myPlayingTable = -1;
			myMatchOpponentId = 0;
			myMatchId = 0;
			phase = LP_HALL;
			clearMyAccept();
			std::cout << "[联机大厅] 对手已离开房间，回到球馆（房间继续）" << std::endl;
			breakLocalMatchForPeer();
		}
	}
	(void)slot;
	for (int i = idx; i < PEER_MAX - 1; i++) peers[i] = peers[i + 1];
	peers[PEER_MAX - 1] = PeerState();
}

static void removePeerById(uint32_t id, const char* why, bool notifyMatch)
{
	int idx = findPeerById(id);
	if (idx >= 0) removePeerAt(idx, why, notifyMatch);
}

static bool isLanHostRole(uint32_t otherId)
{
	return myId < otherId;			// 局域网：玩家 id 小的当主机
}

static void setupPendingRemote(int table, bool item, int bo, uint32_t matchId, const PeerState& opp)
{
	int mySlot = netMySlot();
	if (mySlot < 0) mySlot = 0;
	int oppSlot = (opp.remoteSlot >= 0) ? opp.remoteSlot : ((mySlot == 0) ? 1 : 0);
	int auth = (mySlot < oppSlot) ? mySlot : oppSlot;
	int other = (mySlot < oppSlot) ? oppSlot : mySlot;
	pendingInfo.table = table;
	pendingInfo.remote = true;
	pendingInfo.itemMode = item;
	pendingInfo.bo = bo;
	pendingInfo.authoritySlot = auth;
	pendingInfo.opponentSlot = other;
	pendingInfo.matchId = matchId;
	pendingInfo.opponentId = opp.id;
	pendingValid = true;
}

static void setupPendingLan(int table, bool item, int bo, uint32_t matchId, uint32_t oppId)
{
	pendingInfo.table = table;
	pendingInfo.remote = false;
	pendingInfo.itemMode = item;
	pendingInfo.bo = bo;
	pendingInfo.authoritySlot = 0;
	pendingInfo.opponentSlot = 1;
	pendingInfo.matchId = matchId;
	pendingInfo.opponentId = oppId;
	pendingValid = true;
}

// 开始局域网 NetUdp 连接
static void beginLanConnect(int table, const PeerState& opp, bool item, int bo, uint32_t matchId)
{
	confirmTable = table;
	confirmOppId = opp.id;
	confirmItem = item;
	confirmBo = bo;
	confirmMatchId = matchId;
	myMatchOpponentId = opp.id;
	myMatchTable = table;
	setOppLook(opp.body, opp.avatar);
	pendingValid = false;
	connectWait = 0.0f;

	bool host = isLanHostRole(opp.id);
	if (host) {
		netSetLanMatchConfig(item, bo, matchId);
		netLanHost(table);
	}
	else {
		netSetLanMatchConfig(item, bo, matchId);
		netLanJoin(opp.ip);
	}
	phase = LP_CONNECTING;
	sendPresence(4);
	std::cout << "[联机大厅] 与玩家 " << lanLobbyPlayerNo(opp.id) << " 约在 " << table
		<< " 号球台开打（" << (item ? "道具赛" : "经典模式") << "，BO" << bo << "），我是"
		<< (host ? "主机" : "客机") << "，正在握手…" << std::endl;
}

// 接受方确认完毕：真正开始握手 / 准备进对局
static bool launchAcceptedMatch(const PeerState& pr, int table, bool item, int bo, uint32_t matchId, uint32_t seq)
{
	myInvTable = -1;
	myInvSeq = 0;
	myInvTargetId = 0;
	myInvAge = 0.0f;
	myAccepting = true;
	myAccTable = table;
	myAccSeq = seq;
	myAccTargetId = pr.id;
	myAccItem = item;
	myAccBo = bo;
	myAccMatchId = matchId;
	myAccPublicWait = false;
	myAccWaitAge = 0.0f;
	myMatchOpponentId = pr.id;
	myMatchTable = table;
	setOppLook(pr.body, pr.avatar);

	if (remoteBackend) {
		if (netStatusCode() != 2 || netInMatch()) return false;
		confirmTable = table;
		confirmOppId = pr.id;
		confirmItem = item;
		confirmBo = bo;
		confirmMatchId = matchId;
		setupPendingRemote(table, item, bo, matchId, pr);
		phase = LP_STARTING;
		sendPresence(4);
		std::cout << "[远程联机] 接受玩家 " << lanLobbyPlayerNo(pr.id) << " 的邀请，在 "
			<< table << " 号球台开打（" << (item ? "道具赛" : "经典模式") << "，BO" << bo << "）" << std::endl;
		return true;
	}
	beginLanConnect(table, pr, item, bo, matchId);
	return true;
}

// 接受某个 peer 的邀请（接受方调用）
static bool doAcceptPeer(const PeerState& pr)
{
	if (!pr.present || pr.invTable < 0 || pr.invTable > 7) return false;
	if (pr.invTarget != myId && pr.invTarget != 0) return false;
	if (pr.playing || pr.aiPractice) return false;
	if (localBusy() || phase != LP_HALL) return false;
	if (remoteBackend && (netStatusCode() != 2 || netInMatch())) return false;
	if (myAccPublicWait) return false;

	int table = pr.invTable;
	bool item = pr.invItem;
	int bo = (pr.invBo == 1 || pr.invBo == 3 || pr.invBo == 5 || pr.invBo == 7) ? pr.invBo : 3;
	uint32_t matchId = (pr.invMatchId == 0) ? ((myId ^ pr.id) | 1u) : pr.invMatchId;

	// 公开邀请（invTarget == 0）：可能有多个人同时点接受，先广播「我接受」，
	// 由发起人挑一个并在广播里确认（acceptTarget = 被选中的人），被选中的才真正开局。
	if (pr.invTarget == 0) {
		myInvTable = -1;
		myInvSeq = 0;
		myInvTargetId = 0;
		myInvAge = 0.0f;
		myAccepting = true;
		myAccTable = table;
		myAccSeq = pr.invSeq;
		myAccTargetId = pr.id;
		myAccItem = item;
		myAccBo = bo;
		myAccMatchId = matchId;
		myAccPublicWait = true;
		myAccWaitAge = 0.0f;
		myMatchOpponentId = pr.id;
		myMatchTable = table;
		setOppLook(pr.body, pr.avatar);
		phase = LP_HALL;
		sendPresence(4);
		std::cout << "[联机大厅] 接受玩家 " << lanLobbyPlayerNo(pr.id) << " 的公开邀请（"
			<< table << " 号球台），等待对方确认…" << std::endl;
		return true;
	}
	return launchAcceptedMatch(pr, table, item, bo, matchId, pr.invSeq);
}

// 收到一条大厅状态
static void onPresence(const LanPresencePkt& p, uint32_t fromAddr, int fromSlot)
{
	if (p.magic != LAN_HALL_MAGIC || p.ver != (uint16_t)LAN_HALL_VER) return;
	if (p.playerId == myId) return;

	// 离开通知
	if (p.flags & LAN_FL_LEAVE) {
		removePeerById(p.playerId, "对方离开了大厅", true);
		return;
	}

	int idx = findPeerById(p.playerId);
	if (idx < 0) {
		// 远程：同一个座位换了新人，先把旧人清掉
		if (remoteBackend && fromSlot >= 0) {
			int old = findPeerBySlot(fromSlot);
			if (old >= 0) removePeerAt(old, "座位被新玩家接替", true);
		}
		if (peerCountActive() >= PEER_MAX) return;	// 房间最多 6 人，满了忽略
		for (int i = 0; i < PEER_MAX; i++) {
			if (!peers[i].present) { idx = i; break; }
		}
		if (idx < 0) return;
		peers[idx] = PeerState();
		peers[idx].present = true;
		peers[idx].id = p.playerId;
		peers[idx].remoteSlot = remoteBackend ? fromSlot : -1;
		peers[idx].ipAddr = fromAddr;
		if (remoteBackend) snprintf(peers[idx].ip, sizeof(peers[idx].ip), "远程房间");
		else if (fromAddr != 0) inet_ntop(AF_INET, (const void*)&fromAddr, peers[idx].ip, sizeof(peers[idx].ip));
		else snprintf(peers[idx].ip, sizeof(peers[idx].ip), "远程房间");
		peers[idx].rawPos = glm::vec3(p.x, 0.0f, p.z);
		peers[idx].pos = peers[idx].rawPos;
		peers[idx].yaw = p.yaw;
		peers[idx].shownYaw = p.yaw;
		std::cout << "[联机大厅] 玩家进入大厅：" << peers[idx].ip << "（id " << p.playerId
			<< "，现在 " << (peerCountActive() + 1) << " 人）" << std::endl;
	}
	PeerState& pr = peers[idx];
	if (!remoteBackend && fromAddr != 0) {
		pr.ipAddr = fromAddr;
		inet_ntop(AF_INET, (const void*)&fromAddr, pr.ip, sizeof(pr.ip));
		replyPeerAddr = fromAddr;		// 跨网段只填一端时，单播回到来源地址
	}
	pr.present = true;
	pr.lastSeen = 0.0f;
	pr.rawPos = glm::vec3(p.x, 0.0f, p.z);
	pr.yaw = p.yaw;
	pr.body = glm::vec3(p.bodyR / 255.0f, p.bodyG / 255.0f, p.bodyB / 255.0f);
	int av = (int)(p.avatar % 8);
	if (av < 0) av = 0;
	pr.avatar = av;
	{
		char rawNick[16];
		memcpy(rawNick, p.nick, 16);
		rawNick[15] = '\0';
		sanitizeNick(rawNick, pr.nick);
	}
	if (myMatchOpponentId == 0 || pr.id == myMatchOpponentId) {
		setOppLook(pr.body, pr.avatar);		// 对局里对手小人用他的颜色和头像（流程层取走后刷新）
	}
	pr.invTable = (p.inviteTable >= 0 && p.inviteTable <= 7) ? p.inviteTable : -1;
	pr.invSeq = p.inviteSeq;
	pr.invTarget = p.inviteTarget;
	pr.invMatchId = p.matchId;
	pr.invItem = p.inviteItem != 0;
	pr.invBo = (p.inviteBo == 1 || p.inviteBo == 3 || p.inviteBo == 5 || p.inviteBo == 7) ? p.inviteBo : 3;
	pr.accTable = (p.acceptTable >= 0 && p.acceptTable <= 7) ? p.acceptTable : -1;
	pr.accSeq = p.acceptSeq;
	pr.accTarget = p.acceptTarget;
	pr.acceptPending = (p.flags & LAN_FL_ACCEPT) != 0;
	pr.playing = (p.flags & LAN_FL_PLAYING) != 0;
	pr.playingTable = (pr.playing && p.myPlayingTable < 8) ? p.myPlayingTable : -1;
	pr.aiPractice = (p.flags & LAN_FL_AI) != 0;
}

static void pollRecv()
{
	if (remoteBackend) {
		NetHallPkt hp;
		int fromSlot = -1;
		while (netPollHall(hp, fromSlot)) {
			LanPresencePkt p;
			memset(&p, 0, sizeof(p));
			p.magic = LAN_HALL_MAGIC;
			p.ver = (uint16_t)LAN_HALL_VER;
			p.flags = hp.flags;
			p.playerId = hp.playerId;
			p.inviteTable = hp.inviteTable;
			p.inviteSeq = hp.inviteSeq;
			p.acceptTable = hp.acceptTable;
			p.acceptSeq = hp.acceptSeq;
			p.x = hp.x; p.z = hp.z; p.yaw = hp.yaw;
			p.bodyR = hp.bodyR; p.bodyG = hp.bodyG; p.bodyB = hp.bodyB;
			p.inviteTarget = hp.inviteTarget;
			p.acceptTarget = hp.acceptTarget;
			p.inviteItem = hp.inviteItem;
			p.inviteBo = hp.inviteBo;
			p.myPlaying = hp.myPlaying;
			p.myPlayingTable = hp.myPlayingTable;
			p.matchId = hp.matchId;
			p.avatar = hp.avatar;
			memcpy(p.nick, hp.nick, sizeof(p.nick));
			onPresence(p, 0, fromSlot);
		}
		return;
	}
	if (sock == INVALID_SOCKET) return;
	char buf[512];
	while (true) {
		sockaddr_in from;
		int fromLen = (int)sizeof(from);
		int n = recvfrom(sock, buf, (int)sizeof(buf), 0, (sockaddr*)&from, &fromLen);
		if (n <= 0) return;
		if (n < (int)sizeof(LanPresencePkt)) continue;
		LanPresencePkt p;
		memcpy(&p, buf, sizeof(p));
		onPresence(p, from.sin_addr.s_addr, -1);
	}
}

static float angDiff(float a, float b)
{
	float d = a - b;
	while (d > 180.0f) d -= 360.0f;
	while (d < -180.0f) d += 360.0f;
	return d;
}

#else	// NET_DISABLED

bool lanLobbyAvailable() { return false; }
bool lanLobbyEnter() { return false; }
bool lanLobbyEnterWithIP(const char*) { return false; }
bool lanLobbyEnterRemote() { return false; }
bool lanLobbyRemote() { return false; }
bool lanLobbyDirectTarget(char* out, int maxLen) { if (out != NULL && maxLen > 0) out[0] = '\0'; return false; }
bool lanLobbyDirectWaiting() { return false; }
void lanLobbyLeave() {}
bool lanLobbyActive() { return false; }
void lanLobbyUpdate(float) {}
int  lanLobbyPeerCount() { return 0; }
bool lanLobbyPeerAt(int, uint32_t&, glm::vec3&, float&, glm::vec3&, bool&, int&, bool&) { return false; }
bool lanLobbyPeerOnline() { return false; }
bool lanLobbyPeerPose(glm::vec3&, float&) { return false; }
bool lanLobbyPeerBody(glm::vec3&) { return false; }
int  lanLobbyRoomCount() { return 1; }
int  lanLobbyRoomMax() { return 6; }
int  lanLobbyPlayerNo(uint32_t) { return 1; }
uint32_t lanLobbyMyId() { return 0; }
bool lanLobbyPeerBusy(uint32_t) { return false; }
void lanLobbySetNickname(const char*) {}
const char* lanLobbyMyNickname() { return ""; }
const char* lanLobbyPeerNickname(uint32_t) { return ""; }
int  lanLobbyPeerAvatar(uint32_t) { return 0; }
int  lanLobbyInvite(int, uint32_t, bool, int) { return 0; }
int  lanLobbyInvite(int) { return 0; }
void lanLobbyCancelInvite() {}
int  lanLobbyMyInviteTable() { return -1; }
uint32_t lanLobbyMyInviteTarget() { return 0; }
int  lanLobbyMyInviteItem() { return 0; }
int  lanLobbyMyInviteBo() { return 3; }
bool lanLobbyIncomingInvite(uint32_t*, int*, bool*, int*) { return false; }
int  lanLobbyIncomingInviteCount() { return 0; }
bool lanLobbyIncomingInviteAt(int, uint32_t*, int*, bool*, int*, uint32_t*) { return false; }
int  lanLobbyPeerInviteTable() { return -1; }
bool lanLobbyAccept(int) { return false; }
bool lanLobbyAcceptFrom(uint32_t, int) { return false; }
bool lanLobbyPublicWait() { return false; }
bool lanLobbyActiveInvite(uint32_t&, int&, uint32_t&) { return false; }
bool lanLobbyActiveMatch(uint32_t&, uint32_t&, int&) { return false; }
bool lanLobbyConnecting() { return false; }
bool lanLobbyTakeStart(LobbyStartInfo&) { return false; }
int  lanLobbyPendingStart() { return -1; }
void lanLobbyOnMatchStarted(int) {}
void lanLobbyOnAiPracticeStarted() {}
void lanLobbyReturnToHall() { wantHallEnter = true; }

#endif

// ===========================================================================
// 对外接口（两种编译开关共用）
// ===========================================================================
#ifndef NET_DISABLED

bool lanLobbyAvailable() { return true; }

static bool enterLobbyInternal(const char* peerIP)
{
	if (active) lanLobbyLeave();
	remoteBackend = false;
	myRemoteSlot = -1;
	directPeerAddr = 0;
	replyPeerAddr = 0;
	directPeerText[0] = '\0';
	if (peerIP != NULL && peerIP[0] != '\0') {
		uint32_t addr = inet_addr(peerIP);
		if (addr != INADDR_NONE && addr != INADDR_ANY) {
			directPeerAddr = addr;
			snprintf(directPeerText, sizeof(directPeerText), "%s", peerIP);
		}
	}

	myId = randPlayerId();
	lanWsaUp();
	sock = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
	if (sock == INVALID_SOCKET) {
		std::cout << "[联机大厅] 广播 socket 创建失败，只能单机逛馆" << std::endl;
	}
	else {
		BOOL reuse = TRUE;
		setsockopt(sock, SOL_SOCKET, SO_REUSEADDR, (const char*)&reuse, sizeof(reuse));
		BOOL bc = TRUE;
		setsockopt(sock, SOL_SOCKET, SO_BROADCAST, (const char*)&bc, sizeof(bc));
		sockaddr_in a;
		memset(&a, 0, sizeof(a));
		a.sin_family = AF_INET;
		a.sin_addr.s_addr = INADDR_ANY;
		a.sin_port = htons(LAN_HALL_PORT);
		if (bind(sock, (sockaddr*)&a, sizeof(a)) != 0) {
			std::cout << "[联机大厅] 端口 " << LAN_HALL_PORT << " 绑定失败，只能单机逛馆" << std::endl;
			closesocket(sock);
			sock = INVALID_SOCKET;
		}
		else {
			u_long nb = 1;
			ioctlsocket(sock, FIONBIO, &nb);
		}
	}

	for (int i = 0; i < PEER_MAX; i++) peers[i] = PeerState();
	clearLocalInvites();
	myPlaying = false;
	myPlayingTable = -1;
	myAiPractice = false;
	myMatchOpponentId = 0;
	myMatchId = 0;
	myMatchTable = -1;
	phase = LP_HALL;
	active = true;
	sendTimer = 0.0f;
	buildBroadcastTargets();

	// 进馆（切 GS_HALL + hallWalkEnter）由流程层在 lanLobbyEnter 成功后完成
	sendPresence(3);

	std::cout << "[联机大厅] 已进入局域网大厅（id " << myId
		<< "，房间最多 6 人）。同一局域网里点「局域网联机」的人会出现在这座球馆" << std::endl;
	if (directPeerAddr != 0) {
		std::cout << "[联机大厅] IP 直连目标：" << directPeerText << std::endl;
	}
	return true;
}

bool lanLobbyEnter() { return enterLobbyInternal(NULL); }
bool lanLobbyEnterWithIP(const char* peerIP) { return enterLobbyInternal(peerIP); }

bool lanLobbyEnterRemote()
{
	if (!netRelayRoomOpen()) return false;
	if (active) lanLobbyLeave();
	if (sock != INVALID_SOCKET) { closesocket(sock); sock = INVALID_SOCKET; }

	remoteBackend = true;
	myRemoteSlot = netMySlot();
	directPeerAddr = 0;
	replyPeerAddr = 0;
	directPeerText[0] = '\0';
	myId = randPlayerId();

	for (int i = 0; i < PEER_MAX; i++) peers[i] = PeerState();
	clearLocalInvites();
	myPlaying = false;
	myPlayingTable = -1;
	myAiPractice = false;
	myMatchOpponentId = 0;
	myMatchId = 0;
	myMatchTable = -1;
	phase = LP_HALL;
	active = true;
	sendTimer = 0.0f;
	netSetLobbyMode(true);

	// 进馆由流程层在 lanLobbyEnterRemote 返回 true 后完成
	sendPresence(3);
	std::cout << "[远程联机] 已进入远程球馆大厅（座位 " << myRemoteSlot
		<< "，id " << myId << "，房间最多 6 人）。可等人加入，或直接选球台设模式开打" << std::endl;
	return true;
}

bool lanLobbyRemote() { return active && remoteBackend; }

bool lanLobbyDirectTarget(char* out, int maxLen)
{
	if (out != NULL && maxLen > 0) {
		if (directPeerText[0] != '\0') snprintf(out, (size_t)maxLen, "%s", directPeerText);
		else out[0] = '\0';
	}
	return directPeerText[0] != '\0';
}

bool lanLobbyDirectWaiting()
{
	return active && !remoteBackend && directPeerAddr != 0 && peerCountActive() == 0;
}

void lanLobbyLeave()
{
	// 离开大厅：清掉还没被流程层取走的事件，避免下次进馆误用旧状态
	wantHallEnter = false;
	wantLookApply = false;
	remoteLookDirty = false;
	if (!active && sock == INVALID_SOCKET && !remoteBackend) return;
	if (remoteBackend) {
		bool wasHost = netIsHost();
		sendLeave();
		if (netInMatch()) netEndMatchKeepSession();
		if (netStatusCode() != 0 || netInMatch()) netLeaveRoom();
		if (wasHost) serverHostShutdown();
		for (int i = 0; i < PEER_MAX; i++) peers[i] = PeerState();
		clearLocalInvites();
		myPlaying = false;
		myPlayingTable = -1;
		myAiPractice = false;
		myMatchOpponentId = 0;
		myMatchId = 0;
		directPeerAddr = 0;
		replyPeerAddr = 0;
		directPeerText[0] = '\0';
		remoteBackend = false;
		myRemoteSlot = -1;
		phase = LP_OFF;
		active = false;
		std::cout << "[远程联机] 已离开房间与球馆大厅" << std::endl;
		return;
	}
	sendLeave();
	if (netStatusCode() != 0 || netInMatch()) netShutdown();
	if (sock != INVALID_SOCKET) {
		closesocket(sock);
		sock = INVALID_SOCKET;
	}
	for (int i = 0; i < PEER_MAX; i++) peers[i] = PeerState();
	clearLocalInvites();
	myPlaying = false;
	myPlayingTable = -1;
	myAiPractice = false;
	myMatchOpponentId = 0;
	myMatchId = 0;
	directPeerAddr = 0;
	replyPeerAddr = 0;
	directPeerText[0] = '\0';
	phase = LP_OFF;
	active = false;
	std::cout << "[联机大厅] 已离开局域网大厅" << std::endl;
}

bool lanLobbyActive() { return active; }

// ---------------------------------------------------------------------------
// 房间人数 / 玩家编号
// ---------------------------------------------------------------------------
int lanLobbyRoomMax() { return ROOM_MAX; }

int lanLobbyRoomCount()
{
	if (!active) return 0;
	if (remoteBackend) {
		int n = netRoomMemberCount();
		if (n < 1) n = 1;
		if (n > ROOM_MAX) n = ROOM_MAX;
		return n;
	}
	int n = 1 + peerCountActive();
	if (n > ROOM_MAX) n = ROOM_MAX;
	return n;
}

int lanLobbyPeerCount() { return active ? peerCountActive() : 0; }

int lanLobbyPlayerNo(uint32_t id)
{
	if (!active) return 1;
	if (remoteBackend) {
		if (id == myId) return (myRemoteSlot >= 0) ? (myRemoteSlot + 1) : 1;
		int idx = findPeerById(id);
		if (idx >= 0 && peers[idx].remoteSlot >= 0) return peers[idx].remoteSlot + 1;
		return 1;
	}
	uint32_t ids[ROOM_MAX];
	int n = 0;
	ids[n++] = myId;
	for (int i = 0; i < PEER_MAX && n < ROOM_MAX; i++) {
		if (peers[i].present) ids[n++] = peers[i].id;
	}
	std::sort(ids, ids + n);
	for (int i = 0; i < n; i++) if (ids[i] == id) return i + 1;
	return 1;
}

uint32_t lanLobbyMyId() { return myId; }

bool lanLobbyPeerBusy(uint32_t id)
{
	int idx = findPeerById(id);
	return idx >= 0 && peerBusy(peers[idx]);
}

void lanLobbySetNickname(const char* name)
{
	char out[16];
	sanitizeNick(name, out);
	if (strcmp(out, myNick) == 0) return;
	memcpy(myNick, out, sizeof(myNick));
	if (active) sendPresence(2);
}

const char* lanLobbyMyNickname() { return myNick; }

const char* lanLobbyPeerNickname(uint32_t id)
{
	int idx = findPeerById(id);
	return (idx >= 0) ? peers[idx].nick : "";
}

int lanLobbyPeerAvatar(uint32_t id)
{
	int idx = findPeerById(id);
	return (idx >= 0) ? peers[idx].avatar : 0;
}

bool lanLobbyPeerAt(int idx, uint32_t& id, glm::vec3& pos, float& yawDeg, glm::vec3& body,
                    bool& busy, int& busyTable, bool& aiPractice)
{
	if (!active) return false;
	int k = 0;
	for (int i = 0; i < PEER_MAX; i++) {
		if (!peers[i].present) continue;
		if (k != idx) { k++; continue; }
		id = peers[i].id;
		pos = peers[i].pos;
		yawDeg = peers[i].shownYaw;
		body = peers[i].body;
		busy = peerBusy(peers[i]);
		busyTable = peers[i].playing ? peers[i].playingTable : -1;
		aiPractice = peers[i].aiPractice;
		return true;
	}
	return false;
}

bool lanLobbyPeerOnline() { return active && peerCountActive() > 0; }

bool lanLobbyPeerPose(glm::vec3& pos, float& yawDeg)
{
	if (!active) return false;
	for (int i = 0; i < PEER_MAX; i++) {
		if (!peers[i].present) continue;
		pos = peers[i].pos;
		yawDeg = peers[i].shownYaw;
		return true;
	}
	return false;
}

bool lanLobbyPeerBody(glm::vec3& color)
{
	if (!active) return false;
	for (int i = 0; i < PEER_MAX; i++) {
		if (!peers[i].present) continue;
		color = peers[i].body;
		return true;
	}
	return false;
}

// ---------------------------------------------------------------------------
// 邀请 / 接受
// ---------------------------------------------------------------------------
int lanLobbyInvite(int table, uint32_t targetId, bool itemMode, int bo)
{
	if (!active || phase != LP_HALL || localBusy() || myAccPublicWait) return 0;
	if (table < 0 || table > 7) return 0;
	if (bo != 1 && bo != 3 && bo != 5 && bo != 7) bo = 3;
	if (targetId == 0) {
		// 公开邀请：房间里至少有一个空闲的其他玩家才发得出去
		bool anyIdle = false;
		for (int i = 0; i < PEER_MAX; i++) {
			if (peers[i].present && !peerBusy(peers[i])) { anyIdle = true; break; }
		}
		if (!anyIdle) return 0;
	}
	else {
		int idx = findPeerById(targetId);
		if (idx < 0 || peerBusy(peers[idx])) return 0;
	}
	if (myInvTable == table && myInvTargetId == targetId && myInvItem == itemMode && myInvBo == bo) return 1;

	clearMyAccept();
	myInvTable = table;
	myInvSeq++;
	if (myInvSeq == 0) myInvSeq = 1;
	myInvTargetId = targetId;
	myInvItem = itemMode;
	myInvBo = bo;
	myInvMatchId = (myId ^ (++matchSeqCounter * 2654435761u) ^ 0x9E3779B9u) | 1u;
	if (myInvMatchId == 0) myInvMatchId = 1u;
	myInvAge = 0.0f;
	pendingValid = false;
	confirmTable = -1;
	confirmOppId = 0;
	phase = LP_HALL;
	sendPresence(4);
	if (targetId == 0) {
		std::cout << "[联机大厅] 在 " << table << " 号球台公开邀请任意空闲玩家（"
			<< (itemMode ? "道具赛" : "经典模式") << "，BO" << bo << "）" << std::endl;
	}
	else {
		std::cout << "[联机大厅] 在 " << table << " 号球台向玩家 " << lanLobbyPlayerNo(targetId)
			<< " 发出邀请（" << (itemMode ? "道具赛" : "经典模式") << "，BO" << bo << "）" << std::endl;
	}
	return 1;
}

int lanLobbyInvite(int table)
{
	for (int i = 0; i < PEER_MAX; i++) {
		if (peers[i].present && !peerBusy(peers[i])) {
			return lanLobbyInvite(table, peers[i].id, itemMode != 0, (matchBestOf == 1 || matchBestOf == 3 || matchBestOf == 5 || matchBestOf == 7) ? matchBestOf : 3);
		}
	}
	return 0;
}

void lanLobbyCancelInvite()
{
	if (!active) return;
	if (myInvTable >= 0) {
		myInvTable = -1;
		myInvSeq = 0;
		myInvTargetId = 0;
		myInvAge = 0.0f;
		sendPresence(3);
	}
}

int lanLobbyMyInviteTable() { return (active && myInvTable >= 0) ? myInvTable : -1; }
uint32_t lanLobbyMyInviteTarget() { return (active && myInvTable >= 0) ? myInvTargetId : 0; }
int lanLobbyMyInviteItem() { return myInvItem ? 1 : 0; }
int lanLobbyMyInviteBo() { return myInvBo; }

static int collectIncomingInvites(int idxs[PEER_MAX])
{
	if (!active || phase != LP_HALL || localBusy() || myAccPublicWait) return 0;
	int n = 0;
	// 先列点名邀请我的，再列公开邀请（列表顺序更符合直觉）
	for (int pass = 0; pass < 2; pass++) {
		for (int i = 0; i < PEER_MAX; i++) {
			const PeerState& pr = peers[i];
			if (!pr.present) continue;
			if (pr.invTable < 0 || pr.invTable > 7) continue;
			bool targeted = (pr.invTarget == myId);
			bool pub = (pr.invTarget == 0);
			if (!targeted && !pub) continue;
			if ((pass == 0) != targeted) continue;
			if (peerBusy(pr)) continue;
			idxs[n++] = i;
		}
	}
	return n;
}

int lanLobbyIncomingInviteCount()
{
	int idxs[PEER_MAX];
	return collectIncomingInvites(idxs);
}

bool lanLobbyIncomingInviteAt(int idx, uint32_t* fromId, int* table, bool* itemMode, int* bo,
                              uint32_t* targetId)
{
	int idxs[PEER_MAX];
	int n = collectIncomingInvites(idxs);
	if (idx < 0 || idx >= n) return false;
	const PeerState& pr = peers[idxs[idx]];
	if (fromId) *fromId = pr.id;
	if (table) *table = pr.invTable;
	if (itemMode) *itemMode = pr.invItem;
	if (bo) *bo = pr.invBo;
	if (targetId) *targetId = pr.invTarget;
	return true;
}

bool lanLobbyIncomingInvite(uint32_t* fromId, int* table, bool* itemMode, int* bo)
{
	return lanLobbyIncomingInviteAt(0, fromId, table, itemMode, bo, NULL);
}

int lanLobbyPeerInviteTable()
{
	int t = -1;
	if (lanLobbyIncomingInvite(NULL, &t, NULL, NULL)) return t;
	return -1;
}

bool lanLobbyAccept(int table)
{
	uint32_t fromId = 0;
	int invTable = -1;
	bool item = false;
	int bo = 3;
	if (!lanLobbyIncomingInvite(&fromId, &invTable, &item, &bo)) return false;
	if (table >= 0 && table != invTable) return false;
	return lanLobbyAcceptFrom(fromId, table);
}

bool lanLobbyAcceptFrom(uint32_t fromId, int table)
{
	int idx = findPeerById(fromId);
	if (idx < 0) return false;
	if (table >= 0 && table != peers[idx].invTable) return false;
	return doAcceptPeer(peers[idx]);
}

bool lanLobbyPublicWait() { return active && myAccPublicWait; }

bool lanLobbyActiveInvite(uint32_t& fromId, int& table, uint32_t& targetId)
{
	if (!active) return false;
	if (myInvTable >= 0 && !localBusy()) {
		fromId = myId;
		table = myInvTable;
		targetId = myInvTargetId;
		return true;
	}
	for (int i = 0; i < PEER_MAX; i++) {
		PeerState& pr = peers[i];
		if (!pr.present || pr.invTable < 0 || pr.invTable > 7) continue;
		if (peerBusy(pr)) continue;
		fromId = pr.id;
		table = pr.invTable;
		targetId = pr.invTarget;
		return true;
	}
	return false;
}

bool lanLobbyActiveMatch(uint32_t& aId, uint32_t& bId, int& table)
{
	if (!active) return false;
	// 自己正在对局：找出同一个球台上的另一个人
	if (myPlaying && myPlayingTable >= 0) {
		for (int i = 0; i < PEER_MAX; i++) {
			if (peers[i].present && peers[i].playing && peers[i].playingTable == myPlayingTable) {
				aId = myId; bId = peers[i].id; table = myPlayingTable;
				return true;
			}
		}
	}
	for (int i = 0; i < PEER_MAX; i++) {
		if (!peers[i].present || !peers[i].playing || peers[i].playingTable < 0) continue;
		for (int j = i + 1; j < PEER_MAX; j++) {
			if (peers[j].present && peers[j].playing && peers[j].playingTable == peers[i].playingTable) {
				aId = peers[i].id; bId = peers[j].id; table = peers[i].playingTable;
				return true;
			}
		}
	}
	return false;
}

bool lanLobbyConnecting() { return active && (phase == LP_CONNECTING || phase == LP_STARTING); }

bool lanLobbyTakeStart(LobbyStartInfo& out)
{
	if (!pendingValid) return false;
	out = pendingInfo;
	pendingValid = false;
	myMatchId = pendingInfo.matchId;		// 之后大厅广播里带本场对局号
	return true;
}

int lanLobbyPendingStart()
{
	if (!pendingValid) return -1;
	int t = pendingInfo.table;
	pendingValid = false;
	return t;
}

// ---------------------------------------------------------------------------
// 每帧推进
// ---------------------------------------------------------------------------
void lanLobbyUpdate(float dt)
{
	if (!active) return;
	if (dt < 0.0f) dt = 0.0f;
	if (dt > 0.2f) dt = 0.2f;

	pollRecv();

	// 远程：TCP 房间成员表是权威，某个座位没人了立即清掉；房主/客机独自进馆期间状态还没到 2
	if (remoteBackend) {
		for (int i = PEER_MAX - 1; i >= 0; i--) {
			if (!peers[i].present) continue;
			if (peers[i].remoteSlot >= 0 && !netSlotPresent(peers[i].remoteSlot)) {
				removePeerAt(i, "对方已离开房间", true);
			}
		}
	}

	// 局域网超时 / 位置平滑
	for (int i = 0; i < PEER_MAX; i++) {
		PeerState& pr = peers[i];
		if (!pr.present) continue;
		pr.lastSeen += dt;
		if (!remoteBackend && pr.lastSeen > 2.5f) {
			removePeerAt(i, "长时间没有广播（掉线）", true);
			i--;
			continue;
		}
		// 位置平滑
		const float k = 1.0f - expf(-14.0f * dt);
		pr.pos.x += (pr.rawPos.x - pr.pos.x) * k;
		pr.pos.z += (pr.rawPos.z - pr.pos.z) * k;
		pr.pos.y = 0.0f;
		int targetYaw = (int)(pr.yaw + (pr.yaw >= 0.0f ? 180.0f : -180.0f));
		(void)targetYaw;
		float d = angDiff(pr.yaw, pr.shownYaw);
		pr.shownYaw += d * (1.0f - expf(-16.0f * dt));
	}

	// 对局中：对手先回球馆（仍留在房间）→ 本机也自动回球馆，别停在已经空了的球台前
	if (phase == LP_MATCH && myPlaying && myMatchOpponentId != 0) {
		int oi = findPeerById(myMatchOpponentId);
		if (oi >= 0 && peers[oi].playing) {
			matchPeerSeenPlaying = true;
			matchPeerGrace = 0.0f;
		}
		else if (oi >= 0) {
			matchPeerGrace += dt;
			float limit = matchPeerSeenPlaying ? 1.8f : 12.0f;	// 对方还没开局时别因慢帧误退
			if (matchPeerGrace > limit) {
				std::cout << "[联机大厅] 对手已离开球台，自动回到球馆大厅（房间继续）" << std::endl;
				if (remoteBackend) {
					if (netInMatch()) netEndMatchKeepSession();
				}
				else if (netStatusCode() != 0 || netLanMode()) {
					netShutdown();
				}
				breakLocalMatchForPeer();
				return;
			}
		}
	}

	// 阶段推进
	if (phase == LP_HALL) {
		// ---- 公开邀请：我已经点了接受，等发起人确认选中我 ----
		if (myAccPublicWait) {
			myAccWaitAge += dt;
			int vi = findPeerById(myAccTargetId);
			bool cleared = false;
			if (vi < 0) {
				std::cout << "[联机大厅] 发出公开邀请的玩家已离开，取消接受" << std::endl;
				clearMyAccept();
				sendPresence(3);
				cleared = true;
			}
			else {
				PeerState pr = peers[vi];
				bool chosenMe = pr.acceptPending && pr.accTarget == myId &&
					pr.accTable == myAccTable && pr.accSeq == myAccSeq;
				if (chosenMe) {
					int table = myAccTable;
					bool item = myAccItem;
					int bo = myAccBo;
					uint32_t matchId = myAccMatchId;
					uint32_t seq = myAccSeq;
					std::cout << "[联机大厅] 公开邀请被发起人确认，准备在 " << table << " 号球台开局" << std::endl;
					if (!launchAcceptedMatch(pr, table, item, bo, matchId, seq)) {
						clearMyAccept();
						sendPresence(3);
					}
				}
				else {
					bool inviteAlive = (pr.invTable == myAccTable && pr.invSeq == myAccSeq && !peerBusy(pr));
					bool chosenOther = pr.acceptPending && pr.accTarget != myId &&
						pr.accTable == myAccTable && pr.accSeq == myAccSeq;
					if (chosenOther || peerBusy(pr) || !inviteAlive || myAccWaitAge > 5.0f) {
						std::cout << "[联机大厅] 公开邀请已由其他玩家接受（或已取消），回到大厅等待" << std::endl;
						clearMyAccept();
						sendPresence(3);
						cleared = true;
					}
				}
			}
			(void)cleared;
		}

		// ---- 我发出的邀请：目标离开 / 忙碌 / 超时 → 取消 ----
		if (phase == LP_HALL && myInvTable >= 0) {
			myInvAge += dt;
			int idx = -1;
			if (myInvTargetId == 0) {
				// 公开邀请：谁先广播「接受」就选谁（多人同时接受也只会有一人成功）
				for (int i = 0; i < PEER_MAX; i++) {
					const PeerState& pr = peers[i];
					if (!pr.present || peerBusy(pr)) continue;
					if (pr.acceptPending && pr.accTable == myInvTable &&
						pr.accSeq == myInvSeq && pr.accTarget == myId) {
						idx = i;
						break;
					}
				}
			}
			else {
				int ti = findPeerById(myInvTargetId);
				if (ti >= 0 && peers[ti].acceptPending && peers[ti].accTable == myInvTable &&
					peers[ti].accSeq == myInvSeq && peers[ti].accTarget == myId) {
					idx = ti;
				}
			}
			// 先看是否有人接受：接受方会马上广播 / 开局，不能先用 peerBusy 判成「在忙」把接受取消掉
			bool accepted = (idx >= 0);
			if (accepted) {
				// 有人接受了我的邀请：我也开始确认并进开局流程
				PeerState opp = peers[idx];
				int table = myInvTable;
				bool item = myInvItem;
				int bo = myInvBo;
				uint32_t matchId = myInvMatchId;
				bool wasPublic = (myInvTargetId == 0);
				myInvTable = -1;
				myInvSeq = 0;
				myInvTargetId = 0;
				myInvAge = 0.0f;
				myAccepting = true;
				myAccTable = table;
				myAccSeq = opp.accSeq;
				myAccTargetId = opp.id;
				myAccItem = item;
				myAccBo = bo;
				myAccMatchId = matchId;
				myAccPublicWait = false;
				myAccWaitAge = 0.0f;
				myMatchOpponentId = opp.id;
				myMatchTable = table;
				setOppLook(opp.body, opp.avatar);
				if (remoteBackend) {
					confirmTable = table;
					confirmOppId = opp.id;
					confirmItem = item;
					confirmBo = bo;
					confirmMatchId = matchId;
					setupPendingRemote(table, item, bo, matchId, opp);
					phase = LP_STARTING;
					sendPresence(4);
					std::cout << "[远程联机] " << (wasPublic ? "玩家 " : "玩家 ")
						<< lanLobbyPlayerNo(opp.id) << " 接受了邀请，在 "
						<< table << " 号球台准备开打（" << (item ? "道具赛" : "经典模式") << "，BO" << bo << "）" << std::endl;
				}
				else {
					beginLanConnect(table, opp, item, bo, matchId);
				}
			}
			else {
				bool cancel = false;
				if (myInvTargetId != 0) {
					int ti = findPeerById(myInvTargetId);
					cancel = (ti < 0 || peerBusy(peers[ti]) || myInvAge > 30.0f || localBusy());
				}
				else {
					cancel = (myInvAge > 30.0f || localBusy());
				}
				if (cancel) {
					if (myInvAge > 30.0f) std::cout << "[联机大厅] 邀请超时，已取消" << std::endl;
					myInvTable = -1;
					myInvSeq = 0;
					myInvTargetId = 0;
					myInvAge = 0.0f;
					sendPresence(3);
				}
			}
		}
	}
	else if (phase == LP_CONNECTING) {
		connectWait += dt;
		if (netStatusCode() == 0 || netStatusCode() == 3) {
			std::cout << "[联机大厅] 连接中断，回到大厅" << std::endl;
			if (netStatusCode() != 0) netShutdown();
			confirmTable = -1;
			confirmOppId = 0;
			pendingValid = false;
			phase = LP_HALL;
			clearMyAccept();
			myMatchOpponentId = 0;
			connectWait = 0.0f;
			sendPresence(4);
		}
		else {
			int rt = netLanReadyTable();
			if (rt >= 0) {
				setupPendingLan(rt, confirmItem, confirmBo, confirmMatchId, confirmOppId);
				phase = LP_STARTING;
				sendPresence(4);
				std::cout << "[联机大厅] 握手完成，准备在 " << rt << " 号球台开局" << std::endl;
			}
			else if (connectWait > 12.0f) {
				std::cout << "[联机大厅] 握手超时，回到大厅" << std::endl;
				netShutdown();
				confirmTable = -1;
				confirmOppId = 0;
				pendingValid = false;
				phase = LP_HALL;
				clearMyAccept();
				myMatchOpponentId = 0;
				connectWait = 0.0f;
				sendPresence(4);
			}
		}
	}
	// LP_STARTING：等主循环取走 pending 开局，不重复发送

	// 定时广播位置 / 状态
	sendTimer += dt;
	float interval = (phase == LP_MATCH) ? 0.08f : 0.06f;
	if (sendTimer >= interval) {
		sendTimer = 0.0f;
		sendPresence(1);
	}
}

// ---------------------------------------------------------------------------
// 状态变化通知
// ---------------------------------------------------------------------------
void lanLobbyOnMatchStarted(int table)
{
	if (!active) return;
	myPlaying = true;
	myPlayingTable = table;
	myAiPractice = false;
	phase = LP_MATCH;
	myInvTable = -1;
	myInvSeq = 0;
	myInvTargetId = 0;
	myInvAge = 0.0f;
	pendingValid = false;
	// 注意：保留 myAccepting / myAcc*（对局期间继续广播，保证邀请方不会漏掉接受包）
	myMatchTable = table;
	resetMatchPeerGrace();
	sendPresence(4);
}

void lanLobbyOnAiPracticeStarted()
{
	if (!active) return;
	myAiPractice = true;
	myInvTable = -1;
	myInvSeq = 0;
	myInvTargetId = 0;
	myInvAge = 0.0f;
	clearMyAccept();
	pendingValid = false;
	sendPresence(4);
}

void lanLobbyReturnToHall()
{
	if (!active) return;

	if (remoteBackend) {
		if (netInMatch()) netEndMatchKeepSession();
	}
	else {
		if (netStatusCode() != 0 || netLanMode()) netShutdown();
	}

	myPlaying = false;
	myPlayingTable = -1;
	myAiPractice = false;
	myMatchOpponentId = 0;
	myMatchId = 0;
	myMatchTable = -1;
	myInvTable = -1;
	myInvSeq = 0;
	myInvTargetId = 0;
	myInvAge = 0.0f;
	clearMyAccept();
	confirmTable = -1;
	confirmOppId = 0;
	pendingValid = false;
	connectWait = 0.0f;
	phase = LP_HALL;
	sendTimer = 0.0f;
	resetMatchPeerGrace();

	// 请流程层切回球馆（保留房间连接）；大厅自己不再直接调 hallWalkEnter
	wantHallEnter = true;
	sendPresence(4);
	std::cout << "[联机大厅] 已回到球馆大厅（仍在原房间，可重新选台设模式）" << std::endl;
}

#endif	// NET_DISABLED