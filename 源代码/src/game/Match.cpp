// ===========================================================================
// game/Match.cpp —— 比赛·核心：状态、开局/重置、移动、判分与主循环
//
// 本文件只保留「一局比赛怎么跑起来」的骨架：
//   全局状态（match / playerState / aiState / rig / 联机注入的 netMode 等）、
//   matchSetNetMode / matchSetBenchCount / matchSetTickInput / matchNetLocalMove、
//   resolveTableCollision 圆-桌碰撞、moveBy / updatePlayerMove / updateNetMove、
//   换发球 / 判分 awardPoint / 开下一局 / matchStart / matchResetBall / matchInitPositions、
//   matchUpdate 主更新、matchRoundsToWin。
// 其余玩法按职责拆到同目录：
//   game/MatchHit.cpp      击球解算（挥拍 / 发球 / 命中 / 时机→力度）
//   game/MatchReach.cpp    判定盒几何与甜区时机预测（纯函数）
//   game/MatchAI.cpp       AI 难度参数、预判与每帧行为
//   game/MatchItems.cpp    道具赛（卡片选道具 / 效果到期）与开局猜球
//   game/MatchVisual.cpp   表现层（角色同步 / IK / 长椅 / 局间坐下 / 相机）
//   game/MatchInternal.h   以上文件共享的私有常量、内联小工具与内部状态/函数声明
// 对外接口仍然只由 game/Match.h 声明。
// ===========================================================================
#include "Angel.h"
#include "MatchInternal.h"
#include "Match.h"
#include "../game/Ball.h"
#include "Appearance.h"
#include "../core/Globals.h"
#include "../core/SceneGraph.h"
#include "../world/Person.h"
#include "../world/Scoreboard.h"
#include "../audio/Audio.h"
#include <cmath>
#include <cstdlib>
// ---- 对外常量 ----
const int WIN_SCORE = 11;				// 11 分制
const float ROUND_PAUSE = 2.0f;			// 每分之间停 2 秒
const float ROUND_END_PAUSE = 10.0f;		// 一局打完停 10 秒（敲锣 + 看大比分）
const float SERVE_TIME = 8.0f;			// 发球时限 8 秒，超时判这一分输
const float REACH_RADIUS = 0.50f;		// 玩家拍子能碰到的半径（贴着拍面那一小块）
// PERSON_RADIUS / PLAYER_SPEED 已迁到 core/TableConfig.cpp（由 Match.h include 带入）






// ---- 全局状态 ----
MatchState match;
PlayerState playerState;
PlayerState aiState;
int aiHitCount = 0;			// AI 成功回球次数（自检统计用）
int playerHitCount = 0;		// 玩家成功回球次数（自检统计 + 新手教程判「会不会打」）
PersonRig playerRig;
PersonRig aiRig;
PersonRig benchRig[2];		// 场下观战（坐长椅）的两个人



// ---------------------------------------------------------------------------
// 联机模式开关：打开后 1 号位不再跑 AI，而是听「这一 tick 的输入帧」；0 号位也不再读键盘
// 参数：on        —— bool，true = 联机（两人都是人）
//       localSide —— int，本机是几号位（0 近端 / 1 远端），只影响相机挂在哪边
// ---------------------------------------------------------------------------
bool netMode = false;
int  netSide = 0;
bool netIsHostLocal = true;		// 本机是不是这一场的物理主机（由 net 层经 matchSetNetMode 推入）
int  benchSitters = 0;			// 场下观战（坐长椅）的人数 0..2（由 net 层每帧推入）
int  tickMX[2] = { 0, 0 };		// 本 tick 两个方向的左右输入
int  tickMZ[2] = { 0, 0 };		// 本 tick 两个方向的前后输入

void matchSetNetMode(bool on, int localSide, bool isHost)
{
	netMode = on;
	netSide = localSide;
	netIsHostLocal = isHost;
	if (!on) benchSitters = 0;
	tickMX[0] = tickMX[1] = 0;
	tickMZ[0] = tickMZ[1] = 0;
	if (netMode) aiState.serveTimer = 0.0f;		// 联机里 1 号位是人，不需要 AI 自动发球
}

void matchSetBenchCount(int n)
{
	if (n < 0) n = 0;
	if (n > 2) n = 2;
	benchSitters = n;
}

bool matchIsNetMode() { return netMode; }

// 设置某个方向这一 tick 的移动输入（-1/0/+1）
void matchSetTickInput(int side, int mx, int mz)
{
	if (side < 0 || side > 1) return;
	tickMX[side] = (mx < -1) ? -1 : ((mx > 1) ? 1 : mx);
	tickMZ[side] = (mz < -1) ? -1 : ((mz > 1) ? 1 : mz);
}

// ---------------------------------------------------------------------------
// 联机客机：本地预测自己的走位
// 参数：side —— int，本机在球台哪一侧（0 近端 / 1 远端，-1 观战不预测）
//       mx/mz —— int，这一 tick 的左右/前后方向（-1/0/+1）
//       dt —— float，固定 tick 时长（NET_TICK_DT）
// 说明：和主机 updateNetMove 里「自己这一侧」用同一套 moveBy（速度、活动范围、
//       球桌碰撞完全一致）；等主机快照回来时只在大偏差/挥拍/重置时硬同步，
//       小偏差说明只是网络延迟，不把已经往前走的人往回拉。
// ---------------------------------------------------------------------------

void matchNetLocalMove(int side, int mx, int mz, float dt)
{
	if (side < 0 || side > 1) return;
	if (match.pointPause > 0.0f) return;
	if (inHitPause(side)) return;			// 起手轻微停顿（0.15s），之后挥拍中照常能走
	// 挥拍中也允许走位（与主机 updateNetMove 一致），保证本地预测不把移动锁死
	moveBy(side, mx, mz, dt);
}


// ---------------------------------------------------------------------------
// 圆 vs 球桌（俯视图）：把小人从球桌里推出来，禁止穿桌
// 参数：p —— glm::vec3，想去的脚底位置
// 返回值：glm::vec3，修正后不会穿进球桌的位置
// ---------------------------------------------------------------------------
glm::vec3 resolveTableCollision(const glm::vec3& p)
{
	const float hx = TABLE_WIDTH * 0.5f;
	const float hz = TABLE_LENGTH * 0.5f;

	float cx = p.x, cz = p.z;

	float nx = cx;
	if (nx < -hx) nx = -hx;
	if (nx > hx) nx = hx;
	float nz = cz;
	if (nz < -hz) nz = -hz;
	if (nz > hz) nz = hz;

	float dx = cx - nx;
	float dz = cz - nz;
	float d2 = dx * dx + dz * dz;

	if (d2 > PERSON_RADIUS * PERSON_RADIUS) return p;

	if (d2 > 1e-6f) {
		float d = sqrtf(d2);
		float push = PERSON_RADIUS - d;
		return glm::vec3(cx + dx / d * push, p.y, cz + dz / d * push);
	}

	// 人已经在矩形内部：沿穿透最浅的方向推出去
	float penX = hx + PERSON_RADIUS - fabsf(cx);
	float penZ = hz + PERSON_RADIUS - fabsf(cz);
	if (penX < penZ) cx += (cx >= 0.0f) ? penX : -penX;
	else             cz += (cz >= 0.0f) ? penZ : -penZ;
	return glm::vec3(cx, p.y, cz);
}

// ---------------------------------------------------------------------------
// 换发球：每 2 分换一次，10:10 之后每 1 分换一次（正式规则）
// ---------------------------------------------------------------------------
void updateServeSide()
{
	int total = match.scorePlayer + match.scoreAI;
	int interval = (match.scorePlayer >= 10 && match.scoreAI >= 10) ? 1 : 2;
	int k = total / interval;
	match.serveSide = (k % 2 == 0) ? match.firstServer : (1 - match.firstServer);
}

// ---------------------------------------------------------------------------
// 整场要赢几局：(matchBestOf + 1) / 2（3 局 2 胜 → 2，5 局 3 胜 → 3，7 局 4 胜 → 4）
// ---------------------------------------------------------------------------
int matchRoundsToWin()
{
	int n = (matchBestOf + 1) / 2;
	if (n < 1) n = 1;
	return n;
}

// ---------------------------------------------------------------------------
// 是否已经分出胜负：先到 11 分且领先 2 分（这里指「一局」结束）
// ---------------------------------------------------------------------------
bool hasWinner()
{
	if (match.scorePlayer >= WIN_SCORE && match.scorePlayer - match.scoreAI >= 2) return true;
	if (match.scoreAI >= WIN_SCORE && match.scoreAI - match.scorePlayer >= 2) return true;
	return false;
}

// ---------------------------------------------------------------------------
// 相持计数用的两个量（只在本文件里用）
//   rallyPrevZ   —— 上一帧球心的 z，用来发现「穿过球网」（球网在 z = 0）
//   rallyNetPassed —— 发球飞过去的那一次过网只记「已经过网」，不计入来回数
// ---------------------------------------------------------------------------
bool  rallyNetPassed = false;
float rallyPrevZ = 0.0f;
int   rallyPrevHitter = -1;		// 上一帧的 lastHitter，用来发现「换人击球」



// 选道具阶段已经不再发球走动，人物由 updateItemPick 每帧同步位置即可








float aiPickDelay = 0.0f;		// 单机：AI 这一手的思考剩余时间






















// ---------------------------------------------------------------------------
// 这一分判给谁
// ---------------------------------------------------------------------------
void awardPoint(int who)
{
	if (match.pointPause > 0.0f) return;		// 已经在停顿里，别重复判

	if (who == 0) match.scorePlayer++;
	else          match.scoreAI++;

	match.lastPointWinner = who;
	match.pointPause = ROUND_PAUSE;

	// 这一分落定 → 场上所有道具效果各消耗 1 个得分回合（用户定的「管 2 分」）
	tickItemTurns();

	// 「发球得分」：这一分是发球方发的球、而且对手一拍都没碰到（球就落台/出界了）
	// 中间只要对手接过来一次，这一分再怎么也是「发球方得分」而不是「发球得分」
	match.servePoint = (who == match.pointServer && !match.rallyOppHit);

	// 本分结束 → 相持数字从这一刻起消失，下次从 0 重新数
	match.rally = 0;
	match.rallyCross = 0;
	match.rallyPopT = 0.0f;

	updateServeSide();
	setScoreDisplay(match.scorePlayer, match.scoreAI);

	audioLoop("step", 0.0f);				// 站定了，脚步底噪停掉

	if (hasWinner()) {
		// 本局打完：先记进大比分（牌子下排立刻更新，停顿里能看到「1 : 0」）
		if (who == 0) match.roundsPlayer++;
		else          match.roundsAI++;
		match.roundEnded = true;
		match.roundWinner = who;
		setRoundDisplay(match.roundsPlayer, match.roundsAI);

		// 局间休息动画从「现在的站位」开始算，所以这里先把出发点标记清掉
		playerState.seatInit = false;
		aiState.seatInit = false;
		playerState.sit = 0.0f;
		aiState.sit = 0.0f;

		// 一局结束敲一声锣（真实录音，CC0），再给 10 秒喘口气：大比分刚变，
		// 玩家需要时间看清「1:0」、也想歇一下手，2 秒太赶。
		audioPlay("gong", 0.85f);
		match.pointPause = ROUND_END_PAUSE;

		// 赢够局数 → 整场结束；否则等停顿结束、由 matchUpdate 开下一局
		int need = matchRoundsToWin();
		if (match.roundsPlayer >= need || match.roundsAI >= need) {
			match.over = true;
			gameSetState(GS_OVER);		// 整场结束：进结算（切状态顺带清按住型按键）
		}
	}
}

// ---------------------------------------------------------------------------
// 局间切换：把这一局的小分清零、局数 +1、上一局的负方先发球
//   （正式乒乓球规则：一局结束后，下一局由上一局的接发球方先发球）
// 只由 updateMatch 在「本局结束的 2 秒停顿走完」时调用，玩家看不到比分突然跳变。
// ---------------------------------------------------------------------------
void startNextRound()
{
	match.scorePlayer = 0;
	match.scoreAI = 0;
	match.roundEnded = false;
	match.roundNo++;
	if (match.roundWinner == 0 || match.roundWinner == 1)
		match.firstServer = 1 - match.roundWinner;		// 负方先发
	match.serveSide = match.firstServer;
	match.lastPointWinner = -1;

	setScoreDisplay(0, 0);								// 小分归零，局分保持
}

// ---------------------------------------------------------------------------
// 开下一分之前，把两个人挪回各自半场的中间站位
//   只在「2 秒停顿结束、下一回合真的开始时」调用（不是判完分就立刻挪），
//   这样得分那一下两个人还停在刚才接球的位置上，画面不会突然一跳。
//   顺带把挥拍 / 自动侧移 / 发球待办全部清掉：不清的话，下一回合第一帧
//   会被上一拍的 slideTo 继续往回拽，看着像自己漂移。
// 参数：无
// ---------------------------------------------------------------------------
void resetBothForNextRound()
{
	playerState.pos = glm::vec3(0.0f, 0.0f, 2.10f);
	playerState.swing = 0.0f;
	playerState.hitPending = false;
	playerState.hitPause = false;
	playerState.pendingServe = false;
	playerState.slideTime = 0.0f;
	playerState.slideT = 0.0f;
	playerState.slideFrom = playerState.pos.x;
	playerState.slideTo = playerState.pos.x;
	playerState.slideFromZ = playerState.pos.z;
	playerState.slideToZ = playerState.pos.z;
	playerState.contactValid = false;

	aiState.pos = glm::vec3(0.0f, 0.0f, AI_Z);
	aiState.swing = 0.0f;
	aiState.hitPending = false;
	aiState.hitPause = false;
	aiState.pendingServe = false;
	aiState.slideTime = 0.0f;
	aiState.slideT = 0.0f;
	aiState.slideFrom = aiState.pos.x;
	aiState.slideTo = aiState.pos.x;
	aiState.slideFromZ = aiState.pos.z;
	aiState.slideToZ = aiState.pos.z;
	aiState.contactValid = false;
	aiState.aiTried = false;
	aiState.aiAimValid = false;			// 清掉上一回合的预判点，回中站位
	aiState.aiAimTimer = 0.0f;
	aiState.aiReact = 0.0f;
	aiState.aiErrX = 0.0f;
	aiState.aiErrZ = 0.0f;

	// 局间休息结束：坐姿归零、朝向复原、腿脚回站姿（否则下一回合第一帧人是瘸的）
	playerState.sit = 0.0f;
	playerState.seatInit = false;
	aiState.sit = 0.0f;
	aiState.seatInit = false;
	if (playerRig.root != NULL) playerRig.root->rotation.y = 0.0f;
	if (aiRig.root != NULL) aiRig.root->rotation.y = 180.0f;
	matchResetCameraView();				// 换分复位后镜头直接对齐新站位，不做横向滑行
}

























// ---------------------------------------------------------------------------
// 按「方向 + 量」挪一步：两个方向共用同一套边界与球桌碰撞
// 参数：side —— int，0 近端 / 1 远端
//       mx   —— int，左右 -1/0/+1
//       mz   —— int，前后 -1/0/+1
//       dt   —— float，本 tick 时长
// ---------------------------------------------------------------------------
void moveBy(int side, int mx, int mz, float dt)
{
	if (mx == 0 && mz == 0) return;

	// mx / mz 是「玩家自己屏幕上的方向」：W 永远是自己往前、A 永远是自己往左。
	// 1 号位站在球桌另一头、面朝 +Z，他的「前、左」在世界坐标里都是反的，
	// 所以这里整体取反——不然客机按 W 会往后退、按 A 会往右跑。
	if (side == 1) {
		mx = -mx;
		mz = -mz;
	}

	float len = sqrtf((float)(mx * mx + mz * mz));
	float fx = (float)mx / len;
	float fz = (float)mz / len;

	PlayerState& ps = stateOf(side);
	glm::vec3 np = ps.pos + glm::vec3(fx, 0.0f, fz) * (PLAYER_SPEED * dt);

	if (np.x > X_LIMIT) np.x = X_LIMIT;
	if (np.x < -X_LIMIT) np.x = -X_LIMIT;

	// 活动区间：0 号位在 z 正侧；联机时 1 号位也是人，必须和 0 号位镜像对称，
	// 都能从台前退到 PLAYER_Z_MAX（不能用单机 AI 的 AI_Z_MIN~AI_Z_MAX 窄范围，
	// 否则主机能退很远、客机退两步就卡住）。
	if (side == 0) {
		if (np.z > PLAYER_Z_MAX) np.z = PLAYER_Z_MAX;
		if (np.z < PLAYER_Z_MIN) np.z = PLAYER_Z_MIN;
	}
	else if (netMode) {
		if (np.z > -PLAYER_Z_MIN) np.z = -PLAYER_Z_MIN;
		if (np.z < -PLAYER_Z_MAX) np.z = -PLAYER_Z_MAX;
	}
	else {
		if (np.z > AI_Z_MAX) np.z = AI_Z_MAX;
		if (np.z < AI_Z_MIN) np.z = AI_Z_MIN;
	}

	np = resolveTableCollision(np);
	ps.pos = np;
}

// ---------------------------------------------------------------------------
// 玩家移动：WASD，限制在球桌这一侧，且不能穿桌
// 参数：dt —— float，本帧时间
// ---------------------------------------------------------------------------
void updatePlayerMove(float dt)
{
	if (match.pointPause > 0.0f) return;
	if (keyDown[GLFW_KEY_LEFT_SHIFT] || keyDown[GLFW_KEY_RIGHT_SHIFT]) return;	// 调试相机时人不许动
	if (inHitPause(0)) return;			// 击球起手只轻顿一小下，挥拍后半段仍可走位

	int mx = 0, mz = 0;
	if (keyDown[GLFW_KEY_A]) mx -= 1;
	if (keyDown[GLFW_KEY_D]) mx += 1;
	if (keyDown[GLFW_KEY_W]) mz -= 1;
	if (keyDown[GLFW_KEY_S]) mz += 1;

	// 挥拍中不锁移动：按下方向键立刻能走（updateSlide 检测到手动输入会让位，不再回写位置）
	moveBy(0, mx, mz, dt);
}

// ---------------------------------------------------------------------------
// 联机移动：我在球台的那一侧读键盘，另一侧吃「客机发来的输入帧」
// 多人房里我可能坐近端、也可能坐远端，甚至不在场上（观战，netSide = -1）；
// 所以不能再写死「0 号位 = 键盘、1 号位 = 网络」。
// 参数：dt —— float，固定 tick 时长
// ---------------------------------------------------------------------------
void updateNetMove(float dt)
{
	for (int side = 0; side < 2; side++) {
		if (match.pointPause > 0.0f) continue;
		if (inHitPause(side)) continue;				// 两侧各自起手轻顿 0.15s，之后照常走位
		// 双方都是人：挥拍中同样能走位，手动输入优先于自动滑步

		if (side == netSide) {
			// 我这一侧：键盘。Shift 按住是调试相机，人不许动
			int mx = 0, mz = 0;
			if (!keyDown[GLFW_KEY_LEFT_SHIFT] && !keyDown[GLFW_KEY_RIGHT_SHIFT]) {
				if (keyDown[GLFW_KEY_A]) mx -= 1;
				if (keyDown[GLFW_KEY_D]) mx += 1;
				if (keyDown[GLFW_KEY_W]) mz -= 1;
				if (keyDown[GLFW_KEY_S]) mz += 1;
			}
			moveBy(side, mx, mz, dt);
		}
		else {
			moveBy(side, tickMX[side], tickMZ[side], dt);		// 网络输入
		}
	}
}


// ---------------------------------------------------------------------------
// 挥拍里的「预判 + 手臂到位 + 够不着才挪脚」
// 参数：side —— int，0 玩家 / 1 AI；dt —— float，本帧时间（秒）
//
// 顺序（就是玩家要求的那套）：
//   1) 球一进判定框（判定窗从挥拍 10% 一直开到 80%，有富余时间）就开始处理；
//   2) 先算「挥拍到击球点那一刻，球会在哪里」——用 predictBallPos 预推，
//      含重力与台面反弹，所以拍子是提前去「等」球，不是追着球屁股跑；
//   3) 手臂用 4 自由度 IK 摆到那个位置（以这一拍的关键帧角度为初值，
//      所以高球/扣杀/正常击球的挥拍风格都还在）；
//   4) 如果手臂摆好了、拍面离球还差一截（真够不着），才把身体朝那个方向
//      挪一小步：每帧最多 1.5 m/s，整拍累计不超过 0.35 m，绝不瞬移。
// ---------------------------------------------------------------------------





// ---------------------------------------------------------------------------
// 起始站位：建场景的时候就要用，保证小人一开始站在球桌两侧而不是桌子中间
// ---------------------------------------------------------------------------
void matchInitPositions()
{
	playerState.pos = glm::vec3(0.0f, 0.0f, 2.10f);
	aiState.pos = glm::vec3(0.0f, 0.0f, AI_Z);
}

// ---------------------------------------------------------------------------
// 开局 / 重开
// ---------------------------------------------------------------------------
void matchStart()
{
	match = MatchState();
	match.firstServer = 0;			// 玩家先发球
	match.serveSide = match.firstServer;

	playerState = PlayerState();
	playerState.pos = glm::vec3(0.0f, 0.0f, 2.10f);

	aiState = PlayerState();
	aiState.pos = glm::vec3(0.0f, 0.0f, AI_Z);
	aiHitCount = 0;
	playerHitCount = 0;

	setScoreDisplay(0, 0);
	setRoundDisplay(0, 0);			// 大比分也归零（match = MatchState() 已经把局分清了）
	gameSetState(GS_PLAYING);		// 开局即进入比赛阶段（切状态顺带清按住型按键）
	matchResetBall();

	// 道具赛：开局时三块道具板收起来，球拍恢复原大小、道具效果清零
	showItemPads(false);
	clearItemEffects(0);
	clearItemEffects(1);

	// 开局：坐姿和局间朝向全部清干净（上一场可能是坐着的状态直接回的菜单）
	if (playerRig.root != NULL) playerRig.root->rotation.y = 0.0f;
	if (aiRig.root != NULL) aiRig.root->rotation.y = 180.0f;
	lookApplyFaces();				// 联机时开局前刚收到对面外观，这里确保脸是对的
	lookApplyBodies();				// 球衣颜色同理（单机 AI 固定红色球衣，我方 = 外观页选的颜色）

	matchResetCameraView();
	updatePlayCamera(0.0f);			// 开局镜头直接对齐，不从主菜单 / 上一局位置滑过来

	// 道具赛：整场开局先猜球定发球，再让后发球的人先选道具
	// （猜球结束后由 updateCoinToss 接上 startItemPick）
	// 联机时只有主机跑规则：主机猜、客机等快照把状态抄过来
	if (itemMode && (!netMode || netHostAuthority)) {
		startCoinToss();
	}
}

// ---------------------------------------------------------------------------
// 把球交给当前发球方握在手里，准备下一分
// ---------------------------------------------------------------------------
void matchResetBall()
{
	playerState.hitPending = false;
	playerState.pendingServe = false;
	playerState.swing = 0.0f;
	playerState.hitPause = false;

	aiState.hitPending = false;
	aiState.pendingServe = false;
	aiState.swing = 0.0f;
	aiState.hitPause = false;
	aiState.aiTried = false;

	// 相持计数复位：新的一分，球还在手里，一次网都还没过
	match.rally = 0;
	match.rallyCross = 0;
	match.rallyOppHit = false;
	match.rallyPopT = 0.0f;
	match.pointServer = match.serveSide;
	match.servePoint = false;
	match.serveClock = SERVE_TIME;			// 发球时限重新开始倒数
	match.serveTimeout = false;
	if (ballNode != NULL) ballNode->visible = 1;
	rallyNetPassed = false;
	rallyPrevZ = ball.pos.z;
	rallyPrevHitter = -1;

	if (match.serveSide == 0) {
		ballHoldAt(handWorldPos(0));
	}
	else {
		ballHoldAt(handWorldPos(1));
		if (!netMode) aiState.serveTimer = 1.5f;	// 联机时 1 号位是人，等他自己按发球键
	}
	if (ballNode != NULL) ballNode->position = ball.pos;	// 开局 / 重开时立刻把球节点摆到持球手边

	// 「回合开始」提示音：双方站位就绪、球已到手，正好播这一声
	audioPlay("round", 0.7f);
}

// ---------------------------------------------------------------------------
// 球是不是已经出界（飞得离场地太远）
// ---------------------------------------------------------------------------
bool ballOutOfPlay()
{
	if (fabsf(ball.pos.x) > 2.6f) return true;
	if (fabsf(ball.pos.z) > BALL_Z_OUT) return true;
	// 不再用「快碰到天花板」判出界：ballStep 撞到天花板会正常反弹并压低速度，
	// 旧阈值 ROOM_HEIGHT-0.1 比天花板碰撞高度还低，球一碰顶就被直接判死。
	return false;
}





// ---------------------------------------------------------------------------
// 主更新：一帧的全部玩法
// 参数：dt —— float，本帧时间（秒）
// ---------------------------------------------------------------------------
void matchUpdate(float dt)
{
	if (gameState != GS_PLAYING && gameState != GS_OVER) return;
	tickShotFeedback(dt);

	// ---- 0) 猜球 / 选道具：这两段只演自己的流程，不跑正常玩法 ----
	if (match.coinPhase > 0) {
		updateCoinToss(dt);
		return;
	}
	// 放在最前面直接 return，是为了让「选道具」这段时间里 AI 不动、不加分、不判发球超时
	if (match.pickPhase > 0) {
		updateItemPick(dt);
		return;
	}

	// 道具效果（球拍大小）每帧刷一次：选完道具之后立刻就能看到拍子变大 / 变小
	applyPaddleScale(0);
	applyPaddleScale(1);

	// ---- 1) 得分停顿倒计时 ----
	// 停顿里两个人保持刚才接球的位置不动；等 2 秒走完、下一回合真的要开始时，
	// 才把双方挪回中间站位、把球交到发球方手里（顺序不能颠倒：先定位，再握球）
	if (match.pointPause > 0.0f) {
		match.pointPause -= dt;
		if (match.pointPause <= 0.0f) {
			match.pointPause = 0.0f;
			if (!match.over) {
				if (match.roundEnded) {
					startNextRound();			// 小分先清零、定好下一局谁先发
					// 道具赛：输的人先选（和下一局先发球的是同一个人），
					// 先选的人选掉的那格墙会碎，后手只能二选一
					if (itemMode) {
						startItemPick(match.roundWinner >= 0 ? match.roundWinner : 0);
					}
					else {
						resetBothForNextRound();
						matchResetBall();
					}
				}
				else {
					resetBothForNextRound();
					matchResetBall();
				}
			}
		}
	}

	// ---- 1.5) 局间：走去长椅坐下（这 10 秒里人不听 WASD 的）----
	bool seatCinematic = (match.roundEnded && match.pointPause > 0.0f);
	if (seatCinematic) {
		updateSeatCinematic();
	}

	// ---- 2) 玩家操作（联机时两个方向都由输入帧驱动）----
	if (!seatCinematic) {
		if (netMode) {
			updateNetMove(dt);
			updateSlide(0, dt);
			updateSlide(1, dt);			// 联机里 1 号位也是人，自动够球的小滑步要自己推
		}
		else {
			updatePlayerMove(dt);
			updateSlide(0, dt);
		}
	}

	// ---- 3) 持球方：球跟着手走 ----
	if (ball.held) {
		int holder = match.serveSide;
		ballHoldAt(handWorldPos(holder));
	}

	// ---- 3.2) 发球时限：球还在手里就一直倒数，数到 0 判发球方失掉这一分 ----
	// 只在这一分真正开打时数（停顿里、局间、终局都不数）；
	// 发球方一按键把球发出去（ball.held 变 false），计时自然停下。
	if (ball.held && match.pointPause <= 0.0f && !match.over && !match.roundEnded) {
		match.serveClock -= dt;
		if (match.serveClock <= 0.0f) {
			match.serveClock = 0.0f;
			match.serveTimeout = true;
			awardPoint(1 - match.serveSide);	// 超时不发球 → 这一分给对面
			audioPlay("round", 0.5f);			// 判罚也响一声，提示「这一分没了」
		}
	}

	// ---- 4) 挥拍推进 + 到击球点触球 ----
	// animateSwing 每帧都调：有挥拍时摆关键帧，没挥拍时摆展示厅的待机准备姿势 + 呼吸微动；
	// 只有真正在挥拍时才做接触 IK / 命中结算
	animateSwing(playerRig, playerState.swing, playerState.swingType, dt);
	if (playerState.swing > 0.0f) {
		applyContactIK(0, dt);
		resolveHit(0);
	}
	animateSwing(aiRig, aiState.swing, aiState.swingType, dt);
	if (aiState.swing > 0.0f) {
		applyContactIK(1, dt);
		resolveHit(1);
	}

	// ---- 5) AI 行为（联机时 1 号位由网络那头的人控制，不跑 AI）----
	if (!netMode && !match.over && match.pointPause <= 0.0f) {
		updateAI(dt);
		aiUseItemTick(dt);			// 道具赛：AI 拿到道具隔一会儿就放
	}

	// ---- 5.5) ★兜底：不管上面哪条路径挪了身体，每帧都把两个小人从球桌里推出来 ----
	// WASD 移动、自动滑步、够球挪脚这三条路径各自都做了碰撞，但只要有任意一条漏掉
	// （比如自检模式直接改 pos），人就会站到球台里面去。这里每帧统一再推一次，
	// 是幂等的：没穿桌时原样返回，穿了就沿最浅的方向推开 PERSON_RADIUS。
	playerState.pos = resolveTableCollision(playerState.pos);
	aiState.pos = resolveTableCollision(aiState.pos);

	// ---- 6) 球物理 ----
	// 教程「教接球」那一步：球飞进玩家判定框就被冻住（tutorialFreezeBall），
	// 这一帧不积分、也不判出界，让新手从容按键。位置由 Tutorial.cpp 每帧摆。
	if (ball.active && !tutorialFreezeBall) {
		ballStep(dt);
		if (ballOutOfPlay() && ball.active) {
			ball.active = false;
			ball.vel = glm::vec3(0.0f);
		}
	}

	// ---- 6.2) 球色跟着「最近这一拍是谁打的」走 ----
	// 联机时两个人的球色 / 拖尾色可能不一样，谁打过来的球就带谁的颜色。
	// 每帧刷一次：就是 19 个 vec3 赋值，和下面同步位置比可以忽略，
	// 好处是在菜单里换了颜色、回到比赛立刻生效（不用等下一次击球）。
	int owner = (ball.lastHitter < 0) ? 0 : ball.lastHitter;
	lookApplyBall(owner);

	// ---- 6.5) 相持计数：球每穿过一次球网算「一来」或「一回」，两次才凑成一个回合 ----
	// 球网在 z = 0，看这一帧 z 有没有变号就知道过没过网；
	// 发球飞过去那一次只记「已经过网」，既不算来回也不计入回合数。
	if (ball.active && !ball.held) {
		float z = ball.pos.z;
		bool crossed = (rallyPrevZ > 0.0f && z <= 0.0f) || (rallyPrevZ < 0.0f && z >= 0.0f);
		if (crossed) {
			if (!rallyNetPassed) {
				rallyNetPassed = true;			// 发球那一次：只是过网，不计数
			}
			else {
				match.rallyCross++;
				int r = match.rallyCross / 2;	// 一来 + 一回 = 1 个回合
				if (r != match.rally) {
					match.rally = r;
					match.rallyPopT = 0.36f;	// 每 +1 弹一下，让数字有动感
				}
			}
		}
		rallyPrevZ = z;
	}

	// ---- 6.6) 记录「对手这一分有没有碰到过球」，判发球得分要用 ----
	// 复位后的第一帧只做同步（rallyPrevHitter < 0），不然会把上一分的最后一拍算进这一分
	if (rallyPrevHitter < 0) {
		rallyPrevHitter = ball.lastHitter;
	}
	else if (ball.lastHitter != rallyPrevHitter) {
		rallyPrevHitter = ball.lastHitter;
		if (ball.lastHitter == 1 - match.pointServer) match.rallyOppHit = true;
	}

	// 弹跳动画倒计时（真正的缩放曲线在 Hud.cpp 里按 1 - t 算）
	if (match.rallyPopT > 0.0f) {
		match.rallyPopT -= dt;
		if (match.rallyPopT < 0.0f) match.rallyPopT = 0.0f;
	}

	// ---- 7) 判分：球落地/出界 ----
	if (!ball.active && !ball.held && ball.lifeTime > 0.05f && !match.over && match.pointPause <= 0.0f) {
		// 球有没有落到击球方的对方台面？落了 → 对方没接到，击球方得分
		int hitter = ball.lastHitter;
		int scorer;
		bool serveUntouched = (hitter == match.pointServer && !match.rallyOppHit);
		if (serveUntouched) {
			// 发球规则：必须先弹发球方自己半场，再弹接发球方半场；
			// 只弹自己半场就出界（发球失误/下网）或两跳都缺一项 → 接发球方得分
			bool ownBounce = ball.bouncedOn[match.pointServer];
			bool oppBounce = ball.bouncedOn[1 - match.pointServer];
			scorer = (ownBounce && oppBounce) ? match.pointServer : (1 - match.pointServer);
		}
		else {
			scorer = ball.bouncedOn[1 - hitter] ? hitter : (1 - hitter);
		}
		awardPoint(scorer);
	}

	// ---- 8) 把状态写回场景 ----
	syncPerson(0, dt);
	syncPerson(1, dt);
	if (ballNode != NULL) ballNode->position = ball.pos;	// 单机对局里球节点跟着物理球心走

	// ---- 8.5) 击球范围盒：两侧各一个，各自贴着自己那一方的拍面 ----
	// 盒子尺寸就是判定用的半边长，所以屏幕上看到的那颗球就是「判定用的那块空间」；
	// 挥拍中按当前动作上抬/下沉（扣杀那颗球会明显升到头顶高度）
	if (reachBoxNode != NULL) {
		int visAction = (reachPreview >= 0) ? reachPreview
			: ((playerState.swing > 0.0f) ? playerState.pendingAction : 1);
		glm::vec3 half = reachHalfExtents(visAction, true);
		reachBoxNode->position = reachBoxCenter(0, visAction);
		reachBoxNode->scale = glm::vec3(half.x * 2.0f, half.y * 2.0f, half.z * 2.0f);
	}
	if (reachBoxNode2 != NULL) {
		int visAction = (reachPreview >= 0) ? reachPreview
			: ((aiState.swing > 0.0f) ? aiState.pendingAction : 1);
		glm::vec3 half = reachHalfExtents(visAction, netMode);	// 联机时对面也是人，不用 AI 的放大尺寸
		reachBoxNode2->position = reachBoxCenter(1, visAction);
		reachBoxNode2->scale = glm::vec3(half.x * 2.0f, half.y * 2.0f, half.z * 2.0f);
	}

	// ---- 9) 视角 ----
	if (gameState == GS_PLAYING || gameState == GS_OVER) updatePlayCamera(dt);
}
