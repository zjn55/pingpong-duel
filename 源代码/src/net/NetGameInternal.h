// ===========================================================================
// net/NetGameInternal.h —— 联机上层模块「内部」共享头（只给 net/NetGame*.cpp 用）
//
// 原 net/NetGame.cpp（约 2500 行，联机上层：会话生命周期 / 远程房间 / 对局同步 / 网络扫描）
// 按职责拆为：
//   net/NetGame.cpp      会话生命周期与共享状态定义：建/关会话、局域网直连、大厅基础查询、每帧 netPoll、本地 IP/提示
//   net/NetGameRoom.cpp  远程服务器房间与大厅桥接：建房/进房、成员表与轮换、房间查询、大厅包收发、开局入口
//   net/NetGameSync.cpp  对局同步：输入上送与解码、快照发送与应用、客机本地球模拟、bot 驱动、每帧 netStep、重赛
//   net/NetGameScan.cpp  网络发现与诊断：本机 IPv4 枚举、局域网找房扫描、远程房间列表
// 本头放三处共享的会话状态（extern 声明）与跨文件内部函数原型；
// 对外接口仍只由 net/NetGame.h 声明。
// ===========================================================================
#pragma once
#include "NetGame.h"
#include "NetNull.h"
#include "../game/Ball.h"
#include <deque>
#include <vector>

// ---- 会话 / 房间 / 同步共享状态（定义在 net/NetGame.cpp）----
extern NetNull gNull;
extern INetSession* gNet;
extern int  gLocalSide;
extern bool gIsHost;
extern bool gInMatch;
extern int  gMySlot;
extern int  gPlaySide[2];
extern int  gMyPlaySide;
extern bool gAmPlaying;
extern uint8_t gBo;
extern uint8_t gPhase;
extern int  gBench[NET_MAX_MEMBERS];
extern int  gBenchCount;
extern NetMemberInfo gRoomMem[NET_MAX_MEMBERS];
extern int  gRoomCount;
extern uint8_t gMemberLook[NET_MAX_MEMBERS][8];
extern bool gMemberLookOk[NET_MAX_MEMBERS];
extern float gRotateT;
extern bool gOverHandled;
// 赛末「再来一局」的商量状态（原定义在 NetGame.cpp，拆文件后放进内部头供多文件共用）
enum NetRematchState
{
	NR_NONE = 0,		// 没有正在商量的重赛
	NR_WAIT,			// 我已经发了请求，等对面同意
	NR_ASK,				// 对面发了请求，等我回答
	NR_DECLINED,		// 对面拒绝了（只显示一会儿，之后回到 NONE）
	NR_GONE				// 对面离开了房间（由主循环接手：关会话 + 回主菜单）
};
extern int   gRematch;
extern float gRematchT;
extern bool  gPeerGone;
extern bool  gRematchBot;
extern float gRematchBotT;
extern int   gStartCount;
extern uint32_t gClientFrame;
extern uint32_t gSlotTick[NET_MAX_MEMBERS];
extern bool gLobbyMode;
extern bool gMatchHost;
extern uint32_t gMatchId;
extern int gMatchOpponentSlot;
extern bool gLanCfgItem;
extern int  gLanCfgBo;
extern uint32_t gLanCfgMatchId;
extern double gAccum;
extern float  gPrevHitter;
extern uint8_t gRemoteLook[8];
extern bool   gPrevBounce[2];
extern int    gPrevScoreP;
extern int    gPrevScoreAI;
extern std::deque<uint8_t> gServeQ;
extern std::deque<uint8_t> gSwingQ;
extern std::deque<NetInput> gUdpInQ;
extern NetInput gUdpLastIn;
extern bool gUdpHasLastIn;
extern int    gPrevItemSfx;
extern uint32_t gSnapTick;
extern uint32_t gHostTick;
extern BallLaunchRecord gPendingLaunch;
extern uint32_t gPendingLaunchTick;
extern uint32_t gClientLaunchSeq;
extern uint32_t gClientBallTick;
extern uint32_t gClientLastSnapTick;
extern bool     gClientBallSimOn;
extern uint32_t gClientBallCorrections;
extern uint32_t gClientBallSteps;
extern uint32_t gClientOwnSnaps;
extern float    gClientMoveAccum;
extern int      gClientLastMx;
extern int      gClientLastMz;
extern bool     gClientPrevHeld;
extern bool gBot;
extern bool gQuit;
extern int  gAutoExitFrames;
extern int  gSnapCount;
extern bool gLanSession;
extern int  gLanTable;
extern NetInput gUdpLastIn;
extern bool gUdpHasLastIn;

// ---- 跨文件内部函数（原 NetGame.cpp 中的 static 函数）----
bool adapterIsVirtual(const PIP_ADAPTER_ADDRESSES p);
int netLocalIPv4Info(NetLocalIP* out, int maxCount);
int netLocalIPv4(char out[][32], int maxCount);
void printLocalIPs();
void scanWsaUp();
void scanSocketsClose();
void scanEarOpen();
void scanEarPump();
void netScanStart(float seconds);
bool scanSameSubnet(const char* x, const char* y);
void netScanPump();
bool netScanRunning();
int  netScanCount();
const char* netScanIP(int i);
int  netScanMode(int i);
int  netScanBo(int i);
int  netScanPlayers(int i);
bool relayRecvAll(SOCKET s, char* buf, int need);
int netRelayListRooms(const char* addr, float timeoutSec);
int  netRelayListCount();
const char* netRelayListCode(int i);
int  netRelayListBo(int i);
int  netRelayListPlayers(int i);
int  netRelayListMode(int i);
bool netBeginServerHost(const char* serverAddr, int bo);
bool netBeginServerJoin(const char* serverAddr, const char* roomCode);
const char* netRoomCode();
int netServerErrorKind();
void syncLocalRole();
void hostRebuildSeats();
void hostBroadcastRoom();
void hostRotateAfterMatch();
int netMySlot();
int netLocalPlaySide();
bool netAmPlaying();
int netRoomBo();
int netRoomPhase();
int netRoomMemberCount();
bool netRoomMemberAt(int idx, NetMemberInfo& out);
int netRttMs();
void netLeaveRoom();
bool netServerMode();
void netSendHall(const NetHallPkt& p);
bool netPollHall(NetHallPkt& out, int& fromSlot);
void netSendHallBack();
bool netTakeHallBack();
void netEndMatchKeepSession();
int netStatusCode();
bool netReady();
int netLocalSide();
bool netIsHost();
const char* netIPHint();
void startMatchCore(bool keepTcpStream);
void netBeginMatchNow();
void netSetLobbyMode(bool on);
bool netLobbyMode();
bool netRelayRoomOpen();
void netBeginLobbyMatch(int item, int bo, int authoritySlot, int opponentSlot, uint32_t matchId);
void netSetLanMatchConfig(bool item, int bo, uint32_t matchId);
bool netIsMatchHost();
uint32_t netMatchId();
bool netSlotPresent(int slot);
void netRequestStart();
int netRematchState();
float netRematchTimer();
bool netTakePeerGone();
void netSetRematchBot(bool on);
void netDebugRematch(int st, float t);
bool netRematchEnter();
void netRematchAnswer(bool yes);
void netRematchCancel();
void netPushServe(int zone, int tier);
void netPushSwing(int tier, int zone, int action, int timingCode);
void decodeServeInput(int code, int& zone, int& tier);
void decodeSwingInput(int code, int& action, int& zone, int& tier, int& timingCode);
float timingOffsetFromCode(int timingCode);
NetInput captureLocal();
void adoptRemoteLook(const uint8_t look[8]);
void applyRemoteInputs();
void pumpUdpInputs();
void applyUdpTickInput();
void sendSnapshot(float dt);
void copySnapshotBall(const NetBallSnap& b);
void stepClientBallTicks(uint32_t count);
void simulateClientBall(const NetSnapshotPkt& p);
void applySnapshot(const NetSnapshotPkt& p);
void botDriveHost(float dt);
NetInput botInputClient();
void rematchBotStep(float dt);
void netStep(float dt);
void netSetBot(bool on);
void netSetAutoExitFrames(int n);
bool netShouldQuit();
void netSetPeerIP(const char*);
