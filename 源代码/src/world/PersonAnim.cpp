// ===========================================================================
// world/PersonAnim.cpp —— 橙白机甲角色姿势与动画：
//   挥拍（4 关键姿态 + 4 段时间轴）、直拍握法拍面朝向、站姿、待机、走路摆臂
//   动作编排来自模型展示厅的 MascotPose（展示动作 / 行走动作）。
//
// 与展示厅的差异（为了嵌进游戏）：
//   1) 展示厅直接改 root.rotation.y 做转腰；游戏里 root.rotation.y 是对局朝向
//      （玩家 0° / AI 180° / 球馆任意朝向），所以转腰与身体倾斜统一写到 rig.body
//      转轴上，root 只保留位置与朝向；
//   2) 对局走位时保留 updateWalk 的腿部步态，不被站姿覆盖；站定 / 挥拍时才盖成
//      关键帧站架；
//   3) 拍面世界朝向按 root 朝向旋转，AI 在对面（180°）时动作左右镜像一致。
// ===========================================================================
#include "Angel.h"
#include "Person.h"
#include "../core/SceneGraph.h"
#include "../core/Renderer.h"
#include "TriMesh.h"
#include "../core/Meshes.h"
#include <cstdio>
#include <cmath>

// 四段时间轴
static const float T_WINDUP     = 0.25f;	// 0~25%  预备 → 引拍
static const float T_IMPACT_END = 0.55f;	// 47~55% 击球瞬间
static const float T_RETURN     = 0.75f;	// 55~75% 随挥，75~100% 还原

// ---------------------------------------------------------------------------
// 一个关键帧的完整姿势（字段同模型展示厅 StrokeKey）
// ---------------------------------------------------------------------------
struct StrokeKey {
	float bodyYaw;		// 转腰：负 = 向右蓄力，正 = 向左送拍
	float leanFwd;		// 前倾（正 = 往前压）
	float leanSide;		// 侧倾（正 = 往自己右边压）
	float drop;			// 重心下沉（米）
	float shoulder, shoulderY, shoulderZ, elbow, wrist;
	float paddlePitch, paddleYaw, paddleRoll;
	float lShX, lShY, lShZ, lElX, lWrX;
	float weightR;		// 重心：-1 = 左脚，+1 = 右脚
	float crouchL, crouchR;
	float heelR, heelL;
};

// 预备姿势（待机 / 挥拍起点 / 终点共用）
static const StrokeKey READY_KEY = {
	-6.0f, 8.0f, 0.0f, 0.040f,
	18.0f, -4.0f, 26.0f, 62.0f, -2.0f,
	-14.0f, -8.0f, 200.0f,
	10.0f, 6.0f, -15.0f, 32.0f, -6.0f,
	0.0f, 0.0f, 0.0f, 0.0f, 0.0f
};

// 每个动作 4 个关键姿态：{ 预备, 引拍, 击球, 随挥 }
static const StrokeKey SWING_POSES[3][4] = {
	{ // 0 放高球 / 托球：低位引拍 + 轻微下蹲 → 由下向上托送 → 随挥举到头部前上方
		READY_KEY,
		{
			-16.0f, 15.0f, 3.0f, 0.160f,
			-14.0f, -4.0f, 28.0f, 84.0f, -2.0f,
			93.4f, 5.5f, 174.2f,
			28.0f, 2.0f, -22.0f, 42.0f, -6.0f,
			0.88f, 15.0f, 21.0f, 0.0f, 0.0f
		},
		{
			0.0f, 7.0f, 0.0f, 0.122f,
			44.0f, 4.0f, 12.0f, 58.0f, 2.0f,
			59.8f, 2.5f, 181.5f,
			8.0f, -4.0f, -20.0f, 64.0f, -10.0f,
			-0.20f, 13.0f, 9.0f, 10.0f, 0.0f
		},
		{
			12.0f, 1.0f, -1.0f, 0.085f,
			106.0f, 12.0f, 4.0f, 28.0f, 4.0f,
			139.4f, 5.6f, 173.5f,
			-12.0f, 8.0f, -36.0f, 40.0f, 0.0f,
			-0.62f, 10.0f, 3.0f, 22.0f, 0.0f
		}
	},
	{ // 1 扣杀：抬肘过头引拍 → 从头顶前下方爆发下压 → 随挥收腹前
		{ -6.0f, 8.0f, 0.0f, 0.040f, 18.0f, -4.0f, 26.0f, 62.0f, -2.0f, 346.0f, -8.0f, 200.0f, 10.0f, 6.0f, -15.0f, 32.0f, -6.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f },
		{
			-26.0f, -4.0f, 3.0f, 0.020f,
			118.0f, -28.0f, 12.0f, 78.0f, -12.0f,
			369.0f, -8.0f, 276.0f,
			56.0f, 4.0f, -16.0f, 36.0f, 4.0f,
			0.95f, -6.0f, 8.0f, 2.0f, 0.0f
		},
		{
			2.0f, 15.0f, 0.0f, 0.070f,
			90.0f, -14.0f, 22.0f, 10.0f, 12.0f,
			330.0f, -6.0f, 185.0f,
			10.0f, -2.0f, -22.0f, 66.0f, -10.0f,
			-0.50f, 10.0f, -4.0f, 14.0f, 0.0f
		},
		{
			22.0f, 17.0f, -2.0f, 0.060f,
			16.0f, 58.0f, 12.0f, 70.0f, 4.0f,
			345.0f, -10.0f, 190.0f,
			-16.0f, 8.0f, -40.0f, 44.0f, 0.0f,
			-0.98f, 12.0f, -6.0f, 30.0f, 0.0f
		}
	},
	{ // 2 普通攻球：小幅引拍 → 小臂快速向前上方收 → 随挥收在肩额附近
		READY_KEY,
		{
			-16.0f, 6.0f, 2.0f, 0.050f,
			10.0f, -4.0f, 30.0f, 80.0f, 1.0f,
			-21.5f, -41.9f, 182.0f,
			32.0f, 2.0f, -20.0f, 40.0f, -4.0f,
			0.70f, -4.0f, 10.0f, 3.0f, 0.0f
		},
		{
			0.0f, 11.0f, -1.0f, 0.056f,
			34.0f, 4.0f, 12.0f, 44.0f, -7.0f,
			49.7f, -75.1f, 230.3f,
			8.0f, -4.0f, -22.0f, 64.0f, -10.0f,
			-0.30f, 6.0f, -2.0f, 12.0f, 0.0f
		},
		{
			16.0f, 8.0f, -2.0f, 0.046f,
			72.0f, 26.0f, 8.0f, 70.0f, -3.0f,
			55.2f, -72.9f, 237.4f,
			-14.0f, 8.0f, -40.0f, 42.0f, 0.0f,
			-0.55f, 8.0f, -4.0f, 26.0f, 0.0f
		}
	}
};

// 调试预览（SelfCheck --pose）：取各动作的 预备 / 引拍 / 击球 三组手臂角
static ArmPose armOf(const StrokeKey& k)
{
	ArmPose p;
	p.shoulder = k.shoulder; p.shoulderY = k.shoulderY; p.shoulderZ = k.shoulderZ;
	p.elbow = k.elbow; p.wrist = k.wrist;
	p.paddlePitch = k.paddlePitch; p.paddleYaw = k.paddleYaw; p.paddleRoll = k.paddleRoll;
	p.bodyYaw = k.bodyYaw;
	return p;
}
static ArmPose makeSwingKey(int type, int idx)
{
	const StrokeKey& k = SWING_POSES[type][idx];
	return armOf(k);
}
const ArmPose SWING_KEYS[3][3] = {
	{ makeSwingKey(0, 0), makeSwingKey(0, 1), makeSwingKey(0, 2) },
	{ makeSwingKey(1, 0), makeSwingKey(1, 1), makeSwingKey(1, 2) },
	{ makeSwingKey(2, 0), makeSwingKey(2, 1), makeSwingKey(2, 2) }
};

// 两帧之间逐字段插值
static StrokeKey lerpKey(const StrokeKey& a, const StrokeKey& b, float u)
{
	StrokeKey r;
	r.bodyYaw = a.bodyYaw + (b.bodyYaw - a.bodyYaw) * u;
	r.leanFwd = a.leanFwd + (b.leanFwd - a.leanFwd) * u;
	r.leanSide = a.leanSide + (b.leanSide - a.leanSide) * u;
	r.drop = a.drop + (b.drop - a.drop) * u;
	r.shoulder = a.shoulder + (b.shoulder - a.shoulder) * u;
	r.shoulderY = a.shoulderY + (b.shoulderY - a.shoulderY) * u;
	r.shoulderZ = a.shoulderZ + (b.shoulderZ - a.shoulderZ) * u;
	r.elbow = a.elbow + (b.elbow - a.elbow) * u;
	r.wrist = a.wrist + (b.wrist - a.wrist) * u;
	r.paddlePitch = a.paddlePitch + (b.paddlePitch - a.paddlePitch) * u;
	r.paddleYaw = a.paddleYaw + (b.paddleYaw - a.paddleYaw) * u;
	r.paddleRoll = a.paddleRoll + (b.paddleRoll - a.paddleRoll) * u;
	r.lShX = a.lShX + (b.lShX - a.lShX) * u;
	r.lShY = a.lShY + (b.lShY - a.lShY) * u;
	r.lShZ = a.lShZ + (b.lShZ - a.lShZ) * u;
	r.lElX = a.lElX + (b.lElX - a.lElX) * u;
	r.lWrX = a.lWrX + (b.lWrX - a.lWrX) * u;
	r.weightR = a.weightR + (b.weightR - a.weightR) * u;
	r.crouchL = a.crouchL + (b.crouchL - a.crouchL) * u;
	r.crouchR = a.crouchR + (b.crouchR - a.crouchR) * u;
	r.heelR = a.heelR + (b.heelR - a.heelR) * u;
	r.heelL = a.heelL + (b.heelL - a.heelL) * u;
	return r;
}

static float smoothStep(float u)
{
	if (u < 0.0f) u = 0.0f;
	if (u > 1.0f) u = 1.0f;
	return u * u * (3.0f - 2.0f * u);
}

// 取某一拍、进度 t（0~1）处的完整姿势：按四段时间轴在 4 个关键姿态间插值
static StrokeKey swingKeyAt(int type, float t)
{
	if (type < 0 || type > 2) type = 2;
	if (!(t > 0.0f)) return SWING_POSES[type][0];
	if (t >= 1.0f) return SWING_POSES[type][0];

	const StrokeKey& ready  = SWING_POSES[type][0];
	const StrokeKey& windup = SWING_POSES[type][1];
	const StrokeKey& impact = SWING_POSES[type][2];
	const StrokeKey& follow = SWING_POSES[type][3];

	if (t < 0.06f) return ready;
	if (t < T_WINDUP) {
		float u = (t - 0.06f) / (T_WINDUP - 0.06f);
		float su = smoothStep(u);
		if (type == 1) {
			// 扣杀抬臂：球拍朝向提前转到位，避免拍到一半时拍面斜压在前臂上穿模
			StrokeKey k = lerpKey(ready, windup, su);
			float uo = smoothStep(fminf(1.0f, u / 0.55f));
			k.paddlePitch = ready.paddlePitch + (windup.paddlePitch - ready.paddlePitch) * uo;
			k.paddleYaw   = ready.paddleYaw   + (windup.paddleYaw   - ready.paddleYaw)   * uo;
			k.paddleRoll  = ready.paddleRoll  + (windup.paddleRoll  - ready.paddleRoll)  * uo;
			return k;
		}
		return lerpKey(ready, windup, su);
	}
	if (t < SWING_IMPACT_T) {
		float u = (t - T_WINDUP) / (SWING_IMPACT_T - T_WINDUP);
		float accelPow = (type == 0) ? 1.35f : ((type == 1) ? 2.0f : 1.8f);
		return lerpKey(windup, impact, powf(u, accelPow));
	}
	if (t < T_IMPACT_END) {
		float u = (t - SWING_IMPACT_T) / (T_IMPACT_END - SWING_IMPACT_T);
		return lerpKey(impact, follow, 0.10f * smoothStep(u));
	}
	float tRet = (type == 1) ? 0.64f : T_RETURN;
	if (t < tRet) {
		float u = (t - T_IMPACT_END) / (tRet - T_IMPACT_END);
		float e = 1.0f - (1.0f - u) * (1.0f - u);
		StrokeKey a = lerpKey(impact, follow, 0.10f);
		return lerpKey(a, follow, e);
	}
	float u = (t - tRet) / (1.0f - tRet);
	return lerpKey(follow, ready, smoothStep(u));
}

// ---------------------------------------------------------------------------
// 拍面世界朝向：把「相对角色正面」的目标朝向换成世界矩阵，再反解到手腕局部
// ---------------------------------------------------------------------------
static glm::mat3 rotEulerZYX(float xDeg, float yDeg, float zDeg)
{
	float rx = glm::radians(xDeg), ry = glm::radians(yDeg), rz = glm::radians(zDeg);
	float cx = cosf(rx), sx = sinf(rx);
	float cy = cosf(ry), sy = sinf(ry);
	float cz = cosf(rz), sz = sinf(rz);
	return glm::mat3(
		glm::vec3(cy * cz, cy * sz, -sy),
		glm::vec3(sx * sy * cz - cx * sz, sx * sy * sz + cx * cz, sx * cy),
		glm::vec3(cx * sy * cz + sx * sz, cx * sy * sz - sx * cz, cx * cy)
	);
}

static void setPaddleWorldOrientation(PersonRig& rig, float pitchDeg, float yawDeg, float rollDeg)
{
	if (rig.paddle == NULL || rig.paddle->parent == NULL) return;
	glm::mat3 localTarget = rotEulerZYX(-pitchDeg, yawDeg, rollDeg);
	float faceYaw = (rig.root != NULL) ? rig.root->rotation.y : 0.0f;
	glm::mat3 face(glm::rotate(glm::mat4(1.0f), glm::radians(faceYaw), glm::vec3(0.0f, 1.0f, 0.0f)));
	glm::mat3 target = face * localTarget;

	glm::mat4 pw = worldMatrix(rig.paddle->parent);
	glm::mat3 pr(pw);
	for (int c = 0; c < 3; c++) {
		float len = glm::length(pr[c]);
		if (len > 1e-6f) pr[c] /= len;
	}
	glm::mat3 localR = glm::transpose(pr) * target;

	float syv = -localR[0][2];
	if (syv > 1.0f) syv = 1.0f;
	if (syv < -1.0f) syv = -1.0f;
	float ey = asinf(syv);
	float ex, ez;
	if (fabsf(cosf(ey)) > 1e-4f) {
		ex = atan2f(localR[1][2], localR[2][2]);
		ez = atan2f(localR[0][1], localR[0][0]);
	}
	else {
		ex = atan2f(-localR[2][1], localR[1][1]);
		ez = 0.0f;
	}
	rig.paddle->rotation = glm::vec3(glm::degrees(ex), glm::degrees(ey), glm::degrees(ez));
}

// 完整手臂姿势：肩三轴 / 肘 / 腕 + 拍面世界朝向
void poseStrokeArm(PersonRig& rig, const ArmPose& p)
{
	if (rig.shoulder != NULL) {
		rig.shoulder->rotation.x = p.shoulder;
		rig.shoulder->rotation.y = p.shoulderY;
		rig.shoulder->rotation.z = p.shoulderZ;
	}
	if (rig.elbow != NULL) rig.elbow->rotation.x = p.elbow;
	if (rig.wrist != NULL) rig.wrist->rotation.x = p.wrist;
	setPaddleWorldOrientation(rig, p.paddlePitch, p.paddleYaw, p.paddleRoll);
}

// ---------------------------------------------------------------------------
// 摆手臂（走路摆臂 / IK / 坐姿用）：直拍握法，拍面垂在手的下方、
// 拍柄尾端朝上露在虎口外；不指定世界朝向时按手臂角度保持直拍姿态
// ---------------------------------------------------------------------------
void poseArm(PersonRig& rig, float shoulderDeg, float elbowDeg, float wristDeg,
	float shoulderZ, float shoulderY)
{
	if (rig.shoulder != NULL) {
		rig.shoulder->rotation.x = shoulderDeg;
		rig.shoulder->rotation.y = shoulderY;
		rig.shoulder->rotation.z = shoulderZ;
	}
	if (rig.elbow != NULL) rig.elbow->rotation.x = elbowDeg;
	if (rig.wrist != NULL) rig.wrist->rotation.x = wristDeg;

	if (rig.paddle != NULL) {
		rig.paddle->rotation.x = shoulderDeg + elbowDeg + wristDeg - 10.0f;
		rig.paddle->rotation.y = 0.0f;
		rig.paddle->rotation.z = 180.0f - shoulderZ;
	}
}

// ---------------------------------------------------------------------------
// 挥拍动画：驱动持拍臂、拍面朝向、转腰；其余（左臂 / 身体 / 双腿 / 头）在 poseBody
// ---------------------------------------------------------------------------
void animateSwing(PersonRig& rig, float& timer, int type, float dt)
{
	if (type < 0 || type > 2) type = 2;

	if (timer > 0.0f) {
		timer -= dt;
		float t = 1.0f - timer / SWING_TIME;
		if (t < 0.0f) t = 0.0f;
		if (t > 1.0f) t = 1.0f;

		StrokeKey k = swingKeyAt(type, t);
		rig.bodyYawDeg = k.bodyYaw;
		if (rig.body != NULL) rig.body->rotation.y = k.bodyYaw;
		poseStrokeArm(rig, armOf(k));
	}
	else {
		// 待机：准备姿势 + 呼吸微动；转体角平滑回到准备角度
		float br = sinf(rig.idlePhase * 2.3f);
		float bob = sinf(rig.idlePhase * 1.7f);
		ArmPose p;
		p.shoulder = READY_KEY.shoulder + 1.1f * br;
		p.shoulderY = READY_KEY.shoulderY;
		p.shoulderZ = READY_KEY.shoulderZ + 0.8f * br;
		p.elbow = READY_KEY.elbow + 2.0f * br;
		p.wrist = READY_KEY.wrist + 1.2f * br;
		p.paddlePitch = READY_KEY.paddlePitch + 2.2f * bob;
		p.paddleYaw = READY_KEY.paddleYaw;
		p.paddleRoll = READY_KEY.paddleRoll + 1.0f * br;
		p.bodyYaw = READY_KEY.bodyYaw;

		float kk = 1.0f - expf(-dt * 9.0f);
		rig.bodyYawDeg += (READY_KEY.bodyYaw - rig.bodyYawDeg) * kk;
		if (rig.body != NULL) rig.body->rotation.y = rig.bodyYawDeg;
		poseStrokeArm(rig, p);
	}
}

ArmPose swingKeyframePose(int type, float t)
{
	return armOf(swingKeyAt(type, t));
}

float swingImpactT(float timer)
{
	float t = 1.0f - timer / SWING_TIME;
	float u = (t - SWING_IMPACT_T) / (1.0f - SWING_IMPACT_T);
	if (u < 0.0f) u = 0.0f;
	if (u > 1.0f) u = 1.0f;
	return u;
}

// ---------------------------------------------------------------------------
// 走路摆腿：按行走相位驱动髋 / 膝 / 踝，横移时改为螃蟹步
// ---------------------------------------------------------------------------
void poseLegs(PersonRig& rig, float amount, float lateral)
{
	float s = sinf(rig.walkPhase);
	float latAbs = fabsf(lateral);
	if (latAbs > 1.0f) latAbs = 1.0f;
	float fw = 1.0f - latAbs;
	float swing = 32.0f * amount * fw;

	float dir = (lateral >= 0.0f) ? 1.0f : -1.0f;
	float side = 28.0f * amount * latAbs;
	float stepR = side * fmaxf(0.0f, s);
	float stepL = side * fmaxf(0.0f, -s);

	if (rig.thighL != NULL) {
		rig.thighL->rotation.x = swing * s;
		rig.thighL->rotation.y = 0.0f;
		rig.thighL->rotation.z = dir * stepL;
	}
	if (rig.thighR != NULL) {
		rig.thighR->rotation.x = -swing * s;
		rig.thighR->rotation.y = 0.0f;
		rig.thighR->rotation.z = dir * stepR;
	}
	if (rig.shinL != NULL) rig.shinL->rotation.x = -amount * (14.0f + 38.0f * fmaxf(0.0f, -s));
	if (rig.shinR != NULL) rig.shinR->rotation.x = -amount * (14.0f + 38.0f * fmaxf(0.0f, s));
	if (rig.footL != NULL) {
		rig.footL->rotation.x = -amount * 12.0f * fmaxf(0.0f, s);
		rig.footL->rotation.z = -dir * stepL * 0.7f;
	}
	if (rig.footR != NULL) {
		rig.footR->rotation.x = -amount * 12.0f * fmaxf(0.0f, -s);
		rig.footR->rotation.z = -dir * stepR * 0.7f;
	}
}

void updateWalk(PersonRig& rig, float dx, float dz, float maxPerFrame, float dt)
{
	float moved = sqrtf(dx * dx + dz * dz);
	float amount = 0.0f;
	if (maxPerFrame > 1e-5f) amount = moved / maxPerFrame;
	if (amount > 1.0f) amount = 1.0f;

	float lateral = 0.0f;
	float forward = 0.0f;
	float sum = fabsf(dx) + fabsf(dz);
	if (sum > 1e-6f) {
		lateral = dx / sum;
		forward = dz / sum;
	}

	float k = dt * 10.0f;
	if (k > 1.0f) k = 1.0f;
	rig.walkAmount += (amount - rig.walkAmount) * k;
	rig.walkLateral += (lateral - rig.walkLateral) * k;
	rig.walkFwd += (forward - rig.walkFwd) * k;

	rig.walkPhase += moved / 0.85f * 6.2831853f;
	poseLegs(rig, rig.walkAmount, rig.walkLateral);
}

// ---------------------------------------------------------------------------
// 把关键帧的腿、身体、左臂、头写到骨架上
// ---------------------------------------------------------------------------
static void applyRootLean(PersonRig& rig)
{
	SceneNode* b = (rig.body != NULL) ? rig.body : rig.root;
	if (b == NULL) return;
	// body 节点在 root 朝向坐标系里：rotation.y = 转腰，x = 前倾，z = 侧倾
	b->rotation.x = -rig.bodyLeanFwd * 0.01745329f;
	b->rotation.y = rig.bodyYawDeg * 0.01745329f;
	b->rotation.z = -rig.bodyLeanSide * 0.01745329f;
}

static void applyLeftArm(PersonRig& rig)
{
	if (rig.lShoulder != NULL) {
		rig.lShoulder->rotation.x = rig.lShX;
		rig.lShoulder->rotation.y = rig.lShY;
		rig.lShoulder->rotation.z = rig.lShZ;
	}
	if (rig.lElbow != NULL) rig.lElbow->rotation.x = rig.lElX;
	if (rig.lWrist != NULL) rig.lWrist->rotation.x = rig.lWrX;
}

static void applyStance(PersonRig& rig, const StrokeKey& k)
{
	// 左腿在前、右腿在后的小侧身站架
	float thighL = 24.0f, thighR = 5.0f;
	float shinL = -40.0f, shinR = -28.0f;

	float wR = k.weightR;
	if (wR > 0.0f) {
		thighR += 9.0f * wR;  shinR -= 12.0f * wR;
		thighL -= 6.0f * wR;  shinL += 10.0f * wR;
	}
	else {
		float w = -wR;
		thighL += 8.0f * w;   shinL -= 10.0f * w;
		thighR -= 4.0f * w;   shinR += 7.0f * w;
	}
	thighL += k.crouchL;  shinL -= k.crouchL * 1.6f;
	thighR += k.crouchR;  shinR -= k.crouchR * 1.6f;

	float footL = k.leanFwd - thighL - shinL - k.heelL;
	float footR = k.leanFwd - thighR - shinR - k.heelR;

	// 转体时脚尖只跟着转一部分（髋转、脚掌钉在原地拧）
	float ty = rig.bodyYawDeg;
	float legYawL = -ty * 0.30f;
	float legYawR = -ty * 0.50f;

	if (rig.thighL != NULL) {
		rig.thighL->rotation.x = thighL;
		rig.thighL->rotation.y = legYawL;
		rig.thighL->rotation.z = -5.0f;
	}
	if (rig.thighR != NULL) {
		rig.thighR->rotation.x = thighR;
		rig.thighR->rotation.y = legYawR;
		rig.thighR->rotation.z = 5.0f;
	}
	if (rig.shinL != NULL) rig.shinL->rotation.x = shinL;
	if (rig.shinR != NULL) rig.shinR->rotation.x = shinR;
	if (rig.footL != NULL) { rig.footL->rotation.x = footL; rig.footL->rotation.z = 0.0f; }
	if (rig.footR != NULL) { rig.footR->rotation.x = footR; rig.footR->rotation.z = 0.0f; }
}

static void applyHead(PersonRig& rig, float leanFwd, float sway)
{
	if (rig.head == NULL) return;
	// 身体前倾时抬头看前方；转腰时头反向转一半多，目光留在正前方
	rig.head->rotation.x = leanFwd * 0.75f;
	rig.head->rotation.y = -rig.bodyYawDeg * 0.58f + sway * 2.2f;
	rig.head->rotation.z = 0.0f;
}

static float uposeApproach(float cur, float target, float k)
{
	return cur + (target - cur) * k;
}

// ---------------------------------------------------------------------------
// 身体律动 + 左臂编排：
//   playMode=false —— 球馆日常走路：左右手与同侧腿反相自然摆，身体直立
//   swingType>=0   —— 挥拍中：直接按关键帧写全身（重心 / 站架 / 左臂 / 头）
//   playMode=true  —— 对局待机 / 走位：准备站架 + 呼吸微摆；走位时腿交给 updateWalk
// ---------------------------------------------------------------------------
float poseBody(PersonRig& rig, int swingType, float swingT, float dt, bool playMode)
{
	if (dt < 0.0f) dt = 0.0f;
	if (dt > 0.05f) dt = 0.05f;
	rig.idlePhase += dt;

	float wa = rig.walkAmount;
	if (wa < 0.0f) wa = 0.0f;
	float lat = rig.walkLateral;
	float fwd = rig.walkFwd;
	float fw = 1.0f - fabsf(lat);
	if (fw < 0.0f) fw = 0.0f;

	// =====================================================================
	// 一、日常走路（球馆 / 非对局）：两臂自然摆 + 身体轻微前倾 / 侧倾
	// =====================================================================
	if (!playMode) {
		float tShX = 2.0f, tShZ = -4.0f, tElX = 14.0f;
		float rSh = 8.0f, rEl = 20.0f, rZ = 0.0f;
		float tFwd = 0.0f, tSide = 0.0f, tDrop = 0.0f;

		if (wa > 0.003f) {
			float fw2 = 1.0f - fabsf(lat) * 0.85f;
			if (fw2 < 0.0f) fw2 = 0.0f;
			float s = sinf(rig.walkPhase);
			tShX += 34.0f * wa * fw2 * (-s);
			tShZ += -4.0f * wa * lat;
			tElX += 26.0f * wa * fw2 * fmaxf(0.0f, -s) + 8.0f * wa;
			rSh += 30.0f * wa * fw2 * s;
			rEl += 18.0f * wa * fw2 * fmaxf(0.0f, s) + 6.0f * wa;
			rZ = 4.0f * wa * lat;
			tFwd += 3.5f * wa * fwd;
			tSide += 6.0f * wa * lat;
			tDrop += 0.028f * wa * (0.5f - 0.5f * cosf(2.0f * rig.walkPhase));
		}
		else {
			float br = sinf(rig.idlePhase * 2.4f);
			tDrop += 0.005f * (0.5f + 0.5f * br);
			tShX += 1.5f * br;
			tElX += 2.0f * br;
			rSh += 1.0f * br;
			rEl += 1.5f * br;
		}

		float k = 1.0f - expf(-dt * 16.0f);
		float kd = 1.0f - expf(-dt * 22.0f);
		rig.bodyLeanFwd = uposeApproach(rig.bodyLeanFwd, tFwd, k);
		rig.bodyLeanSide = uposeApproach(rig.bodyLeanSide, tSide, k);
		rig.bodyDrop = uposeApproach(rig.bodyDrop, tDrop, kd);
		rig.lShX = uposeApproach(rig.lShX, tShX, k);
		rig.lShY = uposeApproach(rig.lShY, 0.0f, k);
		rig.lShZ = uposeApproach(rig.lShZ, tShZ, k);
		rig.lElX = uposeApproach(rig.lElX, tElX, k);
		rig.lWrX = uposeApproach(rig.lWrX, 0.0f, k);
		rig.bodyYawDeg = uposeApproach(rig.bodyYawDeg, 0.0f, k);

		applyRootLean(rig);
		applyLeftArm(rig);
		if (rig.head != NULL) {
			rig.head->rotation.x = uposeApproach(rig.head->rotation.x, 0.0f, k);
			rig.head->rotation.y = uposeApproach(rig.head->rotation.y, 0.0f, k);
			rig.head->rotation.z = 0.0f;
		}
		if (rig.shoulder != NULL) {
			poseArm(rig, rSh, rEl, WRIST_BASE, rZ);
		}
		return -rig.bodyDrop;
	}

	// =====================================================================
	// 二、挥拍进行中：直接按关键帧写全身（持拍臂由 animateSwing 写）
	// =====================================================================
	if (swingType >= 0) {
		float t = swingT;
		if (t < 0.0f) t = 0.0f;
		if (t > 1.0f) t = 1.0f;
		StrokeKey k = swingKeyAt(swingType, t);
		rig.bodyYawDeg = k.bodyYaw;

		rig.bodyLeanFwd = k.leanFwd;
		rig.bodyLeanSide = k.leanSide;
		rig.bodyDrop = k.drop;
		rig.lShX = k.lShX; rig.lShY = k.lShY; rig.lShZ = k.lShZ;
		rig.lElX = k.lElX; rig.lWrX = k.lWrX;

		applyRootLean(rig);
		applyStance(rig, k);
		applyLeftArm(rig);
		applyHead(rig, k.leanFwd, 0.0f);
		return -rig.bodyDrop;
	}

	// =====================================================================
	// 三、对局待机 + 走位：准备站架 + 呼吸 / 重心微摆
	// =====================================================================
	if (wa > 0.003f) {
		// 走位：腿交给 updateWalk（poseLegs），这里只叠身体倾斜与左臂小幅摆动，
		// 不调用 applyStance，否则会把正在迈步的腿盖回站姿
		float tFwd = 8.0f * wa * fwd;
		float tSide = 10.0f * wa * lat;
		float tDrop = READY_KEY.drop + 0.024f * wa * (0.5f - 0.5f * cosf(2.0f * rig.walkPhase));
		float s = sinf(rig.walkPhase);
		float tShX = READY_KEY.lShX + 8.0f * wa * fw * (-s);
		float tShZ = READY_KEY.lShZ - 4.0f * wa * lat;
		float tElX = READY_KEY.lElX + 6.0f * wa + 8.0f * wa * fabsf(s);

		float k = 1.0f - expf(-dt * 16.0f);
		float kd = 1.0f - expf(-dt * 22.0f);
		rig.bodyLeanFwd = uposeApproach(rig.bodyLeanFwd, tFwd, k);
		rig.bodyLeanSide = uposeApproach(rig.bodyLeanSide, tSide, k);
		rig.bodyDrop = uposeApproach(rig.bodyDrop, tDrop, kd);
		rig.lShX = uposeApproach(rig.lShX, tShX, k);
		rig.lShY = uposeApproach(rig.lShY, READY_KEY.lShY, k);
		rig.lShZ = uposeApproach(rig.lShZ, tShZ, k);
		rig.lElX = uposeApproach(rig.lElX, tElX, k);
		rig.lWrX = uposeApproach(rig.lWrX, READY_KEY.lWrX, k);

		applyRootLean(rig);
		applyLeftArm(rig);
		applyHead(rig, rig.bodyLeanFwd, 0.0f);
		return -rig.bodyDrop;
	}

	// ---- 站定待机 ----
	{
		float ph = rig.idlePhase;
		float sway = sinf(ph * 1.5f);
		float sway2 = sinf(ph * 1.5f + 1.1f);
		float br = sinf(ph * 2.3f);
		float br2 = 0.5f + 0.5f * br;

		StrokeKey k = READY_KEY;
		k.drop += 0.004f * br2;
		k.leanFwd += 0.9f * br2;
		k.leanSide += 1.5f * sway;
		k.weightR = 0.30f * sway;
		if (sway > 0.0f) k.crouchR += 1.2f * sway; else k.crouchL += -1.2f * sway;

		k.lShX += 3.0f * sinf(ph * 2.3f + 0.5f) + 2.0f * sway;
		k.lShY += 3.0f * sinf(ph * 1.1f + 0.3f);
		k.lShZ += 2.4f * sway2;
		k.lElX += 5.5f * sinf(ph * 2.3f + 1.2f);
		k.lWrX += 6.0f * sinf(ph * 1.8f + 0.7f);

		rig.bodyLeanFwd = k.leanFwd;
		rig.bodyLeanSide = k.leanSide;
		rig.bodyDrop = k.drop;
		rig.lShX = k.lShX; rig.lShY = k.lShY; rig.lShZ = k.lShZ;
		rig.lElX = k.lElX; rig.lWrX = k.lWrX;

		applyRootLean(rig);
		applyStance(rig, k);
		applyLeftArm(rig);
		applyHead(rig, k.leanFwd, sway);
		return -rig.bodyDrop;
	}
}