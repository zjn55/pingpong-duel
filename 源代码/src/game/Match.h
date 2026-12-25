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
#include "../core/TableConfig.h"
#include "../world/Person.h"

extern const int WIN_SCORE;			// 11 分制
extern const float ROUND_PAUSE;		// 每分之间停 2 秒
extern const float ROUND_END_PAUSE;	// 一局打完停 10 秒
extern const float SERVE_TIME;		// 发球时限（秒）：超时不发球就判这一分输

// ---- 道具（道具赛）----
// 只做三种，选法：每局（大比分）结束时双方轮流在卡片浮层里各选一张（先手选掉一张，后手从剩下两张里选）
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

	// ---- 道具赛：每次大比分结束后双方轮流点卡片选道具 ----
	// pickPhase：0 = 没在选；1 = 轮到自己 / 对方点卡片（三张卡）；2 = 展示双方结果
	int pickPhase = 0;
	float pickClock = 0.0f;		// 阶段 1 是当前这一手倒计时（超时随机选），阶段 2 是展示剩余时间
	int pickZone = -1;			// 最近一次被选走的卡片格（0 左 / 1 中 / 2 右 / -1 还没选）
	int pickMine = -1;			// 玩家手上的道具（ItemKind）
	int pickFoe = -1;			// 对手（AI / 对面）选到的道具
	bool pickHalfMine = false;	// 这次玩家选的道具效果减半（上一局是玩家赢的）
	bool pickHalfFoe = false;	// 这次对手选的道具效果减半
	bool pickShow = false;		// 悬浮道具是否要显示

	// ---- 卡片轮流选道具：先手选一张，后手从剩下两张里选（单机 AI 自动选）----
	int pickTurn = 0;					// 现在轮到哪一侧选卡片（0 / 1）
	int pickFirst = 0;					// 这一轮谁先选（0 / 1）
	int pickBroken = -1;				// 保留字段（不再碎板，恒为 -1）
	float pickBreakT = 0.0f;			// 保留字段
	int pickGot[2] = { -1, -1 };		// 两侧各自选到的道具
	bool pickHalfOf[2] = { false, false };	// 两侧这次是不是减半

	// ---- 开局猜球：一人把球藏到球台下左边/右边，另一人猜（谁猜随机）----
	int coinPhase = 0;					// 0 不用猜 / 1 等藏球方选左右 / 2 等猜球方猜左右 / 3 展示结果
	float coinClock = 0.0f;				// 阶段倒计时
	int coinGuesser = 0;				// 随机决定的猜球方（0 / 1）
	int coinHider = 1;					// 藏球方 = 1 - coinGuesser
	int coinSide = -1;					// 球藏在哪边：0 左 / 1 右 / -1 还没藏
	int coinGuess = -1;					// 猜球方猜的边：0 左 / 1 右
	int coinServFirst = 0;				// 猜球结果：谁先发球（0 / 1）
	bool coinPlayerWon = false;			// 0 号位（主控/房主）拿到先发球了吗（HUD 显示用）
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
	float pendingTiming = 0.0f;			// 按下击球时相对最佳时机的偏差（秒，正 = 偏早，负 = 偏晚）
	bool hitArmed = false;				// 预判锁定位（保留字段；判定窗改成全程判定后由起挥拍清零）
	bool hitPause = false;				// 这一拍起手是否要轻顿：按下时球就在有效击球范围内才 true，空挥不顿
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

	// ---- 击球机制：按下时机连续决定力度（渐近 0.90~1.10，不再分档）----
	float lastShotPower = 1.0f;			// 最近一拍力度倍率（0.90~1.10，只由时机决定，不含道具加成）
	int   lastShotQuality = 1;			// 旧反馈兼容字段（0 甜区 / 1 正常 / 2 勉强；不参与力度）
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

// 场景常数（TABLE_LENGTH / TABLE_WIDTH / TABLE_HEIGHT / TABLE_THICK / NET_HEIGHT /
// PERSON_RADIUS / PLAYER_SPEED）已统一迁到 core/TableConfig.h，由上面 include 带入。

// ---- 生命周期 ----
void matchInitPositions();			// 建场景时把两个人放到起始站位
void matchStart();					// 开一局（Enter）
void matchUpdate(float dt);			// 每帧推进
void matchResetBall();				// 把球交到当前发球方手里

// ---- 击球时机 → 连续力度 ----
// 按下 J/K/L 立即挥拍；按下时机只决定击球质量，力度在 0.90~1.10 之间连续变化，不再分三档。
extern const float SHOT_SWEET_WINDOW;			// ±40ms 甜窗（仅联机时机编码 / 提示音用）
extern const float SHOT_NORMAL_WINDOW;			// ±160ms 正常窗（仅联机时机编码 / 提示音用）
extern const float SHOT_POWER_WINDOW;			// ±200ms 失误归一化窗口（力度仍继续平滑渐近）
int   shotTimingQuality(float timingOffset);	// 旧反馈用：0 甜区 / 1 正常 / 2 勉强（不参与力度）
float shotPowerForTiming(float timingOffset);	// 时机偏差（秒）→ 连续力度倍率 1.10 ~ 0.90（偏晚渐近 0.95，偏早渐近 0.90）
// 距「最佳按下时机」还有多少秒（正 = 还早，负 = 已经晚了）；无效时 valid=false
float matchSweetTimeLeft(int side, bool& valid);

// ---- 玩家操作 ----
void playerServe(int zone);					// R/F/V：发球到左/中/右
bool playerSwing(int action, int zone);		// 9 个击球键：动作 + 区域
// 玩家按 J / K / L 击球：落点 zone 由按键决定，击球方式取消手动分类，
// 按球飞到击球点的高度自动选（高的扣杀 / 其余正常打），时机只决定连续力度、不改变动作。
int autoSwingActionForHeight(float ballY);	// 按球到达击球平面的高度选动作（0 低于台面高球 / 1 正常 / 2 扣杀）
int autoSwingActionForCurrentBall(int side);	// 按球自然飞到击球平面的高度选这一拍动作（与按键时机无关）
bool sideSwingAuto(int side, int zone);		// 自动选动作的挥拍入口（side 0 玩家 / 1 远端）
// 带时机偏差的自动挥拍入口（玩家按下 / AI / 联机转发走这里）；tier 仅为旧联机字节兼容保留，不参与力度
bool sideSwingAutoTiered(int side, int zone, int tier, float timingOffset);

// ---- 道具赛 ----
// 参数：无
// 返回：bool，true = 真的用掉了（手上没道具 / 不在对局中都是 false）
bool playerUseItem();						// 空格：释放手上的道具
bool aiUseItemTick(float dt);				// AI 的道具释放节奏（每帧调）
bool itemPickActive();						// 现在是不是正在「卡片选道具」
int  itemPickPhase();						// 0 没在选 / 1 轮到自己或对方点卡片 / 2 展示双方已选
// 卡片选道具输入：side —— 0/1 操作方；zone —— 0 左卡 / 1 中卡 / 2 右卡
// 返回：bool，true = 这次选择被接受（不在选道具阶段 / 没轮到这一侧 / 卡片已被选走都返回 false）
bool itemPickChoose(int side, int zone);
int  itemPickZoneOwner(int zone);			// 这张卡被哪一侧选走了：-1 还在 / 0 / 1
int  itemPickTurn();						// 现在轮到哪一侧选（0 / 1）
int  itemPickFirst();						// 这一轮谁先选（0 / 1）
int  itemPickBroken();						// 已经碎掉的那一格（-1 = 还没碎）
int  itemPickZone();						// 这一球穿到了哪一格（-1 = 还在飞）
int  coinPhaseNow();						// 猜球阶段：0 没有 / 1 等藏球 / 2 等猜 / 3 展示结果
// 猜球阶段输入（联机/单机都走这里）：side —— 0/1 操作方；choice —— 0 左 / 1 右（-1 忽略）
bool coinAction(int side, int choice);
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
// 本模块不认识网络层：联机状态由 net 层经下面两个入口推入（数据注入，不再 include NetGame.h）
// 参数：on        —— bool，true = 联机；localSide —— int，本机是几号位（只影响相机，-1 = 观战）
//       isHost    —— bool，本机是不是这一场的物理主机（只影响道具音效由哪边播）
void matchSetNetMode(bool on, int localSide, bool isHost = true);
bool matchIsNetMode();
// 场下观战（坐长椅）的人数 0..2（net 层每帧推入；单机不需要调）
void matchSetBenchCount(int sitters);
// 设置某个方向这一 tick 的移动输入（-1/0/+1），每 tick 在 matchUpdate 之前调
void matchSetTickInput(int side, int mx, int mz);
// 联机客机本地预测自己的走位：按和主机 updateNetMove 同一套 speed/边界/球桌碰撞
// 参数：side —— int，本机在球台哪一侧（0/1）；mx/mz —— int，方向；dt —— float，固定 tick 时长
void matchNetLocalMove(int side, int mx, int mz, float dt);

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

// 相机：开局后贴到玩家后脑勺后面（位置带阻尼平滑；dt = 本帧时间，传 0 只刷新不推进）
void updatePlayCamera(float dt = 0.0f);
// 让比赛相机下一帧直接对齐目标位置（开局 / 换分复位 / 局间镜头结束后调用，不做平滑滑行）
void matchResetCameraView();

// AI 这一局到目前为止成功回球的次数（自检日志用，纯统计，不参与玩法）
extern int aiHitCount;
// 玩家（0 号位）这一局到目前为止成功回球的次数。
// 同样只是统计：自检日志用它，新手教程用它判断「第 3 步 击球」有没有做到。
extern int playerHitCount;