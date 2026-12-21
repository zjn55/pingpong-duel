// ===========================================================================
// world/Person.cpp —— 木头关节木偶人：骨架搭建 + 手臂 / 腿 / 挥拍动画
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
	SceneNode* n = addMeshNode(name, parent, pos, glm::vec3(0.0f), size, newSphere(0.5f, 14, 10), "", color, spec, shin, 0);
	n->cullBack = 1;		// 球体是封闭实心体：背对相机的那一半不画
	return n;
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
	(void)shirtColor;									// 木偶人造型统一用木头原色，衣服颜色不再使用
	const glm::vec3 woodL(0.84f, 0.66f, 0.43f);			// 浅木色（头、胸、四肢主体）
	const glm::vec3 wood(0.76f, 0.57f, 0.35f);			// 木色（骨盆、手、脚）
	const glm::vec3 woodD(0.52f, 0.36f, 0.21f);			// 深木色（外露的球关节、脖子）
	const glm::vec3 woodK(0.34f, 0.22f, 0.12f);			// 最深的木色（关节轴钉 / 头顶小木钮）
	const glm::vec3 rubber(0.85f, 0.20f, 0.20f);		// 红色胶皮
	const glm::vec3 sponge(0.13f, 0.13f, 0.15f);		// 球拍背面海绵
	const glm::vec3 woodHandle(0.55f, 0.36f, 0.20f);	// 拍柄木色

	// 身体各部分的明暗系数（相对身体主色；关节球最暗，手脚 / 骨盆稍暗）
	const float BODY_MAIN = 1.0f;
	const float BODY_MID  = 0.88f;
	const float BODY_JOINT = 0.64f;
	const float BODY_DARK = 0.42f;

	PersonRig rig;
	rig.root = addNode(name, parent, position, glm::vec3(0.0f, faceYaw, 0.0f), glm::vec3(PERSON_SCALE));

	// 登记一个会跟随身体颜色变色的部件
	auto regBody = [&rig](SceneNode* n, float shade) {
		PersonBodyPart bp;
		bp.node = n;
		bp.shade = shade;
		rig.bodyParts.push_back(bp);
	};

	// ---- 双腿：髋 → 膝 → 踝，关节球外露（画室人体木偶那种）----
	for (int i = 0; i < 2; i++) {
		float sx = (i == 0) ? -0.085f : 0.085f;
		std::string side = (i == 0) ? "左" : "右";

		SceneNode* thigh = addNode(side + "髋", rig.root,
			glm::vec3(sx, 0.36f, 0.0f), glm::vec3(0.0f), glm::vec3(1.0f));
		// 髋关节球（深木色）
		regBody(addEllipsoid(thigh, side + "髋关节", glm::vec3(0.0f), glm::vec3(0.132f, 0.132f, 0.138f), woodD, 0.35f, 36.0f), BODY_JOINT);
		// 大腿：木色椭球段
		regBody(addEllipsoid(thigh, side + "大腿", glm::vec3(0.0f, -0.092f, 0.0f),
			glm::vec3(0.132f, 0.225f, 0.142f), woodL, 0.30f, 36.0f), BODY_MAIN);

		SceneNode* shin = addNode(side + "膝", thigh,
			glm::vec3(0.0f, -0.18f, 0.0f), glm::vec3(0.0f), glm::vec3(1.0f));
		// 膝关节球（深木色）+ 小腿
		regBody(addEllipsoid(shin, side + "膝关节", glm::vec3(0.0f), glm::vec3(0.112f, 0.112f, 0.118f), woodD, 0.35f, 36.0f), BODY_JOINT);
		regBody(addEllipsoid(shin, side + "小腿", glm::vec3(0.0f, -0.098f, 0.0f), glm::vec3(0.108f, 0.215f, 0.118f), woodL, 0.30f, 36.0f), BODY_MAIN);

		SceneNode* foot = addNode(side + "踝", shin,
			glm::vec3(0.0f, -0.18f, 0.0f), glm::vec3(0.0f), glm::vec3(1.0f));
		// 踝关节球 + 木脚（一块圆润的木头脚掌，不做鞋）
		regBody(addEllipsoid(foot, side + "踝关节", glm::vec3(0.0f), glm::vec3(0.090f, 0.090f, 0.095f), woodD, 0.35f, 36.0f), BODY_JOINT);
		regBody(addEllipsoid(foot, side + "木脚", glm::vec3(0.0f, -0.030f, -0.045f), glm::vec3(0.114f, 0.066f, 0.215f), wood, 0.30f, 32.0f), BODY_MID);

		if (i == 0) { rig.thighL = thigh; rig.shinL = shin; rig.footL = foot; }
		else { rig.thighR = thigh; rig.shinR = shin; rig.footR = foot; }
	}

	// ---- 躯干：胸 + 腰关节 + 骨盆，全是木头颜色 ----
	rig.torso = addNode("躯干", rig.root, glm::vec3(0.0f, 0.57f, 0.0f), glm::vec3(0.0f), glm::vec3(1.0f));
	// 木偶胸腔（节点名保留「球衣」，胸前校徽 attachChestLogo 仍按这个椭球表面贴）
	regBody(addEllipsoid(rig.torso, "球衣", glm::vec3(0.0f, -0.01f, 0.0f), glm::vec3(0.36f, 0.40f, 0.225f), woodL, 0.28f, 36.0f), BODY_MAIN);
	// 肩胸：横向加宽把两侧肩关节连起来
	regBody(addEllipsoid(rig.torso, "肩胸", glm::vec3(0.0f, 0.125f, 0.0f), glm::vec3(0.44f, 0.165f, 0.21f), woodL, 0.28f, 36.0f), BODY_MAIN);
	// 腰关节：深木色球，做出上下半身分节的感觉
	regBody(addEllipsoid(rig.torso, "腰关节", glm::vec3(0.0f, -0.152f, 0.0f), glm::vec3(0.255f, 0.125f, 0.20f), woodD, 0.35f, 36.0f), BODY_JOINT);
	// 骨盆（节点名保留「短裤」）
	regBody(addEllipsoid(rig.torso, "短裤", glm::vec3(0.0f, -0.235f, 0.0f), glm::vec3(0.315f, 0.20f, 0.218f), wood, 0.30f, 32.0f), BODY_MID);

	// ---- 脖子（深木色颈关节） + 木头圆头 ----
	regBody(addEllipsoid(rig.root, "脖子", glm::vec3(0.0f, 0.795f, 0.0f), glm::vec3(0.095f, 0.105f, 0.095f), woodD, 0.35f, 36.0f), BODY_JOINT);
	SceneNode* head = addMeshNode("头", rig.root, glm::vec3(0.0f, 0.88f, 0.0f), glm::vec3(0.0f),
		glm::vec3(1.0f), newSphere(0.115f, 20, 14), "", woodL, 0.32f, 40.0f, 0);
	head->cullBack = 1;		// 封闭球体，背面剔除
	regBody(head, BODY_MAIN);
	// 头顶小木钮（像玩具木偶头上的圆木珠）
	regBody(addEllipsoid(head, "头顶木钮", glm::vec3(0.0f, 0.125f, 0.0f), glm::vec3(0.050f, 0.040f, 0.050f), woodK, 0.35f, 36.0f), BODY_DARK);

	// ---- 脸：贴着木偶头球面的圆片，贴图仍是 8 张表情头像 ----
	rig.face = addMeshNode("脸", head, glm::vec3(0.0f), glm::vec3(0.0f), glm::vec3(1.0f),
		newFaceCap(0.1165f, 0.083f, 40), "", glm::vec3(1.0f), 0.1f, 8.0f, 0);
	rig.face->castShadow = 0;

	// ---- 左臂：肩球 → 上臂 → 肘球 → 前臂 → 木手 ----
	SceneNode* lArm = addNode("左肩", rig.root, glm::vec3(-0.215f, 0.76f, 0.0f),
		glm::vec3(0.0f), glm::vec3(1.0f));
	regBody(addEllipsoid(lArm, "左肩关节", glm::vec3(0.0f), glm::vec3(0.124f, 0.124f, 0.124f), woodD, 0.35f, 36.0f), BODY_JOINT);
	regBody(addEllipsoid(lArm, "左上臂", glm::vec3(0.0f, -0.092f, 0.0f), glm::vec3(0.098f, 0.175f, 0.102f), woodL, 0.30f, 36.0f), BODY_MAIN);
	SceneNode* lElbow = addNode("左肘", lArm, glm::vec3(0.0f, -0.16f, 0.0f),
		glm::vec3(8.0f, 0.0f, 0.0f), glm::vec3(1.0f));
	regBody(addEllipsoid(lElbow, "左肘关节", glm::vec3(0.0f), glm::vec3(0.092f, 0.092f, 0.092f), woodD, 0.35f, 36.0f), BODY_JOINT);
	regBody(addEllipsoid(lElbow, "左前臂", glm::vec3(0.0f, -0.080f, 0.0f), glm::vec3(0.084f, 0.16f, 0.088f), woodL, 0.30f, 36.0f), BODY_MAIN);
	regBody(addEllipsoid(lElbow, "左手", glm::vec3(0.0f, -0.170f, 0.0f), glm::vec3(0.090f, 0.105f, 0.090f), wood, 0.30f, 32.0f), BODY_MID);
	rig.lShoulder = lArm;		// 存下来：走路摆臂 / 挥拍配平 / 站姿呼吸都要动这只手
	rig.lElbow = lElbow;

	// ---- 持拍臂：肩 → 肘 → 腕 → 球拍（关节位置一个都没动，挥拍 / IK 照旧）----
	SceneNode* shoulder = addNode("右肩", rig.root, glm::vec3(0.215f, 0.76f, 0.0f),
		glm::vec3(SHOULDER_BASE, 0.0f, 0.0f), glm::vec3(1.0f));
	regBody(addEllipsoid(shoulder, "右肩关节", glm::vec3(0.0f), glm::vec3(0.124f, 0.124f, 0.124f), woodD, 0.35f, 36.0f), BODY_JOINT);
	regBody(addEllipsoid(shoulder, "右上臂", glm::vec3(0.0f, -0.082f, 0.0f), glm::vec3(0.098f, 0.165f, 0.102f), woodL, 0.30f, 36.0f), BODY_MAIN);

	SceneNode* elbow = addNode("右肘", shoulder, glm::vec3(0.0f, -0.14f, 0.0f),
		glm::vec3(ELBOW_BASE, 0.0f, 0.0f), glm::vec3(1.0f));
	regBody(addEllipsoid(elbow, "右肘关节", glm::vec3(0.0f), glm::vec3(0.092f, 0.092f, 0.092f), woodD, 0.35f, 36.0f), BODY_JOINT);
	regBody(addEllipsoid(elbow, "右前臂", glm::vec3(0.0f, -0.072f, 0.0f), glm::vec3(0.084f, 0.15f, 0.088f), woodL, 0.30f, 36.0f), BODY_MAIN);

	SceneNode* wrist = addNode("右手腕", elbow, glm::vec3(0.0f, -0.13f, 0.0f),
		glm::vec3(WRIST_BASE, 0.0f, 0.0f), glm::vec3(1.0f));
	regBody(addEllipsoid(wrist, "右腕关节", glm::vec3(0.0f), glm::vec3(0.082f, 0.082f, 0.082f), woodD, 0.35f, 36.0f), BODY_JOINT);
	regBody(addEllipsoid(wrist, "右手", glm::vec3(0.0f, -0.012f, 0.0f), glm::vec3(0.090f, 0.100f, 0.092f), wood, 0.30f, 32.0f), BODY_MID);

	// 球拍：拍柄插在手里，拍面是压扁的椭球（圆拍面），圆心在球拍节点 (0,-0.07,0)
	// —— 这个圆心是 paddleFaceWorldPos 的取值点，位置 / 大小都保持原样
	SceneNode* paddle = addNode("球拍", wrist, glm::vec3(0.0f, -0.03f, -0.02f),
		glm::vec3(0.0f), glm::vec3(1.0f));
	addEllipsoid(paddle, "拍柄", glm::vec3(0.0f, 0.055f, 0.0f), glm::vec3(0.048f, 0.115f, 0.04f), woodHandle, 0.25f, 28.0f);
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
// 挥拍姿势关键帧：每个球种三组角度（准备/引拍 → 击球瞬间 → 随挥）
// 字段顺序：{ 肩抬头角, 肩侧摆角, 肘, 腕 }
//   0 放高球：屈肘把拍收在身前低位，击球时肘仍弯着、手腕往上一抖把球挑起来，随挥顺势抬臂
//   1 扣杀　：高引拍（拍在脑后、肘弯着蓄力）→ 击球时屈肘下压 + 手腕猛甩，随挥收到身前
//   2 普通球：右前方屈肘引拍 → 转肩送肘、肘保持弯曲，靠前臂和手腕把球抽出去，随挥抹到左前
// 说明：1) 三组动作的「击球瞬间」拍面高度差和原来对齐（~0.98 / ~1.28 / ~1.02 米），
//          判定盒是按拍面实时算的，所以框的大小和高度手感不变；
//       2) 肘角全程保持 58°~105° 的弯曲，不再有「直着胳膊硬抡」的木棍感
// ---------------------------------------------------------------------------
const ArmPose SWING_KEYS[3][3] = {
	{ { 55.0f,  10.0f, 105.0f,  10.0f }, { 48.0f,   6.0f, 88.0f,  32.0f }, { 95.0f,  10.0f, 72.0f,   8.0f } },
	{ { 188.0f,  8.0f,  92.0f, -18.0f }, { 130.0f,  6.0f, 66.0f, -38.0f }, { 62.0f,  12.0f, 58.0f, -22.0f } },
	{ { 24.0f,  30.0f,  88.0f,   4.0f }, { 64.0f,  18.0f, 66.0f, -14.0f }, { 110.0f, 32.0f, 58.0f,  -4.0f } }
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

	if (t < SWING_IMPACT_T) {			// 引拍 → 击球点：越来越快，击球那一下有个「甩」的加速感
		u = t / SWING_IMPACT_T;
		u = u * u * (2.0f - u);			// 平滑加速（起步缓、到击球点速度最快）
		from = &a; to = &b;
	}
	else if (t < SWING_FOLLOW_T) {		// 击球后甩到最大幅度：先猛后缓（爆发式随挥）
		u = (t - SWING_IMPACT_T) / (SWING_FOLLOW_T - SWING_IMPACT_T);
		float k = 1.0f - u;
		u = 1.0f - k * k;				// 二次方缓出
		from = &b; to = &c;
	}
	else {								// 随挥 → 回到准备姿势：平滑收住
		u = (t - SWING_FOLLOW_T) / (1.0f - SWING_FOLLOW_T);
		u = u * u * (3.0f - 2.0f * u);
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
			// 站定：轻微呼吸起伏
			float br = sinf(rig.idlePhase * 2.4f);
			tDrop += 0.006f * (0.5f + 0.5f * br);
			tFwd += 1.2f * (0.5f + 0.5f * br);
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
		else if (swingType == 2) {				// 扣杀：引拍挺身，击球往前压并把重心砸下去；
			// 左手只抬到胸前偏左、肘仍然弯着（像排球/网球扣杀时另一只手找球保持平衡），不举过头
			float rise = (t < SWING_IMPACT_T)
				? sinf(t / SWING_IMPACT_T * 3.14159265f) : 0.0f;
			tDrop += -0.05f * rise + 0.06f * drive;
			tFwd += 18.0f * drive;
			tShX += 26.0f * drive;
			tShZ += -6.0f * drive;
			tElX += -22.0f * drive;
		}
		else {									// 正常击球：往前送肩；左手收在身前顺势一带
			tDrop += 0.035f * drive;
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