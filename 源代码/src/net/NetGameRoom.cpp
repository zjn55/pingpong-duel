// ===========================================================================
// net/NetGameRoom.cpp —— 联机上层：远程服务器房间与大厅桥接
//
// 负责：中继服务器建房 / 进房 / 房间号与错误码、房间成员表与到场重建、赛后轮换、
// 角色同步（syncLocalRole）、房间查询（座位 / 人数 / 延迟 / 阶段）、离开房间、
// 大厅模式与大厅包收发、对局结束保留会话、开局入口（startMatchCore / netBeginMatchNow /
// netBeginLobbyMatch / netRequestStart）、比赛参数配置与对局编号。
// 共享状态定义在 net/NetGame.cpp，声明见 net/NetGameInternal.h；对外接口由 net/NetGame.h 声明。
// ===========================================================================
#include "NetGame.h"
#include "NetNull.h"

#ifndef NET_DISABLED
// 先上 Windows 网络栈：换适配器信息要 GetAdaptersAddresses，它要求 winsock2.h 在 windows.h 之前
#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
#include <iphlpapi.h>
#include <cstdlib>
#endif

#ifndef NET_DISABLED
#include "NetUdp.h"
#include "NetTcp.h"		// 服务器联机（中继 + 房间号）：ngrok 转发 TCP 用得上
#endif

#include "Angel.h"
#include "../core/Globals.h"
#include "../game/Match.h"
#include "../game/Ball.h"
#include "../game/Appearance.h"
#include "../world/Person.h"
#include "../world/Scoreboard.h"
#include "../audio/Audio.h"

#include <deque>
#include <vector>
#include <cstdio>
#include <cstring>
#include <cmath>
#include <iostream>

#include "NetGameInternal.h"

// ---------------------------------------------------------------------------
// 服务器联机（走中继 + 房间号，ngrok 也能用）
// 为什么单独两条：UDP 那条是「直接连对方 IP」，这条是「先连服务器、再按房间号配对」，
// 传输层换成 NetTcp，上面的锁步/快照/重赛一行都不用改。
// ---------------------------------------------------------------------------
// 参数：serverAddr —— const char*，中继地址
//       bo         —— int，赛制「整场打几局」：1（单局）/ 3 / 5 / 7，建房时定，之后广播给所有人
bool netBeginServerHost(const char* serverAddr, int bo)
{
#ifndef NET_DISABLED
	netShutdown();
	if (bo != 1 && bo != 3 && bo != 5 && bo != 7) bo = 3;
	gBo = (uint8_t)bo;
	NetTcp* s = new NetTcp();
	if (!s->startRelayHost(serverAddr, bo)) {
		std::cout << "[联机] 连服务器失败：" << s->lastError() << std::endl;
		delete s;
		return false;
	}
	gNet = s;
	gIsHost = true;
	netHostAuthority = true;			// 中继主机：道具赛的流程由我推进
	gLocalSide = 0;
	gMySlot = 0;
	gPlaySide[0] = 0;
	gPlaySide[1] = -1;
	gMyPlaySide = 0;
	gAmPlaying = true;
	gPhase = NET_ROOM_WAIT;
	gRoomCount = 0;
	gBenchCount = 0;
	std::cout << "[联机] 正在连服务器 " << serverAddr << " （建房，BO" << bo << "）…" << std::endl;
	return true;
#else
	(void)serverAddr; (void)bo;
	return false;
#endif
}

bool netBeginServerJoin(const char* serverAddr, const char* roomCode)
{
#ifndef NET_DISABLED
	netShutdown();
	NetTcp* s = new NetTcp();
	if (!s->startRelayJoin(serverAddr, roomCode)) {
		std::cout << "[联机] 进房间失败：" << s->lastError() << std::endl;
		delete s;
		return false;
	}
	gNet = s;
	gIsHost = false;
	netHostAuthority = false;			// 中继客机：道具赛只照抄主机快照
	gLocalSide = 1;
	gMySlot = -1;					// 等服务器 S_JOINED 告诉我们坐几号
	gMyPlaySide = -1;
	gAmPlaying = false;
	gPhase = NET_ROOM_WAIT;
	gRoomCount = 0;
	gBenchCount = 0;
	std::cout << "[联机] 正在连服务器 " << serverAddr << "，房间号 " << roomCode << " …" << std::endl;
	return true;
#else
	(void)serverAddr; (void)roomCode;
	return false;
#endif
}

// 服务器分配的房间号（UDP 局域网模式下返回空串）
const char* netRoomCode()
{
#ifdef NET_DISABLED
	return "";
#else
	NetTcp* t = dynamic_cast<NetTcp*>(gNet);
	return (t != NULL) ? t->roomCode() : "";
#endif
}

// 服务器联机失败时，错在「网络/隧道」还是「房间号」：菜单据此换提示语
// 返回 int：0 = 网络/服务器问题，1 = 房间号不存在或已满，2 = 不是服务器联机模式
int netServerErrorKind()
{
#ifdef NET_DISABLED
	return 2;
#else
	NetTcp* t = dynamic_cast<NetTcp*>(gNet);
	if (t == NULL) return 2;
	return t->errorKind();
#endif
}

// ---------------------------------------------------------------------------
// 本地角色：我在不在场上、在球台哪一侧
// 座位号（谁）和球台侧（在哪）是两回事，换算就在这一处做
// ---------------------------------------------------------------------------
void syncLocalRole()
{
	gMyPlaySide = -1;
	if (gMySlot >= 0) {
		if (gMySlot == gPlaySide[0])      gMyPlaySide = 0;
		else if (gMySlot == gPlaySide[1]) gMyPlaySide = 1;
	}
	gAmPlaying = (gMyPlaySide >= 0);
	gLocalSide = gMyPlaySide;			// 观战就是 -1，日志/相机都照这个判断
}

// ---------------------------------------------------------------------------
// 主机：重新排座位
// 规则：场上两个人只要还在房里，就保持原位（赢家守擂靠的就是这个）；
//       少一个就从在座的人里按座位号顺序补；剩下的按座位号排队。
// ---------------------------------------------------------------------------
void hostRebuildSeats()
{
#ifndef NET_DISABLED
	NetTcp* t = dynamic_cast<NetTcp*>(gNet);
	if (t == NULL) return;
	int keep[2] = { -1, -1 };
	for (int i = 0; i < 2; i++) {
		int s = gPlaySide[i];
		if (s >= 0 && s < NET_MAX_MEMBERS && t->memberPresent(s)) keep[i] = s;
	}
	if (keep[0] >= 0 && keep[0] == keep[1]) keep[1] = -1;

	bool used[NET_MAX_MEMBERS] = { false, false, false, false, false, false };
	for (int i = 0; i < 2; i++) if (keep[i] >= 0) used[keep[i]] = true;

	for (int i = 0; i < 2; i++) {
		if (keep[i] >= 0) { gPlaySide[i] = keep[i]; continue; }
		int pick = -1;
		for (int s = 0; s < NET_MAX_MEMBERS && pick < 0; s++)
			if (t->memberPresent(s) && !used[s]) pick = s;
		gPlaySide[i] = pick;
		if (pick >= 0) used[pick] = true;
	}

	gBenchCount = 0;
	for (int s = 0; s < NET_MAX_MEMBERS; s++) {
		if (!t->memberPresent(s)) continue;
		if (s == gPlaySide[0] || s == gPlaySide[1]) continue;
		gBench[gBenchCount++] = s;
	}
#endif
}

// ---------------------------------------------------------------------------
// 主机：把成员表广播出去（本地也留一份，菜单直接读）
// ---------------------------------------------------------------------------
void hostBroadcastRoom()
{
#ifndef NET_DISABLED
	NetTcp* t = dynamic_cast<NetTcp*>(gNet);
	if (t == NULL) return;

	NetRoomPkt p;
	memset(&p, 0, sizeof(p));
	p.bo = gBo;
	p.phase = gPhase;
	// 模式是房主建房时定的，全房统一：这里把本机当前模式顺带广播下去
	p.itemMode = itemMode ? 1 : 0;
	p.playing[0] = (uint8_t)(gPlaySide[0] < 0 ? 0 : gPlaySide[0]);
	p.playing[1] = (uint8_t)(gPlaySide[1] < 0 ? 1 : gPlaySide[1]);

	int n = 0;
	for (int s = 0; s < NET_MAX_MEMBERS; s++) {
		if (!t->memberPresent(s)) continue;
		NetMemberInfo& m = p.m[n++];
		m.slot = (uint8_t)s;
		m.flags = NET_MB_PRESENT;
		if (s == gPlaySide[0] || s == gPlaySide[1]) m.flags |= NET_MB_PLAYING;
		if (s == 0) m.flags |= NET_MB_HOST;
		if (gMemberLookOk[s]) memcpy(m.look, gMemberLook[s], 8);
		m.roundWins = (int16_t)((s == gPlaySide[0]) ? match.roundsPlayer
							: ((s == gPlaySide[1]) ? match.roundsAI : 0));
	}
	p.count = (uint8_t)n;
	t->submitRoom(p);

	gRoomCount = n;
	memcpy(gRoomMem, p.m, sizeof(p.m));		// p.m 固定 4 个，本地缓存也固定 4 个
	syncLocalRole();
#endif
}

// ---------------------------------------------------------------------------
// 主机：一场打完（BO 分出胜负）→ 赢家守擂、输家坐椅子、队首顶上
// 只有在「排在椅子上还有人」时才换人；没人排队就是这两个人接着打。
// ---------------------------------------------------------------------------
void hostRotateAfterMatch()
{
#ifndef NET_DISABLED
	if (gPlaySide[0] < 0 || gPlaySide[1] < 0) return;

	int winnerSide = (match.roundsPlayer > match.roundsAI) ? 0 : 1;
	int winnerSlot = gPlaySide[winnerSide];
	int loserSlot  = gPlaySide[1 - winnerSide];

	if (loserSlot >= 0 && gBenchCount < NET_MAX_MEMBERS)
		gBench[gBenchCount++] = loserSlot;			// 输家排到队尾

	if (gBenchCount > 0) {
		gPlaySide[1 - winnerSide] = gBench[0];		// 队首坐到输家腾出来的那一侧
		for (int i = 1; i < gBenchCount; i++) gBench[i - 1] = gBench[i];
		gBenchCount--;
	}
	else {
		gPlaySide[1 - winnerSide] = loserSlot;		// 没人排队，原班人马再来一场
	}
	gPlaySide[winnerSide] = winnerSlot;				// 赢家留场，位置不变

	gPhase = NET_ROOM_PLAY;
	gOverHandled = true;
	syncLocalRole();
	std::cout << "[联机] 一场结束：赢家 " << winnerSlot << " 号位守擂，"
		<< "下一场 " << gPlaySide[0] << " vs " << gPlaySide[1] << std::endl;
	hostBroadcastRoom();
	netBeginMatchNow();
#endif
}

// ---- 多人房间的对外查询（菜单 / HUD 用）----
int netMySlot() { return gMySlot; }
int netLocalPlaySide() { return gMyPlaySide; }
bool netAmPlaying() { return gAmPlaying; }
int netRoomBo() { return (int)gBo; }
int netRoomPhase() { return (int)gPhase; }

int netRoomMemberCount()
{
#ifndef NET_DISABLED
	NetTcp* t = dynamic_cast<NetTcp*>(gNet);
	if (t != NULL) return t->memberCount();
#endif
	return gRoomCount;
}

bool netRoomMemberAt(int idx, NetMemberInfo& out)
{
	if (idx < 0 || idx >= NET_MAX_MEMBERS) return false;

	// 客机：主机发来的成员表是权威，照它显示
	if (gRoomCount > 0 && idx < gRoomCount) {
		out = gRoomMem[idx];
		return true;
	}
	// 主机 / 还没收到成员表：直接按「谁连着线」现场拼
#ifndef NET_DISABLED
	if (gNet == NULL) return false;
	NetTcp* t = dynamic_cast<NetTcp*>(gNet);
	if (t == NULL) return false;
	int n = 0;
	for (int s = 0; s < NET_MAX_MEMBERS; s++) {
		if (!t->memberPresent(s)) continue;
		if (n != idx) { n++; continue; }
		memset(&out, 0, sizeof(out));
		out.slot = (uint8_t)s;
		out.flags = NET_MB_PRESENT;
		if (s == gPlaySide[0] || s == gPlaySide[1]) out.flags |= NET_MB_PLAYING;
		if (s == 0) out.flags |= NET_MB_HOST;
		if (gMemberLookOk[s]) memcpy(out.look, gMemberLook[s], 8);
		return true;
	}
#endif
	return false;
}

int netRttMs()
{
#ifndef NET_DISABLED
	NetTcp* t = dynamic_cast<NetTcp*>(gNet);
	if (t != NULL) return t->rttMs();
	NetUdp* u = dynamic_cast<NetUdp*>(gNet);
	if (u != NULL) return u->rttMs();
#endif
	return -1;
}

// 离开房间：客机/观战者 = 退出，房间还在；房主 = 解散整个房间
void netLeaveRoom()
{
	if (gInMatch) {
		matchSetNetMode(false, 0, false);
		gInMatch = false;
	}
	netShutdown();
	gMySlot = -1;
	gMyPlaySide = -1;
	gAmPlaying = false;
	gRoomCount = 0;
	gBenchCount = 0;
	gPhase = NET_ROOM_WAIT;
	gOverHandled = false;
}

bool netServerMode()
{
#ifdef NET_DISABLED
	return false;
#else
	return dynamic_cast<NetTcp*>(gNet) != NULL;
#endif
}

void netSendHall(const NetHallPkt& p)
{
#ifndef NET_DISABLED
	NetTcp* t = dynamic_cast<NetTcp*>(gNet);
	if (t != NULL) t->sendHall(p);
#else
	(void)p;
#endif
}

bool netPollHall(NetHallPkt& out, int& fromSlot)
{
#ifndef NET_DISABLED
	NetTcp* t = dynamic_cast<NetTcp*>(gNet);
	if (t != NULL) return t->pollHall(out, fromSlot);
#else
	(void)out; (void)fromSlot;
#endif
	return false;
}

void netSendHallBack()
{
#ifndef NET_DISABLED
	NetTcp* t = dynamic_cast<NetTcp*>(gNet);
	if (t != NULL) t->sendHallBack();
#endif
}

bool netTakeHallBack()
{
#ifndef NET_DISABLED
	NetTcp* t = dynamic_cast<NetTcp*>(gNet);
	if (t != NULL) return t->polledHallBack();
#endif
	return false;
}

void netEndMatchKeepSession()
{
#ifndef NET_DISABLED
	if (gInMatch) {
		matchSetNetMode(false, 0, false);
		gInMatch = false;
	}
	gRematch = NR_NONE;
	gRematchT = 0.0f;
	gOverHandled = false;
	gRotateT = 0.0f;
	gPeerGone = false;
	gPhase = NET_ROOM_WAIT;
	gMatchHost = false;
	gMatchOpponentSlot = -1;
	gMatchId = 0;
	NetTcp* t = dynamic_cast<NetTcp*>(gNet);
	if (t != NULL) {
		t->setMatchPair(-1, -1);
		t->setMatchId(0);
		t->clearMatchBuffers();
	}
#endif
}

int netStatusCode() { return gNet->statusCode(); }
bool netReady() { return gNet->ready(); }
int netLocalSide() { return gLocalSide; }
bool netIsHost() { return gIsHost; }
const char* netIPHint() { return ""; }

// ---------------------------------------------------------------------------
// 开局
// ---------------------------------------------------------------------------
void startMatchCore(bool keepTcpStream)
{
	matchSetNetMode(true, gMyPlaySide, gMatchHost);		// 在场上：0/1 是我这一侧；-1 表示观战（两侧都听网络）
	// 局域网球台：模式 / 赛制 / 对局编号从球台设置带进来，两边一致
	if (gLanSession) {
		itemMode = gLanCfgItem;
		gBo = (uint8_t)((gLanCfgBo == 1 || gLanCfgBo == 3 || gLanCfgBo == 5 || gLanCfgBo == 7) ? gLanCfgBo : 3);
		gMatchId = gLanCfgMatchId;
	}
	// 赛制用球台/房间定的 BO（整场打几局），盖掉设置页里的单机偏好
	if (gBo == 1 || gBo == 3 || gBo == 5 || gBo == 7) matchBestOf = (int)gBo;
	{
		NetTcp* tc = dynamic_cast<NetTcp*>(gNet);
		if (tc != NULL) tc->setMatchId(gLobbyMode ? gMatchId : (uint32_t)0);
	}
	matchStart();

	// 传输层里还压着上一局的 tick、旧快照、旧「再来一局」消息，先清掉再让 tick 从 1 重数。
	// 远程球馆模式保留 TCP 接收缓冲（里面还有大厅包和其他人的帧），只清对局缓冲。
	if (keepTcpStream) {
#ifndef NET_DISABLED
		NetTcp* t = dynamic_cast<NetTcp*>(gNet);
		if (t != NULL) t->clearMatchBuffers();
#endif
	}
	else {
		gNet->resetStream();
		gUdpInQ.clear();
		memset(&gUdpLastIn, 0, sizeof(gUdpLastIn));
		gUdpHasLastIn = false;
	}

	gAccum = 0.0;
	gSnapTick = 0;
	gClientFrame = 0;
	for (int i = 0; i < NET_MAX_MEMBERS; i++) gSlotTick[i] = 0;
	gHostTick = 0;
	gPendingLaunch = BallLaunchRecord();
	gPendingLaunchTick = 0;
	gClientLaunchSeq = 0;
	gClientBallTick = 0;
	gClientLastSnapTick = 0;
	gClientBallSimOn = false;
	gClientBallCorrections = 0;
	gClientBallSteps = 0;
	gClientOwnSnaps = 0;
	gClientMoveAccum = 0.0f;
	gClientLastMx = 0;
	gClientLastMz = 0;
	gClientPrevHeld = false;
	gPrevHitter = -1.0f;
	gPrevBounce[0] = gPrevBounce[1] = false;
	gPrevScoreP = 0;
	gPrevScoreAI = 0;
	gPrevItemSfx = itemUseSfxCount();
	gSnapCount = 0;
	gServeQ.clear();
	gSwingQ.clear();
	memset(gRemoteLook, 0xFF, 8);
	gInMatch = true;
	gRematch = NR_NONE;
	gRematchT = 0.0f;
	gOverHandled = false;
	gRotateT = 0.0f;
	gPhase = NET_ROOM_PLAY;
	gStartCount++;

	std::cout << "[联机] 开局（第 " << gStartCount << " 次）："
		<< (gMatchHost ? "我是本场物理主机" : "我是本场客机")
		<< "，座位 " << gMySlot
		<< (gAmPlaying ? "（在场上，球台侧 " : "（在椅子上观战，球台侧 ")
		<< gMyPlaySide << "），赛制 BO" << (int)gBo
		<< (itemMode ? "，道具赛" : "，经典模式") << "，对局号 " << gMatchId << std::endl;
	if (!gLobbyMode && gIsHost) hostBroadcastRoom();
}

void netBeginMatchNow()
{
	if (!gNet->ready()) return;

	// 旧 1v1 兜底：万一会话已连接但成员表还没到，按「房主 0 号位 / 客机 1 号位」补一次角色
	if (!gLobbyMode && gMyPlaySide < 0 && gMySlot >= 0) {
		gPlaySide[0] = 0;
		gPlaySide[1] = 1;
		syncLocalRole();
	}
	gMatchHost = gIsHost;
	startMatchCore(false);
}

void netSetLobbyMode(bool on)
{
	gLobbyMode = on;
#ifndef NET_DISABLED
	NetTcp* t = dynamic_cast<NetTcp*>(gNet);
	if (t != NULL) t->setMatchPair(on ? -1 : 0, on ? -1 : -1);
#else
	(void)on;
#endif
}

bool netLobbyMode() { return gLobbyMode; }

bool netRelayRoomOpen()
{
#ifndef NET_DISABLED
	NetTcp* t = dynamic_cast<NetTcp*>(gNet);
	if (t == NULL) return false;
	if (t->statusCode() == 2) return true;
	return gIsHost && t->statusCode() == 1 && t->roomCode() != NULL && t->roomCode()[0] != '\0';
#else
	return false;
#endif
}

void netBeginLobbyMatch(int item, int bo, int authoritySlot, int opponentSlot, uint32_t matchId)
{
#ifndef NET_DISABLED
	NetTcp* t = dynamic_cast<NetTcp*>(gNet);
	if (t == NULL || !t->ready()) return;
	if (authoritySlot < 0 || authoritySlot >= NET_MAX_MEMBERS) return;
	if (opponentSlot < 0 || opponentSlot >= NET_MAX_MEMBERS) return;

	gLobbyMode = true;
	if (gMySlot < 0) gMySlot = t->mySlotId();
	gBo = (uint8_t)((bo == 1 || bo == 3 || bo == 5 || bo == 7) ? bo : 3);
	itemMode = (item != 0);
	matchBestOf = (int)gBo;
	gPlaySide[0] = authoritySlot;
	gPlaySide[1] = opponentSlot;
	gMatchHost = (gMySlot == authoritySlot);
	gMyPlaySide = (gMySlot == authoritySlot) ? 0 : ((gMySlot == opponentSlot) ? 1 : -1);
	gAmPlaying = (gMyPlaySide >= 0);
	gLocalSide = gMyPlaySide;
	gMatchOpponentSlot = opponentSlot;
	gMatchId = (matchId == 0) ? 1u : matchId;
	t->setMatchPair(authoritySlot, opponentSlot);
	t->setMatchId(gMatchId);
	startMatchCore(true);
#else
	(void)item; (void)bo; (void)authoritySlot; (void)opponentSlot; (void)matchId;
#endif
}

void netSetLanMatchConfig(bool item, int bo, uint32_t matchId)
{
	gLanCfgItem = item;
	gLanCfgBo = (bo == 1 || bo == 3 || bo == 5 || bo == 7) ? bo : 3;
	gLanCfgMatchId = (matchId == 0) ? 1u : matchId;
}

bool netIsMatchHost() { return gMatchHost; }
uint32_t netMatchId() { return gMatchId; }

bool netSlotPresent(int slot)
{
#ifndef NET_DISABLED
	NetTcp* t = dynamic_cast<NetTcp*>(gNet);
	if (t != NULL) return t->slotPresent(slot);
#endif
	(void)slot;
	return false;
}

void netRequestStart()
{
	if (!gNet->ready()) return;
	gNet->sendBegin();					// 通知对面一起开
	netBeginMatchNow();
}
