// ===========================================================================
// game/Ball.cpp —— 球的物理与轨迹解算
//
// 三条铁律（用户明确要求）：
//   1. 球在飞行中只由物理积分移动，任何地方都不许把球「挪」过去；
//      只有发球前被握在手里时才跟随手（ballHoldAt），那是持球不是瞬移。
//   2. 击球前必须先在自家台面弹过（bouncedOn 记录），否则不许击球。
//   3. 落点用几何反解算出来，保证一定落在指定区域，而不是随手给个方向。
// ===========================================================================
#include "Ball.h"
#include "../core/Globals.h"
#include "Match.h"
#include "../audio/Audio.h"
#include "../core/SceneGraph.h"
#include <cmath>

const float BALL_RADIUS = 0.028f;
const float GRAVITY = 9.8f;

Ball ball;
SceneNode* ballNode = NULL;

// 弧顶高度（相对台面）：放高球最高，扣杀最平
const float ACTION_APEX[3] = { 1.10f, 0.55f, 0.32f };
// 落点纵深（离球网多远）：扣杀最短最陡，高球可以打深
const float ACTION_DEPTH[3][2] = { { 0.70f, 1.15f }, { 0.55f, 1.00f }, { 0.30f, 0.70f } };

// ---------------------------------------------------------------------------
// 把物理位置同步到渲染节点（唯一允许写 ballNode->position 的地方，除建场景外）
// ---------------------------------------------------------------------------
static void syncBallNode()
{
	if (ballNode != NULL) ballNode->position = ball.pos;
}

// ---------------------------------------------------------------------------
// 初始化：把球节点交给本模块管理
// 参数：node —— SceneNode*，场景里那颗球的节点（可以为 NULL，纯物理测试用）
// ---------------------------------------------------------------------------
void ballInit(SceneNode* node)
{
	ballNode = node;
	ballReset();
}

// ---------------------------------------------------------------------------
// 收球：球回到球桌正上方待机位置（不参与碰撞）
// ---------------------------------------------------------------------------
void ballReset()
{
	ball.pos = glm::vec3(0.0f, TABLE_HEIGHT + 0.30f, 0.0f);
	ball.vel = glm::vec3(0.0f);
	ball.active = false;
	ball.held = false;
	ball.lastHitter = 0;
	ball.bouncedOn[0] = false;
	ball.bouncedOn[1] = false;
	ball.lastBounceSide = -1;
	ball.lifeTime = 0.0f;
	// 击球 / 发球都走 ballLaunch，这一声「啪」就是球拍碰到球的瞬间
	audioPlay("hit", 0.75f);
	syncBallNode();
}

// ---------------------------------------------------------------------------
// 持球：发球前球握在手里，位置跟着手动（这不是瞬移，是球在手心里）
// 参数：handPos —— glm::vec3，手掌心的世界坐标
// ---------------------------------------------------------------------------
void ballHoldAt(const glm::vec3& handPos)
{
	ball.pos = handPos;
	ball.vel = glm::vec3(0.0f);
	ball.active = false;
	ball.held = true;
	syncBallNode();
}

// ---------------------------------------------------------------------------
// 起飞：给球一个初速度，交给物理
// 参数：
//   from   —— glm::vec3，出球点（就是击球瞬间球所在的位置，绝不改写它）
//   vel    —— glm::vec3，初速度（m/s）
//   hitter —— int，这一拍是谁打的（0 玩家 / 1 AI）
// ---------------------------------------------------------------------------
void ballLaunch(const glm::vec3& from, const glm::vec3& vel, int hitter)
{
	ball.pos = from;
	ball.vel = vel;
	ball.active = true;
	ball.held = false;
	ball.lastHitter = hitter;
	ball.bouncedOn[0] = false;
	ball.bouncedOn[1] = false;
	ball.lastBounceSide = -1;
	ball.lifeTime = 0.0f;
	// 击球 / 发球都走 ballLaunch，这一声「啪」就是球拍碰到球的瞬间
	audioPlay("hit", 0.75f);
	syncBallNode();
}

// ---------------------------------------------------------------------------
// 一步物理：重力积分 + 台面反弹 + 球网阻挡 + 地面/天花板
// 参数：dt —— float，本帧时间（秒）
// ---------------------------------------------------------------------------
void ballStep(float dt)
{
	if (!ball.active) {
		syncBallNode();
		return;
	}
	if (dt > 0.033f) dt = 0.033f;			// 掉帧保护，避免穿过台面
	ball.lifeTime += dt;

	const float tableTop = TABLE_HEIGHT + BALL_RADIUS;		// 球心碰到台面时的高度
	const float hx = TABLE_WIDTH * 0.5f;
	const float hz = TABLE_LENGTH * 0.5f;
	const float netTop = TABLE_HEIGHT + NET_HEIGHT;
	const float netHalf = 0.915f;							// 网面半宽（比台面宽一点）

	// 重力
	ball.vel.y -= GRAVITY * dt;

	glm::vec3 prev = ball.pos;
	glm::vec3 next = prev + ball.vel * dt;

	// ---- 1) 台面反弹：从上方穿过台面平面，且落点在台面范围内 ----
	if (ball.vel.y < 0.0f && prev.y >= tableTop && next.y < tableTop &&
		fabsf(next.x) <= hx && fabsf(next.z) <= hz) {
		float t = (prev.y - tableTop) / (prev.y - next.y);
		glm::vec3 hit = prev + (next - prev) * t;
		ball.pos = glm::vec3(hit.x, tableTop, hit.z);
		ball.vel.y = -ball.vel.y * 0.86f;			// 台面吸能
		ball.vel.x *= 0.99f;
		ball.vel.z *= 0.99f;
		int side = (ball.pos.z > 0.0f) ? 0 : 1;		// 玩家半场 z>0
		ball.bouncedOn[side] = true;
		ball.lastBounceSide = side;
		// 球落台那一声：音量跟着撞台速度走，轻落轻响
		float impact = fabsf(ball.vel.y);
		float g = 0.35f + impact * 0.09f;
		if (g > 0.9f) g = 0.9f;
		audioPlay("bounce", g);
		if (ball.vel.y < 0.35f) ball.vel.y = 0.35f;	// 防止彻底贴台面
		syncBallNode();
		return;
	}

	// ---- 2) 球网：穿过 z = 0 平面且高度低于网顶 ----
	if (prev.z * next.z < 0.0f && fabsf(ball.vel.z) > 1e-5f) {
		float t = (0.0f - prev.z) / (next.z - prev.z);
		glm::vec3 cross = prev + (next - prev) * t;
		if (fabsf(cross.x) <= netHalf && cross.y <= netTop) {
			// 撞网：往回弹一点，几乎丢掉速度
			ball.pos = glm::vec3(cross.x, cross.y, prev.z > 0.0f ? 0.035f : -0.035f);
			ball.vel.z = -ball.vel.z * 0.18f;
			ball.vel.x *= 0.35f;
			if (ball.vel.y > 0.0f) ball.vel.y *= 0.35f;
			netHits++;
			syncBallNode();
			return;
		}
	}

	// ---- 3) 地面：落地就是死球 ----
	if (next.y <= BALL_RADIUS) {
		ball.pos = glm::vec3(next.x, BALL_RADIUS, next.z);
		ball.vel = glm::vec3(0.0f);
		ball.active = false;			// 交给 Match 判分
		syncBallNode();
		return;
	}

	// ---- 4) 天花板 ----
	if (next.y > ROOM_HEIGHT - BALL_RADIUS) {
		next.y = ROOM_HEIGHT - BALL_RADIUS;
		ball.vel.y = -fabsf(ball.vel.y) * 0.4f;
	}

	ball.pos = next;
	syncBallNode();
}

// ---------------------------------------------------------------------------
// 落点计算：根据「击球方 + 动作 + 想打的区域 + 力度」得出台面上的目标落点
// 参数：
//   side   —— int，0 玩家（打向 -Z 半场）/ 1 AI（打向 +Z 半场）
//   action —— int，0 高球 / 1 正常 / 2 扣杀（决定离网多远：扣杀最靠网前）
//   zone   —— int，0 左 / 1 中 / 2 右（以击球者面向对面的左右为准）
//   power  —— float，力度系数，越大落点越深（当前固定 1.0）
// 返回值：glm::vec3，台面上的落点（y = 台面高度）
//
// 说明：区域的「左」是相对击球者的。玩家朝 -Z，其左手边是世界 +X 还是 -X？
//       相机在玩家身后朝 -Z 看，屏幕左 = 世界 -X，所以玩家视角的左 = 世界 -X；
//       AI 朝 +Z，其视角的左 = 世界 +X。故 AI 需要把横向坐标取反。
// ---------------------------------------------------------------------------
glm::vec3 shotTarget(int side, int action, int zone, float power)
{
	// 纵深：离网多远
	float depth = randRange(ACTION_DEPTH[action][0], ACTION_DEPTH[action][1]);
	depth *= power;
	if (depth > TABLE_LENGTH * 0.5f - 0.12f) depth = TABLE_LENGTH * 0.5f - 0.12f;

	// 横向：局部坐标，左负右正
	float lx;
	if (zone == 0)      lx = -randRange(0.28f, 0.60f);
	else if (zone == 2) lx = randRange(0.28f, 0.60f);
	else                lx = randRange(-0.24f, 0.24f);

	float wx = (side == 0) ? lx : -lx;			// AI 的左右要镜像
	float wz = (side == 0) ? -depth : depth;	// 永远打向对方半场
	return glm::vec3(wx, TABLE_HEIGHT + BALL_RADIUS, wz);
}

// ---------------------------------------------------------------------------
// 轨迹反解：知道「从哪打」和「要落到哪」，反推初速度
// 参数：
//   from   —— glm::vec3，击球点（球当前的位置，原样使用，不改写）
//   side   —— int，0 玩家 / 1 AI
//   action —— int，0 高球 / 1 正常 / 2 扣杀
//   zone   —— int，0 左 / 1 中 / 2 右
//   power  —— float，力度系数（>1 更快更平）
// 返回值：glm::vec3，初速度（m/s）
//
// 原理：
//   先取目标点 T，再用竖直方向的一维抛体公式定 vy 与飞行时间 t：
//     弧顶高度 apex 已知 → vy = sqrt(2g(apex - y0))
//     落地时 y = T.y      → t  = (vy + sqrt(vy² + 2g(y0 - T.y))) / g
//   水平方向只是匀速插值：vx = (T.x - x0)/t，vz = (T.z - z0)/t。
//   这样球一定在 t 秒后落在 T 点上，落点区域 100% 可控。
//   最后做一次「过网保险」：若在 z=0 处高度不够，就抬高弧顶重算。
// ---------------------------------------------------------------------------
// 给定落点 T 与弧顶高度反解初速度（solveShot / solveShotTiered 共用）
static glm::vec3 solveShotToTarget(const glm::vec3& from, glm::vec3 T, float apex)
{
	for (int iter = 0; iter < 6; iter++) {
		float y0 = from.y;
		float vy;
		if (apex > y0 + 0.02f) vy = sqrtf(2.0f * GRAVITY * (apex - y0));
		else vy = -0.5f;								// 击球点已经比弧顶高，只能平推

		float dy = y0 - T.y;
		float disc = vy * vy + 2.0f * GRAVITY * dy;
		if (disc < 0.0f) { apex += 0.25f; continue; }	// 够不着，抬高再来
		float t = (vy + sqrtf(disc)) / GRAVITY;
		if (t < 0.06f) t = 0.06f;

		glm::vec3 v((T.x - from.x) / t, vy, (T.z - from.z) / t);

		// 过网保险：z=0 处至少比网顶高 5cm
		if (fabsf(v.z) > 1e-4f) {
			float tn = (0.0f - from.z) / v.z;
			if (tn > 0.0f && tn < t) {
				float yn = from.y + vy * tn - 0.5f * GRAVITY * tn * tn;
				float need = TABLE_HEIGHT + NET_HEIGHT + 0.05f;
				if (yn < need) { apex += 0.20f; continue; }
			}
		}
		return v;
	}

	// 兜底：直接朝目标平推（理论上走不到这里）
	glm::vec3 d = T - from;
	float flat = sqrtf(d.x * d.x + d.z * d.z);
	if (flat < 1e-4f) flat = 1e-4f;
	float speed = flat / 0.45f;
	return glm::vec3(d.x / flat * speed, 1.6f, d.z / flat * speed);
}

glm::vec3 solveShot(const glm::vec3& from, int side, int action, int zone, float power)
{
	glm::vec3 T = shotTarget(side, action, zone, power);
	float apex = TABLE_HEIGHT + ACTION_APEX[action];
	// 力度越大，弧顶越低（更冲）
	apex -= (power - 1.0f) * 0.35f;
	return solveShotToTarget(from, T, apex);
}

glm::vec3 solveShotTiered(const glm::vec3& from, int side, int action, int zone,
	float power, int tier, float aimErrX, float depthDelta, int quality)
{
	if (tier < 0) tier = 0;
	if (tier > 2) tier = 2;
	(void)tier;
	if (action < 0) action = 0;
	if (action > 2) action = 2;
	if (quality < 0) quality = 0;
	if (quality > 2) quality = 2;

	// 纵深：保留三种动作原来的落点区别（高球深、正常居中、扣杀短而陡），
	// 再由质量力度放大/缩短；时机偏早偏短、偏晚偏长可以把它推出台外。
	float depth = randRange(ACTION_DEPTH[action][0], ACTION_DEPTH[action][1]) * power;
	depth += (action == 0) ? 0.04f : ((action == 2) ? -0.02f : 0.0f);
	if (depth > 1.26f) depth = 1.26f;			// 质量再好也先落在台内
	if (depth < 0.20f) depth = 0.20f;
	depth += depthDelta;
	if (depth < 0.12f) depth = 0.12f;
	if (depth > 1.85f) depth = 1.85f;			// 允许偏晚时打出底线判出界

	// 横向：沿用左/中/右区域，再叠加甜区/时机误差与左右偏差
	float lx;
	if (zone == 0)      lx = -randRange(0.28f, 0.60f);
	else if (zone == 2) lx = randRange(0.28f, 0.60f);
	else                lx = randRange(-0.24f, 0.24f);
	float wx = (side == 0) ? lx : -lx;
	wx += aimErrX;
	if (wx > 0.95f) wx = 0.95f;					// 允许失误打出边线
	if (wx < -0.95f) wx = -0.95f;

	float wz = (side == 0) ? -depth : depth;
	glm::vec3 T(wx, TABLE_HEIGHT + BALL_RADIUS, wz);

	// 弧线：高球随质量更高；正常球/扣杀随质量更快更平（三者的速度向量明显不同）
	float apex;
	if (action == 0) {
		float h = ACTION_APEX[0];
		if (quality == 0)      h = 1.28f;			// 甜区放高球：更高
		else if (quality == 2) h = 0.64f;			// 勉强回球：只比正常球略高，不突然变完整高球
		apex = TABLE_HEIGHT + h;
	}
	else if (action == 2) {
		apex = TABLE_HEIGHT + ACTION_APEX[2] - (power - 1.0f) * 0.28f;	// 扣杀：低平下压
	}
	else {
		apex = TABLE_HEIGHT + ACTION_APEX[1] - (power - 1.0f) * 0.30f;	// 正常：中等弧线
	}
	return solveShotToTarget(from, T, apex);
}
// ---------------------------------------------------------------------------
// 预推：按当前速度往后推 t 秒，返回那时球心的位置（只是算，不动球）
// 参数：t —— float，往前预测多少秒（<0 当 0）
// 返回值：glm::vec3，预测的球心世界坐标
// 说明：用 1/240 秒的小步长积分，和 ballStep 用同一套重力与台面弹性，
//       所以「刚好赶上台面弹一下」这种球也能预测得比较准。
// ---------------------------------------------------------------------------
glm::vec3 predictBallPos(float t)
{
	if (!ball.active || t <= 0.0f) return ball.pos;

	glm::vec3 p = ball.pos;
	glm::vec3 v = ball.vel;

	const float tableTop = TABLE_HEIGHT + BALL_RADIUS;
	const float hx = TABLE_WIDTH * 0.5f;
	const float hz = TABLE_LENGTH * 0.5f;

	float remain = t;
	const float step = 1.0f / 240.0f;

	while (remain > 1e-6f) {
		float dt = (remain < step) ? remain : step;
		remain -= dt;

		v.y -= GRAVITY * dt;
		glm::vec3 np = p + v * dt;

		// 台面反弹（和 ballStep 的判据一致）
		if (v.y < 0.0f && p.y >= tableTop && np.y < tableTop
			&& fabsf(np.x) <= hx && fabsf(np.z) <= hz) {
			p = glm::vec3(np.x, tableTop, np.z);
			v.y = -v.y * 0.86f;
			v.x *= 0.99f;
			v.z *= 0.99f;
			continue;
		}
		p = np;
	}
	return p;
}