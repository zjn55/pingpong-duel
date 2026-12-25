// ===========================================================================
// game/MatchInternal.h —— 比赛模块「内部」共享头（只给 game/Match*.cpp 用，不对外）
//
// game/Match.cpp 拆成 6 个实现文件后共用同一套玩法私有常量、内联小工具、状态与函数：
//   · 常量 / 内联小工具：定义在本头文件（每个 .cpp 各得一份内部副本，C++11 允许）
//   · 可变状态（netMode / tick 输入 / 相持计数 / 道具音效计数 ...）：定义在 Match.cpp
//   · 跨文件调用的内部函数：原型在这里，实现在各自 .cpp
// 真正的对外接口仍然只由 game/Match.h 声明。
// ===========================================================================
#pragma once
#include "Angel.h"
#include "Match.h"
#include "Ball.h"
#include "Appearance.h"
#include "../core/Globals.h"
#include "../core/SceneGraph.h"
#include "../world/Person.h"
#include "../world/Scoreboard.h"
#include "../audio/Audio.h"
#include <cmath>
#include <cstdlib>

// ---------------------------------------------------------------------------
// 内部常量（原来在 Match.cpp 文件开头；改为每编译单元一份内部副本）
// ---------------------------------------------------------------------------
const float SLIDE_MAX = 0.28f;			// 自动够球时身体最多侧移多少米（不许瞬移）
const float PLAYER_Z_MIN = 0.95f;
const float PLAYER_Z_MAX = 6.00f;		// 退台空间：可退到身后更远处接高球
const float BALL_Z_OUT = PLAYER_Z_MAX + 1.00f;	// 球飞过玩家身后 1 米才判出界
const float AI_Z = -2.10f;
const float AI_Z_MIN = -2.85f;			// AI 最后退到这里（再退就要撞到长椅了）
const float AI_Z_MAX = -1.68f;			// AI 最前只到球台端边外一点点
const float X_LIMIT = 2.20f;			// 左右活动范围
const float CONTACT_T = 0.47f;			// 挥拍到 47% 是动作上的「击球瞬间」（与 SWING_IMPACT_T 对齐）
// ---- 低球 / 正常 / 高球（扣杀）三段互不重叠的判定高度（球心世界高度，米）----
const float LOW_BALL_MIN_Y = 0.20f;		// 放高球最低可接高度（贴地救球）
const float LOW_BALL_MAX_Y = TABLE_HEIGHT;	// 低球上界 = 正常下界（0.76m）
const float HIGH_BALL_MIN_Y = 1.00f;	// 扣杀下界 = 正常上界（1.00m）
const float HIGH_BALL_MAX_Y = 1.55f;	// 扣杀最高可接高度
const float HIT_PAUSE_TIME = 0.35f;		// 普通击球起手瞬间的轻微停顿（秒）：只停一小下，不锁整段挥拍
const float SERVE_PAUSE_TIME = 0.10f;	// 发球起手停顿（秒）：发球动作更轻，只停 0.1 秒
const float CONTACT_MIN = 0.10f;		// 球拍从这个进度（10%）起才开始参与判定
const float SWING_WINDOW_END = 0.80f;	// 判定窗一直开到挥拍进度 80%
const float REACH_FORWARD = 0.22f;		// 判定盒整体往身前挪这么多（米）

// ---- AI 强度五档（下标 = aiLevel：0 入门 / 1 简单 / 2 普通 / 3 困难 / 4 大师）----
// 速度：每秒能挪多少米 / 失误：直接放弃的概率 / 预判：接球判定盒放大倍数 /
// 反应：来球后多久才开始跑位 / 误差：预判落点算偏多少米 / 重算：隔多久重算预判落点
const float AI_SPEED_TABLE[5] = { 1.20f, 1.60f, 2.00f, 2.40f, 2.80f };
const float AI_MISS_TABLE[5] = { 0.46f, 0.35f, 0.24f, 0.13f, 0.02f };
const float AI_REACH_TABLE[5] = { 1.18f, 1.34f, 1.50f, 1.66f, 1.82f };
const float AI_REACT_TABLE[5] = { 0.50f, 0.40f, 0.30f, 0.20f, 0.10f };
const float AI_AIM_ERR_TABLE[5] = { 0.50f, 0.40f, 0.30f, 0.20f, 0.10f };
const float AI_PLAN_TABLE[5] = { 0.26f, 0.23f, 0.20f, 0.17f, 0.14f };
// ---- 击球时机甜区（AI 与玩家共用同一套时机窗口）----
const float AI_SWEET_TABLE[5] = { 0.10f, 0.225f, 0.35f, 0.475f, 0.60f };	// 打中甜区的概率
const float AI_WEAK_TIMING_TABLE[5] = { 0.20f, 0.15f, 0.10f, 0.05f, 0.0f };	// 时机勉强概率

// ---- 玩家按下时机 → 连续力度曲线的参数（偏早侧渐近 0.90 / 偏晚侧渐近 0.95 / 完美 1.10）----
const float SHOT_POWER_MIN_EARLY = 0.90f;		// 偏早侧渐近下限（永不到达）
const float SHOT_POWER_MIN_LATE = 0.95f;		// 偏晚侧渐近下限（永不到达）
const float SHOT_POWER_MAX = 1.10f;			// 完美时机（0ms）的最高力度
const float SHOT_POWER_BASE_WINDOW = 0.130f;	// 偏差 ±130ms 以内不追加落点/横向惩罚

// ---- 道具赛 / 猜球参数 ----
const float ITEM_TABLE_LIFE = 10.0f;		// 台面道具停留总时间（秒）
const float ITEM_TABLE_BLINK = 2.0f;		// 消失前最后 2 秒进入闪烁状态
const int   ITEM_RALLY_MIN = 5;			// 固定每隔 5 个对打回合刷新一次（每分重新计数，不跨分累计）
const float ITEM_TABLE_Y_OFFSET = 0.14f;	// 道具中心离台面的高度（光团略悬在台面上）
const float ITEM_TABLE_HIT_R = 0.16f;		// 球心到道具中心的水平命中半径
const float COIN_TIME = 6.0f;			// 猜球每步倒计时 6 秒
const float COIN_SHOW = 2.2f;			// 猜球结果展示 2.2 秒
const int   ITEM_EFFECT_TURNS = 2;		// 命中后持续 2 个对打回合（球过网一来一回算 1 个对打回合）

// ---------------------------------------------------------------------------
// 内联小工具
// ---------------------------------------------------------------------------
// AI 难度取值（越界自动夹到 0~4）
inline int aiIdx() { return (aiLevel < 0) ? 0 : ((aiLevel > 4) ? 4 : aiLevel); }
inline float aiSpeed() { return AI_SPEED_TABLE[aiIdx()]; }
inline float aiMiss() { return AI_MISS_TABLE[aiIdx()]; }
inline float aiReachGrow() { return AI_REACH_TABLE[aiIdx()]; }
inline float aiReactTime() { return AI_REACT_TABLE[aiIdx()]; }
inline float aiAimErr() { return AI_AIM_ERR_TABLE[aiIdx()]; }
inline float aiPlanTime() { return AI_PLAN_TABLE[aiIdx()]; }
// 大师档（下标 4）才开的两项「脑子」：够不着就换个挥拍方式、专打玩家的空档
inline bool aiIsMaster() { return aiIdx() >= 4; }

// 夹取小工具（避免到处写 if）
inline float clampf(float v, float lo, float hi)
{
	if (v < lo) return lo;
	if (v > hi) return hi;
	return v;
}

// 按「阵营编号」取状态 / 取姿势（0 近端 = 玩家位，1 远端 = AI 位）
inline PlayerState& stateOf(int side) { return (side == 0) ? playerState : aiState; }
inline PersonRig& rigOf(int side) { return (side == 0) ? playerRig : aiRig; }

// 动作（0 高球 / 1 正常 / 2 扣杀）→ 关键帧组（0 高球 / 1 扣杀 / 2 普通）
inline int swingTypeForAction(int a)
{
	if (a == 0) return 0;
	if (a == 2) return 1;
	return 2;
}

// ---------------------------------------------------------------------------
// 可变内部状态（定义在 game/Match.cpp；去掉 static 改成外部链接）
// ---------------------------------------------------------------------------
extern bool netMode;				// 联机模式（1 号位不跑 AI，双方都吃 tick 输入）
extern int  netSide;				// 本机在球台哪一侧（0 近端 / 1 远端 / -1 观战），只影响相机挂点
extern bool netIsHostLocal;			// 本机是不是这一场的物理主机（决定道具音效由哪边播）
extern int  benchSitters;			// 场下观战（坐长椅）的人数 0..2（net 层每帧推入）
extern int  tickMX[2];				// 本 tick 两侧的左右输入（-1/0/+1）
extern int  tickMZ[2];				// 本 tick 两侧的前后输入（-1/0/+1）

// 人类玩家这一拍是不是正处在「起手轻微停顿」里：
//   · 只有起挥拍那一刻球就在有效击球范围内的拍子才会置 ps.hitPause，空挥不给停顿；
//   · 普通击球停 HIT_PAUSE_TIME（0.35s），发球（pendingServe）停 SERVE_PAUSE_TIME（0.1s），
//     只看挥拍最前面这一小段，后面整段挥拍仍可自由走位；
//   · 单机只作用于 0 号玩家（1 号 AI 本来挥拍就不跑位）；联机两侧都是人，两侧都生效。
// 参数：side —— int，0 近端 / 1 远端
// 返回值：true = 这一帧该侧暂时不能走位 / 自动滑步 / 挪脚；false = 可自由移动
inline bool inHitPause(int side)
{
	if (!netMode && side != 0) return false;
	const PlayerState& ps = stateOf(side);
	if (!ps.hitPause) return false;
	const float pauseTime = ps.pendingServe ? SERVE_PAUSE_TIME : HIT_PAUSE_TIME;
	return ps.swing > SWING_TIME - pauseTime;
}
extern bool  rallyNetPassed;		// 发球飞过去的那一次过网只记「已经过网」，不计入来回数
extern float rallyPrevZ;			// 上一帧球心的 z（用来发现穿过球网 z = 0）
extern int   rallyPrevHitter;		// 上一帧的 lastHitter（用来发现换人击球）
extern int   itemSfxCounter;		// 累计「有人击中了台面道具」次数（联机同步音效用）

// ---------------------------------------------------------------------------
// 内部函数原型（实现在各自 Match*.cpp）
// ---------------------------------------------------------------------------
// Match.cpp —— 核心规则与移动
void moveBy(int side, int mx, int mz, float dt);
void updatePlayerMove(float dt);
void updateNetMove(float dt);
void updateServeSide();
bool hasWinner();
void awardPoint(int who);
void startNextRound();
void resetBothForNextRound();
bool ballOutOfPlay();

// MatchHit.cpp —— 击球解算
bool startSwing(int side, int action, int zone, bool leanIn, int tier, float timingOffset);
void shotModifiers(const PlayerState& ps, float& power, float& timingPower,
	float& aimErrX, float& depthDelta, int& quality);
void resolveHit(int side);
void serveSwing(int side, int zone, int tier);
void updateSlide(int side, float dt);
bool humanWantsMove(int side);			// 人类玩家这一侧是否正按方向键（手动移动优先于自动滑步 / 自动挪脚）

// MatchReach.cpp —— 判定盒几何与甜区预测
bool shotTimingReachAt(int side, const glm::vec3& p);
bool shotSweetPast(int side, const glm::vec3& p);
float ballHeightAtSweetPlane(int side);

// MatchAI.cpp —— AI 对手
bool aiPlanAim(glm::vec3& aimOut);
void updateAI(float dt);

// MatchItems.cpp —— 道具赛与开局猜球
void applyPaddleScale(int side);
void refreshItemEffects(int side);
void clearItemEffects(int side);
void tickItemTurns();				// 每完成 1 个对打回合调用：所有道具效果剩余对打回合 -1
void initTableItems();				// 整场开局初始化：清空台面道具、随机首次半场与固定 5 个对打回合间隔
void itemOnRallyExchange();			// 每 +1 个对打回合调用：倒计时并在到点时刷新道具
void spawnTableItem();				// 在 itemNextSide 那半边台面随机位置生成一个道具
void applyTableItemEffect(int side, int kind);	// 把道具效果套给指定一侧（2 个对打回合）
void updateTableItems(float dt);	// 台面道具倒计时、球击中判定与生效（仅主机 / 单机）
void updateTableItemVisual();		// 按当前台面道具显示对应光团组节点（悬浮/呼吸动画 + 最后 2 秒闪烁）
glm::vec3 coinBallPos();
void submitCoinGuess(int choice);
void startCoinToss();
void updateCoinToss(float dt);

// MatchVisual.cpp —— 表现层
void tickShotFeedback(float dt);
void applyContactIK(int side, float dt);
void updateReachBoxVisuals();
void syncPerson(int side, float dt);
glm::vec3 seatPosOf(int side);
float seatYawOf(int side);
float smooth01(float u);
void updateSeatCinematic();
void benchUpdate();
