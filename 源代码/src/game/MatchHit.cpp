// ===========================================================================
// game/MatchHit.cpp —— 比赛·击球解算（挥拍 / 发球 / 命中 / 时机→力度）
//
//   · shotPowerForTiming / shotTimingQuality  按下时机 → 连续力度倍率与旧反馈标签
//   · startSwing / tryHitAt(Tiered) / sideSwing*  起挥拍（动作 + 落点 + 判定窗）
//   · resolveHit / shotModifiers              判定窗内命中结算：把这一拍变成球的速度
//   · serveSwing / playerServe / sideServe    发球
//   · autoSwingActionForHeight / ForCurrentBall  按球飞到击球平面的高度自动选动作
//   · updateSlide                             挥拍中自动小步滑向来球
// 只读写 MatchState / PlayerState / Ball，不知道网络与 UI；联机上下文由 net 层经
// matchSetNetMode/tickInput 推入（见 Match.cpp）
// ===========================================================================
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

// 玩家按下时机窗口（秒）：保留原来的 ±40ms 甜窗 / ±160ms 正常窗，用于联机时机编码和提示音；
// 击球力度已经改成连续渐近曲线，不再按这三个区间分档。
const float SHOT_SWEET_WINDOW = 0.040f;
const float SHOT_NORMAL_WINDOW = 0.160f;
const float SHOT_POWER_WINDOW = 0.200f;		// 失误归一化窗口（±200ms 后落点/横向惩罚封顶；力度本身继续渐近）
// 时机偏差 → 连续力度倍率（左右不对称的单函数渐近曲线，全程无平段）：
//   Δ = 时机偏差（毫秒，正 = 偏早 / 负 = 偏晚）
//   w(Δ) = 200 - 40·tanh(Δ/25)            左右尺度：偏晚→240ms，偏早→160ms
//   L(Δ) = 0.925 - 0.025·tanh(Δ/25)       渐近下限：偏晚→0.95，偏早→0.90
//   t(Δ) = Δ / w(Δ)
//   P(Δ) = L + (1.10 - L)·exp(-t² - 1.5·t⁴)
//   0ms（完美）        = 1.10
//   -40ms              ≈ 1.096；  +40ms ≈ 1.087
//   -80ms              ≈ 1.082；  +80ms ≈ 1.042
//   -100ms             ≈ 1.071；  +100ms ≈ 1.008
//   -130ms             ≈ 1.048；  +130ms ≈ 0.954
//   -200ms             ≈ 0.986；  +160ms ≈ 0.916
//   -300ms             ≈ 0.951；  +200ms ≈ 0.901
//   偏晚侧斜率更缓，渐近 0.95；偏早侧下降更快，渐近 0.90；任意偏差都连续变化且不会截成水平线。
// 参数：timingOffset —— float，秒，正 = 偏早 / 负 = 偏晚
// 返回：float，0.90~1.10 之间连续值（偏晚侧始终高于 0.95，偏早侧始终高于 0.90）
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
bool startSwing(int side, int action, int zone, bool leanIn, int tier, float timingOffset)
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
	ps.hitPause = false;			// 默认空挥不顿；tryHitAtTiered 确认范围内有球后再打开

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
	// 起手轻顿只给「按下时范围里确实有球」的拍子；空挥 / 球还没进范围都不停人物
	ps.hitPause = inRange && ps.swing > 0.0f;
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
// 说明：玩家自动选动作按球到达甜区平面时的高度分三档：
//       低于台面（0.76m）的极低球 → 放高球；
//       ≥ 1.00m 的偏高来球 → 扣杀；
//       其余（台面以上到 1.00m 之间）→ 正常击球。
//       时机只决定连续力度（渐近 0.90~1.10），不参与动作选择。
// ---------------------------------------------------------------------------
int autoSwingActionForHeight(float ballY)
{
	if (ballY < TABLE_HEIGHT) return 0;	// 低于台面的球：放高球挑起来
	if (ballY >= 1.00f) return 2;		// 偏高来球：扣杀
	return 1;							// 台面以上到 1.00m：正常击球
}
// 按「球自然飞到击球平面时的高度」选玩家这一拍的动作（与按键时机无关）
// 参数：side —— int，0 玩家 / 1 远端
// 返回值：int，0 高球 / 1 正常击球 / 2 扣杀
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
	if (ps.swing > 0.0f) ps.pendingAuto = true;	// 命中时按球高兜底（低于台面仍是高球，其余在正常 / 扣杀间兜底）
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
// 说明：越接近最佳时机力度越高（最高 1.10）；偏早侧更快渐近 0.90，偏晚侧更缓渐近 0.95，
//       同时逐步叠加偏短/偏长与少量左右误差；误差上限收紧到不会把球直接推出台外，
//       避免「明明打到了却突然飞出桌面」的随机失分。
// 参数：ps        —— const PlayerState&，含 pendingTiming / powerMul
//       power     —— float&，输出最终速度倍率（含道具力量加成）
//       timingPower —— float&，输出纯时机力度（渐近 0.90~1.10，用于拖尾 / 音效）
//       aimErrX   —— float&，输出左右偏差（米）
//       depthDelta—— float&，输出纵深偏差（米）
//       quality   —— int&，输出旧反馈标签（仅兼容 HUD，不参与力度）
void shotModifiers(const PlayerState& ps, float& power, float& timingPower,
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
void resolveHit(int side)
{
	PlayerState& ps = stateOf(side);
	if (!ps.hitPending) return;

	float progress = 1.0f - ps.swing / SWING_TIME;

	// 发球：球还握在手里，挥到击球瞬间（47%）就从手心起飞
	if (ps.pendingServe) {
		if (progress < SWING_IMPACT_T) return;
		glm::vec3 from = ball.pos;
		// 发球不判按下时机，固定用原正常击球的 100% 力度（0.90~1.10 的中间基准）；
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
	// 命中瞬间按球高做容错兜底：低于台面照样放高球，否则在正常 / 扣杀之间兜底。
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
	// 连续力度由按下时机决定（0.90~1.10）；普通时机保持原版力度与落点，偏差很大时才逐步加失误
	float shotPower = 1.0f, timingPower = 1.0f, aimErrX = 0.0f, depthDelta = 0.0f;
	int quality = 1;
	shotModifiers(ps, shotPower, timingPower, aimErrX, depthDelta, quality);
	glm::vec3 v = solveShotByTiming(from, side, ps.pendingAction, ps.pendingZone,
		shotPower, aimErrX, depthDelta);
	// 时间缩放：总力度倍率 k = shotPower，球携带 gMul = k²（飞行 / 反弹全程用有效重力）
	ballLaunch(from, v, side, timingPower, shotPower * shotPower);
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
void serveSwing(int side, int zone, int tier)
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
	ps.hitPause = true;			// 发球时球就在手上，算「范围内有球」，保留起手轻顿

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
// 人类玩家这一侧当前有没有按方向键（含联机远端输入帧）：
// 手动走位优先于自动滑步，否则挥拍期间自动滑步会把玩家自己按方向键走出来的位置覆盖掉。
bool humanWantsMove(int side)
{
	if (netMode) {
		if (side == netSide) {
			return keyDown[GLFW_KEY_A] || keyDown[GLFW_KEY_D]
				|| keyDown[GLFW_KEY_W] || keyDown[GLFW_KEY_S];
		}
		return tickMX[side] != 0 || tickMZ[side] != 0;
	}
	if (side != 0) return false;		// 单机 1 号位是 AI，保留自动滑步
	return keyDown[GLFW_KEY_A] || keyDown[GLFW_KEY_D]
		|| keyDown[GLFW_KEY_W] || keyDown[GLFW_KEY_S];
}

// ---------------------------------------------------------------------------
// 挥拍中的自动滑步：把身体挪到「拍面能迎上球」的位置（球本身不动）
// 参数：side —— int；dt —— float
// 说明：x / z 一起插值（够身前的球要往前后走一点），滑完顺手做一次球桌碰撞，
//       免得为了够球把身体挪进球桌里。人类玩家主动按方向键时取消自动滑步，
//       移动完全交给输入，不会边挥拍边走不动或被滑步拉回去。
// ---------------------------------------------------------------------------
void updateSlide(int side, float dt)
{
	PlayerState& ps = stateOf(side);
	if (!ps.hitPending || ps.slideTime <= 0.0f) return;
	if (humanWantsMove(side)) {
		ps.slideTime = 0.0f;			// 让位给手动移动；清掉滑步目标，避免松键后又被拽回旧目标
		ps.slideT = 0.0f;
		return;
	}
	if (inHitPause(side)) return;		// 击球起手轻顿：这一小段连自动滑步一起停住，脚不动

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
