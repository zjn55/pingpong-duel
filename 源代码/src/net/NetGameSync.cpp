// ===========================================================================
// net/NetGameSync.cpp —— 联机上层：对局同步（主机权威 + 客机本地模拟）
//
// 负责：按键入队与解码（netPushServe / netPushSwing、decode* / timingOffsetFromCode）、
// 本机输入采样（captureLocal）、应用远端输入（applyRemoteInputs / pumpUdpInputs / applyUdpTickInput）、
// 主机每帧发快照（sendSnapshot）、客机本地球模拟与快照纠正（stepClientBallTicks /
// simulateClientBall / applySnapshot / copySnapshotBall）、外观同步（adoptRemoteLook）、
// 自检 bot（botDriveHost / botInputClient / rematchBotStep）、重赛协商（netRematch*）、
// 主循环每帧推进 netStep 与自检退出设置（netSetBot / netSetAutoExitFrames / netShouldQuit）。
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


int netRematchState() { return gRematch; }
float netRematchTimer() { return gRematchT; }

bool netTakePeerGone()
{
	if (!gPeerGone) return false;
	gPeerGone = false;
	return true;
}

// 自检开关（--rematch）：打开后按脚本走一遍「提议 → 同意 → 重开」
// 参数：on —— bool，true = 打开
void netSetRematchBot(bool on)
{
	gRematchBot = on;
	gRematchBotT = 0.0f;
}

// 出图用（--rm N）：把重赛浮层强行按在某个状态，好在单机自检里截图看它长什么样
// 参数：st —— int，0~4（同 netRematchState 的取值）；t —— float，等待条已走过的秒数
void netDebugRematch(int st, float t)
{
	gRematch = st;
	gRematchT = t;
}

// ---------------------------------------------------------------------------
// 结果画面上按 Enter：不是直接重开，而是先问对面
// 返回：bool，true = 这次按键被重赛流程吃掉了（主循环不要再当普通 Enter 处理）
// ---------------------------------------------------------------------------
bool netRematchEnter()
{
	if (gLobbyMode) return false;			// 球馆模式：回大厅重新设模式，不整房重赛
	if (!gInMatch || !match.over) return false;
	// 对面正在问我：这时候按 Enter 就是「同意」，比让人去找 Y 更顺手
	if (gRematch == NR_ASK) {
		netRematchAnswer(true);
		return true;
	}
	if (gRematch == NR_NONE || gRematch == NR_DECLINED) {
		gNet->sendRematch(NET_REMATCH_ASK);
		gRematch = NR_WAIT;
		gRematchT = 0.0f;
		audioPlay("bounce", 0.6f);
		std::cout << "[联机] 已发出「再来一局」请求，等对方同意（Esc 取消）" << std::endl;
	}
	return true;
}

// 回答对面的请求：yes = true 同意重开，false 拒绝（两边都不重开）
void netRematchAnswer(bool yes)
{
	if (gRematch != NR_ASK) return;
	gNet->sendRematch(yes ? NET_REMATCH_YES : NET_REMATCH_NO);
	gRematch = NR_NONE;
	gRematchT = 0.0f;
	if (yes) {
		netBeginMatchNow();
		audioPlay("round", 0.8f);
		std::cout << "[联机] 我同意了，重开一局" << std::endl;
	}
	else {
		std::cout << "[联机] 我拒绝了继续比赛" << std::endl;
	}
}

// 收回自己发出的请求（Esc）：告诉对面一声，别再挂着
void netRematchCancel()
{
	if (gRematch != NR_WAIT) return;
	gNet->sendRematch(NET_REMATCH_NO);
	gRematch = NR_NONE;
	gRematchT = 0.0f;
	std::cout << "[联机] 已取消「再来一局」的请求" << std::endl;
}

// ---------------------------------------------------------------------------
// 按键入队（客机用：按键不当场生效，先发给主机）
// ---------------------------------------------------------------------------
void netPushServe(int zone, int tier)
{
	if (zone < 0) zone = 0;
	if (zone > 2) zone = 2;
	if (tier < 0) tier = 0;
	if (tier > 2) tier = 2;
	// 沿用原来的 1 字节字段：1 + zone + 3*tier（1..9）
	gServeQ.push_back((uint8_t)(1 + zone + tier * 3));
}

void netPushSwing(int tier, int zone, int action, int timingCode)
{
	if (tier < 0) tier = 0;
	if (tier > 2) tier = 2;
	if (zone < 0) zone = 0;
	if (zone > 2) zone = 2;
	if (action < 0) action = 0;
	if (action > 2) action = 2;
	if (timingCode < 0) timingCode = 0;
	if (timingCode > 4) timingCode = 4;
	// 沿用原来的 1 字节字段：1 + zone + 3*action + 9*tier + 27*timingCode（1..135）
	gSwingQ.push_back((uint8_t)(1 + zone + action * 3 + tier * 9 + timingCode * 27));
}

// 联机输入解码：把打包在 1 字节里的发球 / 击球参数拆开
void decodeServeInput(int code, int& zone, int& tier)
{
	int v = code - 1;
	if (v < 0) v = 0;
	zone = v % 3;
	tier = (v / 3) % 3;
}

void decodeSwingInput(int code, int& action, int& zone, int& tier, int& timingCode)
{
	int v = code - 1;
	if (v < 0) v = 0;
	zone = v % 3;
	action = (v / 3) % 3;
	tier = (v / 9) % 3;
	timingCode = (v / 27) % 5;		// 0 甜 / 1 正常早 / 2 正常晚 / 3 勉强早 / 4 勉强晚
}

// 客机只同步「时机档位」，主机按代表性偏差还原连续力度与偏短/偏长
float timingOffsetFromCode(int timingCode)
{
	switch (timingCode) {
	case 0: return 0.0f;		// 最佳时机：力度 1.10
	case 1: return 0.08f;		// 正常偏早：新曲线力度约 1.04
	case 2: return -0.08f;		// 正常偏晚：新曲线力度约 1.08
	case 3: return 0.20f;		// 勉强偏早：新曲线力度约 0.90
	default: return -0.20f;		// 勉强偏晚：新曲线力度约 0.99
	}
}

// ---------------------------------------------------------------------------
// 客机：把这一帧的按键采样成一个 NetInput
// ---------------------------------------------------------------------------
NetInput captureLocal()
{
	NetInput in;
	in.mx = 0; in.mz = 0; in.serve = 0; in.swing = 0;
	lookPack(lookLocal, in.look);		// 我的外观每个 tick 捎一份给主机

	if (keyDown[GLFW_KEY_A]) in.mx -= 1;
	if (keyDown[GLFW_KEY_D]) in.mx += 1;
	if (keyDown[GLFW_KEY_W]) in.mz -= 1;
	if (keyDown[GLFW_KEY_S]) in.mz += 1;

	if (!gServeQ.empty()) {
		in.serve = gServeQ.front();
		gServeQ.pop_front();
	}
	else if (!gSwingQ.empty()) {
		in.swing = gSwingQ.front();
		gSwingQ.pop_front();
	}
	return in;
}

// ---------------------------------------------------------------------------
// 收到对面的外观（头像 / 球色 / 拖尾色）
// 参数：look —— const uint8_t[8]，来自 NetInput::look 或 NetSnapshotPkt::look
// 说明：跟本地记的一份比，变了才刷 —— 换脸要重新绑一张 GL 贴图，
//       没必要每帧都重贴；球色那边是匹配循环里每帧刷的。
// ---------------------------------------------------------------------------
void adoptRemoteLook(const uint8_t look[8])
{
	if (memcmp(gRemoteLook, look, 8) == 0) return;
	memcpy(gRemoteLook, look, 8);
	lookUnpack(look, lookRemote);
	lookApplyFaces();				// 对面小人的脸换成他的头像
	lookApplyBodies();				// 对面小人的身体换成他选的颜色
}

// ---------------------------------------------------------------------------
// 主机：执行各客机发来的按键
// 多人房里可能有两个客机（一个在近端、一个在远端），也可能一个都没有；
// 每个座位一个独立的 tick 游标，按帧号顺序执行，不重复、不串台。
// ---------------------------------------------------------------------------
void applyRemoteInputs()
{
#ifndef NET_DISABLED
	NetTcp* t = dynamic_cast<NetTcp*>(gNet);
	if (t == NULL) return;

	for (int side = 0; side < 2; side++) {
		int slot = gPlaySide[side];
		if (slot < 0 || slot == gMySlot) continue;		// 自己那一侧由键盘直接控制

		for (int guard = 0; guard < 16; guard++) {
			NetInput in;
			uint32_t h = 0;
			uint32_t next = gSlotTick[slot] + 1;
			if (!t->remoteInputFrom(slot, next, in, h)) break;
			gSlotTick[slot] = next;

			// 收集这个人的外观：成员表 / 给他贴脸 / 染他打过来的球
			memcpy(gMemberLook[slot], in.look, 8);
			gMemberLookOk[slot] = true;
			if (side == 1) adoptRemoteLook(in.look);	// 1v1 兼容：远端就是「对面」

			matchSetTickInput(side, in.mx, in.mz);
			if (in.serve) {
				int z = 0, t = 1;
				decodeServeInput(in.serve, z, t);
				if (match.pickPhase == 1)
					itemPickChoose(side, z);
				else if (match.coinPhase == 1 || match.coinPhase == 2)
					coinAction(side, z == 0 ? 0 : (z == 2 ? 1 : -1));
				else
					sideServe(side, z, t);
			}
			if (in.swing) {
				int act = 1, z = 1, tier = 1, tc = 0;
				decodeSwingInput(in.swing, act, z, tier, tc);
				sideSwingTiered(side, act, z, tier, timingOffsetFromCode(tc));
			}
		}
	}
#endif
}

// ---------------------------------------------------------------------------
// 局域网（NetUdp）：把客机发来的按键从传输层搬进队列
// 说明：NetUdp 的包每次带最近 4 个 tick，这里按 tick 顺序（1,2,3…）全部取出排队，
//       丢一个包下一包会补齐；队列只留最近 16 份，防止卡顿时越积越多。
// ---------------------------------------------------------------------------
void pumpUdpInputs()
{
#ifndef NET_DISABLED
	NetUdp* u = dynamic_cast<NetUdp*>(gNet);
	if (u == NULL) return;
	for (int guard = 0; guard < 32; guard++) {
		NetInput in;
		uint32_t h = 0;
		uint32_t next = gSlotTick[1] + 1;
		if (!u->remoteInput(next, in, h)) break;
		gSlotTick[1] = next;
		gUdpInQ.push_back(in);
		while (gUdpInQ.size() > 16) gUdpInQ.pop_front();
	}
#endif
}

// 主机：物理 tick 开始前把「客机这一 tick 的输入」摆进比赛层
// 说明：方向键每个 tick 都用当前这份（队列空就沿用上一份，按住不松不会掉速）；
//       发球 / 击球只在拿到新按键的那一个 tick 触发一次。
void applyUdpTickInput()
{
	if (!gLanSession) return;
	if (!gUdpInQ.empty()) {
		gUdpLastIn = gUdpInQ.front();
		gUdpInQ.pop_front();
		gUdpHasLastIn = true;
		adoptRemoteLook(gUdpLastIn.look);		// 客机的头像 / 球色跟着他的按键过来
	}
	if (!gUdpHasLastIn) {
		matchSetTickInput(1, 0, 0);
		return;
	}
	matchSetTickInput(1, gUdpLastIn.mx, gUdpLastIn.mz);
	if (gUdpLastIn.serve) {
		int z = 0, t = 1;
		decodeServeInput(gUdpLastIn.serve, z, t);
		if (match.pickPhase == 1)
			itemPickChoose(1, z);
		else if (match.coinPhase == 1 || match.coinPhase == 2)
			coinAction(1, z == 0 ? 0 : (z == 2 ? 1 : -1));
		else
			sideServe(1, z, t);
		gUdpLastIn.serve = 0;
	}
	if (gUdpLastIn.swing) {
		int act = 1, z = 1, tier = 1, tc = 0;
		decodeSwingInput(gUdpLastIn.swing, act, z, tier, tc);
		sideSwingTiered(1, act, z, tier, timingOffsetFromCode(tc));
		gUdpLastIn.swing = 0;
	}
}

// ---------------------------------------------------------------------------
// 主机：把当前世界拍成一张快照
// ---------------------------------------------------------------------------
void sendSnapshot(float dt)
{
	NetSnapshotPkt p;
	memset(&p, 0, sizeof(p));
	gSnapTick++;
	p.tick = gHostTick;
	p.matchId = gMatchId;

	p.ball.x = ball.pos.x;
	p.ball.y = ball.pos.y;
	p.ball.z = ball.pos.z;
	p.ball.vx = ball.vel.x;
	p.ball.vy = ball.vel.y;
	p.ball.vz = ball.vel.z;
	p.ball.lifeTime = ball.lifeTime;
	p.ball.active = ball.active ? 1 : 0;
	p.ball.held = ball.held ? 1 : 0;
	p.ball.lastHitter = (uint8_t)ball.lastHitter;
	p.ball.bounced0 = ball.bouncedOn[0] ? 1 : 0;
	p.ball.bounced1 = ball.bouncedOn[1] ? 1 : 0;
	p.ball.lastBounceSide = (int8_t)ball.lastBounceSide;
	p.ballHash = ballStateHash();

	// 最近一次击球事件：客机看到新序号就在这里本地起飞，不用每帧抄球坐标
	p.launchSeq = gPendingLaunch.seq;
	p.launchTick = gPendingLaunchTick;
	p.launchX = gPendingLaunch.from.x;
	p.launchY = gPendingLaunch.from.y;
	p.launchZ = gPendingLaunch.from.z;
	p.launchVX = gPendingLaunch.vel.x;
	p.launchVY = gPendingLaunch.vel.y;
	p.launchVZ = gPendingLaunch.vel.z;
	p.launchPower = gPendingLaunch.power;
	p.launchHitter = (uint8_t)gPendingLaunch.hitter;

	p.side[0].x = playerState.pos.x;
	p.side[0].z = playerState.pos.z;
	p.side[0].swing = playerState.swing;
	p.side[0].swingType = (uint8_t)playerState.swingType;

	p.side[1].x = aiState.pos.x;
	p.side[1].z = aiState.pos.z;
	p.side[1].swing = aiState.swing;
	p.side[1].swingType = (uint8_t)aiState.swingType;

	p.scoreP = (int16_t)match.scorePlayer;
	p.scoreAI = (int16_t)match.scoreAI;
	p.serveSide = (int8_t)match.serveSide;
	p.over = match.over ? 1 : 0;
	p.lastPointWinner = (int8_t)match.lastPointWinner;
	p.pointPause = match.pointPause;

	// 大比分：局分只有主机算得出来，客机照抄
	p.roundP = (int8_t)match.roundsPlayer;
	p.roundAI = (int8_t)match.roundsAI;
	p.roundNo = (int8_t)match.roundNo;
	p.roundEnded = match.roundEnded ? 1 : 0;
	p.roundWinner = (int8_t)match.roundWinner;

	// 相持回合数 / 发球得分：同样是主机数、客机照抄
	p.rally = (uint8_t)(match.rally > 255 ? 255 : match.rally);
	p.servePoint = match.servePoint ? 1 : 0;

	// 发球时限：客机也要画同一条进度条，所以剩余秒数一起发过去
	p.serveClock = match.serveClock;
	p.serveTimeout = match.serveTimeout ? 1 : 0;

	lookPack(lookLocal, p.look);		// 我的外观也一起发，客机拿去贴「对面」的脸

	// ---- 道具赛：整条流程（猜球 → 选道具 → 效果到期）都由主机推进 ----
	// 客机不跑 update，所以这里把「进行到哪一步、轮到谁、球拍多大」全打包发过去
	p.coinPhase = (uint8_t)match.coinPhase;
	p.coinServFirst = (uint8_t)match.coinServFirst;
	p.coinClock = match.coinClock;
	p.coinGuesser = (int8_t)match.coinGuesser;
	p.coinHider = (int8_t)match.coinHider;
	p.coinSide = (int8_t)match.coinSide;
	p.coinGuess = (int8_t)match.coinGuess;
	p.pickPhase = (uint8_t)match.pickPhase;
	p.pickTurn = (uint8_t)match.pickTurn;
	p.pickFirst = (uint8_t)match.pickFirst;
	p.pickBroken = (int8_t)match.pickBroken;
	p.pickZone = (int8_t)itemPickZone();
	p.pickGot0 = (int8_t)match.pickGot[0];
	p.pickGot1 = (int8_t)match.pickGot[1];
	p.pickHalf0 = match.pickHalfOf[0] ? 1 : 0;
	p.pickHalf1 = match.pickHalfOf[1] ? 1 : 0;
	p.pickClock = match.pickClock;
	p.itemHeld0 = (int8_t)playerState.itemHeld;
	p.itemHeld1 = (int8_t)aiState.itemHeld;
	p.itemHalf0 = playerState.itemHalf ? 1 : 0;
	p.itemHalf1 = aiState.itemHalf ? 1 : 0;
	p.paddleK0 = playerState.paddleScale;
	p.paddleK1 = aiState.paddleScale;
	p.powerK0 = playerState.powerMul;
	p.powerK1 = aiState.powerMul;

	// 道具效果的剩余回合：客机右边那块状态面板要显示「剩几回合」，倍率本身看不出来
	p.bigTurns0 = (int8_t)playerState.bigTurns;
	p.bigTurns1 = (int8_t)aiState.bigTurns;
	p.shrinkTurns0 = (int8_t)playerState.shrinkTurns;
	p.shrinkTurns1 = (int8_t)aiState.shrinkTurns;
	p.powerTurns0 = (int8_t)playerState.powerTurns;
	p.powerTurns1 = (int8_t)aiState.powerTurns;

	// 音效事件：这一帧新发生的「击球 / 落台 / 得分」，让客机也能听见
	uint8_t evt = 0;
	if ((float)ball.lastHitter != gPrevHitter) {
		if (gPrevHitter >= 0.0f) evt |= 1;		// 换人了 = 刚有人击球
		gPrevHitter = (float)ball.lastHitter;
	}
	for (int i = 0; i < 2; i++) {
		if (ball.bouncedOn[i] && !gPrevBounce[i]) evt |= 2;
		gPrevBounce[i] = ball.bouncedOn[i];
	}
	if (match.scorePlayer != gPrevScoreP || match.scoreAI != gPrevScoreAI) {
		evt |= 4;
		gPrevScoreP = match.scorePlayer;
		gPrevScoreAI = match.scoreAI;
	}
	// 有人放出道具：客机也响一声，别让对面「凭空」被缩小 / 被加速
	{
		int nowSfx = itemUseSfxCount();
		if (nowSfx != gPrevItemSfx) {
			evt |= 8;
			gPrevItemSfx = nowSfx;
		}
	}
	p.evt = evt;

	(void)dt;
	gNet->submitSnapshot(p);
}

// ---------------------------------------------------------------------------
// 方案 A：客机球同步
//   · 正常对局：本地 ballStep 按主机 tick 推进；主机快照只带「最近击球事件」
//     和「状态哈希」，哈希对不上或落后太多才用主机球状态纠偏；
//   · 持球 / 死球 / 猜球 / 选道具：直接照抄主机球状态，避免客机自己算错流程。
// ---------------------------------------------------------------------------
void copySnapshotBall(const NetBallSnap& b)
{
	ballApplyState(glm::vec3(b.x, b.y, b.z), glm::vec3(b.vx, b.vy, b.vz),
		b.active != 0, b.held != 0, (int)b.lastHitter,
		b.bounced0 != 0, b.bounced1 != 0, (int)b.lastBounceSide, b.lifeTime);
}

void stepClientBallTicks(uint32_t count)
{
	for (uint32_t i = 0; i < count && i < 40; i++) {
		if (ball.active) ballStep(NET_TICK_DT);
		gClientBallTick++;
		gClientBallSteps++;
	}
}

void simulateClientBall(const NetSnapshotPkt& p)
{
	bool localPhase = (p.coinPhase == 0 && p.pickPhase == 0);
	if (!localPhase) {
		// 猜球 / 选道具阶段：流程由主机推进，球位直接照抄
		if (p.launchSeq != 0) gClientLaunchSeq = p.launchSeq;
		copySnapshotBall(p.ball);
		gClientBallTick = p.tick;
		gClientBallSimOn = false;
		return;
	}

	bool newLaunch = (p.launchSeq != 0 && p.launchSeq != gClientLaunchSeq);
	if (newLaunch) {
		// 新的一拍：用主机发来的出球点 + 初速度在本地重新起飞，再追平到当前 tick
		gClientLaunchSeq = p.launchSeq;
		ballLaunch(glm::vec3(p.launchX, p.launchY, p.launchZ),
			glm::vec3(p.launchVX, p.launchVY, p.launchVZ),
			(int)p.launchHitter, p.launchPower);

		uint32_t extra = (p.tick >= p.launchTick) ? (p.tick - p.launchTick) : 0;
		gClientBallTick = p.launchTick;
		if (extra + 1 <= 40) {
			// 主机在击球发生的那个 tick 末尾已经跑过一次 ballStep，所以 +1
			stepClientBallTicks(extra + 1);
			gClientBallTick = p.tick;		// 追平后本地状态对应的就是当前快照 tick
			gClientBallSimOn = true;
		}
		else {
			// 落后太久（比如断网一会儿）：直接用权威状态起飞
			copySnapshotBall(p.ball);
			gClientBallTick = p.tick;
			gClientBallSimOn = (p.ball.active != 0 && p.ball.held == 0);
			gClientBallCorrections++;
			std::cout << "[联机] 客机击球追帧过远，已用主机球状态校正（落后 " << (extra + 1) << " tick）" << std::endl;
		}
	}
	else if (gClientBallSimOn && p.ball.active != 0 && p.ball.held == 0) {
		if (p.tick > gClientBallTick) {
			uint32_t d = p.tick - gClientBallTick;
			if (d <= 40) {
				stepClientBallTicks(d);		// 正常每帧 1~2 tick
			}
			else {
				copySnapshotBall(p.ball);
				gClientBallTick = p.tick;
				gClientBallCorrections++;
				std::cout << "[联机] 客机球模拟落后 " << d << " tick，已用主机球状态校正" << std::endl;
			}
		}
	}
	else {
		// 球在手里 / 死球 / 还没发球：直接照抄；下一拍击球事件来了再本地起飞
		copySnapshotBall(p.ball);
		gClientBallTick = p.tick;
		gClientBallSimOn = (p.ball.active != 0 && p.ball.held == 0);
	}

	// 同一 tick 的确定性指纹核对：对不上才纠偏，平时不打断本地球模拟
	if (gClientBallSimOn && p.tick == gClientBallTick && ballStateHash() != p.ballHash) {
		gClientBallCorrections++;
		if (gClientBallCorrections <= 3 || gClientBallCorrections % 120 == 0) {
			std::cout << "[联机] 客机球状态哈希不一致，已用主机状态纠偏（累计 "
				<< gClientBallCorrections << " 次，tick " << p.tick << "）"
				<< " 本地 位置=(" << ball.pos.x << "," << ball.pos.y << "," << ball.pos.z
				<< ") 速度=(" << ball.vel.x << "," << ball.vel.y << "," << ball.vel.z
				<< ") 活=" << (ball.active ? 1 : 0) << " 飞时=" << ball.lifeTime
				<< " | 主机 位置=(" << p.ball.x << "," << p.ball.y << "," << p.ball.z
				<< ") 速度=(" << p.ball.vx << "," << p.ball.vy << "," << p.ball.vz
				<< ") 活=" << (int)p.ball.active << " 飞时=" << p.ball.lifeTime
				<< std::endl;
		}
		copySnapshotBall(p.ball);
		gClientBallTick = p.tick;
	}
}

// ---------------------------------------------------------------------------
// 客机：把快照照着摆到场景上（方案 A：球本地模拟，自己走位本地预测）
// ---------------------------------------------------------------------------
void applySnapshot(const NetSnapshotPkt& p)
{
	// 球馆模式换了一对人开打：上一场残留的快照即使还在路上，也靠对局编号认出来丢掉
	if (p.matchId != gMatchId) return;
	// UDP 可能乱序：旧 tick 的快照直接丢掉，别把新状态盖回去
	if (p.tick < gClientLastSnapTick) return;
	gClientLastSnapTick = p.tick;

	// 方案 A：球由本地球物理模拟推进（新击球事件 / 纠偏在这里处理）
	simulateClientBall(p);

	// 玩家位置：自己这一侧本地预测优先，只在挥拍/得分停顿/偏差太大/新一球重置时拉回；
	// 对面位置仍以主机快照为准。
	bool heldStarted = (p.ball.held != 0) && !gClientPrevHeld;
	gClientPrevHeld = (p.ball.held != 0);

	bool own0 = gAmPlaying && gMyPlaySide == 0;
	bool own1 = gAmPlaying && gMyPlaySide == 1;
	{
		glm::vec3 target(p.side[0].x, playerState.pos.y, p.side[0].z);
		float d = glm::length(target - playerState.pos);
		bool force = (p.side[0].swing > 0.0f) || p.pointPause > 0.0f || p.coinPhase > 0
			|| heldStarted || d > 0.9f;
		if (!own0 || force) {
			if (own0) gClientOwnSnaps++;
			playerState.pos.x = p.side[0].x;
			playerState.pos.z = p.side[0].z;
		}
		playerState.swing = p.side[0].swing;
		playerState.swingType = p.side[0].swingType;
	}
	{
		glm::vec3 target(p.side[1].x, aiState.pos.y, p.side[1].z);
		float d = glm::length(target - aiState.pos);
		bool force = (p.side[1].swing > 0.0f) || p.pointPause > 0.0f || p.coinPhase > 0
			|| heldStarted || d > 0.9f;
		if (!own1 || force) {
			if (own1) gClientOwnSnaps++;
			aiState.pos.x = p.side[1].x;
			aiState.pos.z = p.side[1].z;
		}
		// 挥拍进度：swing 是「剩余时间」，越小表示挥得越靠后。
		// 客机本地已经先演了一点，主机快照是权威值但可能比本地旧一帧，
		// 直接照抄会让手臂往回缩一下，所以取两者里更靠后的那个。
		float sw = p.side[1].swing;
		if (aiState.swing > 0.0f && sw > 0.0f && sw > aiState.swing) sw = aiState.swing;
		aiState.swing = sw;
		aiState.swingType = p.side[1].swingType;
	}

	bool scoreChanged = (p.scoreP != match.scorePlayer || p.scoreAI != match.scoreAI);
	match.scorePlayer = p.scoreP;
	match.scoreAI = p.scoreAI;
	match.serveSide = p.serveSide;
	match.over = (p.over != 0);
	// 客机不跑 matchUpdate，gameState 不会自己变成 GS_OVER；
	// 但主机判定整场结束之后，客机也得进结算画面（否则「再来一局」的提示根本没地方显示）
	if (match.over && gameState == GS_PLAYING) gameSetState(GS_OVER);
	match.lastPointWinner = p.lastPointWinner;
	match.pointPause = p.pointPause;
	if (scoreChanged) setScoreDisplay(match.scorePlayer, match.scoreAI);

	// 大比分：主机说是几比几就是几比几
	bool roundChanged = (p.roundP != match.roundsPlayer || p.roundAI != match.roundsAI);
	match.roundsPlayer = p.roundP;
	match.roundsAI = p.roundAI;
	match.roundNo = p.roundNo;
	match.roundEnded = (p.roundEnded != 0);
	match.roundWinner = p.roundWinner;
	if (roundChanged) setRoundDisplay(match.roundsPlayer, match.roundsAI);

	// 相持回合数：客机不跑物理，数不出来，只能抄主机的；变了就重放弹跳动画
	if (p.rally != match.rally) {
		match.rally = p.rally;
		match.rallyPopT = 0.36f;
	}
	match.servePoint = (p.servePoint != 0);

	// 发球时限：剩余秒数照抄主机，客机画出来的进度条和主机一模一样
	match.serveClock = p.serveClock;
	match.serveTimeout = (p.serveTimeout != 0);

	// 主机的外观：换头像就重贴对面小人的脸，球色每帧跟着 lastHitter 刷
	adoptRemoteLook(p.look);
	lookApplyBall(ball.lastHitter < 0 ? 0 : ball.lastHitter);

	// ---- 道具赛：流程状态整块照抄主机的 ----
	// 这里的值决定客机画哪一屏（猜球 / 选道具 / 正常对局），以及 HUD 上
	// 「轮到你选」「已选走」「还剩几个回合」这些字，所以必须逐帧跟着主机走。
	match.coinPhase = p.coinPhase;
	match.coinServFirst = p.coinServFirst;
	match.coinClock = p.coinClock;
	match.coinGuesser = p.coinGuesser;
	match.coinHider = p.coinHider;
	match.coinSide = p.coinSide;
	match.coinGuess = p.coinGuess;
	match.pickPhase = p.pickPhase;
	match.pickTurn = p.pickTurn;
	match.pickFirst = p.pickFirst;
	match.pickBroken = p.pickBroken;
	match.pickZone = p.pickZone;
	match.pickGot[0] = p.pickGot0;
	match.pickGot[1] = p.pickGot1;
	match.pickHalfOf[0] = (p.pickHalf0 != 0);
	match.pickHalfOf[1] = (p.pickHalf1 != 0);
	match.pickClock = p.pickClock;

	// 球拍大小、力度倍率、手上道具：客机只显示，不参与判定
	matchApplyNetItemState(p.itemHeld0, p.itemHeld1,
		p.itemHalf0 != 0, p.itemHalf1 != 0,
		p.paddleK0, p.paddleK1, p.powerK0, p.powerK1);

	// 剩余回合一起抄过来，客机右边那块状态面板才显示得出「剩几分」
	matchApplyNetItemTurns(p.bigTurns0, p.bigTurns1,
		p.shrinkTurns0, p.shrinkTurns1,
		p.powerTurns0, p.powerTurns1);

	// 击球 / 落台音效已由客机本地 ballLaunch / ballStep 播放，这里不再重复播；
	// 得分和道具释放仍由主机事件触发。
	if (p.evt & 4) audioPlay("round", 0.5f);
	if (p.evt & 8) audioPlay("item", 0.72f);		// 对面放道具了，这边也听得见

	gSnapCount++;
	if (gSnapCount % 300 == 0) {
		std::cout << "[联机] 客机已收 " << gSnapCount << " 份快照，比分 "
			<< match.scorePlayer << ":" << match.scoreAI
			<< "（本机 side=" << gLocalSide << " inMatch=" << (gInMatch ? 1 : 0)
			<< " 本地球步=" << gClientBallSteps << " 纠偏=" << gClientBallCorrections
			<< " 走位拉回=" << gClientOwnSnaps << "）" << std::endl;
	}
}

// ---------------------------------------------------------------------------
// 自检机器人：主机侧直接按键盘状态（走的是同一条 updatePlayerMove 通路），
// 客机侧生成 NetInput 发给主机。
// ---------------------------------------------------------------------------
void botDriveHost(float dt)
{
	static float t = 0.0f;
	t += dt;
	int ph = (int)(t / 0.5f) % 6;
	keyDown[GLFW_KEY_A] = (ph == 1);
	keyDown[GLFW_KEY_D] = (ph == 4);
	keyDown[GLFW_KEY_W] = false;
	keyDown[GLFW_KEY_S] = false;

	// 循环：每 2 秒一次发球、每 2 秒一次击球
	static float serveT = 0.0f;
	serveT += dt;
	if (serveT > 2.0f) {
		serveT = 0.0f;
		playerServe(1);
		playerSwing(1, 1);
	}
}

NetInput botInputClient()
{
	NetInput in;
	in.mx = 0; in.mz = 0; in.serve = 0; in.swing = 0;
	lookPack(lookLocal, in.look);
	uint32_t f = gClientFrame;
	int ph = (int)((f / 30) % 6);
	if (ph == 1) in.mx = 1;
	if (ph == 4) in.mx = -1;
	if (f % 120 == 60) in.serve = 2;
	if (f % 120 == 100) in.swing = 5;
	return in;
}

// ---------------------------------------------------------------------------
// 自检用（--rematch）：模拟「比赛打完 → 我方提议 → 对面同意 → 两边重开」这一条路
// 不这么做的话，要验证重赛得先真打满三局（一万多帧），每次改点东西都要等很久。
// 只在 --rematch 时被调用，正常游戏里一行都不走。
// ---------------------------------------------------------------------------
void rematchBotStep(float dt)
{
	if (gStartCount >= 2) return;			// 已经验过一遍了，别无限重开
	gRematchBotT += dt;

	// 1) 开局 1 秒后假装比赛结束（主机说了算：客机会从快照里收到 over=1）
	if (!match.over && gRematchBotT > 1.0f) {
		match.over = true;
		std::cout << "[联机] 自检：假装比赛结束（over=1）" << std::endl;
	}

	// 2) 主机再过 0.5 秒按「提议再来一局」（等于玩家在结算画面按 Enter）
	if (gIsHost && match.over && gRematch == NR_NONE && gRematchBotT > 1.5f) {
		netRematchEnter();
	}

	// 3) 客机收到请求就点同意（等于玩家按 Y）
	if (!gIsHost && gRematch == NR_ASK) {
		netRematchAnswer(true);
	}
}

// ---------------------------------------------------------------------------
// 主循环每帧调
// 参数：dt —— float，本帧真实时长（秒）；只用于主机攒固定步长和客机补动画
// ---------------------------------------------------------------------------
void netStep(float dt)
{
	// 方案 A 的职责划分：
	//   主机跑比分、发球/击球判定和固定 120Hz 物理，每帧发快照；
	//   客机本地跑同一套 ballStep（按主机击球事件起飞，状态哈希纠偏），
	//   自己的走位本地预测。两边都不再靠每帧硬抄球坐标。
	netHostAuthority = !(dynamic_cast<NetTcp*>(gNet) != NULL && gNet->ready() && !gMatchHost);

	if (!gInMatch || !gNet->ready()) return;
	// 把「场下坐长椅的人数」推给比赛层：Match 不再直接查成员表（保持 game 不依赖 net）
	{
		int total = netRoomMemberCount();
		int sitters = 0;
		for (int k = 0; k < total; k++) {
			NetMemberInfo mi;
			if (!netRoomMemberAt(k, mi)) continue;
			if ((mi.flags & NET_MB_PLAYING) == 0) sitters++;
		}
		matchSetBenchCount(sitters);
	}
	if (gBot && gMatchHost) botDriveHost(dt);
	if (gRematchBot) rematchBotStep(dt);

	if (gMatchHost) {
		// ---- 主机：吃客机输入 → 固定步长推进 → 发快照 ----
		if (gLanSession) pumpUdpInputs();		// 局域网：客机按键先进队列，下面每个 tick 取一份
		applyRemoteInputs();					// 中继（NetTcp）多人房：按座位执行客机按键

		if (dt > 0.1f) dt = 0.1f;				// 窗口被拖动过就别一次补太多
		gAccum += dt;
		int steps = 0;
		while (gAccum >= NET_TICK_DT && steps < 6) {
			if (gLanSession) applyUdpTickInput();
			gHostTick++;
			uint32_t seqBefore = ballLaunchCount();
			matchUpdate(NET_TICK_DT);
			// 这一 tick 里有人击球 / 发球：记下事件，随下一份快照发给客机本地起飞
			if (ballLaunchCount() != seqBefore) {
				gPendingLaunch = ballLastLaunch();
				gPendingLaunchTick = gHostTick;
			}
			gAccum -= NET_TICK_DT;
			steps++;
		}
		sendSnapshot(dt);

		// ---- 整场打完（BO 分出胜负）→ 停 5 秒看结算，然后轮换 ----
		// 赢家留在场上守擂，输家去椅子上坐，排队第一位顶上；没人排队就原班人马再来。
		if (match.over && !gOverHandled) {
			gOverHandled = true;
			if (gLobbyMode) {
				// 球馆模式：停在结算画面，按 Esc/Tab 回球馆重新选台设模式；不自动排座轮换
				gPhase = NET_ROOM_PLAY;
				std::cout << "[联机] 本场结束（球馆模式，按 Esc/Tab 回球馆）" << std::endl;
			}
			else {
				gPhase = NET_ROOM_ROTATE;
				gRotateT = 0.0f;
				hostBroadcastRoom();
				std::cout << "[联机] 本场结束，5 秒后轮换" << std::endl;
			}
		}
		if (!gLobbyMode && gPhase == NET_ROOM_ROTATE) {
			gRotateT += dt;
			if (gRotateT >= 5.0f) {
				gRotateT = 0.0f;
				hostRotateAfterMatch();
			}
		}
	}
	else {
		// ---- 客机：在场上的才发按键；坐椅子的只收快照 ----
		if (gAmPlaying) {
			NetInput in = gBot ? botInputClient() : captureLocal();
			gClientLastMx = in.mx;
			gClientLastMz = in.mz;
			gClientFrame++;
			gNet->submit(gClientFrame, in, 0, 0);

			// 方案 A：自己这一侧本地先按固定 120Hz 预测走位，不等主机回包
			float mdt = dt;
			if (mdt > 0.05f) mdt = 0.05f;
			gClientMoveAccum += mdt;
			int moveSteps = 0;
			while (gClientMoveAccum >= NET_TICK_DT && moveSteps < 6) {
				matchNetLocalMove(gMyPlaySide, gClientLastMx, gClientLastMz, NET_TICK_DT);
				gClientMoveAccum -= NET_TICK_DT;
				moveSteps++;
			}
		}
		else {
			gClientLastMx = 0;
			gClientLastMz = 0;
		}

		NetSnapshotPkt snap;
		while (gNet->pollSnapshot(snap)) {
			applySnapshot(snap);				// 球本地模拟，自己走位本地预测
		}

		matchVisualTick(dt);					// 本地推挥拍/走路动画，并把本地球位置同步到场景

		// 客机不跑 matchUpdate，相持数字的弹跳倒计时要自己减，否则会一直停在放大状态
		if (match.rallyPopT > 0.0f) {
			match.rallyPopT -= dt;
			if (match.rallyPopT < 0.0f) match.rallyPopT = 0.0f;
		}

		gSnapTick++;							// 客机没有「发送帧」，用同一个计数退出自检
	}

	if (gAutoExitFrames > 0 && gSnapTick >= (uint32_t)gAutoExitFrames) {
		std::cout << "[联机] 自检结束：已跑 " << gSnapTick << " 帧，比分 "
			<< match.scorePlayer << ":" << match.scoreAI;
		if (!gIsHost) {
			std::cout << "，本地球步=" << gClientBallSteps
				<< "，纠偏=" << gClientBallCorrections
				<< "，走位拉回=" << gClientOwnSnaps;
		}
		std::cout << std::endl;
		gQuit = true;
		gAutoExitFrames = 0;
	}
}

void netSetBot(bool on) { gBot = on; }
void netSetAutoExitFrames(int n) { gAutoExitFrames = n; }
bool netShouldQuit() { return gQuit; }
void netSetPeerIP(const char*) {}
