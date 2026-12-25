// ===========================================================================
// MascotModel.cpp —— 模型展示厅：9 个动物吉祥物的建模
//
// 建模思路（程序化放样，不依赖外部模型文件）：
//   1) 身体：每个物种一组 8 个关键截面（胯 → 肚 → 胸 → 肩 → 脖子），
//      用 Catmull-Rom 插值出 18 圈光滑放样，轮廓比"土豆形"更有腰身和肩线；
//   2) 肚皮：沿同一条身体曲线贴在正面，两头收圆、中间略鼓，不再是孤零零的蛋；
//   3) 脸：眼睛 = 眼白 + 虹膜 + 瞳孔 + 两个高光点；口鼻、腮红、斑纹、
//      额纹 / 柴犬眉毛点 / 柯基白额条 / 熊猫黑眼圈 / 仓鼠腮帮都是贴面的浮雕；
//   4) 每个物种保留自己的耳朵、尾巴、毛色和一件小配饰（项圈 / 三角巾 / 围巾 / 领结）；
//   5) 骨架关节位置与动作代码约定保持一致（肩、肘、腕、髋、膝、踝、左手腕）。
// ===========================================================================
#include "Angel.h"
#include "Person.h"
#include "SceneGraph.h"
#include "Renderer.h"
#include "TriMesh.h"
#include "Meshes.h"
#include <cstdio>
#include <cmath>
#include <algorithm>

const float PERSON_SCALE = 1.35f;		// 角色整体缩放
const float SHOULDER_BASE = 10.0f;		// 持拍臂准备角度（参考值）
const float ELBOW_BASE = 60.0f;
const float WRIST_BASE = 0.0f;
int gMascotSpecies = SPECIES_CAT;

// ---------------------------------------------------------------------------
// 放样工具：secY / secZ 造截面，addLoftY / addLoftZ 生成节点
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

// 椭球（Y 轴放样成球，可拉成长条做圆耳 / 小球 / 高光）
static SceneNode* addBall(SceneNode* parent, const std::string& name,
	float cx, float cy, float cz, float rx, float ry, float rz,
	int slices, const glm::vec3& color, float spec, float shin, float rotZ = 0.0f)
{
	static const float ph[7] = { -74.0f, -52.0f, -27.0f, 0.0f, 27.0f, 52.0f, 74.0f };
	std::vector<LoftSection> s;
	for (int i = 0; i < 7; i++) {
		float r = glm::radians(ph[i]);
		float k = cosf(r);
		s.push_back(secY(cy + ry * sinf(r), rx * k, rz * k, cx, cz, 2.0f));
	}
	SceneNode* n = addLoftY(parent, name, s, slices, color, spec, shin);
	if (rotZ != 0.0f) n->rotation.z = rotZ;
	return n;
}

// 贴在表面上的椭圆浮雕（眼睛 / 腮红 / 斑纹 / 口鼻都靠它）：
//   zSurf 是贴面处的 z（角色朝 -Z，所以是负值），depth 是凸出的厚度；
//   rotZ 可以让椭圆在脸平面上倾斜（熊猫眼圈 / 眉毛用）。
static SceneNode* addDome(SceneNode* parent, const std::string& name,
	float cx, float cy, float zSurf, float rx, float ry, float depth,
	int slices, const glm::vec3& color, float spec, float shin, float rotZ = 0.0f)
{
	static const float ph[6] = { -34.0f, 0.0f, 26.0f, 48.0f, 65.0f, 78.0f };
	std::vector<LoftSection> s;
	for (int i = 0; i < 6; i++) {
		float r = glm::radians(ph[i]);
		float k = cosf(r);
		s.push_back(secZ(zSurf - depth * sinf(r), rx * k, ry * k, cx, cy, 2.05f));
	}
	SceneNode* n = addLoftZ(parent, name, s, slices, color, spec, shin);
	if (rotZ != 0.0f) n->rotation.z = rotZ;
	return n;
}

// ---------------------------------------------------------------------------
// 身体曲线的 8 个关键截面（t = 0, 1/7, ..., 1）：Catmull-Rom 插值
// ---------------------------------------------------------------------------
static const int BODY_KEYS = 8;

static float crBody(const float k[BODY_KEYS], float t)
{
	if (t <= 0.0f) return k[0];
	if (t >= 1.0f) return k[BODY_KEYS - 1];
	float x = t * (BODY_KEYS - 1);
	int i = (int)x;
	float u = x - i;
	float p0 = k[i > 0 ? i - 1 : 0];
	float p1 = k[i];
	float p2 = k[i + 1];
	float p3 = k[i + 2 < BODY_KEYS ? i + 2 : BODY_KEYS - 1];
	return 0.5f * ((2.0f * p1) + (-p0 + p2) * u
		+ (2.0f * p0 - 5.0f * p1 + 4.0f * p2 - p3) * u * u
		+ (-p0 + 3.0f * p1 - 3.0f * p2 + p3) * u * u * u);
}

static void bodyAt(const float rx[BODY_KEYS], const float rz[BODY_KEYS], float t, float& oRx, float& oRz)
{
	if (t < 0.0f) t = 0.0f;
	if (t > 1.0f) t = 1.0f;
	oRx = crBody(rx, t);
	oRz = crBody(rz, t);
}

// ---------------------------------------------------------------------------
// 每个物种的外观设定
// ---------------------------------------------------------------------------
struct Look {
	// 颜色
	glm::vec3 fur, furDark, cream, innerEar, noseCol, blushCol, irisCol, pupilCol;
	glm::vec3 bodyCol, bellyCol, legCol, lowerLegCol, footCol, toeCol, armCol, pawCol;
	glm::vec3 earCol, earTipCol, tailCol, tailTipCol, mouthCol, tongueCol;
	// 比例
	float hipY, thighLen, shinLen, hipX;
	float shoulderX, shoulderY, headY, headScale, armScale;
	float legThick, footLen, footWide, footHigh;
	// 躯干（root 坐标的上下端 + 8 个关键截面）
	float yb, yt;
	float rx[BODY_KEYS];
	float rz[BODY_KEYS];
	float bodyPower;
	// 肚皮
	float bellyT0, bellyT1, bellyW;
	// 脖子 / 头
	float neckR, bandY;
	float hRx, hRy, hRz;
	float muzzleK, eyeK;
	// 配饰：0 项圈+铃铛 1 三角巾 2 围巾 3 领结
	int accType;
	bool whiskers;
};

static Look makeLook(int sp)
{
	const glm::vec3 WHITE(0.97f, 0.96f, 0.94f);
	const glm::vec3 PINK(0.98f, 0.63f, 0.67f);
	const glm::vec3 GOLD(0.99f, 0.80f, 0.25f);
	const glm::vec3 MOUTH(0.42f, 0.17f, 0.17f);
	const glm::vec3 TONGUE(0.97f, 0.55f, 0.57f);
	const glm::vec3 DEEP(0.13f, 0.10f, 0.10f);
	(void)GOLD;

	Look L;
	L.pupilCol = DEEP;
	L.mouthCol = MOUTH;
	L.tongueCol = TONGUE;
	L.eyeK = 1.0f;
	L.muzzleK = 1.0f;
	L.whiskers = false;
	L.earTipCol = L.fur;
	L.tailTipCol = L.fur;

	if (sp == SPECIES_CAT) {
		// 橘猫：鲜亮橘色 + 奶油肚皮/口鼻/四爪 + 虎斑额纹
		L.fur = glm::vec3(0.99f, 0.61f, 0.23f);
		L.furDark = glm::vec3(0.82f, 0.42f, 0.12f);
		L.cream = glm::vec3(1.00f, 0.94f, 0.84f);
		L.innerEar = glm::vec3(1.00f, 0.68f, 0.68f);
		L.noseCol = glm::vec3(0.98f, 0.50f, 0.55f);
		L.blushCol = glm::vec3(1.00f, 0.64f, 0.48f);
		L.irisCol = glm::vec3(0.80f, 0.48f, 0.12f);
		L.bodyCol = L.fur; L.bellyCol = L.cream;
		L.legCol = L.fur; L.lowerLegCol = L.fur; L.footCol = L.cream; L.toeCol = L.cream;
		L.armCol = L.fur; L.pawCol = L.cream; L.earCol = L.fur;
		L.tailCol = L.fur; L.tailTipCol = L.cream;
		L.hipY = 0.36f; L.thighLen = 0.18f; L.shinLen = 0.18f; L.hipX = 0.085f;
		L.shoulderX = 0.190f; L.shoulderY = 0.735f; L.headY = 0.875f; L.headScale = 1.0f; L.armScale = 1.0f;
		L.legThick = 0.92f; L.footLen = 1.0f; L.footWide = 0.82f; L.footHigh = 1.0f;
		L.yb = 0.285f; L.yt = 0.795f;
		const float rx[BODY_KEYS] = { 0.070f, 0.118f, 0.152f, 0.160f, 0.158f, 0.164f, 0.178f, 0.062f };
		const float rz[BODY_KEYS] = { 0.055f, 0.085f, 0.100f, 0.104f, 0.102f, 0.102f, 0.104f, 0.052f };
		for (int i = 0; i < BODY_KEYS; i++) { L.rx[i] = rx[i]; L.rz[i] = rz[i]; }
		L.bodyPower = 2.15f;
		L.bellyT0 = 0.12f; L.bellyT1 = 0.70f; L.bellyW = 0.60f;
		L.neckR = 0.046f; L.bandY = 0.752f;
		L.hRx = 0.146f; L.hRy = 0.136f; L.hRz = 0.138f;
		L.accType = 0; L.whiskers = true;
	}
	else if (sp == SPECIES_SHIBA) {
		// 柴犬：金黄橘毛 + 奶油口鼻/胸腹/四爪 + 招牌奶油眉毛点
		L.fur = glm::vec3(0.97f, 0.63f, 0.23f);
		L.furDark = glm::vec3(0.82f, 0.46f, 0.14f);
		L.cream = glm::vec3(1.00f, 0.95f, 0.86f);
		L.innerEar = glm::vec3(0.99f, 0.88f, 0.76f);
		L.noseCol = glm::vec3(0.16f, 0.11f, 0.10f);
		L.blushCol = glm::vec3(1.00f, 0.68f, 0.46f);
		L.irisCol = glm::vec3(0.34f, 0.20f, 0.08f);
		L.bodyCol = L.fur; L.bellyCol = L.cream;
		L.legCol = L.fur; L.lowerLegCol = L.cream; L.footCol = L.cream; L.toeCol = L.cream;
		L.armCol = L.fur; L.pawCol = L.cream; L.earCol = L.fur;
		L.tailCol = L.fur; L.tailTipCol = L.cream;
		L.hipY = 0.335f; L.thighLen = 0.17f; L.shinLen = 0.165f; L.hipX = 0.090f;
		L.shoulderX = 0.205f; L.shoulderY = 0.715f; L.headY = 0.850f; L.headScale = 1.05f; L.armScale = 1.0f;
		L.legThick = 1.08f; L.footLen = 1.05f; L.footWide = 0.90f; L.footHigh = 1.02f;
		L.yb = 0.260f; L.yt = 0.775f;
		const float rx[BODY_KEYS] = { 0.080f, 0.135f, 0.172f, 0.186f, 0.182f, 0.180f, 0.182f, 0.066f };
		const float rz[BODY_KEYS] = { 0.062f, 0.098f, 0.122f, 0.130f, 0.126f, 0.120f, 0.114f, 0.054f };
		for (int i = 0; i < BODY_KEYS; i++) { L.rx[i] = rx[i]; L.rz[i] = rz[i]; }
		L.bodyPower = 2.15f;
		L.bellyT0 = 0.10f; L.bellyT1 = 0.84f; L.bellyW = 0.66f;
		L.neckR = 0.050f; L.bandY = 0.738f;
		L.hRx = 0.152f; L.hRy = 0.132f; L.hRz = 0.142f;
		L.accType = 1;
	}
	else if (sp == SPECIES_PANDA) {
		// 熊猫：白身子 + 黑耳朵/黑眼圈/黑四肢 + 黑肩带
		L.fur = glm::vec3(0.97f, 0.97f, 0.96f);
		L.furDark = glm::vec3(0.14f, 0.14f, 0.17f);
		L.cream = glm::vec3(0.97f, 0.97f, 0.96f);
		L.innerEar = glm::vec3(0.24f, 0.24f, 0.28f);
		L.noseCol = glm::vec3(0.11f, 0.10f, 0.11f);
		L.blushCol = glm::vec3(0.99f, 0.80f, 0.80f);
		L.irisCol = glm::vec3(0.14f, 0.14f, 0.17f);
		L.bodyCol = L.fur; L.bellyCol = L.fur;
		L.legCol = L.furDark; L.lowerLegCol = L.furDark; L.footCol = L.furDark; L.toeCol = L.furDark;
		L.armCol = L.furDark; L.pawCol = L.furDark; L.earCol = L.furDark;
		L.tailCol = L.furDark; L.tailTipCol = L.furDark;
		L.hipY = 0.28f; L.thighLen = 0.14f; L.shinLen = 0.14f; L.hipX = 0.095f;
		L.shoulderX = 0.200f; L.shoulderY = 0.645f; L.headY = 0.795f; L.headScale = 1.10f; L.armScale = 1.06f;
		L.legThick = 1.32f; L.footLen = 0.92f; L.footWide = 1.05f; L.footHigh = 1.15f;
		L.yb = 0.205f; L.yt = 0.705f;
		const float rx[BODY_KEYS] = { 0.085f, 0.150f, 0.192f, 0.210f, 0.212f, 0.200f, 0.186f, 0.072f };
		const float rz[BODY_KEYS] = { 0.070f, 0.118f, 0.148f, 0.160f, 0.160f, 0.148f, 0.128f, 0.060f };
		for (int i = 0; i < BODY_KEYS; i++) { L.rx[i] = rx[i]; L.rz[i] = rz[i]; }
		L.bodyPower = 2.2f;
		L.bellyT0 = 0.08f; L.bellyT1 = 0.66f; L.bellyW = 0.82f;
		L.neckR = 0.058f; L.bandY = 0.668f;
		L.hRx = 0.162f; L.hRy = 0.142f; L.hRz = 0.152f;
		L.accType = 2; L.eyeK = 1.0f;
	}
	else if (sp == SPECIES_RABBIT) {
		// 兔子：奶白毛 + 长立耳粉内耳 + 粉鼻 + 小门牙
		L.fur = glm::vec3(0.97f, 0.93f, 0.87f);
		L.furDark = glm::vec3(0.90f, 0.84f, 0.76f);
		L.cream = glm::vec3(1.00f, 0.98f, 0.95f);
		L.innerEar = glm::vec3(1.00f, 0.67f, 0.73f);
		L.noseCol = glm::vec3(0.98f, 0.52f, 0.60f);
		L.blushCol = glm::vec3(1.00f, 0.70f, 0.74f);
		L.irisCol = glm::vec3(0.30f, 0.18f, 0.14f);
		L.bodyCol = L.fur; L.bellyCol = L.cream;
		L.legCol = L.fur; L.lowerLegCol = L.fur; L.footCol = L.cream; L.toeCol = L.cream;
		L.armCol = L.fur; L.pawCol = L.cream; L.earCol = L.fur;
		L.tailCol = L.cream; L.tailTipCol = L.cream;
		L.hipY = 0.31f; L.thighLen = 0.16f; L.shinLen = 0.15f; L.hipX = 0.085f;
		L.shoulderX = 0.180f; L.shoulderY = 0.685f; L.headY = 0.825f; L.headScale = 1.07f; L.armScale = 0.96f;
		L.legThick = 1.22f; L.footLen = 1.32f; L.footWide = 0.92f; L.footHigh = 1.0f;
		L.yb = 0.235f; L.yt = 0.745f;
		const float rx[BODY_KEYS] = { 0.080f, 0.138f, 0.174f, 0.190f, 0.188f, 0.176f, 0.166f, 0.068f };
		const float rz[BODY_KEYS] = { 0.064f, 0.106f, 0.132f, 0.144f, 0.140f, 0.128f, 0.116f, 0.056f };
		for (int i = 0; i < BODY_KEYS; i++) { L.rx[i] = rx[i]; L.rz[i] = rz[i]; }
		L.bodyPower = 2.15f;
		L.bellyT0 = 0.10f; L.bellyT1 = 0.68f; L.bellyW = 0.74f;
		L.neckR = 0.046f; L.bandY = 0.708f;
		L.hRx = 0.142f; L.hRy = 0.138f; L.hRz = 0.134f;
		L.accType = 3; L.whiskers = true; L.eyeK = 1.05f; L.muzzleK = 0.85f;
	}
	else if (sp == SPECIES_PENGUIN) {
		// 企鹅：藏青身子 + 白肚皮/白脸 + 橙色扁嘴和脚
		L.fur = glm::vec3(0.17f, 0.24f, 0.42f);
		L.furDark = glm::vec3(0.11f, 0.16f, 0.30f);
		L.cream = glm::vec3(0.97f, 0.97f, 0.95f);
		L.innerEar = L.fur;
		L.noseCol = glm::vec3(0.99f, 0.58f, 0.14f);
		L.blushCol = glm::vec3(1.00f, 0.72f, 0.70f);
		L.irisCol = glm::vec3(0.16f, 0.15f, 0.18f);
		L.bodyCol = L.fur; L.bellyCol = L.cream;
		L.legCol = glm::vec3(0.99f, 0.58f, 0.13f); L.lowerLegCol = L.legCol;
		L.footCol = glm::vec3(0.99f, 0.56f, 0.12f); L.toeCol = L.footCol;
		L.armCol = L.fur; L.pawCol = L.fur; L.earCol = L.fur;
		L.tailCol = L.fur; L.tailTipCol = L.fur;
		L.hipY = 0.14f; L.thighLen = 0.07f; L.shinLen = 0.07f; L.hipX = 0.065f;
		L.shoulderX = 0.205f; L.shoulderY = 0.610f; L.headY = 0.885f; L.headScale = 1.02f; L.armScale = 0.92f;
		L.legThick = 0.72f; L.footLen = 0.95f; L.footWide = 1.18f; L.footHigh = 0.52f;
		L.yb = 0.065f; L.yt = 0.670f;
		const float rx[BODY_KEYS] = { 0.075f, 0.140f, 0.188f, 0.212f, 0.214f, 0.200f, 0.176f, 0.078f };
		const float rz[BODY_KEYS] = { 0.070f, 0.130f, 0.166f, 0.186f, 0.186f, 0.168f, 0.140f, 0.068f };
		for (int i = 0; i < BODY_KEYS; i++) { L.rx[i] = rx[i]; L.rz[i] = rz[i]; }
		L.bodyPower = 2.2f;
		L.bellyT0 = 0.08f; L.bellyT1 = 0.88f; L.bellyW = 0.82f;
		L.neckR = 0.074f; L.bandY = 0.642f;
		L.hRx = 0.136f; L.hRy = 0.132f; L.hRz = 0.136f;
		L.accType = 2; L.eyeK = 0.95f;
	}
	else if (sp == SPECIES_FOX) {
		// 狐狸：橘红毛 + 白脸颊/白胸毛/白尾尖 + 黑耳尖黑袜子
		L.fur = glm::vec3(0.99f, 0.45f, 0.14f);
		L.furDark = glm::vec3(0.80f, 0.31f, 0.08f);
		L.cream = glm::vec3(1.00f, 0.96f, 0.90f);
		L.innerEar = glm::vec3(1.00f, 0.86f, 0.80f);
		L.noseCol = glm::vec3(0.12f, 0.09f, 0.09f);
		L.blushCol = glm::vec3(1.00f, 0.60f, 0.42f);
		L.irisCol = glm::vec3(0.85f, 0.54f, 0.12f);
		L.bodyCol = L.fur; L.bellyCol = L.cream;
		L.legCol = L.fur; L.lowerLegCol = glm::vec3(0.17f, 0.12f, 0.11f);
		L.footCol = glm::vec3(0.17f, 0.12f, 0.11f); L.toeCol = L.footCol;
		L.armCol = L.fur; L.pawCol = glm::vec3(0.17f, 0.12f, 0.11f); L.earCol = L.fur;
		L.earTipCol = glm::vec3(0.17f, 0.12f, 0.11f);
		L.tailCol = L.fur; L.tailTipCol = L.cream;
		L.hipY = 0.37f; L.thighLen = 0.19f; L.shinLen = 0.19f; L.hipX = 0.080f;
		L.shoulderX = 0.180f; L.shoulderY = 0.750f; L.headY = 0.895f; L.headScale = 0.98f; L.armScale = 1.04f;
		L.legThick = 0.82f; L.footLen = 1.05f; L.footWide = 0.72f; L.footHigh = 0.88f;
		L.yb = 0.295f; L.yt = 0.810f;
		const float rx[BODY_KEYS] = { 0.066f, 0.112f, 0.142f, 0.150f, 0.146f, 0.150f, 0.160f, 0.060f };
		const float rz[BODY_KEYS] = { 0.054f, 0.082f, 0.096f, 0.100f, 0.096f, 0.094f, 0.092f, 0.052f };
		for (int i = 0; i < BODY_KEYS; i++) { L.rx[i] = rx[i]; L.rz[i] = rz[i]; }
		L.bodyPower = 2.15f;
		L.bellyT0 = 0.14f; L.bellyT1 = 0.82f; L.bellyW = 0.52f;
		L.neckR = 0.042f; L.bandY = 0.768f;
		L.hRx = 0.132f; L.hRy = 0.130f; L.hRz = 0.136f;
		L.accType = 1; L.muzzleK = 0.92f;
	}
	else if (sp == SPECIES_CORGI) {
		// 柯基：黄褐毛 + 白额条/白胸/白袜 + 大立耳短腿
		L.fur = glm::vec3(0.97f, 0.67f, 0.29f);
		L.furDark = glm::vec3(0.83f, 0.51f, 0.17f);
		L.cream = glm::vec3(1.00f, 0.96f, 0.88f);
		L.innerEar = glm::vec3(0.99f, 0.83f, 0.74f);
		L.noseCol = glm::vec3(0.15f, 0.10f, 0.09f);
		L.blushCol = glm::vec3(1.00f, 0.68f, 0.50f);
		L.irisCol = glm::vec3(0.32f, 0.19f, 0.09f);
		L.bodyCol = L.fur; L.bellyCol = L.cream;
		L.legCol = L.fur; L.lowerLegCol = L.cream; L.footCol = L.cream; L.toeCol = L.cream;
		L.armCol = L.fur; L.pawCol = L.cream; L.earCol = L.fur;
		L.tailCol = L.fur; L.tailTipCol = L.cream;
		L.hipY = 0.25f; L.thighLen = 0.105f; L.shinLen = 0.105f; L.hipX = 0.085f;
		L.shoulderX = 0.200f; L.shoulderY = 0.600f; L.headY = 0.790f; L.headScale = 1.08f; L.armScale = 0.76f;
		L.legThick = 1.25f; L.footLen = 1.08f; L.footWide = 1.0f; L.footHigh = 0.95f;
		L.yb = 0.175f; L.yt = 0.660f;
		const float rx[BODY_KEYS] = { 0.082f, 0.140f, 0.176f, 0.188f, 0.184f, 0.176f, 0.172f, 0.068f };
		const float rz[BODY_KEYS] = { 0.066f, 0.104f, 0.126f, 0.132f, 0.128f, 0.118f, 0.110f, 0.056f };
		for (int i = 0; i < BODY_KEYS; i++) { L.rx[i] = rx[i]; L.rz[i] = rz[i]; }
		L.bodyPower = 2.15f;
		L.bellyT0 = 0.10f; L.bellyT1 = 0.86f; L.bellyW = 0.68f;
		L.neckR = 0.054f; L.bandY = 0.622f;
		L.hRx = 0.152f; L.hRy = 0.134f; L.hRz = 0.142f;
		L.accType = 1;
	}
	else if (sp == SPECIES_HAMSTER) {
		// 仓鼠：奶黄金毛 + 白肚皮/大白腮帮 + 粉鼻粉爪 + 小圆耳
		L.fur = glm::vec3(0.99f, 0.79f, 0.43f);
		L.furDark = glm::vec3(0.91f, 0.63f, 0.27f);
		L.cream = glm::vec3(1.00f, 0.97f, 0.90f);
		L.innerEar = glm::vec3(1.00f, 0.72f, 0.72f);
		L.noseCol = glm::vec3(0.98f, 0.55f, 0.60f);
		L.blushCol = glm::vec3(1.00f, 0.70f, 0.62f);
		L.irisCol = glm::vec3(0.22f, 0.12f, 0.07f);
		L.bodyCol = L.fur; L.bellyCol = L.cream;
		L.legCol = L.fur; L.lowerLegCol = L.fur;
		L.footCol = glm::vec3(0.99f, 0.72f, 0.69f); L.toeCol = L.footCol;
		L.armCol = L.fur; L.pawCol = glm::vec3(0.99f, 0.72f, 0.69f); L.earCol = L.fur;
		L.tailCol = glm::vec3(0.99f, 0.72f, 0.69f); L.tailTipCol = L.tailCol;
		L.hipY = 0.16f; L.thighLen = 0.075f; L.shinLen = 0.07f; L.hipX = 0.085f;
		L.shoulderX = 0.190f; L.shoulderY = 0.480f; L.headY = 0.660f; L.headScale = 1.10f; L.armScale = 0.60f;
		L.legThick = 0.95f; L.footLen = 0.78f; L.footWide = 0.85f; L.footHigh = 0.72f;
		L.yb = 0.085f; L.yt = 0.540f;
		const float rx[BODY_KEYS] = { 0.075f, 0.140f, 0.188f, 0.214f, 0.214f, 0.196f, 0.172f, 0.072f };
		const float rz[BODY_KEYS] = { 0.066f, 0.122f, 0.162f, 0.186f, 0.186f, 0.166f, 0.140f, 0.062f };
		for (int i = 0; i < BODY_KEYS; i++) { L.rx[i] = rx[i]; L.rz[i] = rz[i]; }
		L.bodyPower = 2.2f;
		L.bellyT0 = 0.06f; L.bellyT1 = 0.64f; L.bellyW = 0.80f;
		L.neckR = 0.050f; L.bandY = 0.502f;
		L.hRx = 0.160f; L.hRy = 0.140f; L.hRz = 0.148f;
		L.accType = 3; L.muzzleK = 0.9f;
	}
	else { // SPECIES_BEAR
		// 小熊：焦糖棕毛 + 浅棕大口鼻和大肚皮 + 圆耳朵
		L.fur = glm::vec3(0.73f, 0.47f, 0.25f);
		L.furDark = glm::vec3(0.58f, 0.35f, 0.17f);
		L.cream = glm::vec3(0.95f, 0.83f, 0.65f);
		L.innerEar = glm::vec3(0.86f, 0.63f, 0.44f);
		L.noseCol = glm::vec3(0.14f, 0.09f, 0.08f);
		L.blushCol = glm::vec3(0.90f, 0.58f, 0.38f);
		L.irisCol = glm::vec3(0.28f, 0.16f, 0.07f);
		L.bodyCol = L.fur; L.bellyCol = L.cream;
		L.legCol = L.furDark; L.lowerLegCol = L.furDark; L.footCol = L.furDark; L.toeCol = L.furDark;
		L.armCol = L.fur; L.pawCol = L.furDark; L.earCol = L.fur;
		L.tailCol = L.furDark; L.tailTipCol = L.furDark;
		L.hipY = 0.30f; L.thighLen = 0.15f; L.shinLen = 0.15f; L.hipX = 0.095f;
		L.shoulderX = 0.210f; L.shoulderY = 0.670f; L.headY = 0.830f; L.headScale = 1.10f; L.armScale = 1.04f;
		L.legThick = 1.35f; L.footLen = 0.98f; L.footWide = 1.05f; L.footHigh = 1.10f;
		L.yb = 0.225f; L.yt = 0.730f;
		const float rx[BODY_KEYS] = { 0.088f, 0.150f, 0.186f, 0.200f, 0.196f, 0.188f, 0.184f, 0.072f };
		const float rz[BODY_KEYS] = { 0.074f, 0.120f, 0.148f, 0.156f, 0.152f, 0.140f, 0.126f, 0.060f };
		for (int i = 0; i < BODY_KEYS; i++) { L.rx[i] = rx[i]; L.rz[i] = rz[i]; }
		L.bodyPower = 2.2f;
		L.bellyT0 = 0.10f; L.bellyT1 = 0.66f; L.bellyW = 0.76f;
		L.neckR = 0.054f; L.bandY = 0.692f;
		L.hRx = 0.154f; L.hRy = 0.142f; L.hRz = 0.146f;
		L.accType = 2; L.muzzleK = 1.12f; L.eyeK = 0.94f;
	}
	return L;
}

// ---------------------------------------------------------------------------
// 躯干：光滑放样身体 + 肚皮 + （熊猫）黑肩带
// ---------------------------------------------------------------------------
static SceneNode* buildTorso(SceneNode* torso, const Look& L, float baseY)
{
	float yb = L.yb - baseY;
	float yt = L.yt - baseY;

	// 身体
	{
		std::vector<LoftSection> s;
		const int N = 18;
		for (int i = 0; i <= N; i++) {
			float t = (float)i / N;
			float a, b;
			bodyAt(L.rx, L.rz, t, a, b);
			s.push_back(secY(yb + (yt - yb) * t, a, b, 0.0f, 0.0f, L.bodyPower));
		}
		addLoftY(torso, "身体", s, 30, L.bodyCol, 0.24f, 28.0f);
	}

	// 肚皮：贴在身体正面的椭圆毛色，两头收圆
	{
		std::vector<LoftSection> s;
		const int N = 14;
		for (int i = 0; i <= N; i++) {
			float u = (float)i / N;
			float t = L.bellyT0 + (L.bellyT1 - L.bellyT0) * u;
			float a, b;
			bodyAt(L.rx, L.rz, t, a, b);
			float w = powf(fmaxf(sinf(u * 3.14159265f), 0.0f), 0.58f);
			// 上窄下宽一点点，像真的肚皮毛分布
			float bias = 0.90f + 0.14f * (1.0f - u);
			float thick = 0.016f * (0.35f + 0.65f * w);
			s.push_back(secY(yb + (yt - yb) * t, a * L.bellyW * w * bias, thick, 0.0f, -(b - 0.004f), 2.1f));
		}
		addLoftY(torso, "肚皮", s, 26, L.bellyCol, 0.20f, 24.0f);
	}

	// 熊猫：黑色肩带（从胸口绕到肩背的一圈毛色）
	if (gMascotSpecies == SPECIES_PANDA) {
		std::vector<LoftSection> s;
		const int N = 10;
		for (int i = 0; i <= N; i++) {
			float u = (float)i / N;
			float t = 0.58f + (0.92f - 0.58f) * u;
			float a, b;
			bodyAt(L.rx, L.rz, t, a, b);
			float bulge = 1.0f + 0.022f * sinf(u * 3.14159265f);
			s.push_back(secY(yb + (yt - yb) * t, a * bulge, b * bulge, 0.0f, 0.0f, L.bodyPower));
		}
		addLoftY(torso, "黑肩带", s, 30, L.furDark, 0.24f, 28.0f);
	}
	return torso;
}

// ---------------------------------------------------------------------------
// 尾巴（挂在躯干上，坐标是 torso 局部：root 坐标 - 0.57）
// ---------------------------------------------------------------------------
static void buildTail(SceneNode* torso, int sp, const Look& L)
{
	if (sp == SPECIES_CAT) {
		// 细长竖起的虎斑尾，尾尖奶油色
		addLoftY(torso, "猫尾", {
			secY(-0.215f, 0.026f, 0.028f, 0.0f, 0.080f, 2.1f),
			secY(-0.160f, 0.030f, 0.032f, 0.0f, 0.140f, 2.1f),
			secY(-0.075f, 0.030f, 0.031f, 0.0f, 0.172f, 2.1f),
			secY(0.030f, 0.028f, 0.029f, 0.0f, 0.186f, 2.1f),
			secY(0.125f, 0.026f, 0.026f, 0.0f, 0.184f, 2.1f),
			secY(0.175f, 0.024f, 0.024f, 0.0f, 0.174f, 2.1f)
		}, 16, L.tailCol, 0.24f, 26.0f);
		addLoftY(torso, "猫尾尖", {
			secY(0.165f, 0.025f, 0.025f, 0.0f, 0.176f, 2.1f),
			secY(0.205f, 0.024f, 0.024f, 0.0f, 0.164f, 2.1f),
			secY(0.235f, 0.018f, 0.018f, 0.0f, 0.146f, 2.0f),
			secY(0.252f, 0.008f, 0.008f, 0.0f, 0.132f, 2.0f)
		}, 16, L.tailTipCol, 0.24f, 26.0f);
	}
	else if (sp == SPECIES_SHIBA) {
		// 柴犬：粗粗的卷尾，卷在背上，尾尖奶油色
		addLoftY(torso, "柴犬卷尾", {
			secY(-0.200f, 0.042f, 0.044f, 0.0f, 0.105f, 2.1f),
			secY(-0.110f, 0.050f, 0.052f, 0.0f, 0.165f, 2.1f),
			secY(-0.005f, 0.054f, 0.054f, 0.0f, 0.200f, 2.1f),
			secY(0.090f, 0.048f, 0.048f, 0.0f, 0.196f, 2.1f),
			secY(0.155f, 0.038f, 0.038f, 0.0f, 0.160f, 2.1f),
			secY(0.180f, 0.032f, 0.032f, 0.0f, 0.112f, 2.1f)
		}, 18, L.tailCol, 0.24f, 26.0f);
		addLoftY(torso, "柴犬尾尖", {
			secY(0.170f, 0.033f, 0.033f, 0.0f, 0.130f, 2.1f),
			secY(0.186f, 0.030f, 0.030f, 0.0f, 0.088f, 2.1f),
			secY(0.178f, 0.022f, 0.022f, 0.0f, 0.055f, 2.0f),
			secY(0.158f, 0.010f, 0.010f, 0.0f, 0.040f, 2.0f)
		}, 16, L.tailTipCol, 0.24f, 26.0f);
	}
	else if (sp == SPECIES_PANDA) {
		addBall(torso, "熊猫尾", 0.0f, -0.335f, 0.132f, 0.036f, 0.036f, 0.030f, 14, L.tailCol, 0.24f, 24.0f);
	}
	else if (sp == SPECIES_RABBIT) {
		// 兔子：毛茸茸的圆球尾
		addBall(torso, "兔尾", 0.0f, -0.315f, 0.130f, 0.052f, 0.050f, 0.046f, 16, L.tailCol, 0.22f, 22.0f);
		addBall(torso, "兔尾上", 0.0f, -0.275f, 0.118f, 0.036f, 0.032f, 0.034f, 14, L.tailCol, 0.22f, 22.0f);
	}
	else if (sp == SPECIES_PENGUIN) {
		// 企鹅：短小的尾椎
		addLoftY(torso, "企鹅尾", {
			secY(-0.470f, 0.034f, 0.030f, 0.0f, 0.165f, 2.1f),
			secY(-0.425f, 0.042f, 0.036f, 0.0f, 0.190f, 2.1f),
			secY(-0.380f, 0.030f, 0.026f, 0.0f, 0.185f, 2.0f)
		}, 14, L.tailCol, 0.24f, 24.0f);
	}
	else if (sp == SPECIES_FOX) {
		// 狐狸：又大又蓬的尾巴，斜向上翘，白色尾尖
		addLoftY(torso, "狐尾", {
			secY(-0.215f, 0.038f, 0.040f, 0.0f, 0.105f, 2.1f),
			secY(-0.130f, 0.052f, 0.054f, 0.0f, 0.170f, 2.1f),
			secY(-0.025f, 0.064f, 0.066f, 0.0f, 0.225f, 2.1f),
			secY(0.085f, 0.068f, 0.070f, 0.0f, 0.255f, 2.1f),
			secY(0.185f, 0.058f, 0.060f, 0.0f, 0.262f, 2.1f),
			secY(0.250f, 0.044f, 0.046f, 0.0f, 0.250f, 2.1f)
		}, 20, L.tailCol, 0.24f, 26.0f);
		addLoftY(torso, "狐尾白尖", {
			secY(0.225f, 0.050f, 0.052f, 0.0f, 0.256f, 2.1f),
			secY(0.285f, 0.044f, 0.046f, 0.0f, 0.238f, 2.1f),
			secY(0.335f, 0.030f, 0.032f, 0.0f, 0.210f, 2.0f),
			secY(0.365f, 0.012f, 0.012f, 0.0f, 0.186f, 2.0f)
		}, 18, L.tailTipCol, 0.24f, 26.0f);
	}
	else if (sp == SPECIES_CORGI) {
		// 柯基：圆圆的小短尾
		addBall(torso, "柯基短尾", 0.0f, -0.360f, 0.118f, 0.042f, 0.044f, 0.038f, 14, L.tailCol, 0.22f, 22.0f);
		addBall(torso, "柯基尾尖", 0.0f, -0.335f, 0.132f, 0.028f, 0.026f, 0.026f, 12, L.tailTipCol, 0.22f, 22.0f);
	}
	else if (sp == SPECIES_HAMSTER) {
		addBall(torso, "仓鼠尾", 0.0f, -0.440f, 0.150f, 0.024f, 0.022f, 0.020f, 12, L.tailCol, 0.25f, 24.0f);
	}
	else { // BEAR
		addBall(torso, "小熊尾", 0.0f, -0.300f, 0.132f, 0.040f, 0.040f, 0.034f, 14, L.tailCol, 0.24f, 24.0f);
	}
}

// ---------------------------------------------------------------------------
// 小配饰（挂在 root 上，坐标为 root 局部）。返回需要登记换色的节点：
//   band / flap / 领结都登记，铃铛 / 扣子不登记。
// ---------------------------------------------------------------------------
static void buildAccessory(PersonRig& rig, const Look& L, int sp,
	const glm::vec3& kit, std::vector<PersonBodyPart>& reg)
{
	(void)sp;
	SceneNode* root = rig.root;
	float yBand = L.bandY;
	float nr = L.neckR;

	// 把 root 坐标下的 y 换算成躯干曲线上的前后深度
	float yb = L.yb, yt = L.yt;
	auto frontZ = [&](float absY, float x) -> float {
		float t = (absY - yb) / (yt - yb);
		float a, b;
		bodyAt(L.rx, L.rz, t, a, b);
		float fx = fabsf(x) / fmaxf(a, 0.001f);
		if (fx > 0.999f) fx = 0.999f;
		float k = 1.0f - powf(fx, L.bodyPower);
		if (k < 0.0f) k = 0.0f;
		float z = b * powf(k, 1.0f / L.bodyPower);
		return -z;
	};
	auto bodyRzAt = [&](float absY) -> float {
		float t = (absY - yb) / (yt - yb);
		float a, b;
		bodyAt(L.rx, L.rz, t, a, b);
		return b;
	};

	// 脖子上的环
	{
		float by = yBand;
		float r = nr * 1.42f, d = nr * 1.30f;
		SceneNode* band = addLoftY(root, "颈环", {
			secY(by - 0.020f, r * 0.90f, d * 0.90f, 0.0f, 0.006f, 2.2f),
			secY(by - 0.008f, r * 1.00f, d * 1.00f, 0.0f, 0.006f, 2.2f),
			secY(by + 0.010f, r * 1.00f, d * 1.00f, 0.0f, 0.006f, 2.2f),
			secY(by + 0.022f, r * 0.88f, d * 0.88f, 0.0f, 0.006f, 2.1f)
		}, 24, kit, 0.22f, 26.0f);
		reg.push_back({ band, 1.0f });
	}

	if (L.accType == 0) {
		// 项圈 + 金色铃铛
		float bz = -(bodyRzAt(yBand) + 0.018f);
		addBall(root, "铃铛", 0.0f, yBand - 0.036f, bz - 0.020f, 0.026f, 0.026f, 0.022f, 16, glm::vec3(0.99f, 0.80f, 0.25f), 0.55f, 60.0f);
		addBall(root, "铃铛孔", 0.0f, yBand - 0.045f, bz - 0.040f, 0.007f, 0.005f, 0.004f, 10, glm::vec3(0.35f, 0.24f, 0.08f), 0.2f, 16.0f);
	}
	else if (L.accType == 1) {
		// 三角巾：垂在胸口的小三角
		float w = nr * 1.75f;
		float y0 = yBand - 0.012f;
		std::vector<LoftSection> s;
		const int N = 8;
		for (int i = 0; i <= N; i++) {
			float u = (float)i / N;
			float y = y0 - 0.125f * u;
			float halfW = w * (1.0f - u) * (1.0f - u * 0.35f) + 0.008f * u;
			float thick = 0.016f * (1.0f - 0.45f * u);
			float cz = frontZ(y, 0.0f) - 0.004f + 0.012f * u;
			s.push_back(secY(y, halfW, thick, 0.0f, cz, 2.15f));
		}
		SceneNode* flap = addLoftY(root, "三角巾", s, 24, kit, 0.22f, 26.0f);
		reg.push_back({ flap, 1.0f });
	}
	else if (L.accType == 2) {
		// 围巾：一类是颈环 + 垂在左胸的围巾尾巴
		float x = -nr * 1.05f;
		float y0 = yBand - 0.012f;
		std::vector<LoftSection> s;
		const int N = 8;
		for (int i = 0; i <= N; i++) {
			float u = (float)i / N;
			float y = y0 - 0.155f * u;
			float xx = x - 0.018f * u;				// 尾巴稍微往左飘
			float halfW = 0.030f + 0.008f * u;
			float thick = 0.014f;
			float cz = frontZ(y, xx) - 0.004f + 0.010f * u;
			s.push_back(secY(y, halfW, thick, xx, cz, 2.15f));
		}
		SceneNode* tail = addLoftY(root, "围巾尾", s, 20, kit, 0.22f, 26.0f);
		reg.push_back({ tail, 0.88f });
	}
	else {
		// 领结：左右两片 + 中间结扣
		float y = yBand - 0.040f;
		float z0 = frontZ(y, 0.0f) - 0.010f;
		SceneNode* wl = addBall(root, "领结左", -0.046f, y, z0, 0.046f, 0.032f, 0.018f, 18, kit, 0.22f, 26.0f, 14.0f);
		SceneNode* wr = addBall(root, "领结右", 0.046f, y, z0, 0.046f, 0.032f, 0.018f, 18, kit, 0.22f, 26.0f, -14.0f);
		addBall(root, "领结扣", 0.0f, y, z0 - 0.010f, 0.021f, 0.022f, 0.018f, 14, kit * 0.78f, 0.26f, 30.0f);
		reg.push_back({ wl, 1.0f });
		reg.push_back({ wr, 1.0f });
	}
}

// ---------------------------------------------------------------------------
// 脑袋：头球 + 物种耳朵 + 脸（眼圈 / 腮红 / 口鼻 / 嘴 / 斑纹）+ 共用眼睛
// ---------------------------------------------------------------------------
static void buildHead(SceneNode* head, int sp, const Look& L)
{
	const float cy0 = 0.012f;

	// 头的椭球
	if (sp == SPECIES_PENGUIN) addBall(head, "头", 0.0f, cy0, 0.0f, L.hRx, L.hRy, L.hRz, 30, L.fur, 0.24f, 28.0f);
	else addBall(head, "头", 0.0f, cy0, 0.0f, L.hRx, L.hRy, L.hRz, 30, L.fur, 0.24f, 28.0f);

	// 头部表面某点的 z（朝前为负）
	auto headSurfZ = [&](float x, float y) -> float {
		float ax = x / L.hRx;
		float ay = (y - cy0) / L.hRy;
		float k = 1.0f - ax * ax - ay * ay;
		if (k < 0.0f) k = 0.0f;
		return -L.hRz * sqrtf(k);
	};

	// ---------------- 耳朵 ----------------
	for (int s = 0; s < 2; s++) {
		float sgn = (s == 0) ? -1.0f : 1.0f;
		std::string side = (s == 0) ? "左" : "右";

		if (sp == SPECIES_CAT) {
			addLoftY(head, side + "猫耳", {
				secY(0.074f, 0.048f, 0.036f, sgn * 0.082f, 0.006f, 2.0f),
				secY(0.106f, 0.045f, 0.034f, sgn * 0.087f, 0.006f, 2.0f),
				secY(0.142f, 0.034f, 0.026f, sgn * 0.093f, 0.006f, 2.0f),
				secY(0.176f, 0.020f, 0.016f, sgn * 0.098f, 0.006f, 2.0f),
				secY(0.200f, 0.006f, 0.005f, sgn * 0.102f, 0.006f, 2.0f)
			}, 16, L.earCol, 0.22f, 28.0f);
			addLoftY(head, side + "猫耳内", {
				secY(0.090f, 0.028f, 0.010f, sgn * 0.085f, -0.020f, 2.0f),
				secY(0.122f, 0.026f, 0.009f, sgn * 0.090f, -0.019f, 2.0f),
				secY(0.154f, 0.017f, 0.007f, sgn * 0.095f, -0.017f, 2.0f),
				secY(0.180f, 0.006f, 0.003f, sgn * 0.099f, -0.015f, 2.0f)
			}, 12, L.innerEar, 0.18f, 24.0f);
		}
		else if (sp == SPECIES_SHIBA) {
			addLoftY(head, side + "柴犬耳", {
				secY(0.076f, 0.052f, 0.038f, sgn * 0.086f, 0.008f, 2.0f),
				secY(0.110f, 0.048f, 0.035f, sgn * 0.092f, 0.008f, 2.0f),
				secY(0.148f, 0.036f, 0.026f, sgn * 0.098f, 0.008f, 2.0f),
				secY(0.184f, 0.020f, 0.015f, sgn * 0.103f, 0.008f, 2.0f),
				secY(0.206f, 0.006f, 0.005f, sgn * 0.106f, 0.008f, 2.0f)
			}, 16, L.earCol, 0.22f, 28.0f);
			addLoftY(head, side + "柴犬耳内", {
				secY(0.092f, 0.030f, 0.010f, sgn * 0.089f, -0.020f, 2.0f),
				secY(0.126f, 0.027f, 0.009f, sgn * 0.095f, -0.019f, 2.0f),
				secY(0.160f, 0.018f, 0.007f, sgn * 0.100f, -0.017f, 2.0f),
				secY(0.188f, 0.006f, 0.003f, sgn * 0.103f, -0.015f, 2.0f)
			}, 12, L.innerEar, 0.18f, 24.0f);
		}
		else if (sp == SPECIES_PANDA) {
			addBall(head, side + "熊猫耳", sgn * 0.116f, 0.126f, 0.010f, 0.058f, 0.058f, 0.040f, 18, L.earCol, 0.22f, 26.0f);
		}
		else if (sp == SPECIES_RABBIT) {
			addLoftY(head, side + "兔耳", {
				secY(0.082f, 0.036f, 0.028f, sgn * 0.070f, 0.002f, 2.0f),
				secY(0.112f, 0.040f, 0.030f, sgn * 0.074f, 0.000f, 2.0f),
				secY(0.155f, 0.042f, 0.029f, sgn * 0.079f, -0.002f, 2.0f),
				secY(0.200f, 0.039f, 0.026f, sgn * 0.084f, -0.003f, 2.0f),
				secY(0.246f, 0.033f, 0.021f, sgn * 0.090f, -0.004f, 2.0f),
				secY(0.284f, 0.022f, 0.014f, sgn * 0.095f, -0.004f, 2.0f),
				secY(0.306f, 0.011f, 0.007f, sgn * 0.098f, -0.004f, 2.0f),
				secY(0.318f, 0.003f, 0.003f, sgn * 0.100f, -0.004f, 2.0f)
			}, 16, L.earCol, 0.22f, 28.0f);
			addLoftY(head, side + "兔耳内", {
				secY(0.102f, 0.023f, 0.008f, sgn * 0.073f, -0.027f, 2.0f),
				secY(0.130f, 0.026f, 0.009f, sgn * 0.077f, -0.026f, 2.0f),
				secY(0.175f, 0.025f, 0.008f, sgn * 0.082f, -0.025f, 2.0f),
				secY(0.220f, 0.021f, 0.007f, sgn * 0.087f, -0.024f, 2.0f),
				secY(0.258f, 0.015f, 0.005f, sgn * 0.091f, -0.023f, 2.0f),
				secY(0.288f, 0.007f, 0.003f, sgn * 0.095f, -0.022f, 2.0f)
			}, 12, L.innerEar, 0.18f, 24.0f);
		}
		else if (sp == SPECIES_FOX) {
			addLoftY(head, side + "狐耳", {
				secY(0.072f, 0.060f, 0.044f, sgn * 0.086f, 0.004f, 2.0f),
				secY(0.106f, 0.054f, 0.040f, sgn * 0.095f, 0.004f, 2.0f),
				secY(0.148f, 0.043f, 0.031f, sgn * 0.106f, 0.004f, 2.0f),
				secY(0.190f, 0.030f, 0.022f, sgn * 0.116f, 0.004f, 2.0f),
				secY(0.228f, 0.015f, 0.011f, sgn * 0.124f, 0.004f, 2.0f),
				secY(0.250f, 0.004f, 0.004f, sgn * 0.127f, 0.004f, 2.0f)
			}, 14, L.earCol, 0.22f, 28.0f);
			addLoftY(head, side + "狐耳尖", {
				secY(0.200f, 0.025f, 0.019f, sgn * 0.119f, 0.004f, 2.0f),
				secY(0.226f, 0.017f, 0.013f, sgn * 0.124f, 0.004f, 2.0f),
				secY(0.252f, 0.005f, 0.005f, sgn * 0.127f, 0.004f, 2.0f)
			}, 12, L.earTipCol, 0.22f, 28.0f);
			addLoftY(head, side + "狐耳内", {
				secY(0.092f, 0.034f, 0.012f, sgn * 0.090f, -0.030f, 2.0f),
				secY(0.126f, 0.026f, 0.010f, sgn * 0.100f, -0.029f, 2.0f),
				secY(0.162f, 0.016f, 0.006f, sgn * 0.111f, -0.026f, 2.0f),
				secY(0.194f, 0.006f, 0.003f, sgn * 0.119f, -0.023f, 2.0f)
			}, 12, L.innerEar, 0.18f, 24.0f);
		}
		else if (sp == SPECIES_CORGI) {
			addLoftY(head, side + "柯基耳", {
				secY(0.076f, 0.072f, 0.050f, sgn * 0.100f, 0.004f, 2.1f),
				secY(0.102f, 0.076f, 0.054f, sgn * 0.107f, 0.004f, 2.1f),
				secY(0.132f, 0.073f, 0.051f, sgn * 0.113f, 0.004f, 2.1f),
				secY(0.166f, 0.062f, 0.044f, sgn * 0.118f, 0.004f, 2.1f),
				secY(0.198f, 0.046f, 0.034f, sgn * 0.120f, 0.004f, 2.0f),
				secY(0.220f, 0.026f, 0.020f, sgn * 0.121f, 0.004f, 2.0f),
				secY(0.230f, 0.008f, 0.007f, sgn * 0.121f, 0.004f, 2.0f)
			}, 16, L.earCol, 0.22f, 28.0f);
			addLoftY(head, side + "柯基耳内", {
				secY(0.096f, 0.036f, 0.012f, sgn * 0.103f, -0.033f, 2.0f),
				secY(0.128f, 0.034f, 0.011f, sgn * 0.109f, -0.033f, 2.0f),
				secY(0.163f, 0.025f, 0.009f, sgn * 0.114f, -0.031f, 2.0f),
				secY(0.194f, 0.012f, 0.006f, sgn * 0.118f, -0.027f, 2.0f)
			}, 12, L.innerEar, 0.18f, 24.0f);
		}
		else if (sp == SPECIES_HAMSTER) {
			addLoftY(head, side + "仓鼠耳", {
				secY(0.092f, 0.032f, 0.028f, sgn * 0.108f, 0.006f, 2.1f),
				secY(0.110f, 0.042f, 0.036f, sgn * 0.115f, 0.006f, 2.1f),
				secY(0.132f, 0.040f, 0.034f, sgn * 0.119f, 0.006f, 2.1f),
				secY(0.150f, 0.028f, 0.024f, sgn * 0.120f, 0.006f, 2.0f),
				secY(0.158f, 0.010f, 0.010f, sgn * 0.120f, 0.006f, 2.0f)
			}, 14, L.earCol, 0.22f, 28.0f);
			addLoftY(head, side + "仓鼠耳内", {
				secY(0.110f, 0.022f, 0.010f, sgn * 0.113f, -0.024f, 2.0f),
				secY(0.128f, 0.022f, 0.010f, sgn * 0.117f, -0.024f, 2.0f),
				secY(0.144f, 0.012f, 0.007f, sgn * 0.119f, -0.022f, 2.0f),
				secY(0.154f, 0.004f, 0.003f, sgn * 0.119f, -0.020f, 2.0f)
			}, 12, L.innerEar, 0.18f, 24.0f);
		}
		else if (sp == SPECIES_BEAR) {
			addLoftY(head, side + "小熊耳", {
				secY(0.090f, 0.048f, 0.040f, sgn * 0.104f, 0.004f, 2.1f),
				secY(0.110f, 0.056f, 0.046f, sgn * 0.110f, 0.004f, 2.1f),
				secY(0.136f, 0.054f, 0.044f, sgn * 0.114f, 0.004f, 2.1f),
				secY(0.158f, 0.044f, 0.036f, sgn * 0.115f, 0.004f, 2.1f),
				secY(0.174f, 0.030f, 0.024f, sgn * 0.115f, 0.004f, 2.0f),
				secY(0.184f, 0.010f, 0.010f, sgn * 0.115f, 0.004f, 2.0f)
			}, 16, L.earCol, 0.22f, 28.0f);
			addLoftY(head, side + "小熊耳内", {
				secY(0.104f, 0.030f, 0.014f, sgn * 0.109f, -0.030f, 2.0f),
				secY(0.128f, 0.030f, 0.014f, sgn * 0.112f, -0.030f, 2.0f),
				secY(0.152f, 0.022f, 0.010f, sgn * 0.114f, -0.026f, 2.0f),
				secY(0.170f, 0.010f, 0.006f, sgn * 0.114f, -0.022f, 2.0f)
			}, 12, L.innerEar, 0.18f, 24.0f);
		}
	}

	// ---------------- 物种毛色花纹（腮帮 / 额纹 / 白额条 / 黑眼圈） ----------------
	float faceZ = headSurfZ(0.0f, cy0);

	if (sp == SPECIES_PANDA) {
		// 黑眼圈（斜着贴的椭圆），眼睛再画在眼圈上面
		for (int s = 0; s < 2; s++) {
			float sgn = (s == 0) ? -1.0f : 1.0f;
			float cx = sgn * L.hRx * 0.40f;
			float cy = cy0 + L.hRy * 0.16f;
			float zs = headSurfZ(cx, cy);
			addDome(head, (s == 0) ? "左黑眼圈" : "右黑眼圈", cx, cy, zs - 0.002f,
				0.047f, 0.060f, 0.012f, 20, L.furDark, 0.22f, 26.0f, -sgn * 16.0f);
		}
	}
	else if (sp == SPECIES_SHIBA) {
		// 奶油眉毛点 + 奶油脸颊
		for (int s = 0; s < 2; s++) {
			float sgn = (s == 0) ? -1.0f : 1.0f;
			float bx = sgn * L.hRx * 0.38f;
			float by = cy0 + L.hRy * 0.52f;
			addDome(head, (s == 0) ? "左柴眉" : "右柴眉", bx, by, headSurfZ(bx, by) - 0.001f,
				0.019f, 0.012f, 0.007f, 14, L.cream, 0.2f, 22.0f, -sgn * 10.0f);
			float cx = sgn * L.hRx * 0.64f;
			float cy = cy0 - L.hRy * 0.30f;
			addDome(head, (s == 0) ? "左柴脸颊" : "右柴脸颊", cx, cy, headSurfZ(cx, cy) - 0.004f,
				0.050f, 0.044f, 0.022f, 20, L.cream, 0.2f, 24.0f);
		}
	}
	else if (sp == SPECIES_CAT) {
		// 额头三道虎斑纹 + 小奶油脸颊
		for (int i = -1; i <= 1; i++) {
			float cx = i * 0.030f;
			float cy = cy0 + L.hRy * 0.70f;
			addDome(head, "猫额纹", cx, cy, headSurfZ(cx, cy) - 0.001f,
				0.010f, 0.026f - 0.004f * fabsf((float)i), 0.008f, 12, L.furDark, 0.2f, 24.0f);
		}
		for (int s = 0; s < 2; s++) {
			float sgn = (s == 0) ? -1.0f : 1.0f;
			float cx = sgn * L.hRx * 0.64f;
			float cy = cy0 - L.hRy * 0.34f;
			addDome(head, (s == 0) ? "左猫脸颊" : "右猫脸颊", cx, cy, headSurfZ(cx, cy) - 0.003f,
				0.034f, 0.030f, 0.014f, 18, L.cream, 0.2f, 24.0f);
		}
	}
	else if (sp == SPECIES_FOX) {
		// 蓬松的白脸颊
		for (int s = 0; s < 2; s++) {
			float sgn = (s == 0) ? -1.0f : 1.0f;
			float cx = sgn * L.hRx * 0.62f;
			float cy = cy0 - L.hRy * 0.30f;
			addDome(head, (s == 0) ? "左狐脸颊" : "右狐脸颊", cx, cy, headSurfZ(cx, cy) - 0.004f,
				0.050f, 0.044f, 0.024f, 20, L.cream, 0.2f, 24.0f);
		}
	}
	else if (sp == SPECIES_CORGI) {
		// 白额条 + 白脸颊 + 奶油眉点
		for (int i = 0; i <= 4; i++) {
			float u = (float)i / 4.0f;
			float cy = cy0 + L.hRy * (0.20f + 0.55f * u);
			float w = 0.030f * sinf((0.25f + 0.75f * u) * 3.14159265f * 0.82f);
			addDome(head, "柯基白额条", 0.0f, cy, headSurfZ(0.0f, cy) - 0.001f,
				fmaxf(w, 0.010f), 0.024f, 0.009f, 14, L.cream, 0.2f, 24.0f);
		}
		for (int s = 0; s < 2; s++) {
			float sgn = (s == 0) ? -1.0f : 1.0f;
			float bx = sgn * L.hRx * 0.38f;
			float by = cy0 + L.hRy * 0.50f;
			addDome(head, (s == 0) ? "左柯基眉" : "右柯基眉", bx, by, headSurfZ(bx, by) - 0.001f,
				0.017f, 0.011f, 0.006f, 12, L.cream, 0.2f, 22.0f, -sgn * 10.0f);
			float cx = sgn * L.hRx * 0.66f;
			float cy = cy0 - L.hRy * 0.30f;
			addDome(head, (s == 0) ? "左柯基脸颊" : "右柯基脸颊", cx, cy, headSurfZ(cx, cy) - 0.004f,
				0.044f, 0.040f, 0.020f, 18, L.cream, 0.2f, 24.0f);
		}
	}
	else if (sp == SPECIES_HAMSTER) {
		// 鼓鼓的大白腮帮
		for (int s = 0; s < 2; s++) {
			float sgn = (s == 0) ? -1.0f : 1.0f;
			float cx = sgn * L.hRx * 0.62f;
			float cy = cy0 - L.hRy * 0.34f;
			addDome(head, (s == 0) ? "左仓腮帮" : "右仓腮帮", cx, cy, headSurfZ(cx, cy) - 0.006f,
				0.058f, 0.050f, 0.036f, 22, L.cream, 0.2f, 24.0f);
		}
	}
	else if (sp == SPECIES_PENGUIN) {
		// 白色脸罩（盖在藏青头的前面）
		addDome(head, "企鹅白脸", 0.0f, 0.000f, -L.hRz * 0.70f, 0.108f, 0.106f, 0.058f, 26, L.cream, 0.24f, 26.0f);
	}

	// ---------------- 腮红 ----------------
	if (sp != SPECIES_PENGUIN) {
		for (int s = 0; s < 2; s++) {
			float sgn = (s == 0) ? -1.0f : 1.0f;
			float bx = sgn * L.hRx * 0.68f;
			float by = cy0 - L.hRy * 0.10f;
			addDome(head, (s == 0) ? "左腮红" : "右腮红", bx, by, headSurfZ(bx, by) - 0.002f,
				0.024f, 0.012f, 0.006f, 16, L.blushCol, 0.2f, 20.0f, -sgn * 8.0f);
		}
	}
	else {
		for (int s = 0; s < 2; s++) {
			float sgn = (s == 0) ? -1.0f : 1.0f;
			addDome(head, (s == 0) ? "左企鹅腮红" : "右企鹅腮红", sgn * 0.074f, -0.016f, -L.hRz * 0.78f - 0.024f,
				0.022f, 0.012f, 0.006f, 16, L.blushCol, 0.2f, 20.0f);
		}
	}

	// ---------------- 口鼻（企鹅用橙色扁嘴代替） ----------------
	float mouthY = 0.0f, mouthZ = 0.0f;
	if (sp == SPECIES_PENGUIN) {
		addLoftY(head, "企鹅上嘴", {
			secY(-0.086f, 0.014f, 0.011f, 0.0f, -0.146f, 2.0f),
			secY(-0.070f, 0.032f, 0.023f, 0.0f, -0.154f, 2.0f),
			secY(-0.050f, 0.044f, 0.031f, 0.0f, -0.158f, 2.0f),
			secY(-0.032f, 0.040f, 0.030f, 0.0f, -0.152f, 2.0f),
			secY(-0.020f, 0.026f, 0.022f, 0.0f, -0.140f, 2.0f)
		}, 18, L.noseCol, 0.32f, 30.0f);
		addLoftY(head, "企鹅下嘴", {
			secY(-0.092f, 0.010f, 0.008f, 0.0f, -0.140f, 2.0f),
			secY(-0.080f, 0.022f, 0.015f, 0.0f, -0.146f, 2.0f),
			secY(-0.068f, 0.028f, 0.018f, 0.0f, -0.146f, 2.0f)
		}, 16, L.noseCol * 0.82f, 0.30f, 28.0f);
	}
	else {
		float mk = L.muzzleK;
		float mY = cy0 - L.hRy * 0.42f;
		float mZ = -L.hRz * 0.88f;
		float mRx = 0.062f * mk;
		float mRy = 0.050f * mk;
		float mD = 0.044f * mk;
		float mBias = (sp == SPECIES_PANDA) ? 0.02f : 0.0f;

		addDome(head, "口鼻", 0.0f, mY, mZ, mRx, mRy, mD, 22, L.cream, 0.22f, 26.0f);
		float noseZ = mZ - mD * 0.80f;
		float noseY = mY + 0.022f * mk;
		float nk = (sp == SPECIES_CAT || sp == SPECIES_RABBIT || sp == SPECIES_HAMSTER) ? 0.82f : 1.0f;
		addBall(head, "鼻子", 0.0f, noseY, noseZ, 0.017f * mk * nk, 0.011f * mk * nk, 0.011f * mk * nk,
			16, L.noseCol, 0.42f, 44.0f);

		mouthY = mY - 0.026f * mk + mBias;
		mouthZ = mZ - mD * 0.66f;
		addDome(head, "嘴", 0.0f, mouthY, mouthZ, 0.020f * (0.85f + 0.15f * mk), 0.011f * (0.85f + 0.15f * mk),
			0.010f, 18, L.mouthCol, 0.25f, 24.0f);
		addDome(head, "舌头", 0.0f, mouthY - 0.005f, mouthZ - 0.007f, 0.011f, 0.006f, 0.006f, 14, L.tongueCol, 0.25f, 24.0f);

		if (sp == SPECIES_RABBIT) {
			// 一对小门牙
			for (int i = 0; i < 2; i++) {
				float tx = (i == 0) ? -0.0075f : 0.0075f;
				addBall(head, "兔牙", tx, mouthY - 0.024f, mouthZ - 0.006f, 0.0062f, 0.010f, 0.005f, 12,
					glm::vec3(1.0f, 0.99f, 0.96f), 0.3f, 30.0f);
			}
		}
	}

	// ---------------- 胡须（猫 / 兔） ----------------
	if (L.whiskers) {
		float mk = L.muzzleK;
		float mY = cy0 - L.hRy * 0.42f;
		for (int s = 0; s < 2; s++) {
			float sgn = (s == 0) ? -1.0f : 1.0f;
			float x0 = sgn * 0.092f, z0 = -L.hRz * 0.70f;
			addLoftY(head, (s == 0) ? "左上胡须" : "右上胡须", {
				secY(mY - 0.006f, 0.0032f, 0.0032f, x0, z0, 2.0f),
				secY(mY + 0.006f, 0.0023f, 0.0023f, sgn * 0.160f, z0 + 0.018f, 2.0f),
				secY(mY + 0.016f, 0.0012f, 0.0012f, sgn * 0.215f, z0 + 0.032f, 2.0f)
			}, 8, L.cream, 0.10f, 16.0f);
			addLoftY(head, (s == 0) ? "左下胡须" : "右下胡须", {
				secY(mY - 0.026f * mk, 0.0032f, 0.0032f, x0, z0, 2.0f),
				secY(mY - 0.038f * mk, 0.0023f, 0.0023f, sgn * 0.158f, z0 + 0.014f, 2.0f),
				secY(mY - 0.050f * mk, 0.0012f, 0.0012f, sgn * 0.212f, z0 + 0.026f, 2.0f)
			}, 8, L.cream, 0.10f, 16.0f);
		}
	}

	// ---------------- 眼睛（眼白 + 虹膜 + 瞳孔 + 两个高光点） ----------------
	for (int s = 0; s < 2; s++) {
		float sgn = (s == 0) ? -1.0f : 1.0f;
		std::string side = (s == 0) ? "左" : "右";
		float ex, ey, ez;
		if (sp == SPECIES_PENGUIN) {
			ex = sgn * 0.047f;
			ey = 0.036f;
			ez = -L.hRz * 0.78f;
		}
		else {
			ex = sgn * L.hRx * 0.40f;
			ey = cy0 + L.hRy * 0.15f;
			ez = headSurfZ(ex, ey);
		}
		float k = L.eyeK;
		// 熊猫的眼睛直接长在黑眼圈上，稍微往外挪一点
		float baseZ = ez - ((sp == SPECIES_PANDA) ? 0.006f : 0.0f);

		addDome(head, side + "眼白", ex, ey, baseZ + 0.001f, 0.028f * k, 0.035f * k, 0.011f, 20, glm::vec3(0.98f, 0.98f, 0.97f), 0.45f, 60.0f);
		addDome(head, side + "虹膜", ex, ey - 0.001f, baseZ - 0.008f, 0.0205f * k, 0.0275f * k, 0.010f, 20, L.irisCol, 0.50f, 70.0f);
		addDome(head, side + "瞳孔", ex, ey - 0.002f, baseZ - 0.0125f, 0.0135f * k, 0.0195f * k, 0.010f, 18, L.pupilCol, 0.50f, 70.0f);
		addBall(head, side + "眼高光", ex - sgn * 0.0065f, ey + 0.017f * k, baseZ - 0.0225f, 0.0065f, 0.0065f, 0.0040f, 12,
			glm::vec3(1.0f, 1.0f, 1.0f), 0.2f, 10.0f);
		addBall(head, side + "眼高光2", ex + sgn * 0.0085f, ey - 0.008f * k, baseZ - 0.0215f, 0.0034f, 0.0034f, 0.0026f, 10,
			glm::vec3(1.0f, 1.0f, 1.0f), 0.2f, 10.0f);
	}
	(void)faceZ;
	(void)mouthY; (void)mouthZ;
}

// ---------------------------------------------------------------------------
// 造一个角色
// ---------------------------------------------------------------------------
PersonRig buildPerson(const std::string& name, SceneNode* parent, const glm::vec3& position,
	const glm::vec3& shirtColor, float faceYaw)
{
	int sp = gMascotSpecies;
	if (sp < 0 || sp >= SPECIES_COUNT) sp = SPECIES_CAT;
	Look L = makeLook(sp);

	PersonRig rig;
	rig.root = addNode(name, parent, position, glm::vec3(0.0f, faceYaw, 0.0f), glm::vec3(PERSON_SCALE));

	auto regBody = [&rig](SceneNode* n, float shade) {
		PersonBodyPart bp;
		bp.node = n;
		bp.shade = shade;
		rig.bodyParts.push_back(bp);
	};

	// ---- 双腿 ----
	for (int i = 0; i < 2; i++) {
		float sx = (i == 0) ? -L.hipX : L.hipX;
		std::string side = (i == 0) ? "左" : "右";

		SceneNode* thigh = addNode(side + "髋", rig.root,
			glm::vec3(sx, L.hipY, 0.0f), glm::vec3(0.0f), glm::vec3(1.0f));
		float t = L.legThick;
		addLoftY(thigh, side + "大腿", {
			secY(-L.thighLen - 0.015f, 0.040f * t, 0.044f * t, 0.0f, 0.000f, 2.0f),
			secY(-L.thighLen + 0.010f, 0.048f * t, 0.052f * t, 0.0f, 0.000f, 2.0f),
			secY(-L.thighLen * 0.62f, 0.057f * t, 0.061f * t, 0.0f, 0.002f, 2.0f),
			secY(-L.thighLen * 0.30f, 0.064f * t, 0.068f * t, 0.0f, 0.002f, 2.0f),
			secY(0.020f, 0.068f * t, 0.072f * t, 0.0f, 0.001f, 2.0f),
			secY(0.058f, 0.060f * t, 0.064f * t, 0.0f, 0.000f, 2.0f)
		}, 16, L.legCol, 0.26f, 26.0f);

		SceneNode* shin = addNode(side + "膝", thigh,
			glm::vec3(0.0f, -L.thighLen, 0.0f), glm::vec3(0.0f), glm::vec3(1.0f));
		addLoftY(shin, side + "小腿", {
			secY(-L.shinLen - 0.012f, 0.034f * t, 0.038f * t, 0.0f, 0.000f, 2.0f),
			secY(-L.shinLen + 0.010f, 0.041f * t, 0.045f * t, 0.0f, 0.000f, 2.0f),
			secY(-L.shinLen * 0.55f, 0.048f * t, 0.052f * t, 0.0f, 0.003f, 2.0f),
			secY(-0.020f, 0.050f * t, 0.054f * t, 0.0f, 0.002f, 2.0f),
			secY(0.020f, 0.044f * t, 0.048f * t, 0.0f, 0.000f, 2.0f)
		}, 16, L.lowerLegCol, 0.26f, 26.0f);

		SceneNode* foot = addNode(side + "踝", shin,
			glm::vec3(0.0f, -L.shinLen, 0.0f), glm::vec3(0.0f), glm::vec3(1.0f));
		float fl = L.footLen, fw = L.footWide, fh = L.footHigh;
		float baseY = 0.034f * fh;
		addLoftZ(foot, side + "脚掌", {
			secZ(-0.140f * fl, 0.028f * fw, 0.018f * fh, 0.0f, baseY * 0.62f, 2.2f),
			secZ(-0.118f * fl, 0.048f * fw, 0.028f * fh, 0.0f, baseY * 0.85f, 2.3f),
			secZ(-0.072f * fl, 0.060f * fw, 0.034f * fh, 0.0f, baseY, 2.3f),
			secZ(-0.020f * fl, 0.058f * fw, 0.036f * fh, 0.0f, baseY, 2.3f),
			secZ(0.030f * fl, 0.050f * fw, 0.034f * fh, 0.0f, baseY, 2.3f),
			secZ(0.062f * fl, 0.034f * fw, 0.026f * fh, 0.0f, baseY * 0.75f, 2.2f)
		}, 18, L.footCol, 0.30f, 28.0f);
		if (sp != SPECIES_PENGUIN) {
			addLoftZ(foot, side + "脚趾", {
				secZ(-0.150f * fl, 0.022f * fw, 0.015f * fh, 0.0f, baseY * 0.58f, 2.2f),
				secZ(-0.124f * fl, 0.040f * fw, 0.024f * fh, 0.0f, baseY * 0.78f, 2.2f),
				secZ(-0.096f * fl, 0.048f * fw, 0.028f * fh, 0.0f, baseY * 0.88f, 2.2f)
			}, 14, L.toeCol, 0.28f, 26.0f);
		}
		if (i == 0) { rig.thighL = thigh; rig.shinL = shin; rig.footL = foot; }
		else { rig.thighR = thigh; rig.shinR = shin; rig.footR = foot; }
	}

	// ---- 躯干 / 尾巴 / 脖子 ----
	rig.torso = addNode("躯干", rig.root, glm::vec3(0.0f, 0.57f, 0.0f), glm::vec3(0.0f), glm::vec3(1.0f));
	buildTorso(rig.torso, L, 0.57f);
	buildTail(rig.torso, sp, L);

	float headBottom = L.headY + 0.012f - L.hRy * L.headScale;
	{
		float y0 = L.yt - 0.060f;
		float y1 = L.headY + 0.012f - L.hRy * 0.50f;
		float nr = L.neckR;
		addLoftY(rig.root, "脖子", {
			secY(y0, nr * 1.30f, nr * 1.18f, 0.0f, 0.004f, 2.1f),
			secY((y0 + y1) * 0.5f, nr * 1.02f, nr * 0.96f, 0.0f, 0.002f, 2.1f),
			secY(y1, nr * 0.92f, nr * 0.88f, 0.0f, 0.002f, 2.1f)
		}, 20, L.fur, 0.24f, 28.0f);
	}
	(void)headBottom;

	// ---- 脑袋 ----
	rig.head = addNode("头", rig.root, glm::vec3(0.0f, L.headY, 0.0f), glm::vec3(0.0f), glm::vec3(L.headScale));
	buildHead(rig.head, sp, L);

	// ---- 小配饰 ----
	if (sp != SPECIES_PENGUIN || true) {
		buildAccessory(rig, L, sp, shirtColor, rig.bodyParts);
	}
	(void)regBody;

	// ---- 左臂（不持拍的手，带可动手腕） ----
	SceneNode* lArm = addNode("左肩", rig.root, glm::vec3(-L.shoulderX, L.shoulderY, 0.0f),
		glm::vec3(0.0f), glm::vec3(L.armScale));
	if (sp == SPECIES_PENGUIN) {
		addLoftY(lArm, "左鳍翅", {
			secY(-0.175f, 0.030f, 0.016f, 0.0f, 0.000f, 2.2f),
			secY(-0.150f, 0.044f, 0.020f, 0.0f, 0.000f, 2.2f),
			secY(-0.095f, 0.050f, 0.022f, 0.0f, 0.002f, 2.2f),
			secY(-0.040f, 0.052f, 0.024f, 0.0f, 0.002f, 2.2f),
			secY(0.005f, 0.044f, 0.022f, 0.0f, 0.000f, 2.1f)
		}, 18, L.armCol, 0.30f, 28.0f);
	}
	else {
		addLoftY(lArm, "左上臂", {
			secY(-0.165f, 0.028f, 0.030f, 0.0f, 0.000f, 2.0f),
			secY(-0.155f, 0.034f, 0.036f, 0.0f, 0.000f, 2.0f),
			secY(-0.125f, 0.039f, 0.042f, 0.0f, 0.002f, 2.0f),
			secY(-0.095f, 0.043f, 0.046f, 0.0f, 0.002f, 2.0f),
			secY(-0.060f, 0.044f, 0.047f, 0.0f, 0.001f, 2.0f),
			secY(-0.040f, 0.040f, 0.043f, 0.0f, 0.000f, 2.0f),
			secY(-0.012f, 0.036f, 0.039f, 0.0f, 0.000f, 2.0f),
			secY(0.015f, 0.029f, 0.032f, 0.0f, 0.000f, 2.0f),
			secY(0.037f, 0.018f, 0.021f, 0.0f, 0.000f, 2.0f),
			secY(0.048f, 0.006f, 0.008f, 0.0f, 0.000f, 2.0f)
		}, 16, L.armCol, 0.32f, 28.0f);
	}
	SceneNode* lElbow = addNode("左肘", lArm, glm::vec3(0.0f, -0.16f, 0.0f),
		glm::vec3(8.0f, 0.0f, 0.0f), glm::vec3(1.0f));
	SceneNode* lWrist = NULL;
	if (sp == SPECIES_PENGUIN) {
		addLoftY(lElbow, "左前鳍", {
			secY(-0.205f, 0.030f, 0.014f, 0.0f, -0.002f, 2.2f),
			secY(-0.188f, 0.044f, 0.018f, 0.0f, -0.001f, 2.2f),
			secY(-0.150f, 0.052f, 0.020f, 0.0f, 0.000f, 2.2f),
			secY(-0.100f, 0.054f, 0.022f, 0.0f, 0.001f, 2.2f),
			secY(-0.050f, 0.050f, 0.023f, 0.0f, 0.000f, 2.2f),
			secY(0.010f, 0.042f, 0.022f, 0.0f, 0.000f, 2.0f)
		}, 18, L.armCol, 0.30f, 28.0f);
		lWrist = addNode("左手腕", lElbow, glm::vec3(0.0f, -0.152f, 0.0f), glm::vec3(0.0f), glm::vec3(1.0f));
	}
	else {
		addLoftY(lElbow, "左肘接头", {
			secY(-0.034f, 0.023f, 0.025f, 0.0f, 0.002f, 2.0f),
			secY(-0.020f, 0.031f, 0.033f, 0.0f, 0.001f, 2.0f),
			secY(0.000f, 0.034f, 0.036f, 0.0f, 0.000f, 2.0f),
			secY(0.022f, 0.031f, 0.033f, 0.0f, 0.000f, 2.0f),
			secY(0.036f, 0.022f, 0.024f, 0.0f, 0.000f, 2.0f)
		}, 14, L.fur * 0.86f, 0.35f, 30.0f);
		addLoftY(lElbow, "左前臂", {
			secY(-0.158f, 0.022f, 0.024f, 0.0f, -0.001f, 2.0f),
			secY(-0.145f, 0.026f, 0.028f, 0.0f, 0.000f, 2.0f),
			secY(-0.115f, 0.030f, 0.032f, 0.0f, 0.002f, 2.0f),
			secY(-0.085f, 0.035f, 0.038f, 0.0f, 0.004f, 2.0f),
			secY(-0.055f, 0.039f, 0.042f, 0.0f, 0.005f, 2.0f),
			secY(-0.025f, 0.040f, 0.043f, 0.0f, 0.004f, 2.0f),
			secY(0.005f, 0.036f, 0.039f, 0.0f, 0.002f, 2.0f),
			secY(0.020f, 0.028f, 0.030f, 0.0f, 0.000f, 2.0f)
		}, 16, L.armCol, 0.32f, 28.0f);
		// 左手掌 + 四指 + 拇指，挂在「左手腕」下（y 坐标整体 +0.152）
		lWrist = addNode("左手腕", lElbow, glm::vec3(0.0f, -0.152f, 0.0f), glm::vec3(0.0f), glm::vec3(1.0f));
		const float dy = 0.152f;
		addLoftY(lWrist, "左前爪", {
			secY(-0.193f + dy, 0.032f, 0.020f, 0.0f, -0.002f, 2.2f),
			secY(-0.184f + dy, 0.036f, 0.022f, 0.0f, -0.001f, 2.2f),
			secY(-0.165f + dy, 0.037f, 0.023f, 0.0f, 0.000f, 2.2f),
			secY(-0.150f + dy, 0.033f, 0.022f, 0.0f, 0.000f, 2.1f),
			secY(-0.140f + dy, 0.028f, 0.020f, 0.0f, 0.000f, 2.0f)
		}, 16, L.pawCol, 0.32f, 28.0f);
		{
			const char* fname[4] = { "左爪小指", "左爪无名指", "左爪中指", "左爪食指" };
			const float fx[4] = { -0.021f, -0.007f, 0.007f, 0.021f };
			const float flen[4] = { 0.020f, 0.025f, 0.028f, 0.025f };
			const float fw[4] = { 0.0075f, 0.0088f, 0.0090f, 0.0085f };
			for (int f = 0; f < 4; f++) {
				float w = fw[f];
				float len = flen[f];
				float x = fx[f];
				float curl = 0.004f;
				addLoftY(lWrist, fname[f], {
					secY(-0.188f - len + dy, w * 0.55f, w * 0.62f, x + curl, -0.006f, 2.0f),
					secY(-0.188f - len * 0.68f + dy, w * 0.88f, w * 0.94f, x + curl * 0.6f, -0.004f, 2.0f),
					secY(-0.188f - len * 0.30f + dy, w * 0.98f, w * 1.02f, x + curl * 0.2f, -0.0015f, 2.0f),
					secY(-0.186f + dy, w, w * 1.05f, x, 0.000f, 2.0f)
				}, 10, L.pawCol, 0.32f, 28.0f);
			}
		}
		addLoftY(lWrist, "左爪拇指", {
			secY(-0.192f + dy, 0.0045f, 0.0050f, 0.045f, -0.012f, 2.0f),
			secY(-0.184f + dy, 0.0078f, 0.0082f, 0.041f, -0.010f, 2.0f),
			secY(-0.170f + dy, 0.0100f, 0.0105f, 0.036f, -0.007f, 2.0f),
			secY(-0.156f + dy, 0.0110f, 0.0115f, 0.030f, -0.003f, 2.0f)
		}, 10, L.pawCol, 0.32f, 28.0f);
	}
	rig.lShoulder = lArm;
	rig.lElbow = lElbow;
	rig.lWrist = lWrist;

	// ---- 持拍臂：肩 → 肘 → 腕 → 球拍（关节位置不变） ----
	SceneNode* shoulder = addNode("右肩", rig.root, glm::vec3(L.shoulderX, L.shoulderY, 0.0f),
		glm::vec3(SHOULDER_BASE, 0.0f, 0.0f), glm::vec3(L.armScale));
	if (sp == SPECIES_PENGUIN) {
		addLoftY(shoulder, "右鳍翅", {
			secY(-0.165f, 0.030f, 0.016f, 0.0f, 0.000f, 2.2f),
			secY(-0.142f, 0.044f, 0.020f, 0.0f, 0.000f, 2.2f),
			secY(-0.090f, 0.050f, 0.022f, 0.0f, 0.002f, 2.2f),
			secY(-0.038f, 0.052f, 0.024f, 0.0f, 0.002f, 2.2f),
			secY(0.005f, 0.044f, 0.022f, 0.0f, 0.000f, 2.1f)
		}, 18, L.armCol, 0.30f, 28.0f);
	}
	else {
		addLoftY(shoulder, "右上臂", {
			secY(-0.147f, 0.028f, 0.030f, 0.0f, 0.000f, 2.0f),
			secY(-0.138f, 0.034f, 0.036f, 0.0f, 0.000f, 2.0f),
			secY(-0.115f, 0.039f, 0.042f, 0.0f, 0.002f, 2.0f),
			secY(-0.085f, 0.043f, 0.046f, 0.0f, 0.002f, 2.0f),
			secY(-0.052f, 0.044f, 0.047f, 0.0f, 0.001f, 2.0f),
			secY(-0.034f, 0.040f, 0.043f, 0.0f, 0.000f, 2.0f),
			secY(-0.008f, 0.036f, 0.039f, 0.0f, 0.000f, 2.0f),
			secY(0.018f, 0.029f, 0.032f, 0.0f, 0.000f, 2.0f),
			secY(0.039f, 0.018f, 0.021f, 0.0f, 0.000f, 2.0f),
			secY(0.048f, 0.006f, 0.008f, 0.0f, 0.000f, 2.0f)
		}, 16, L.armCol, 0.32f, 28.0f);
	}
	SceneNode* elbow = addNode("右肘", shoulder, glm::vec3(0.0f, -0.14f, 0.0f),
		glm::vec3(ELBOW_BASE, 0.0f, 0.0f), glm::vec3(1.0f));
	if (sp == SPECIES_PENGUIN) {
		addLoftY(elbow, "右前鳍", {
			secY(-0.172f, 0.028f, 0.014f, 0.0f, -0.002f, 2.2f),
			secY(-0.158f, 0.042f, 0.018f, 0.0f, -0.001f, 2.2f),
			secY(-0.125f, 0.050f, 0.020f, 0.0f, 0.000f, 2.2f),
			secY(-0.080f, 0.052f, 0.021f, 0.0f, 0.001f, 2.2f),
			secY(-0.040f, 0.048f, 0.022f, 0.0f, 0.000f, 2.2f),
			secY(0.010f, 0.040f, 0.022f, 0.0f, 0.000f, 2.0f)
		}, 18, L.armCol, 0.30f, 28.0f);
	}
	else {
		addLoftY(elbow, "右肘接头", {
			secY(-0.034f, 0.023f, 0.025f, 0.0f, 0.002f, 2.0f),
			secY(-0.020f, 0.031f, 0.033f, 0.0f, 0.001f, 2.0f),
			secY(0.000f, 0.034f, 0.036f, 0.0f, 0.000f, 2.0f),
			secY(0.022f, 0.031f, 0.033f, 0.0f, 0.000f, 2.0f),
			secY(0.036f, 0.022f, 0.024f, 0.0f, 0.000f, 2.0f)
		}, 14, L.fur * 0.86f, 0.35f, 30.0f);
		addLoftY(elbow, "右前臂", {
			secY(-0.125f, 0.022f, 0.024f, 0.0f, -0.001f, 2.0f),
			secY(-0.110f, 0.027f, 0.029f, 0.0f, 0.000f, 2.0f),
			secY(-0.085f, 0.031f, 0.034f, 0.0f, 0.002f, 2.0f),
			secY(-0.055f, 0.036f, 0.039f, 0.0f, 0.004f, 2.0f),
			secY(-0.025f, 0.038f, 0.041f, 0.0f, 0.004f, 2.0f),
			secY(0.005f, 0.035f, 0.038f, 0.0f, 0.002f, 2.0f),
			secY(0.020f, 0.027f, 0.029f, 0.0f, 0.000f, 2.0f)
		}, 16, L.armCol, 0.32f, 28.0f);
	}

	SceneNode* wrist = addNode("右手腕", elbow, glm::vec3(0.0f, -0.13f, 0.0f),
		glm::vec3(WRIST_BASE, 0.0f, 0.0f), glm::vec3(1.0f));
	if (sp == SPECIES_PENGUIN) {
		addLoftY(wrist, "右鳍尖", {
			secY(-0.062f, 0.022f, 0.018f, 0.0f, -0.010f, 2.2f),
			secY(-0.048f, 0.032f, 0.023f, 0.0f, -0.010f, 2.2f),
			secY(-0.026f, 0.038f, 0.026f, 0.0f, -0.008f, 2.2f),
			secY(-0.006f, 0.036f, 0.024f, 0.0f, -0.005f, 2.2f),
			secY(0.008f, 0.028f, 0.020f, 0.0f, -0.002f, 2.1f)
		}, 16, L.armCol, 0.32f, 28.0f);
	}
	else {
		addLoftY(wrist, "右前爪", {
			secY(-0.060f, 0.024f, 0.025f, 0.0f, -0.014f, 2.2f),
			secY(-0.048f, 0.032f, 0.029f, 0.0f, -0.013f, 2.2f),
			secY(-0.028f, 0.036f, 0.032f, 0.0f, -0.011f, 2.2f),
			secY(-0.008f, 0.034f, 0.030f, 0.0f, -0.008f, 2.2f),
			secY(0.006f, 0.028f, 0.025f, 0.0f, -0.004f, 2.1f)
		}, 16, L.pawCol, 0.32f, 28.0f);
		addLoftY(wrist, "右爪拇指", {
			secY(-0.040f, 0.008f, 0.008f, -0.020f, -0.031f, 2.0f),
			secY(-0.030f, 0.011f, 0.011f, -0.028f, -0.027f, 2.0f),
			secY(-0.018f, 0.011f, 0.011f, -0.034f, -0.020f, 2.0f),
			secY(-0.006f, 0.009f, 0.009f, -0.032f, -0.011f, 2.0f)
		}, 10, L.pawCol, 0.32f, 28.0f);
	}

	// 球拍（拍面中心仍在 (0,-0.07,0)，paddleFaceWorldPos 依赖这个位置）
	SceneNode* paddle = addNode("球拍", wrist, glm::vec3(0.0f, -0.03f, -0.02f),
		glm::vec3(0.0f), glm::vec3(1.0f));
	const glm::vec3 woodHandle(0.58f, 0.38f, 0.21f);
	const glm::vec3 rubber(0.88f, 0.20f, 0.19f);
	const glm::vec3 sponge(0.13f, 0.13f, 0.15f);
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

// ---------------------------------------------------------------------------
// 换配饰颜色：只改登记过的配饰部件
// ---------------------------------------------------------------------------
void setBodyColor(PersonRig& rig, const glm::vec3& bodyColor)
{
	for (size_t i = 0; i < rig.bodyParts.size(); i++) {
		const PersonBodyPart& bp = rig.bodyParts[i];
		if (bp.node == NULL) continue;
		bp.node->baseColor = bodyColor * bp.shade;
	}
}

void setFaceAvatar(PersonRig& rig, int idx)
{
	(void)rig; (void)idx;
}

void setFaceAiLevel(PersonRig& rig, int level)
{
	(void)rig; (void)level;
}