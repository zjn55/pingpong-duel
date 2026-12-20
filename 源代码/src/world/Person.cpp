// ===========================================================================
// world/Person.cpp —— 方块小人：骨架搭建 + 手臂 / 腿 / 挥拍动画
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
// ---------------------------------------------------------------------------
// 小工具：把半径 0.5 的球缩放成椭球，用来拼圆润的身体部件（头、肩、手臂、裤腿…）
// 参数：
//   parent —— SceneNode*，椭球挂到哪个节点底下
//   name   —— const std::string&，节点名（层级展示 / 调试用）
//   pos    —— const glm::vec3&，椭球中心在父节点局部坐标里的位置
//   size   —— const glm::vec3&，x / y / z 三个方向的椭球直径（宽、高、厚）
//   color  —— const glm::vec3&，颜色（没有贴图，直接是基色）
//   spec   —— float，高光强度（布料 0.15 左右，皮肤 0.3）
//   shin   —— float，高光指数（越小高光越散）
// 返回值：SceneNode*，新造出来的网格节点
// ---------------------------------------------------------------------------
static SceneNode* addEllipsoid(SceneNode* parent, const std::string& name, const glm::vec3& pos,
	const glm::vec3& size, const glm::vec3& color, float spec, float shin)
{
	return addMeshNode(name, parent, pos, glm::vec3(0.0f), size, newSphere(0.5f, 14, 10), "", color, spec, shin, 0);
}

// ---------------------------------------------------------------------------
// 造一个小人（精修版）：圆润的椭球部件拼出球衣 / 短裤 / 球袜 / 球鞋，
// 用单独的节点挂头（短发 + 双耳 + 脸）、脖子、领口、护腕和球拍。
// 层级：场景 → 小人 → 肩 → 肘 → 腕 → 球拍   （球拍在第 6 层）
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

PersonRig buildPerson(const std::string& name, SceneNode* parent, const glm::vec3& position,
	const glm::vec3& shirtColor, float faceYaw)
{
	const glm::vec3 skin(0.90f, 0.72f, 0.57f);			// 肤色
	const glm::vec3 hair(0.09f, 0.075f, 0.07f);			// 黑发
	const glm::vec3 pants(0.16f, 0.19f, 0.27f);			// 深蓝运动短裤
	const glm::vec3 white(0.94f, 0.94f, 0.96f);			// 领口 / 袜子 / 鞋底
	const glm::vec3 shoe(0.90f, 0.90f, 0.89f);			// 白色球鞋鞋面
	const glm::vec3 rubber(0.85f, 0.20f, 0.20f);		// 红色胶皮
	const glm::vec3 sponge(0.13f, 0.13f, 0.15f);		// 球拍背面海绵
	const glm::vec3 wood(0.55f, 0.36f, 0.20f);			// 拍柄木色
	const glm::vec3 shirtDark = shirtColor * 0.82f;		// 下摆 / 鞋跟：同色系深一号

	PersonRig rig;
	rig.root = addNode(name, parent, position, glm::vec3(0.0f, faceYaw, 0.0f), glm::vec3(PERSON_SCALE));

	// ---- 双腿：髋 → 膝 → 踝，三段都能单独转 ----
	for (int i = 0; i < 2; i++) {
		float sx = (i == 0) ? -0.085f : 0.085f;
		float out = (i == 0) ? -1.0f : 1.0f;		// 外侧方向（x 正负）
		std::string side = (i == 0) ? "左" : "右";

		SceneNode* thigh = addNode(side + "髋", rig.root,
			glm::vec3(sx, 0.36f, 0.0f), glm::vec3(0.0f), glm::vec3(1.0f));
		// 短裤裤腿
		addEllipsoid(thigh, side + "裤腿", glm::vec3(0.0f, -0.075f, 0.0f),
			glm::vec3(0.155f, 0.23f, 0.175f), pants, 0.15f, 16.0f);
		// 裤腿外侧白色竖条
		addEllipsoid(thigh, side + "裤线", glm::vec3(out * 0.074f, -0.07f, 0.008f),
			glm::vec3(0.022f, 0.19f, 0.15f), white, 0.15f, 16.0f);

		SceneNode* shin = addNode(side + "膝", thigh,
			glm::vec3(0.0f, -0.18f, 0.0f), glm::vec3(0.0f), glm::vec3(1.0f));
		// 膝盖（盖住大腿/小腿的接缝）+ 裸露的小腿
		addEllipsoid(shin, side + "膝盖", glm::vec3(0.0f), glm::vec3(0.112f, 0.11f, 0.115f), skin, 0.3f, 24.0f);
		addEllipsoid(shin, side + "小腿", glm::vec3(0.0f, -0.08f, 0.0f), glm::vec3(0.102f, 0.22f, 0.112f), skin, 0.3f, 24.0f);
		// 运动袜：白色袜筒 + 球队色袜口
		addEllipsoid(shin, side + "袜筒", glm::vec3(0.0f, -0.148f, 0.0f), glm::vec3(0.108f, 0.10f, 0.118f), white, 0.12f, 16.0f);
		addEllipsoid(shin, side + "袜口", glm::vec3(0.0f, -0.102f, 0.0f), glm::vec3(0.110f, 0.026f, 0.120f), shirtColor, 0.12f, 16.0f);

		SceneNode* foot = addNode(side + "踝", shin,
			glm::vec3(0.0f, -0.18f, 0.0f), glm::vec3(0.0f), glm::vec3(1.0f));
		// 球鞋：白色鞋底 + 白色鞋面 + 球队色鞋头 + 深色鞋跟
		addEllipsoid(foot, side + "鞋底", glm::vec3(0.0f, -0.036f, -0.032f), glm::vec3(0.108f, 0.032f, 0.195f), white, 0.1f, 16.0f);
		addEllipsoid(foot, side + "鞋面", glm::vec3(0.0f, -0.012f, -0.03f), glm::vec3(0.102f, 0.08f, 0.172f), shoe, 0.2f, 24.0f);
		addEllipsoid(foot, side + "鞋头", glm::vec3(0.0f, -0.02f, -0.096f), glm::vec3(0.092f, 0.06f, 0.064f), shirtColor, 0.2f, 24.0f);
		addEllipsoid(foot, side + "鞋跟", glm::vec3(0.0f, -0.016f, 0.03f), glm::vec3(0.094f, 0.064f, 0.045f), shirtDark, 0.2f, 24.0f);

		if (i == 0) { rig.thighL = thigh; rig.shinL = shin; rig.footL = foot; }
		else { rig.thighR = thigh; rig.shinR = shin; rig.footR = foot; }
	}

	// ---- 躯干：纯变换节点（挂在 root 的 (0, 0.57, 0)），球衣 / 下摆 / 短裤都是它的子节点 ----
	// 注意：这里改成「分组节点 + 椭球子网格」之后，胸前校徽的挂法也跟着改了（见 Scene.cpp 的 attachChestLogo）
	rig.torso = addNode("躯干", rig.root, glm::vec3(0.0f, 0.57f, 0.0f), glm::vec3(0.0f), glm::vec3(1.0f));
	// 球衣主体：椭球（root 坐标 y 约 0.36 ~ 0.76）
	addEllipsoid(rig.torso, "球衣", glm::vec3(0.0f, -0.01f, 0.0f), glm::vec3(0.36f, 0.40f, 0.225f), shirtColor, 0.18f, 20.0f);
	// 肩胸：横向加宽的一段，把两侧肩关节和球衣连成倒三角的运动体型
	addEllipsoid(rig.torso, "肩胸", glm::vec3(0.0f, 0.125f, 0.0f), glm::vec3(0.44f, 0.165f, 0.21f), shirtColor, 0.18f, 20.0f);
	// 球衣下摆：深一号的包边，盖住短裤裤腰
	addEllipsoid(rig.torso, "下摆", glm::vec3(0.0f, -0.155f, 0.0f), glm::vec3(0.355f, 0.13f, 0.24f), shirtDark, 0.15f, 16.0f);
	// 短裤裤腰 / 臀部（root 坐标 y 约 0.235 ~ 0.435）
	addEllipsoid(rig.torso, "短裤", glm::vec3(0.0f, -0.235f, 0.0f), glm::vec3(0.33f, 0.20f, 0.226f), pants, 0.15f, 16.0f);

	// ---- 白色圆领口 + 脖子 + 头 ----
	addEllipsoid(rig.root, "领口", glm::vec3(0.0f, 0.782f, -0.008f), glm::vec3(0.17f, 0.05f, 0.155f), white, 0.15f, 16.0f);
	addEllipsoid(rig.root, "脖子", glm::vec3(0.0f, 0.80f, 0.0f), glm::vec3(0.10f, 0.11f, 0.10f), skin, 0.3f, 24.0f);
	SceneNode* head = addMeshNode("头", rig.root, glm::vec3(0.0f, 0.88f, 0.0f), glm::vec3(0.0f),
		glm::vec3(1.0f), newSphere(0.115f, 20, 14), "", skin, 0.3f, 32.0f, 0);
	// 短发：只包住头顶和后脑（球心往后、往上挪），不会挡住前面的脸
	addEllipsoid(head, "短发", glm::vec3(0.0f, 0.023f, 0.033f), glm::vec3(0.222f, 0.222f, 0.222f), hair, 0.25f, 24.0f);
	addEllipsoid(head, "头顶发", glm::vec3(0.006f, 0.10f, 0.022f), glm::vec3(0.13f, 0.074f, 0.145f), hair, 0.25f, 24.0f);
	// 双耳
	addEllipsoid(head, "左耳", glm::vec3(-0.112f, -0.004f, 0.012f), glm::vec3(0.032f, 0.058f, 0.048f), skin, 0.3f, 24.0f);
	addEllipsoid(head, "右耳", glm::vec3(0.112f, -0.004f, 0.012f), glm::vec3(0.032f, 0.058f, 0.048f), skin, 0.3f, 24.0f);

	// ---- 脸：一块贴着头球面的圆片，贴图就是表情包 ----
	// 半径比头大 1.5 毫米，避免和头共面闪烁；不投影（贴在头上，投影算多余）。
	rig.face = addMeshNode("脸", head, glm::vec3(0.0f), glm::vec3(0.0f), glm::vec3(1.0f),
		newFaceCap(0.1165f, 0.083f, 40), "", glm::vec3(1.0f), 0.1f, 8.0f, 0);
	rig.face->castShadow = 0;

	// ---- 左臂（短袖 + 袖口 + 上臂 + 肘 + 前臂 + 手，自然下垂）----
	SceneNode* lArm = addNode("左肩", rig.root, glm::vec3(-0.215f, 0.76f, 0.0f),
		glm::vec3(0.0f), glm::vec3(1.0f));
	addEllipsoid(lArm, "左袖", glm::vec3(0.0f, -0.05f, 0.0f), glm::vec3(0.112f, 0.15f, 0.12f), shirtColor, 0.18f, 20.0f);
	addEllipsoid(lArm, "左袖口", glm::vec3(0.0f, -0.12f, 0.0f), glm::vec3(0.106f, 0.028f, 0.114f), white, 0.15f, 16.0f);
	addEllipsoid(lArm, "左上臂", glm::vec3(0.0f, -0.095f, 0.0f), glm::vec3(0.086f, 0.16f, 0.09f), skin, 0.3f, 24.0f);
	SceneNode* lElbow = addNode("左肘", lArm, glm::vec3(0.0f, -0.16f, 0.0f),
		glm::vec3(8.0f, 0.0f, 0.0f), glm::vec3(1.0f));
	addEllipsoid(lElbow, "左肘关节", glm::vec3(0.0f), glm::vec3(0.076f, 0.076f, 0.076f), skin, 0.3f, 24.0f);
	addEllipsoid(lElbow, "左前臂", glm::vec3(0.0f, -0.075f, 0.0f), glm::vec3(0.076f, 0.15f, 0.08f), skin, 0.3f, 24.0f);
	addEllipsoid(lElbow, "左手", glm::vec3(0.0f, -0.155f, 0.0f), glm::vec3(0.082f, 0.095f, 0.085f), skin, 0.3f, 24.0f);

	// ---- 持拍臂：肩 → 肘 → 腕 → 球拍，挥拍动画只改这三个关节 ----
	SceneNode* shoulder = addNode("右肩", rig.root, glm::vec3(0.215f, 0.76f, 0.0f),
		glm::vec3(SHOULDER_BASE, 0.0f, 0.0f), glm::vec3(1.0f));
	addEllipsoid(shoulder, "右袖", glm::vec3(0.0f, -0.048f, 0.0f), glm::vec3(0.114f, 0.145f, 0.122f), shirtColor, 0.18f, 20.0f);
	addEllipsoid(shoulder, "右袖口", glm::vec3(0.0f, -0.112f, 0.0f), glm::vec3(0.108f, 0.028f, 0.116f), white, 0.15f, 16.0f);
	addEllipsoid(shoulder, "右上臂", glm::vec3(0.0f, -0.08f, 0.0f), glm::vec3(0.088f, 0.15f, 0.092f), skin, 0.3f, 24.0f);

	SceneNode* elbow = addNode("右肘", shoulder, glm::vec3(0.0f, -0.14f, 0.0f),
		glm::vec3(ELBOW_BASE, 0.0f, 0.0f), glm::vec3(1.0f));
	addEllipsoid(elbow, "右肘关节", glm::vec3(0.0f), glm::vec3(0.078f, 0.078f, 0.078f), skin, 0.3f, 24.0f);
	addEllipsoid(elbow, "右前臂", glm::vec3(0.0f, -0.065f, 0.0f), glm::vec3(0.078f, 0.14f, 0.082f), skin, 0.3f, 24.0f);

	// 手腕：挥拍时靠它「抖腕」，三种球的手腕动作各不相同
	SceneNode* wrist = addNode("右手腕", elbow, glm::vec3(0.0f, -0.13f, 0.0f),
		glm::vec3(WRIST_BASE, 0.0f, 0.0f), glm::vec3(1.0f));
	addEllipsoid(wrist, "护腕", glm::vec3(0.0f, 0.012f, 0.0f), glm::vec3(0.086f, 0.036f, 0.09f), white, 0.15f, 16.0f);
	addEllipsoid(wrist, "右手", glm::vec3(0.0f, -0.006f, 0.0f), glm::vec3(0.086f, 0.095f, 0.09f), skin, 0.3f, 24.0f);

	// 球拍：拍柄插在手里，拍面是压扁的椭球（圆拍面），圆心在球拍节点 (0,-0.07,0)
	// —— 这个圆心是 paddleFaceWorldPos 的取值点，绝对不能动
	SceneNode* paddle = addNode("球拍", wrist, glm::vec3(0.0f, -0.03f, -0.02f),
		glm::vec3(0.0f), glm::vec3(1.0f));
	addEllipsoid(paddle, "拍柄", glm::vec3(0.0f, 0.055f, 0.0f), glm::vec3(0.048f, 0.115f, 0.04f), wood, 0.2f, 24.0f);
	addEllipsoid(paddle, "拍面", glm::vec3(0.0f, -0.07f, 0.0f), glm::vec3(0.168f, 0.185f, 0.020f), rubber, 0.35f, 48.0f);
	addEllipsoid(paddle, "拍背", glm::vec3(0.0f, -0.07f, 0.011f), glm::vec3(0.158f, 0.174f, 0.012f), sponge, 0.15f, 24.0f);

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
void poseArm(PersonRig& rig, float shoulderDeg, float elbowDeg, float wristDeg, float shoulderZ)
{
	if (rig.shoulder != NULL) {
		rig.shoulder->rotation.x = shoulderDeg;
		rig.shoulder->rotation.z = shoulderZ;
	}
	if (rig.elbow != NULL) rig.elbow->rotation.x = elbowDeg;
	if (rig.wrist != NULL) rig.wrist->rotation.x = wristDeg;

	// 球拍单独补偿角度：手臂往前抬多少、往侧面摆多少，球拍就反着转回多少，
	// 这样拍面始终大致竖着朝前（不然手臂一平举，拍面会变成一块横着的板子）
	if (rig.paddle != NULL) {
		rig.paddle->rotation.x = -(shoulderDeg + elbowDeg + wristDeg) - 20.0f;
		rig.paddle->rotation.z = -shoulderZ;
	}
}

// ---------------------------------------------------------------------------
// 挥拍姿势关键帧：每个球种三组角度（引拍 → 击球瞬间 → 随挥）
// 字段顺序：{ 肩抬头角, 肩侧摆角, 肘, 腕 }
//   0 放高球：拍子先举高，再从上往下削到低位击球（击球点在腰腹高度，之后继续往下）
//   1 扣杀　：举过头顶，在高位（额头以上）击球，然后一路往下压
//   2 普通球：从右下往左上抹（引拍在身体右下方，击球后随挥甩到左上方）
// 说明：三组动作的「击球瞬间」高度差拉开了，判定盒才谈得上各管一段高度
// ---------------------------------------------------------------------------
const ArmPose SWING_KEYS[3][3] = {
	{ { 115.0f,  4.0f, 50.0f,  15.0f }, { 45.0f,   4.0f, 85.0f,  25.0f }, { 12.0f,   4.0f, 40.0f,   5.0f } },
	{ { 200.0f,  0.0f, 60.0f, -15.0f }, { 140.0f,  0.0f, 25.0f, -25.0f }, { 40.0f,   0.0f, 55.0f, -25.0f } },
	{ { 12.0f,  32.0f, 55.0f,   0.0f }, { 72.0f,  20.0f, 32.0f,  -8.0f }, { 112.0f, 34.0f, 45.0f,   0.0f } }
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
	float swing = 26.0f * amount * fw;

	// 侧向分量：前半个周期右腿朝移动方向跨出去，后半个周期左腿跟上
	float dir = (lateral >= 0.0f) ? 1.0f : -1.0f;
	float side = 24.0f * amount * latAbs;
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

	// 摆动腿抬膝：一条腿往前摆的时候膝盖弯起来
	if (rig.shinL != NULL) rig.shinL->rotation.x = -amount * (12.0f + 30.0f * fmaxf(0.0f, -s));
	if (rig.shinR != NULL) rig.shinR->rotation.x = -amount * (12.0f + 30.0f * fmaxf(0.0f, s));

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
// 挥拍动作：在三个关键帧（引拍 → 击球瞬间 → 随挥）之间插值
// 参数：
//   rig   —— PersonRig&，要动的小人骨架
//   timer —— float&，挥拍剩余时间（就是 playerSwing / aiSwing），本函数会往里减 dt
//   type  —— int，球种：0 放高球、1 扣杀、2 普通击球（决定用哪一组关键帧）
//   dt    —— float，这一帧的时间间隔（秒）
// 说明：0.45 秒里前 42% 引拍到击球点、中间 20% 甩到随挥最大幅度、后面 38% 收回准备姿势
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
		poseArm(rig, p.shoulder, p.elbow, p.wrist, p.shoulderZ);
	}
	else {
		poseArm(rig, SHOULDER_BASE, ELBOW_BASE, WRIST_BASE);
	}
}

// ---------------------------------------------------------------------------
// 由挥拍类型 + 进度算出关键帧角度（不含 IK 修正）
// 参数：
//   type —— int，0 放高球 / 1 扣杀 / 2 普通击球
//   t    —— float，0~1 的挥拍进度
// 返回值：ArmPose，四个关节角（度）
// ---------------------------------------------------------------------------
ArmPose swingKeyframePose(int type, float t)
{
	if (type < 0 || type > 2) type = 2;
	if (t < 0.0f) t = 0.0f;
	if (t > 1.0f) t = 1.0f;

	const ArmPose& a = SWING_KEYS[type][0];
	const ArmPose& b = SWING_KEYS[type][1];
	const ArmPose& c = SWING_KEYS[type][2];

	ArmPose p;
	const ArmPose* from = &a;
	const ArmPose* to = &b;
	float u;

	if (t < SWING_IMPACT_T) {			// 引拍：慢慢收到击球点
		u = t / SWING_IMPACT_T;
		from = &a; to = &b;
	}
	else if (t < SWING_FOLLOW_T) {		// 击球后甩到最大幅度
		u = (t - SWING_IMPACT_T) / (SWING_FOLLOW_T - SWING_IMPACT_T);
		from = &b; to = &c;
	}
	else {								// 随挥 → 回到准备姿势
		u = (t - SWING_FOLLOW_T) / (1.0f - SWING_FOLLOW_T);
		from = &c; to = &a;
	}

	p.shoulder = from->shoulder + (to->shoulder - from->shoulder) * u;
	p.shoulderZ = from->shoulderZ + (to->shoulderZ - from->shoulderZ) * u;
	p.elbow = from->elbow + (to->elbow - from->elbow) * u;
	p.wrist = from->wrist + (to->wrist - from->wrist) * u;
	return p;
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

	// 这一步里「横向」占多少：0 = 纯前后走，±1 = 纯侧移
	float lateral = 0.0f;
	float sum = fabsf(dx) + fabsf(dz);
	if (sum > 1e-6f) {
		lateral = dx / sum;
	}

	// 平滑一下，避免按键刚按下时腿突然一抖
	float k = dt * 10.0f;
	if (k > 1.0f) k = 1.0f;
	rig.walkAmount += (amount - rig.walkAmount) * k;
	rig.walkLateral += (lateral - rig.walkLateral) * k;

	// 每走 0.85 米转一整圈（左右各迈一步）
	rig.walkPhase += moved / 0.85f * 6.2831853f;

	poseLegs(rig, rig.walkAmount, rig.walkLateral);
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

	rig.walkAmount = 0.0f;
}