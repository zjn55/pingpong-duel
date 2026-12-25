// ===========================================================================
// game/MatchAI.cpp —— 比赛·AI 对手（难度参数、预判球路、每帧跑位与接球）
//
//   · AI 五档参数表与 aiIdx/aiSpeed/... 取值小工具在 MatchInternal.h（供其他文件共用）
//   · aiPlanAim   往后积分推演球路，找出弹台后最好打的击球点
//   · updateAI    反应延迟 + 预判误差 + 限速跑位 + 到点挥拍（超时自动失误）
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
bool aiPlanAim(glm::vec3& aimOut)
{
	const float tableTop = TABLE_HEIGHT + BALL_RADIUS;
	const float hx = TABLE_WIDTH * 0.5f;
	const float hz = TABLE_LENGTH * 0.5f;
	const float step = 1.0f / 120.0f;
	const float g = GRAVITY * ((ball.gMul > 0.01f) ? ball.gMul : 1.0f);

	glm::vec3 p = ball.pos;
	glm::vec3 v = ball.vel;

	bool bounced = ball.bouncedOn[1];		// 已经在我这半场弹过了吗
	float bounceT = 0.0f;					// 弹台发生在第几秒
	float t = 0.0f;
	float bestScore = 1e9f;
	glm::vec3 best(0.0f);
	bool found = false;

	for (int i = 0; i < 480; ++i) {			// 480 * (1/120) = 4 秒
		v.y -= g * step;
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
void updateAI(float dt)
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

		// AI 和玩家共用同一套连续时机力度：时机越准力度越大（1.10~0.90），不再先分档再算力度。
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
