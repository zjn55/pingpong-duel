// ===========================================================================
// game/MatchReach.cpp —— 比赛·击球范围几何与甜区时机预测（纯函数，不改状态）
//
//   · reachCenterOffset / reachHalfExtents / reachBoxCenter  三种动作的判定盒
//   · ballInReach          球是否落在某侧拍面的判定盒里
//   · handWorldPos         发球时手心世界坐标
//   · shotTimingReachAt / shotSweetPast / ballHeightAtSweetPlane  预推球到达击球平面
//   · matchSweetTimeLeft   距「最佳按下时机」还有多少秒（HUD 光圈 / 玩家按键共用）
// 判定与画面显示用同一套函数，保证「看到哪就能打到哪」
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
bool shotTimingReachAt(int side, const glm::vec3& p)
{
	int act = autoSwingActionForHeight(p.y);
	return ballInReach(side, p, act, 1.0f);
}
// 甜区中心：球到达判定盒中心高度/平面（也就是球真正靠近球拍的那一刻），
// 而不是刚擦到判定盒外沿；没有光圈提示时，玩家看着球靠近球拍按下就能落在甜区附近。
bool shotSweetPast(int side, const glm::vec3& p)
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
float ballHeightAtSweetPlane(int side)
{
	if (!ball.active || ball.lastHitter == side) return ball.pos.y;

	const float g = GRAVITY * ((ball.gMul > 0.01f) ? ball.gMul : 1.0f);
	const float tableTop = TABLE_HEIGHT + BALL_RADIUS;
	const float hx = TABLE_WIDTH * 0.5f;
	const float hz = TABLE_LENGTH * 0.5f;
	const float step = 1.0f / 120.0f;

	// 球已经过了击球平面：沿同一套物理往回推到刚越过平面的位置
	if (ball.bouncedOn[side] && shotSweetPast(side, ball.pos)) {
		glm::vec3 q = ball.pos;
		glm::vec3 w = ball.vel;
		for (int i = 0; i < 72; i++) {
			w.y += g * step;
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
		v.y -= g * step;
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

	const float g = GRAVITY * ((ball.gMul > 0.01f) ? ball.gMul : 1.0f);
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
			w.y += g * step;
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
		v.y -= g * step;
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
