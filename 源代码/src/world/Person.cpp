// ===========================================================================
// world/Person.cpp —— 角色：对外常量、拍面世界坐标、手臂 IK、换脸 / 换色、坐姿
//   （建模见 PersonBuild.cpp，姿势动画见 PersonAnim.cpp；对外接口仍全在 Person.h）
// ===========================================================================
#include "Angel.h"
#include "Person.h"
#include "../core/SceneGraph.h"
#include "../core/Renderer.h"
#include "TriMesh.h"
#include "../core/Meshes.h"
#include <cstdio>
#include <cmath>

const float SWING_TIME = 0.45f;		// 一次挥拍动作的总时长（秒；判定窗就开在这段里）
// 挥拍三段的时间比例：引拍到 42% 正好是「击球瞬间」（与 Match.cpp 的 CONTACT_T 对齐，
// 这样球离开球拍的那一帧，手也正好在击球姿势上），62% 甩到随挥最大幅度，之后收回来
const float SWING_IMPACT_T = 0.42f;
const float SWING_FOLLOW_T = 0.62f;
const float PERSON_SCALE = 1.35f;		// 小人整体缩放

// 默认站姿角度（度，绕 X 轴）
const float SHOULDER_BASE = 10.0f;		// 上臂稍微往前
const float ELBOW_BASE = 60.0f;			// 肘弯着，小臂往前伸
const float WRIST_BASE = 0.0f;			// 手腕不额外转

glm::vec3 paddleWorldPos(PersonRig& rig)
{
	glm::mat4 m = worldMatrix(rig.paddle);
	return glm::vec3(m[3][0], m[3][1], m[3][2]);
}

// ---------------------------------------------------------------------------
// 拍面（胶皮中心）的世界坐标：球拍节点再往下偏 0.07（拍柄在手上，拍面在下面）
// 参数：rig —— PersonRig&
// 返回值：glm::vec3，胶皮中心的世界坐标
// ---------------------------------------------------------------------------
glm::vec3 paddleFaceWorldPos(PersonRig& rig)
{
	if (rig.paddle == NULL) return glm::vec3(0.0f);
	glm::mat4 m = worldMatrix(rig.paddle);
	glm::vec4 p = m * glm::vec4(0.0f, -0.07f, 0.0f, 1.0f);
	return glm::vec3(p.x, p.y, p.z);
}

// 关节角限位：解 IK 时把角度夹在人能做到的范围里，免得手臂反折成麻花
static float clampJoint(float v, float lo, float hi)
{
	if (v < lo) return lo;
	if (v > hi) return hi;
	return v;
}

// 把一组角度摆到骨架上，然后读出拍面中心（IK 迭代内部用）
static glm::vec3 bladePosWith(PersonRig& rig, const ArmPose& a)
{
	poseArm(rig, a.shoulder, a.elbow, a.wrist, a.shoulderZ);
	return paddleFaceWorldPos(rig);
}

// ---------------------------------------------------------------------------
// 手臂 IK：调 4 个关节角，让拍面中心尽量落到 target 上
// 参数：
//   rig    —— PersonRig&，会真的被摆来摆去（最后停在解上）
//   target —— const glm::vec3&，目标世界坐标（一般取「接触点再往身后让一点」）
//   pose   —— ArmPose&，初值给关键帧角度；函数返回时是解
//   iters  —— int，最多迭代几次
// 返回值：float，最终拍面到目标的距离（米），<= 0.02 基本就是贴住了
// 说明：4 个自由度（肩抬头 / 肩侧摆 / 肘 / 腕）对 3 维目标本来就够用，
//       用有限差分算梯度做下降，不走解析解，代码短而且各种姿势都能用。
// ---------------------------------------------------------------------------
float solvePaddleIK(PersonRig& rig, const glm::vec3& target, ArmPose& pose, int iters)
{
	const float h = 2.0f;			// 有限差分步长（度）

	for (int it = 0; it < iters; it++) {
		glm::vec3 p0 = bladePosWith(rig, pose);
		glm::vec3 err = target - p0;
		float e = glm::length(err);
		if (e < 0.006f) break;

		// 四个方向各探一步，算出「往哪边转能把拍面推近目标」
		float g[4];
		float gmax = 1e-6f;
		for (int k = 0; k < 4; k++) {
			ArmPose a = pose;
			if (k == 0) a.shoulder += h;
			else if (k == 1) a.shoulderZ += h;
			else if (k == 2) a.elbow += h;
			else a.wrist += h;

			glm::vec3 p1 = bladePosWith(rig, a);
			g[k] = glm::dot(err, (p1 - p0) * (1.0f / h));
			if (fabsf(g[k]) > gmax) gmax = fabsf(g[k]);
		}

		// 步长随误差自适应：远了大步走，近了一点点挪
		float stepMax = (e > 0.25f) ? 14.0f : ((e > 0.08f) ? 7.0f : 2.5f);

		for (int k = 0; k < 4; k++) {
			float s = stepMax * (g[k] / gmax);
			if (k == 0) pose.shoulder += s;
			else if (k == 1) pose.shoulderZ += s;
			else if (k == 2) pose.elbow += s;
			else pose.wrist += s;
		}

		// 关节限位（度）
		pose.shoulder = clampJoint(pose.shoulder, -25.0f, 200.0f);
		pose.shoulderZ = clampJoint(pose.shoulderZ, -110.0f, 110.0f);
		pose.elbow = clampJoint(pose.elbow, -15.0f, 150.0f);
		pose.wrist = clampJoint(pose.wrist, -70.0f, 95.0f);
	}

	// 最后把解摆上去，返回残差
	poseArm(rig, pose.shoulder, pose.elbow, pose.wrist, pose.shoulderZ);
	return glm::length(target - paddleFaceWorldPos(rig));
}

// ---------------------------------------------------------------------------
// 换脸
// 参数：
//   rig —— PersonRig&，要换脸的小人（脸节点为 NULL 时直接返回，菜单没开局也安全）
//   idx —— int，头像编号 0~7，越界按取模处理
// 说明：8 张头像的 GL 贴图各加载一次就缓存住，反复切不会每次都往显存里塞一张新的。
// ---------------------------------------------------------------------------
void setFaceAvatar(PersonRig& rig, int idx)
{
	if (rig.face == NULL || rig.face->gpu == NULL) return;

	static GLuint cache[8] = { 0, 0, 0, 0, 0, 0, 0, 0 };
	static bool  tried[8] = { false, false, false, false, false, false, false, false };

	int i = idx % 8;
	if (i < 0) i += 8;

	if (!tried[i]) {
		char path[64];
		std::sprintf(path, "assets/avatars/av%d.png", i);
		cache[i] = loadTexture(path);
		tried[i] = true;
	}
	rig.face->gpu->texture = cache[i];
}

// ---------------------------------------------------------------------------
// AI 难度头像
// 参数：
//   rig   —— PersonRig&，要换脸的小人
//   level —— int，AI 难度 0..4（入门 / 简单 / 普通 / 困难 / 大师），越界自动钳到范围内
// 说明：5 张难度文字头像（assets/avatars/ai0..4.png）第一次用到时加载并缓存。
// ---------------------------------------------------------------------------
void setFaceAiLevel(PersonRig& rig, int level)
{
	if (rig.face == NULL || rig.face->gpu == NULL) return;

	static GLuint cache[5] = { 0, 0, 0, 0, 0 };
	static bool  tried[5] = { false, false, false, false, false };

	int i = level;
	if (i < 0) i = 0;
	if (i > 4) i = 4;

	if (!tried[i]) {
		char path[64];
		std::sprintf(path, "assets/avatars/ai%d.png", i);
		cache[i] = loadTexture(path);
		tried[i] = true;
	}
	rig.face->gpu->texture = cache[i];
}

// ---------------------------------------------------------------------------
// 换身体颜色
// 参数：
//   rig       —— PersonRig&，要换色的小人（buildPerson 时登记好的 bodyParts 才有效）
//   bodyColor —— const glm::vec3&，身体主色（RGB 0~1）
// 说明：每个登记过的部件按 shade 系数压暗后写 baseColor；没登记过的部件（球拍等）保持原样。
// ---------------------------------------------------------------------------
void setBodyColor(PersonRig& rig, const glm::vec3& bodyColor)
{
	for (size_t i = 0; i < rig.bodyParts.size(); i++) {
		const PersonBodyPart& bp = rig.bodyParts[i];
		if (bp.node == NULL) continue;
		bp.node->baseColor = bodyColor * bp.shade;
	}
}

// ---------------------------------------------------------------------------
// 坐姿（局间休息）
// 参数：
//   rig —— PersonRig&，要摆的小人
//   t   —— float，0 = 站姿，1 = 坐姿；中间值就是坐下/起身的过渡
// 说明：大腿抬到前平（绕 X 约 82°）、小腿再往回折 88° 垂向地面，
//       持拍臂放下来搭在膝盖上，这样从侧面看就是坐在椅面上、脚快够到地。
//       根节点高度不在这里改（由调用方按 t 把屁股压到椅面高度）。
// ---------------------------------------------------------------------------
void poseSit(PersonRig& rig, float t)
{
	if (t < 0.0f) t = 0.0f;
	if (t > 1.0f) t = 1.0f;

	const float thighDeg = 82.0f;
	const float shinDeg = -88.0f;
	const float footDeg = 6.0f;

	if (rig.thighL != NULL) {
		rig.thighL->rotation.x = thighDeg * t;
		rig.thighL->rotation.z = -4.0f * t;			// 两腿稍微分开一点，别夹在一起
	}
	if (rig.thighR != NULL) {
		rig.thighR->rotation.x = thighDeg * t;
		rig.thighR->rotation.z = 4.0f * t;
	}
	if (rig.shinL != NULL) rig.shinL->rotation.x = shinDeg * t;
	if (rig.shinR != NULL) rig.shinR->rotation.x = shinDeg * t;
	if (rig.footL != NULL) rig.footL->rotation.x = footDeg * t;
	if (rig.footR != NULL) rig.footR->rotation.x = footDeg * t;

	// 持拍臂：手搁在膝盖上（肩往下收、肘弯着），走路时的手臂姿势被它盖掉
	if (rig.shoulder != NULL) {
		poseArm(rig,
			SHOULDER_BASE + (34.0f - SHOULDER_BASE) * t,
			ELBOW_BASE + (58.0f - ELBOW_BASE) * t,
			WRIST_BASE,
			8.0f * t);
	}
	// 左手同样弯着肘搭到腿上（t = 0 时正好接回站姿：肩 16 / 肘 78）
	if (rig.lShoulder != NULL) {
		rig.lShoulder->rotation.x = 16.0f + 18.0f * t;
		rig.lShoulder->rotation.z = -6.0f + 14.0f * t;
	}
	if (rig.lElbow != NULL) rig.lElbow->rotation.x = 78.0f - 20.0f * t;

	rig.walkAmount = 0.0f;
}
