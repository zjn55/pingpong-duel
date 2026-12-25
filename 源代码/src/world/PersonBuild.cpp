// ===========================================================================
// world/PersonBuild.cpp —— 橙白机甲角色建模
//   外观：模型展示第 7 个角色「机器人·白橙」的分件 OBJ+MTL（assets/models/mech_orange）
//   骨架：展示厅 buildModelStriker 的关节尺寸（髋 .492 / 大腿 .245 / 小腿 .245 /
//         肩 ±.156, .772 / 肘 .1736/.1984 / 腕 .1612/.18848 / 头 .894），
//         与游戏原角色同为 PERSON_SCALE=1.35，判定盒高度 / IK 范围兼容；
//   球拍：直拍握法，拍面在球拍节点 +Y 侧（paddleFaceLocalY 记录真实拍面中心）。
//
// 层级：
//   场景 → 小人(root: 位置 + 朝向) → 身体(body: 转腰 / 前倾 / 侧倾)
//        → 髋 → 膝 → 踝 → 脚
//        → 躯干 / 头 / 肩 → 肘 → 腕 → 球拍
// ===========================================================================
#include "Angel.h"
#include "Person.h"
#include "../core/SceneGraph.h"
#include "../core/Renderer.h"
#include "TriMesh.h"
#include "../core/Meshes.h"
#include <cstdio>
#include <cmath>
#include <fstream>
#include <vector>

// ---------------------------------------------------------------------------
// 造型工具：放样截面与网格节点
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

// 椭球（Y 轴放样成球，做掌芯 / 关节球用）
static SceneNode* addBall(SceneNode* parent, const std::string& name,
	float cx, float cy, float cz, float rx, float ry, float rz,
	int slices, const glm::vec3& color, float spec, float shin)
{
	static const float ph[7] = { -74.0f, -52.0f, -27.0f, 0.0f, 27.0f, 52.0f, 74.0f };
	std::vector<LoftSection> s;
	for (int i = 0; i < 7; i++) {
		float r = glm::radians(ph[i]);
		float k = cosf(r);
		s.push_back(secY(cy + ry * sinf(r), rx * k, rz * k, cx, cz, 2.0f));
	}
	return addLoftY(parent, name, s, slices, color, spec, shin);
}

// ---------------------------------------------------------------------------
// 模型文件通道：assets/models/mech_orange/*.obj + model.mtl
// ---------------------------------------------------------------------------
static const char* MECH_MODEL_DIR = "assets/models/mech_orange/";

static bool fileExists(const std::string& path)
{
	std::ifstream fin(path.c_str());
	return fin.good();
}

// 把一个分件 OBJ 挂到骨节节点下：按材质拆成若干子节点（颜色 / 高光 / 自发光来自 MTL）
// 参数：
//   bone     —— 挂载的骨节节点
//   fileName —— OBJ 文件名（位于 MECH_MODEL_DIR 下）
//   partName —— 节点名前缀（调试 / 日志用）
static void attachModelPart(SceneNode* bone, const std::string& fileName, const std::string& partName)
{
	std::string path = std::string(MECH_MODEL_DIR) + fileName;
	std::vector<TriMesh::ObjGroup> groups;
	if (!TriMesh::loadObjGroups(path, groups)) return;
	for (size_t i = 0; i < groups.size(); i++) {
		TriMesh::ObjGroup& g = groups[i];
		SceneNode* node = addMeshNode(partName + "·" + g.material, bone,
			glm::vec3(0.0f), glm::vec3(0.0f), glm::vec3(1.0f),
			g.mesh, "", g.color, g.specular, g.shininess, g.unlit);
		node->cullBack = 0;
	}
}

// ---------------------------------------------------------------------------
// 造一个橙白机甲角色
// 参数：
//   name      —— 节点名
//   parent    —— 挂载父节点
//   position  —— 脚底世界坐标
//   shirtColor—— 旧接口的球衣主色（机甲保留 MTL 原配色，不参与上色）
//   faceYaw   —— 初始朝向（度，0 = 朝 -Z，180 = 朝 +Z）
// 返回值：PersonRig，骨架指针与动画状态
// ---------------------------------------------------------------------------
PersonRig buildPerson(const std::string& name, SceneNode* parent, const glm::vec3& position,
	const glm::vec3& shirtColor, float faceYaw)
{
	(void)shirtColor;		// 机甲走 MTL 原色（白橙装甲 + 发光眼），不跟球衣主色变色

	PersonRig rig;
	rig.root = addNode(name, parent, position, glm::vec3(0.0f, faceYaw, 0.0f), glm::vec3(PERSON_SCALE));
	// 身体转轴：root 只负责位置和朝向，转腰 / 前倾 / 侧倾写在这一层，避免动画抢走 root 朝向
	rig.body = addNode(name + "·身体", rig.root, glm::vec3(0.0f), glm::vec3(0.0f), glm::vec3(1.0f));
	SceneNode* B = rig.body;

	if (!fileExists(std::string(MECH_MODEL_DIR) + "torso.obj")) {
		std::cout << "MODEL NOTICE: missing " << MECH_MODEL_DIR
			<< "torso.obj (机甲模型资源未部署，角色将只有骨架)" << std::endl;
	}

	// 骨架尺寸（与模型展示厅 buildModelStriker 一致）
	const float thighLen = 0.245f, shinLen = 0.245f, hipY = 0.492f, hipX = 0.062f;
	const float shoulderX = 0.156f, shoulderY = 0.772f;
	const float elbowYR = -0.1736f, elbowYL = -0.1984f;
	const float wristYR = -0.1612f, wristYL = -0.18848f;
	const float armScale = 1.24f;
	const float TORSO_Y = 0.56f;

	// ---- 双腿 ----
	for (int i = 0; i < 2; i++) {
		bool left = (i == 0);
		float sx = left ? -hipX : hipX;
		std::string side = left ? "左" : "右";
		std::string suffix = left ? "_l" : "_r";
		SceneNode* thigh = addNode(side + "髋", B, glm::vec3(sx, hipY, 0.0f), glm::vec3(0.0f), glm::vec3(1.0f));
		attachModelPart(thigh, "thigh" + suffix + ".obj", side + "大腿");
		SceneNode* shin = addNode(side + "膝", thigh, glm::vec3(0.0f, -thighLen, 0.0f), glm::vec3(0.0f), glm::vec3(1.0f));
		attachModelPart(shin, "shin" + suffix + ".obj", side + "小腿");
		SceneNode* foot = addNode(side + "踝", shin, glm::vec3(0.0f, -shinLen, 0.0f), glm::vec3(0.0f), glm::vec3(1.0f));
		attachModelPart(foot, "foot" + suffix + ".obj", side + "脚");
		if (left) { rig.thighL = thigh; rig.shinL = shin; rig.footL = foot; }
		else { rig.thighR = thigh; rig.shinR = shin; rig.footR = foot; }
	}

	// ---- 躯干 / 头 ----
	rig.torso = addNode("躯干", B, glm::vec3(0.0f, TORSO_Y, 0.0f), glm::vec3(0.0f), glm::vec3(1.0f));
	attachModelPart(rig.torso, "torso.obj", "躯干甲");
	// 头像徽章：机甲头盔保留自己的发光眼，玩家选的头像 / AI 难度头像贴成胸前徽章
	// （setFaceAvatar / setFaceAiLevel 继续生效，不覆盖机器人的脸）
	rig.face = addMeshNode("头像徽章", rig.torso, glm::vec3(0.0f, 0.165f, 0.021f),
		glm::vec3(0.0f), glm::vec3(1.0f), newFaceCap(0.12f, 0.045f, 24),
		"", glm::vec3(1.0f), 0.1f, 8.0f, 0);
	rig.face->castShadow = 0;

	rig.head = addNode("头", B, glm::vec3(0.0f, 0.894f, 0.0f), glm::vec3(0.0f), glm::vec3(1.0f));
	attachModelPart(rig.head, "head.obj", "头盔");

	// ---- 双臂 ----
	SceneNode* lSh = NULL; SceneNode* lEl = NULL; SceneNode* lWr = NULL;
	SceneNode* rSh = NULL; SceneNode* rEl = NULL; SceneNode* rWr = NULL;
	for (int i = 0; i < 2; i++) {
		bool left = (i == 0);
		std::string side = left ? "左" : "右";
		std::string suffix = left ? "_l" : "_r";
		float sx = left ? -shoulderX : shoulderX;
		float elbowY = left ? elbowYL : elbowYR;
		float wristY = left ? wristYL : wristYR;
		SceneNode* sh = addNode(side + "肩", B, glm::vec3(sx, shoulderY, 0.0f),
			glm::vec3(left ? 0.0f : SHOULDER_BASE, 0.0f, 0.0f), glm::vec3(1.0f));
		attachModelPart(sh, "upperarm" + suffix + ".obj", side + "上臂");
		SceneNode* el = addNode(side + "肘", sh, glm::vec3(0.0f, elbowY, 0.0f),
			glm::vec3(left ? 8.0f : ELBOW_BASE, 0.0f, 0.0f), glm::vec3(1.0f));
		attachModelPart(el, "forearm" + suffix + ".obj", side + "前臂");
		SceneNode* wr = addNode(side + "手腕", el, glm::vec3(0.0f, wristY, 0.0f),
			glm::vec3(left ? 0.0f : WRIST_BASE, 0.0f, 0.0f), glm::vec3(1.0f));
		attachModelPart(wr, left ? "hand_l.obj" : "hand_r.obj", side + "手");
		if (left) { lSh = sh; lEl = el; lWr = wr; }
		else { rSh = sh; rEl = el; rWr = wr; }
	}
	rig.lShoulder = lSh; rig.lElbow = lEl; rig.lWrist = lWr;

	// 手指 / 手掌颜色（与展示厅同一份 hand_color.txt）
	glm::vec3 gloveCol(0.13f, 0.16f, 0.22f);
	{
		std::ifstream gcf((std::string(MECH_MODEL_DIR) + "hand_color.txt").c_str());
		float gr = 0.0f, gg = 0.0f, gb = 0.0f;
		if (gcf >> gr >> gg >> gb) gloveCol = glm::vec3(gr, gg, gb);
	}
	const glm::vec3 fingerCol = gloveCol * 1.25f;

	// 球拍（直拍握法）：与展示厅 buildModelStriker 同一套几何
	// 节点先放大 armScale 补偿原肩节点缩放，再整体缩到 0.74 倍避免拍面比头大
	const float paddleScale = armScale * 0.74f;
	SceneNode* paddle = addNode("球拍", rWr, glm::vec3(0.0f, -0.030f * armScale, -0.020f * armScale),
		glm::vec3(0.0f), glm::vec3(paddleScale));
	const glm::vec3 woodHandle(0.58f, 0.38f, 0.21f);
	const glm::vec3 rubber(0.88f, 0.20f, 0.19f);
	const glm::vec3 sponge(0.13f, 0.13f, 0.15f);
	addLoftY(paddle, "拍柄", {
		secY(-0.078f, 0.0190f, 0.0125f, 0.0f, 0.0f, 2.2f),
		secY(-0.070f, 0.0235f, 0.0155f, 0.0f, 0.0f, 2.2f),
		secY(-0.052f, 0.0205f, 0.0140f, 0.0f, 0.0f, 2.2f),
		secY(-0.024f, 0.0200f, 0.0138f, 0.0f, 0.0f, 2.2f),
		secY(-0.006f, 0.0235f, 0.0160f, 0.0f, 0.0f, 2.2f),
		secY(0.008f, 0.0340f, 0.0200f, 0.0f, 0.0f, 2.3f)
	}, 16, woodHandle, 0.25f, 28.0f);
	addLoftZ(paddle, "拍面", {
		secZ(-0.011f, 0.052f, 0.0600f, 0.0f, 0.095f, 2.3f),
		secZ(-0.008f, 0.076f, 0.0850f, 0.0f, 0.095f, 2.4f),
		secZ(-0.002f, 0.084f, 0.0925f, 0.0f, 0.095f, 2.5f),
		secZ(0.002f, 0.083f, 0.0915f, 0.0f, 0.095f, 2.5f)
	}, 26, rubber, 0.35f, 48.0f);
	addLoftZ(paddle, "拍背", {
		secZ(0.001f, 0.083f, 0.0915f, 0.0f, 0.095f, 2.5f),
		secZ(0.006f, 0.082f, 0.0900f, 0.0f, 0.095f, 2.5f),
		secZ(0.010f, 0.074f, 0.0820f, 0.0f, 0.095f, 2.4f),
		secZ(0.012f, 0.050f, 0.0580f, 0.0f, 0.095f, 2.3f)
	}, 26, sponge, 0.15f, 24.0f);

	// 右手所有抓握部件挂在球拍节点上，随球拍一起绕握点转动
	addLoftY(paddle, "右掌", {
		secY(0.006f, 0.018f, 0.0150f, 0.010f, 0.0380f, 2.2f),
		secY(0.016f, 0.0255f, 0.0245f, 0.010f, 0.0380f, 2.2f),
		secY(0.026f, 0.0290f, 0.0260f, 0.008f, 0.0370f, 2.2f),
		secY(0.038f, 0.0310f, 0.0200f, 0.005f, 0.0355f, 2.2f),
		secY(0.050f, 0.0320f, 0.0150f, 0.000f, 0.0345f, 2.2f),
		secY(0.062f, 0.0300f, 0.0110f, -0.006f, 0.0340f, 2.2f),
		secY(0.070f, 0.0260f, 0.0080f, -0.011f, 0.0335f, 2.2f)
	}, 22, glm::vec3(0.93f, 0.94f, 0.96f), 0.55f, 72.0f);
	addBall(paddle, "掌芯", 0.004f, 0.022f, 0.025f, 0.020f, 0.038f, 0.012f,
		16, fingerCol, 0.32f, 30.0f);
	addBall(paddle, "手背甲橙条", -0.002f, 0.048f, 0.0480f, 0.0040f, 0.009f, 0.0022f,
		12, glm::vec3(1.0f, 0.42f, 0.06f), 0.45f, 40.0f);
	// 直拍握法：拇指食指绕到正面红胶面后、指尖相碰围住拍柄与拍面连接处；
	// 拍背三指平贴黑海绵面，随球拍一起转
	addLoftZ(paddle, "右拇指根", {
		secZ(0.020f, 0.0086f, 0.0084f, -0.020f, -0.018f, 2.1f),
		secZ(0.008f, 0.0088f, 0.0086f, -0.028f, -0.018f, 2.1f),
		secZ(-0.004f, 0.0086f, 0.0086f, -0.030f, -0.016f, 2.1f),
		secZ(-0.014f, 0.0082f, 0.0084f, -0.027f, -0.018f, 2.1f)
	}, 12, fingerCol, 0.32f, 30.0f);
	addLoftY(paddle, "右拇指", {
		secY(-0.020f, 0.0086f, 0.0084f, -0.026f, -0.0155f, 2.1f),
		secY(-0.008f, 0.0088f, 0.0086f, -0.034f, -0.0155f, 2.1f),
		secY(0.003f, 0.0086f, 0.0084f, -0.031f, -0.0160f, 2.1f),
		secY(0.011f, 0.0078f, 0.0076f, -0.019f, -0.0160f, 2.1f),
		secY(0.014f, 0.0058f, 0.0056f, -0.002f, -0.0162f, 2.0f)
	}, 12, fingerCol, 0.32f, 30.0f);
	addLoftZ(paddle, "右食指根", {
		secZ(0.020f, 0.0088f, 0.0086f, 0.020f, -0.020f, 2.1f),
		secZ(0.008f, 0.0090f, 0.0088f, 0.028f, -0.020f, 2.1f),
		secZ(-0.004f, 0.0088f, 0.0088f, 0.030f, -0.018f, 2.1f),
		secZ(-0.014f, 0.0084f, 0.0086f, 0.027f, -0.020f, 2.1f)
	}, 12, fingerCol, 0.32f, 30.0f);
	addLoftY(paddle, "右食指", {
		secY(-0.024f, 0.0088f, 0.0086f, 0.026f, -0.0165f, 2.1f),
		secY(-0.010f, 0.0090f, 0.0088f, 0.034f, -0.0165f, 2.1f),
		secY(0.002f, 0.0088f, 0.0086f, 0.031f, -0.0170f, 2.1f),
		secY(0.011f, 0.0080f, 0.0078f, 0.020f, -0.0170f, 2.1f),
		secY(0.016f, 0.0060f, 0.0058f, 0.004f, -0.0172f, 2.0f)
	}, 12, fingerCol, 0.32f, 30.0f);
	addLoftY(paddle, "右中指", {
		secY(0.020f, 0.0095f, 0.0085f, -0.016f, 0.018f, 2.0f),
		secY(0.040f, 0.0105f, 0.0095f, -0.024f, 0.019f, 2.0f),
		secY(0.068f, 0.0105f, 0.0095f, -0.032f, 0.0195f, 2.0f),
		secY(0.094f, 0.0095f, 0.0086f, -0.038f, 0.020f, 2.0f),
		secY(0.108f, 0.0062f, 0.0060f, -0.041f, 0.022f, 2.0f)
	}, 12, fingerCol, 0.32f, 30.0f);
	addLoftY(paddle, "右无名指", {
		secY(0.020f, 0.0092f, 0.0082f, 0.002f, 0.017f, 2.0f),
		secY(0.038f, 0.0100f, 0.0090f, 0.000f, 0.018f, 2.0f),
		secY(0.062f, 0.0100f, 0.0090f, -0.005f, 0.0185f, 2.0f),
		secY(0.084f, 0.0088f, 0.0080f, -0.009f, 0.019f, 2.0f),
		secY(0.096f, 0.0058f, 0.0058f, -0.011f, 0.021f, 2.0f)
	}, 12, fingerCol, 0.32f, 30.0f);
	addLoftY(paddle, "右小指", {
		secY(0.020f, 0.0086f, 0.0076f, 0.018f, 0.016f, 2.0f),
		secY(0.034f, 0.0092f, 0.0082f, 0.019f, 0.017f, 2.0f),
		secY(0.054f, 0.0090f, 0.0080f, 0.020f, 0.0175f, 2.0f),
		secY(0.070f, 0.0080f, 0.0074f, 0.020f, 0.018f, 2.0f),
		secY(0.080f, 0.0054f, 0.0054f, 0.019f, 0.020f, 2.0f)
	}, 12, fingerCol, 0.32f, 30.0f);

	rig.shoulder = rSh;
	rig.elbow = rEl;
	rig.wrist = rWr;
	rig.paddle = paddle;
	// 拍面中心在球拍节点局部 (0, 0.095, 0)，乘上节点缩放得到局部米数
	rig.paddleBaseScale = paddleScale;
	rig.paddleFaceLocalY = 0.095f * paddleScale;
	return rig;
}