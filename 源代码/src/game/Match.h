#pragma once
// ===========================================================================
// game/Match.h —— 比赛：规则 + 玩家/AI 控制 + 击球解算
//
// 这个模块是「玩法大脑」：它不认识 OpenGL，也不认识网格，
// 只通过下面三样东西和世界打交道：
//   PersonRig（world/Person.h）  —— 摆姿势、取拍面世界坐标
//   Ball（game/Ball.h）          —— 读球的位置速度、给它新速度
//   setScoreDisplay()（world/Scoreboard.h） —— 把比分写到牌子上
//
// 对外接口：
//   matchStart()      开局 / 重开
//   matchUpdate()     每帧推进（发球、移动、自动接球、判分、回合间隔）
//   playerServe()     玩家发球（指定落点区域；鼠标左键 + R/F/V 选的落点）
//   tryHitAt()        ★核心：让某个小人去击打指定位置的球
// ===========================================================================

#include "Angel.h"
#include <glm/glm.hpp>
#include "Ball.h"
#include "../world/Person.h"

extern const int WIN_SCORE;			// 11 分制
extern const float ROUND_PAUSE;		// 每分之间停 2 秒
extern const float ROUND_END_PAUSE;	// 一局打完停 10 秒
extern const float SERVE_TIME;		// 发球时限（秒）：超时不发球就判这一分输

// ---- 道具（道具赛）----
// 只做三种，选法：每局（大比分）结束时玩家发球，球落到对面台面哪一块就选哪个
enum ItemKind
{
	ITEM_NONE        = -1,
	ITEM_BIG_PADDLE  = 0,		// 自己的球拍与判定框都放大 50%
	ITEM_SHRINK_FOE  = 1,		// 对手的球拍与判定框都缩小 50%
	ITEM_POWER       = 2,		// 自己击球力度 +30%
	ITEM_KIND_COUNT  = 3
};
extern const char* itemName(int kind);			// 道具名（日志 / 提示用）

// ---- 比分与发球权 ----
struct MatchState
{
	int scorePlayer = 0;
	int scoreAI = 0;
	int serveSide = 0;			// 0 = 玩家发球，1 = AI 发球
	int firstServer = 0;		// 本局第一个发球的人
	float pointPause = 0.0f;	// 得分后的停顿倒计时
	int lastPointWinner = -1;	// 上一分谁得的（0 玩家 / 1 AI / -1 还没打）
	bool over = false;

	// ---- 大比分（局分）：11 分一局，赢下 (matchBestOf+1)/2 局拿下整场 ----
	int roundsPlayer = 0;		// 玩家已经赢了几局
	int roundsAI = 0;			// AI 已经赢了几局
	int roundNo = 1;			// 现在是第几局（从 1 开始）
	bool roundEnded = false;	// 这一局刚打完，正在局间 2 秒停顿里（还没开下一局）
	int roundWinner = -1;		// 刚打完这局谁赢的（0 玩家 / 1 AI / -1 没结束）

	// ---- 相持（一来一回算 1 个回合）----
	int rally = 0;				// 回合数；≥ 5 才在屏幕左侧显示
	int rallyCross = 0;			// 本分球过网的次数（发球那次不算），2 次过网 = 1 回合
	bool rallyOppHit = false;	// 本分对手有没有碰到过球（判「发球得分」用）
	float rallyPopT = 0.0f;		// 数字弹跳动画剩余时间（每次 +1 重新弹一下）
	int pointServer = 0;		// 这一分是谁发的球（判「发球得分」用）
	bool servePoint = false;	// 这一分是发球方发球、对手一拍没碰到就拿下的（发球得分）

	// ---- 发球时限 ----
	// 球在发球方手里（ball.held）时倒数；倒数到 0 说明他没发球，
	// 这一分直接判给对面（发球超时）。HUD 用它画那条递减的进度条。
	float serveClock = 0.0f;	// 还剩几秒必须发出去
	bool serveTimeout = false;	// 这一分是「发球超时」判出去的（HUD 换提示文字用）

	// ---- 道具赛：每局结束后的「发球选道具」----
	// pickPhase：0 = 没在选；1 = 等玩家发球去砸道具；2 = 已经选到、正在展示
	int pickPhase = 0;
	float pickClock = 0.0f;		// 阶段 1 是倒计时（超时随机选），阶段 2 是展示剩余时间
	int pickZone = -1;			// 当前这一球穿进了哪一格（0 左 / 1 中 / 2 右 / -1 还没穿）
	int pickMine = -1;			// 玩家手上的道具（ItemKind）
	int pickFoe = -1;			// 对手（AI / 对面）选到的道具
	bool pickHalfMine = false;	// 这次玩家选的道具效果减半（上一局是玩家赢的）
	bool pickHalfFoe = false;	// 这次对手选的道具效果减半
	bool pickShow = false;		// 三格道具墙是否要显示

	// ---- 轮流选：先 0 侧再 1 侧（两人对局，谁都躲不掉）----
	int pickTurn = 0;					// 现在轮到哪一侧选（0 / 1）
	int pickFirst = 0;					// 这一轮谁先选（输的人先选；开局是后发球的人先选）
	int pickBroken = -1;				// 被先选走、已经碎掉的那一格（后手只能二选一）
	float pickBreakT = 0.0f;			// 碎墙动画进度 0→1（1 = 已经收干净）
	int pickGot[2] = { -1, -1 };		// 两侧各自选到的道具
	bool pickHalfOf[2] = { false, false };	// 两侧这次是不是减半

	// ---- 开局猜球：定谁先发球（和真实比赛开球一样，猜正反）----
	int coinPhase = 0;					// 0 不用猜 / 1 等玩家猜 / 2 展示结果
	float coinClock = 0.0f;				// 阶段倒计时
	int coinFace = -1;					// 掷出来的面：0 正 / 1 反
	int coinGuess = -1;					// 玩家猜的面
	int coinServFirst = 0;				// 猜球结果：谁先发球（0 玩家 / 1 对手）
	bool coinPlayerWon = false;			// 玩家猜中了没（HUD 显示用）
};
extern MatchState match;

// 一整场要赢几局（= (matchBestOf + 1) / 2）
int matchRoundsToWin();

// ---- 一名选手的运行时状态 ----
struct PlayerState
{
	glm::vec3 pos = glm::vec3(0.0f);	// 脚底位置
	float swing = 0.0f;					// 挥拍剩余时间（>0 表示正在挥）
	int swingType = 1;					// 当前挥拍用的动作（0 高球 / 1 正常 / 2 扣杀）
	bool hitPending = false;			// 已经起挥拍，等挥到击球点再给球速度
	int pendingAction = 1;
	int pendingZone = 1;
	bool pendingAuto = false;			// true = 这一拍不预设动作，按球的高度自动选击球方式（玩家 J/K/L）
	bool pendingServe = false;			// 这一次挥拍是发球（球从手里出去）
	int pendingTier = 1;				// 这一拍力度档：0 轻 / 1 中 / 2 重
	float pendingTiming = 0.0f;			// 松开时机相对甜区的偏差（秒，正 = 偏早，负 = 偏晚）
	bool hitArmed = false;				// 预判锁定位（保留字段；判定窗改成全程判定后由起挥拍清零）
	float slideFrom = 0.0f;				// 自动够球：起始 x
	float slideTo = 0.0f;				// 自动够球：目标 x
	float slideFromZ = 0.0f;			// 自动够球：起始 z（够身前/身后的球用）
	float slideToZ = 0.0f;				// 自动够球：目标 z
	float slideT = 0.0f;				// 自动够球：已经滑了多久
	float slideTime = 0.0f;
	glm::vec3 contactPoint = glm::vec3(0.0f);	// 这一拍预推出来的「球会被打到」的位置
	bool contactValid = false;			// 上面这个点有效（球在附近起挥拍才会置 true）
	float bodyBaseX = 0.0f;				// 起挥拍时的站位 x（够不着时挪身体的上限从这里算）
	float bodyBaseZ = 0.0f;				// 起挥拍时的站位 z
	float chaseUsed = 0.0f;				// 这一拍为了够球，身体已经挪了多少米
	float contactT = 0.0f;				// 这一拍预计在挥拍的第几秒真正碰到球
	bool aiTried = false;				// AI 这一拍是否已经尝试过
	float serveTimer = 0.0f;			// AI 发球前的等待

	// ---- 局间休息：走去长椅坐下（一局结束的那 10 秒）----
	float sit = 0.0f;					// 0 = 站着，1 = 坐好（中间是坐下/起身的过程）
	glm::vec3 seatFrom = glm::vec3(0.0f);	// 走向椅子时的出发位置
	float seatYaw0 = 0.0f;				// 出发时的朝向（度）
	bool seatInit = false;				// 这一局的休息动画是否已经初始化过

	// ---- AI 跑位（预判球路，前后左右都动）----
	glm::vec3 aiAim = glm::vec3(0.0f);	// 预判出来的接球站位（脚下位置）
	bool aiAimValid = false;			// 上面这个站位有效（球正朝我飞过来）
	float aiAimTimer = 0.0f;			// 隔多久重算一次预判（0.25 秒）
	float aiReact = 0.0f;				// 反应延迟倒计时（这段时间不跑位）
	float aiErrX = 0.0f;				// 这一拍预判在左右方向上的误差（按难度给）
	float aiErrZ = 0.0f;				// 这一拍预判在前后方向上的误差

	// ---- 道具效果（每局开始清零，选完道具按空格释放才生效）----
	int   itemHeld = ITEM_NONE;			// 手上还没用的道具
	bool  itemHalf = false;				// 这个道具是「上一局胜者的」→ 效果只有一半
	float paddleScale = 1.0f;			// 球拍视觉大小 + 判定框倍率（1.5 = 放大一半）
	float powerMul = 1.0f;				// 击球力度倍率（1.3 = 快三成）

	// ---- 道具效果的寿命：释放后只吃 2 个得分回合 ----
	// 三种效果各自记「还剩几个得分回合」，任意一方每得 1 分全体一起减 1，
	// 减到 0 就撤掉（拍子缩回原大小、力度回 1.0）。
	int   bigTurns = 0;					// 「球拍变大」还剩几回合
	int   shrinkTurns = 0;				// 「球拍变小」（被别人砸的）还剩几回合
	int   powerTurns = 0;				// 「力量 +30%」还剩几回合
	bool  bigHalf = false;				// 上面这三种各自是不是减半版
	bool  shrinkHalf = false;
	bool  powerHalf = false;

	// ---- 击球机制：按住蓄力 + 松开时机甜区 ----
	bool  charging = false;				// 是否正按住 J/K/L 蓄力
	float chargeHeld = 0.0f;			// 已按住多久（秒）
	int   chargeZone = 1;				// 当前按的是哪一路落点 0 左 / 1 中 / 2 右
	int   chargeTier = 0;				// 当前蓄力档位 0 轻 / 1 中 / 2 重
	int   lastShotTier = 1;				// 最近一拍实际使用的力度档
	int   lastShotQuality = 1;			// 最近一拍时机：0 甜区 / 1 正常 / 2 勉强
	float lastShotOffset = 0.0f;		// 最近一拍时机偏差（秒，正 = 偏早，负 = 偏晚）
	glm::vec3 lastShotPos = glm::vec3(0.0f);	// 最近一拍击球点（甜区光环用）
	float shotFeedbackT = 0.0f;			// 击球反馈文字 / 光环剩余时间
};
extern PlayerState playerState;
extern PlayerState aiState;
extern PersonRig playerRig;
extern PersonRig aiRig;
// 场下观战的两个小人（多人房间：输的人坐到长椅上）
extern PersonRig benchRig[2];

// 场景常数（其他模块也要用）
extern const float TABLE_LENGTH;
extern const float TABLE_WIDTH;
extern const float TABLE_HEIGHT;
extern const float TABLE_THICK;
extern const float NET_HEIGHT;
extern const float PERSON_RADIUS;
extern const float PLAYER_SPEED;

// ---- 生命周期 ----
void matchInitPositions();			// 建场景时把两个人放到起始站位
void matchStart();					// 开一局（Enter）
void matchUpdate(float dt);			// 每帧推进
void matchResetBall();				// 把球交到当前发球方手里

// ---- 击球时机甜区 + 三档力度 ----
// 按住 J/K/L 蓄力，松开出手；按住时长映射轻/中/重三档。
// 松开时机落在甜窗 / 正常窗 / 窗外，分别得到甜区、正常、勉强回球。
extern const float SHOT_CHARGE_LIGHT_MAX;		// 轻档上限（秒）
extern const float SHOT_CHARGE_MEDIUM_MAX;		// 中档上限（秒），超过为重档
extern const float SHOT_SWEET_WINDOW;			// 甜区窗口（秒，±）
extern const float SHOT_NORMAL_WINDOW;			// 正常窗口（秒，±）
int   shotTierForHold(float heldSeconds);		// 按住时长 → 0 轻 / 1 中 / 2 重
int   shotTimingQuality(float timingOffset);	// 时机偏差 → 0 甜区 / 1 正常 / 2 勉强
// 距「最佳松开时机」还有多少秒（正 = 还早，负 = 已经晚了）；无效时 valid=false
float matchSweetTimeLeft(int side, bool& valid);
// 主循环每帧同步本地蓄力状态（HUD 读这个画蓄力条）
void  matchSetChargeState(int side, bool on, float heldSeconds, int zone);
void  matchClearCharge();

// ---- 玩家操作 ----
void playerServe(int zone);					// R/F/V：发球到左/中/右
bool playerSwing(int action, int zone);		// 9 个击球键：动作 + 区域
// 玩家按 J / K / L 击球：落点 zone 由按键决定，击球方式取消手动分类，
// 按来球高度自动选（低的挑高球 / 中间正常打 / 高的扣杀），而且整个判定窗里会跟着球高动态重挑。
int autoSwingActionForHeight(float ballY);	// 单看球高选动作（0 高球 / 1 正常 / 2 扣杀）
bool sideSwingAuto(int side, int zone);		// 自动选动作的挥拍入口（side 0 玩家 / 1 远端）
// 带力度档与时机偏差的自动挥拍入口（玩家松手 / AI 走这里）
bool sideSwingAutoTiered(int side, int zone, int tier, float timingOffset);

// ---- 道具赛 ----
// 参数：无
// 返回：bool，true = 真的用掉了（手上没道具 / 不在对局中都是 false）
bool playerUseItem();						// 空格：释放手上的道具
bool aiUseItemTick(float dt);				// AI 的道具释放节奏（每帧调）
bool itemPickActive();						// 现在是不是正在「发球选道具」
int  itemPickPhase();						// 0 没在选 / 1 等发球 / 2 展示已选
int  itemPickTurn();						// 现在轮到哪一侧选（0 / 1）
int  itemPickFirst();						// 这一轮谁先选（0 / 1）
int  itemPickBroken();						// 已经碎掉的那一格（-1 = 还没碎）
int  itemPickZone();						// 这一球穿到了哪一格（-1 = 还在飞）
int  coinPhaseNow();						// 猜球阶段：0 没有 / 1 猜 / 2 展示结果
bool coinGuessFace(int face);				// 猜球阶段玩家猜「正 / 反」（face 0 正 / 1 反）
float itemPickClock();						// 当前阶段剩余秒数
const char* itemHeldName();					// 玩家手上道具的名字（没有返回空串）
int  itemEffectTurnsLeft();					// 玩家身上道具效果还剩几个得分回合（0 = 没有）
// 某一边某一项道具效果还剩几个得分回合（HUD 显示用）
// 参数：side —— int，0 近端 / 1 远端；kind —— int，0 拍子变大 / 1 对手变小 / 2 力量
// 返回：int，剩几个得分回合（0 = 这一项没挂着）
int  itemEffectTurns(int side, int kind);
bool itemEffectHalf(int side, int kind);	// 这一项是不是减半版（上一局胜者拿到的）
int  itemUseSfxCount();						// 累计「有人用了道具」的次数（联机同步音效用）
void matchDebugPick();						// 自检用：直接跳进「选道具」阶段（不开新局）
void matchDebugCoin();						// 自检用：直接跳进「猜球定发球」画面

// 联机客机：把主机算好的道具状态抄过来（道具 / 是否减半 / 拍子倍率 / 力度倍率）
void matchApplyNetItemState(int held0, int held1, bool half0, bool half1,
	float pad0, float pad1, float pw0, float pw1);
// 联机客机：抄主机算好的道具效果剩余回合（HUD 状态面板要用）
void matchApplyNetItemTurns(int b0, int b1, int s0, int s1, int p0, int p1);
void matchDebugGiveItem(int kind);			// 自检用：直接发一个道具并立刻用掉

// ---- 任意一方操作（联机用：1 号位也要能由人控制）----
// 注意：这几个函数只「吃输入」，不知道输入是从键盘来的还是从网络来的
void sideServe(int side, int zone, int tier = 1);	// side 0 近端 / 1 远端；tier 0 轻 / 1 中 / 2 重
bool sideSwing(int side, int action, int zone);
bool sideSwingTiered(int side, int action, int zone, int tier, float timingOffset);

// ---- 联机模式：两人都由人控制，AI 不参与；移动来自「这一 tick 的输入帧」----
// 参数：on        —— bool，true = 联机；localSide —— int，本机是几号位（只影响相机）
void matchSetNetMode(bool on, int localSide);
bool matchIsNetMode();
// 设置某个方向这一 tick 的移动输入（-1/0/+1），每 tick 在 matchUpdate 之前调
void matchSetTickInput(int side, int mx, int mz);

// ---- 客机专用：只推进动画，不跑玩法 ----
// 参数：dt —— float，本帧时间
// 说明：联机 A 方案里客机不跑物理，但两个小人的挥拍、走路动画得继续演，
//       否则画面会僵住。位置与球位由网络快照写好，这里只负责「演出」。
void matchVisualTick(float dt);

// ---- ★核心接口（第 11 条需求）----
// 让 side 这一方的小人去击打 ballPosition 这个位置的球。
//   side        —— 0 = 玩家小人，1 = AI 小人
//   ballPosition—— 球当前的世界坐标
//   action      —— 0 高球 / 1 正常 / 2 扣杀
//   zone        —— 0 左 / 1 中 / 2 右（回球想落在对面哪一块）
// 返回 true 表示「够得着、规则允许、已经开始挥拍」，false 表示这一拍打不到。
bool tryHitAt(int side, const glm::vec3& ballPosition, int action, int zone);
// 带力度档与时机偏差的版本（tryHitAt 是它的默认中等甜区包装）
bool tryHitAtTiered(int side, const glm::vec3& ballPosition, int action, int zone,
	int tier, float timingOffset);

// 球拍/手能覆盖的范围（判定用）
extern const float REACH_RADIUS;		// 拍心到球心的最大距离（正常击球）
bool ballInReach(int side, const glm::vec3& ballPosition, int action = 1, float grow = 1.0f);

// 不同动作的有效范围盒子：盒心相对拍面的偏移 / 三向半边长（扣杀上抬、放高球下沉）
glm::vec3 reachCenterOffset(int action);
glm::vec3 reachHalfExtents(int action, bool isPlayer);
glm::vec3 reachBoxCenter(int side, int action);		// 判定盒盒心（判定与显示共用）

// 用于发球时把球托在手上
glm::vec3 handWorldPos(int side);

// 圆 vs 球桌（俯视）：把人从球桌里推出来，禁止穿桌
// 参数：p —— glm::vec3，想去的脚底位置（y 原样保留）
// 返回：glm::vec3，修正后不会穿进球桌的位置（幂等：没穿就原样返回）
glm::vec3 resolveTableCollision(const glm::vec3& p);

// 相机：开局后贴到玩家后脑勺后面
void updatePlayCamera();

// AI 这一局到目前为止成功回球的次数（自检日志用，纯统计，不参与玩法）
extern int aiHitCount;
// 玩家（0 号位）这一局到目前为止成功回球的次数。
// 同样只是统计：自检日志用它，新手教程用它判断「第 3 步 击球」有没有做到。
extern int playerHitCount;