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
#include "../core/TableConfig.h"
#include "../audio/Audio.h"
#include "../core/SceneGraph.h"
#include <cmath>

const float BALL_RADIUS = 0.028f;
const float GRAVITY = 9.8f;

Ball ball;
SceneNode* ballNode = NULL;

// 联机方案 A：击球事件序号 + 最近一次出球状态（主机快照里带给客机本地起飞用）
static uint32_t gLaunchSeq = 0;
static BallLaunchRecord gLastLaunch;

uint32_t ballLaunchCount() { return gLaunchSeq; }
const BallLaunchRecord& ballLastLaunch() { return gLastLaunch; }

// 弧顶高度（相对台面）：放高球最高，扣杀最平
const float ACTION_APEX[3] = { 1.10f, 0.55f, 0.32f };
// 落点纵深（离球网多远）：高球可以打深；正常居中；扣杀打深一点才能又平又快，
// 太短会让过网保险把弧线抬成普通抛物线，看起来就不像扣杀了
const float ACTION_DEPTH[3][2] = { { 0.70f, 1.15f }, { 0.55f, 1.00f }, { 0.85f, 1.18f } };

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
//   power  —— float，连续击球力度倍率（0.90~1.10），决定播放哪一档强度的击球音效
// ---------------------------------------------------------------------------
void ballLaunch(const glm::vec3& from, const glm::vec3& vel, int hitter, float power)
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

	// 记录这一拍，供主机快照把「击球事件」发给客机，让客机从同一初速度本地起飞
	gLaunchSeq++;
	gLastLaunch.seq = gLaunchSeq;
	gLastLaunch.from = from;
	gLastLaunch.vel = vel;
	gLastLaunch.hitter = hitter;
	gLastLaunch.power = power;

	// 击球 / 发球都走 ballLaunch，这一声「啪」就是球拍碰到球的瞬间；
	// 用轻 / 中 / 重三种采样覆盖连续力度区间，并让音量随力度轻微变化，避免所有球一个响度
	// 连续音色过渡：0.90 纯轻音，1.00 纯中音，1.10 纯重音，中间按权重交叉混合两套采样；
	// 不再在 1.00 / 1.05 处突然换文件，力度变化听起来是连续的。
	float p = power;
	if (p < 0.90f) p = 0.90f;
	else if (p > 1.10f) p = 1.10f;
	if (p < 1.00f) {
		float u = (p - 0.90f) / 0.10f;				// 0=轻，1=中
		if (u < 0.999f) audioPlay("hit_light", 0.78f * (1.0f - u));
		if (u > 0.001f) audioPlay("hit_mid", 0.90f * u);
	}
	else {
		float u = (p - 1.00f) / 0.10f;				// 0=中，1=重
		if (u < 0.999f) audioPlay("hit_mid", 0.90f * (1.0f - u));
		if (u > 0.001f) audioPlay("hit_heavy", 0.98f * u);
	}
	syncBallNode();
}

// ---------------------------------------------------------------------------
// 联机方案 A：静默写入球的完整物理状态
// 参数：pos / vel —— 球心位置与速度；active / held —— 是否在飞 / 是否握在手里；
//       lastHitter —— 最近击球者；bounced0/1 —— 两边台面是否已经弹过；
//       lastBounceSide —— 最近弹台半场；lifeTime —— 本拍已飞时长
// 说明：不播放击球音效，只用于客机同步持球/死球/纠偏，之后照常由 ballStep 本地推进。
// ---------------------------------------------------------------------------
void ballApplyState(const glm::vec3& pos, const glm::vec3& vel, bool active, bool held,
	int lastHitter, bool bounced0, bool bounced1, int lastBounceSide, float lifeTime)
{
	ball.pos = pos;
	ball.vel = vel;
	ball.active = active;
	ball.held = held;
	ball.lastHitter = lastHitter;
	ball.bouncedOn[0] = bounced0;
	ball.bouncedOn[1] = bounced1;
	ball.lastBounceSide = lastBounceSide;
	ball.lifeTime = lifeTime;
	syncBallNode();
}

// ---------------------------------------------------------------------------
// 确定性状态指纹（FNV-1a）：把球的浮点位和标志位压成一个 32 位数
// 主机快照和客机本地模拟在同一 tick 算出来的值必须相同；不同就触发一次纠偏。
// ---------------------------------------------------------------------------
static void hashBytes(uint32_t& h, const void* data, size_t n)
{
	const unsigned char* p = (const unsigned char*)data;
	for (size_t i = 0; i < n; i++) {
		h ^= (uint32_t)p[i];
		h *= 16777619u;
	}
}

uint32_t ballStateHash()
{
	uint32_t h = 2166136261u;
	float f[7] = { ball.pos.x, ball.pos.y, ball.pos.z,
		ball.vel.x, ball.vel.y, ball.vel.z, ball.lifeTime };
	hashBytes(h, f, sizeof(f));
	uint8_t b[5] = {
		(uint8_t)(ball.active ? 1 : 0),
		(uint8_t)(ball.held ? 1 : 0),
		(uint8_t)(ball.lastHitter & 0xFF),
		(uint8_t)(ball.bouncedOn[0] ? 1 : 0),
		(uint8_t)(ball.bouncedOn[1] ? 1 : 0)
	};
	hashBytes(h, b, sizeof(b));
	int8_t lbs = (int8_t)ball.lastBounceSide;
	hashBytes(h, &lbs, sizeof(lbs));
	return h;
}

// ---------------------------------------------------------------------------
// 一步物理：解析抛物线积分 + 连续碰撞时刻 + 台面反弹 + 球网阻挡 + 地面/天花板
// 参数：dt —— float，本帧时间（秒）
//
// 说明：击球瞬间已经用解析公式算好了初速度，自由飞行段就是
//   p(t) = p0 + v0*t + 0.5*(0,-g,0)*t^2
// 这里直接用这个解析式推进，并解出穿过台面 / 球网 / 地面的精确时刻，
// 不再用分帧半隐式欧拉积分（那会让实际高度比解析值偏低，掉帧时甚至偏低 6~8cm）。
// 每个子步最多 1/240s，既保证碰撞时刻精确，也避免掉帧穿透。
// ---------------------------------------------------------------------------
void ballStep(float dt)
{
	if (!ball.active) {
		syncBallNode();
		return;
	}
	if (dt > 0.033f) dt = 0.033f;			// 掉帧保护
	ball.lifeTime += dt;

	const float tableTop = TABLE_HEIGHT + BALL_RADIUS;		// 球心碰到台面时的高度
	const float hx = TABLE_WIDTH * 0.5f;
	const float hz = TABLE_LENGTH * 0.5f;
	const float netTop = TABLE_HEIGHT + NET_HEIGHT;
	const float netHalf = 0.915f;							// 网面半宽（比台面宽一点）
	const float ceilY = ROOM_HEIGHT - BALL_RADIUS;

	// 固定最大子步：自由飞行用解析式，所以子步只影响碰撞检测精度
	const float MAX_SUB = 1.0f / 240.0f;
	int subCount = (int)ceilf(dt / MAX_SUB);
	if (subCount < 1) subCount = 1;
	const float h = dt / (float)subCount;

	for (int s = 0; s < subCount; s++) {
		if (!ball.active) return;

		const glm::vec3 p0 = ball.pos;
		const glm::vec3 v0 = ball.vel;
		const glm::vec3 p1 = p0 + v0 * h + glm::vec3(0.0f, -0.5f * GRAVITY * h * h, 0.0f);

		// 各碰撞事件在本次子步内的时间；-1 表示没有
		float tTable = -1.0f;
		float tNet = -1.0f;
		float tFloor = -1.0f;

		// ---- 1) 台面：从上方穿过 tableTop，且该时刻球心投影落在台面内 ----
		// 用解析求根判断「本子步内是否到达台面」，而不是只比较 p0/p1 严格跨过：
		// 旧条件在球刚好落在台面高度（p0.y == tableTop 且正在下落）时算出 tc == 0，
		// 被 tc > 1e-5 过滤掉，下一子步 p0 已在台面下，球就会直接穿过桌面掉下去。
		if (v0.y < 0.0f) {
			float disc = v0.y * v0.y + 2.0f * GRAVITY * (p0.y - tableTop);
			if (disc >= 0.0f) {
				float tc = (v0.y + sqrtf(disc)) / GRAVITY;
				// 球心只比台面低不到 1mm（浮点边界误差）也按台面处理，落台弹起
				if (tc < 0.0f && p0.y >= tableTop - 1e-3f) tc = 0.0f;
				if (tc >= 0.0f && tc <= h + 1e-6f) {
					float cx = p0.x + v0.x * tc;
					float cz = p0.z + v0.z * tc;
					// 判定用球心投影：台沿向外放宽一个球半径，球边缘压到台沿也算落台，
					// 避免球心只差几厘米时看起来「擦着桌边穿过去」
					if (fabsf(cx) <= hx + BALL_RADIUS && fabsf(cz) <= hz + BALL_RADIUS) tTable = tc;
				}
			}
		}

		// ---- 2) 球网：穿过 z=0 平面的精确时刻（z 方向匀速）----
		if (fabsf(v0.z) > 1e-5f) {
			float tc = -p0.z / v0.z;
			// 同样不能用 tc > 1e-5：球刚好在子步边界到达网面时 tc 可能是 0，
			// 漏掉后下一子步已经过网，球会直接穿网。只接受本子步内且沿朝向网面运动的根。
			if (tc >= 0.0f && tc <= h + 1e-6f) {
				float cx = p0.x + v0.x * tc;
				float cy = p0.y + v0.y * tc - 0.5f * GRAVITY * tc * tc;
				if (fabsf(cx) <= netHalf && cy <= netTop) tNet = tc;
			}
		}

		// ---- 3) 地面：球心到达 BALL_RADIUS ----
		if (v0.y < 0.0f) {
			float tc = -1.0f;
			if (p0.y <= BALL_RADIUS + 1e-4f) {
				tc = 0.0f;						// 已经在贴地高度且还在下落：直接落地，不能继续往下穿
			}
			else {
				float disc = v0.y * v0.y + 2.0f * GRAVITY * (p0.y - BALL_RADIUS);
				if (disc >= 0.0f) tc = (v0.y + sqrtf(disc)) / GRAVITY;
			}
			if (tc >= 0.0f && tc <= h + 1e-6f) tFloor = tc;
		}

		// 取最早发生的事件（0 无 / 1 台面 / 2 球网 / 3 地面）
		int ev = 0;
		float tEv = h + 1.0f;
		if (tTable >= 0.0f && tTable < tEv) { tEv = tTable; ev = 1; }
		if (tNet >= 0.0f && tNet < tEv) { tEv = tNet; ev = 2; }
		if (tFloor >= 0.0f && tFloor < tEv) { tEv = tFloor; ev = 3; }

		if (ev == 1) {
			glm::vec3 hit = p0 + v0 * tEv + glm::vec3(0.0f, -0.5f * GRAVITY * tEv * tEv, 0.0f);
			float vyHit = v0.y - GRAVITY * tEv;
			ball.pos = glm::vec3(hit.x, tableTop, hit.z);
			ball.vel = glm::vec3(v0.x * 0.99f, -vyHit * 0.86f, v0.z * 0.99f);	// 台面吸能
			int side = (ball.pos.z > 0.0f) ? 0 : 1;		// 玩家半场 z>0
			ball.bouncedOn[side] = true;
			ball.lastBounceSide = side;
			// 球落台那一声：音量跟着撞台速度走，轻落轻响
			float impact = fabsf(vyHit);
			float g = 0.35f + impact * 0.09f;
			if (g > 0.9f) g = 0.9f;
			audioPlay("bounce", g);
			if (ball.vel.y < 0.35f) ball.vel.y = 0.35f;	// 防止彻底贴台面
			syncBallNode();
			return;
		}

		if (ev == 2) {
			glm::vec3 cross = p0 + v0 * tEv + glm::vec3(0.0f, -0.5f * GRAVITY * tEv * tEv, 0.0f);
			float vyHit = v0.y - GRAVITY * tEv;
			// 撞网：往回弹一点，几乎丢掉速度
			ball.pos = glm::vec3(cross.x, cross.y, p0.z > 0.0f ? 0.035f : -0.035f);
			ball.vel.z = -v0.z * 0.18f;
			ball.vel.x = v0.x * 0.35f;
			ball.vel.y = (vyHit > 0.0f) ? (vyHit * 0.35f) : vyHit;
			netHits++;
			syncBallNode();
			return;
		}

		if (ev == 3) {
			glm::vec3 hit = p0 + v0 * tEv + glm::vec3(0.0f, -0.5f * GRAVITY * tEv * tEv, 0.0f);
			ball.pos = glm::vec3(hit.x, BALL_RADIUS, hit.z);
			ball.vel = glm::vec3(0.0f);
			ball.active = false;			// 交给 Match 判分
			syncBallNode();
			return;
		}

		// 本子步无碰撞：直接落到解析式算出的位置，速度精确加上重力冲量
		ball.pos = p1;
		ball.vel = glm::vec3(v0.x, v0.y - GRAVITY * h, v0.z);

		// ---- 4) 天花板 ----
		if (ball.pos.y > ceilY) {
			ball.pos.y = ceilY;
			ball.vel.y = -fabsf(ball.vel.y) * 0.4f;
		}
	}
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
// 给定落点 T 与弧顶高度反解初速度（solveShot / solveShotByTiming 共用）
static glm::vec3 solveShotToTarget(const glm::vec3& from, glm::vec3 T, float apex)
{
	for (int iter = 0; iter < 10; iter++) {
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

		// 过网余量：z=0 处球心至少高出网顶一个球半径 + 1cm（视觉上刚好擦网而过）。
		// 自由飞行已改为解析抛物线推进，不再有分帧积分下坠，所以只需要很小的安全余量。
		if (fabsf(v.z) > 1e-4f) {
			float tn = (0.0f - from.z) / v.z;
			if (tn > 0.0f && tn < t) {
				float yn = from.y + vy * tn - 0.5f * GRAVITY * tn * tn;
				float need = TABLE_HEIGHT + NET_HEIGHT + BALL_RADIUS + 0.01f;
				if (yn < need) { apex += 0.20f; continue; }
			}
		}

		// 台面侧沿保护：如果出球点在球台外，球路不能从台面侧边直接钻进台面下方
		// （贴台低球被站在台边的人打到时，偶尔会从侧面穿进桌板；这里抬高弧线让它先越过台沿）
		{
			const float hx = TABLE_WIDTH * 0.5f;
			const float hz = TABLE_LENGTH * 0.5f;
			const float tableTop = TABLE_HEIGHT + BALL_RADIUS;
			bool insideFootprint = fabsf(from.x) <= hx && fabsf(from.z) <= hz;
			if (!insideFootprint) {
				float enter = 0.0f;
				float leave = t;
				if (fabsf(v.x) > 1e-5f) {
					float a = (-hx - from.x) / v.x;
					float b = (hx - from.x) / v.x;
					if (a > b) { float tmp = a; a = b; b = tmp; }
					if (a > enter) enter = a;
					if (b < leave) leave = b;
				}
				else if (fabsf(from.x) > hx) {
					enter = 1e9f;
				}
				if (fabsf(v.z) > 1e-5f) {
					float a = (-hz - from.z) / v.z;
					float b = (hz - from.z) / v.z;
					if (a > b) { float tmp = a; a = b; b = tmp; }
					if (a > enter) enter = a;
					if (b < leave) leave = b;
				}
				else if (fabsf(from.z) > hz) {
					enter = 1e9f;
				}
				if (enter <= leave && enter > 1e-4f && enter < t) {
					float yEnter = from.y + vy * enter - 0.5f * GRAVITY * enter * enter;
					if (yEnter < tableTop + 0.01f) { apex += 0.18f; continue; }
				}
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

glm::vec3 solveShotByTiming(const glm::vec3& from, int side, int action, int zone,
	float power, float aimErrX, float depthDelta)
{
	if (action < 0) action = 0;
	if (action > 2) action = 2;

	// 纵深：保留三种动作原来的落点区别（高球深、正常居中、扣杀短而陡），
	// 再由连续力度小幅放大/缩短（削弱力度对深度的放大，避免高力度正常击球过快）；
	// 时机偏早偏短、偏晚偏长也会微调，但最终落点夹在台内，
	// 不允许因为一次偏晚的击球直接把球送出桌面（旧版可推到 1.85m，是偶发「飞出桌面」的来源）。
	float depth = randRange(ACTION_DEPTH[action][0], ACTION_DEPTH[action][1])
		* (1.0f + 0.4f * (power - 1.0f));
	if (depth > 1.18f) depth = 1.18f;			// 给时机误差留出台面余量
	if (depth < 0.20f) depth = 0.20f;
	depth += depthDelta;
	if (depth < 0.18f) depth = 0.18f;
	if (depth > 1.35f) depth = 1.35f;			// 台面半长 1.37m，留 2cm 安全边

	// 横向：沿用左/中/右区域，再叠加时机误差与左右偏差；同样夹在台面宽度内
	float lx;
	if (zone == 0)      lx = -randRange(0.28f, 0.60f);
	else if (zone == 2) lx = randRange(0.28f, 0.60f);
	else                lx = randRange(-0.24f, 0.24f);
	float wx = (side == 0) ? lx : -lx;
	wx += aimErrX;
	if (wx > 0.70f) wx = 0.70f;					// 台面半宽约 0.7625m，留边不出界
	if (wx < -0.70f) wx = -0.70f;

	float wz = (side == 0) ? -depth : depth;
	glm::vec3 T(wx, TABLE_HEIGHT + BALL_RADIUS, wz);

	// 弧线：以原版无档位轨迹为基准（power=1.0 时高球=1.10m、正常=0.55m、扣杀=0.32m）；
	// 力度越大高球越高、正常/扣杀越平越快；力度小只稍微影响，不会突然塌成软球。
	float apex;
	if (action == 0) {
		float h = ACTION_APEX[0] + (power - 1.0f) * 0.60f;	// 1.10→1.16m，1.00→1.10m，0.90→1.04m
		apex = TABLE_HEIGHT + h;
	}
	else if (action == 2) {
		// 扣杀：弧顶固定在网顶上方一点，靠落点打深 + 力度提速度，形成低平快速的扣杀；
		// 不再随力度把弧顶压低后被过网保险反复抬高，否则外观会退化成普通抛物线。
		apex = TABLE_HEIGHT + ACTION_APEX[2] + 0.02f;
	}
	else {
		apex = TABLE_HEIGHT + ACTION_APEX[1] - (power - 1.0f) * 0.12f;	// 正常：力度只轻微压低弧顶，避免高力度时速度过快
		// 贴台低球正常平打：击球点越接近台面，弧顶越低越平，避免看起来像在高抛；
		// 正常高度来球（约 0.95m 以上）仍保持原版弧顶不变。
		float low = (TABLE_HEIGHT + 0.19f - from.y) / 0.19f;	// 0.95m→0，0.76m→1
		if (low < 0.0f) low = 0.0f;
		if (low > 1.0f) low = 1.0f;
		apex -= low * 0.28f;
	}
	return solveShotToTarget(from, T, apex);
}

// ---------------------------------------------------------------------------
// 发球专用轨迹解算：先弹自己半场，再弹对方半场
// 参数：
//   from  —— glm::vec3，出球点（发球瞬间手心的位置）
//   side  —— int，发球方：0 玩家向 -Z 发，1 AI 向 +Z 发
//   zone  —— int，对方半场落点区：0 左 / 1 中 / 2 右（发球方视角）
//   power —— float，力度倍率（发球档位和道具力量；会把第二跳目标略微加深）
// 返回值：glm::vec3，球的初速度（m/s）
// 说明：按真实乒乓球发球规则，球必须先落在发球方自己半场，弹起后过网，
//       再落到对方半场。这里用解析抛物线加台面反弹系数反推初速度：
//       选中第一跳深度 d1 和第一段飞行时间 t1 后，弹起高度/时间都由物理决定，
//       再反推第二跳深度和横向落点；搜索出两跳都在台内、能过网、最接近目标区的解。
// ---------------------------------------------------------------------------
glm::vec3 solveServe(const glm::vec3& from, int side, int zone, float power)
{
	if (side < 0) side = 0;
	if (side > 1) side = 1;
	if (zone < 0) zone = 0;
	if (zone > 2) zone = 2;

	const float yT = TABLE_HEIGHT + BALL_RADIUS;		// 球心落台高度
	const float hx = TABLE_WIDTH * 0.5f;
	const float hz = TABLE_LENGTH * 0.5f;
	const float netY = TABLE_HEIGHT + NET_HEIGHT;		// 球网阻挡高度
	const float g = GRAVITY;
	const float e = 0.86f;								// 与 ballStep 的台面恢复系数一致
	const float xLimit = hx - 0.06f;					// 横向留边
	const float zLimit = hz - 0.05f;					// 纵向留边
	const float dirZ = (side == 0) ? -1.0f : 1.0f;		// 发球飞向对方的方向

	// 对方半场想打到的横向位置（左 / 中 / 右，以发球方视角）
	float lx;
	if (zone == 0)      lx = -randRange(0.32f, 0.60f);
	else if (zone == 2) lx = randRange(0.32f, 0.60f);
	else                lx = randRange(-0.26f, 0.26f);
	const float xWant = (side == 0) ? lx : -lx;

	// 第二跳目标深度：随力度略加深
	float d2Want = randRange(0.72f, 1.06f) + (power - 1.0f) * 0.25f;
	if (d2Want < 0.52f) d2Want = 0.52f;
	if (d2Want > 1.16f) d2Want = 1.16f;

	const float d1Start = randRange(0.62f, 0.90f);	// 第一跳（自己半场）深度
	// 发球弧顶：比出球点高约 11cm（保留一点弧线，但比之前低一点给速度让路）
	const float apexWant = from.y + 0.11f;
	// 第一段目标前进速度（m/s）：原解算没有速度偏好，会挑到很慢的高弧线解；
	// 这里明确偏向更快的发球（道具力量加成也会同步提高目标速度）。
	const float speedWant = 3.4f * power;
	glm::vec3 bestV(0.0f, 2.0f, dirZ * 3.0f);
	bool found = false;
	float bestScore = 1e9f;

	// 站位偏到台外时，第一跳需要更靠近球网才能既回自己台又落对方台；
	// 依次把第一跳深度往网前挪一点，再搜索合适的第一段飞行时间 t1。
	// 所有候选解一起评分（不再找到第一个就停），以便在落点合理的前提下挑一个弧线更高的。
	for (int attempt = 0; attempt < 4; attempt++) {
		float d1 = d1Start - attempt * 0.12f;
		if (d1 < 0.42f) break;
		float z1 = -dirZ * d1;						// 第一跳世界 z（发球方自己半场）
		float L1 = fabsf(z1 - from.z);				// 到第一跳的纵向距离
		if (L1 < 0.15f) continue;

		for (float t1 = 0.18f; t1 <= 0.95f + 1e-4f; t1 += 0.01f) {
			float dy = yT - from.y;
			float vy0 = dy / t1 + 0.5f * g * t1;			// 保证 t1 后落到第一跳高度
			float vd = 0.5f * g * t1 - dy / t1;				// 落台瞬间向下的速度大小
			if (vd <= 0.15f) continue;
			float u = e * vd;								// 反弹后的向上速度
			float t2 = 2.0f * u / g;						// 第二段飞行时间（回到台面高度）
			float k = 0.99f * t2 / t1;						// 第二段/第一段水平位移比例（反弹后 xz 都 ×0.99）

			// 横向：弹起后水平方向不变，x2 = x1 + k*(x1-x0)。
			// 先求能让两跳都留在台内的 x1 合法区间，再挑最接近目标区的点。
			float lo = (k * from.x - xLimit) / (1.0f + k);
			float hi = (k * from.x + xLimit) / (1.0f + k);
			if (lo < -xLimit) lo = -xLimit;
			if (hi > xLimit) hi = xLimit;
			if (lo > hi) continue;
			float x1Want = (xWant + k * from.x) / (1.0f + k);
			float x1 = x1Want;
			if (x1 < lo) x1 = lo;
			if (x1 > hi) x1 = hi;
			float x2 = x1 + k * (x1 - from.x);
			if (fabsf(x2) > xLimit) continue;

			// 纵向：计算第二跳深度 d2 = 反弹后飞行距离 - 第一跳离网距离
			float preSpeedZ = L1 / t1;
			float postDist = 0.99f * preSpeedZ * t2;
			float d2 = postDist - d1;
			if (d2 < 0.42f || d2 > zLimit) continue;

			// 过网高度：反弹后到 z=0（球网）时至少高出网顶一个球半径 + 8cm（同样给分帧积分留余量）
			float tn = d1 / (0.99f * preSpeedZ);
			float yn = yT + u * tn - 0.5f * g * tn * tn;
			if (yn < netY + BALL_RADIUS + 0.01f) continue;

			// 评分：第二跳落点最重要，其次横向落点；兼顾一点弧顶高度，并偏好更快的出球速度
			float apexY = from.y + ((vy0 > 0.0f) ? (vy0 * vy0) / (2.0f * g) : 0.0f);
			float score = fabsf(d2 - d2Want) * 2.0f + fabsf(x2 - xWant)
				+ fabsf(apexY - apexWant) * 1.0f
				+ fabsf(preSpeedZ - speedWant) * 0.8f;
			if (score < bestScore) {
				bestScore = score;
				float vx = (x1 - from.x) / t1;
				float vz = dirZ * preSpeedZ;
				bestV = glm::vec3(vx, vy0, vz);
				found = true;
			}
		}
	}

	// 极端站位下没搜到完美解：给一个保守的高弧线中路发球兜底，仍然先在己方落台
	if (!found) {
		float d1 = 0.55f;
		float z1 = -dirZ * d1;
		float t1 = 0.55f;
		float dy = yT - from.y;
		float vy0 = dy / t1 + 0.5f * g * t1;
		float vz = (z1 - from.z) / t1;
		bestV = glm::vec3((0.0f - from.x) / (t1 * 1.7f), vy0, vz);
	}
	return bestV;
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
			&& fabsf(np.x) <= hx + BALL_RADIUS && fabsf(np.z) <= hz + BALL_RADIUS) {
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