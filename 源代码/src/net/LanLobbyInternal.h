// ===========================================================================
// net/LanLobbyInternal.h —— 联机球馆大厅模块「内部」共享头（只给 net/LanLobby*.cpp 用）
//
// 原 net/LanLobby.cpp（约 1600 行，局域网 UDP / 远程 TCP 共用一套大厅状态机）按职责拆为：
//   net/LanLobby.cpp       对外接口：进入 / 离开大厅、房间成员查询、邀请与接受、重赛等待
//   net/LanLobbyNet.cpp    网络层：UDP 套接字、广播目标、在线包收发、onPresence、pollRecv
//   net/LanLobbyMatch.cpp  对局衔接：握手 / 开局 / 掉线宽限，以及每帧推进 lanLobbyUpdate 与流程钩子
// 本头集中放置三块之间共享的大厅私有状态（extern 声明）、协议结构与包、内部函数原型；
// 对外接口仍然只由 net/LanLobby.h 声明。
// ===========================================================================
#pragma once

#ifndef NET_DISABLED

// 大厅广播端口（和扫描房间的 45680、打球的 45678 错开）
#define LAN_HALL_PORT    45682
#define LAN_HALL_MAGIC   0x50414C50u		// "PLAP"
#define LAN_HALL_VER     4			// 4：6 人房 + 公开邀请 + 昵称/头像同步
#define NICK_MAX         12
#define LAN_MAX_TARGETS  8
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

// ---- 共享状态（定义在 net/LanLobby.cpp）----
extern float       locX;
extern float       locZ;
extern float       locYaw;
extern glm::vec3   locBody;
extern int         locAvatar;
extern bool        wantHallEnter;
extern bool        wantLookApply;
extern bool        remoteLookDirty;
extern glm::vec3   remoteBody;
extern int         remoteAvatar;

extern bool        active;
extern bool        remoteBackend;
extern LanPhase    phase;
extern SOCKET      sock;
extern uint32_t    myId;
extern int         myRemoteSlot;
extern float       sendTimer;
extern char        myNick[16];

extern uint32_t    matchSeqCounter;
extern int         myInvTable;
extern uint32_t    myInvSeq;
extern uint32_t    myInvTargetId;
extern bool        myInvItem;
extern int         myInvBo;
extern uint32_t    myInvMatchId;
extern float       myInvAge;
extern bool        myAccepting;
extern int         myAccTable;
extern uint32_t    myAccSeq;
extern uint32_t    myAccTargetId;
extern bool        myAccItem;
extern int         myAccBo;
extern uint32_t    myAccMatchId;
extern bool        myAccPublicWait;
extern float       myAccWaitAge;
extern bool        myPlaying;
extern int         myPlayingTable;
extern bool        myAiPractice;
extern uint32_t    myMatchOpponentId;
extern uint32_t    myMatchId;
extern int         myMatchTable;
extern int         confirmTable;
extern uint32_t    confirmOppId;
extern bool        confirmItem;
extern int         confirmBo;
extern uint32_t    confirmMatchId;
extern bool        pendingValid;
extern LobbyStartInfo pendingInfo;
extern float       connectWait;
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
extern PeerState   peers[PEER_MAX];

extern sockaddr_in bcastTarget[LAN_MAX_TARGETS];
extern int         bcastCount;
extern uint32_t    directPeerAddr;
extern uint32_t    replyPeerAddr;
extern char        directPeerText[32];

extern float       matchPeerGrace;
extern bool        matchPeerSeenPlaying;

// ---- 内部函数（跨文件复用）----
void setOppLook(const glm::vec3& body, int avatar);
void sanitizeNick(const char* src, char out[16]);
void lanWsaUp();
void addBcastTarget(const sockaddr_in& to);
void buildBroadcastTargets();
void sendToUcast(const void* data, int len, uint32_t addr);
uint32_t randPlayerId();
int peerCountActive();
int findPeerById(uint32_t id);
int findPeerBySlot(int slot);
bool peerBusy(const PeerState& p);
bool localBusy();
void sendPresence(int copies);
void sendLeave();
void clearMyAccept();
void clearLocalInvites();
void resetMatchPeerGrace();
void breakLocalMatchForPeer();
void removePeerAt(int idx, const char* why, bool notifyMatch);
void removePeerById(uint32_t id, const char* why, bool notifyMatch);
bool isLanHostRole(uint32_t otherId);
void setupPendingRemote(int table, bool item, int bo, uint32_t matchId, const PeerState& opp);
void setupPendingLan(int table, bool item, int bo, uint32_t matchId, uint32_t oppId);
void beginLanConnect(int table, const PeerState& opp, bool item, int bo, uint32_t matchId);
bool launchAcceptedMatch(const PeerState& pr, int table, bool item, int bo, uint32_t matchId, uint32_t seq);
bool doAcceptPeer(const PeerState& pr);
void onPresence(const LanPresencePkt& p, uint32_t fromAddr, int fromSlot);
void pollRecv();
float angDiff(float a, float b);
void lanLobbyUpdate(float);
void lanLobbyOnMatchStarted(int);
void lanLobbyOnAiPracticeStarted();
void lanLobbyReturnToHall();

#endif
