// ===========================================================================
// world/PersonBuild.cpp —— 角色建模：用连续放样曲面造出运动装扮橘猫吉祥物骨架
//   对外见 Person.h：buildPerson()（本文件只负责「搭骨架 + 建网格」，不含动画）
// ===========================================================================
#include "Angel.h"
#include "Person.h"
#include "../core/SceneGraph.h"
#include "../core/Renderer.h"
#include "TriMesh.h"
#include "../core/Meshes.h"
#include <cstdio>
#include <cmath>

// ---------------------------------------------------------------------------
// 造型工具：用「放样截面」生成连续曲面网格，代替球体 / 椭球拼装。
//   secY —— 造一层沿 Y 轴排列的截面（center = 截面中心，halfA/halfB = X/Z 半轴）
//   secZ —— 造一层沿 Z 轴排列的截面（center = 截面中心，halfA/halfB = X/Y 半轴）
//   addLoftY / addLoftZ —— 把一组截面生成为网格节点并挂到 parent 下
// ---------------------------------------------------------------------------
static LoftSection secY(float y, float rx, float rz,
	float cx = 0.0f, float cz = 0.0f, float power = 2.0f)
{
	return LoftSection(glm::vec3(cx, y, cz), rx, rz, power);
}

static LoftSection secZ(float z, float rx, float ry,
	float cx = 0.0f, float cy = 0.0f, float power = 2.0f)
{
	return LoftSection(glm::vec3(cx, cy, z), rx, ry, power);
}

static SceneNode* addLoftY(SceneNode* parent, const std::string& name,
	const std::vector<LoftSection>& sections, int slices,
	const glm::vec3& color, float spec, float shin,
	bool capStart = true, bool capEnd = true)
{
	TriMesh* mesh = new TriMesh();
	mesh->generateLoftY(sections, slices, capStart, capEnd);
	SceneNode* n = addMeshNode(name, parent, glm::vec3(0.0f), glm::vec3(0.0f),
		glm::vec3(1.0f), mesh, "", color, spec, shin, 0);
	n->cullBack = 1;
	return n;
}

static SceneNode* addLoftZ(SceneNode* parent, const std::string& name,
	const std::vector<LoftSection>& sections, int slices,
	const glm::vec3& color, float spec, float shin,
	bool capStart = true, bool capEnd = true)
{
	TriMesh* mesh = new TriMesh();
	mesh->generateLoftZ(sections, slices, capStart, capEnd);
	SceneNode* n = addMeshNode(name, parent, glm::vec3(0.0f), glm::vec3(0.0f),
		glm::vec3(1.0f), mesh, "", color, spec, shin, 0);
	n->cullBack = 1;
	return n;
}

// ---------------------------------------------------------------------------
// 造一个角色（橘猫运动吉祥物版）：用连续放样曲面塑造猫头、猫耳、脸颊、口鼻、
// 胡须、尾巴、球衣、短裤、四肢、肉垫爪子和球鞋，不再是基础球体 / 椭球直接拼装。
// 层级：场景 → 小人 → 肩 → 肘 → 腕 → 球拍   （球拍在第 5 层）
// 注意：所有关节节点的位置（髋 ±0.085,0.36 / 膝 0.18 / 踝 0.18 / 肩 ±0.215,0.76 /
//       肘 -0.14 / 腕 -0.13 / 球拍 (0,-0.03,-0.02) / 拍面中心 (0,-0.07,0)）
//       必须和原版保持一致 —— 球拍判定、IK、挥拍角度全都以这些数值为准。
// 局部坐标以脚底为原点，y 向上
// ---------------------------------------------------------------------------

PersonRig buildPerson(const std::string& name, SceneNode* parent, const glm::vec3& position,
	const glm::vec3& shirtColor, float faceYaw)
{
	// 球衣 / 短裤 / 球袜 / 球鞋的主色，之后会被 setBodyColor 按外观页选择重新刷上去。
	const glm::vec3 kit = shirtColor;
	const glm::vec3 fur(0.93f, 0.58f, 0.24f);			// 橘猫毛色
	const glm::vec3 furShade(0.84f, 0.50f, 0.20f);		// 关节稍暗的毛色
	const glm::vec3 furStripe(0.72f, 0.38f, 0.14f);		// 尾巴上的深橘虎斑
	const glm::vec3 cream(0.98f, 0.92f, 0.80f);			// 奶油色：口鼻、脸颊、爪子、尾巴尖
	const glm::vec3 innerEar(0.95f, 0.66f, 0.66f);		// 粉色耳内
	const glm::vec3 nosePink(0.90f, 0.45f, 0.47f);		// 粉色鼻子
	const glm::vec3 white(0.93f, 0.94f, 0.96f);			// 袖口 / 领口 / 球袜
	const glm::vec3 offWhite(0.84f, 0.86f, 0.90f);		// 鞋中底
	const glm::vec3 shoeDark(0.12f, 0.14f, 0.18f);		// 鞋底纹
	const glm::vec3 rubber(0.85f, 0.20f, 0.20f);		// 红色胶皮
	const glm::vec3 sponge(0.13f, 0.13f, 0.15f);		// 球拍背面海绵
	const glm::vec3 woodHandle(0.55f, 0.36f, 0.20f);	// 拍柄木色

	// 球衣配色明暗系数（相对外观页选择的衣服主色；只有衣服 / 鞋袜配饰会跟着变色）
	const float BODY_MAIN = 1.0f;
	const float BODY_SLEEVE = 0.95f;
	const float BODY_SHORT = 0.58f;
	const float BODY_ACCENT = 0.95f;

	PersonRig rig;
	rig.root = addNode(name, parent, position, glm::vec3(0.0f, faceYaw, 0.0f), glm::vec3(PERSON_SCALE));

	// 登记一个会跟随身体颜色变色的部件
	auto regBody = [&rig](SceneNode* n, float shade) {
		PersonBodyPart bp;
		bp.node = n;
		bp.shade = shade;
		rig.bodyParts.push_back(bp);
	};

	// ---- 双腿：短裤腿 → 大腿 → 膝关节 → 球袜 → 球鞋（全部是放样曲面） ----
	for (int i = 0; i < 2; i++) {
		float sx = (i == 0) ? -0.085f : 0.085f;
		std::string side = (i == 0) ? "左" : "右";

		SceneNode* thigh = addNode(side + "髋", rig.root,
			glm::vec3(sx, 0.36f, 0.0f), glm::vec3(0.0f), glm::vec3(1.0f));

		// 短裤裤腿：裤口略外扩，有布料垂坠感
		regBody(addLoftY(thigh, side + "短裤腿", {
			secY(-0.118f, 0.068f, 0.074f, 0.0f, 0.002f, 2.25f),
			secY(-0.106f, 0.070f, 0.076f, 0.0f, 0.002f, 2.25f),
			secY(-0.062f, 0.065f, 0.071f, 0.0f, 0.002f, 2.2f),
			secY(-0.015f, 0.068f, 0.074f, 0.0f, 0.002f, 2.2f),
			secY(0.035f, 0.073f, 0.079f, 0.0f, 0.001f, 2.2f),
			secY(0.062f, 0.065f, 0.072f, 0.0f, 0.000f, 2.15f)
		}, 18, kit * BODY_SHORT, 0.14f, 22.0f), BODY_SHORT);
		// 裤脚白边（环状包边，不再是椭球）
		addLoftY(thigh, side + "裤脚白边", {
			secY(-0.116f, 0.0685f, 0.0745f, 0.0f, 0.002f, 2.25f),
			secY(-0.112f, 0.0720f, 0.0780f, 0.0f, 0.002f, 2.25f),
			secY(-0.100f, 0.0720f, 0.0780f, 0.0f, 0.002f, 2.25f),
			secY(-0.096f, 0.0685f, 0.0745f, 0.0f, 0.002f, 2.25f)
		}, 18, white, 0.15f, 24.0f);
		// 大腿：从裤口下方露出，肌肉线条向膝盖收细
		addLoftY(thigh, side + "大腿", {
			secY(-0.195f, 0.034f, 0.038f, 0.0f, 0.000f, 2.0f),
			secY(-0.186f, 0.043f, 0.047f, 0.0f, 0.000f, 2.0f),
			secY(-0.168f, 0.050f, 0.054f, 0.0f, 0.002f, 2.0f),
			secY(-0.140f, 0.054f, 0.059f, 0.0f, 0.002f, 2.0f),
			secY(-0.108f, 0.058f, 0.064f, 0.0f, 0.002f, 2.0f),
			secY(-0.085f, 0.060f, 0.066f, 0.0f, 0.001f, 2.0f),
			secY(-0.068f, 0.058f, 0.064f, 0.0f, 0.000f, 2.0f)
		}, 16, fur, 0.32f, 30.0f);

		SceneNode* shin = addNode(side + "膝", thigh,
			glm::vec3(0.0f, -0.18f, 0.0f), glm::vec3(0.0f), glm::vec3(1.0f));
		// 膝 + 小腿：膝盖收窄，小腿肚向后鼓一点
		addLoftY(shin, side + "小腿", {
			secY(-0.118f, 0.043f, 0.047f, 0.0f, 0.002f, 2.0f),
			secY(-0.096f, 0.048f, 0.053f, 0.0f, 0.003f, 2.0f),
			secY(-0.066f, 0.053f, 0.060f, 0.0f, 0.006f, 2.0f),
			secY(-0.040f, 0.052f, 0.058f, 0.0f, 0.005f, 2.0f),
			secY(-0.014f, 0.050f, 0.055f, 0.0f, 0.002f, 2.0f),
			secY(0.008f, 0.047f, 0.051f, 0.0f, 0.000f, 2.0f),
			secY(0.022f, 0.040f, 0.044f, 0.0f, -0.002f, 2.0f)
		}, 16, fur, 0.32f, 30.0f);
		// 白色球袜（包住小腿下段和脚踝）
		addLoftY(shin, side + "球袜", {
			secY(-0.193f, 0.030f, 0.034f, 0.0f, 0.002f, 2.0f),
			secY(-0.180f, 0.034f, 0.038f, 0.0f, 0.002f, 2.0f),
			secY(-0.150f, 0.039f, 0.044f, 0.0f, 0.003f, 2.0f),
			secY(-0.120f, 0.045f, 0.051f, 0.0f, 0.004f, 2.0f),
			secY(-0.100f, 0.049f, 0.055f, 0.0f, 0.004f, 2.0f),
			secY(-0.092f, 0.046f, 0.051f, 0.0f, 0.004f, 2.0f)
		}, 16, white, 0.12f, 18.0f);
		// 球衣同色袜口（一圈有厚度的罗纹包边）
		regBody(addLoftY(shin, side + "袜口", {
			secY(-0.114f, 0.046f, 0.052f, 0.0f, 0.004f, 2.0f),
			secY(-0.110f, 0.051f, 0.057f, 0.0f, 0.004f, 2.0f),
			secY(-0.096f, 0.052f, 0.058f, 0.0f, 0.004f, 2.0f),
			secY(-0.092f, 0.048f, 0.054f, 0.0f, 0.004f, 2.0f)
		}, 16, kit * BODY_ACCENT, 0.15f, 22.0f), BODY_ACCENT);

		SceneNode* foot = addNode(side + "踝", shin,
			glm::vec3(0.0f, -0.18f, 0.0f), glm::vec3(0.0f), glm::vec3(1.0f));
		// 运动鞋：深色外底 + 白色中底 + 鞋面 + 同色后跟 + 鞋舌（沿鞋长方向放样）
		addLoftZ(foot, side + "鞋外底", {
			secZ(-0.160f, 0.014f, 0.0060f, 0.0f, -0.0570f, 2.6f),
			secZ(-0.150f, 0.034f, 0.0075f, 0.0f, -0.0570f, 2.7f),
			secZ(-0.120f, 0.050f, 0.0080f, 0.0f, -0.0565f, 2.8f),
			secZ(-0.072f, 0.054f, 0.0080f, 0.0f, -0.0560f, 2.8f),
			secZ(-0.020f, 0.052f, 0.0080f, 0.0f, -0.0560f, 2.8f),
			secZ(0.030f, 0.048f, 0.0080f, 0.0f, -0.0560f, 2.8f),
			secZ(0.065f, 0.041f, 0.0080f, 0.0f, -0.0560f, 2.7f),
			secZ(0.078f, 0.026f, 0.0070f, 0.0f, -0.0565f, 2.5f),
			secZ(0.083f, 0.012f, 0.0040f, 0.0f, -0.0570f, 2.4f)
		}, 18, shoeDark, 0.15f, 16.0f);
		addLoftZ(foot, side + "鞋中底", {
			secZ(-0.158f, 0.016f, 0.0100f, 0.0f, -0.0430f, 2.6f),
			secZ(-0.148f, 0.038f, 0.0110f, 0.0f, -0.0410f, 2.7f),
			secZ(-0.118f, 0.054f, 0.0130f, 0.0f, -0.0390f, 2.8f),
			secZ(-0.070f, 0.057f, 0.0130f, 0.0f, -0.0380f, 2.8f),
			secZ(-0.020f, 0.055f, 0.0130f, 0.0f, -0.0380f, 2.8f),
			secZ(0.032f, 0.051f, 0.0130f, 0.0f, -0.0380f, 2.8f),
			secZ(0.066f, 0.043f, 0.0120f, 0.0f, -0.0400f, 2.7f),
			secZ(0.079f, 0.028f, 0.0100f, 0.0f, -0.0420f, 2.5f),
			secZ(0.084f, 0.012f, 0.0060f, 0.0f, -0.0440f, 2.4f)
		}, 18, offWhite, 0.20f, 20.0f);
		addLoftZ(foot, side + "鞋面", {
			secZ(-0.154f, 0.012f, 0.0040f, 0.0f, -0.0310f, 2.3f),
			secZ(-0.145f, 0.028f, 0.0080f, 0.0f, -0.0280f, 2.3f),
			secZ(-0.125f, 0.045f, 0.0130f, 0.0f, -0.0240f, 2.3f),
			secZ(-0.095f, 0.053f, 0.0190f, 0.0f, -0.0200f, 2.3f),
			secZ(-0.060f, 0.054f, 0.0240f, 0.0f, -0.0170f, 2.25f),
			secZ(-0.020f, 0.053f, 0.0280f, 0.0f, -0.0150f, 2.25f),
			secZ(0.020f, 0.050f, 0.0300f, 0.0f, -0.0140f, 2.25f),
			secZ(0.050f, 0.046f, 0.0310f, 0.0f, -0.0140f, 2.25f),
			secZ(0.070f, 0.036f, 0.0270f, 0.0f, -0.0170f, 2.2f),
			secZ(0.080f, 0.020f, 0.0180f, 0.0f, -0.0210f, 2.2f)
		}, 18, white, 0.42f, 40.0f);
		regBody(addLoftZ(foot, side + "鞋后跟", {
			secZ(0.024f, 0.048f, 0.0220f, 0.0f, -0.0200f, 2.2f),
			secZ(0.045f, 0.047f, 0.0240f, 0.0f, -0.0180f, 2.2f),
			secZ(0.066f, 0.039f, 0.0220f, 0.0f, -0.0170f, 2.2f),
			secZ(0.079f, 0.025f, 0.0200f, 0.0f, -0.0190f, 2.2f),
			secZ(0.083f, 0.012f, 0.0140f, 0.0f, -0.0210f, 2.2f)
		}, 18, kit * BODY_ACCENT, 0.35f, 32.0f), BODY_ACCENT);
		regBody(addLoftZ(foot, side + "鞋舌", {
			secZ(-0.080f, 0.010f, 0.0040f, 0.0f, 0.0040f, 2.2f),
			secZ(-0.060f, 0.020f, 0.0060f, 0.0f, 0.0060f, 2.2f),
			secZ(-0.030f, 0.022f, 0.0070f, 0.0f, 0.0090f, 2.2f),
			secZ(0.000f, 0.020f, 0.0080f, 0.0f, 0.0100f, 2.2f)
		}, 14, kit * BODY_ACCENT, 0.28f, 26.0f), BODY_ACCENT);

		if (i == 0) { rig.thighL = thigh; rig.shinL = shin; rig.footL = foot; }
		else { rig.thighR = thigh; rig.shinR = shin; rig.footR = foot; }
	}

	// ---- 躯干：放样球衣 + 肩线 + 白色侧条 + 领口 + 穿在腰胯的短裤 ----
	rig.torso = addNode("躯干", rig.root, glm::vec3(0.0f, 0.57f, 0.0f), glm::vec3(0.0f), glm::vec3(1.0f));
	// 球衣：从下摆到肩线逐层变化（收腰、胸廓外扩、肩头下斜），胸口弧面仍与校徽贴片对齐
	regBody(addLoftY(rig.torso, "球衣", {
		secY(-0.210f, 0.160f, 0.100f, 0.0f, 0.000f, 2.25f),
		secY(-0.202f, 0.176f, 0.114f, 0.0f, 0.000f, 2.25f),
		secY(-0.165f, 0.170f, 0.111f, 0.0f, 0.000f, 2.2f),
		secY(-0.110f, 0.161f, 0.105f, 0.0f, 0.001f, 2.2f),
		secY(-0.055f, 0.163f, 0.107f, 0.0f, 0.002f, 2.2f),
		secY(-0.010f, 0.171f, 0.113f, 0.0f, 0.000f, 2.2f),
		secY(0.035f, 0.179f, 0.117f, 0.0f, 0.000f, 2.2f),
		secY(0.080f, 0.190f, 0.119f, 0.0f, 0.000f, 2.2f),
		secY(0.120f, 0.201f, 0.119f, 0.0f, 0.000f, 2.2f),
		secY(0.150f, 0.207f, 0.115f, 0.0f, 0.000f, 2.2f),
		secY(0.172f, 0.205f, 0.110f, 0.0f, 0.000f, 2.2f),
		secY(0.188f, 0.195f, 0.101f, 0.0f, 0.000f, 2.2f),
		secY(0.198f, 0.170f, 0.086f, 0.0f, 0.000f, 2.2f),
		secY(0.206f, 0.115f, 0.071f, 0.0f, 0.000f, 2.15f),
		secY(0.211f, 0.078f, 0.062f, 0.0f, 0.000f, 2.05f)
	}, 24, kit * BODY_MAIN, 0.18f, 24.0f), BODY_MAIN);
	// 肩部拼片：和球衣同色，横向多覆盖一点，把两侧袖山压进肩线里
	regBody(addLoftY(rig.torso, "肩部", {
		secY(0.155f, 0.199f, 0.108f, 0.0f, 0.000f, 2.2f),
		secY(0.172f, 0.215f, 0.107f, 0.0f, 0.000f, 2.2f),
		secY(0.188f, 0.212f, 0.099f, 0.0f, 0.000f, 2.25f),
		secY(0.198f, 0.180f, 0.086f, 0.0f, 0.000f, 2.25f),
		secY(0.206f, 0.125f, 0.071f, 0.0f, 0.000f, 2.2f),
		secY(0.210f, 0.082f, 0.060f, 0.0f, 0.000f, 2.05f)
	}, 24, kit * BODY_SLEEVE, 0.18f, 24.0f), BODY_SLEEVE);
	// 球衣两侧白色竖条（顺着衣身曲面弯过去的窄条，不是椭球）
	for (int s = 0; s < 2; s++) {
		float sgn = (s == 0) ? -1.0f : 1.0f;
		addLoftY(rig.torso, (s == 0) ? "左侧条" : "右侧条", {
			secY(-0.195f, 0.004f, 0.058f, sgn * 0.173f, 0.0f, 2.0f),
			secY(-0.165f, 0.006f, 0.068f, sgn * 0.168f, 0.0f, 2.0f),
			secY(-0.115f, 0.006f, 0.066f, sgn * 0.159f, 0.0f, 2.0f),
			secY(-0.050f, 0.006f, 0.066f, sgn * 0.160f, 0.0f, 2.0f),
			secY(0.005f, 0.006f, 0.072f, sgn * 0.168f, 0.0f, 2.0f),
			secY(0.060f, 0.006f, 0.076f, sgn * 0.182f, 0.0f, 2.0f),
			secY(0.115f, 0.006f, 0.076f, sgn * 0.198f, 0.0f, 2.0f),
			secY(0.155f, 0.006f, 0.072f, sgn * 0.204f, 0.0f, 2.0f),
			secY(0.182f, 0.005f, 0.060f, sgn * 0.183f, 0.0f, 2.0f)
		}, 12, white, 0.15f, 24.0f);
	}
	// 短裤主体（腰胯部分，上缘藏进球衣下摆里）
	regBody(addLoftY(rig.torso, "短裤", {
		secY(-0.322f, 0.145f, 0.100f, 0.0f, 0.000f, 2.2f),
		secY(-0.305f, 0.158f, 0.108f, 0.0f, 0.000f, 2.25f),
		secY(-0.255f, 0.166f, 0.112f, 0.0f, 0.000f, 2.3f),
		secY(-0.205f, 0.166f, 0.110f, 0.0f, 0.000f, 2.3f),
		secY(-0.160f, 0.160f, 0.105f, 0.0f, 0.000f, 2.25f)
	}, 22, kit * BODY_SHORT, 0.14f, 20.0f), BODY_SHORT);
	// 短裤两侧白条（贴在裤侧的窄条）
	for (int s = 0; s < 2; s++) {
		float sgn = (s == 0) ? -1.0f : 1.0f;
		addLoftY(rig.torso, (s == 0) ? "短裤左条" : "短裤右条", {
			secY(-0.300f, 0.004f, 0.052f, sgn * 0.158f, 0.0f, 2.0f),
			secY(-0.255f, 0.004f, 0.060f, sgn * 0.166f, 0.0f, 2.0f),
			secY(-0.205f, 0.004f, 0.058f, sgn * 0.166f, 0.0f, 2.0f),
			secY(-0.165f, 0.003f, 0.050f, sgn * 0.160f, 0.0f, 2.0f)
		}, 12, white, 0.15f, 24.0f);
	}

	// 橘猫尾巴：从短裤后方伸出、向右上方卷起，尾尖奶油色（挂躯干上，随身体摆动；侧后方都能看见）
	addLoftY(rig.torso, "尾巴", {
		secY(-0.240f, 0.034f, 0.034f, 0.010f, 0.075f, 2.0f),
		secY(-0.215f, 0.040f, 0.038f, 0.045f, 0.115f, 2.0f),
		secY(-0.180f, 0.040f, 0.036f, 0.095f, 0.150f, 2.0f),
		secY(-0.140f, 0.037f, 0.033f, 0.140f, 0.175f, 2.0f),
		secY(-0.100f, 0.033f, 0.029f, 0.175f, 0.190f, 2.0f),
		secY(-0.065f, 0.028f, 0.024f, 0.200f, 0.198f, 2.0f),
		secY(-0.038f, 0.020f, 0.018f, 0.215f, 0.202f, 2.0f),
		secY(-0.018f, 0.009f, 0.009f, 0.224f, 0.204f, 2.0f)
	}, 18, fur, 0.22f, 28.0f);
	addLoftY(rig.torso, "尾尖", {
		secY(-0.075f, 0.029f, 0.025f, 0.193f, 0.197f, 2.0f),
		secY(-0.055f, 0.026f, 0.023f, 0.206f, 0.200f, 2.0f),
		secY(-0.035f, 0.020f, 0.017f, 0.216f, 0.202f, 2.0f),
		secY(-0.017f, 0.009f, 0.009f, 0.224f, 0.204f, 2.0f)
	}, 18, cream, 0.22f, 28.0f);
	// 尾巴上的两道深橘虎斑环
	addLoftY(rig.torso, "尾巴虎斑一", {
		secY(-0.210f, 0.0415f, 0.0395f, 0.052f, 0.120f, 2.0f),
		secY(-0.200f, 0.0415f, 0.0385f, 0.071f, 0.133f, 2.0f),
		secY(-0.192f, 0.0415f, 0.0375f, 0.085f, 0.142f, 2.0f)
	}, 18, furStripe, 0.22f, 28.0f);
	addLoftY(rig.torso, "尾巴虎斑二", {
		secY(-0.132f, 0.0377f, 0.0337f, 0.147f, 0.178f, 2.0f),
		secY(-0.122f, 0.0365f, 0.0325f, 0.161f, 0.1835f, 2.0f),
		secY(-0.112f, 0.0357f, 0.0317f, 0.168f, 0.187f, 2.0f)
	}, 18, furStripe, 0.22f, 28.0f);

	// ---- 脖子 + 白色领口 + 头 + 橘猫耳朵 / 脸颊 / 口鼻 / 胡须 / 脸 ----
	addLoftY(rig.root, "脖子", {
		secY(0.742f, 0.050f, 0.046f, 0.0f, 0.002f, 2.0f),
		secY(0.758f, 0.047f, 0.044f, 0.0f, 0.002f, 2.0f),
		secY(0.785f, 0.044f, 0.041f, 0.0f, 0.002f, 2.0f),
		secY(0.812f, 0.043f, 0.041f, 0.0f, 0.001f, 2.0f),
		secY(0.838f, 0.047f, 0.045f, 0.0f, 0.000f, 2.0f)
	}, 16, fur, 0.32f, 30.0f);
	// 领口：有厚度的罗纹领圈套在脖子根部
	addLoftY(rig.root, "领口", {
		secY(0.748f, 0.070f, 0.062f, 0.0f, 0.001f, 2.25f),
		secY(0.756f, 0.075f, 0.067f, 0.0f, 0.001f, 2.25f),
		secY(0.772f, 0.064f, 0.058f, 0.0f, 0.001f, 2.2f),
		secY(0.786f, 0.052f, 0.047f, 0.0f, 0.001f, 2.1f)
	}, 20, white, 0.15f, 24.0f);

	SceneNode* head = addNode("头", rig.root, glm::vec3(0.0f, 0.88f, 0.0f), glm::vec3(0.0f), glm::vec3(1.0f));
	// 橘猫头：脸贴片覆盖的区域保持 0.143 球面弧度，下方收出下巴和奶油色口鼻
	addLoftY(head, "头部", {
		secY(-0.160f, 0.014f, 0.018f, 0.0f, -0.012f, 2.0f),
		secY(-0.148f, 0.036f, 0.044f, 0.0f, -0.010f, 2.0f),
		secY(-0.132f, 0.062f, 0.072f, 0.0f, -0.006f, 2.0f),
		secY(-0.115f, 0.088f, 0.094f, 0.0f, -0.004f, 2.0f),
		secY(-0.103f, 0.0992f, 0.0992f, 0.0f, 0.000f, 2.0f),
		secY(-0.080f, 0.1185f, 0.1185f, 0.0f, 0.000f, 2.0f),
		secY(-0.040f, 0.1373f, 0.1373f, 0.0f, 0.000f, 2.0f),
		secY(0.000f, 0.1430f, 0.1430f, 0.0f, 0.000f, 2.0f),
		secY(0.040f, 0.1373f, 0.1373f, 0.0f, 0.000f, 2.0f),
		secY(0.080f, 0.1185f, 0.1185f, 0.0f, 0.000f, 2.0f),
		secY(0.103f, 0.0992f, 0.0992f, 0.0f, 0.000f, 2.0f),
		secY(0.115f, 0.0840f, 0.0860f, 0.0f, 0.000f, 2.0f),
		secY(0.130f, 0.0600f, 0.0630f, 0.0f, 0.000f, 2.0f),
		secY(0.142f, 0.0320f, 0.0340f, 0.0f, 0.000f, 2.0f),
		secY(0.150f, 0.0100f, 0.0110f, 0.0f, 0.000f, 2.0f)
	}, 24, fur, 0.22f, 28.0f);
	// 头顶呆毛
	addLoftY(head, "头顶呆毛", {
		secY(0.120f, 0.026f, 0.026f, 0.000f, 0.000f, 2.0f),
		secY(0.138f, 0.022f, 0.022f, -0.004f, 0.002f, 2.0f),
		secY(0.153f, 0.015f, 0.016f, -0.012f, 0.004f, 2.0f),
		secY(0.165f, 0.007f, 0.008f, -0.020f, 0.006f, 2.0f),
		secY(0.172f, 0.003f, 0.003f, -0.024f, 0.008f, 2.0f)
	}, 12, fur, 0.20f, 26.0f);
	// 猫耳：外层橘色毛 + 内层粉色耳廓
	for (int s = 0; s < 2; s++) {
		float sgn = (s == 0) ? -1.0f : 1.0f;
		addLoftY(head, (s == 0) ? "左猫耳" : "右猫耳", {
			secY(0.088f, 0.055f, 0.036f, sgn * 0.092f, 0.004f, 2.0f),
			secY(0.112f, 0.050f, 0.032f, sgn * 0.101f, 0.004f, 2.0f),
			secY(0.140f, 0.040f, 0.025f, sgn * 0.110f, 0.004f, 2.0f),
			secY(0.164f, 0.028f, 0.018f, sgn * 0.116f, 0.004f, 2.0f),
			secY(0.182f, 0.015f, 0.010f, sgn * 0.119f, 0.004f, 2.0f),
			secY(0.192f, 0.004f, 0.003f, sgn * 0.120f, 0.004f, 2.0f)
		}, 14, fur, 0.22f, 28.0f);
		addLoftY(head, (s == 0) ? "左耳内" : "右耳内", {
			secY(0.104f, 0.028f, 0.010f, sgn * 0.097f, -0.030f, 2.0f),
			secY(0.124f, 0.022f, 0.009f, sgn * 0.103f, -0.028f, 2.0f),
			secY(0.145f, 0.014f, 0.006f, sgn * 0.109f, -0.026f, 2.0f),
			secY(0.162f, 0.006f, 0.003f, sgn * 0.113f, -0.024f, 2.0f)
		}, 12, innerEar, 0.18f, 24.0f);
	}
	// 奶油色脸颊绒毛
	for (int s = 0; s < 2; s++) {
		float sgn = (s == 0) ? -1.0f : 1.0f;
		addLoftY(head, (s == 0) ? "左脸颊毛" : "右脸颊毛", {
			secY(-0.075f, 0.011f, 0.013f, sgn * 0.152f, -0.012f, 2.0f),
			secY(-0.055f, 0.021f, 0.023f, sgn * 0.147f, -0.010f, 2.0f),
			secY(-0.030f, 0.029f, 0.029f, sgn * 0.140f, -0.006f, 2.0f),
			secY(-0.005f, 0.027f, 0.027f, sgn * 0.134f, -0.002f, 2.0f),
			secY(0.015f, 0.018f, 0.020f, sgn * 0.128f, 0.000f, 2.0f)
		}, 12, cream, 0.18f, 24.0f);
	}
	// 奶油色口鼻 + 粉色小鼻子
	addLoftY(head, "口鼻", {
		secY(-0.150f, 0.026f, 0.020f, 0.0f, -0.078f, 2.2f),
		secY(-0.139f, 0.046f, 0.034f, 0.0f, -0.086f, 2.2f),
		secY(-0.126f, 0.058f, 0.043f, 0.0f, -0.094f, 2.2f),
		secY(-0.114f, 0.055f, 0.043f, 0.0f, -0.099f, 2.2f),
		secY(-0.105f, 0.040f, 0.032f, 0.0f, -0.099f, 2.1f)
	}, 18, cream, 0.22f, 26.0f);
	addLoftY(head, "鼻子", {
		secY(-0.130f, 0.005f, 0.004f, 0.0f, -0.143f, 2.0f),
		secY(-0.123f, 0.013f, 0.008f, 0.0f, -0.141f, 2.0f),
		secY(-0.115f, 0.018f, 0.010f, 0.0f, -0.136f, 2.0f),
		secY(-0.109f, 0.012f, 0.007f, 0.0f, -0.132f, 2.0f)
	}, 12, nosePink, 0.30f, 28.0f);
	// 左右各三根细胡须
	for (int s = 0; s < 2; s++) {
		float sgn = (s == 0) ? -1.0f : 1.0f;
		// 上面的胡须（从根到尖微微上扬）
		addLoftY(head, (s == 0) ? "左胡须上" : "右胡须上", {
			secY(-0.045f, 0.0040f, 0.0040f, sgn * 0.105f, -0.080f, 2.0f),
			secY(-0.038f, 0.0032f, 0.0032f, sgn * 0.155f, -0.070f, 2.0f),
			secY(-0.030f, 0.0020f, 0.0020f, sgn * 0.205f, -0.060f, 2.0f)
		}, 8, cream, 0.10f, 16.0f);
		// 中间的胡须（几乎水平）
		addLoftY(head, (s == 0) ? "左胡须中" : "右胡须中", {
			secY(-0.053f, 0.0040f, 0.0040f, sgn * 0.108f, -0.078f, 2.0f),
			secY(-0.052f, 0.0032f, 0.0032f, sgn * 0.158f, -0.068f, 2.0f),
			secY(-0.050f, 0.0020f, 0.0020f, sgn * 0.210f, -0.058f, 2.0f)
		}, 8, cream, 0.10f, 16.0f);
		// 下面的胡须（向外微微下斜）
		addLoftY(head, (s == 0) ? "左胡须下" : "右胡须下", {
			secY(-0.075f, 0.0020f, 0.0020f, sgn * 0.200f, -0.058f, 2.0f),
			secY(-0.066f, 0.0032f, 0.0032f, sgn * 0.155f, -0.068f, 2.0f),
			secY(-0.057f, 0.0040f, 0.0040f, sgn * 0.105f, -0.078f, 2.0f)
		}, 8, cream, 0.10f, 16.0f);
	}

	// ---- 脸：贴着猫头球面的圆片（比人头更大更圆），贴图仍是头像 ----
	rig.face = addMeshNode("脸", head, glm::vec3(0.0f), glm::vec3(0.0f), glm::vec3(1.0f),
		newFaceCap(0.1435f, 0.1015f, 40), "", glm::vec3(1.0f), 0.1f, 8.0f, 0);
	rig.face->castShadow = 0;

	// ---- 左臂：放样短袖 → 上臂 → 肘 → 前臂 → 护腕 → 手掌 + 手指 ----
	SceneNode* lArm = addNode("左肩", rig.root, glm::vec3(-0.215f, 0.76f, 0.0f),
		glm::vec3(0.0f), glm::vec3(1.0f));
	regBody(addLoftY(lArm, "左袖", {
		secY(-0.098f, 0.048f, 0.051f, 0.000f, 0.000f, 2.15f),
		secY(-0.086f, 0.051f, 0.054f, 0.000f, 0.000f, 2.1f),
		secY(-0.045f, 0.053f, 0.055f, 0.002f, 0.000f, 2.1f),
		secY(-0.015f, 0.054f, 0.056f, 0.006f, 0.000f, 2.05f),
		secY(0.000f, 0.050f, 0.053f, 0.010f, 0.000f, 2.0f),
		secY(0.006f, 0.034f, 0.040f, 0.013f, 0.000f, 2.0f)
	}, 18, kit * BODY_SLEEVE, 0.18f, 24.0f), BODY_SLEEVE);
	addLoftY(lArm, "左袖口", {
		secY(-0.104f, 0.050f, 0.053f, 0.000f, 0.000f, 2.1f),
		secY(-0.100f, 0.0545f, 0.0575f, 0.000f, 0.000f, 2.1f),
		secY(-0.089f, 0.0550f, 0.0580f, 0.000f, 0.000f, 2.1f),
		secY(-0.084f, 0.050f, 0.053f, 0.000f, 0.000f, 2.1f)
	}, 16, white, 0.15f, 24.0f);
	addLoftY(lArm, "左上臂", {
		secY(-0.165f, 0.028f, 0.030f, 0.0f, 0.000f, 2.0f),
		secY(-0.155f, 0.033f, 0.035f, 0.0f, 0.000f, 2.0f),
		secY(-0.125f, 0.037f, 0.040f, 0.0f, 0.002f, 2.0f),
		secY(-0.095f, 0.040f, 0.043f, 0.0f, 0.002f, 2.0f),
		secY(-0.060f, 0.041f, 0.044f, 0.0f, 0.001f, 2.0f),
		secY(-0.045f, 0.038f, 0.041f, 0.0f, 0.000f, 2.0f)
	}, 16, fur, 0.32f, 28.0f);
	SceneNode* lElbow = addNode("左肘", lArm, glm::vec3(0.0f, -0.16f, 0.0f),
		glm::vec3(8.0f, 0.0f, 0.0f), glm::vec3(1.0f));
	addLoftY(lElbow, "左肘接头", {
		secY(-0.034f, 0.023f, 0.025f, 0.0f, 0.002f, 2.0f),
		secY(-0.020f, 0.031f, 0.033f, 0.0f, 0.001f, 2.0f),
		secY(0.000f, 0.034f, 0.036f, 0.0f, 0.000f, 2.0f),
		secY(0.022f, 0.031f, 0.033f, 0.0f, 0.000f, 2.0f),
		secY(0.036f, 0.022f, 0.024f, 0.0f, 0.000f, 2.0f)
	}, 14, furShade, 0.35f, 30.0f);
	addLoftY(lElbow, "左前臂", {
		secY(-0.158f, 0.021f, 0.023f, 0.0f, -0.001f, 2.0f),
		secY(-0.145f, 0.025f, 0.027f, 0.0f, 0.000f, 2.0f),
		secY(-0.115f, 0.029f, 0.031f, 0.0f, 0.002f, 2.0f),
		secY(-0.085f, 0.034f, 0.037f, 0.0f, 0.004f, 2.0f),
		secY(-0.055f, 0.038f, 0.041f, 0.0f, 0.005f, 2.0f),
		secY(-0.025f, 0.039f, 0.042f, 0.0f, 0.004f, 2.0f),
		secY(0.005f, 0.035f, 0.038f, 0.0f, 0.002f, 2.0f),
		secY(0.020f, 0.028f, 0.030f, 0.0f, 0.000f, 2.0f)
	}, 16, fur, 0.32f, 28.0f);
	addLoftY(lElbow, "左护腕", {
		secY(-0.150f, 0.026f, 0.028f, 0.0f, 0.000f, 2.0f),
		secY(-0.146f, 0.0315f, 0.0335f, 0.0f, 0.000f, 2.0f),
		secY(-0.127f, 0.0320f, 0.0340f, 0.0f, 0.001f, 2.0f),
		secY(-0.123f, 0.029f, 0.031f, 0.0f, 0.001f, 2.0f)
	}, 14, white, 0.16f, 26.0f);
	// 左前爪：奶油色肉垫掌 + 四根短圆爪指，像猫爪一样厚实
	addLoftY(lElbow, "左前爪", {
		secY(-0.193f, 0.032f, 0.020f, 0.0f, -0.002f, 2.2f),
		secY(-0.184f, 0.036f, 0.022f, 0.0f, -0.001f, 2.2f),
		secY(-0.165f, 0.037f, 0.023f, 0.0f, 0.000f, 2.2f),
		secY(-0.150f, 0.033f, 0.022f, 0.0f, 0.000f, 2.1f),
		secY(-0.140f, 0.028f, 0.020f, 0.0f, 0.000f, 2.0f)
	}, 16, cream, 0.32f, 28.0f);
	// 四根短圆爪指
	{
		const char* fname[4] = { "左爪小指", "左爪无名指", "左爪中指", "左爪食指" };
		const float fx[4] = { -0.021f, -0.007f, 0.007f, 0.021f };
		const float flen[4] = { 0.020f, 0.025f, 0.028f, 0.025f };
		const float fw[4] = { 0.0075f, 0.0088f, 0.0090f, 0.0085f };
		for (int f = 0; f < 4; f++) {
			float w = fw[f];
			float len = flen[f];
			float x = fx[f];
			float curl = 0.003f;
			addLoftY(lElbow, fname[f], {
				secY(-0.188f - len, w * 0.55f, w * 0.62f, x + curl, -0.005f, 2.0f),
				secY(-0.188f - len * 0.68f, w * 0.88f, w * 0.94f, x + curl * 0.6f, -0.003f, 2.0f),
				secY(-0.188f - len * 0.30f, w * 0.98f, w * 1.02f, x + curl * 0.2f, -0.001f, 2.0f),
				secY(-0.186f, w, w * 1.05f, x, 0.000f, 2.0f)
			}, 10, cream, 0.32f, 28.0f);
		}
	}
	addLoftY(lElbow, "左爪拇指", {
		secY(-0.192f, 0.0045f, 0.0050f, 0.045f, -0.012f, 2.0f),
		secY(-0.184f, 0.0078f, 0.0082f, 0.041f, -0.010f, 2.0f),
		secY(-0.170f, 0.0100f, 0.0105f, 0.036f, -0.007f, 2.0f),
		secY(-0.156f, 0.0110f, 0.0115f, 0.030f, -0.003f, 2.0f)
	}, 10, cream, 0.32f, 28.0f);
	rig.lShoulder = lArm;		// 存下来：走路摆臂 / 挥拍配平 / 站姿呼吸都要动这只手
	rig.lElbow = lElbow;

	// ---- 持拍臂：肩 → 肘 → 腕 → 球拍（关节位置一个都没动，挥拍 / IK 照旧）----
	SceneNode* shoulder = addNode("右肩", rig.root, glm::vec3(0.215f, 0.76f, 0.0f),
		glm::vec3(SHOULDER_BASE, 0.0f, 0.0f), glm::vec3(1.0f));
	regBody(addLoftY(shoulder, "右袖", {
		secY(-0.094f, 0.048f, 0.051f, 0.000f, 0.000f, 2.15f),
		secY(-0.082f, 0.051f, 0.054f, 0.000f, 0.000f, 2.1f),
		secY(-0.042f, 0.053f, 0.055f, -0.002f, 0.000f, 2.1f),
		secY(-0.013f, 0.054f, 0.056f, -0.006f, 0.000f, 2.05f),
		secY(0.000f, 0.050f, 0.053f, -0.010f, 0.000f, 2.0f),
		secY(0.006f, 0.034f, 0.040f, -0.013f, 0.000f, 2.0f)
	}, 18, kit * BODY_SLEEVE, 0.18f, 24.0f), BODY_SLEEVE);
	addLoftY(shoulder, "右袖口", {
		secY(-0.100f, 0.050f, 0.053f, 0.000f, 0.000f, 2.1f),
		secY(-0.096f, 0.0545f, 0.0575f, 0.000f, 0.000f, 2.1f),
		secY(-0.085f, 0.0550f, 0.0580f, 0.000f, 0.000f, 2.1f),
		secY(-0.080f, 0.050f, 0.053f, 0.000f, 0.000f, 2.1f)
	}, 16, white, 0.15f, 24.0f);
	addLoftY(shoulder, "右上臂", {
		secY(-0.147f, 0.028f, 0.030f, 0.0f, 0.000f, 2.0f),
		secY(-0.138f, 0.033f, 0.035f, 0.0f, 0.000f, 2.0f),
		secY(-0.115f, 0.037f, 0.040f, 0.0f, 0.002f, 2.0f),
		secY(-0.085f, 0.040f, 0.043f, 0.0f, 0.002f, 2.0f),
		secY(-0.052f, 0.041f, 0.044f, 0.0f, 0.001f, 2.0f),
		secY(-0.038f, 0.038f, 0.041f, 0.0f, 0.000f, 2.0f)
	}, 16, fur, 0.32f, 28.0f);

	SceneNode* elbow = addNode("右肘", shoulder, glm::vec3(0.0f, -0.14f, 0.0f),
		glm::vec3(ELBOW_BASE, 0.0f, 0.0f), glm::vec3(1.0f));
	addLoftY(elbow, "右肘接头", {
		secY(-0.034f, 0.023f, 0.025f, 0.0f, 0.002f, 2.0f),
		secY(-0.020f, 0.031f, 0.033f, 0.0f, 0.001f, 2.0f),
		secY(0.000f, 0.034f, 0.036f, 0.0f, 0.000f, 2.0f),
		secY(0.022f, 0.031f, 0.033f, 0.0f, 0.000f, 2.0f),
		secY(0.036f, 0.022f, 0.024f, 0.0f, 0.000f, 2.0f)
	}, 14, furShade, 0.35f, 30.0f);
	addLoftY(elbow, "右前臂", {
		secY(-0.125f, 0.022f, 0.024f, 0.0f, -0.001f, 2.0f),
		secY(-0.110f, 0.026f, 0.028f, 0.0f, 0.000f, 2.0f),
		secY(-0.085f, 0.030f, 0.033f, 0.0f, 0.002f, 2.0f),
		secY(-0.055f, 0.035f, 0.038f, 0.0f, 0.004f, 2.0f),
		secY(-0.025f, 0.037f, 0.040f, 0.0f, 0.004f, 2.0f),
		secY(0.005f, 0.034f, 0.037f, 0.0f, 0.002f, 2.0f),
		secY(0.020f, 0.027f, 0.029f, 0.0f, 0.000f, 2.0f)
	}, 16, fur, 0.32f, 28.0f);
	addLoftY(elbow, "右护腕", {
		secY(-0.126f, 0.025f, 0.027f, 0.0f, 0.000f, 2.0f),
		secY(-0.122f, 0.0300f, 0.0320f, 0.0f, 0.000f, 2.0f),
		secY(-0.104f, 0.0310f, 0.0330f, 0.0f, 0.001f, 2.0f),
		secY(-0.100f, 0.028f, 0.030f, 0.0f, 0.001f, 2.0f)
	}, 14, white, 0.16f, 26.0f);

	SceneNode* wrist = addNode("右手腕", elbow, glm::vec3(0.0f, -0.13f, 0.0f),
		glm::vec3(WRIST_BASE, 0.0f, 0.0f), glm::vec3(1.0f));
	// 握拍前爪：奶油色肉垫掌包住拍柄，圆拇趾从内侧扣到拍柄前方
	addLoftY(wrist, "右前爪", {
		secY(-0.060f, 0.024f, 0.025f, 0.0f, -0.014f, 2.2f),
		secY(-0.048f, 0.032f, 0.029f, 0.0f, -0.013f, 2.2f),
		secY(-0.028f, 0.036f, 0.032f, 0.0f, -0.011f, 2.2f),
		secY(-0.008f, 0.034f, 0.030f, 0.0f, -0.008f, 2.2f),
		secY(0.006f, 0.028f, 0.025f, 0.0f, -0.004f, 2.1f)
	}, 16, cream, 0.32f, 28.0f);
	addLoftY(wrist, "右爪拇指", {
		secY(-0.040f, 0.008f, 0.008f, -0.020f, -0.031f, 2.0f),
		secY(-0.030f, 0.011f, 0.011f, -0.028f, -0.027f, 2.0f),
		secY(-0.018f, 0.011f, 0.011f, -0.034f, -0.020f, 2.0f),
		secY(-0.006f, 0.009f, 0.009f, -0.032f, -0.011f, 2.0f)
	}, 10, cream, 0.32f, 28.0f);

	// 球拍：拍柄沿 Y 放样，拍面沿 Z 放样成带倒角的圆拍面
	// —— 拍面中心仍在 (0,-0.07,0)，paddleFaceWorldPos 的取值点不变
	SceneNode* paddle = addNode("球拍", wrist, glm::vec3(0.0f, -0.03f, -0.02f),
		glm::vec3(0.0f), glm::vec3(1.0f));
	addLoftY(paddle, "拍柄", {
		secY(-0.008f, 0.019f, 0.0130f, 0.0f, 0.0f, 2.2f),
		secY(0.000f, 0.022f, 0.0150f, 0.0f, 0.0f, 2.2f),
		secY(0.020f, 0.021f, 0.0145f, 0.0f, 0.0f, 2.2f),
		secY(0.070f, 0.0205f, 0.0140f, 0.0f, 0.0f, 2.2f),
		secY(0.100f, 0.022f, 0.0150f, 0.0f, 0.0f, 2.2f),
		secY(0.112f, 0.025f, 0.0170f, 0.0f, 0.0f, 2.2f),
		secY(0.118f, 0.020f, 0.0130f, 0.0f, 0.0f, 2.2f)
	}, 14, woodHandle, 0.25f, 28.0f);
	addLoftZ(paddle, "拍面", {
		secZ(-0.011f, 0.052f, 0.0600f, 0.0f, -0.070f, 2.3f),
		secZ(-0.008f, 0.076f, 0.0850f, 0.0f, -0.070f, 2.4f),
		secZ(-0.002f, 0.084f, 0.0925f, 0.0f, -0.070f, 2.5f),
		secZ(0.002f, 0.083f, 0.0915f, 0.0f, -0.070f, 2.5f)
	}, 24, rubber, 0.35f, 48.0f);
	addLoftZ(paddle, "拍背", {
		secZ(0.001f, 0.083f, 0.0915f, 0.0f, -0.070f, 2.5f),
		secZ(0.006f, 0.082f, 0.0900f, 0.0f, -0.070f, 2.5f),
		secZ(0.010f, 0.074f, 0.0820f, 0.0f, -0.070f, 2.4f),
		secZ(0.012f, 0.050f, 0.0580f, 0.0f, -0.070f, 2.3f)
	}, 24, sponge, 0.15f, 24.0f);

	rig.shoulder = shoulder;
	rig.elbow = elbow;
	rig.wrist = wrist;
	rig.paddle = paddle;
	return rig;
}

