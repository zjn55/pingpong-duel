// ===========================================================================
// net/LanLobbyMatch.cpp —— 联机球馆大厅：对局衔接与每帧推进
//
// 负责：取消/清理本机邀请与接受、对局对手掉线宽限（matchPeerGrace）、
// 远端离开时拆掉本机对局、主机角色判断、开局握手（setupPending* / beginLanConnect /
// launchAcceptedMatch / doAcceptPeer）、每帧推进 lanLobbyUpdate，
// 以及流程层钩子（lanLobbyOnMatchStarted / lanLobbyOnAiPracticeStarted / lanLobbyReturnToHall）。
// 大厅状态变量定义在 net/LanLobby.cpp，共享声明见 net/LanLobbyInternal.h。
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

#ifndef NET_DISABLED
#include "LanLobbyInternal.h"

void clearMyAccept()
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

void clearLocalInvites()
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

float matchPeerGrace = 0.0f;	// 对局里看到对手「没在打球」的持续时长（防止刚开局收到旧包误判）
bool  matchPeerSeenPlaying = false;	// 本场是否已经见过对手 playing=true（没见过时给更长的开局等待）

// 每次进入新阶段/回大厅都重置
void resetMatchPeerGrace()
{
	matchPeerGrace = 0.0f;
	matchPeerSeenPlaying = false;
}

void breakLocalMatchForPeer()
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

void removePeerAt(int idx, const char* why, bool notifyMatch)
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

void removePeerById(uint32_t id, const char* why, bool notifyMatch)
{
	int idx = findPeerById(id);
	if (idx >= 0) removePeerAt(idx, why, notifyMatch);
}

bool isLanHostRole(uint32_t otherId)
{
	return myId < otherId;			// 局域网：玩家 id 小的当主机
}

void setupPendingRemote(int table, bool item, int bo, uint32_t matchId, const PeerState& opp)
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

void setupPendingLan(int table, bool item, int bo, uint32_t matchId, uint32_t oppId)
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
void beginLanConnect(int table, const PeerState& opp, bool item, int bo, uint32_t matchId)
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
bool launchAcceptedMatch(const PeerState& pr, int table, bool item, int bo, uint32_t matchId, uint32_t seq)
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
bool doAcceptPeer(const PeerState& pr)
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

#endif
