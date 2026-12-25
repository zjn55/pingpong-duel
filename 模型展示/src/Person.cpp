// ===========================================================================
// world/Person.cpp —— 运动装扮角色：骨架搭建 + 手臂 / 腿 / 挥拍动画
// ===========================================================================
#include "Angel.h"
#include "Person.h"
#include "SceneGraph.h"
#include "Renderer.h"
#include "TriMesh.h"
#include "Meshes.h"
#include <cstdio>
#include <cmath>

const float SWING_TIME = 0.56f;		// 一次挥拍动作的总时长（秒；判定窗就开在这段里）
// 挥拍三段的时间比例：引拍到 40% 正好是「击球瞬间」，62% 甩到随挥最大幅度，之后收回来
const float SWING_IMPACT_T = 0.40f;
const float SWING_FOLLOW_T = 0.62f;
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
const float PERSON_SCALE = 1.35f;		// 小人整体缩放

// 默认站姿角度（度，绕 X 轴）
const float SHOULDER_BASE = 10.0f;		// 上臂稍微往前
const float ELBOW_BASE = 60.0f;			// 肘弯着，小臂往前伸
const float WRIST_BASE = 0.0f;			// 手腕不额外转

// 展示厅：当前要造的动物种类（0 橘猫 / 1 柴犬 / 2 熊猫 / 3 兔子 / 4 企鹅）
int gMascotSpecies = SPECIES_CAT;

PersonRig buildPerson(const std::string& name, SceneNode* parent, const glm::vec3& position,
	const glm::vec3& shirtColor, float faceYaw)
{
	// 球衣 / 短裤 / 球袜 / 球鞋的主色，之后会被 setBodyColor 按外观页选择重新刷上去。
	const glm::vec3 kit = shirtColor;
	const int sp = (gMascotSpecies >= 0 && gMascotSpecies < SPECIES_COUNT) ? gMascotSpecies : SPECIES_CAT;

	// 每种动物的毛色 / 配色（全部是独立的展示模型，互不影响）
	glm::vec3 fur(0.93f, 0.58f, 0.24f);
	glm::vec3 furShade(0.84f, 0.50f, 0.20f);
	glm::vec3 furStripe(0.72f, 0.38f, 0.14f);
	glm::vec3 cream(0.98f, 0.92f, 0.80f);
	glm::vec3 innerEar(0.95f, 0.66f, 0.66f);
	glm::vec3 nosePink(0.90f, 0.45f, 0.47f);
	glm::vec3 pawCol = cream;
	glm::vec3 headCol = fur;
	glm::vec3 earCol = fur;
	glm::vec3 shoeUpperCol(0.93f, 0.94f, 0.96f);
	glm::vec3 beakCol(0.98f, 0.62f, 0.10f);

	if (sp == SPECIES_SHIBA) {
		fur = glm::vec3(0.82f, 0.48f, 0.20f);
		furShade = glm::vec3(0.68f, 0.39f, 0.16f);
		furStripe = glm::vec3(0.60f, 0.33f, 0.13f);
		cream = glm::vec3(0.98f, 0.94f, 0.84f);
		innerEar = glm::vec3(0.93f, 0.72f, 0.64f);
		nosePink = glm::vec3(0.09f, 0.08f, 0.08f);		// 黑鼻头
		headCol = fur;
		earCol = furShade;								// 耳朵比脸略深
		pawCol = cream;
	}
	else if (sp == SPECIES_PANDA) {
		fur = glm::vec3(0.075f, 0.078f, 0.095f);		// 黑色四肢 / 耳朵
		furShade = glm::vec3(0.055f, 0.058f, 0.072f);
		furStripe = fur;
		cream = glm::vec3(0.96f, 0.95f, 0.92f);		// 白色头 / 肚皮
		innerEar = fur;
		nosePink = glm::vec3(0.055f, 0.055f, 0.065f);
		pawCol = fur;
		headCol = cream;
		earCol = fur;
	}
	else if (sp == SPECIES_RABBIT) {
		fur = glm::vec3(0.86f, 0.84f, 0.84f);			// 灰白兔毛
		furShade = glm::vec3(0.76f, 0.74f, 0.76f);
		furStripe = glm::vec3(0.72f, 0.70f, 0.72f);
		cream = glm::vec3(0.985f, 0.975f, 0.96f);
		innerEar = glm::vec3(0.96f, 0.66f, 0.72f);
		nosePink = glm::vec3(0.93f, 0.52f, 0.58f);
		headCol = fur;
		earCol = fur;
		pawCol = cream;
	}
	else if (sp == SPECIES_PENGUIN) {
		fur = glm::vec3(0.095f, 0.115f, 0.155f);		// 企鹅深蓝黑
		furShade = glm::vec3(0.070f, 0.085f, 0.115f);
		furStripe = fur;
		cream = glm::vec3(0.96f, 0.96f, 0.94f);		// 白脸
		innerEar = fur;
		nosePink = beakCol;							// 橙嘴
		pawCol = fur;								// 黑鳍手
		headCol = cream;							// 白头 + 黑色后脑壳
		earCol = fur;
		shoeUpperCol = glm::vec3(0.95f, 0.58f, 0.12f);	// 橙色脚掌鞋
	}
	else if (sp == SPECIES_FOX) {
		fur = glm::vec3(0.88f, 0.37f, 0.12f);			// 赤狐橘红
		furShade = glm::vec3(0.72f, 0.28f, 0.08f);
		furStripe = glm::vec3(0.55f, 0.20f, 0.06f);
		cream = glm::vec3(0.98f, 0.94f, 0.86f);			// 白胸毛 / 脸颊 / 尾尖
		innerEar = glm::vec3(0.35f, 0.20f, 0.15f);		// 深色耳内 / 耳尖
		nosePink = glm::vec3(0.05f, 0.045f, 0.045f);	// 黑鼻头
		pawCol = glm::vec3(0.11f, 0.08f, 0.07f);		// 黑手套
		headCol = fur;
		earCol = furShade;
	}
	else if (sp == SPECIES_CORGI) {
		fur = glm::vec3(0.84f, 0.55f, 0.27f);			// 柯基黄褐
		furShade = glm::vec3(0.69f, 0.43f, 0.19f);
		furStripe = glm::vec3(0.60f, 0.36f, 0.15f);
		cream = glm::vec3(0.985f, 0.955f, 0.88f);
		innerEar = glm::vec3(0.93f, 0.68f, 0.62f);
		nosePink = glm::vec3(0.07f, 0.06f, 0.06f);
		pawCol = cream;
		headCol = fur;
		earCol = fur;
	}
	else if (sp == SPECIES_HAMSTER) {
		fur = glm::vec3(0.95f, 0.73f, 0.43f);			// 金丝熊奶黄
		furShade = glm::vec3(0.84f, 0.61f, 0.32f);
		furStripe = glm::vec3(0.74f, 0.52f, 0.26f);
		cream = glm::vec3(0.995f, 0.965f, 0.89f);		// 白脸颊 / 肚皮
		innerEar = glm::vec3(0.96f, 0.68f, 0.66f);
		nosePink = glm::vec3(0.91f, 0.50f, 0.53f);
		pawCol = glm::vec3(0.97f, 0.76f, 0.72f);		// 粉色小爪
		headCol = fur;
		earCol = furShade;
	}
	else if (sp == SPECIES_BEAR) {
		fur = glm::vec3(0.47f, 0.28f, 0.15f);			// 棕熊
		furShade = glm::vec3(0.35f, 0.20f, 0.10f);
		furStripe = glm::vec3(0.28f, 0.16f, 0.08f);
		cream = glm::vec3(0.90f, 0.77f, 0.58f);			// 浅棕口鼻 / 肚皮
		innerEar = glm::vec3(0.68f, 0.49f, 0.34f);
		nosePink = glm::vec3(0.09f, 0.065f, 0.055f);
		pawCol = furShade;
		headCol = fur;
		earCol = furShade;
	}
	const glm::vec3 white(0.93f, 0.94f, 0.96f);			// 袖口 / 领口 / 球袜
	const glm::vec3 offWhite(0.84f, 0.86f, 0.90f);		// 鞋中底
	const glm::vec3 shoeDark(0.12f, 0.14f, 0.18f);		// 鞋底纹
	const glm::vec3 rubber(0.85f, 0.20f, 0.20f);		// 红色胶皮
	const glm::vec3 sponge(0.13f, 0.13f, 0.15f);		// 球拍背面海绵
	const glm::vec3 woodHandle(0.55f, 0.36f, 0.20f);	// 拍柄木色

	// 球衣配色明暗系数（保留给配件/换色接口用）
	const float BODY_MAIN = 1.0f;
	const float BODY_SLEEVE = 0.95f;
	const float BODY_SHORT = 0.58f;
	const float BODY_ACCENT = 0.95f;

	// ---- 每种动物自己的体型比例与原生毛色（不再统一穿球衣短裤球鞋，只留一件小配饰） ----
	float hipY = 0.36f, thighLen = 0.18f, shinLen = 0.18f, hipX = 0.085f;
	float shoulderX = 0.195f, shoulderY = 0.735f, headY = 0.875f, headScale = 1.0f;
	float legThick = 0.94f, footLen = 1.0f, footWide = 0.82f, footHigh = 1.0f;
	float armScale = 1.0f;
	glm::vec3 bodyCol = fur, bellyCol = cream, legCol = fur, lowerLegCol = fur;
	glm::vec3 footCol = pawCol, toeCol = cream, armCol = fur, neckCol = fur;

	if (sp == SPECIES_CAT) {
		// 橘猫：瘦长匀称，奶油色肚皮和爪子，细长虎斑尾
		hipY = 0.36f; thighLen = 0.18f; shinLen = 0.18f; hipX = 0.085f;
		shoulderX = 0.195f; shoulderY = 0.735f; headY = 0.875f; headScale = 1.0f;
		legThick = 0.92f; footLen = 1.0f; footWide = 0.82f; footHigh = 1.0f;
		bodyCol = fur; bellyCol = cream; legCol = fur; lowerLegCol = fur;
		footCol = cream; toeCol = cream; armCol = fur; neckCol = fur;
	}
	else if (sp == SPECIES_SHIBA) {
		// 柴犬：矮壮厚实，奶油色口鼻/胸腹/四爪，像裹了白袜子
		hipY = 0.335f; thighLen = 0.17f; shinLen = 0.165f; hipX = 0.09f;
		shoulderX = 0.205f; shoulderY = 0.715f; headY = 0.85f; headScale = 1.05f;
		legThick = 1.08f; footLen = 1.05f; footWide = 0.90f; footHigh = 1.02f;
		bodyCol = fur; bellyCol = cream; legCol = fur; lowerLegCol = cream;
		footCol = cream; toeCol = cream; armCol = fur; neckCol = fur;
	}
	else if (sp == SPECIES_PANDA) {
		// 熊猫：圆滚滚的大肚子、短粗黑腿，黑白配色
		hipY = 0.28f; thighLen = 0.14f; shinLen = 0.14f; hipX = 0.095f;
		shoulderX = 0.205f; shoulderY = 0.645f; headY = 0.795f; headScale = 1.10f;
		legThick = 1.32f; footLen = 0.92f; footWide = 1.05f; footHigh = 1.15f;
		bodyCol = cream; bellyCol = cream; legCol = fur; lowerLegCol = fur;
		footCol = fur; toeCol = fur; armCol = fur; neckCol = cream;
	}
	else if (sp == SPECIES_RABBIT) {
		// 兔子：梨形圆身子、粗大腿、大长脚
		hipY = 0.31f; thighLen = 0.16f; shinLen = 0.15f; hipX = 0.085f;
		shoulderX = 0.185f; shoulderY = 0.685f; headY = 0.825f; headScale = 1.07f;
		legThick = 1.22f; footLen = 1.32f; footWide = 0.92f; footHigh = 1.0f;
		bodyCol = fur; bellyCol = cream; legCol = fur; lowerLegCol = fur;
		footCol = cream; toeCol = cream; armCol = fur; neckCol = fur;
	}
	else if (sp == SPECIES_PENGUIN) {
		// 企鹅：大蛋形身子、短小鳍翅、橙色扁脚，腿基本藏在肚子下面
		hipY = 0.14f; thighLen = 0.07f; shinLen = 0.07f; hipX = 0.065f;
		shoulderX = 0.205f; shoulderY = 0.61f; headY = 0.885f; headScale = 1.02f;
		legThick = 0.72f; footLen = 0.95f; footWide = 1.18f; footHigh = 0.52f;
		bodyCol = fur; bellyCol = cream; legCol = fur; lowerLegCol = fur;
		footCol = beakCol; toeCol = beakCol; armCol = fur; neckCol = fur;
		armScale = 0.92f;
	}
	else if (sp == SPECIES_FOX) {
		// 狐狸：修长高挑，橘红身体 + 白胸毛，四肢末端黑色像穿了黑袜子
		hipY = 0.37f; thighLen = 0.19f; shinLen = 0.19f; hipX = 0.08f;
		shoulderX = 0.185f; shoulderY = 0.75f; headY = 0.895f; headScale = 0.98f;
		legThick = 0.82f; footLen = 1.05f; footWide = 0.72f; footHigh = 0.88f;
		bodyCol = fur; bellyCol = cream; legCol = fur;
		lowerLegCol = glm::vec3(0.12f, 0.085f, 0.07f);
		footCol = glm::vec3(0.12f, 0.085f, 0.07f); toeCol = footCol;
		armCol = fur; neckCol = fur;
		armScale = 1.04f;
	}
	else if (sp == SPECIES_CORGI) {
		// 柯基：小短腿 + 长身子 + 大立耳，黄褐毛配白胸白袜
		hipY = 0.25f; thighLen = 0.105f; shinLen = 0.105f; hipX = 0.085f;
		shoulderX = 0.215f; shoulderY = 0.60f; headY = 0.79f; headScale = 1.08f;
		legThick = 1.25f; footLen = 1.08f; footWide = 1.0f; footHigh = 0.95f;
		bodyCol = fur; bellyCol = cream; legCol = fur; lowerLegCol = cream;
		footCol = cream; toeCol = cream; armCol = fur; neckCol = cream;
		armScale = 0.76f;
	}
	else if (sp == SPECIES_HAMSTER) {
		// 仓鼠：圆滚滚的大身子 + 超短小手脚 + 大脑袋，奶黄毛配白肚皮粉爪子
		hipY = 0.16f; thighLen = 0.075f; shinLen = 0.07f; hipX = 0.085f;
		shoulderX = 0.195f; shoulderY = 0.48f; headY = 0.66f; headScale = 1.10f;
		legThick = 0.95f; footLen = 0.78f; footWide = 0.85f; footHigh = 0.72f;
		bodyCol = fur; bellyCol = cream; legCol = fur; lowerLegCol = fur;
		footCol = pawCol; toeCol = pawCol; armCol = fur; neckCol = fur;
		armScale = 0.60f;
	}
	else if (sp == SPECIES_BEAR) {
		// 小熊：敦实厚壮，棕色身体 + 浅棕口鼻和大肚皮
		hipY = 0.30f; thighLen = 0.15f; shinLen = 0.15f; hipX = 0.095f;
		shoulderX = 0.215f; shoulderY = 0.67f; headY = 0.83f; headScale = 1.10f;
		legThick = 1.35f; footLen = 0.98f; footWide = 1.05f; footHigh = 1.10f;
		bodyCol = fur; bellyCol = cream; legCol = furShade; lowerLegCol = furShade;
		footCol = furShade; toeCol = furShade; armCol = fur; neckCol = fur;
		armScale = 1.04f;
	}

	PersonRig rig;
	rig.root = addNode(name, parent, position, glm::vec3(0.0f, faceYaw, 0.0f), glm::vec3(PERSON_SCALE));

	// 登记一个会跟随身体颜色变色的部件
	auto regBody = [&rig](SceneNode* n, float shade) {
		PersonBodyPart bp;
		bp.node = n;
		bp.shade = shade;
		rig.bodyParts.push_back(bp);
	};

	// ---- 双腿：按物种做原生毛腿 + 脚掌（不再穿统一短裤 / 球袜 / 球鞋） ----
	for (int i = 0; i < 2; i++) {
		float sx = (i == 0) ? -hipX : hipX;
		std::string side = (i == 0) ? "左" : "右";

		SceneNode* thigh = addNode(side + "髋", rig.root,
			glm::vec3(sx, hipY, 0.0f), glm::vec3(0.0f), glm::vec3(1.0f));

		float t = legThick;
		addLoftY(thigh, side + "大腿", {
			secY(-thighLen - 0.015f, 0.040f * t, 0.044f * t, 0.0f, 0.000f, 2.0f),
			secY(-thighLen + 0.010f, 0.048f * t, 0.052f * t, 0.0f, 0.000f, 2.0f),
			secY(-thighLen * 0.62f, 0.057f * t, 0.061f * t, 0.0f, 0.002f, 2.0f),
			secY(-thighLen * 0.30f, 0.064f * t, 0.068f * t, 0.0f, 0.002f, 2.0f),
			secY(0.020f, 0.068f * t, 0.072f * t, 0.0f, 0.001f, 2.0f),
			secY(0.058f, 0.060f * t, 0.064f * t, 0.0f, 0.000f, 2.0f)
		}, 16, legCol, 0.26f, 26.0f);

		SceneNode* shin = addNode(side + "膝", thigh,
			glm::vec3(0.0f, -thighLen, 0.0f), glm::vec3(0.0f), glm::vec3(1.0f));
		addLoftY(shin, side + "小腿", {
			secY(-shinLen - 0.012f, 0.034f * t, 0.038f * t, 0.0f, 0.000f, 2.0f),
			secY(-shinLen + 0.010f, 0.041f * t, 0.045f * t, 0.0f, 0.000f, 2.0f),
			secY(-shinLen * 0.55f, 0.048f * t, 0.052f * t, 0.0f, 0.003f, 2.0f),
			secY(-0.020f, 0.050f * t, 0.054f * t, 0.0f, 0.002f, 2.0f),
			secY(0.020f, 0.044f * t, 0.048f * t, 0.0f, 0.000f, 2.0f)
		}, 16, lowerLegCol, 0.26f, 26.0f);

		SceneNode* foot = addNode(side + "踝", shin,
			glm::vec3(0.0f, -shinLen, 0.0f), glm::vec3(0.0f), glm::vec3(1.0f));
		// 脚掌：loftZ 沿前后方向放样，脚底落在 y = 0 附近
		float fl = footLen, fw = footWide, fh = footHigh;
		float baseY = 0.034f * fh;
		addLoftZ(foot, side + "脚掌", {
			secZ(-0.140f * fl, 0.028f * fw, 0.018f * fh, 0.0f, baseY * 0.62f, 2.2f),
			secZ(-0.118f * fl, 0.048f * fw, 0.028f * fh, 0.0f, baseY * 0.85f, 2.3f),
			secZ(-0.072f * fl, 0.060f * fw, 0.034f * fh, 0.0f, baseY, 2.3f),
			secZ(-0.020f * fl, 0.058f * fw, 0.036f * fh, 0.0f, baseY, 2.3f),
			secZ(0.030f * fl, 0.050f * fw, 0.034f * fh, 0.0f, baseY, 2.3f),
			secZ(0.062f * fl, 0.034f * fw, 0.026f * fh, 0.0f, baseY * 0.75f, 2.2f)
		}, 18, footCol, 0.30f, 28.0f);
		if (sp != SPECIES_PENGUIN) {
			// 浅色脚趾毛（猫 / 柴犬 / 兔子；熊猫同色也自然）
			addLoftZ(foot, side + "脚趾", {
				secZ(-0.150f * fl, 0.022f * fw, 0.015f * fh, 0.0f, baseY * 0.58f, 2.2f),
				secZ(-0.124f * fl, 0.040f * fw, 0.024f * fh, 0.0f, baseY * 0.78f, 2.2f),
				secZ(-0.096f * fl, 0.048f * fw, 0.028f * fh, 0.0f, baseY * 0.88f, 2.2f)
			}, 14, toeCol, 0.28f, 26.0f);
		}
		if (i == 0) { rig.thighL = thigh; rig.shinL = shin; rig.footL = foot; }
		else { rig.thighR = thigh; rig.shinR = shin; rig.footR = foot; }
	}

	// ---- 躯干：按物种做原生动物身体 + 肚皮花纹 + 一件小配饰（不再统一球衣短裤） ----
	rig.torso = addNode("躯干", rig.root, glm::vec3(0.0f, 0.57f, 0.0f), glm::vec3(0.0f), glm::vec3(1.0f));
	if (sp == SPECIES_CAT) {
		addLoftY(rig.torso, "猫身体", {
			secY(-0.270f, 0.145f, 0.092f, 0.0f, 0.000f, 2.15f),
			secY(-0.230f, 0.158f, 0.102f, 0.0f, 0.000f, 2.15f),
			secY(-0.170f, 0.166f, 0.106f, 0.0f, 0.000f, 2.15f),
			secY(-0.090f, 0.164f, 0.104f, 0.0f, 0.000f, 2.15f),
			secY(-0.010f, 0.164f, 0.104f, 0.0f, 0.000f, 2.15f),
			secY(0.050f, 0.174f, 0.108f, 0.0f, 0.000f, 2.15f),
			secY(0.110f, 0.184f, 0.110f, 0.0f, 0.000f, 2.15f),
			secY(0.150f, 0.190f, 0.108f, 0.0f, 0.000f, 2.15f),
			secY(0.175f, 0.168f, 0.094f, 0.0f, 0.000f, 2.1f),
			secY(0.188f, 0.115f, 0.074f, 0.0f, 0.000f, 2.0f)
		}, 24, bodyCol, 0.20f, 26.0f);
		// 奶油色肚皮
		addLoftY(rig.torso, "猫肚皮", {
			secY(-0.250f, 0.016f, 0.010f, 0.0f, -0.096f, 2.1f),
			secY(-0.234f, 0.049f, 0.017f, 0.0f, -0.100f, 2.1f),
			secY(-0.198f, 0.083f, 0.019f, 0.0f, -0.103f, 2.1f),
			secY(-0.150f, 0.104f, 0.020f, 0.0f, -0.103f, 2.1f),
			secY(-0.090f, 0.112f, 0.020f, 0.0f, -0.102f, 2.1f),
			secY(-0.030f, 0.104f, 0.020f, 0.0f, -0.103f, 2.1f),
			secY(0.018f, 0.083f, 0.019f, 0.0f, -0.106f, 2.1f),
			secY(0.054f, 0.049f, 0.017f, 0.0f, -0.107f, 2.1f),
			secY(0.070f, 0.016f, 0.010f, 0.0f, -0.107f, 2.1f)
		}, 24, bellyCol, 0.20f, 24.0f);
		// 小配饰：项圈 + 金色铃铛
		regBody(addLoftY(rig.root, "项圈", {
			secY(0.705f, 0.062f, 0.056f, 0.0f, 0.002f, 2.15f),
			secY(0.718f, 0.070f, 0.063f, 0.0f, 0.002f, 2.15f),
			secY(0.740f, 0.068f, 0.061f, 0.0f, 0.002f, 2.15f),
			secY(0.752f, 0.058f, 0.052f, 0.0f, 0.002f, 2.1f)
		}, 20, kit, 0.22f, 30.0f), 1.0f);
		addLoftY(rig.root, "铃铛", {
			secY(0.678f, 0.010f, 0.010f, 0.0f, -0.058f, 2.0f),
			secY(0.690f, 0.021f, 0.020f, 0.0f, -0.064f, 2.0f),
			secY(0.710f, 0.022f, 0.021f, 0.0f, -0.064f, 2.0f),
			secY(0.724f, 0.010f, 0.010f, 0.0f, -0.058f, 2.0f)
		}, 14, glm::vec3(0.98f, 0.78f, 0.22f), 0.45f, 40.0f);
	}
	else if (sp == SPECIES_SHIBA) {
		addLoftY(rig.torso, "柴犬身体", {
			secY(-0.280f, 0.155f, 0.105f, 0.0f, 0.000f, 2.2f),
			secY(-0.240f, 0.178f, 0.122f, 0.0f, 0.000f, 2.2f),
			secY(-0.180f, 0.197f, 0.135f, 0.0f, 0.000f, 2.25f),
			secY(-0.100f, 0.203f, 0.138f, 0.0f, 0.000f, 2.25f),
			secY(-0.020f, 0.199f, 0.132f, 0.0f, 0.000f, 2.25f),
			secY(0.050f, 0.190f, 0.122f, 0.0f, 0.000f, 2.2f),
			secY(0.110f, 0.180f, 0.112f, 0.0f, 0.000f, 2.2f),
			secY(0.145f, 0.165f, 0.102f, 0.0f, 0.000f, 2.15f),
			secY(0.168f, 0.125f, 0.085f, 0.0f, 0.000f, 2.1f),
			secY(0.180f, 0.085f, 0.060f, 0.0f, 0.000f, 2.0f)
		}, 24, bodyCol, 0.20f, 26.0f);
		// 奶油色胸腹
		addLoftY(rig.torso, "柴犬胸腹", {
			secY(-0.240f, 0.018f, 0.012f, 0.0f, -0.119f, 2.1f),
			secY(-0.223f, 0.058f, 0.019f, 0.0f, -0.123f, 2.1f),
			secY(-0.185f, 0.097f, 0.021f, 0.0f, -0.131f, 2.1f),
			secY(-0.134f, 0.123f, 0.022f, 0.0f, -0.134f, 2.1f),
			secY(-0.070f, 0.132f, 0.022f, 0.0f, -0.133f, 2.1f),
			secY(-0.006f, 0.123f, 0.022f, 0.0f, -0.128f, 2.1f),
			secY(0.042f, 0.097f, 0.021f, 0.0f, -0.121f, 2.1f),
			secY(0.083f, 0.058f, 0.019f, 0.0f, -0.113f, 2.1f),
			secY(0.100f, 0.018f, 0.012f, 0.0f, -0.110f, 2.1f)
		}, 24, bellyCol, 0.20f, 24.0f);
		// 小配饰：三角巾 + 垂下的巾角
		regBody(addLoftY(rig.root, "柴犬三角巾", {
			secY(0.685f, 0.092f, 0.022f, 0.0f, -0.100f, 2.2f),
			secY(0.705f, 0.086f, 0.024f, 0.0f, -0.094f, 2.2f),
			secY(0.728f, 0.078f, 0.024f, 0.0f, -0.076f, 2.2f),
			secY(0.742f, 0.066f, 0.020f, 0.0f, -0.056f, 2.2f)
		}, 18, kit, 0.22f, 26.0f), 1.0f);
		regBody(addLoftY(rig.root, "柴犬巾角", {
			secY(0.600f, 0.008f, 0.008f, 0.0f, -0.128f, 2.0f),
			secY(0.625f, 0.028f, 0.014f, 0.0f, -0.124f, 2.0f),
			secY(0.665f, 0.058f, 0.018f, 0.0f, -0.108f, 2.2f),
			secY(0.700f, 0.082f, 0.020f, 0.0f, -0.090f, 2.2f)
		}, 16, kit * 0.92f, 0.20f, 24.0f), 0.92f);
	}
	else if (sp == SPECIES_PANDA) {
		addLoftY(rig.torso, "熊猫身体", {
			secY(-0.370f, 0.158f, 0.116f, 0.0f, 0.000f, 2.25f),
			secY(-0.330f, 0.186f, 0.136f, 0.0f, 0.000f, 2.25f),
			secY(-0.270f, 0.206f, 0.152f, 0.0f, 0.000f, 2.25f),
			secY(-0.190f, 0.216f, 0.160f, 0.0f, 0.000f, 2.25f),
			secY(-0.110f, 0.213f, 0.158f, 0.0f, 0.000f, 2.25f),
			secY(-0.030f, 0.203f, 0.150f, 0.0f, 0.000f, 2.25f),
			secY(0.030f, 0.190f, 0.140f, 0.0f, 0.000f, 2.25f),
			secY(0.080f, 0.175f, 0.128f, 0.0f, 0.000f, 2.2f),
			secY(0.120f, 0.150f, 0.108f, 0.0f, 0.000f, 2.15f),
			secY(0.140f, 0.100f, 0.076f, 0.0f, 0.000f, 2.05f)
		}, 26, bodyCol, 0.20f, 26.0f);
		// 熊猫黑色肩带（包住上胸 + 后背，和黑手臂连成一体）
		addLoftY(rig.torso, "熊猫黑肩带", {
			secY(-0.025f, 0.205f, 0.152f, 0.0f, 0.000f, 2.25f),
			secY(0.030f, 0.194f, 0.142f, 0.0f, 0.000f, 2.25f),
			secY(0.080f, 0.181f, 0.131f, 0.0f, 0.000f, 2.2f),
			secY(0.120f, 0.156f, 0.111f, 0.0f, 0.000f, 2.15f),
			secY(0.130f, 0.128f, 0.090f, 0.0f, 0.000f, 2.1f)
		}, 24, fur, 0.20f, 26.0f);
		// 小配饰：彩色围巾 + 垂在胸前的巾条
		regBody(addLoftY(rig.root, "熊猫围巾", {
			secY(0.660f, 0.085f, 0.040f, 0.0f, -0.088f, 2.2f),
			secY(0.678f, 0.090f, 0.042f, 0.0f, -0.088f, 2.2f),
			secY(0.698f, 0.085f, 0.040f, 0.0f, -0.082f, 2.2f),
			secY(0.712f, 0.070f, 0.032f, 0.0f, -0.070f, 2.2f)
		}, 20, kit, 0.22f, 26.0f), 1.0f);
		regBody(addLoftY(rig.root, "熊猫围巾条", {
			secY(0.540f, 0.022f, 0.012f, -0.060f, -0.152f, 2.2f),
			secY(0.560f, 0.028f, 0.014f, -0.060f, -0.148f, 2.2f),
			secY(0.610f, 0.030f, 0.015f, -0.060f, -0.140f, 2.2f),
			secY(0.660f, 0.032f, 0.016f, -0.060f, -0.120f, 2.2f),
			secY(0.690f, 0.030f, 0.015f, -0.060f, -0.105f, 2.2f)
		}, 16, kit * 0.92f, 0.20f, 24.0f), 0.92f);
	}
	else if (sp == SPECIES_RABBIT) {
		addLoftY(rig.torso, "兔子身体", {
			secY(-0.350f, 0.148f, 0.118f, 0.0f, 0.000f, 2.2f),
			secY(-0.310f, 0.176f, 0.138f, 0.0f, 0.000f, 2.2f),
			secY(-0.250f, 0.196f, 0.152f, 0.0f, 0.000f, 2.25f),
			secY(-0.170f, 0.202f, 0.156f, 0.0f, 0.000f, 2.25f),
			secY(-0.090f, 0.192f, 0.148f, 0.0f, 0.000f, 2.25f),
			secY(-0.010f, 0.178f, 0.138f, 0.0f, 0.000f, 2.2f),
			secY(0.070f, 0.166f, 0.126f, 0.0f, 0.000f, 2.2f),
			secY(0.130f, 0.155f, 0.116f, 0.0f, 0.000f, 2.15f),
			secY(0.160f, 0.115f, 0.086f, 0.0f, 0.000f, 2.1f)
		}, 24, bodyCol, 0.20f, 26.0f);
		// 白色肚皮
		addLoftY(rig.torso, "兔子肚皮", {
			secY(-0.310f, 0.018f, 0.012f, 0.0f, -0.136f, 2.1f),
			secY(-0.291f, 0.058f, 0.019f, 0.0f, -0.143f, 2.1f),
			secY(-0.248f, 0.099f, 0.021f, 0.0f, -0.151f, 2.1f),
			secY(-0.191f, 0.124f, 0.022f, 0.0f, -0.154f, 2.1f),
			secY(-0.120f, 0.134f, 0.022f, 0.0f, -0.149f, 2.1f),
			secY(-0.049f, 0.124f, 0.022f, 0.0f, -0.139f, 2.1f),
			secY(0.008f, 0.099f, 0.021f, 0.0f, -0.132f, 2.1f),
			secY(0.051f, 0.058f, 0.019f, 0.0f, -0.126f, 2.1f),
			secY(0.070f, 0.018f, 0.012f, 0.0f, -0.124f, 2.1f)
		}, 24, bellyCol, 0.20f, 24.0f);
		// 小配饰：领口蝴蝶结
		regBody(addLoftY(rig.root, "蝴蝶结左", {
			secY(0.654f, 0.010f, 0.010f, -0.066f, -0.128f, 2.0f),
			secY(0.675f, 0.028f, 0.016f, -0.060f, -0.132f, 2.2f),
			secY(0.696f, 0.010f, 0.010f, -0.066f, -0.128f, 2.0f)
		}, 14, kit, 0.24f, 28.0f), 1.0f);
		regBody(addLoftY(rig.root, "蝴蝶结右", {
			secY(0.654f, 0.010f, 0.010f, 0.066f, -0.128f, 2.0f),
			secY(0.675f, 0.028f, 0.016f, 0.060f, -0.132f, 2.2f),
			secY(0.696f, 0.010f, 0.010f, 0.066f, -0.128f, 2.0f)
		}, 14, kit, 0.24f, 28.0f), 1.0f);
		regBody(addLoftY(rig.root, "蝴蝶结心", {
			secY(0.655f, 0.012f, 0.010f, 0.0f, -0.134f, 2.0f),
			secY(0.675f, 0.020f, 0.015f, 0.0f, -0.138f, 2.0f),
			secY(0.695f, 0.012f, 0.010f, 0.0f, -0.134f, 2.0f)
		}, 14, kit * 0.9f, 0.24f, 28.0f), 0.9f);
	}
	else if (sp == SPECIES_PENGUIN) {
		// 企鹅：大蛋形身子，深色背毛
		addLoftY(rig.torso, "企鹅身体", {
			secY(-0.450f, 0.065f, 0.065f, 0.0f, 0.000f, 2.05f),
			secY(-0.410f, 0.140f, 0.120f, 0.0f, 0.000f, 2.1f),
			secY(-0.350f, 0.196f, 0.165f, 0.0f, 0.000f, 2.15f),
			secY(-0.270f, 0.220f, 0.188f, 0.0f, 0.000f, 2.15f),
			secY(-0.170f, 0.224f, 0.192f, 0.0f, 0.000f, 2.15f),
			secY(-0.070f, 0.206f, 0.176f, 0.0f, 0.000f, 2.15f),
			secY(0.030f, 0.178f, 0.152f, 0.0f, 0.000f, 2.15f),
			secY(0.130f, 0.148f, 0.128f, 0.0f, 0.000f, 2.15f),
			secY(0.210f, 0.112f, 0.098f, 0.0f, 0.000f, 2.1f),
			secY(0.260f, 0.075f, 0.068f, 0.0f, 0.000f, 2.05f)
		}, 28, bodyCol, 0.28f, 30.0f);
		// 白色大肚皮（前半面，略凸出身体表面）
		addLoftY(rig.torso, "企鹅白肚皮", {
			secY(-0.410f, 0.020f, 0.012f, 0.0f, -0.118f, 2.1f),
			secY(-0.384f, 0.079f, 0.022f, 0.0f, -0.140f, 2.1f),
			secY(-0.326f, 0.135f, 0.028f, 0.0f, -0.169f, 2.1f),
			secY(-0.248f, 0.169f, 0.030f, 0.0f, -0.188f, 2.1f),
			secY(-0.150f, 0.182f, 0.030f, 0.0f, -0.190f, 2.1f),
			secY(-0.053f, 0.169f, 0.030f, 0.0f, -0.172f, 2.1f),
			secY(0.026f, 0.135f, 0.028f, 0.0f, -0.151f, 2.1f),
			secY(0.084f, 0.079f, 0.022f, 0.0f, -0.137f, 2.1f),
			secY(0.110f, 0.020f, 0.014f, 0.0f, -0.122f, 2.1f)
		}, 24, bellyCol, 0.26f, 28.0f);
		// 小配饰：彩色围巾 + 垂下的巾条
		regBody(addLoftY(rig.root, "企鹅围巾", {
			secY(0.770f, 0.118f, 0.102f, 0.0f, 0.002f, 2.15f),
			secY(0.788f, 0.128f, 0.108f, 0.0f, 0.002f, 2.15f),
			secY(0.810f, 0.122f, 0.102f, 0.0f, 0.002f, 2.15f),
			secY(0.828f, 0.104f, 0.090f, 0.0f, 0.002f, 2.1f)
		}, 22, kit, 0.24f, 28.0f), 1.0f);
		regBody(addLoftY(rig.root, "企鹅围巾条", {
			secY(0.500f, 0.028f, 0.012f, -0.085f, -0.196f, 2.2f),
			secY(0.540f, 0.030f, 0.013f, -0.082f, -0.196f, 2.2f),
			secY(0.620f, 0.030f, 0.014f, -0.076f, -0.184f, 2.2f),
			secY(0.700f, 0.030f, 0.014f, -0.070f, -0.156f, 2.2f),
			secY(0.760f, 0.028f, 0.013f, -0.066f, -0.122f, 2.2f),
			secY(0.795f, 0.022f, 0.012f, -0.062f, -0.098f, 2.2f)
		}, 16, kit * 0.92f, 0.22f, 26.0f), 0.92f);
	}

	else if (sp == SPECIES_FOX) {
		addLoftY(rig.torso, "狐狸身体", {
			secY(-0.290f, 0.132f, 0.088f, 0.0f, 0.000f, 2.10f),
			secY(-0.240f, 0.152f, 0.100f, 0.0f, 0.000f, 2.10f),
			secY(-0.170f, 0.163f, 0.106f, 0.0f, 0.000f, 2.10f),
			secY(-0.090f, 0.158f, 0.102f, 0.0f, 0.000f, 2.05f),
			secY(-0.010f, 0.156f, 0.100f, 0.0f, 0.000f, 2.05f),
			secY(0.070f, 0.168f, 0.104f, 0.0f, 0.000f, 2.05f),
			secY(0.130f, 0.178f, 0.106f, 0.0f, 0.000f, 2.05f),
			secY(0.170f, 0.185f, 0.104f, 0.0f, 0.000f, 2.05f),
			secY(0.195f, 0.160f, 0.090f, 0.0f, 0.000f, 2.00f),
			secY(0.208f, 0.105f, 0.068f, 0.0f, 0.000f, 2.00f)
		}, 24, bodyCol, 0.20f, 26.0f);
		// 白色胸腹毛
		addLoftY(rig.torso, "狐狸白肚皮", {
			secY(-0.320f, 0.014f, 0.010f, 0.0f, -0.095f, 2.1f),
			secY(-0.298f, 0.038f, 0.016f, 0.0f, -0.099f, 2.1f),
			secY(-0.251f, 0.064f, 0.018f, 0.0f, -0.107f, 2.1f),
			secY(-0.183f, 0.080f, 0.018f, 0.0f, -0.109f, 2.1f),
			secY(-0.100f, 0.086f, 0.018f, 0.0f, -0.107f, 2.1f),
			secY(-0.017f, 0.080f, 0.018f, 0.0f, -0.104f, 2.1f),
			secY(0.051f, 0.064f, 0.018f, 0.0f, -0.107f, 2.1f),
			secY(0.098f, 0.038f, 0.016f, 0.0f, -0.109f, 2.1f),
			secY(0.120f, 0.014f, 0.010f, 0.0f, -0.110f, 2.1f)
		}, 22, bellyCol, 0.20f, 24.0f);
		// 配饰：小围巾 + 垂下的巾角
		regBody(addLoftY(rig.root, "狐狸围巾", {
			secY(0.735f, 0.068f, 0.052f, 0.0f, 0.002f, 2.15f),
			secY(0.754f, 0.074f, 0.056f, 0.0f, 0.002f, 2.15f),
			secY(0.772f, 0.068f, 0.052f, 0.0f, 0.002f, 2.15f),
			secY(0.784f, 0.055f, 0.044f, 0.0f, 0.002f, 2.1f)
		}, 20, kit, 0.22f, 26.0f), 1.0f);
		regBody(addLoftY(rig.root, "狐狸巾角", {
			secY(0.590f, 0.006f, 0.006f, -0.035f, -0.110f, 2.0f),
			secY(0.620f, 0.026f, 0.012f, -0.032f, -0.112f, 2.0f),
			secY(0.660f, 0.046f, 0.014f, -0.028f, -0.112f, 2.2f),
			secY(0.700f, 0.060f, 0.016f, -0.024f, -0.104f, 2.2f),
			secY(0.730f, 0.068f, 0.018f, -0.020f, -0.088f, 2.2f)
		}, 16, kit * 0.92f, 0.20f, 24.0f), 0.92f);
	}
	else if (sp == SPECIES_CORGI) {
		addLoftY(rig.torso, "柯基身体", {
			secY(-0.390f, 0.130f, 0.098f, 0.0f, 0.000f, 2.15f),
			secY(-0.350f, 0.165f, 0.120f, 0.0f, 0.000f, 2.15f),
			secY(-0.290f, 0.187f, 0.133f, 0.0f, 0.000f, 2.20f),
			secY(-0.210f, 0.197f, 0.137f, 0.0f, 0.000f, 2.20f),
			secY(-0.110f, 0.199f, 0.136f, 0.0f, 0.000f, 2.20f),
			secY(-0.030f, 0.195f, 0.131f, 0.0f, 0.000f, 2.20f),
			secY(0.030f, 0.185f, 0.120f, 0.0f, 0.000f, 2.15f),
			secY(0.070f, 0.170f, 0.108f, 0.0f, 0.000f, 2.10f),
			secY(0.095f, 0.130f, 0.086f, 0.0f, 0.000f, 2.05f),
			secY(0.108f, 0.085f, 0.060f, 0.0f, 0.000f, 2.00f)
		}, 24, bodyCol, 0.20f, 26.0f);
		// 白胸白肚皮
		addLoftY(rig.torso, "柯基白胸", {
			secY(-0.290f, 0.018f, 0.012f, 0.0f, -0.130f, 2.1f),
			secY(-0.268f, 0.054f, 0.019f, 0.0f, -0.134f, 2.1f),
			secY(-0.235f, 0.087f, 0.021f, 0.0f, -0.133f, 2.1f),
			secY(-0.184f, 0.115f, 0.021f, 0.0f, -0.134f, 2.1f),
			secY(-0.120f, 0.125f, 0.021f, 0.0f, -0.133f, 2.1f),
			secY(-0.056f, 0.115f, 0.021f, 0.0f, -0.130f, 2.1f),
			secY(-0.005f, 0.087f, 0.021f, 0.0f, -0.123f, 2.1f),
			secY(0.029f, 0.054f, 0.019f, 0.0f, -0.117f, 2.1f),
			secY(0.050f, 0.018f, 0.012f, 0.0f, -0.110f, 2.1f)
		}, 22, bellyCol, 0.20f, 24.0f);
		// 配饰：三角巾 + 垂下的巾角
		regBody(addLoftY(rig.root, "柯基三角巾", {
			secY(0.620f, 0.085f, 0.036f, 0.0f, -0.076f, 2.2f),
			secY(0.638f, 0.092f, 0.040f, 0.0f, -0.074f, 2.2f),
			secY(0.658f, 0.086f, 0.038f, 0.0f, -0.070f, 2.2f),
			secY(0.672f, 0.070f, 0.030f, 0.0f, -0.062f, 2.2f)
		}, 18, kit, 0.22f, 26.0f), 1.0f);
		regBody(addLoftY(rig.root, "柯基巾角", {
			secY(0.540f, 0.008f, 0.008f, 0.0f, -0.130f, 2.0f),
			secY(0.565f, 0.030f, 0.012f, 0.0f, -0.132f, 2.0f),
			secY(0.600f, 0.060f, 0.016f, 0.0f, -0.126f, 2.2f),
			secY(0.630f, 0.085f, 0.018f, 0.0f, -0.106f, 2.2f),
			secY(0.655f, 0.090f, 0.018f, 0.0f, -0.082f, 2.2f)
		}, 16, kit * 0.92f, 0.20f, 24.0f), 0.92f);
	}
	else if (sp == SPECIES_HAMSTER) {
		addLoftY(rig.torso, "仓鼠身体", {
			secY(-0.470f, 0.100f, 0.090f, 0.0f, 0.000f, 2.05f),
			secY(-0.430f, 0.170f, 0.150f, 0.0f, 0.000f, 2.10f),
			secY(-0.370f, 0.215f, 0.180f, 0.0f, 0.000f, 2.15f),
			secY(-0.290f, 0.240f, 0.200f, 0.0f, 0.000f, 2.15f),
			secY(-0.190f, 0.245f, 0.205f, 0.0f, 0.000f, 2.15f),
			secY(-0.110f, 0.235f, 0.195f, 0.0f, 0.000f, 2.15f),
			secY(-0.030f, 0.210f, 0.175f, 0.0f, 0.000f, 2.15f),
			secY(0.030f, 0.180f, 0.150f, 0.0f, 0.000f, 2.10f),
			secY(0.080f, 0.140f, 0.115f, 0.0f, 0.000f, 2.05f),
			secY(0.110f, 0.090f, 0.075f, 0.0f, 0.000f, 2.00f)
		}, 26, bodyCol, 0.20f, 26.0f);
		// 白色大肚皮
		addLoftY(rig.torso, "仓鼠白肚皮", {
			secY(-0.400f, 0.024f, 0.014f, 0.0f, -0.158f, 2.1f),
			secY(-0.376f, 0.076f, 0.024f, 0.0f, -0.174f, 2.1f),
			secY(-0.322f, 0.130f, 0.028f, 0.0f, -0.190f, 2.1f),
			secY(-0.250f, 0.162f, 0.028f, 0.0f, -0.199f, 2.1f),
			secY(-0.160f, 0.175f, 0.028f, 0.0f, -0.199f, 2.1f),
			secY(-0.070f, 0.162f, 0.028f, 0.0f, -0.183f, 2.1f),
			secY(-0.001f, 0.130f, 0.028f, 0.0f, -0.157f, 2.1f),
			secY(0.056f, 0.076f, 0.024f, 0.0f, -0.133f, 2.1f),
			secY(0.080f, 0.024f, 0.014f, 0.0f, -0.113f, 2.1f)
		}, 24, bellyCol, 0.20f, 24.0f);
		// 配饰：胸前小领结
		regBody(addLoftY(rig.root, "仓鼠领结左", {
			secY(0.548f, 0.010f, 0.010f, -0.058f, -0.168f, 2.0f),
			secY(0.566f, 0.026f, 0.016f, -0.052f, -0.172f, 2.2f),
			secY(0.584f, 0.010f, 0.010f, -0.058f, -0.168f, 2.0f)
		}, 14, kit, 0.24f, 28.0f), 1.0f);
		regBody(addLoftY(rig.root, "仓鼠领结右", {
			secY(0.548f, 0.010f, 0.010f, 0.058f, -0.168f, 2.0f),
			secY(0.566f, 0.026f, 0.016f, 0.052f, -0.172f, 2.2f),
			secY(0.584f, 0.010f, 0.010f, 0.058f, -0.168f, 2.0f)
		}, 14, kit, 0.24f, 28.0f), 1.0f);
		regBody(addLoftY(rig.root, "仓鼠领结心", {
			secY(0.550f, 0.012f, 0.010f, 0.0f, -0.174f, 2.0f),
			secY(0.566f, 0.019f, 0.015f, 0.0f, -0.178f, 2.0f),
			secY(0.582f, 0.012f, 0.010f, 0.0f, -0.174f, 2.0f)
		}, 14, kit * 0.9f, 0.24f, 28.0f), 0.9f);
	}
	else if (sp == SPECIES_BEAR) {
		addLoftY(rig.torso, "小熊身体", {
			secY(-0.350f, 0.165f, 0.125f, 0.0f, 0.000f, 2.20f),
			secY(-0.310f, 0.195f, 0.150f, 0.0f, 0.000f, 2.20f),
			secY(-0.250f, 0.218f, 0.170f, 0.0f, 0.000f, 2.25f),
			secY(-0.170f, 0.230f, 0.180f, 0.0f, 0.000f, 2.25f),
			secY(-0.090f, 0.228f, 0.178f, 0.0f, 0.000f, 2.25f),
			secY(-0.010f, 0.215f, 0.165f, 0.0f, 0.000f, 2.25f),
			secY(0.060f, 0.200f, 0.150f, 0.0f, 0.000f, 2.20f),
			secY(0.110f, 0.180f, 0.132f, 0.0f, 0.000f, 2.15f),
			secY(0.140f, 0.145f, 0.108f, 0.0f, 0.000f, 2.10f),
			secY(0.158f, 0.095f, 0.075f, 0.0f, 0.000f, 2.05f)
		}, 26, bodyCol, 0.20f, 26.0f);
		// 浅棕色大肚皮
		addLoftY(rig.torso, "小熊肚皮", {
			secY(-0.310f, 0.022f, 0.014f, 0.0f, -0.148f, 2.1f),
			secY(-0.287f, 0.068f, 0.023f, 0.0f, -0.159f, 2.1f),
			secY(-0.239f, 0.116f, 0.025f, 0.0f, -0.171f, 2.1f),
			secY(-0.176f, 0.143f, 0.025f, 0.0f, -0.177f, 2.1f),
			secY(-0.100f, 0.155f, 0.025f, 0.0f, -0.176f, 2.1f),
			secY(-0.024f, 0.143f, 0.025f, 0.0f, -0.164f, 2.1f),
			secY(0.035f, 0.116f, 0.025f, 0.0f, -0.153f, 2.1f),
			secY(0.082f, 0.068f, 0.023f, 0.0f, -0.140f, 2.1f),
			secY(0.110f, 0.022f, 0.014f, 0.0f, -0.130f, 2.1f)
		}, 24, bellyCol, 0.20f, 24.0f);
		// 配饰：围巾 + 垂下的巾条
		regBody(addLoftY(rig.root, "小熊围巾", {
			secY(0.675f, 0.080f, 0.044f, 0.0f, -0.080f, 2.2f),
			secY(0.695f, 0.090f, 0.048f, 0.0f, -0.078f, 2.2f),
			secY(0.715f, 0.084f, 0.044f, 0.0f, -0.070f, 2.2f),
			secY(0.730f, 0.070f, 0.036f, 0.0f, -0.058f, 2.2f)
		}, 20, kit, 0.22f, 26.0f), 1.0f);
		regBody(addLoftY(rig.root, "小熊围巾条", {
			secY(0.540f, 0.024f, 0.012f, 0.055f, -0.160f, 2.2f),
			secY(0.575f, 0.030f, 0.014f, 0.055f, -0.164f, 2.2f),
			secY(0.620f, 0.032f, 0.015f, 0.055f, -0.166f, 2.2f),
			secY(0.665f, 0.032f, 0.015f, 0.055f, -0.150f, 2.2f),
			secY(0.695f, 0.030f, 0.014f, 0.055f, -0.125f, 2.2f)
		}, 16, kit * 0.92f, 0.20f, 24.0f), 0.92f);
	}

	// ---- 尾巴（每种动物不一样，都挂在躯干上随身体摆动） ----
	if (sp == SPECIES_CAT) {
		// 橘猫：向右上方卷起的细长虎斑尾 + 奶油色尾尖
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
	}
	else if (sp == SPECIES_SHIBA) {
		// 柴犬：粗壮、卷成一圈搭在背上的卷尾，尾尖奶油色
		addLoftY(rig.torso, "柴犬尾巴", {
			secY(-0.250f, 0.042f, 0.040f, 0.005f, 0.110f, 2.0f),
			secY(-0.225f, 0.058f, 0.053f, 0.050f, 0.175f, 2.0f),
			secY(-0.185f, 0.063f, 0.057f, 0.105f, 0.215f, 2.0f),
			secY(-0.135f, 0.059f, 0.053f, 0.150f, 0.222f, 2.0f),
			secY(-0.090f, 0.052f, 0.047f, 0.168f, 0.202f, 2.0f),
			secY(-0.052f, 0.042f, 0.038f, 0.160f, 0.162f, 2.0f),
			secY(-0.028f, 0.027f, 0.025f, 0.138f, 0.128f, 2.0f),
			secY(-0.016f, 0.011f, 0.011f, 0.120f, 0.108f, 2.0f)
		}, 18, fur, 0.22f, 28.0f);
		addLoftY(rig.torso, "柴犬尾尖", {
			secY(-0.044f, 0.045f, 0.041f, 0.162f, 0.170f, 2.0f),
			secY(-0.028f, 0.030f, 0.029f, 0.140f, 0.127f, 2.0f),
			secY(-0.014f, 0.014f, 0.014f, 0.119f, 0.107f, 2.0f)
		}, 18, cream, 0.22f, 28.0f);
	}
	else if (sp == SPECIES_PANDA) {
		// 熊猫：屁股后面一球白色小尾巴
		addLoftY(rig.torso, "熊猫尾球", {
			secY(-0.362f, 0.020f, 0.020f, 0.0f, 0.122f, 2.0f),
			secY(-0.345f, 0.041f, 0.037f, 0.0f, 0.136f, 2.0f),
			secY(-0.318f, 0.052f, 0.047f, 0.0f, 0.142f, 2.0f),
			secY(-0.290f, 0.045f, 0.041f, 0.0f, 0.136f, 2.0f),
			secY(-0.264f, 0.020f, 0.018f, 0.0f, 0.122f, 2.0f)
		}, 18, cream, 0.24f, 26.0f);
	}
	else if (sp == SPECIES_RABBIT) {
		// 兔子：蓬松的大圆球尾巴
		addLoftY(rig.torso, "兔尾球", {
			secY(-0.346f, 0.022f, 0.022f, 0.0f, 0.140f, 2.0f),
			secY(-0.328f, 0.050f, 0.046f, 0.0f, 0.158f, 2.0f),
			secY(-0.300f, 0.065f, 0.060f, 0.0f, 0.168f, 2.0f),
			secY(-0.268f, 0.056f, 0.052f, 0.0f, 0.162f, 2.0f),
			secY(-0.238f, 0.032f, 0.030f, 0.0f, 0.144f, 2.0f)
		}, 20, cream, 0.24f, 26.0f);
	}
	else if (sp == SPECIES_PENGUIN) {
		// 企鹅：短小的黑色尾楔
		addLoftY(rig.torso, "企鹅尾巴", {
			secY(-0.392f, 0.040f, 0.034f, 0.0f, 0.140f, 2.0f),
			secY(-0.365f, 0.034f, 0.028f, 0.004f, 0.170f, 2.0f),
			secY(-0.335f, 0.022f, 0.019f, 0.006f, 0.202f, 2.0f),
			secY(-0.310f, 0.008f, 0.008f, 0.006f, 0.228f, 2.0f)
		}, 16, fur, 0.24f, 26.0f);
	}

	else if (sp == SPECIES_FOX) {
		// 狐狸：又大又蓬松的橘红大尾巴，斜着翘到身后，白色尾尖
		addLoftY(rig.torso, "狐狸大尾巴", {
			secY(-0.250f, 0.036f, 0.036f, 0.000f, 0.085f, 2.05f),
			secY(-0.220f, 0.062f, 0.055f, 0.045f, 0.130f, 2.05f),
			secY(-0.160f, 0.088f, 0.078f, 0.100f, 0.170f, 2.05f),
			secY(-0.080f, 0.092f, 0.082f, 0.150f, 0.190f, 2.05f),
			secY(0.000f, 0.078f, 0.070f, 0.185f, 0.180f, 2.05f),
			secY(0.060f, 0.058f, 0.052f, 0.205f, 0.150f, 2.05f),
			secY(0.100f, 0.034f, 0.032f, 0.216f, 0.125f, 2.0f),
			secY(0.122f, 0.012f, 0.012f, 0.222f, 0.112f, 2.0f)
		}, 22, fur, 0.22f, 28.0f);
		addLoftY(rig.torso, "狐狸白尾尖", {
			secY(0.010f, 0.083f, 0.074f, 0.181f, 0.181f, 2.05f),
			secY(0.060f, 0.064f, 0.057f, 0.204f, 0.151f, 2.05f),
			secY(0.100f, 0.040f, 0.037f, 0.216f, 0.126f, 2.0f),
			secY(0.124f, 0.014f, 0.014f, 0.222f, 0.112f, 2.0f)
		}, 20, cream, 0.22f, 28.0f);
	}
	else if (sp == SPECIES_CORGI) {
		// 柯基：屁股后面一小团奶油色短尾巴
		addLoftY(rig.torso, "柯基短尾", {
			secY(-0.322f, 0.018f, 0.018f, 0.0f, 0.125f, 2.0f),
			secY(-0.302f, 0.040f, 0.036f, 0.0f, 0.146f, 2.0f),
			secY(-0.276f, 0.050f, 0.045f, 0.0f, 0.156f, 2.0f),
			secY(-0.252f, 0.040f, 0.036f, 0.0f, 0.148f, 2.0f),
			secY(-0.234f, 0.016f, 0.016f, 0.0f, 0.130f, 2.0f)
		}, 18, cream, 0.24f, 26.0f);
	}
	else if (sp == SPECIES_HAMSTER) {
		// 仓鼠：一个很小很短的粉色/奶黄小尾球
		addLoftY(rig.torso, "仓鼠小尾巴", {
			secY(-0.452f, 0.012f, 0.012f, 0.0f, 0.198f, 2.0f),
			secY(-0.436f, 0.026f, 0.024f, 0.0f, 0.212f, 2.0f),
			secY(-0.414f, 0.032f, 0.030f, 0.0f, 0.220f, 2.0f),
			secY(-0.394f, 0.026f, 0.024f, 0.0f, 0.214f, 2.0f),
			secY(-0.378f, 0.010f, 0.010f, 0.0f, 0.202f, 2.0f)
		}, 16, pawCol, 0.24f, 26.0f);
	}
	else if (sp == SPECIES_BEAR) {
		// 小熊：圆圆的棕色小尾巴
		addLoftY(rig.torso, "小熊短尾", {
			secY(-0.342f, 0.020f, 0.020f, 0.0f, 0.150f, 2.0f),
			secY(-0.322f, 0.044f, 0.040f, 0.0f, 0.168f, 2.0f),
			secY(-0.294f, 0.056f, 0.051f, 0.0f, 0.178f, 2.0f),
			secY(-0.266f, 0.045f, 0.041f, 0.0f, 0.170f, 2.0f),
			secY(-0.242f, 0.020f, 0.018f, 0.0f, 0.154f, 2.0f)
		}, 18, fur, 0.24f, 26.0f);
	}

	// ---- 脖子（按物种粗细）+ 头（位置 / 大小按体型调整；不再有统一白色领口） ----
	float neckBot = shoulderY - 0.015f;
	float neckTop = headY - 0.040f;
	float nr = (sp == SPECIES_PENGUIN) ? 0.074f : ((sp == SPECIES_PANDA) ? 0.052f : 0.046f);
	addLoftY(rig.root, "脖子", {
		secY(neckBot, nr * 1.14f, nr * 1.02f, 0.0f, 0.002f, 2.0f),
		secY(neckBot + (neckTop - neckBot) * 0.25f, nr, nr * 0.92f, 0.0f, 0.002f, 2.0f),
		secY(neckBot + (neckTop - neckBot) * 0.60f, nr * 0.94f, nr * 0.90f, 0.0f, 0.002f, 2.0f),
		secY(neckTop, nr * 1.02f, nr * 0.96f, 0.0f, 0.000f, 2.0f)
	}, 16, neckCol, 0.32f, 30.0f);

	SceneNode* head = addNode("头", rig.root, glm::vec3(0.0f, headY, 0.0f), glm::vec3(0.0f), glm::vec3(headScale));
	if (sp == SPECIES_CAT) {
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
	}, 24, headCol, 0.22f, 28.0f);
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

	}
	else if (sp == SPECIES_SHIBA) {
		// 柴犬：略宽的圆头 + 立耳 + 奶油色口鼻 / 脸颊 + 黑鼻头
		addLoftY(head, "头部", {
			secY(-0.160f, 0.016f, 0.020f, 0.0f, -0.012f, 2.0f),
			secY(-0.148f, 0.040f, 0.048f, 0.0f, -0.010f, 2.0f),
			secY(-0.132f, 0.066f, 0.076f, 0.0f, -0.006f, 2.0f),
			secY(-0.115f, 0.090f, 0.096f, 0.0f, -0.004f, 2.0f),
			secY(-0.103f, 0.1000f, 0.1000f, 0.0f, 0.000f, 2.0f),
			secY(-0.080f, 0.1190f, 0.1190f, 0.0f, 0.000f, 2.0f),
			secY(-0.040f, 0.1375f, 0.1375f, 0.0f, 0.000f, 2.0f),
			secY(0.000f, 0.1430f, 0.1430f, 0.0f, 0.000f, 2.0f),
			secY(0.040f, 0.1373f, 0.1373f, 0.0f, 0.000f, 2.0f),
			secY(0.080f, 0.1185f, 0.1185f, 0.0f, 0.000f, 2.0f),
			secY(0.103f, 0.0992f, 0.0992f, 0.0f, 0.000f, 2.0f),
			secY(0.115f, 0.0840f, 0.0860f, 0.0f, 0.000f, 2.0f),
			secY(0.130f, 0.0600f, 0.0630f, 0.0f, 0.000f, 2.0f),
			secY(0.142f, 0.0320f, 0.0340f, 0.0f, 0.000f, 2.0f),
			secY(0.150f, 0.0100f, 0.0110f, 0.0f, 0.000f, 2.0f)
		}, 24, headCol, 0.22f, 28.0f);
		// 柴犬立耳：比猫耳短、厚、更直
		for (int s = 0; s < 2; s++) {
			float sgn = (s == 0) ? -1.0f : 1.0f;
			addLoftY(head, (s == 0) ? "左狗耳" : "右狗耳", {
				secY(0.088f, 0.050f, 0.040f, sgn * 0.094f, 0.006f, 2.0f),
				secY(0.110f, 0.045f, 0.035f, sgn * 0.103f, 0.006f, 2.0f),
				secY(0.136f, 0.035f, 0.027f, sgn * 0.111f, 0.006f, 2.0f),
				secY(0.158f, 0.023f, 0.018f, sgn * 0.117f, 0.006f, 2.0f),
				secY(0.174f, 0.011f, 0.009f, sgn * 0.120f, 0.006f, 2.0f),
				secY(0.182f, 0.003f, 0.003f, sgn * 0.121f, 0.006f, 2.0f)
			}, 14, earCol, 0.22f, 28.0f);
			addLoftY(head, (s == 0) ? "左狗耳内" : "右狗耳内", {
				secY(0.102f, 0.025f, 0.010f, sgn * 0.099f, -0.028f, 2.0f),
				secY(0.122f, 0.019f, 0.008f, sgn * 0.105f, -0.026f, 2.0f),
				secY(0.142f, 0.012f, 0.005f, sgn * 0.111f, -0.024f, 2.0f),
				secY(0.158f, 0.005f, 0.003f, sgn * 0.115f, -0.022f, 2.0f)
			}, 12, innerEar, 0.18f, 24.0f);
		}
		// 奶油色脸颊绒毛
		for (int s = 0; s < 2; s++) {
			float sgn = (s == 0) ? -1.0f : 1.0f;
			addLoftY(head, (s == 0) ? "左脸颊毛" : "右脸颊毛", {
				secY(-0.078f, 0.012f, 0.015f, sgn * 0.153f, -0.012f, 2.0f),
				secY(-0.056f, 0.023f, 0.025f, sgn * 0.148f, -0.010f, 2.0f),
				secY(-0.030f, 0.031f, 0.031f, sgn * 0.141f, -0.006f, 2.0f),
				secY(-0.004f, 0.029f, 0.029f, sgn * 0.135f, -0.002f, 2.0f),
				secY(0.017f, 0.019f, 0.021f, sgn * 0.128f, 0.000f, 2.0f)
			}, 12, cream, 0.18f, 24.0f);
		}
		// 微微前探的奶油色口鼻
		addLoftY(head, "口鼻", {
			secY(-0.152f, 0.032f, 0.024f, 0.0f, -0.084f, 2.2f),
			secY(-0.140f, 0.052f, 0.038f, 0.0f, -0.092f, 2.2f),
			secY(-0.126f, 0.064f, 0.048f, 0.0f, -0.100f, 2.2f),
			secY(-0.113f, 0.060f, 0.047f, 0.0f, -0.104f, 2.2f),
			secY(-0.103f, 0.046f, 0.036f, 0.0f, -0.102f, 2.1f)
		}, 18, cream, 0.22f, 26.0f);
		addLoftY(head, "狗鼻子", {
			secY(-0.132f, 0.008f, 0.006f, 0.0f, -0.151f, 2.0f),
			secY(-0.124f, 0.018f, 0.011f, 0.0f, -0.148f, 2.0f),
			secY(-0.114f, 0.024f, 0.013f, 0.0f, -0.142f, 2.0f),
			secY(-0.107f, 0.014f, 0.008f, 0.0f, -0.136f, 2.0f)
		}, 12, nosePink, 0.32f, 30.0f);
	}
	else if (sp == SPECIES_PANDA) {
		// 熊猫：白色圆头 + 两个圆滚滚的黑耳朵
		addLoftY(head, "头部", {
			secY(-0.158f, 0.018f, 0.022f, 0.0f, -0.010f, 2.0f),
			secY(-0.146f, 0.044f, 0.052f, 0.0f, -0.008f, 2.0f),
			secY(-0.130f, 0.070f, 0.080f, 0.0f, -0.005f, 2.0f),
			secY(-0.114f, 0.094f, 0.100f, 0.0f, -0.003f, 2.0f),
			secY(-0.103f, 0.1020f, 0.1020f, 0.0f, 0.000f, 2.0f),
			secY(-0.080f, 0.1210f, 0.1210f, 0.0f, 0.000f, 2.0f),
			secY(-0.040f, 0.1390f, 0.1390f, 0.0f, 0.000f, 2.0f),
			secY(0.000f, 0.1435f, 0.1435f, 0.0f, 0.000f, 2.0f),
			secY(0.040f, 0.1378f, 0.1378f, 0.0f, 0.000f, 2.0f),
			secY(0.080f, 0.1185f, 0.1185f, 0.0f, 0.000f, 2.0f),
			secY(0.103f, 0.0992f, 0.0992f, 0.0f, 0.000f, 2.0f),
			secY(0.115f, 0.0840f, 0.0860f, 0.0f, 0.000f, 2.0f),
			secY(0.130f, 0.0600f, 0.0630f, 0.0f, 0.000f, 2.0f),
			secY(0.142f, 0.0320f, 0.0340f, 0.0f, 0.000f, 2.0f),
			secY(0.150f, 0.0100f, 0.0110f, 0.0f, 0.000f, 2.0f)
		}, 24, headCol, 0.22f, 28.0f);
		for (int s = 0; s < 2; s++) {
			float sgn = (s == 0) ? -1.0f : 1.0f;
			addLoftY(head, (s == 0) ? "左熊猫耳" : "右熊猫耳", {
				secY(0.078f, 0.052f, 0.043f, sgn * 0.100f, 0.004f, 2.2f),
				secY(0.102f, 0.058f, 0.048f, sgn * 0.106f, 0.004f, 2.2f),
				secY(0.128f, 0.053f, 0.044f, sgn * 0.110f, 0.004f, 2.15f),
				secY(0.148f, 0.040f, 0.034f, sgn * 0.111f, 0.004f, 2.1f),
				secY(0.162f, 0.022f, 0.019f, sgn * 0.111f, 0.004f, 2.0f),
				secY(0.170f, 0.007f, 0.006f, sgn * 0.111f, 0.004f, 2.0f)
			}, 16, earCol, 0.20f, 26.0f);
		}
		// 白色脸颊绒毛
		for (int s = 0; s < 2; s++) {
			float sgn = (s == 0) ? -1.0f : 1.0f;
			addLoftY(head, (s == 0) ? "左脸颊毛" : "右脸颊毛", {
				secY(-0.078f, 0.011f, 0.014f, sgn * 0.152f, -0.012f, 2.0f),
				secY(-0.056f, 0.021f, 0.024f, sgn * 0.147f, -0.010f, 2.0f),
				secY(-0.030f, 0.029f, 0.030f, sgn * 0.140f, -0.006f, 2.0f),
				secY(-0.004f, 0.027f, 0.028f, sgn * 0.134f, -0.002f, 2.0f),
				secY(0.016f, 0.018f, 0.020f, sgn * 0.128f, 0.000f, 2.0f)
			}, 12, cream, 0.18f, 24.0f);
		}
		addLoftY(head, "口鼻", {
			secY(-0.148f, 0.032f, 0.022f, 0.0f, -0.082f, 2.2f),
			secY(-0.137f, 0.052f, 0.036f, 0.0f, -0.090f, 2.2f),
			secY(-0.124f, 0.064f, 0.044f, 0.0f, -0.097f, 2.2f),
			secY(-0.112f, 0.060f, 0.043f, 0.0f, -0.101f, 2.2f),
			secY(-0.103f, 0.046f, 0.034f, 0.0f, -0.099f, 2.1f)
		}, 18, cream, 0.22f, 26.0f);
		addLoftY(head, "熊猫鼻子", {
			secY(-0.130f, 0.009f, 0.006f, 0.0f, -0.146f, 2.0f),
			secY(-0.122f, 0.021f, 0.012f, 0.0f, -0.143f, 2.0f),
			secY(-0.112f, 0.026f, 0.014f, 0.0f, -0.138f, 2.0f),
			secY(-0.105f, 0.015f, 0.008f, 0.0f, -0.133f, 2.0f)
		}, 12, nosePink, 0.32f, 30.0f);
	}
	else if (sp == SPECIES_RABBIT) {
		// 兔子：圆头 + 两只超长立耳 + 粉耳内 + 小粉鼻
		addLoftY(head, "头部", {
			secY(-0.158f, 0.016f, 0.020f, 0.0f, -0.012f, 2.0f),
			secY(-0.146f, 0.040f, 0.048f, 0.0f, -0.010f, 2.0f),
			secY(-0.130f, 0.066f, 0.076f, 0.0f, -0.006f, 2.0f),
			secY(-0.114f, 0.090f, 0.096f, 0.0f, -0.004f, 2.0f),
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
		}, 24, headCol, 0.22f, 28.0f);
		for (int s = 0; s < 2; s++) {
			float sgn = (s == 0) ? -1.0f : 1.0f;
			addLoftY(head, (s == 0) ? "左兔耳" : "右兔耳", {
				secY(0.084f, 0.036f, 0.028f, sgn * 0.072f, 0.002f, 2.0f),
				secY(0.112f, 0.040f, 0.030f, sgn * 0.076f, 0.000f, 2.0f),
				secY(0.155f, 0.041f, 0.029f, sgn * 0.080f, -0.002f, 2.0f),
				secY(0.200f, 0.038f, 0.026f, sgn * 0.085f, -0.003f, 2.0f),
				secY(0.245f, 0.032f, 0.021f, sgn * 0.090f, -0.004f, 2.0f),
				secY(0.280f, 0.022f, 0.014f, sgn * 0.094f, -0.004f, 2.0f),
				secY(0.302f, 0.011f, 0.007f, sgn * 0.097f, -0.004f, 2.0f),
				secY(0.314f, 0.003f, 0.003f, sgn * 0.099f, -0.004f, 2.0f)
			}, 16, earCol, 0.22f, 28.0f);
			addLoftY(head, (s == 0) ? "左兔耳内" : "右兔耳内", {
				secY(0.102f, 0.023f, 0.008f, sgn * 0.074f, -0.027f, 2.0f),
				secY(0.130f, 0.026f, 0.009f, sgn * 0.078f, -0.026f, 2.0f),
				secY(0.175f, 0.025f, 0.008f, sgn * 0.082f, -0.025f, 2.0f),
				secY(0.220f, 0.021f, 0.007f, sgn * 0.087f, -0.024f, 2.0f),
				secY(0.258f, 0.015f, 0.005f, sgn * 0.091f, -0.023f, 2.0f),
				secY(0.286f, 0.007f, 0.003f, sgn * 0.094f, -0.022f, 2.0f)
			}, 12, innerEar, 0.18f, 24.0f);
		}
		for (int s = 0; s < 2; s++) {
			float sgn = (s == 0) ? -1.0f : 1.0f;
			addLoftY(head, (s == 0) ? "左脸颊毛" : "右脸颊毛", {
				secY(-0.072f, 0.010f, 0.013f, sgn * 0.151f, -0.012f, 2.0f),
				secY(-0.052f, 0.019f, 0.022f, sgn * 0.146f, -0.010f, 2.0f),
				secY(-0.028f, 0.026f, 0.027f, sgn * 0.140f, -0.006f, 2.0f),
				secY(-0.004f, 0.024f, 0.025f, sgn * 0.134f, -0.002f, 2.0f),
				secY(0.014f, 0.016f, 0.018f, sgn * 0.128f, 0.000f, 2.0f)
			}, 12, cream, 0.18f, 24.0f);
		}
		addLoftY(head, "口鼻", {
			secY(-0.148f, 0.022f, 0.018f, 0.0f, -0.078f, 2.2f),
			secY(-0.138f, 0.040f, 0.030f, 0.0f, -0.085f, 2.2f),
			secY(-0.126f, 0.050f, 0.038f, 0.0f, -0.092f, 2.2f),
			secY(-0.115f, 0.048f, 0.038f, 0.0f, -0.097f, 2.2f),
			secY(-0.106f, 0.036f, 0.028f, 0.0f, -0.096f, 2.1f)
		}, 18, cream, 0.22f, 26.0f);
		addLoftY(head, "兔鼻子", {
			secY(-0.128f, 0.005f, 0.004f, 0.0f, -0.134f, 2.0f),
			secY(-0.121f, 0.012f, 0.007f, 0.0f, -0.132f, 2.0f),
			secY(-0.114f, 0.015f, 0.008f, 0.0f, -0.128f, 2.0f),
			secY(-0.108f, 0.010f, 0.006f, 0.0f, -0.125f, 2.0f)
		}, 12, nosePink, 0.30f, 28.0f);
		// 两根短胡须
		for (int s = 0; s < 2; s++) {
			float sgn = (s == 0) ? -1.0f : 1.0f;
			addLoftY(head, (s == 0) ? "左胡须" : "右胡须", {
				secY(-0.052f, 0.0034f, 0.0034f, sgn * 0.112f, -0.074f, 2.0f),
				secY(-0.041f, 0.0026f, 0.0026f, sgn * 0.155f, -0.065f, 2.0f),
				secY(-0.031f, 0.0016f, 0.0016f, sgn * 0.195f, -0.056f, 2.0f)
			}, 8, cream, 0.10f, 16.0f);
			addLoftY(head, (s == 0) ? "左胡须下" : "右胡须下", {
				secY(-0.072f, 0.0016f, 0.0016f, sgn * 0.192f, -0.055f, 2.0f),
				secY(-0.062f, 0.0026f, 0.0026f, sgn * 0.153f, -0.064f, 2.0f),
				secY(-0.053f, 0.0034f, 0.0034f, sgn * 0.112f, -0.074f, 2.0f)
			}, 8, cream, 0.10f, 16.0f);
		}
	}
	else if (sp == SPECIES_PENGUIN) {
		// 企鹅：白色脸 + 黑色后脑 / 头顶壳 + 橙色扁嘴
		addLoftY(head, "头部", {
			secY(-0.158f, 0.016f, 0.020f, 0.0f, -0.010f, 2.0f),
			secY(-0.146f, 0.042f, 0.050f, 0.0f, -0.008f, 2.0f),
			secY(-0.130f, 0.068f, 0.078f, 0.0f, -0.005f, 2.0f),
			secY(-0.114f, 0.092f, 0.098f, 0.0f, -0.003f, 2.0f),
			secY(-0.103f, 0.1005f, 0.1005f, 0.0f, 0.000f, 2.0f),
			secY(-0.080f, 0.1195f, 0.1195f, 0.0f, 0.000f, 2.0f),
			secY(-0.040f, 0.1378f, 0.1378f, 0.0f, 0.000f, 2.0f),
			secY(0.000f, 0.1430f, 0.1430f, 0.0f, 0.000f, 2.0f),
			secY(0.040f, 0.1373f, 0.1373f, 0.0f, 0.000f, 2.0f),
			secY(0.080f, 0.1185f, 0.1185f, 0.0f, 0.000f, 2.0f),
			secY(0.103f, 0.0992f, 0.0992f, 0.0f, 0.000f, 2.0f),
			secY(0.115f, 0.0840f, 0.0860f, 0.0f, 0.000f, 2.0f),
			secY(0.130f, 0.0600f, 0.0630f, 0.0f, 0.000f, 2.0f),
			secY(0.142f, 0.0320f, 0.0340f, 0.0f, 0.000f, 2.0f),
			secY(0.150f, 0.0100f, 0.0110f, 0.0f, 0.000f, 2.0f)
		}, 24, headCol, 0.22f, 28.0f);
		// 黑色后脑 / 头顶壳：从后往前包住白头，正面留出白脸
		addLoftY(head, "企鹅黑头罩", {
			secY(-0.100f, 0.096f, 0.056f, 0.0f, 0.068f, 2.0f),
			secY(-0.050f, 0.132f, 0.082f, 0.0f, 0.056f, 2.0f),
			secY(0.000f, 0.146f, 0.100f, 0.0f, 0.044f, 2.0f),
			secY(0.050f, 0.141f, 0.100f, 0.0f, 0.040f, 2.0f),
			secY(0.100f, 0.118f, 0.087f, 0.0f, 0.032f, 2.0f),
			secY(0.135f, 0.072f, 0.062f, 0.0f, 0.020f, 2.0f),
			secY(0.152f, 0.025f, 0.022f, 0.0f, 0.012f, 2.0f)
		}, 24, fur, 0.20f, 26.0f);
		// 橙色扁嘴
		addLoftY(head, "企鹅嘴", {
			secY(-0.152f, 0.016f, 0.012f, 0.0f, -0.124f, 2.0f),
			secY(-0.143f, 0.036f, 0.025f, 0.0f, -0.134f, 2.0f),
			secY(-0.131f, 0.048f, 0.035f, 0.0f, -0.142f, 2.0f),
			secY(-0.117f, 0.047f, 0.037f, 0.0f, -0.143f, 2.0f),
			secY(-0.106f, 0.033f, 0.028f, 0.0f, -0.136f, 2.0f)
		}, 18, beakCol, 0.35f, 32.0f);
	}

	else if (sp == SPECIES_FOX) {
		// 狐狸：修长脸 + 大尖耳（深色耳尖）+ 白色脸颊 / 口鼻 + 黑鼻头
		addLoftY(head, "狐狸头", {
			secY(-0.160f, 0.014f, 0.018f, 0.0f, -0.012f, 2.0f),
			secY(-0.148f, 0.036f, 0.044f, 0.0f, -0.010f, 2.0f),
			secY(-0.132f, 0.060f, 0.070f, 0.0f, -0.006f, 2.0f),
			secY(-0.115f, 0.086f, 0.092f, 0.0f, -0.004f, 2.0f),
			secY(-0.103f, 0.0980f, 0.0980f, 0.0f, 0.000f, 2.0f),
			secY(-0.080f, 0.1170f, 0.1170f, 0.0f, 0.000f, 2.0f),
			secY(-0.040f, 0.1360f, 0.1360f, 0.0f, 0.000f, 2.0f),
			secY(0.000f, 0.1420f, 0.1420f, 0.0f, 0.000f, 2.0f),
			secY(0.040f, 0.1365f, 0.1365f, 0.0f, 0.000f, 2.0f),
			secY(0.080f, 0.1180f, 0.1180f, 0.0f, 0.000f, 2.0f),
			secY(0.103f, 0.0985f, 0.0985f, 0.0f, 0.000f, 2.0f),
			secY(0.115f, 0.0835f, 0.0855f, 0.0f, 0.000f, 2.0f),
			secY(0.130f, 0.0600f, 0.0630f, 0.0f, 0.000f, 2.0f),
			secY(0.142f, 0.0320f, 0.0340f, 0.0f, 0.000f, 2.0f),
			secY(0.150f, 0.0100f, 0.0110f, 0.0f, 0.000f, 2.0f)
		}, 24, headCol, 0.22f, 28.0f);
		for (int s = 0; s < 2; s++) {
			float sgn = (s == 0) ? -1.0f : 1.0f;
			addLoftY(head, (s == 0) ? "左狐耳" : "右狐耳", {
				secY(0.082f, 0.058f, 0.042f, sgn * 0.088f, 0.004f, 2.0f),
				secY(0.110f, 0.052f, 0.038f, sgn * 0.098f, 0.004f, 2.0f),
				secY(0.145f, 0.042f, 0.030f, sgn * 0.108f, 0.004f, 2.0f),
				secY(0.180f, 0.030f, 0.022f, sgn * 0.117f, 0.004f, 2.0f),
				secY(0.215f, 0.016f, 0.012f, sgn * 0.124f, 0.004f, 2.0f),
				secY(0.238f, 0.004f, 0.004f, sgn * 0.127f, 0.004f, 2.0f)
			}, 14, earCol, 0.22f, 28.0f);
			addLoftY(head, (s == 0) ? "左狐耳尖" : "右狐耳尖", {
				secY(0.192f, 0.024f, 0.018f, sgn * 0.120f, 0.004f, 2.0f),
				secY(0.215f, 0.017f, 0.013f, sgn * 0.124f, 0.004f, 2.0f),
				secY(0.238f, 0.005f, 0.005f, sgn * 0.127f, 0.004f, 2.0f)
			}, 12, innerEar, 0.22f, 28.0f);
			addLoftY(head, (s == 0) ? "左狐耳内" : "右狐耳内", {
				secY(0.098f, 0.034f, 0.012f, sgn * 0.092f, -0.030f, 2.0f),
				secY(0.128f, 0.026f, 0.010f, sgn * 0.101f, -0.029f, 2.0f),
				secY(0.162f, 0.016f, 0.006f, sgn * 0.112f, -0.026f, 2.0f),
				secY(0.190f, 0.006f, 0.003f, sgn * 0.119f, -0.023f, 2.0f)
			}, 12, innerEar, 0.18f, 24.0f);
		}
		for (int s = 0; s < 2; s++) {
			float sgn = (s == 0) ? -1.0f : 1.0f;
			addLoftY(head, (s == 0) ? "左狐脸颊" : "右狐脸颊", {
				secY(-0.086f, 0.012f, 0.015f, sgn * 0.154f, -0.012f, 2.0f),
				secY(-0.062f, 0.026f, 0.026f, sgn * 0.150f, -0.010f, 2.0f),
				secY(-0.035f, 0.036f, 0.034f, sgn * 0.143f, -0.006f, 2.0f),
				secY(-0.008f, 0.032f, 0.030f, sgn * 0.136f, -0.002f, 2.0f),
				secY(0.014f, 0.018f, 0.020f, sgn * 0.129f, 0.000f, 2.0f)
			}, 14, cream, 0.18f, 24.0f);
		}
		addLoftY(head, "狐狸口鼻", {
			secY(-0.152f, 0.024f, 0.018f, 0.0f, -0.080f, 2.2f),
			secY(-0.140f, 0.044f, 0.030f, 0.0f, -0.088f, 2.2f),
			secY(-0.128f, 0.056f, 0.040f, 0.0f, -0.096f, 2.2f),
			secY(-0.116f, 0.052f, 0.040f, 0.0f, -0.098f, 2.2f),
			secY(-0.106f, 0.038f, 0.030f, 0.0f, -0.094f, 2.1f)
		}, 18, cream, 0.22f, 26.0f);
		addLoftY(head, "狐狸鼻子", {
			secY(-0.132f, 0.006f, 0.005f, 0.0f, -0.142f, 2.0f),
			secY(-0.124f, 0.015f, 0.009f, 0.0f, -0.140f, 2.0f),
			secY(-0.115f, 0.020f, 0.011f, 0.0f, -0.135f, 2.0f),
			secY(-0.108f, 0.012f, 0.007f, 0.0f, -0.131f, 2.0f)
		}, 12, nosePink, 0.32f, 30.0f);
	}
	else if (sp == SPECIES_CORGI) {
		// 柯基：圆脸 + 两只夸张的大立耳 + 额头白条 + 白口鼻
		addLoftY(head, "柯基头", {
			secY(-0.158f, 0.018f, 0.022f, 0.0f, -0.010f, 2.0f),
			secY(-0.146f, 0.044f, 0.052f, 0.0f, -0.008f, 2.0f),
			secY(-0.130f, 0.070f, 0.080f, 0.0f, -0.005f, 2.0f),
			secY(-0.114f, 0.094f, 0.100f, 0.0f, -0.003f, 2.0f),
			secY(-0.103f, 0.1020f, 0.1020f, 0.0f, 0.000f, 2.0f),
			secY(-0.080f, 0.1210f, 0.1210f, 0.0f, 0.000f, 2.0f),
			secY(-0.040f, 0.1390f, 0.1390f, 0.0f, 0.000f, 2.0f),
			secY(0.000f, 0.1435f, 0.1435f, 0.0f, 0.000f, 2.0f),
			secY(0.040f, 0.1378f, 0.1378f, 0.0f, 0.000f, 2.0f),
			secY(0.080f, 0.1185f, 0.1185f, 0.0f, 0.000f, 2.0f),
			secY(0.103f, 0.0992f, 0.0992f, 0.0f, 0.000f, 2.0f),
			secY(0.115f, 0.0840f, 0.0860f, 0.0f, 0.000f, 2.0f),
			secY(0.130f, 0.0600f, 0.0630f, 0.0f, 0.000f, 2.0f),
			secY(0.142f, 0.0320f, 0.0340f, 0.0f, 0.000f, 2.0f),
			secY(0.150f, 0.0100f, 0.0110f, 0.0f, 0.000f, 2.0f)
		}, 24, headCol, 0.22f, 28.0f);
		for (int s = 0; s < 2; s++) {
			float sgn = (s == 0) ? -1.0f : 1.0f;
			addLoftY(head, (s == 0) ? "左柯基耳" : "右柯基耳", {
				secY(0.075f, 0.072f, 0.050f, sgn * 0.100f, 0.004f, 2.1f),
				secY(0.100f, 0.076f, 0.054f, sgn * 0.108f, 0.004f, 2.1f),
				secY(0.130f, 0.072f, 0.050f, sgn * 0.114f, 0.004f, 2.1f),
				secY(0.162f, 0.062f, 0.043f, sgn * 0.118f, 0.004f, 2.1f),
				secY(0.190f, 0.046f, 0.033f, sgn * 0.120f, 0.004f, 2.0f),
				secY(0.208f, 0.026f, 0.020f, sgn * 0.121f, 0.004f, 2.0f),
				secY(0.216f, 0.008f, 0.007f, sgn * 0.121f, 0.004f, 2.0f)
			}, 16, earCol, 0.22f, 28.0f);
			addLoftY(head, (s == 0) ? "左柯基耳内" : "右柯基耳内", {
				secY(0.094f, 0.036f, 0.012f, sgn * 0.104f, -0.032f, 2.0f),
				secY(0.125f, 0.034f, 0.011f, sgn * 0.110f, -0.032f, 2.0f),
				secY(0.160f, 0.025f, 0.009f, sgn * 0.115f, -0.030f, 2.0f),
				secY(0.190f, 0.012f, 0.006f, sgn * 0.118f, -0.026f, 2.0f)
			}, 12, innerEar, 0.18f, 24.0f);
		}
		// 额头白色条纹
		addLoftY(head, "柯基白额条", {
			secY(0.035f, 0.018f, 0.010f, 0.0f, -0.129f, 2.1f),
			secY(0.065f, 0.026f, 0.012f, 0.0f, -0.121f, 2.1f),
			secY(0.095f, 0.030f, 0.012f, 0.0f, -0.108f, 2.1f),
			secY(0.125f, 0.022f, 0.010f, 0.0f, -0.090f, 2.1f),
			secY(0.145f, 0.010f, 0.006f, 0.0f, -0.070f, 2.0f)
		}, 14, cream, 0.20f, 24.0f);
		for (int s = 0; s < 2; s++) {
			float sgn = (s == 0) ? -1.0f : 1.0f;
			addLoftY(head, (s == 0) ? "左柯基脸颊" : "右柯基脸颊", {
				secY(-0.082f, 0.012f, 0.015f, sgn * 0.154f, -0.012f, 2.0f),
				secY(-0.058f, 0.025f, 0.026f, sgn * 0.149f, -0.010f, 2.0f),
				secY(-0.032f, 0.033f, 0.032f, sgn * 0.142f, -0.006f, 2.0f),
				secY(-0.006f, 0.030f, 0.029f, sgn * 0.135f, -0.002f, 2.0f),
				secY(0.015f, 0.018f, 0.020f, sgn * 0.128f, 0.000f, 2.0f)
			}, 14, cream, 0.18f, 24.0f);
		}
		addLoftY(head, "柯基口鼻", {
			secY(-0.152f, 0.032f, 0.024f, 0.0f, -0.084f, 2.2f),
			secY(-0.140f, 0.052f, 0.038f, 0.0f, -0.092f, 2.2f),
			secY(-0.126f, 0.064f, 0.048f, 0.0f, -0.100f, 2.2f),
			secY(-0.113f, 0.060f, 0.047f, 0.0f, -0.104f, 2.2f),
			secY(-0.103f, 0.046f, 0.036f, 0.0f, -0.102f, 2.1f)
		}, 18, cream, 0.22f, 26.0f);
		addLoftY(head, "柯基鼻子", {
			secY(-0.132f, 0.008f, 0.006f, 0.0f, -0.151f, 2.0f),
			secY(-0.124f, 0.018f, 0.011f, 0.0f, -0.148f, 2.0f),
			secY(-0.114f, 0.024f, 0.013f, 0.0f, -0.142f, 2.0f),
			secY(-0.107f, 0.014f, 0.008f, 0.0f, -0.136f, 2.0f)
		}, 12, nosePink, 0.32f, 30.0f);
	}
	else if (sp == SPECIES_HAMSTER) {
		// 仓鼠：圆脑袋 + 小圆耳 + 鼓鼓的白腮帮 + 粉色小鼻子
		addLoftY(head, "仓鼠头", {
			secY(-0.158f, 0.020f, 0.024f, 0.0f, -0.010f, 2.05f),
			secY(-0.146f, 0.048f, 0.056f, 0.0f, -0.008f, 2.05f),
			secY(-0.130f, 0.076f, 0.084f, 0.0f, -0.005f, 2.05f),
			secY(-0.114f, 0.098f, 0.104f, 0.0f, -0.003f, 2.05f),
			secY(-0.103f, 0.1040f, 0.1040f, 0.0f, 0.000f, 2.05f),
			secY(-0.080f, 0.1230f, 0.1230f, 0.0f, 0.000f, 2.05f),
			secY(-0.040f, 0.1400f, 0.1400f, 0.0f, 0.000f, 2.05f),
			secY(0.000f, 0.1440f, 0.1440f, 0.0f, 0.000f, 2.05f),
			secY(0.040f, 0.1385f, 0.1385f, 0.0f, 0.000f, 2.05f),
			secY(0.080f, 0.1195f, 0.1195f, 0.0f, 0.000f, 2.05f),
			secY(0.103f, 0.1000f, 0.1000f, 0.0f, 0.000f, 2.0f),
			secY(0.115f, 0.0850f, 0.0870f, 0.0f, 0.000f, 2.0f),
			secY(0.130f, 0.0610f, 0.0640f, 0.0f, 0.000f, 2.0f),
			secY(0.142f, 0.0330f, 0.0350f, 0.0f, 0.000f, 2.0f),
			secY(0.150f, 0.0100f, 0.0110f, 0.0f, 0.000f, 2.0f)
		}, 24, headCol, 0.22f, 28.0f);
		for (int s = 0; s < 2; s++) {
			float sgn = (s == 0) ? -1.0f : 1.0f;
			addLoftY(head, (s == 0) ? "左仓鼠耳" : "右仓鼠耳", {
				secY(0.082f, 0.034f, 0.030f, sgn * 0.105f, 0.004f, 2.1f),
				secY(0.100f, 0.042f, 0.036f, sgn * 0.112f, 0.004f, 2.1f),
				secY(0.122f, 0.040f, 0.034f, sgn * 0.116f, 0.004f, 2.1f),
				secY(0.140f, 0.028f, 0.024f, sgn * 0.117f, 0.004f, 2.0f),
				secY(0.148f, 0.010f, 0.010f, sgn * 0.117f, 0.004f, 2.0f)
			}, 14, earCol, 0.22f, 28.0f);
			addLoftY(head, (s == 0) ? "左仓鼠耳内" : "右仓鼠耳内", {
				secY(0.100f, 0.022f, 0.010f, sgn * 0.110f, -0.026f, 2.0f),
				secY(0.118f, 0.022f, 0.010f, sgn * 0.114f, -0.026f, 2.0f),
				secY(0.134f, 0.012f, 0.007f, sgn * 0.115f, -0.024f, 2.0f),
				secY(0.144f, 0.004f, 0.003f, sgn * 0.115f, -0.022f, 2.0f)
			}, 12, innerEar, 0.18f, 24.0f);
			// 鼓鼓的白腮帮
			addLoftY(head, (s == 0) ? "左腮帮" : "右腮帮", {
				secY(-0.112f, 0.022f, 0.018f, sgn * 0.095f, -0.036f, 2.1f),
				secY(-0.085f, 0.050f, 0.038f, sgn * 0.112f, -0.036f, 2.1f),
				secY(-0.050f, 0.068f, 0.050f, sgn * 0.123f, -0.030f, 2.1f),
				secY(-0.015f, 0.066f, 0.048f, sgn * 0.125f, -0.026f, 2.1f),
				secY(0.018f, 0.044f, 0.034f, sgn * 0.118f, -0.022f, 2.1f),
				secY(0.036f, 0.018f, 0.016f, sgn * 0.108f, -0.018f, 2.1f)
			}, 16, cream, 0.20f, 24.0f);
		}
		addLoftY(head, "仓鼠口鼻", {
			secY(-0.140f, 0.018f, 0.014f, 0.0f, -0.086f, 2.2f),
			secY(-0.130f, 0.034f, 0.024f, 0.0f, -0.094f, 2.2f),
			secY(-0.118f, 0.044f, 0.030f, 0.0f, -0.100f, 2.2f),
			secY(-0.108f, 0.040f, 0.028f, 0.0f, -0.100f, 2.2f),
			secY(-0.100f, 0.028f, 0.022f, 0.0f, -0.096f, 2.1f)
		}, 18, cream, 0.22f, 26.0f);
		addLoftY(head, "仓鼠鼻子", {
			secY(-0.124f, 0.004f, 0.003f, 0.0f, -0.134f, 2.0f),
			secY(-0.118f, 0.009f, 0.006f, 0.0f, -0.133f, 2.0f),
			secY(-0.112f, 0.011f, 0.006f, 0.0f, -0.130f, 2.0f),
			secY(-0.107f, 0.007f, 0.004f, 0.0f, -0.126f, 2.0f)
		}, 12, nosePink, 0.32f, 30.0f);
	}
	else if (sp == SPECIES_BEAR) {
		// 小熊：圆脑袋 + 两只圆耳朵 + 浅棕大口鼻 + 黑鼻头
		addLoftY(head, "小熊头", {
			secY(-0.158f, 0.018f, 0.022f, 0.0f, -0.010f, 2.0f),
			secY(-0.146f, 0.044f, 0.052f, 0.0f, -0.008f, 2.0f),
			secY(-0.130f, 0.070f, 0.080f, 0.0f, -0.005f, 2.0f),
			secY(-0.114f, 0.094f, 0.100f, 0.0f, -0.003f, 2.0f),
			secY(-0.103f, 0.1020f, 0.1020f, 0.0f, 0.000f, 2.0f),
			secY(-0.080f, 0.1210f, 0.1210f, 0.0f, 0.000f, 2.0f),
			secY(-0.040f, 0.1390f, 0.1390f, 0.0f, 0.000f, 2.0f),
			secY(0.000f, 0.1435f, 0.1435f, 0.0f, 0.000f, 2.0f),
			secY(0.040f, 0.1378f, 0.1378f, 0.0f, 0.000f, 2.0f),
			secY(0.080f, 0.1185f, 0.1185f, 0.0f, 0.000f, 2.0f),
			secY(0.103f, 0.0992f, 0.0992f, 0.0f, 0.000f, 2.0f),
			secY(0.115f, 0.0840f, 0.0860f, 0.0f, 0.000f, 2.0f),
			secY(0.130f, 0.0600f, 0.0630f, 0.0f, 0.000f, 2.0f),
			secY(0.142f, 0.0320f, 0.0340f, 0.0f, 0.000f, 2.0f),
			secY(0.150f, 0.0100f, 0.0110f, 0.0f, 0.000f, 2.0f)
		}, 24, headCol, 0.22f, 28.0f);
		for (int s = 0; s < 2; s++) {
			float sgn = (s == 0) ? -1.0f : 1.0f;
			addLoftY(head, (s == 0) ? "左小熊耳" : "右小熊耳", {
				secY(0.082f, 0.048f, 0.040f, sgn * 0.103f, 0.004f, 2.1f),
				secY(0.104f, 0.056f, 0.046f, sgn * 0.110f, 0.004f, 2.1f),
				secY(0.130f, 0.054f, 0.044f, sgn * 0.114f, 0.004f, 2.1f),
				secY(0.152f, 0.044f, 0.036f, sgn * 0.115f, 0.004f, 2.1f),
				secY(0.168f, 0.030f, 0.024f, sgn * 0.115f, 0.004f, 2.0f),
				secY(0.178f, 0.010f, 0.010f, sgn * 0.115f, 0.004f, 2.0f)
			}, 16, earCol, 0.22f, 28.0f);
			addLoftY(head, (s == 0) ? "左小熊耳内" : "右小熊耳内", {
				secY(0.098f, 0.030f, 0.014f, sgn * 0.108f, -0.030f, 2.0f),
				secY(0.122f, 0.030f, 0.014f, sgn * 0.112f, -0.030f, 2.0f),
				secY(0.146f, 0.022f, 0.010f, sgn * 0.114f, -0.026f, 2.0f),
				secY(0.164f, 0.010f, 0.006f, sgn * 0.114f, -0.022f, 2.0f)
			}, 12, innerEar, 0.18f, 24.0f);
		}
		for (int s = 0; s < 2; s++) {
			float sgn = (s == 0) ? -1.0f : 1.0f;
			addLoftY(head, (s == 0) ? "左小熊脸颊" : "右小熊脸颊", {
				secY(-0.080f, 0.012f, 0.015f, sgn * 0.153f, -0.012f, 2.0f),
				secY(-0.058f, 0.023f, 0.025f, sgn * 0.148f, -0.010f, 2.0f),
				secY(-0.032f, 0.030f, 0.031f, sgn * 0.141f, -0.006f, 2.0f),
				secY(-0.006f, 0.028f, 0.029f, sgn * 0.135f, -0.002f, 2.0f),
				secY(0.015f, 0.018f, 0.020f, sgn * 0.128f, 0.000f, 2.0f)
			}, 12, cream, 0.18f, 24.0f);
		}
		addLoftY(head, "小熊口鼻", {
			secY(-0.150f, 0.032f, 0.023f, 0.0f, -0.082f, 2.2f),
			secY(-0.138f, 0.052f, 0.037f, 0.0f, -0.090f, 2.2f),
			secY(-0.125f, 0.064f, 0.046f, 0.0f, -0.097f, 2.2f),
			secY(-0.113f, 0.060f, 0.045f, 0.0f, -0.101f, 2.2f),
			secY(-0.103f, 0.046f, 0.035f, 0.0f, -0.099f, 2.1f)
		}, 18, cream, 0.22f, 26.0f);
		addLoftY(head, "小熊鼻子", {
			secY(-0.132f, 0.009f, 0.006f, 0.0f, -0.146f, 2.0f),
			secY(-0.124f, 0.021f, 0.013f, 0.0f, -0.143f, 2.0f),
			secY(-0.114f, 0.027f, 0.015f, 0.0f, -0.138f, 2.0f),
			secY(-0.106f, 0.016f, 0.009f, 0.0f, -0.132f, 2.0f)
		}, 12, nosePink, 0.32f, 30.0f);
	}

	// ---- 五官：不再使用贴图笑脸，改成两只立体小眼睛（熊猫加黑眼圈）+ 白色高光 ----
	if (sp == SPECIES_PANDA) {
		for (int e = 0; e < 2; e++) {
			float sgn = (e == 0) ? -1.0f : 1.0f;
			addLoftZ(head, (e == 0) ? "左黑眼圈" : "右黑眼圈", {
				secZ(-0.136f, 0.010f, 0.015f, sgn * 0.050f, 0.018f, 2.0f),
				secZ(-0.128f, 0.028f, 0.040f, sgn * 0.052f, 0.016f, 2.0f),
				secZ(-0.118f, 0.032f, 0.044f, sgn * 0.054f, 0.015f, 2.0f),
				secZ(-0.110f, 0.022f, 0.030f, sgn * 0.056f, 0.016f, 2.0f)
			}, 16, fur, 0.20f, 24.0f);
		}
	}
	for (int e = 0; e < 2; e++) {
		float sgn = (e == 0) ? -1.0f : 1.0f;
		// 眼白
		addLoftZ(head, (e == 0) ? "左眼白" : "右眼白", {
			secZ(-0.132f, 0.007f, 0.008f, sgn * 0.056f, 0.022f, 2.0f),
			secZ(-0.126f, 0.017f, 0.024f, sgn * 0.056f, 0.022f, 2.0f),
			secZ(-0.120f, 0.022f, 0.030f, sgn * 0.056f, 0.022f, 2.0f),
			secZ(-0.114f, 0.017f, 0.024f, sgn * 0.056f, 0.022f, 2.0f),
			secZ(-0.110f, 0.007f, 0.009f, sgn * 0.056f, 0.022f, 2.0f)
		}, 14, glm::vec3(0.96f, 0.95f, 0.92f), 0.25f, 30.0f);
		// 黑眼珠
		addLoftZ(head, (e == 0) ? "左眼" : "右眼", {
			secZ(-0.141f, 0.006f, 0.007f, sgn * 0.056f, 0.022f, 2.0f),
			secZ(-0.134f, 0.015f, 0.021f, sgn * 0.056f, 0.022f, 2.0f),
			secZ(-0.126f, 0.018f, 0.024f, sgn * 0.056f, 0.022f, 2.0f),
			secZ(-0.119f, 0.014f, 0.018f, sgn * 0.056f, 0.022f, 2.0f),
			secZ(-0.114f, 0.006f, 0.008f, sgn * 0.056f, 0.022f, 2.0f)
		}, 14, glm::vec3(0.045f, 0.038f, 0.038f), 0.60f, 70.0f);
		// 高光
		addLoftZ(head, (e == 0) ? "左眼高光" : "右眼高光", {
			secZ(-0.150f, 0.004f, 0.004f, sgn * 0.050f, 0.031f, 2.0f),
			secZ(-0.146f, 0.007f, 0.007f, sgn * 0.050f, 0.031f, 2.0f),
			secZ(-0.141f, 0.004f, 0.004f, sgn * 0.050f, 0.031f, 2.0f)
		}, 10, glm::vec3(0.98f, 0.98f, 0.96f), 0.20f, 20.0f);
	}
	rig.face = NULL;

	// ---- 左臂：原生毛胳膊（企鹅是扁鳍翅），不再穿短袖 / 护腕 ----
	SceneNode* lArm = addNode("左肩", rig.root, glm::vec3(-shoulderX, shoulderY, 0.0f),
		glm::vec3(0.0f), glm::vec3(armScale));
	if (sp == SPECIES_PENGUIN) {
		addLoftY(lArm, "左鳍翅", {
			secY(-0.175f, 0.030f, 0.016f, 0.0f, 0.000f, 2.2f),
			secY(-0.150f, 0.044f, 0.020f, 0.0f, 0.000f, 2.2f),
			secY(-0.095f, 0.050f, 0.022f, 0.0f, 0.002f, 2.2f),
			secY(-0.040f, 0.052f, 0.024f, 0.0f, 0.002f, 2.2f),
			secY(0.005f, 0.044f, 0.022f, 0.0f, 0.000f, 2.1f)
		}, 18, armCol, 0.30f, 28.0f);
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
		}, 16, armCol, 0.32f, 28.0f);
	}
	SceneNode* lElbow = addNode("左肘", lArm, glm::vec3(0.0f, -0.16f, 0.0f),
		glm::vec3(8.0f, 0.0f, 0.0f), glm::vec3(1.0f));
	if (sp == SPECIES_PENGUIN) {
		addLoftY(lElbow, "左前鳍", {
			secY(-0.205f, 0.030f, 0.014f, 0.0f, -0.002f, 2.2f),
			secY(-0.188f, 0.044f, 0.018f, 0.0f, -0.001f, 2.2f),
			secY(-0.150f, 0.052f, 0.020f, 0.0f, 0.000f, 2.2f),
			secY(-0.100f, 0.054f, 0.022f, 0.0f, 0.001f, 2.2f),
			secY(-0.050f, 0.050f, 0.023f, 0.0f, 0.000f, 2.2f),
			secY(0.010f, 0.042f, 0.022f, 0.0f, 0.000f, 2.0f)
		}, 18, armCol, 0.30f, 28.0f);
	}
	else {
		addLoftY(lElbow, "左肘接头", {
			secY(-0.034f, 0.023f, 0.025f, 0.0f, 0.002f, 2.0f),
			secY(-0.020f, 0.031f, 0.033f, 0.0f, 0.001f, 2.0f),
			secY(0.000f, 0.034f, 0.036f, 0.0f, 0.000f, 2.0f),
			secY(0.022f, 0.031f, 0.033f, 0.0f, 0.000f, 2.0f),
			secY(0.036f, 0.022f, 0.024f, 0.0f, 0.000f, 2.0f)
		}, 14, furShade, 0.35f, 30.0f);
		addLoftY(lElbow, "左前臂", {
			secY(-0.158f, 0.022f, 0.024f, 0.0f, -0.001f, 2.0f),
			secY(-0.145f, 0.026f, 0.028f, 0.0f, 0.000f, 2.0f),
			secY(-0.115f, 0.030f, 0.032f, 0.0f, 0.002f, 2.0f),
			secY(-0.085f, 0.035f, 0.038f, 0.0f, 0.004f, 2.0f),
			secY(-0.055f, 0.039f, 0.042f, 0.0f, 0.005f, 2.0f),
			secY(-0.025f, 0.040f, 0.043f, 0.0f, 0.004f, 2.0f),
			secY(0.005f, 0.036f, 0.039f, 0.0f, 0.002f, 2.0f),
			secY(0.020f, 0.028f, 0.030f, 0.0f, 0.000f, 2.0f)
		}, 16, armCol, 0.32f, 28.0f);
		// 左前爪：肉垫掌 + 四根短圆爪指 + 拇指
		addLoftY(lElbow, "左前爪", {
			secY(-0.193f, 0.032f, 0.020f, 0.0f, -0.002f, 2.2f),
			secY(-0.184f, 0.036f, 0.022f, 0.0f, -0.001f, 2.2f),
			secY(-0.165f, 0.037f, 0.023f, 0.0f, 0.000f, 2.2f),
			secY(-0.150f, 0.033f, 0.022f, 0.0f, 0.000f, 2.1f),
			secY(-0.140f, 0.028f, 0.020f, 0.0f, 0.000f, 2.0f)
		}, 16, pawCol, 0.32f, 28.0f);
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
				}, 10, pawCol, 0.32f, 28.0f);
			}
		}
		addLoftY(lElbow, "左爪拇指", {
			secY(-0.192f, 0.0045f, 0.0050f, 0.045f, -0.012f, 2.0f),
			secY(-0.184f, 0.0078f, 0.0082f, 0.041f, -0.010f, 2.0f),
			secY(-0.170f, 0.0100f, 0.0105f, 0.036f, -0.007f, 2.0f),
			secY(-0.156f, 0.0110f, 0.0115f, 0.030f, -0.003f, 2.0f)
		}, 10, pawCol, 0.32f, 28.0f);
	}
	rig.lShoulder = lArm;
	rig.lElbow = lElbow;

	// ---- 持拍臂：肩 → 肘 → 腕 → 球拍（关节位置不变，挥拍 / IK 照旧）----
	SceneNode* shoulder = addNode("右肩", rig.root, glm::vec3(shoulderX, shoulderY, 0.0f),
		glm::vec3(SHOULDER_BASE, 0.0f, 0.0f), glm::vec3(armScale));
	if (sp == SPECIES_PENGUIN) {
		addLoftY(shoulder, "右鳍翅", {
			secY(-0.165f, 0.030f, 0.016f, 0.0f, 0.000f, 2.2f),
			secY(-0.142f, 0.044f, 0.020f, 0.0f, 0.000f, 2.2f),
			secY(-0.090f, 0.050f, 0.022f, 0.0f, 0.002f, 2.2f),
			secY(-0.038f, 0.052f, 0.024f, 0.0f, 0.002f, 2.2f),
			secY(0.005f, 0.044f, 0.022f, 0.0f, 0.000f, 2.1f)
		}, 18, armCol, 0.30f, 28.0f);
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
		}, 16, armCol, 0.32f, 28.0f);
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
		}, 18, armCol, 0.30f, 28.0f);
	}
	else {
		addLoftY(elbow, "右肘接头", {
			secY(-0.034f, 0.023f, 0.025f, 0.0f, 0.002f, 2.0f),
			secY(-0.020f, 0.031f, 0.033f, 0.0f, 0.001f, 2.0f),
			secY(0.000f, 0.034f, 0.036f, 0.0f, 0.000f, 2.0f),
			secY(0.022f, 0.031f, 0.033f, 0.0f, 0.000f, 2.0f),
			secY(0.036f, 0.022f, 0.024f, 0.0f, 0.000f, 2.0f)
		}, 14, furShade, 0.35f, 30.0f);
		addLoftY(elbow, "右前臂", {
			secY(-0.125f, 0.022f, 0.024f, 0.0f, -0.001f, 2.0f),
			secY(-0.110f, 0.027f, 0.029f, 0.0f, 0.000f, 2.0f),
			secY(-0.085f, 0.031f, 0.034f, 0.0f, 0.002f, 2.0f),
			secY(-0.055f, 0.036f, 0.039f, 0.0f, 0.004f, 2.0f),
			secY(-0.025f, 0.038f, 0.041f, 0.0f, 0.004f, 2.0f),
			secY(0.005f, 0.035f, 0.038f, 0.0f, 0.002f, 2.0f),
			secY(0.020f, 0.027f, 0.029f, 0.0f, 0.000f, 2.0f)
		}, 16, armCol, 0.32f, 28.0f);
	}

	SceneNode* wrist = addNode("右手腕", elbow, glm::vec3(0.0f, -0.13f, 0.0f),
		glm::vec3(WRIST_BASE, 0.0f, 0.0f), glm::vec3(1.0f));
	if (sp == SPECIES_PENGUIN) {
		// 企鹅没有手指，用圆润的鳍尖握住拍柄
		addLoftY(wrist, "右鳍尖", {
			secY(-0.062f, 0.022f, 0.018f, 0.0f, -0.010f, 2.2f),
			secY(-0.048f, 0.032f, 0.023f, 0.0f, -0.010f, 2.2f),
			secY(-0.026f, 0.038f, 0.026f, 0.0f, -0.008f, 2.2f),
			secY(-0.006f, 0.036f, 0.024f, 0.0f, -0.005f, 2.2f),
			secY(0.008f, 0.028f, 0.020f, 0.0f, -0.002f, 2.1f)
		}, 16, armCol, 0.32f, 28.0f);
	}
	else {
		// 握拍前爪：肉垫掌包住拍柄，圆拇趾从内侧扣到拍柄前方
		addLoftY(wrist, "右前爪", {
			secY(-0.060f, 0.024f, 0.025f, 0.0f, -0.014f, 2.2f),
			secY(-0.048f, 0.032f, 0.029f, 0.0f, -0.013f, 2.2f),
			secY(-0.028f, 0.036f, 0.032f, 0.0f, -0.011f, 2.2f),
			secY(-0.008f, 0.034f, 0.030f, 0.0f, -0.008f, 2.2f),
			secY(0.006f, 0.028f, 0.025f, 0.0f, -0.004f, 2.1f)
		}, 16, pawCol, 0.32f, 28.0f);
		addLoftY(wrist, "右爪拇指", {
			secY(-0.040f, 0.008f, 0.008f, -0.020f, -0.031f, 2.0f),
			secY(-0.030f, 0.011f, 0.011f, -0.028f, -0.027f, 2.0f),
			secY(-0.018f, 0.011f, 0.011f, -0.034f, -0.020f, 2.0f),
			secY(-0.006f, 0.009f, 0.009f, -0.032f, -0.011f, 2.0f)
		}, 10, pawCol, 0.32f, 28.0f);
	}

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

// ---------------------------------------------------------------------------
// 摆一个手臂姿势（肩的抬头角 / 肩的侧摆角 / 肘 / 腕，单位：度）
// 参数：
//   rig        —— PersonRig&，要摆姿势的小人骨架
//   shoulderDeg—— float，上臂绕 X 轴的角度（0 = 垂直向下，正数往前抬，90 = 水平前伸，180 = 举过头）
//   elbowDeg   —— float，前臂相对上臂的角度（正数往前弯）
//   wristDeg   —— float，手腕相对前臂的角度（正数往上勾）
//   shoulderZ  —— float，上臂绕 Z 轴的侧摆角（把手臂甩到身体两侧用；
//                 手臂朝下时正数往小人自己的右边摆，举过头时正数往左边摆，
//                 所以「右下 → 左上」这一条斜向弧线可以用同一个正角度连续转出来）
// ---------------------------------------------------------------------------
// ---------------------------------------------------------------------------
// 球拍拍面世界朝向工具：
//   本模型的球拍本地坐标里：+Y = 拍柄朝上方向，-Y = 拍面中心方向，-Z = 红色胶皮法线。
//   为了让击球时球拍不跟着手臂乱翻，直接指定球拍在世界空间的朝向：
//     pitch —— 拍面前倾（正 = 压拍，胶皮朝前下方）
//     yaw   —— 拍面左右瞄准（正 = 朝人的左边）
//     roll  —— 拍柄在画面里左右倾斜（负 = 拍柄往人的右边倒）
//   再由「目标世界旋转 × 手腕世界旋转的逆」反推出球拍节点的本地欧拉角。
// ---------------------------------------------------------------------------
static glm::mat3 rotEulerZYX(float xDeg, float yDeg, float zDeg)
{
	float rx = glm::radians(xDeg), ry = glm::radians(yDeg), rz = glm::radians(zDeg);
	float cx = cosf(rx), sx = sinf(rx);
	float cy = cosf(ry), sy = sinf(ry);
	float cz = cosf(rz), sz = sinf(rz);
	// 列向量：R = Rz * Ry * Rx，和 SceneGraph::localMatrix 的顺序保持一致
	return glm::mat3(
		glm::vec3(cy * cz, cy * sz, -sy),
		glm::vec3(sx * sy * cz - cx * sz, sx * sy * sz + cx * cz, sx * cy),
		glm::vec3(cx * sy * cz + sx * sz, cx * sy * sz - sx * cz, cx * cy)
	);
}

static void setPaddleWorldOrientation(PersonRig& rig, float pitchDeg, float yawDeg, float rollDeg)
{
	if (rig.paddle == NULL || rig.paddle->parent == NULL) return;

	// 目标世界旋转：先绕 X 压拍（负 X 旋转 = 胶皮朝前下方），再左右瞄准，最后拍柄侧倾
	glm::mat3 target = rotEulerZYX(-pitchDeg, yawDeg, rollDeg);

	// 手腕（球拍父节点）的世界旋转（去掉缩放和位移）
	glm::mat4 pw = worldMatrix(rig.paddle->parent);
	glm::mat3 pr(pw);
	for (int c = 0; c < 3; c++) {
		float len = glm::length(pr[c]);
		if (len > 1e-6f) pr[c] /= len;
	}
	glm::mat3 localR = glm::transpose(pr) * target;

	// 从 R = Rz * Ry * Rx 提取欧拉角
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

// ---------------------------------------------------------------------------
// 摆一个手臂姿势（旧接口，供走路摆臂 / IK / 坐姿使用）
// 参数：
//   rig        —— PersonRig&，要摆姿势的小人骨架
//   shoulderDeg—— float，上臂绕 X 轴的抬头角（度；0 = 垂直向下，正数往前抬）
//   elbowDeg   —— float，肘弯角（度）
//   wristDeg   —— float，手腕角（度）
//   shoulderZ  —— float，肩绕 Z 轴的侧摆角（度；手臂朝下时正数往右摆）
//   shoulderY  —— float，肩绕 Y 轴的水平转体角（度；手臂前抬时正数往人的左边摆）
// ---------------------------------------------------------------------------
void poseArm(PersonRig& rig, float shoulderDeg, float elbowDeg, float wristDeg, float shoulderZ, float shoulderY)
{
	if (rig.shoulder != NULL) {
		rig.shoulder->rotation.x = shoulderDeg;
		rig.shoulder->rotation.y = shoulderY;
		rig.shoulder->rotation.z = shoulderZ;
	}
	if (rig.elbow != NULL) rig.elbow->rotation.x = elbowDeg;
	if (rig.wrist != NULL) rig.wrist->rotation.x = wristDeg;

	// 简单补偿：让球拍大致竖着朝前（正式击球动作用 poseStrokeArm 精确摆拍面）
	if (rig.paddle != NULL) {
		rig.paddle->rotation.x = -(shoulderDeg + elbowDeg + wristDeg) - 15.0f;
		rig.paddle->rotation.y = 0.0f;
		rig.paddle->rotation.z = -shoulderZ;
	}
}

// 按完整关键帧摆持拍臂：肩三轴 + 肘 + 腕，并把球拍摆到指定的世界朝向
static void poseStrokeArm(PersonRig& rig, const ArmPose& p)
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
// 挥拍姿势关键帧：每个球种三组角度（准备/引拍 → 击球瞬间 → 随挥）
// 字段顺序：{ 肩抬头角, 肩侧摆角, 肘, 腕 }
//   0 放高球：屈肘把拍收在身前低位，击球时肘仍弯着、手腕往上一抖把球挑起来，随挥顺势抬臂
//   1 扣杀　：高引拍（拍在脑后、肘弯着蓄力）→ 击球时屈肘下压 + 手腕猛甩，随挥收到身前
//   2 普通球：右前方屈肘引拍 → 转肩送肘、肘保持弯曲，靠前臂和手腕把球抽出去，随挥抹到左前
// 说明：1) 三组动作的「击球瞬间」拍面高度差和原来对齐（~0.98 / ~1.28 / ~1.02 米），
//          判定盒是按拍面实时算的，所以框的大小和高度手感不变；
//       2) 肘角全程保持 58°~105° 的弯曲，不再有「直着胳膊硬抡」的木棍感
// ---------------------------------------------------------------------------
// ---------------------------------------------------------------------------
// 挥拍姿势关键帧：每个球种三组角度（引拍蓄力 → 击球瞬间 → 随挥收拍）
// 字段见 Person.h 的 ArmPose；角度经过实测调整成接近真人乒乓球动作：
//   0 放高球：重心下沉、手臂从右后下方往前上方提拉，随挥到左上方
//   1 扣杀　：整个人向右转腰、手臂高举引拍到脑后，再向前下方压拍挥下
//   2 普通攻球：侧身引拍到右后，转腰送臂在身前击球，随挥抹到左肩前方
// 球拍朝向用世界角度单独控制（前倾 / 左右瞄准 / 拍柄侧倾），不会跟着手臂翻成怪角度。
// ---------------------------------------------------------------------------
const ArmPose READY_POSE = {
	32.0f, -8.0f, 14.0f, 78.0f, -4.0f,		// 右臂：屈肘把拍端在身前偏右
	-6.0f, 0.0f, -4.0f, 0.0f				// 球拍：接近竖直、胶皮朝前略开
};

const ArmPose SWING_KEYS[3][3] = {
	{ // 0 放高球 / 提拉：沉下去从右后下方往左前上方提拉，随挥扫到左胸前
		{ 10.0f, -40.0f, 16.0f, 80.0f, -4.0f,   -4.0f, -20.0f, -8.0f, -14.0f },
		{ 28.0f,  -8.0f,  6.0f, 74.0f,  4.0f,   18.0f,   2.0f, -10.0f,  -2.0f },
		{ 68.0f,  58.0f,  2.0f, 84.0f,  0.0f,   10.0f,  30.0f,  18.0f,  16.0f }
	},
	{ // 1 扣杀：转腰引拍到右后高处以拍盖在球上方，击球在右前上方，随挥收在身前偏左
		{ 150.0f, -22.0f, 12.0f, 90.0f, -10.0f, -18.0f, -16.0f, -10.0f, -18.0f },
		{ 100.0f, -14.0f,  4.0f, 26.0f,  -4.0f,  26.0f,  -4.0f,  -8.0f,   0.0f },
		{ 58.0f,   34.0f,  4.0f, 62.0f,  -4.0f,  18.0f,  20.0f,  10.0f,  14.0f }
	},
	{ // 2 普通攻球：侧身引拍到右侧腰后，转腰送臂在右前方胸腹高度击球，随挥抹到左前
		{ 12.0f, -46.0f, 20.0f, 76.0f,  -4.0f,  -6.0f, -22.0f, -6.0f, -18.0f },
		{ 26.0f, -12.0f,  8.0f, 68.0f,   0.0f,  20.0f,   4.0f, -12.0f,  -2.0f },
		{ 64.0f,  60.0f,  2.0f, 84.0f,   0.0f,   8.0f,  32.0f,  22.0f,  16.0f }
	}
};

// ---------------------------------------------------------------------------
// 摆走路姿势：两条腿交替迈步，膝盖在抬腿时弯曲
// 参数：
//   rig     —— PersonRig&，小人骨架
//   amount  —— float，0 = 站着不动，1 = 全速走路
//   lateral —— float，-1~+1，这一步有多少是「横着挪」（0 = 纯前后走，±1 = 纯侧移），
//              正数往小人自己的右边挪，负数往左边挪
// 说明：1) 前后走时大腿绕 X 前后摆；侧移时大腿绕 Z 左右张开，
//          两条腿交替朝同一个方向跨出去，看起来就是螃蟹那样的横挪碎步；
//       2) walkPhase 由走过的距离累加而来（见 updateWalk），所以脚步跟着地面速度走，
//          不会出现「脚在原地打滑」的观感
// ---------------------------------------------------------------------------
void poseLegs(PersonRig& rig, float amount, float lateral)
{
	float s = sinf(rig.walkPhase);

	// 前后分量：侧移越多，前后摆幅越小
	float latAbs = fabsf(lateral);
	float fw = 1.0f - latAbs;
	if (fw < 0.0f) fw = 0.0f;
	float swing = 32.0f * amount * fw;		// 步幅加大一点，走起来更有劲

	// 侧向分量：前半个周期右腿朝移动方向跨出去，后半个周期左腿跟上
	float dir = (lateral >= 0.0f) ? 1.0f : -1.0f;
	float side = 28.0f * amount * latAbs;
	float stepR = side * fmaxf(0.0f, s);
	float stepL = side * fmaxf(0.0f, -s);

	if (rig.thighL != NULL) {
		rig.thighL->rotation.x = swing * s;
		rig.thighL->rotation.z = dir * stepL;
	}
	if (rig.thighR != NULL) {
		rig.thighR->rotation.x = -swing * s;
		rig.thighR->rotation.z = dir * stepR;
	}

	// 摆动腿抬膝：一条腿往前摆的时候膝盖弯起来（抬得比原来高，跨步更利落）
	if (rig.shinL != NULL) rig.shinL->rotation.x = -amount * (14.0f + 38.0f * fmaxf(0.0f, -s));
	if (rig.shinR != NULL) rig.shinR->rotation.x = -amount * (14.0f + 38.0f * fmaxf(0.0f, s));

	// 脚踝反向补偿，让脚掌尽量贴着地面（前后 + 侧向都要补）
	if (rig.footL != NULL) {
		rig.footL->rotation.x = -amount * 12.0f * fmaxf(0.0f, s);
		rig.footL->rotation.z = -dir * stepL * 0.7f;
	}
	if (rig.footR != NULL) {
		rig.footR->rotation.x = -amount * 12.0f * fmaxf(0.0f, -s);
		rig.footR->rotation.z = -dir * stepR * 0.7f;
	}
}
// ---------------------------------------------------------------------------
// 挥拍动作：在三个关键帧（引拍 → 击球瞬间 → 随挥）之间插值，并驱动全身转体
// 参数：
//   rig   —— PersonRig&，要动的小人骨架
//   timer —— float&，挥拍剩余时间（就是 playerSwing / aiSwing），本函数会往里减 dt
//   type  —— int，球种：0 放高球、1 扣杀、2 普通击球（决定用哪一组关键帧）
//   dt    —— float，这一帧的时间间隔（秒）
// 说明：0.56 秒里前 40% 引拍到击球点、中间 22% 甩到随挥最大幅度、后面 38% 收回准备姿势；
//       持拍臂关节 + 球拍世界朝向 + 转腰角度一起插值，击球点球拍朝向稳定不再乱翻。
// ---------------------------------------------------------------------------
void animateSwing(PersonRig& rig, float& timer, int type, float dt)
{
	if (type < 0 || type > 2) type = 2;

	if (timer > 0.0f) {
		timer -= dt;

		float t = 1.0f - timer / SWING_TIME;
		if (t < 0.0f) t = 0.0f;
		if (t > 1.0f) t = 1.0f;

		ArmPose p = swingKeyframePose(type, t);
		if (rig.root != NULL) rig.root->rotation.y = glm::radians(p.bodyYaw);
		poseStrokeArm(rig, p);
	}
	else {
		if (rig.root != NULL) rig.root->rotation.y = 0.0f;
		poseStrokeArm(rig, READY_POSE);
	}
}

// ---------------------------------------------------------------------------
// 由挥拍类型 + 进度算出关键帧（含手臂、球拍朝向、转腰）
// 参数：
//   type —— int，0 放高球 / 1 扣杀 / 2 普通击球
//   t    —— float，0~1 的挥拍进度
// 返回值：ArmPose，所有字段插值后的姿势
// ---------------------------------------------------------------------------
static ArmPose lerpArmPose(const ArmPose& a, const ArmPose& b, float u)
{
	ArmPose p;
	p.shoulder = a.shoulder + (b.shoulder - a.shoulder) * u;
	p.shoulderY = a.shoulderY + (b.shoulderY - a.shoulderY) * u;
	p.shoulderZ = a.shoulderZ + (b.shoulderZ - a.shoulderZ) * u;
	p.elbow = a.elbow + (b.elbow - a.elbow) * u;
	p.wrist = a.wrist + (b.wrist - a.wrist) * u;
	p.paddlePitch = a.paddlePitch + (b.paddlePitch - a.paddlePitch) * u;
	p.paddleYaw = a.paddleYaw + (b.paddleYaw - a.paddleYaw) * u;
	p.paddleRoll = a.paddleRoll + (b.paddleRoll - a.paddleRoll) * u;
	p.bodyYaw = a.bodyYaw + (b.bodyYaw - a.bodyYaw) * u;
	return p;
}

ArmPose swingKeyframePose(int type, float t)
{
	if (type < 0 || type > 2) type = 2;
	if (t < 0.0f) t = 0.0f;
	if (t > 1.0f) t = 1.0f;

	const ArmPose& a = SWING_KEYS[type][0];
	const ArmPose& b = SWING_KEYS[type][1];
	const ArmPose& c = SWING_KEYS[type][2];

	const ArmPose* from = &a;
	const ArmPose* to = &b;
	float u;

	if (t < SWING_IMPACT_T) {			// 引拍 → 击球点：越来越快，击球那一下有「甩」的加速感
		u = t / SWING_IMPACT_T;
		u = u * u * (2.0f - u);
		from = &a; to = &b;
	}
	else if (t < SWING_FOLLOW_T) {		// 击球后甩到最大幅度：先猛后缓
		u = (t - SWING_IMPACT_T) / (SWING_FOLLOW_T - SWING_IMPACT_T);
		float k = 1.0f - u;
		u = 1.0f - k * k;
		from = &b; to = &c;
	}
	else {								// 随挥 → 回到准备姿势：平滑收住
		u = (t - SWING_FOLLOW_T) / (1.0f - SWING_FOLLOW_T);
		u = u * u * (3.0f - 2.0f * u);
		from = &c; to = &READY_POSE;
	}
	return lerpArmPose(*from, *to, u);
}

// ---------------------------------------------------------------------------
// 走路动画：根据「这一帧实际走了多远」推进步态相位，再摆腿
// 参数：
//   rig        —— PersonRig&，小人骨架
//   dx         —— float，这一帧沿小人「自己的左右方向」走了多少米（正 = 往右）
//   dz         —— float，这一帧沿小人「自己的前后方向」走了多少米
//   maxPerFrame—— float，这一帧最多能走的距离（速度 × dt），用来换算「走得多满」
//   dt         —— float，帧间隔（秒）
// 说明：相位按走过的距离累加（不是按时间），所以走快走慢脚步都跟得上，
//       停下来时相位不再增加，脚就停在原地，不会出现原地踏步或滑步；
//       dx / dz 决定这一步是「往前走」还是「横着挪」，横着挪就换成螃蟹碎步
// ---------------------------------------------------------------------------
void updateWalk(PersonRig& rig, float dx, float dz, float maxPerFrame, float dt)
{
	float moved = sqrtf(dx * dx + dz * dz);

	float amount = 0.0f;
	if (maxPerFrame > 1e-5f) {
		amount = moved / maxPerFrame;
	}
	if (amount > 1.0f) amount = 1.0f;

	// 这一步里「横向 / 前后」各占多少：横向 0 = 纯前后、±1 = 纯侧移；前后 + 往前、- 倒退
	float lateral = 0.0f;
	float forward = 0.0f;
	float sum = fabsf(dx) + fabsf(dz);
	if (sum > 1e-6f) {
		lateral = dx / sum;
		forward = dz / sum;
	}

	// 平滑一下，避免按键刚按下时腿突然一抖
	float k = dt * 10.0f;
	if (k > 1.0f) k = 1.0f;
	rig.walkAmount += (amount - rig.walkAmount) * k;
	rig.walkLateral += (lateral - rig.walkLateral) * k;
	rig.walkFwd += (forward - rig.walkFwd) * k;

	// 每走 0.85 米转一整圈（左右各迈一步）
	rig.walkPhase += moved / 0.85f * 6.2831853f;

	poseLegs(rig, rig.walkAmount, rig.walkLateral);
}

// ---------------------------------------------------------------------------
// 身体律动（走位倾斜 / 起伏 + 挥拍发力 + 左臂配平 + 站姿呼吸）
// 参数与返回值见 Person.h 的 poseBody 声明
// 说明：状态全部做指数平滑，从走到停、从挥拍到收拍都是连续过渡，不跳帧
// ---------------------------------------------------------------------------
static float uposeApproach(float cur, float target, float k)
{
	return cur + (target - cur) * k;
}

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

	float tFwd = 0.0f;			// 前倾（度，正 = 往前压）
	float tSide = 0.0f;			// 侧倾（度，正 = 往自己右边压）
	float tDrop = 0.0f;			// 重心下沉（米，正 = 往下）
	float tShX = 16.0f, tShZ = -6.0f, tElX = 78.0f;	// 左臂（不持拍那只手）
	// 右手（持拍手）只在「日常走路」模式里由这里摆；对局里的持拍臂交给准备姿势 / 挥拍关键帧 / IK
	float rSh = 8.0f, rEl = 20.0f, rZ = 0.0f;
	bool poseRightNow = false;

	if (!playMode) {
		// ======== 日常走路：人怎么走就怎么摆——身体基本直立，两条手臂一前一后自然甩 ========
		// 左手与左腿反相（左腿迈前时左手甩后），右手与右腿反相（右腿在后时右手甩前）
		// 也就是两条手臂互相反相、各自与同侧腿反相；肘随前摆弯一点，脚步沉一点，整体松弛自然
		tShX = 2.0f; tShZ = -4.0f; tElX = 14.0f;		// 站定：两臂自然下垂微屈
		rSh = 8.0f; rEl = 20.0f; rZ = 0.0f;
		poseRightNow = true;

		if (wa > 0.003f) {
			float fw2 = 1.0f - fabsf(lat) * 0.85f;		// 横移时前后摆臂幅度小一点
			if (fw2 < 0.0f) fw2 = 0.0f;
			float s = sinf(rig.walkPhase);
			// 左臂与左腿反相：左腿在前（s>0）→ 左臂往后
			tShX += 34.0f * wa * fw2 * (-s);
			tShZ += -4.0f * wa * lat;
			tElX += 26.0f * wa * fw2 * fmaxf(0.0f, -s) + 8.0f * wa;
			// 右臂与右腿反相：与左腿同相（s>0 时右臂往前甩）
			rSh += 30.0f * wa * fw2 * s;
			rEl += 18.0f * wa * fw2 * fmaxf(0.0f, s) + 6.0f * wa;
			rZ = 4.0f * wa * lat;
			// 身体直立，只有一点点前倾 / 侧倾；每步稍稍一沉
			tFwd += 3.5f * wa * fwd;
			tSide += 6.0f * wa * lat;
			tDrop += 0.028f * wa * (0.5f - 0.5f * cosf(2.0f * rig.walkPhase));
		}
		else {
			// 站定：轻微呼吸起伏
			float br = sinf(rig.idlePhase * 2.4f);
			tDrop += 0.005f * (0.5f + 0.5f * br);
			tShX += 1.5f * br;
			tElX += 2.0f * br;
			rSh += 1.0f * br;
			rEl += 1.5f * br;
		}
		swingType = -1;			// 日常走路不做挥拍发力这套
	}
	else {
		// ======== 对局中：乒乓球准备姿势（屈膝压重心、两臂都弯在身前），走位带运动感 ========
		if (wa > 0.003f) {
			// 往前跑身体往前压，倒退时略微后仰（幅度收着点，别像鞠躬）
			tFwd += 8.0f * wa * fwd;
			// 横移时往移动方向压重心
			tSide += 10.0f * wa * lat;
			// 每迈一步沉一下（半个周期一步 → 用 2*phase 算）
			tDrop += 0.024f * wa * (0.5f - 0.5f * cosf(2.0f * rig.walkPhase));
			// 左臂与左腿反相小幅摆动（只是肘弯着前后带一点，不甩开），横移时略微张开配平
			float s = sinf(rig.walkPhase);
			tShX += 14.0f * wa * fw * (-s);
			tShZ += -4.0f * wa * lat;
			tElX += 8.0f * wa + 10.0f * wa * fabsf(s);
		}
		else {
			// 站定：屈膝压重心的乒乓球准备姿势 + 轻微呼吸起伏
			float br = sinf(rig.idlePhase * 2.4f);
			tDrop += 0.020f + 0.004f * (0.5f + 0.5f * br);
			tFwd += 3.5f + 1.2f * (0.5f + 0.5f * br);
			tShX += 1.5f * br;
			tElX += 2.5f * br;
		}
	}

	// ---- 目标姿态：挥拍发力 ----
	if (swingType >= 0) {
		float t = swingT;
		if (t < 0.0f) t = 0.0f;
		if (t > 1.0f) t = 1.0f;

		// drive：0 = 准备，击球瞬间（SWING_IMPACT_T）= 1，随挥后平滑收回
		float drive;
		if (t < SWING_IMPACT_T) {
			float u = t / SWING_IMPACT_T;
			drive = u * u;						// 越接近击球越用力
		}
		else {
			float u = (t - SWING_IMPACT_T) / (1.0f - SWING_IMPACT_T);
			float k = 1.0f - u;
			drive = k * k * (3.0f - 2.0f * k);
		}
		if (swingType == 0) {					// 放高球：沉下去往上一挑；左手压住不乱动
			tDrop += 0.085f * drive;
			tFwd += 7.0f * drive;
			tShX += -6.0f * drive;
			tShZ += 4.0f * drive;
			tElX += 6.0f * drive;
		}
		else if (swingType == 1) {				// 扣杀：引拍挺身，击球往前压并把重心砸下去；
			// 左手抬到胸前偏左、肘弯着保持平衡，不举过头
			float rise = (t < SWING_IMPACT_T)
				? sinf(t / SWING_IMPACT_T * 3.14159265f) : 0.0f;
			tDrop += -0.025f * rise + 0.042f * drive;
			tFwd += 16.0f * drive;
			tShX += 26.0f * drive;
			tShZ += -6.0f * drive;
			tElX += -22.0f * drive;
		}
		else {									// 正常攻球：往前送肩；左手收在身前顺势一带
			tDrop += 0.032f * drive;
			tFwd += 10.0f * drive;
			tShX += 4.0f * drive;
			tShZ += 6.0f * drive;
			tElX += 8.0f * drive;
		}
		// 挥拍时横移的侧倾让位给发力前倾
		tSide *= 1.0f - 0.5f * drive;
	}

	// ---- 指数平滑（帧率无关）----
	float k = 1.0f - expf(-dt * 16.0f);
	float kd = 1.0f - expf(-dt * 22.0f);
	rig.bodyLeanFwd = uposeApproach(rig.bodyLeanFwd, tFwd, k);
	rig.bodyLeanSide = uposeApproach(rig.bodyLeanSide, tSide, k);
	rig.bodyDrop = uposeApproach(rig.bodyDrop, tDrop, kd);
	rig.lShX = uposeApproach(rig.lShX, tShX, k);
	rig.lShZ = uposeApproach(rig.lShZ, tShZ, k);
	rig.lElX = uposeApproach(rig.lElX, tElX, k);

	// ---- 写回骨架：根节点绕脚底小角度倾斜（rotation.x 正 = 后仰，所以前倾取负）----
	if (rig.root != NULL) {
		rig.root->rotation.x = -rig.bodyLeanFwd * 0.01745329f;
		// 场景图里 rotation.z 是绕世界 Z 轴（在朝向 yaw 之后才转）：
		// 朝 -Z（yaw 0）时往右压 = 负角；朝 +Z（yaw 180，对面 AI）时方向反着来，
		// 所以乘 cos(yaw) 把符号对回去；朝 ±X 的极少数情况（球馆里侧对镜头）侧倾自动收敛为 0
		float yawCos = cosf(rig.root->rotation.y * 0.01745329f);
		rig.root->rotation.z = -rig.bodyLeanSide * 0.01745329f * yawCos;
	}
	if (rig.lShoulder != NULL) {
		rig.lShoulder->rotation.x = rig.lShX;
		rig.lShoulder->rotation.z = rig.lShZ;
	}
	if (rig.lElbow != NULL) rig.lElbow->rotation.x = rig.lElX;
	// 日常走路模式：持拍那只手也按走路节奏前后自然摆（对局里不碰，交给 poseArm / IK）
	if (poseRightNow && rig.shoulder != NULL) {
		poseArm(rig, rSh, rEl, WRIST_BASE, rZ);
	}

	// 对局站定 / 挥拍时：双腿微屈准备（左腿稍前、右腿稍后，像真人侧身打球）
	float waLeg = rig.walkAmount;
	if (playMode && waLeg <= 0.003f) {
		if (rig.thighL != NULL) rig.thighL->rotation.x = 20.0f;
		if (rig.thighR != NULL) rig.thighR->rotation.x = 10.0f;
		if (rig.shinL != NULL) rig.shinL->rotation.x = -38.0f;
		if (rig.shinR != NULL) rig.shinR->rotation.x = -28.0f;
		if (rig.footL != NULL) rig.footL->rotation.x = 18.0f;
		if (rig.footR != NULL) rig.footR->rotation.x = 18.0f;
	}

	return -rig.bodyDrop;		// 负值 = 往下沉
}
// ---------------------------------------------------------------------------
// 球拍中心的世界坐标：直接取「球拍」节点的世界矩阵平移部分
// 参数：rig —— PersonRig&，小人骨架
// 返回值：glm::vec3，拍面中心的世界坐标
// 说明：和渲染用的是同一套矩阵，所以「看到拍子在哪，判定就在哪」，
//       不会再出现「拍子还没碰到球，球就飞出去」的错觉
// ---------------------------------------------------------------------------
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
	poseArm(rig, a.shoulder, a.elbow, a.wrist, a.shoulderZ, a.shoulderY);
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
	poseArm(rig, pose.shoulder, pose.elbow, pose.wrist, pose.shoulderZ, pose.shoulderY);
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
