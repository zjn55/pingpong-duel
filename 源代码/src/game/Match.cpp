// ===========================================================================
// game/Match.cpp —— 比赛规则 + 双方控制 + 击球解算
//
// 本文件只做「玩法」，不碰 OpenGL：
//   移动 → 判定 → 挥拍动画 → 到击球点再给球速度（绝不提前、绝不挪球）
// ===========================================================================
#include "Angel.h"
#include "Match.h"
#include "../game/Ball.h"
#include "Appearance.h"
#include "../core/Globals.h"
#include "../core/SceneGraph.h"
#include "../world/Person.h"
#include "../world/Scoreboard.h"
#include "../audio/Audio.h"
#include "../net/NetGame.h"
#include "../ui/Tutorial.h"
#include <cmath>
#include <cstdlib>

// ---- 对外常量 ----
const int WIN_SCORE = 11;				// 11 分制
const float ROUND_PAUSE = 2.0f;			// 每分之间停 2 秒
const float ROUND_END_PAUSE = 10.0f;		// 一局打完停 10 秒（敲锣 + 看大比分）
const float SERVE_TIME = 8.0f;			// 发球时限 8 秒，超时判这一分输
const float PERSON_RADIUS = 0.28f;		// 小人身体半径（挡球桌用）
const float PLAYER_SPEED = 2.6f;		// 玩家移动速度 m/s
const float REACH_RADIUS = 0.50f;		// 玩家拍子能碰到的半径（贴着拍面那一小块）

// ---- 内部常量 ----

static const float SLIDE_MAX = 0.28f;		// 自动够球时身体最多侧移多少米（不许瞬移）
static const float PLAYER_Z_MIN = 0.95f;
static const float PLAYER_Z_MAX = 6.00f;		// 退台空间再加大：可退到身后更远处接高球（相机退到 6+1.65 仍在馆墙与后排球台通道内）
static const float BALL_Z_OUT = PLAYER_Z_MAX + 1.00f;	// 球飞过玩家身后 1 米才判出界，避免后退接球时球先被吹死
static const float AI_Z = -2.10f;
static const float AI_Z_MIN = -2.85f;		// AI 最后退到这里（再退就要撞到长椅了）
static const float AI_Z_MAX = -1.68f;		// AI 最前只到球台端边外一点点（1.37 + 0.28 半径）
static const float X_LIMIT = 2.20f;		// 左右活动范围
static const float CONTACT_T = 0.42f;			// 挥拍到 42% 是动作上的「击球瞬间」（发球就从这一下出手）
static const float CONTACT_MIN = 0.10f;			// 球拍从这个进度（10%）起才开始参与判定
static const float SWING_WINDOW_END = 0.80f;	// 判定窗一直开到挥拍进度 80%
static const float REACH_FORWARD = 0.22f;		// 判定盒整体往身前挪这么多（米）

// ---------------------------------------------------------------------------
// AI 强度五档（菜单里选的那 5 个按钮就是这个数组的下标）
//   速度：每秒能挪多少米（左右和前后都用它）
//   失误：这一拍直接放弃的概率（越大越菜）
//   预判：接球判定盒放大多少倍（越小越严格）
//   反应：球过来之后多久才开始跑位（越大越迟钝）
//   误差：预判落点算偏多少米（越大越站不准）
//   重算：隔多久重新算一次预判落点（越小越跟得住球）
//   aiLevel 定义在 core/Globals.h，0 入门 / 1 简单 / 2 普通 / 3 困难 / 4 大师
// ---------------------------------------------------------------------------
// 五档按 1:2:3:4:5 的强度梯度线性提升：速度、预判范围、甜区率逐档加一截，
// 失误率、反应延迟、瞄准误差、重算间隔逐档减一截，档与档之间不再忽强忽弱。
static const float AI_SPEED_TABLE[5] = { 1.20f, 1.60f, 2.00f, 2.40f, 2.80f };
static const float AI_MISS_TABLE[5] = { 0.46f, 0.35f, 0.24f, 0.13f, 0.02f };
static const float AI_REACH_TABLE[5] = { 1.18f, 1.34f, 1.50f, 1.66f, 1.82f };
static const float AI_REACT_TABLE[5] = { 0.50f, 0.40f, 0.30f, 0.20f, 0.10f };
static const float AI_AIM_ERR_TABLE[5] = { 0.50f, 0.40f, 0.30f, 0.20f, 0.10f };
static const float AI_PLAN_TABLE[5] = { 0.26f, 0.23f, 0.20f, 0.17f, 0.14f };
// ---- 击球时机甜区（AI 与玩家共用同一套时机窗口）----
static const float AI_SWEET_TABLE[5] = { 0.10f, 0.225f, 0.35f, 0.475f, 0.60f };	// 打中甜区的概率
static const float AI_WEAK_TIMING_TABLE[5] = { 0.20f, 0.15f, 0.10f, 0.05f, 0.0f };	// 时机勉强概率

// 玩家按下时机窗口（秒）：保留原来的 ±40ms 甜窗 / ±160ms 正常窗，用于联机时机编码和提示音；
// 击球力度已经改成连续渐近曲线，不再按这三个区间分档。
const float SHOT_SWEET_WINDOW = 0.040f;
const float SHOT_NORMAL_WINDOW = 0.160f;
const float SHOT_POWER_WINDOW = 0.200f;		// 失误归一化窗口（±200ms 后落点/横向惩罚封顶；力度本身继续渐近）
static const float SHOT_POWER_MIN_EARLY = 0.90f;	// 偏早侧渐近下限（永不到达）
static const float SHOT_POWER_MIN_LATE = 0.95f;		// 偏晚侧渐近下限（永不到达）
static const float SHOT_POWER_MAX = 1.20f;	// 完美时机（0ms）的最高力度（原正常击球的 120%）
static const float SHOT_POWER_BASE_WINDOW = 0.130f;	// 偏差 ±130ms 以内不追加落点/横向惩罚

// 时机偏差 → 连续力度倍率（左右不对称的单函数渐近曲线，全程无平段）：
//   Δ = 时机偏差（毫秒，正 = 偏早 / 负 = 偏晚）
//   w(Δ) = 200 - 40·tanh(Δ/25)            左右尺度：偏晚→240ms，偏早→160ms
//   L(Δ) = 0.925 - 0.025·tanh(Δ/25)       渐近下限：偏晚→0.95，偏早→0.90
//   t(Δ) = Δ / w(Δ)
//   P(Δ) = L + (1.20 - L)·exp(-t² - 1.5·t⁴)
//   0ms（完美）        = 1.20
//   -40ms              ≈ 1.193；  +40ms ≈ 1.181
//   -80ms              ≈ 1.170；  +80ms ≈ 1.113
//   -100ms             ≈ 1.151；  +100ms ≈ 1.062
//   -200ms             ≈ 1.011；  +160ms ≈ 0.925
//   -300ms             ≈ 0.951；  +200ms ≈ 0.902
//   偏晚侧斜率更缓，渐近 0.95；偏早侧下降更快，渐近 0.90；任意偏差都连续变化且不会截成水平线。
// 参数：timingOffset —— float，秒，正 = 偏早 / 负 = 偏晚
// 返回：float，0.90~1.20 之间连续值（偏晚侧始终高于 0.95，偏早侧始终高于 0.90）
float shotPowerForTiming(float timingOffset)
{
	float ms = timingOffset * 1000.0f;
	float th = tanhf(ms / 25.0f);						// 平滑区分偏早 / 偏晚，避免 0ms 处宽度和下限跳变
	float w = 200.0f - 40.0f * th;						// 偏晚 → 240ms，偏早 → 160ms
	float floorP = 0.5f * (SHOT_POWER_MIN_LATE + SHOT_POWER_MIN_EARLY)
		- 0.5f * (SHOT_POWER_MIN_LATE - SHOT_POWER_MIN_EARLY) * th;	// 偏晚 → 0.95，偏早 → 0.90
	float t = ms / w;
	float t2 = t * t;
	return floorP + (SHOT_POWER_MAX - floorP) * expf(-t2 - 1.5f * t2 * t2);
}

// 旧反馈用三档标签（HUD 兼容，不参与击球力度计算）
int shotTimingQuality(float timingOffset)
{
	float a = fabsf(timingOffset);
	if (a <= SHOT_SWEET_WINDOW) return 0;
	if (a <= SHOT_NORMAL_WINDOW) return 1;
	return 2;
}

// 取当前强度对应的参数（越界自动夹到 0~4）
static int aiIdx() { return (aiLevel < 0) ? 0 : ((aiLevel > 4) ? 4 : aiLevel); }
static float aiSpeed() { return AI_SPEED_TABLE[aiIdx()]; }
static float aiMiss() { return AI_MISS_TABLE[aiIdx()]; }
static float aiReachGrow() { return AI_REACH_TABLE[aiIdx()]; }
static float aiReactTime() { return AI_REACT_TABLE[aiIdx()]; }
static float aiAimErr() { return AI_AIM_ERR_TABLE[aiIdx()]; }
static float aiPlanTime() { return AI_PLAN_TABLE[aiIdx()]; }

// 大师档（下标 4）才开的两项「脑子」：够不着就换个挥拍方式、专打玩家的空档
static bool aiIsMaster() { return aiIdx() >= 4; }

// 夹取小工具（避免到处写 if）
static float clampf(float v, float lo, float hi)
{
	if (v < lo) return lo;
	if (v > hi) return hi;
	return v;
}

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
// 三个小工具：按「阵营编号」取状态 / 取姿势 / 取位置
// ---------------------------------------------------------------------------
static PlayerState& stateOf(int side) { return (side == 0) ? playerState : aiState; }
static PersonRig& rigOf(int side) { return (side == 0) ? playerRig : aiRig; }

// 击球反馈文字 / 甜区光环的剩余时间（主机与客机各自本地递减）
static void tickShotFeedback(float dt)
{
	if (playerState.shotFeedbackT > 0.0f) {
		playerState.shotFeedbackT -= dt;
		if (playerState.shotFeedbackT < 0.0f) playerState.shotFeedbackT = 0.0f;
	}
	if (aiState.shotFeedbackT > 0.0f) {
		aiState.shotFeedbackT -= dt;
		if (aiState.shotFeedbackT < 0.0f) aiState.shotFeedbackT = 0.0f;
	}
}

// ---------------------------------------------------------------------------
// 联机模式开关：打开后 1 号位不再跑 AI，而是听「这一 tick 的输入帧」；0 号位也不再读键盘
// 参数：on        —— bool，true = 联机（两人都是人）
//       localSide —— int，本机是几号位（0 近端 / 1 远端），只影响相机挂在哪边
// ---------------------------------------------------------------------------
static bool netMode = false;
static int  netSide = 0;
static int  tickMX[2] = { 0, 0 };		// 本 tick 两个方向的左右输入
static int  tickMZ[2] = { 0, 0 };		// 本 tick 两个方向的前后输入

void matchSetNetMode(bool on, int localSide)
{
	netMode = on;
	netSide = localSide;
	tickMX[0] = tickMX[1] = 0;
	tickMZ[0] = tickMZ[1] = 0;
	if (netMode) aiState.serveTimer = 0.0f;		// 联机里 1 号位是人，不需要 AI 自动发球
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
static void moveBy(int side, int mx, int mz, float dt);

void matchNetLocalMove(int side, int mx, int mz, float dt)
{
	if (side < 0 || side > 1) return;
	PlayerState& ps = stateOf(side);
	if (ps.swing > 0.0f) return;
	if (match.pointPause > 0.0f) return;
	moveBy(side, mx, mz, dt);
}

// 动作（0 高球 / 1 正常 / 2 扣杀）→ 关键帧组（0 高球 / 1 扣杀 / 2 普通）
static int swingTypeForAction(int a)
{
	if (a == 0) return 0;
	if (a == 2) return 1;
	return 2;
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
static void updateServeSide()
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
static bool hasWinner()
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
static bool  rallyNetPassed = false;
static float rallyPrevZ = 0.0f;
static int   rallyPrevHitter = -1;		// 上一帧的 lastHitter，用来发现「换人击球」

// ---------------------------------------------------------------------------
// 判分：谁得分 → 加分、写比分牌、进入 2 秒停顿、换发球、判胜负
// 参数：who —— int，0 玩家得分 / 1 AI 得分
// ---------------------------------------------------------------------------
// ===========================================================================
// 道具赛
//   每局（大比分）结束、两个人从长椅走回来后，进入「发球选道具」：
//   球网上面悬着三个彩色道具，玩家发一球，球碰到哪个就拿哪个。
//     左（红）= 球拍变大     中（黄）= 对手变小     右（蓝）= 力量 +30%
//   单机：玩家发一球、AI 随机拿一个；联机：双方各发一球。
//   手上最多存 1 个，按空格释放；效果持续到本局结束。
// ===========================================================================

// 这些函数定义在文件后面（选道具的代码在中间），这里先声明一下，省得挪代码
static void resetBothForNextRound();
static void resolveHit(int side);
static void applyContactIK(int side, float dt);
static bool ballOutOfPlay();
static void syncPerson(int side, float dt);

const char* itemName(int kind)
{
	switch (kind) {
	case ITEM_BIG_PADDLE: return "球拍变大";
	case ITEM_SHRINK_FOE: return "对手变小";
	case ITEM_POWER:      return "力量 +30%";
	}
	return "";
}

static const int   ITEM_OF_PAD[3] = { ITEM_BIG_PADDLE, ITEM_SHRINK_FOE, ITEM_POWER };
static const float ITEM_PICK_TIME = 8.0f;		// 选道具倒计时 8 秒（超时随机送一个，不卡流程）
static const float ITEM_PICK_SHOW = 1.5f;		// 选到之后展示 1.5 秒再开下一局
static const float ITEM_HIT_RADIUS = 0.30f;		// 球心到悬浮道具中心多近算「击中」
static const float COIN_TIME = 6.0f;			// 猜球每步倒计时 6 秒
static const float COIN_SHOW = 2.2f;			// 猜球结果展示 2.2 秒
static const int   ITEM_EFFECT_TURNS = 2;		// 释放后只吃 2 个得分回合，第 3 分之前就没了

// 选道具阶段也要让人物能走位，这几条移动函数定义在文件后面，先声明一下
static void updatePlayerMove(float dt);
static void updateNetMove(float dt);
static void updateSlide(int side, float dt);
static void moveBy(int side, int mx, int mz, float dt);

// 有人放出道具就 +1，快照打包时看它变没变，变了就给客机塞一个「道具音效」事件
static int itemSfxCounter = 0;
int itemUseSfxCount() { return itemSfxCounter; }

// ---------------------------------------------------------------------------
// 把道具效果套到球拍的视觉上：拍面等比放大 / 缩小
// 参数：side —— int，0 玩家 / 1 AI
// 说明：只缩 X / Y，厚度（Z）不变，所以拍子看着像换了一块大胶皮，不会变成一坨
// ---------------------------------------------------------------------------
static void applyPaddleScale(int side)
{
	PersonRig& rig = rigOf(side);
	if (rig.paddle == NULL) return;
	float k = stateOf(side).paddleScale;
	rig.paddle->scale = glm::vec3(k, k, 1.0f);
}

// ---------------------------------------------------------------------------
// 按「还剩几个得分回合」重算一方的拍子大小和击球力度，然后同步到模型上
// 参数：side —— int，0 玩家 / 1 AI
// 说明：拍子大小 = 变大倍率 × 变小倍率（两个效果同时挂着也能叠加），
//       力度只看自己的力量效果。减半版在标记里记着，所以随时重算都不会丢。
// ---------------------------------------------------------------------------
static void refreshItemEffects(int side)
{
	PlayerState& s = stateOf(side);
	float kb = s.bigHalf ? 0.5f : 1.0f;
	float ks = s.shrinkHalf ? 0.5f : 1.0f;
	float kp = s.powerHalf ? 0.5f : 1.0f;
	s.paddleScale = (s.bigTurns > 0 ? 1.0f + 0.5f * kb : 1.0f)
		* (s.shrinkTurns > 0 ? 1.0f - 0.5f * ks : 1.0f);
	s.powerMul = (s.powerTurns > 0) ? 1.0f + 0.3f * kp : 1.0f;
	applyPaddleScale(side);
}

// 把一方的道具效果全部撤掉（新一局开始 / 重新选道具时用）
static void clearItemEffects(int side)
{
	PlayerState& s = stateOf(side);
	s.bigTurns = 0;
	s.shrinkTurns = 0;
	s.powerTurns = 0;
	s.bigHalf = false;
	s.shrinkHalf = false;
	s.powerHalf = false;
	refreshItemEffects(side);
}

// ---------------------------------------------------------------------------
// 每有 1 分诞生的时刻调用：场上所有道具效果各减 1 个得分回合，减到 0 就失效
// 说明：用户定的规则是「释放后经过两个得分回合就结束」，所以谁得分都算，
//       不是只算对手得分。
// ---------------------------------------------------------------------------
static void tickItemTurns()
{
	for (int side = 0; side < 2; side++) {
		PlayerState& s = stateOf(side);
		int b0 = s.bigTurns, s0 = s.shrinkTurns, p0 = s.powerTurns;
		if (s.bigTurns > 0) s.bigTurns--;
		if (s.shrinkTurns > 0) s.shrinkTurns--;
		if (s.powerTurns > 0) s.powerTurns--;
		refreshItemEffects(side);

		// 打到 0 就喊一声（自检看日志能确认「管 2 分」真的生效了）
		const char* who = (side == 0) ? "玩家" : "对手";
		if (b0 > 0 && s.bigTurns == 0) std::cout << "[道具] " << who << "的「球拍变大」到期（已吃满 2 分）" << std::endl;
		if (s0 > 0 && s.shrinkTurns == 0) std::cout << "[道具] " << who << "的「球拍变小」到期（已吃满 2 分）" << std::endl;
		if (p0 > 0 && s.powerTurns == 0) std::cout << "[道具] " << who << "的「力量 +30%」到期（已吃满 2 分）" << std::endl;
	}
}

// ---------------------------------------------------------------------------
// 三块道具板的显示开关
// 参数：on —— bool，true = 亮出来（选道具时）/ false = 收起来（对局中）
// ---------------------------------------------------------------------------
static void showItemPads(bool on)
{
	for (int i = 0; i < 3; i++)
		if (itemPad[i] != NULL) itemPad[i]->visible = on ? 1 : 0;
}

// ---------------------------------------------------------------------------
// 把「选道具用的那一球」重新塞回玩家手里
// 说明：没打到台上时允许重发，所以这里不响提示音、也不碰比分
// ---------------------------------------------------------------------------
static void resetPickBall(int side)
{
	ball.active = false;
	ball.vel = glm::vec3(0.0f);
	ball.bouncedOn[0] = false;
	ball.bouncedOn[1] = false;
	ballHoldAt(handWorldPos(side));
	if (ballNode != NULL) ballNode->visible = 1;
	PlayerState& ps = stateOf(side);
	ps.swing = 0.0f;
	ps.hitPending = false;
	ps.pendingServe = false;
	match.pickZone = -1;
}

// ---------------------------------------------------------------------------
// 悬浮道具的动画：绕 y 轴慢转 + 上下轻轻浮动
// 参数：dt —— float，本帧时间（秒）
// ---------------------------------------------------------------------------
static float itemFloatT = 0.0f;
static void updateItemFloatAnim(float dt)
{
	itemFloatT += dt;
	for (int i = 0; i < 3; i++) {
		SceneNode* pad = itemPad[i];
		if (pad == NULL) continue;
		pad->position = glm::vec3(ITEM_FLOAT_X[i],
			ITEM_FLOAT_Y + sinf(itemFloatT * 2.2f + i * 2.1f) * 0.035f,
			ITEM_FLOAT_Z);
		pad->rotation = glm::vec3(35.0f, itemFloatT * 80.0f + i * 55.0f, 45.0f);
	}
}

// ---------------------------------------------------------------------------
// 进入「发球选道具」阶段
// 参数：firstSide —— int，联机时谁先发球选（单机忽略，固定玩家发一球）
// 说明：球网上方悬着三个道具，玩家发一球，球碰到哪个就拿哪个；
//       单机只玩家发一发、AI 随机拿一个；联机双方各发一发（不再轮流碎板/长时间展示）。
// ---------------------------------------------------------------------------
static void startItemPick(int firstSide)
{
	match.pickPhase = 1;
	match.pickClock = ITEM_PICK_TIME;
	match.pickZone = -1;
	match.pickFirst = (firstSide == 1) ? 1 : 0;
	match.pickTurn = netMode ? match.pickFirst : 0;		// 单机：只玩家发一球
	match.pickBroken = -1;
	match.pickBreakT = 0.0f;
	match.pickGot[0] = -1;
	match.pickGot[1] = -1;
	match.pickShow = true;

	// 上一局赢的人这次选到的道具效果减半（防止赢家越滚越强）
	match.pickHalfOf[0] = (match.roundWinner == 0);
	match.pickHalfOf[1] = (match.roundWinner == 1);
	match.pickHalfMine = match.pickHalfOf[0];
	match.pickHalfFoe = match.pickHalfOf[1];
	match.pickMine = -1;
	match.pickFoe = -1;
	showItemPads(true);
	itemFloatT = 0.0f;
	for (int i = 0; i < 3; i++) {
		SceneNode* pad = itemPad[i];
		if (pad != NULL) {
			pad->visible = 1;
			pad->alpha = 0.95f;
			pad->position = glm::vec3(ITEM_FLOAT_X[i], ITEM_FLOAT_Y, ITEM_FLOAT_Z);
			pad->rotation = glm::vec3(35.0f, i * 55.0f, 45.0f);
		}
	}

	resetBothForNextRound();
	match.serveSide = match.pickTurn;
	if (ballNode != NULL) ballNode->visible = 1;
	matchResetBall();
	match.serveClock = 9999.0f;			// 选道具期间不判发球超时
	resetPickBall(match.pickTurn);

	std::cout << "[道具] 开始选道具（发球方=" << (match.pickTurn == 0 ? "近端" : "远端")
		<< " 限时=" << ITEM_PICK_TIME << "s 0侧减半=" << (match.pickHalfOf[0] ? 1 : 0)
		<< " 1侧减半=" << (match.pickHalfOf[1] ? 1 : 0) << "）" << std::endl;
}

// ---------------------------------------------------------------------------
// 某一侧选定了某一格道具：发道具、切下一侧（联机）或直接进展示（单机）
// 参数：t —— int，选的人（0 / 1）；z —— int，击中的道具格（0 左 / 1 中 / 2 右）
// ---------------------------------------------------------------------------
static void commitPickSelection(int t, int z)
{
	t = (t == 1) ? 1 : 0;
	if (z < 0 || z > 2) z = 1;
	match.pickGot[t] = ITEM_OF_PAD[z];
	match.pickZone = z;
	audioPlay("round", 0.6f);
	std::cout << "[道具] " << (t == 0 ? "近端" : "远端") << "击中第 " << z << " 个道具，选到："
		<< itemName(match.pickGot[t]) << std::endl;
	ball.active = false;
	ball.vel = glm::vec3(0.0f);
	if (ballNode != NULL) ballNode->visible = 0;

	if (netMode && t == match.pickFirst && match.pickGot[1 - t] < 0) {
		// 联机：先发的人选完，换对面也发一球选自己的（还是一样的三个悬浮道具）
		int other = 1 - t;
		match.pickTurn = other;
		match.pickClock = ITEM_PICK_TIME;
		match.pickZone = -1;
		match.serveSide = other;
		if (ballNode != NULL) ballNode->visible = 1;
		resetPickBall(other);
		std::cout << "[道具] 换 " << (other == 0 ? "近端" : "远端") << " 发球选道具" << std::endl;
		return;
	}
	if (match.pickGot[1] < 0) {
		// 单机：AI 不单独发球，直接随机拿一个道具
		int rz = (int)(rand01() * 3.0f) % 3;
		if (rz < 0) rz = -rz;
		match.pickGot[1] = ITEM_OF_PAD[rz];
	}
	match.pickPhase = 2;
	match.pickClock = ITEM_PICK_SHOW;
}

// ---------------------------------------------------------------------------
// 选道具结束：把选到的道具发给双方，清掉上一局的道具效果，开下一局
// ---------------------------------------------------------------------------
static void finishItemPick()
{
	playerState.itemHeld = match.pickGot[0];
	playerState.itemHalf = match.pickHalfOf[0];
	aiState.itemHeld = match.pickGot[1];
	aiState.itemHalf = match.pickHalfOf[1];
	// HUD 用的是「我方 / 对手」这两个名字，跟 pickGot 对齐一下
	match.pickMine = match.pickGot[0];
	match.pickFoe = match.pickGot[1];
	match.pickHalfMine = match.pickHalfOf[0];
	match.pickHalfFoe = match.pickHalfOf[1];

	playerState.paddleScale = 1.0f;
	aiState.paddleScale = 1.0f;
	playerState.powerMul = 1.0f;
	aiState.powerMul = 1.0f;
	clearItemEffects(0);			// 上一局的道具效果一律作废（新局从零开始）
	clearItemEffects(1);

	match.pickPhase = 0;
	match.pickClock = 0.0f;
	match.pickShow = false;
	match.pickTurn = 0;
	match.pickZone = -1;
	showItemPads(false);

	match.serveSide = match.firstServer;	// 恢复正式的发球权（上一局负方先发）
	resetBothForNextRound();
	if (ballNode != NULL) ballNode->visible = 1;
	matchResetBall();
}

// ---------------------------------------------------------------------------
// 选道具阶段的每帧推进
// 参数：dt —— float，本帧时间（秒）
// 说明：玩家照常可以 WASD 走位（人物真的会动）；发球后球碰到哪个悬浮道具就拿哪个；
//       没碰到就回手里重发，8 秒内没选到就随机给一个。
// ---------------------------------------------------------------------------
static void updateItemPick(float dt)
{
	int t = (match.pickTurn == 1) ? 1 : 0;

	updateItemFloatAnim(dt);

	// 选道具这一段玩家照样能走位（只是不跑 AI、不算分）
	if (netMode) {
		updateNetMove(dt);
		updateSlide(0, dt);
		updateSlide(1, dt);
	}
	else {
		updatePlayerMove(dt);
		updateSlide(0, dt);
	}

	// 发球挥拍照常演，球到击球点就从手里飞出去
	PlayerState& ps = stateOf(t);
	PersonRig& rig = rigOf(t);
	if (ps.swing > 0.0f) {
		animateSwing(rig, ps.swing, ps.swingType, dt);
		applyContactIK(t, dt);
		resolveHit(t);
	}
	playerState.pos = resolveTableCollision(playerState.pos);
	aiState.pos = resolveTableCollision(aiState.pos);

	if (ball.held) ballHoldAt(handWorldPos(t));

	// 球在飞：每帧检查有没有真的碰到悬浮道具
	if (ball.active) {
		ballStep(dt);
		if (match.pickZone < 0) {
			// 取最近的一个：三个道具靠得较近时不会因为遍历顺序误判成左边
			float best = ITEM_HIT_RADIUS + 0.0001f;
			int bestI = -1;
			for (int i = 0; i < 3; i++) {
				glm::vec3 c = (itemPad[i] != NULL) ? itemPad[i]->position
					: glm::vec3(ITEM_FLOAT_X[i], ITEM_FLOAT_Y, ITEM_FLOAT_Z);
				float d = glm::length(ball.pos - c);
				if (d <= best) { best = d; bestI = i; }
			}
			if (bestI >= 0) match.pickZone = bestI;
		}
		// 一发打歪了（飞出界 / 已飞过对面球台 / 掉到地上）：还回手里重发，倒计时继续
		if (match.pickZone < 0 && match.pickPhase == 1) {
			bool flewPast = (t == 0) ? (ball.pos.z < -1.6f) : (ball.pos.z > 1.6f);
			if (ballOutOfPlay() || flewPast || ball.pos.y < 0.15f) {
				resetPickBall(t);
			}
		}
	}

	// 每帧把人物位置同步给渲染节点（之前这里漏了，才会出现「人不动、球动」）
	syncPerson(0, dt);
	syncPerson(1, dt);

	if (match.pickPhase == 1) {
		match.pickClock -= dt;
		if (match.pickZone >= 0) {
			commitPickSelection(t, match.pickZone);
		}
		else if (match.pickClock <= 0.0f) {
			// 8 秒没击中任何道具：随机送一个，别把流程卡死
			int z = (int)(rand01() * 3.0f) % 3;
			if (z < 0) z = -z;
			commitPickSelection(t, z);
		}
	}
	else if (match.pickPhase == 2) {
		match.pickClock -= dt;
		if (match.pickClock <= 0.0f) finishItemPick();
	}
}

// ---------------------------------------------------------------------------
// 某一方释放手上的道具（玩家按空格、AI 到点自动放，都走这里）
// 参数：side —— int，0 玩家 / 1 AI
// 返回：bool，true = 真的放出去了
// 说明：效果统一记成「还剩几个得分回合」，不在这里直接改倍率，
//       倍率由 refreshItemEffects 按回合数重算，到期时才能干净地撤回。
// ---------------------------------------------------------------------------
static bool sideUseItem(int side)
{
	if (match.pickPhase > 0) return false;
	if (match.over || match.pointPause > 0.0f) return false;

	PlayerState& s = stateOf(side);
	PlayerState& foe = stateOf(1 - side);
	if (s.itemHeld == ITEM_NONE) return false;

	// 上一局胜者拿到的道具只有一半效果：+50% → +25%，-50% → -25%，+30% → +15%
	bool half = s.itemHalf;

	switch (s.itemHeld) {
	case ITEM_BIG_PADDLE:
		s.bigTurns = ITEM_EFFECT_TURNS;			// 自己的拍子 + 判定框放大，管 2 分
		s.bigHalf = half;
		break;
	case ITEM_SHRINK_FOE:
		foe.shrinkTurns = ITEM_EFFECT_TURNS;	// 对手的拍子 + 判定框缩小，管 2 分
		foe.shrinkHalf = half;
		break;
	case ITEM_POWER:
		s.powerTurns = ITEM_EFFECT_TURNS;		// 击球力度 +30%，管 2 分
		s.powerHalf = half;
		break;
	}
	refreshItemEffects(0);
	refreshItemEffects(1);

	s.itemHeld = ITEM_NONE;
	s.itemHalf = false;
	// 音效只由「跑规则的那一方」播：单机 / 联机主机自己播，
	// 联机客机等主机的快照 evt 位再播，否则两边各响一次会变成双响
	if (!netMode || netIsHost()) {
		audioPlay("item", 0.72f);
		itemSfxCounter++;						// 主机记一笔，快照里告诉客机「刚有人放道具了」
	}
	return true;
}

// ---------------------------------------------------------------------------
// 按空格：释放玩家手上的道具
// 返回：bool，true = 真的放出去了（没道具 / 不在对局中返回 false）
// ---------------------------------------------------------------------------
bool playerUseItem()
{
	if (gameState != GS_PLAYING) return false;
	if (!itemMode) return false;				// 经典模式没有道具可放
	return sideUseItem(0);
}

// AI 的道具使用：拿到之后缓 1.5 秒就放（AI 不会攒着，节奏上跟玩家差不多）
// 返回：bool，true = 这个 tick 放掉了一个
bool aiUseItemTick(float dt)
{
	if (netMode || !itemMode) return false;
	if (aiState.itemHeld == ITEM_NONE) return false;
	if (match.pickPhase > 0 || match.over || match.pointPause > 0.0f) return false;

	static float delay = 1.5f;
	delay -= dt;
	if (delay > 0.0f) return false;
	delay = 1.5f;
	return sideUseItem(1);
}

bool itemPickActive() { return match.pickPhase > 0; }
int  itemPickPhase()  { return match.pickPhase; }
int  itemPickTurn()   { return match.pickTurn; }
int  itemPickFirst()  { return match.pickFirst; }
int  itemPickBroken() { return match.pickBroken; }
int  itemPickZone()   { return match.pickZone; }
int  coinPhaseNow()   { return match.coinPhase; }

// ---------------------------------------------------------------------------
// 开局猜球：随机决定谁当「猜球方」，另一人把球藏到球台下面左边或右边，
// 藏好后猜球方猜哪边，猜中的人先发球。
//   coinPhase = 1：等藏球方选左/右
//   coinPhase = 2：等猜球方猜左/右
//   coinPhase = 3：展示结果（把球从球台下面亮出来）
// ---------------------------------------------------------------------------
static glm::vec3 coinBallPos()
{
	return glm::vec3((match.coinSide == 0) ? -0.48f : 0.48f, TABLE_HEIGHT - 0.16f, 0.35f);
}

static void submitCoinGuess(int choice)
{
	match.coinGuess = (choice == 1) ? 1 : 0;
	bool right = (match.coinGuess == match.coinSide);
	match.coinServFirst = right ? match.coinGuesser : (1 - match.coinGuesser);
	match.coinPlayerWon = (match.coinServFirst == 0);
	match.coinPhase = 3;
	match.coinClock = COIN_SHOW;
	audioPlay("round", 0.55f);
	std::cout << "[猜球] " << (match.coinGuesser == 0 ? "近端" : "远端") << "猜"
		<< (match.coinGuess == 0 ? "左" : "右") << "，球在" << (match.coinSide == 0 ? "左" : "右")
		<< " → " << (match.coinServFirst == 0 ? "近端" : "远端") << "先发球" << std::endl;
}

static void startCoinToss()
{
	match.coinPhase = 1;
	match.coinClock = COIN_TIME;
	match.coinGuesser = (rand01() < 0.5f) ? 0 : 1;	// 谁猜球随机
	match.coinHider = 1 - match.coinGuesser;
	match.coinSide = -1;
	match.coinGuess = -1;
	match.coinServFirst = 0;
	match.coinPlayerWon = false;
	ball.active = false;
	ball.held = false;
	ball.vel = glm::vec3(0.0f);
	if (ballNode != NULL) ballNode->visible = 0;

	// 单机：AI 藏球时直接随机选好一边，轮到玩家猜
	if (!netMode && match.coinHider == 1) {
		match.coinSide = (rand01() < 0.5f) ? 0 : 1;
		match.coinPhase = 2;
		match.coinClock = COIN_TIME;
	}
	std::cout << "[猜球] 猜球方=" << (match.coinGuesser == 0 ? "近端" : "远端")
		<< "，藏球方=" << (match.coinHider == 0 ? "近端" : "远端") << std::endl;
}

// ---------------------------------------------------------------------------
// 猜球阶段输入：藏球方选左/右，猜球方猜左/右
// 参数：side —— int，操作方（0 近端 / 1 远端）；choice —— int，0 左 / 1 右（-1 忽略）
// 返回：bool，true = 输入被猜球流程接受
// ---------------------------------------------------------------------------
bool coinAction(int side, int choice)
{
	if (match.coinPhase != 1 && match.coinPhase != 2) return false;
	if (choice < 0) return false;
	side = (side == 1) ? 1 : 0;
	choice = (choice == 1) ? 1 : 0;

	if (match.coinPhase == 1) {
		if (side != match.coinHider) return false;
		match.coinSide = choice;
		match.coinClock = COIN_TIME;
		match.coinPhase = 2;
		audioPlay("bounce", 0.45f);
		if (ballNode != NULL) {					// 藏球方自己能看到球放到了哪边
			ballNode->visible = 1;
			ballNode->position = coinBallPos();
		}
		// 单机：猜球方是 AI 时直接随机猜一个
		if (!netMode && match.coinGuesser == 1) {
			submitCoinGuess((rand01() < 0.5f) ? 0 : 1);
		}
		return true;
	}
	if (side != match.coinGuesser) return false;
	submitCoinGuess(choice);
	return true;
}

// ---------------------------------------------------------------------------
// 猜球阶段的每帧推进（放在 matchUpdate 最前面）
// 参数：dt —— float，本帧时间（秒）
// ---------------------------------------------------------------------------
static void updateCoinToss(float dt)
{
	int localSide = (netInMatch() && netLocalPlaySide() == 1) ? 1 : 0;
	if (match.coinPhase == 1) {
		match.coinClock -= dt;
		if (match.coinClock <= 0.0f) {
			// 藏球方超时没选：随机藏一边，交给猜球方（猜球方是 AI 就顺手猜完）
			match.coinSide = (rand01() < 0.5f) ? 0 : 1;
			match.coinClock = COIN_TIME;
			match.coinPhase = 2;
			if (!netMode && match.coinGuesser == 1)
				submitCoinGuess((rand01() < 0.5f) ? 0 : 1);
		}
	}
	else if (match.coinPhase == 2) {
		match.coinClock -= dt;
		if (match.coinClock <= 0.0f) {
			// 猜球方超时没猜：随机猜一个，别把人卡在这一屏
			submitCoinGuess((rand01() < 0.5f) ? 0 : 1);
		}
	}
	else if (match.coinPhase == 3) {
		match.coinClock -= dt;
		if (match.coinClock <= 0.0f) {
			match.coinPhase = 0;
			match.firstServer = match.coinServFirst;
			match.serveSide = match.coinServFirst;
			if (ballNode != NULL) ballNode->visible = 1;
			matchResetBall();
			// 后发球的人先选道具（用户定的规则）
			startItemPick(1 - match.coinServFirst);
			return;
		}
	}

	// 球在球台下面：藏球方和结果展示时看得见，猜球方猜之前看不见
	if (ballNode != NULL && match.coinSide >= 0) {
		bool localIsHider = (localSide == match.coinHider);
		bool show = localIsHider || match.coinPhase == 3;
		ballNode->visible = show ? 1 : 0;
		if (show) ballNode->position = coinBallPos();
	}
	syncPerson(0, dt);
	syncPerson(1, dt);
}
float itemPickClock() { return match.pickClock; }
const char* itemHeldName() { return itemName(playerState.itemHeld); }

// 玩家身上还有没有道具效果、还能吃几个得分回合（HUD 显示剩余回合用）
int itemEffectTurnsLeft()
{
	int t = playerState.bigTurns;
	if (playerState.powerTurns > t) t = playerState.powerTurns;
	if (playerState.shrinkTurns > t) t = playerState.shrinkTurns;
	return (t > 0) ? t : 0;
}

// 某一边某一项道具效果还剩几个得分回合（HUD 显示用）
// 参数：side —— int，0 近端 / 1 远端；kind —— int，0 拍子变大 / 1 对手变小 / 2 力量
// 返回：int，剩几个得分回合（0 = 这一项没挂着）
int itemEffectTurns(int side, int kind)
{
	const PlayerState& s = (side == 1) ? aiState : playerState;
	if (kind == 0) return (s.bigTurns > 0) ? s.bigTurns : 0;
	if (kind == 1) return (s.shrinkTurns > 0) ? s.shrinkTurns : 0;
	return (s.powerTurns > 0) ? s.powerTurns : 0;
}

bool itemEffectHalf(int side, int kind)
{
	const PlayerState& s = (side == 1) ? aiState : playerState;
	if (kind == 0) return s.bigHalf;
	if (kind == 1) return s.shrinkHalf;
	return s.powerHalf;
}

// 自检入口：直接跳进选道具阶段（不开新局、不加分），用于出图核对三块板的位置
void matchDebugPick()
{
	match.coinPhase = 0;			// 自检直接看选道具，跳过猜球
	startItemPick(0);
}

// 自检入口：直接进「猜球」画面（开局那张）
void matchDebugCoin()
{
	startCoinToss();
}

// ---------------------------------------------------------------------------
// 联机客机专用：把主机算好的道具状态抄过来
// 参数：
//   held0/held1 —— int，近端 / 远端手上还没释放的道具编号（ITEM_NONE = 没有）
//   half0/half1 —— bool，这两件道具是不是「减半版」
//   pad0/pad1   —— float，两侧球拍倍率（1.0 原大 / 1.5 变大 / 0.5 变小）
//   pw0/pw1     —— float，两侧击球力度倍率（1.0 / 1.3）
// 说明：客机自己不跑 awardPoint / refreshItemEffects，效果的到期完全由主机算，
//       所以这里只负责「照抄 + 把拍子模型同步过去」，不参与回合计数。
// ---------------------------------------------------------------------------
void matchApplyNetItemState(int held0, int held1, bool half0, bool half1,
	float pad0, float pad1, float pw0, float pw1)
{
	playerState.itemHeld = held0;
	playerState.itemHalf = half0;
	playerState.paddleScale = (pad0 > 0.2f) ? pad0 : 1.0f;
	playerState.powerMul = (pw0 > 0.2f) ? pw0 : 1.0f;

	aiState.itemHeld = held1;
	aiState.itemHalf = half1;
	aiState.paddleScale = (pad1 > 0.2f) ? pad1 : 1.0f;
	aiState.powerMul = (pw1 > 0.2f) ? pw1 : 1.0f;

	applyPaddleScale(0);
	applyPaddleScale(1);
}

// ---------------------------------------------------------------------------
// 联机客机：抄主机算好的「道具效果还剩几个回合」
// 参数：b0/b1 —— int，0 侧 / 1 侧的拍子放大剩余回合（<=0 = 没有）
//       s0/s1 —— int，0 侧 / 1 侧的拍子被缩小剩余回合
//       p0/p1 —— int，0 侧 / 1 侧的击球力量 +30% 剩余回合
// 说明：右边那块状态面板直接读这三对字段，缺了它就只显示「有增益」而看不出还剩几分
// ---------------------------------------------------------------------------
void matchApplyNetItemTurns(int b0, int b1, int s0, int s1, int p0, int p1)
{
	playerState.bigTurns = (b0 > 0) ? b0 : 0;
	aiState.bigTurns = (b1 > 0) ? b1 : 0;
	playerState.shrinkTurns = (s0 > 0) ? s0 : 0;
	aiState.shrinkTurns = (s1 > 0) ? s1 : 0;
	playerState.powerTurns = (p0 > 0) ? p0 : 0;
	aiState.powerTurns = (p1 > 0) ? p1 : 0;
}

// 自检入口：直接发一个道具并立刻用掉（看拍子变大 / 变小的视觉效果）
void matchDebugGiveItem(int kind)
{
	playerState.itemHeld = kind;
	playerUseItem();
	applyPaddleScale(0);
	applyPaddleScale(1);
}

// ---------------------------------------------------------------------------
// 这一分判给谁
// ---------------------------------------------------------------------------
static void awardPoint(int who)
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
			gameState = GS_OVER;
		}
	}
}

// ---------------------------------------------------------------------------
// 局间切换：把这一局的小分清零、局数 +1、上一局的负方先发球
//   （正式乒乓球规则：一局结束后，下一局由上一局的接发球方先发球）
// 只由 updateMatch 在「本局结束的 2 秒停顿走完」时调用，玩家看不到比分突然跳变。
// ---------------------------------------------------------------------------
static void startNextRound()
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
static void resetBothForNextRound()
{
	playerState.pos = glm::vec3(0.0f, 0.0f, 2.10f);
	playerState.swing = 0.0f;
	playerState.hitPending = false;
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
}

// ---------------------------------------------------------------------------
// 发球方手心的世界坐标（球握在这里，随人移动而移动）
// 参数：side —— int，0 玩家 / 1 AI
// 返回值：glm::vec3，手心位置
// ---------------------------------------------------------------------------
glm::vec3 handWorldPos(int side)
{
	const glm::vec3& p = (side == 0) ? playerState.pos : aiState.pos;
	float fz = (side == 0) ? -0.26f : 0.26f;		// 身前
	return glm::vec3(p.x - 0.13f, p.y + 1.06f, p.z + fz);
}

// ---------------------------------------------------------------------------
// 不同动作的「有效击球范围」：球心相对拍面的偏移 + 半径
// 参数：action —— int，0 高球 / 1 正常 / 2 扣杀
// 返回值：glm::vec3，范围球球心相对拍面中心的位移（米，只动 y）
// 说明：
//   扣杀是从上往下压，够得到的是明显偏高的球 → 球心上抬、半径略放大；
//   放高球是从下往上挑，够到的是偏低的球 → 球心略微下沉；
//   正常击球就在拍面高度上，不偏。
// ---------------------------------------------------------------------------
// ---------------------------------------------------------------------------
// 各动作的判定盒中心相对拍面的偏移
// 实测：球飞到拍面平面时的高度大多在 0.8~1.1 米（刚从台面弹起来的那一段），
// 所以盒子不能全挂在拍面上，要整体往下让一点，才盖得住真实来球。
//   放高球：盒子底 0.47 / 顶 0.91，专管贴台面的低球
//   正常　：盒子底约 0.57 / 顶约 1.21，覆盖贴台低球到中高球（低球正常平打，不再自动挑高）
//   扣杀　：盒子底约 0.97 / 顶约 1.53，来球偏高点（≥1.00m）就能扣杀；
//          原来的底 1.10 比正常来回球的实际击球点（约 0.95~1.05m）还高，几乎选不到扣杀
// ---------------------------------------------------------------------------
glm::vec3 reachCenterOffset(int action)
{
	if (action == 0) return glm::vec3(0.0f, -0.26f, 0.0f);	// 放高球：整体下移，只管低球
	if (action == 2) return glm::vec3(0.0f, -0.12f, 0.0f);	// 扣杀：略抬高，覆盖 0.97m 以上高点球
	return glm::vec3(0.0f, -0.06f, 0.0f);					// 正常击球：整体压低，贴台低球也够得到
}

// 各动作的范围盒子：三个方向的半边长（米）
// 参数：action —— int，0 高球 / 1 正常 / 2 扣杀；isPlayer —— bool，true = 玩家
// 返回值：glm::vec3，盒子沿 x / y / z 的半边长
//
// 高度（y 半边长）压到 0.22~0.26：盒子只有半米左右高，不再是原来那种一米多的大罩子，
// 三种动作各管一段高度——想打高球就得扣杀，想打低球就得放高球。
glm::vec3 reachHalfExtents(int action, bool isPlayer)
{
	glm::vec3 h;
	if (action == 0)      h = glm::vec3(0.42f, 0.22f, 0.42f);	// 放高球：扁，位置低
	else if (action == 2) h = glm::vec3(0.45f, 0.28f, 0.45f);	// 扣杀：扁，位置偏高但下沿压到 0.97m
	else                  h = glm::vec3(0.45f, 0.32f, 0.45f);	// 正常击球：上下都覆盖，贴台低球也能正常打
	if (!isPlayer) h *= 1.12f;			// AI 的盒子略宽一点（它靠判定窗追球，不靠放大范围蒙）
	return h;
}

// ---------------------------------------------------------------------------
// 判定盒的盒心：拍面 + 动作偏移（扣杀上抬 / 放高球下沉）+ 往身前挪一点
// 参数：
//   side   —— int，0 玩家 / 1 AI
//   action —— int，0 高球 / 1 正常 / 2 扣杀
// 返回值：glm::vec3，盒心世界坐标
// 说明：判定和画面上那个框都用这个函数，保证「看到哪就能打到哪」。
// ---------------------------------------------------------------------------
glm::vec3 reachBoxCenter(int side, int action)
{
	glm::vec3 c = paddleWorldPos(rigOf(side)) + reachCenterOffset(action);
	// 玩家朝 -Z、AI 朝 +Z：往球飞来的方向挪，覆盖拍子真正扫过的那一小段
	c.z += (side == 0) ? -REACH_FORWARD : REACH_FORWARD;
	return c;
}

// ---------------------------------------------------------------------------
// 够不够得着：判定的球心就是「球拍」，范围就是拍子能扫到的那一小块
// 参数：
//   side   —— int，0 玩家 / 1 AI
//   bp     —— glm::vec3，球的位置
//   action —— int，要用的动作（决定盒子的大小和高度，默认 1 = 正常击球）
// 返回值：bool，true 表示在盒子范围内
//
// 说明：判定区就是一个轴对齐长方体，盒心 = 拍面 + 动作偏移，
//       三个方向分别比较 |dx| / |dy| / |dz| 是否超过半边长；
//       屏幕上的盒子用的就是这组数，所以「看到多少就能打多少」。
// ---------------------------------------------------------------------------
bool ballInReach(int side, const glm::vec3& bp, int action, float grow)
{
	const bool isPlayer = (side == 0);

	glm::vec3 center = reachBoxCenter(side, action);
	// 道具「球拍变大 / 变小」直接乘在判定框上：看到多大的拍子就能打多大的范围
	float paddleScale = (side == 0) ? playerState.paddleScale : aiState.paddleScale;
	glm::vec3 half = reachHalfExtents(action, isPlayer) * grow * paddleScale;

	glm::vec3 d = bp - center;
	if (fabsf(d.x) > half.x) return false;
	if (fabsf(d.y) > half.y) return false;
	if (fabsf(d.z) > half.z) return false;
	return true;
}

// ---------------------------------------------------------------------------
// 甜区倒计时：距离「最佳按下时机」还有多少秒（正 = 还早，负 = 已经晚了）
// 参数：side —— int，0 近端 / 1 远端；valid —— 输出，false = 当前没有可接的来球
// 返回：float，秒；玩家按下时的偏差 = 这个值（>0 偏早 → 球偏短，<0 偏晚 → 球偏长）
//
// 说明：按下 J/K/L 立刻起挥拍，「最佳按下时机」是球靠近球拍、经过判定盒中心平面的那一刻。
//       球还没到：用和物理一致的 1/120 秒步长往前预推，找到达中心平面的时间；
//       球已经过了中心平面但还在盒里：沿同一套物理往回推，算出是多久前过的（负值），
//       这样在盒里按得太晚也会正确判成「偏晚」，不会一直算成甜区。
// ---------------------------------------------------------------------------
// 用「按当前球高自动选出的那个动作」的判定盒来算时机，和原来自动选动作、看到球进框就按的手感一致
static bool shotTimingReachAt(int side, const glm::vec3& p)
{
	int act = autoSwingActionForHeight(p.y);
	return ballInReach(side, p, act, 1.0f);
}

// 甜区中心：球到达判定盒中心高度/平面（也就是球真正靠近球拍的那一刻），
// 而不是刚擦到判定盒外沿；没有光圈提示时，玩家看着球靠近球拍按下就能落在甜区附近。
static bool shotSweetPast(int side, const glm::vec3& p)
{
	// 三个动作的判定盒只在高度上不同，z 平面完全一样，固定用正常动作取即可
	float cz = reachBoxCenter(side, 1).z;
	return (side == 0) ? (p.z >= cz) : (p.z <= cz);
}

// ---------------------------------------------------------------------------
// 预测球到达「甜区中心平面」时的高度（与玩家什么时候按键无关）
// 参数：side —— int，0 玩家 / 1 远端
// 返回值：float，球穿过击球平面那一刻的球心高度（米）
// 说明：自动选动作必须看球飞到击球点自然高度，而不是按键/当前高度；
//       否则按早按晚（时机偏弱）刚好赶上球下落，就会被误判成低球去挑高球。
// ---------------------------------------------------------------------------
static float ballHeightAtSweetPlane(int side)
{
	if (!ball.active || ball.lastHitter == side) return ball.pos.y;

	const float tableTop = TABLE_HEIGHT + BALL_RADIUS;
	const float hx = TABLE_WIDTH * 0.5f;
	const float hz = TABLE_LENGTH * 0.5f;
	const float step = 1.0f / 120.0f;

	// 球已经过了击球平面：沿同一套物理往回推到刚越过平面的位置
	if (ball.bouncedOn[side] && shotSweetPast(side, ball.pos)) {
		glm::vec3 q = ball.pos;
		glm::vec3 w = ball.vel;
		for (int i = 0; i < 72; i++) {
			w.y += GRAVITY * step;
			q -= w * step;
			if (!shotSweetPast(side, q)) return q.y;
			if (q.y < 0.04f) break;
		}
		return ball.pos.y;
	}

	// 球还没到击球平面：按物理往前预推，找到弹过本方台面后第一次穿过平面的位置
	glm::vec3 p = ball.pos;
	glm::vec3 v = ball.vel;
	bool bounced[2] = { ball.bouncedOn[0], ball.bouncedOn[1] };
	for (float t = step; t <= 1.15f + 1e-4f; t += step) {
		v.y -= GRAVITY * step;
		glm::vec3 np = p + v * step;
		if (v.y < 0.0f && p.y >= tableTop && np.y < tableTop
			&& fabsf(np.x) <= hx + BALL_RADIUS && fabsf(np.z) <= hz + BALL_RADIUS) {
			p = glm::vec3(np.x, tableTop, np.z);
			v.y = -v.y * 0.86f;
			v.x *= 0.99f;
			v.z *= 0.99f;
			bounced[(np.z > 0.0f) ? 0 : 1] = true;
		}
		else {
			p = np;
		}
		if (bounced[side] && shotSweetPast(side, p)) return p.y;
		if (p.y < 0.04f) break;
	}
	return predictBallPos(SWING_TIME * SWING_IMPACT_T).y;
}

float matchSweetTimeLeft(int side, bool& valid)
{
	valid = false;
	if (side < 0 || side > 1) return 0.0f;
	if (gameState != GS_PLAYING || match.pointPause > 0.0f || match.over) return 0.0f;
	if (match.coinPhase > 0 || match.pickPhase > 0) return 0.0f;
	PlayerState& ps = stateOf(side);
	if (ps.swing > 0.0f) return 0.0f;
	if (!ball.active || ball.held || ball.lastHitter == side) return 0.0f;

	// 球得是朝我这边来的（或者已经弹到我这半场）
	bool incoming = (side == 0)
		? (ball.vel.z > 0.15f || ball.pos.z > 0.25f)
		: (ball.vel.z < -0.15f || ball.pos.z < -0.25f);
	if (!incoming) return 0.0f;

	const float tableTop = TABLE_HEIGHT + BALL_RADIUS;
	const float hx = TABLE_WIDTH * 0.5f;
	const float hz = TABLE_LENGTH * 0.5f;
	const float step = 1.0f / 120.0f;
	const float maxT = 1.15f;

	// 1) 球已经在我方判定盒里、并且已经过了甜区中心平面：反推它是多久前过的，返回负的偏差
	if (ball.bouncedOn[side] && shotTimingReachAt(side, ball.pos)
		&& shotSweetPast(side, ball.pos)) {
		glm::vec3 q = ball.pos;
		glm::vec3 w = ball.vel;
		float back = 0.0f;
		for (int i = 0; i < 72; i++) {			// 最多往回算 0.6 秒
			w.y += GRAVITY * step;
			q -= w * step;
			back += step;
			if (!shotSweetPast(side, q)) {
				valid = true;
				return -back;
			}
			if (q.y < 0.04f) break;
		}
		// 一直没退回去（例如教程把球冻在身前）：当作正中心时机
		valid = true;
		return 0.0f;
	}

	// 2) 球还没到甜区中心平面：向前预推，找「先弹我方台面、再到达中心平面」的那一刻
	glm::vec3 p = ball.pos;
	glm::vec3 v = ball.vel;
	bool bounced[2] = { ball.bouncedOn[0], ball.bouncedOn[1] };

	for (float t = step; t <= maxT + 1e-4f; t += step) {
		v.y -= GRAVITY * step;
		glm::vec3 np = p + v * step;
		if (v.y < 0.0f && p.y >= tableTop && np.y < tableTop
			&& fabsf(np.x) <= hx + BALL_RADIUS && fabsf(np.z) <= hz + BALL_RADIUS) {
			p = glm::vec3(np.x, tableTop, np.z);
			v.y = -v.y * 0.86f;
			v.x *= 0.99f;
			v.z *= 0.99f;
			bounced[(np.z > 0.0f) ? 0 : 1] = true;
		}
		else {
			p = np;
		}
		if (bounced[side] && shotSweetPast(side, p)) {
			if (shotTimingReachAt(side, p)) {
				valid = true;
				return t;
			}
			break;								// 到平面时已经不在可击球范围，这一球接不到
		}
		if (p.y < 0.04f) break;
	}
	return 0.0f;
}

// ---------------------------------------------------------------------------
// 起一次挥拍（不管球此刻在不在范围内——挥空也要有动作）
// 参数：
//   side   —— int，0 玩家 / 1 AI
//   action —— int，0 高球 / 1 正常 / 2 扣杀
//   zone   —— int，0 左 / 1 中 / 2 右（这一拍想落在对面哪一块）
//   leanIn —— bool，true 才允许「侧身够球」的小幅侧移；
//             false 表示球根本不在附近，纯空挥，脚下不许动
// 返回值：bool，true = 真的起了挥拍（已经在挥就返回 false，不可叠加）
// 说明：这里只负责「开始动作 + 定好这一拍的动作和落点」，
//       真正的命中由 resolveHit() 在判定窗内逐帧检查。
// ---------------------------------------------------------------------------
static bool startSwing(int side, int action, int zone, bool leanIn, int tier = 1, float timingOffset = 0.0f)
{
	(void)tier;										// 旧档位参数只为联机字节兼容保留，力度由 pendingTiming 连续推导
	PlayerState& ps = stateOf(side);
	if (ps.swing > 0.0f) return false;					// 上一拍还没挥完，不许再按

	ps.swing = SWING_TIME;
	ps.swingType = swingTypeForAction(action);
	ps.hitPending = true;
	ps.pendingAction = action;
	ps.pendingZone = zone;
	ps.pendingTiming = timingOffset;
	ps.pendingServe = false;
	ps.pendingAuto = false;			// 固定动作（AI / 客机转发 / 自检）；玩家的自动动作在 sideSwingAuto 里再打开
	ps.hitArmed = false;

	// 这一拍的目标点：按「挥拍到击球点那一刻」预推球会飞到哪。
	// ★身体不在起挥拍时一次性滑过去：等手臂摆好了还够不着，才在挥拍过程中
	//   一小步一小步挪（见 applyContactIK），这样绝不会出现整段瞬移。
	ps.contactPoint = predictBallPos(SWING_TIME * SWING_IMPACT_T);
	ps.contactValid = ball.active && ball.lastHitter != side;
	ps.bodyBaseX = ps.pos.x;
	ps.bodyBaseZ = ps.pos.z;
	ps.chaseUsed = 0.0f;

	ps.slideFrom = ps.pos.x;
	ps.slideTo = ps.pos.x;
	ps.slideFromZ = ps.pos.z;
	ps.slideToZ = ps.pos.z;
	ps.slideT = 0.0f;
	ps.slideTime = 0.0f;
	return true;
}

// ---------------------------------------------------------------------------
// ★核心接口：让某一方去击打指定位置的球
// 参数：
//   side        —— int，0 玩家 / 1 AI
//   ballPosition—— const glm::vec3&，球现在的位置（原样使用，不挪球）
//   action      —— int，0 高球 / 1 正常 / 2 扣杀
//   zone        —— int，0 左 / 1 中 / 2 右（这一拍想落到对面哪一块）
// 返回值：bool，true = 按下的这一刻球就在范围盒里（大概率能打到）；
//         false = 已经起挥拍了，但按下时球还不在盒里（挥空，但动作照做）
//
// 说明：
//   判定不再是「按键这一瞬间定生死」——起挥拍后有一个判定窗，
//   窗开着的时候每一帧都用「此刻」的盒子去判，盒子跟着拍子一起动。
// ---------------------------------------------------------------------------
bool tryHitAtTiered(int side, const glm::vec3& ballPosition, int action, int zone,
	int tier, float timingOffset)
{
	(void)tier;
	if (gameState != GS_PLAYING) return false;
	if (match.pointPause > 0.0f) return false;
	if (stateOf(side).swing > 0.0f) return false;		// 正在挥拍，不叠加

	bool inRange = ball.active
		&& ball.lastHitter != side					// 自己刚打出去的球不能再打
		&& ball.bouncedOn[side]						// ★必须先在自家台面弹过
		&& ballInReach(side, ballPosition, action);

	// 允许侧身够球的条件比命中松一档（盒子放大 1.8 倍，且不要求已经弹台）：
	// 这样提前半拍按、球正在飞过来的路上也能侧身去够，
	// 但球在对面半场 / 已经死球 / 自己刚打出去的球，按下去就只是原地空挥。
	bool leanIn = ball.active
		&& ball.lastHitter != side
		&& ballInReach(side, ball.pos, action, 1.8f);

	startSwing(side, action, zone, leanIn, tier, timingOffset);		// ★够不着也照样挥拍
	PlayerState& ps = stateOf(side);
	if (inRange && ps.swing > 0.0f) {
		// 先给一个即时反馈；真正命中时 resolveHit 会按出球点再刷新一次
		ps.lastShotPower = shotPowerForTiming(timingOffset);
		ps.lastShotQuality = shotTimingQuality(timingOffset);
		ps.lastShotOffset = timingOffset;
		ps.lastShotPos = ballPosition;
		ps.shotFeedbackT = 0.95f;
	}
	return inRange;
}

bool tryHitAt(int side, const glm::vec3& ballPosition, int action, int zone)
{
	// 旧入口默认中档、时机正好在甜区（教程 / 自检 / 旧按钮路径都还能稳定工作）
	return tryHitAtTiered(side, ballPosition, action, zone, 1, 0.0f);
}

// ---------------------------------------------------------------------------
// 按球的自然击球高度选击球方式（玩家按 J / K / L 时自动选动作，不再手动分左键/右键/中键）
// 参数：ballY —— float，球到达甜区平面时的球心高度（米）
// 返回：int，0 高球 / 1 正常 / 2 扣杀
// 说明：玩家自动选动作只用「正常击球 / 扣杀」两种，不再自动挑高球：
//       正常来回球在击球点的自然高度多在 0.95~1.05m，到达 1.00m 就算偏高点，自动扣杀；
//       其余正常击球（贴台低球也能平打）。时机只决定连续力度（渐近 0.90~1.20），不参与动作选择。
// ---------------------------------------------------------------------------
int autoSwingActionForHeight(float ballY)
{
	if (ballY >= 1.00f) return 2;		// 偏高来球：扣杀
	return 1;							// 其余：正常击球（含贴台低球）
}

// 按「球自然飞到击球平面时的高度」选玩家这一拍的动作（与按键时机无关）
// 参数：side —— int，0 玩家 / 1 远端
// 返回值：int，1 正常击球 / 2 扣杀
int autoSwingActionForCurrentBall(int side)
{
	return autoSwingActionForHeight(ballHeightAtSweetPlane(side));
}

// ---------------------------------------------------------------------------
// 自动选动作的玩家挥拍入口（J / K / L 走这里）
// 参数：side —— int，0 玩家 / 1 远端；zone —— int，0 左 / 1 中 / 2 右（由按的键决定）
// 返回：bool，true = 起挥拍时球已经在框里（松一点的框也会起挥拍，挥空照做）
// 说明：动作在按键这一刻定死（看球飞到击球点的高度），整拍不再跟着高度/时机变来变去。
// ---------------------------------------------------------------------------
bool sideSwingAutoTiered(int side, int zone, int tier, float timingOffset)
{
	if (gameState != GS_PLAYING) return false;
	if (match.pointPause > 0.0f) return false;
	PlayerState& ps = stateOf(side);
	if (ps.swing > 0.0f) return false;			// 正在挥拍，不叠加

	int action = autoSwingActionForCurrentBall(side);
	bool ok = tryHitAtTiered(side, ball.pos, action, zone, tier, timingOffset);
	if (ps.swing > 0.0f) ps.pendingAuto = true;	// 命中时只允许在正常 / 扣杀之间兜底，绝不改成放高球
	return ok;
}

bool sideSwingAuto(int side, int zone)
{
	// 旧入口：默认中档、甜区时机（教程 / 自检 / 教程按钮用）
	return sideSwingAutoTiered(side, zone, 1, 0.0f);
}

// ---------------------------------------------------------------------------
// 判定窗内的命中结算：把「这一拍」变成球的速度
// 参数：side —— int，0 玩家 / 1 AI
// 说明：
//   1) 判定窗从起挥拍 10% 一直开到 80%（约 0.32 秒），窗外每一帧都判一次，
//      所以「球在框里按下去」一定打得中，提前半拍按下去也能追上球；
//   2) 判定用「此刻」的拍面盒子，盒子跟着挥拍动作一起扫过去；
//   3) 出球点直接用球当前的位置，绝不挪动球。
// ---------------------------------------------------------------------------
// 把「按下时机偏差」换算成连续球速倍率、左右误差与纵深误差
// 说明：越接近最佳时机力度越高（最高 1.20）；偏早侧更快渐近 0.90，偏晚侧更缓渐近 0.95，
//       同时逐步叠加偏短/偏长与少量左右误差；误差上限收紧到不会把球直接推出台外，
//       避免「明明打到了却突然飞出桌面」的随机失分。
// 参数：ps        —— const PlayerState&，含 pendingTiming / powerMul
//       power     —— float&，输出最终速度倍率（含道具力量加成）
//       timingPower —— float&，输出纯时机力度（渐近 0.90~1.20，用于拖尾 / 音效）
//       aimErrX   —— float&，输出左右偏差（米）
//       depthDelta—— float&，输出纵深偏差（米）
//       quality   —— int&，输出旧反馈标签（仅兼容 HUD，不参与力度）
static void shotModifiers(const PlayerState& ps, float& power, float& timingPower,
	float& aimErrX, float& depthDelta, int& quality)
{
	float off = ps.pendingTiming;				// 正 = 偏早，负 = 偏晚
	float a = fabsf(off);
	timingPower = shotPowerForTiming(off);
	power = ps.powerMul * timingPower;
	quality = shotTimingQuality(off);

	// 只有超出普通时机范围（130ms 以后）才逐渐叠加失误惩罚，普通击球保持原版手感
	float weak = (a - SHOT_POWER_BASE_WINDOW) / (SHOT_POWER_WINDOW - SHOT_POWER_BASE_WINDOW);
	if (weak < 0.0f) weak = 0.0f;
	if (weak > 1.0f) weak = 1.0f;
	float weakK = weak * weak;					// 130ms 附近几乎无感，200ms 以后才明显

	// 偏早偏短、偏晚偏长；最差时约 ±0.16 米，配合 solveShotByTiming 的台内夹取，不会飞出桌面
	depthDelta = -off * 0.8f * weakK;
	if (depthDelta < -0.16f) depthDelta = -0.16f;
	if (depthDelta > 0.16f) depthDelta = 0.16f;

	// 普通时机不额外偏左右，明显偏早/偏晚才逐渐加误差（最大 0.06 米）
	float lateral = 0.06f * weakK;
	aimErrX = (rand01() * 2.0f - 1.0f) * lateral;
}

static void resolveHit(int side)
{
	PlayerState& ps = stateOf(side);
	if (!ps.hitPending) return;

	float progress = 1.0f - ps.swing / SWING_TIME;

	// 发球：球还握在手里，挥到固定击球点就从手心起飞
	if (ps.pendingServe) {
		if (progress < 0.42f) return;
		glm::vec3 from = ball.pos;
		// 发球不判按下时机，固定用原正常击球的 100% 力度（0.90~1.20 的中间基准）；
		// 道具「力量 +30%」：发球也吃这个倍率；发球仍走两跳轨迹（先己方台面、再对方台面）
		float timingPower = 1.0f;
		glm::vec3 v = solveServe(from, side, ps.pendingZone, ps.powerMul * timingPower);
		ballLaunch(from, v, side, timingPower);
		ps.lastShotPower = timingPower;
		ps.lastShotQuality = 1;
		ps.lastShotOffset = 0.0f;
		ps.shotFeedbackT = 0.0f;
		ps.pendingServe = false;
		ps.hitPending = false;
		return;
	}

	// 判定窗从起挥拍一路开到 SWING_WINDOW_END（约 0.36 秒），给足预判时间
	if (progress > SWING_WINDOW_END) {
		ps.hitPending = false;							// 窗关了：这一拍挥空
		return;
	}

	// 球还活着、不是自己刚打的、已经在本方台面弹过，才谈命中
	bool legal = ball.active && ball.lastHitter != side && ball.bouncedOn[side];
	if (!legal) return;

	// 玩家的盒子就是他看到的那一个（grow = 1）；AI 给一点宽容度，免得它总是挥空
	float grow = (side == 0) ? 1.0f : 1.15f;

	if (progress < CONTACT_MIN) return;			// 手臂还在准备姿势，先不打

	// 判定窗：从 10% 一直开到 80%（约 0.32 秒）。窗外每一帧都拿「此刻」的拍面盒子
	// 判一次，球哪一帧在盒子里，就哪一帧弹出去——所以「球在框里按下去」一定打得到，
	// 提前半拍按下去也能追上球；出球点直接用球当前位置，球绝不位移。
	// 自动选动作的玩家这一拍：动作在按键时已经定死（看球飞到击球点的高度）；
	// 命中瞬间只在「正常击球 / 扣杀」之间做容错兜底，绝不改成放高球。
	if (ps.pendingAuto) {
		int byH = autoSwingActionForHeight(ball.pos.y);
		int act = -1;
		if (ballInReach(side, ball.pos, byH, grow)) act = byH;
		else if (ballInReach(side, ball.pos, 1, grow)) act = 1;
		else if (ballInReach(side, ball.pos, 2, grow)) act = 2;
		if (act < 0) return;
		if (act != ps.pendingAction) {
			ps.pendingAction = act;
			ps.swingType = swingTypeForAction(act);
		}
	}
	else if (!ballInReach(side, ball.pos, ps.pendingAction, grow)) return;

	// 球飞到「预判的最佳击球点」那一刻才出球：这一拍之前手臂就在那儿等它，
	// 所以出球时拍面正好压在球上
	float elapsed = SWING_TIME - ps.swing;
	if (ps.contactValid && elapsed < ps.contactT - 0.02f) return;

	// 兜底：拍面确实在球旁边才出球。够不着（球从这个框的远端擦过去）就宁可挥空，
	// 也不做「空气球」；够得着的情况下拍面离球一般只有 2~6 厘米。
	// ★教程里球是钉在玩家判定框中心不动的（tutorialFreezeBall），这一条不拦：
	//   新手按了键就该看见球飞出去，不然又变成「按了没反应」。
	glm::vec3 pf = paddleFaceWorldPos(rigOf(side));
	if (!tutorialFreezeBall && glm::length(pf - ball.pos) > 0.22f) return;

	ps.hitPending = false;
	glm::vec3 from = ball.pos;
	// 连续力度由按下时机决定（0.90~1.20）；普通时机保持原版力度与落点，偏差很大时才逐步加失误
	float shotPower = 1.0f, timingPower = 1.0f, aimErrX = 0.0f, depthDelta = 0.0f;
	int quality = 1;
	shotModifiers(ps, shotPower, timingPower, aimErrX, depthDelta, quality);
	glm::vec3 v = solveShotByTiming(from, side, ps.pendingAction, ps.pendingZone,
		shotPower, aimErrX, depthDelta);
	ballLaunch(from, v, side, timingPower);
	ps.lastShotPower = timingPower;
	ps.lastShotQuality = quality;
	ps.lastShotOffset = ps.pendingTiming;
	ps.lastShotPos = from;
	ps.shotFeedbackT = 1.0f;
	if (side == 0) {
		playerHitCount++;		// 玩家把球打回去了，记一笔（教程判这一步有没有做到）
		// 新球来了：AI 重新准备，并按难度给这一拍定「反应延迟 + 预判误差」
		aiState.aiTried = false;
		aiState.aiReact = aiReactTime();
		aiState.aiAimValid = false;
		aiState.aiAimTimer = 0.0f;
		aiState.aiErrX = (rand01() * 2.0f - 1.0f) * aiAimErr();
		aiState.aiErrZ = (rand01() * 2.0f - 1.0f) * aiAimErr() * 0.6f;
	}
	else {
		aiHitCount++;			// AI 把球打回来了，记一笔
	}
}

// ---------------------------------------------------------------------------
// 开始一次挥拍（发球专用：球此刻还握在手里）
// 参数：side —— int，0 玩家 / 1 AI；zone —— int，想发到对面左/中/右
// ---------------------------------------------------------------------------
static void serveSwing(int side, int zone, int tier)
{
	(void)tier;										// 发球不判时机，固定 100% 基准力度
	PlayerState& ps = stateOf(side);
	if (ps.swing > 0.0f) return;
	if (ball.active) return;

	ps.swing = SWING_TIME;
	ps.swingType = swingTypeForAction(1);		// 发球用普通击球的挥拍
	ps.hitPending = true;
	ps.pendingAction = 1;
	ps.pendingZone = zone;
	ps.pendingTiming = 0.0f;
	ps.pendingServe = true;
	ps.pendingAuto = false;

	// ★发球就站在自己现在的这个位置发：清掉上一拍残留的自动侧移，
	//   否则发球瞬间会被旧的 slideTo 拽到另一边去（就是「人物瞬移」的原因）
	ps.slideFrom = ps.pos.x;
	ps.slideTo = ps.pos.x;
	ps.slideFromZ = ps.pos.z;
	ps.slideToZ = ps.pos.z;
	ps.slideT = 0.0f;
	ps.slideTime = 0.0f;
	ps.contactValid = false;		// 发球不做接触 IK，球就在手上
}

// ---------------------------------------------------------------------------
// 玩家发球：指定落点区域（J / K / L 触发 → 这里）
// 参数：zone —— int，0 左 / 1 中 / 2 右
// 返回：bool，true = 真的发出去了
// ---------------------------------------------------------------------------
void playerServe(int zone)
{
	// 猜球阶段：J 选左边，L 选右边（藏球方选放哪边 / 猜球方猜哪边）
	if (match.coinPhase == 1 || match.coinPhase == 2) {
		coinAction(0, zone == 0 ? 0 : (zone == 2 ? 1 : -1));
		return;
	}
	sideServe(0, zone);
}

// ---------------------------------------------------------------------------
// 任意一方发球（联机时 1 号位也要能发球）
// 参数：side —— int，0 近端 / 1 远端；zone —— int，0 左 / 1 中 / 2 右
// ---------------------------------------------------------------------------
void sideServe(int side, int zone, int tier)
{
	if (gameState != GS_PLAYING) return;
	if (match.pointPause > 0.0f) return;
	if (match.serveSide != side) return;
	if (ball.active || !ball.held) return;
	serveSwing(side, zone, tier);
}

// ---------------------------------------------------------------------------
// 玩家按 9 个击球键：动作 + 区域，交给 tryHitAt 判定
// 参数：action —— int，0 高球 / 1 正常 / 2 扣杀；zone —— int，0 左 / 1 中 / 2 右
// 返回：bool，true = 判定成功开始挥拍
// ---------------------------------------------------------------------------
bool playerSwing(int action, int zone)
{
	// 发球只走发球分支；击球一律起挥拍：够得着就打到，够不着就是挥空，
	// 挥完才能按下一拍（不能连按叠动作）
	return sideSwing(0, action, zone);
}

// ---------------------------------------------------------------------------
// 任意一方起挥拍（联机时 1 号位由对面的人控制）
// 参数：side —— int，0 近端 / 1 远端；action —— 0 高球 / 1 正常 / 2 扣杀；
//       zone —— 0 左 / 1 中 / 2 右
// 返回：bool，true = 够得着、规则允许、已经开始挥拍
// ---------------------------------------------------------------------------
bool sideSwingTiered(int side, int action, int zone, int tier, float timingOffset)
{
	return tryHitAtTiered(side, ball.pos, action, zone, tier, timingOffset);
}

bool sideSwing(int side, int action, int zone)
{
	// 旧入口：默认中档 + 甜区时机
	return sideSwingTiered(side, action, zone, 1, 0.0f);
}

// ---------------------------------------------------------------------------
// 按「方向 + 量」挪一步：两个方向共用同一套边界与球桌碰撞
// 参数：side —— int，0 近端 / 1 远端
//       mx   —— int，左右 -1/0/+1
//       mz   —— int，前后 -1/0/+1
//       dt   —— float，本 tick 时长
// ---------------------------------------------------------------------------
static void moveBy(int side, int mx, int mz, float dt)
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

	// 两个方向的活动区间是镜像的：0 号位在 z 正侧，1 号位在 z 负侧
	if (side == 0) {
		if (np.z > PLAYER_Z_MAX) np.z = PLAYER_Z_MAX;
		if (np.z < PLAYER_Z_MIN) np.z = PLAYER_Z_MIN;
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
static void updatePlayerMove(float dt)
{
	if (playerState.swing > 0.0f) return;		// 挥拍中交给自动滑步
	if (match.pointPause > 0.0f) return;
	if (tutorialLockMove()) return;				// 教程第 4 步：站定接球，人不许走
	if (keyDown[GLFW_KEY_LEFT_SHIFT] || keyDown[GLFW_KEY_RIGHT_SHIFT]) return;	// 调试相机时人不许动

	int mx = 0, mz = 0;
	if (keyDown[GLFW_KEY_A]) mx -= 1;
	if (keyDown[GLFW_KEY_D]) mx += 1;
	if (keyDown[GLFW_KEY_W]) mz -= 1;
	if (keyDown[GLFW_KEY_S]) mz += 1;

	moveBy(0, mx, mz, dt);
}

// ---------------------------------------------------------------------------
// 联机移动：我在球台的那一侧读键盘，另一侧吃「客机发来的输入帧」
// 多人房里我可能坐近端、也可能坐远端，甚至不在场上（观战，netSide = -1）；
// 所以不能再写死「0 号位 = 键盘、1 号位 = 网络」。
// 参数：dt —— float，固定 tick 时长
// ---------------------------------------------------------------------------
static void updateNetMove(float dt)
{
	for (int side = 0; side < 2; side++) {
		PlayerState& ps = stateOf(side);
		if (ps.swing > 0.0f) continue;				// 挥拍中交给自动滑步
		if (match.pointPause > 0.0f) continue;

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
// 挥拍中的自动滑步：把身体挪到「拍面能迎上球」的位置（球本身不动）
// 参数：side —— int；dt —— float
// 说明：x / z 一起插值（够身前的球要往前后走一点），滑完顺手做一次球桌碰撞，
//       免得为了够球把身体挪进球桌里。
// ---------------------------------------------------------------------------
static void updateSlide(int side, float dt)
{
	PlayerState& ps = stateOf(side);
	if (!ps.hitPending || ps.slideTime <= 0.0f) return;

	ps.slideT += dt;
	float u = ps.slideT / ps.slideTime;
	if (u >= 1.0f) {
		u = 1.0f;
		ps.slideTime = 0.0f;			// 滑完就清掉，免得下一次挥拍沿用旧目标
	}

	glm::vec3 np = ps.pos;
	np.x = ps.slideFrom + (ps.slideTo - ps.slideFrom) * u;
	np.z = ps.slideFromZ + (ps.slideToZ - ps.slideFromZ) * u;
	np = resolveTableCollision(np);
	ps.pos.x = np.x;
	ps.pos.z = np.z;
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

static void applyContactIK(int side, float dt)
{
	PlayerState& ps = stateOf(side);
	if (ps.swing <= 0.0f) return;
	if (!ps.hitPending) return;							// 发球/已出球都不做
	if (!ball.active || ball.lastHitter == side) return;

	float elapsed = SWING_TIME - ps.swing;
	float t = elapsed / SWING_TIME;
	if (t < CONTACT_MIN || t > 0.82f) return;			// 判定窗之外不介入

	// 球得在这只拍子的判定框里（玩家 = 画面上那个框，AI 稍微宽松）
	// ★ 这里用放大 1.7 倍的「预备框」：球还在框外一点点的时候手臂就先抬起来，
	//   等球真正进框时拍面已经到位了。放电玩的话这一步就是「提前挥拍」。
	//   命中判定仍然只认画面上那个原尺寸的框，所以看到多大还是打多大。
	float grow = (side == 0) ? 1.70f : 1.80f;
	if (!ballInReach(side, ball.pos, ps.pendingAction, grow)) return;

	PersonRig& rig = rigOf(side);
	const float armSide = (side == 0) ? 1.0f : -1.0f;	// 右手 / 左手
	const float yAnchor = (ps.pendingAction == 0) ? 0.72f
		: ((ps.pendingAction == 2) ? 1.28f : 0.98f);
	const float fwdAnchor = (side == 0) ? -0.38f : 0.38f;

	// ---- 第 1 步：在剩下的挥拍时间里，找「球最靠近手掌好打的位置」的那一刻 ----
	// 把未来一段时间里的球位逐点预推（含重力与台面反弹），取离锚点最近的一刻，
	// 这一拍就把手摆到那里去等球——所以是「预判 + 等球」，不是追着球屁股跑。
	float horizon = SWING_WINDOW_END * SWING_TIME - elapsed;	// 判定窗还剩多久
	if (horizon < 0.0f) horizon = 0.0f;

	float bestTau = 0.0f;
	float bestD = 1e9f;
	glm::vec3 anchor(ps.pos.x + armSide * 0.22f, yAnchor, ps.pos.z + fwdAnchor);
	for (float tau = 0.0f; tau <= horizon + 1e-4f; tau += 0.015f) {
		glm::vec3 p = predictBallPos(tau);
		float d = glm::length(p - anchor);
		if (d < bestD) { bestD = d; bestTau = tau; }
	}

	// ---- 第 2 步：手臂够不着（球最近点都离锚点 0.26 米开外）才小步挪脚 ----
	// 这一步放在摆手臂之前：先把站位凑近，手臂才够得着，否则永远是空气球。
	// 约束：每帧最多 1.5 m/s、整拍累计不超过 0.35 米，球桌 / 边界照旧拦。
	// ★教程第 4 步球是钉死不动的（tutorialLockMove），这时候绝对不许挪脚：
	//   球不动、人一挪就永远差那么一点，玩家会看到「人自己一直走、怎么按都打不到」。
	if (!tutorialLockMove()
		&& bestD > 0.22f && t >= 0.12f && t <= 0.62f && ps.chaseUsed < 0.50f) {
		glm::vec3 away = predictBallPos(bestTau) - anchor;
		float horiz = sqrtf(away.x * away.x + away.z * away.z);
		if (horiz > 0.02f) {
			float room = 0.50f - ps.chaseUsed;
			float step = 2.2f * dt;
			if (step > room) step = room;
			if (step > horiz) step = horiz;
			glm::vec3 np = ps.pos;
			np.x += away.x / horiz * step;
			np.z += away.z / horiz * step;
			np = resolveTableCollision(np);
			if (np.x > X_LIMIT) np.x = X_LIMIT;
			if (np.x < -X_LIMIT) np.x = -X_LIMIT;
			if (side == 0) {
				if (np.z < PLAYER_Z_MIN) np.z = PLAYER_Z_MIN;
				if (np.z > PLAYER_Z_MAX) np.z = PLAYER_Z_MAX;
			}
			ps.chaseUsed += sqrtf((np.x - ps.pos.x) * (np.x - ps.pos.x)
				+ (np.z - ps.pos.z) * (np.z - ps.pos.z));
			ps.pos.x = np.x;
			ps.pos.z = np.z;

			// 站位变了，锚点跟着变，重算一次「球最靠近哪一刻」
			anchor = glm::vec3(ps.pos.x + armSide * 0.22f, yAnchor, ps.pos.z + fwdAnchor);
			bestTau = 0.0f;
			bestD = 1e9f;
			for (float tau = 0.0f; tau <= horizon + 1e-4f; tau += 0.015f) {
				glm::vec3 p = predictBallPos(tau);
				float d = glm::length(p - anchor);
				if (d < bestD) { bestD = d; bestTau = tau; }
			}
		}
	}

	glm::vec3 aim = predictBallPos(bestTau);
	ps.contactPoint = aim;
	ps.contactValid = true;
	ps.contactT = elapsed + bestTau;			// 这一拍预计第几秒真正碰到球

	// ---- 第 3 步：手臂摆到那儿 ----
	float w = 0.0f;
	if (t < 0.18f)       w = (t - CONTACT_MIN) / (0.18f - CONTACT_MIN);
	else if (t <= 0.72f) w = 1.0f;
	else                 w = 1.0f - (t - 0.72f) / (0.82f - 0.72f);
	if (w <= 0.001f) return;

	ArmPose seed = swingKeyframePose(ps.swingType, t);
	ArmPose sol = seed;

	glm::vec3 target = aim;
	target.z += (side == 0) ? 0.01f : -0.01f;			// 拍面压在球上，不插进去
	target.x -= armSide * 0.02f;

	solvePaddleIK(rig, target, sol, 26);

	ArmPose mix;
	mix.shoulder = seed.shoulder + (sol.shoulder - seed.shoulder) * w;
	mix.shoulderZ = seed.shoulderZ + (sol.shoulderZ - seed.shoulderZ) * w;
	mix.elbow = seed.elbow + (sol.elbow - seed.elbow) * w;
	mix.wrist = seed.wrist + (sol.wrist - seed.wrist) * w;
	poseArm(rig, mix.shoulder, mix.elbow, mix.wrist, mix.shoulderZ);
}

// ---------------------------------------------------------------------------
// AI 预判球路：拿球现在的速度和位置往后积分，找出「球飞到我这一半场、已经弹过台、
// 高度又正好是拍子好打」的那个点，交给 AI 当跑位目标（前后左右都算）。
//
// 参数：aimOut —— glm::vec3&（输出），x = 预判击球点横向位置，z = 对应的 AI 站位（已夹在活动范围内）
// 返回：bool —— true 表示算到了一个能打的点；false 表示这一拍威胁不到我
//               （球压根没过来、或者飞出去太远了）
//
// 说明：
//   1. 积分用 1/120 秒步长、最多 4 秒，重力和台面弹性跟 Ball::ballStep 是同一套，
//      所以「弹台之后高高弹起」这种球也能算准；
//   2. 只看不写——球的位置一点都不会被这个函数改动；
//   3. 挑点规则：弹台之后 1.6 秒内的样本里，只保留「AI 站得过去且球在身前够得着」的点，
//      再取高度最接近胸口（1.02 米）的；高球会等它落到可击高度再上去/后退接，
//      同时给时间一点小惩罚，让 AI 优先选早一点的球，而不是傻等最后一下。
// ---------------------------------------------------------------------------
static bool aiPlanAim(glm::vec3& aimOut)
{
	const float tableTop = TABLE_HEIGHT + BALL_RADIUS;
	const float hx = TABLE_WIDTH * 0.5f;
	const float hz = TABLE_LENGTH * 0.5f;
	const float step = 1.0f / 120.0f;

	glm::vec3 p = ball.pos;
	glm::vec3 v = ball.vel;

	bool bounced = ball.bouncedOn[1];		// 已经在我这半场弹过了吗
	float bounceT = 0.0f;					// 弹台发生在第几秒
	float t = 0.0f;
	float bestScore = 1e9f;
	glm::vec3 best(0.0f);
	bool found = false;

	for (int i = 0; i < 480; ++i) {			// 480 * (1/120) = 4 秒
		v.y -= GRAVITY * step;
		glm::vec3 np = p + v * step;

		// 台面反弹（判据与 Ball::ballStep 保持一致）
		if (v.y < 0.0f && p.y >= tableTop && np.y < tableTop
			&& fabsf(np.x) <= hx + BALL_RADIUS && fabsf(np.z) <= hz + BALL_RADIUS) {
			np.y = tableTop;
			v.y = -v.y * 0.86f;
			v.x *= 0.99f;
			v.z *= 0.99f;
			if (np.z < 0.0f) {				// 落在我这半场：记下弹台时刻
				bounced = true;
				bounceT = t;
			}
		}
		p = np;
		t += step;

		if (!bounced) continue;						// 还没弹台，先继续往后算
		if (t - bounceT > 1.6f) break;				// 弹台后 1.6 秒都没合适的就不追了
		if (p.z > -0.15f || p.z < -3.0f) continue;	// 不在我这半场
		if (fabsf(p.x) > 2.4f) continue;			// 偏得太远，跑过去也没用

		// 先看这个击球点 AI 能不能站过去：AI 要站在球后面约 0.32 米，
		// 站进场地允许范围（AI_Z_MIN~AI_Z_MAX）以后，球还得在身前够得着。
		// 以前只找「高度接近 1 米」的点，会选到球贴着网、AI 根本站不过去的位置，
		// 结果高球弹起来后 AI 站着不动也不后退；现在站不到的候选直接跳过。
		float rawStandZ = p.z - 0.32f;
		float standZ = clampf(rawStandZ, AI_Z_MIN, AI_Z_MAX);
		float gap = p.z - standZ;					// 球在 AI 身前多远（正 = 在前方）
		if (gap < 0.10f || gap > 0.70f) continue;
		float outZ = fabsf(rawStandZ - standZ);		// 站出边界的距离，越小越容易跑到

		// 打分：越接近胸口高度（1.02 米）越好；太高（扣杀框也够不到）等它落下来；
		// 贴台面太低重罚；给时间一点小惩罚，优先选早一点能打的点。
		float score = fabsf(p.y - 1.02f) + 0.20f * (t - bounceT) + outZ * 2.2f;
		if (p.y > 1.48f) score += (p.y - 1.48f) * 3.0f;
		if (p.y < tableTop + 0.08f) score += 2.0f;
		if (score < bestScore) {
			bestScore = score;
			best = p;
			best.z = standZ;							// 直接存这个击球点对应的站位（球点 z - 0.32，夹在活动范围内）
			found = true;
		}
	}

	if (!found) return false;
	aimOut = best;
	return true;
}

// ---------------------------------------------------------------------------
// AI：发球 + 预判跑位（前后左右）+ 接球
// 参数：dt —— float，本帧时间（秒）
//
// 跑位逻辑：
//   1. 玩家一出手，就按难度给这一拍加一个「反应延迟」和「预判误差」；
//   2. 球在空中时按难度每隔 0.10~0.25 秒重算一次预判点（球撞网、被击回都会重新算）；
//   3. 目标站位 = 预判点再往后退 0.32 米（让击球点落在身体前面），
//      前后夹在 AI_Z_MIN ~ AI_Z_MAX（再往前就进桌了，再往后就撞长椅）；
//   4. 按 aiSpeed() 逐帧挪，左右和前后都限速，所以「跑不到位」是真实存在的；
//   5. 球不朝我飞（或者球在我手上）时，慢慢退回中间站位。
// ---------------------------------------------------------------------------
static void updateAI(float dt)
{
	// 该 AI 发球：等一小会儿再发，发球区域随机
	if (match.serveSide == 1 && !ball.active && !match.over && match.pointPause <= 0.0f) {
		if (aiState.serveTimer > 0.0f) aiState.serveTimer -= dt;
		else {
			int zone = (int)(rand01() * 3.0f);
			if (zone > 2) zone = 2;
			serveSwing(1, zone, 1);
			aiState.serveTimer = 1.5f;
		}
		return;
	}

	if (!ball.active || ball.lastHitter != 0) return;

	// ---- 1) 计时器 ----
	if (aiState.aiReact > 0.0f) aiState.aiReact -= dt;
	if (aiState.aiAimTimer > 0.0f) aiState.aiAimTimer -= dt;

	// ---- 2) 预判：球是玩家打过来的，就每 0.25 秒重算一次落点 ----
	if (aiState.aiAimTimer <= 0.0f) {
		glm::vec3 aim;
		if (aiPlanAim(aim)) {
			// 规划结果已经是 AI 的站位（含前后），再叠加这一拍按难度给的固定误差并夹回活动范围
			float ax = aim.x + aiState.aiErrX;
			float az = aim.z + aiState.aiErrZ;
			aiState.aiAim = glm::vec3(clampf(ax, -X_LIMIT, X_LIMIT), 0.0f,
									  clampf(az, AI_Z_MIN, AI_Z_MAX));
			aiState.aiAimValid = true;
		}
		else {
			aiState.aiAimValid = false;						// 这球我够不着，回中
		}
		aiState.aiAimTimer = aiPlanTime();
	}

	// ---- 3) 跑位（挥拍中不动，反应延迟内也不动）----
	if (aiState.swing <= 0.0f && aiState.aiReact <= 0.0f) {
		glm::vec3 tgt = aiState.pos;
		float sp = 0.0f;
		if (aiState.aiAimValid) {
			tgt = aiState.aiAim;
			sp = aiSpeed();
		}
		else {
			tgt = glm::vec3(0.0f, 0.0f, AI_Z);					// 慢慢回中
			sp = aiSpeed() * 0.55f;
		}

		float stepX = sp * dt;
		float stepZ = sp * dt;									// 前后和左右同速：高球要退得回去、短球要上得去
		glm::vec3 np = aiState.pos;
		np.x += clampf(tgt.x - np.x, -stepX, stepX);
		np.z += clampf(tgt.z - np.z, -stepZ, stepZ);
		np.x = clampf(np.x, -X_LIMIT, X_LIMIT);
		np.z = clampf(np.z, AI_Z_MIN, AI_Z_MAX);
		aiState.pos = np;
	}

	// ---- 4) 选挥拍方式：看「挥到击球点那一刻球会有多高」，不是看现在 ----
	// 这里踩过坑：球刚从台面弹起时只有 0.6 米，如果拿「当前高度」判断，
	// AI 每一拍都会判成低球去挑，看起来就是从头到尾只会放高球。
	// 所以先用 predictBallPos 推出挥拍命中那一瞬间球的高度，再决定用哪种动作。
	glm::vec3 contact = predictBallPos(SWING_TIME * SWING_IMPACT_T);
	float cy = (ball.pos.y > contact.y) ? ball.pos.y : contact.y;	// 当前/击球点哪个更高按哪个选，别把高球漏成平打

	int aiAction = 1;
	if (cy >= 1.00f) {
		aiAction = 2;									// 偏高来球：直接扣杀（正常来回球击球点约 0.95~1.05m）
	}
	else if (cy < TABLE_HEIGHT + 0.10f && ball.vel.y < 0.0f) {
		aiAction = 0;									// 贴着台面还在往下掉 → 只能挑起来
	}
	else {
		aiAction = 1;									// 中间段 → 正常平击
	}

	// 够不着就按「进攻优先」换一种挥拍方式：扣杀 → 正常 → 高球
	// （每个档位都会换，避免高球来了还死认一种动作挥空；档位差异由速度/反应/范围/失误决定）
	bool canNow = ballInReach(1, ball.pos, aiAction, aiReachGrow());
	bool canSoon = ballInReach(1, contact, aiAction, aiReachGrow() * 0.85f);
	if (!canNow && !canSoon) {
		const int alt[3] = { 2, 1, 0 };
		for (int i = 0; i < 3; i++) {
			if (alt[i] == aiAction) continue;
			if (ballInReach(1, ball.pos, alt[i], aiReachGrow())
				|| ballInReach(1, contact, alt[i], aiReachGrow() * 0.85f)) {
				aiAction = alt[i];
				canNow = ballInReach(1, ball.pos, alt[i], aiReachGrow());
				break;
			}
		}
	}

	// 起挥时机：球现在就在盒子里，或者（大师档）预判它会飞进盒子——都提前起拍，
	// 判定窗会一直开着等球过来
	bool readyNow = ballInReach(1, ball.pos, aiAction, aiReachGrow());
	bool readySoon = aiIsMaster()
		&& ballInReach(1, contact, aiAction, aiReachGrow() * 0.85f)
		&& contact.z < aiState.pos.z + 0.10f;			// 只对朝我飞过来的球提前挥

	if (!aiState.aiTried && aiState.swing <= 0.0f && ball.bouncedOn[1]
		&& (readyNow || readySoon)) {
		int action = aiAction;

		// 落点：普通 AI 三块随机；大师档专打玩家站位的反方向（玩家偏右就压他左边）
		int zone = (int)(rand01() * 3.0f);
		if (zone > 2) zone = 2;
		if (aiIsMaster()) {
			float px = playerState.pos.x;
			if (px > 0.45f) zone = 0;					// 玩家偏右 → 打左边
			else if (px < -0.45f) zone = 2;				// 玩家偏左 → 打右边
			else zone = 1;								// 玩家在中间 → 直接顶身
			if (rand01() < 0.20f) {						// 偶尔变一下，别太机械
				zone = (int)(rand01() * 3.0f);
				if (zone > 2) zone = 2;
			}
		}

		// AI 和玩家共用同一套连续时机力度：时机越准力度越大（1.20~0.90），不再先分档再算力度。
		float aiTiming = 0.0f;
		float qr = rand01();
		if (qr < AI_SWEET_TABLE[aiIdx()]) {
			aiTiming = (rand01() * 2.0f - 1.0f) * 0.025f;					// 甜区
		}
		else if (qr > 1.0f - AI_WEAK_TIMING_TABLE[aiIdx()]) {
			float mag = randRange(0.170f, 0.240f);						// 勉强：超过 ±160ms，力度偏低并偏短/偏长
			aiTiming = (rand01() < 0.5f) ? mag : -mag;
		}
		else {
			float mag = randRange(0.050f, 0.150f);						// 正常窗 ±40~160ms
			aiTiming = (rand01() < 0.5f) ? mag : -mag;
		}

		// AI 不是无敌的：按难度有概率反应不过来（当作失误，直接放弃）
		if (rand01() < aiMiss()) {
			aiState.aiTried = true;
			return;
		}
		if (tryHitAtTiered(1, ball.pos, action, zone, 1, aiTiming)) {
			aiState.aiTried = true;
			// 排错用：设了环境变量 AI_ACT_DBG=1 才会打印每一拍用的是哪种动作
			static int actDbg = -1;
			if (actDbg < 0) { const char* e = getenv("AI_ACT_DBG"); actDbg = (e && e[0] == '1') ? 1 : 0; }
			if (actDbg) {
				printf("[AI动作] %s  现在y=%.2f  接触y=%.2f\n",
					   action == 2 ? "扣杀" : (action == 0 ? "高球" : "正常"), ball.pos.y, cy);
			}
		}
	}
}

// ---------------------------------------------------------------------------
// 每帧把状态写回场景节点，并推进动作动画
// 参数：side —— int；dt —— float
// ---------------------------------------------------------------------------
static void syncPerson(int side, float dt)
{
	PlayerState& ps = stateOf(side);
	PersonRig& rig = rigOf(side);

	// 走位：按这一帧的实际位移推进步态（螃蟹步在 poseLegs 里按 lateral 处理）
	glm::vec3 delta(0.0f);
	if (rig.root != NULL) {
		delta = ps.pos - rig.root->position;
		rig.root->position = ps.pos;
	}
	float maxPerFrame = (side == 0) ? PLAYER_SPEED * dt : aiSpeed() * dt;

	if (ps.sit > 0.01f) {
		// 局间休息：坐姿直接盖掉步态和手臂（不然腿还在迈步，人是「站着劈叉」）；
		// 身体律动也一起归位，别让倾斜的姿势带到椅子上
		poseSit(rig, ps.sit);
		rig.walkAmount = 0.0f; rig.walkFwd = 0.0f; rig.walkLateral = 0.0f;
		rig.bodyLeanFwd = 0.0f; rig.bodyLeanSide = 0.0f; rig.bodyDrop = 0.0f;
		if (rig.root != NULL) { rig.root->rotation.x = 0.0f; rig.root->rotation.z = 0.0f; }
		// 左臂交给 poseSit 摆（弯肘搭腿），这里不再强行归零
	}
	else {
		// 步态要「相对小人自己」的位移：1 号位面朝 +Z，世界 x / z 都要取反
		float lx = (side == 0) ? delta.x : -delta.x;		// 正 = 往自己的右边
		float lz = (side == 0) ? -delta.z : delta.z;		// 正 = 往自己的前边
		updateWalk(rig, lx, lz, maxPerFrame > 0.001f ? maxPerFrame : 0.001f, dt);

		// 身体律动：走位倾斜 / 每步一沉 + 挥拍发力（前压 / 下沉）+ 左臂反向摆动 / 配平
		int swingType = -1;
		float swingT = 0.0f;
		if (ps.swing > 0.0f) {
			swingType = ps.swingType;
			swingT = 1.0f - ps.swing / SWING_TIME;
		}
		float bodyY = poseBody(rig, swingType, swingT, dt);
		if (rig.root != NULL) rig.root->position.y = ps.pos.y + bodyY;
	}

	// 脚步音：只看玩家，走起来了就每隔 0.3 秒轻轻响一下（音量压得很低）
	if (side == 0) {
		static float stepTimer = 0.0f;
		float moved = sqrtf(delta.x * delta.x + delta.z * delta.z);
		bool walking = (moved > 0.004f) && (ps.swing <= 0.0f);
		if (walking) {
			stepTimer += dt;
			if (stepTimer >= 0.30f) {
				stepTimer = 0.0f;
				audioPlay("step", 0.22f);
			}
		}
		else {
			stepTimer = 0.0f;
		}
	}

	// 挥拍动画由 matchUpdate 统一推进，这里只在「没在挥拍、也不是坐着」时回到准备姿势
	if (ps.swing <= 0.0f && ps.sit <= 0.01f) {
		ps.swing = 0.0f;
		poseArm(rig, SHOULDER_BASE, ELBOW_BASE, WRIST_BASE, 0.0f);
	}
}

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
	gameState = GS_PLAYING;
	matchResetBall();

	// 道具赛：开局时三块道具板收起来，球拍恢复原大小、道具效果清零
	showItemPads(false);
	clearItemEffects(0);
	clearItemEffects(1);

	// 开局：坐姿和局间朝向全部清干净（上一场可能是坐着的状态直接回的菜单）
	if (playerRig.root != NULL) playerRig.root->rotation.y = 0.0f;
	if (aiRig.root != NULL) aiRig.root->rotation.y = 180.0f;
	lookApplyFaces();				// 联机时开局前刚收到对面外观，这里确保脸是对的
	lookApplyBodies();				// 身体颜色同理（单机 AI 固定原木色，我方 = 外观页选的颜色）

	updatePlayCamera();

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

	aiState.hitPending = false;
	aiState.pendingServe = false;
	aiState.swing = 0.0f;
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

	// 「回合开始」提示音：双方站位就绪、球已到手，正好播这一声
	audioPlay("round", 0.7f);
}

// ---------------------------------------------------------------------------
// 球是不是已经出界（飞得离场地太远）
// ---------------------------------------------------------------------------
static bool ballOutOfPlay()
{
	if (fabsf(ball.pos.x) > 2.6f) return true;
	if (fabsf(ball.pos.z) > BALL_Z_OUT) return true;
	// 不再用「快碰到天花板」判出界：ballStep 撞到天花板会正常反弹并压低速度，
	// 旧阈值 ROOM_HEIGHT-0.1 比天花板碰撞高度还低，球一碰顶就被直接判死。
	return false;
}

// ---------------------------------------------------------------------------
// 局间休息：一局打完的那 10 秒，两个人走到场边的长椅上坐下，快结束时再走回来
//
// 为什么用「停顿已经过去多少秒」算进度，而不是自己攒计时器：
//   停顿本身就在 match.pointPause 里倒数，用它反推 el 永远和真实停顿同步，
//   帧率怎么抖都不会出现「人还没站起来比赛就开始了」。
//
// 时间轴（el = ROUND_END_PAUSE - pointPause）：
//   0.0 ~ 1.6  走过去（朝向从原朝向转到面朝球桌）
//   1.6 ~ 2.1  坐下（sit 0→1，同时把根节点压到椅面高度）
//   2.1 ~ 8.5  坐着（整场结束时不再起身，就一直坐着）
//   8.5 ~ 10.0 起身走回起始站位（下一回合开始时正好站在该站的地方，不会瞬移）
// ---------------------------------------------------------------------------
static glm::vec3 seatPosOf(int side)
{
	return (side == 0) ? glm::vec3(2.72f, -0.02f, 0.60f) : glm::vec3(-2.72f, -0.02f, -0.60f);
}

static float seatYawOf(int side)
{
	return (side == 0) ? 90.0f : -90.0f;		// 两侧长椅都在 ±X，坐下后转身面朝球桌
}

static float smooth01(float u)
{
	if (u < 0.0f) u = 0.0f;
	if (u > 1.0f) u = 1.0f;
	return u * u * (3.0f - 2.0f * u);
}

static void updateSeatCinematic()
{
	const float walkT = 1.6f;
	const float sitT = 0.5f;
	const float backT = 1.5f;
	const float backStart = ROUND_END_PAUSE - backT;

	float el = ROUND_END_PAUSE - match.pointPause;
	bool finalEnd = match.over;					// 整场打完就不起身了

	for (int side = 0; side < 2; side++) {
		PlayerState& ps = (side == 0) ? playerState : aiState;
		PersonRig& rig = (side == 0) ? playerRig : aiRig;
		if (rig.root == NULL) continue;

		if (!ps.seatInit) {
			ps.seatFrom = ps.pos;
			ps.seatYaw0 = rig.root->rotation.y;
			ps.seatInit = true;
		}

		glm::vec3 seat = seatPosOf(side);
		float yawSeat = seatYawOf(side);
		glm::vec3 start = glm::vec3(0.0f, 0.0f, (side == 0) ? 2.10f : AI_Z);

		if (el < walkT) {
			float u = smooth01(el / walkT);
			ps.pos = ps.seatFrom + (seat - ps.seatFrom) * u;
			ps.pos.y = 0.0f;
			rig.root->rotation.y = ps.seatYaw0 + (yawSeat - ps.seatYaw0) * u;
			ps.sit = 0.0f;
		}
		else if (el < walkT + sitT) {
			float u = (el - walkT) / sitT;
			ps.pos = seat;
			ps.pos.y = seat.y * u;
			rig.root->rotation.y = yawSeat;
			ps.sit = u;
		}
		else if (finalEnd || el < backStart) {
			ps.pos = seat;
			rig.root->rotation.y = yawSeat;
			ps.sit = 1.0f;
		}
		else {
			float u = smooth01((el - backStart) / backT);
			ps.pos = seat + (start - seat) * u;
			ps.pos.y = seat.y * (1.0f - u);
			rig.root->rotation.y = yawSeat + (ps.seatYaw0 - yawSeat) * u;
			ps.sit = 1.0f - u;
		}
	}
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
	// animateSwing 先摆关键帧，applyContactIK 再把拍面拉到球上（有接触点时才做）
	if (playerState.swing > 0.0f) {
		animateSwing(playerRig, playerState.swing, playerState.swingType, dt);
		applyContactIK(0, dt);
		resolveHit(0);
	}
	if (aiState.swing > 0.0f) {
		animateSwing(aiRig, aiState.swing, aiState.swingType, dt);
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
	if (gameState == GS_PLAYING || gameState == GS_OVER) updatePlayCamera();
}

// ---------------------------------------------------------------------------
// 客机专用：只摆姿势、只推进挥拍动画，一点玩法都不算
// 参数：dt —— float，本帧时间
// 说明：位置/球位/比分已经由网络快照写好了，这里只负责「把动作演出来」，
//       否则客机会看到两个僵在原地的小人和一个不动的球拍。
// ---------------------------------------------------------------------------
// 场下观战：把房间成员表里「不在场上」的人摆到两条长椅的空位上
// 说明：场上永远是 2 人，第 3、4 个人坐在椅子上等；单人/双人房里干脆藏起来。
// ---------------------------------------------------------------------------
static void benchUpdate()
{
	for (int i = 0; i < 2; i++) {
		if (benchRig[i].root != NULL) benchRig[i].root->visible = 0;
	}

#ifndef NET_DISABLED
	if (!netInMatch()) return;

	int cnt = netRoomMemberCount();
	int seat = 0;
	for (int k = 0; k < cnt && seat < 2; k++) {
		NetMemberInfo mi;
		if (!netRoomMemberAt(k, mi)) continue;
		if (mi.flags & NET_MB_PLAYING) continue;		// 正在打球的人不坐椅子
		if (benchRig[seat].root == NULL) { seat++; continue; }
		benchRig[seat].root->visible = 1;
		poseSit(benchRig[seat], 1.0f);
		seat++;
	}
#endif
}

// ---------------------------------------------------------------------------
void matchVisualTick(float dt)
{
	tickShotFeedback(dt);
	if (playerState.swing > 0.0f) animateSwing(playerRig, playerState.swing, playerState.swingType, dt);
	if (aiState.swing > 0.0f) animateSwing(aiRig, aiState.swing, aiState.swingType, dt);

	syncPerson(0, dt);
	syncPerson(1, dt);

	// 球节点跟着球心走（客机不跑物理，只搬位置）
	if (ballNode != NULL) ballNode->position = ball.pos;

	// 击球范围盒照旧贴着各自的拍面（客机只有观感，不参与判定）
	if (reachBoxNode != NULL) {
		int visAction = (playerState.swing > 0.0f) ? playerState.pendingAction : 1;
		glm::vec3 half = reachHalfExtents(visAction, true);
		reachBoxNode->position = reachBoxCenter(0, visAction);
		reachBoxNode->scale = glm::vec3(half.x * 2.0f, half.y * 2.0f, half.z * 2.0f);
	}
	if (reachBoxNode2 != NULL) {
		int visAction = (aiState.swing > 0.0f) ? aiState.pendingAction : 1;
		glm::vec3 half = reachHalfExtents(visAction, true);		// 联机对面也是真人
		reachBoxNode2->position = reachBoxCenter(1, visAction);
		reachBoxNode2->scale = glm::vec3(half.x * 2.0f, half.y * 2.0f, half.z * 2.0f);
	}

	benchUpdate();
	updatePlayCamera();
}

// ---------------------------------------------------------------------------
// 比赛视角：挂在玩家身后（距离由 camOffset 决定，可现场调试）
// 说明：
//   camOffset —— 相机相对玩家脚底的位置（世界坐标，+z 向后退）
//   playYaw / playPitch —— 转头角度，鼠标拖动改
//   Shift + 方向键 / W S 可以边看边挪相机，Backspace 复位
// ---------------------------------------------------------------------------
void updatePlayCamera()
{
	// ---- 观战：坐在椅子上，绕球桌中心环绕（多人房间的第 3、4 人）----
	// 不挂在任何小人身后，而是以球桌中心为圆心转一圈，鼠标拖动就能从任意角度看清对局。
	if (netMode && netSide < 0) {
		float cy = glm::radians(specYaw);
		float cp = glm::radians(specPitch);
		glm::vec3 center(0.0f, 0.85f, 0.0f);
		float d = specDist;
		glm::vec3 eye(center.x + sinf(cy) * cosf(cp) * d,
			center.y + sinf(cp) * d,
			center.z + cosf(cy) * cosf(cp) * d);
		camera->eye = glm::vec4(eye, 1.0f);
		camera->at = glm::vec4(center, 1.0f);
		camera->up = glm::vec4(0.0f, 1.0f, 0.0f, 0.0f);
		return;
	}

	float yaw = glm::radians(playYaw);
	float pitch = glm::radians(playPitch);

	// 联机时本机可能在远端（1 号位）：相机挂到对面那个人身后，视线方向整体镜像
	bool farSide = (netMode && netSide == 1);
	float zs = farSide ? -1.0f : 1.0f;

	// 视线方向：yaw 左右转，pitch 向下看（远端的 -z 变成 +z）
	glm::vec3 dir(sinf(yaw) * cosf(pitch), -sinf(pitch), -cosf(yaw) * cosf(pitch) * zs);

	glm::vec3 base = farSide ? aiState.pos : playerState.pos;
	glm::vec3 eye = base + glm::vec3(camOffset.x, camOffset.y, camOffset.z * zs);
	glm::vec3 at = eye + dir;

	// 局间：两个人走去长椅坐着，镜头不能还挂在「坐在椅子上的人」身后（会对着墙），
	// 于是从打分那一刻的机位平滑摇到「场边观战」的位置，把整张球桌和两张长椅框进来。
	static bool watchInit = false;
	static glm::vec3 watchFromEye(0.0f);
	static glm::vec3 watchFromAt(0.0f, 1.0f, 0.0f);

	if (match.roundEnded && match.pointPause > 0.0f) {
		if (!watchInit) {
			watchInit = true;
			watchFromEye = glm::vec3(camera->eye);
			watchFromAt = glm::vec3(camera->at);
		}
		float el = ROUND_END_PAUSE - match.pointPause;		// 局间已经过了多少秒
		float up = smooth01(el / 1.4f);						// 0~1.4s 摇到观战机位
		float down = 1.0f - smooth01((el - 8.6f) / 1.3f);	// 8.6~9.9s 摇回比赛视角（人也在往回走）
		float w = up * down;
		if (w < 0.0f) w = 0.0f;
		if (w > 1.0f) w = 1.0f;

		glm::vec3 wEye(0.0f, 2.55f, 4.70f * zs);
		glm::vec3 wAt(0.0f, 0.80f, 0.0f);

		camera->eye = glm::vec4(watchFromEye * (1.0f - w) + wEye * w, 1.0f);
		camera->at = glm::vec4(watchFromAt * (1.0f - w) + wAt * w, 1.0f);
		camera->up = glm::vec4(0.0f, 1.0f, 0.0f, 0.0f);
		return;
	}

	watchInit = false;					// 下一局开始，镜头回到玩家脑后，重新记起点
	camera->eye = glm::vec4(eye, 1.0f);
	camera->at = glm::vec4(at, 1.0f);
	camera->up = glm::vec4(0.0f, 1.0f, 0.0f, 0.0f);
}