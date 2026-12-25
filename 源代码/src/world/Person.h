#pragma once
// ===========================================================================
// world/Person.h —— 橙白机甲角色（骨架 + 姿势 + 走位）
//
// 层级（最深 7 层）：
//   场景 → 小人 → 身体（转腰/倾斜） → 肩 → 肘 → 腕 → 球拍
//   场景 → 小人 → 身体 → 髋 → 膝 → 踝 → 脚
//
// 外观：第 7 个展示角色「机器人·白橙」的分件 OBJ+MTL 模型（assets/models/mech_orange），
//       挥拍 / 走路 / 站姿沿用模型展示里 MascotPose 的 4 关键姿态与日常摆臂动作。
//
// 对外接口：
//   buildPerson()     在指定位置造一个机甲小人，返回可操控的骨架句柄
//   poseArm()         摆持拍臂（肩三轴 / 肘 / 腕）与直拍握法
//   poseStrokeArm()   按完整 ArmPose 摆持拍臂 + 拍面世界朝向
//   poseLegs()        摆腿（前后步 / 侧移碎步）
//   updateWalk()      按这一帧的实际位移推进步态
//   animateSwing()    四关键姿态挥拍动画（预备 → 引拍 → 击球 → 随挥）
//   paddleWorldPos()  球拍节点原点世界坐标（判定盒参考）
// ===========================================================================

#include "Angel.h"
#include <glm/glm.hpp>
#include "../core/SceneGraph.h"				// core 目录已在 CMake 的 include 路径里
#include <string>
#include <vector>

// 角色身上会跟着「球衣主色」变色的部件（球衣 / 短裤 / 袜口 / 鞋后跟等）：
//   node  —— 部件网格节点
//   shade —— 相对球衣主色的明暗系数（1 = 球衣主色，<1 = 短裤、配饰等压暗）
struct PersonBodyPart {
	SceneNode* node;
	float      shade;
};

// 一个可动的骨架：所有关节指针 + 步态状态
struct PersonRig {
	SceneNode* root;		// 小人根节点（脚底为原点；外部只改它的位置与朝向 yaw）
	SceneNode* body;		// 身体转轴（转腰 bodyYaw / 前倾 / 侧倾都作用在这里，不抢 root 的朝向）
	SceneNode* thighL;		// 左大腿（绕 X 前后摆 / 绕 Z 侧摆）
	SceneNode* shinL;		// 左小腿（膝盖）
	SceneNode* footL;		// 左脚
	SceneNode* thighR;		// 右大腿
	SceneNode* shinR;		// 右小腿（膝盖）
	SceneNode* footR;		// 右脚
	SceneNode* shoulder;	// 持拍侧上臂（肩关节）
	SceneNode* elbow;		// 前臂（肘关节）
	SceneNode* wrist;		// 手腕关节
	SceneNode* paddle;		// 球拍（握把）
	SceneNode* torso;		// 躯干（胸前徽章用）
	SceneNode* head;		// 头（抬头看前方 / 转腰反向补偿）
	SceneNode* face;		// 头像贴片（机甲胸前徽章，贴图 = 玩家选的头像）
	SceneNode* lShoulder;	// 左肩（不持拍那只手）
	SceneNode* lElbow;		// 左肘
	SceneNode* lWrist;		// 左腕
	// ---- 走位 / 发力时的身体律动（角度：度；位移：米；都是平滑后的当前值）----
	float walkPhase;		// 走路相位（按走过的距离累加）
	float walkAmount;		// 走的幅度 0~1（平滑过）
	float walkLateral;		// 侧移比例 -1~+1（螃蟹步）
	float walkFwd;			// 前后比例 -1~+1（+ 往前，- 倒退）
	float bodyLeanFwd;		// 身体前倾（正 = 往前压）
	float bodyLeanSide;		// 身体侧倾（正 = 往自己的右边压）
	float bodyDrop;			// 重心下沉（正 = 往下沉，单位米）
	float bodyYawDeg;		// 转腰角（度，相对朝向；挥拍关键帧驱动）
	float idlePhase;		// 站定时的呼吸计时（秒）
	float lShX, lShY, lShZ, lElX, lWrX;	// 左臂当前角度（肩三轴 / 肘 / 腕）
	float paddleBaseScale;	// 拍子节点初始缩放（道具放大/缩小时乘在它上面）
	float paddleFaceLocalY;	// 拍面中心在球拍节点局部 Y 方向上的位置（米）
	std::vector<PersonBodyPart> bodyParts;	// 会被 setBodyColor 改色的部件（机甲保留原配色，列表为空）

	PersonRig() : root(NULL), body(NULL), thighL(NULL), shinL(NULL), footL(NULL),
		thighR(NULL), shinR(NULL), footR(NULL),
		shoulder(NULL), elbow(NULL), wrist(NULL), paddle(NULL), torso(NULL), head(NULL), face(NULL),
		lShoulder(NULL), lElbow(NULL), lWrist(NULL),
		walkPhase(0.0f), walkAmount(0.0f), walkLateral(0.0f), walkFwd(0.0f),
		bodyLeanFwd(0.0f), bodyLeanSide(0.0f), bodyDrop(0.0f), bodyYawDeg(0.0f), idlePhase(0.0f),
		lShX(10.0f), lShY(6.0f), lShZ(-15.0f), lElX(32.0f), lWrX(-6.0f),
		paddleBaseScale(1.0f), paddleFaceLocalY(-0.07f) {}
};

// ---------------------------------------------------------------------------
// 身体律动：走位时的前倾 / 侧倾 / 每步一沉 + 左臂反向摆动；
// 挥拍时按 4 关键姿态直接写全身；站定时轻微呼吸起伏
// 参数：
//   rig       —— PersonRig&，要摆的小人（会改 body 转轴的旋转与左臂节点）
//   swingType —— int，-1 = 这一帧没在挥拍；否则 0 放高球 / 1 扣杀 / 2 普通击球
//   swingT    —— float，挥拍进度 0~1（只在 swingType >= 0 时看）
//   dt        —— float，这一帧的时间（秒），用来做状态平滑，避免姿势瞬跳
//   playMode  —— bool，true = 对局中（乒乓球准备姿势：屈膝压重心、左臂自然垂下）；
//                false = 日常走路（身体直立，左右手各自与同侧腿反相自然摆动）
// 返回值：float，这一帧根节点该加的竖直偏移（米，负数 = 重心下沉；调用方加在 root->position.y 上）
// ---------------------------------------------------------------------------
float poseBody(PersonRig& rig, int swingType, float swingT, float dt, bool playMode = true);

// 默认站姿（度）
extern const float PERSON_SCALE;
extern const float SHOULDER_BASE;
extern const float ELBOW_BASE;
extern const float WRIST_BASE;

PersonRig buildPerson(const std::string& name, SceneNode* parent, const glm::vec3& position,
	const glm::vec3& shirtColor, float faceYaw);

void poseArm(PersonRig& rig, float shoulderDeg, float elbowDeg, float wristDeg,
	float shoulderZ = 0.0f, float shoulderY = 0.0f);

void poseLegs(PersonRig& rig, float amount, float lateral = 0.0f);

void updateWalk(PersonRig& rig, float dx, float dz, float maxPerFrame, float dt);

// ---------------------------------------------------------------------------
// 一个关键帧的完整手臂姿势（肩三轴 / 肘 / 腕 / 拍面世界朝向 / 转腰）
// 字段顺序与模型展示厅 MascotPose 的四关键姿态保持一致。
// ---------------------------------------------------------------------------
struct ArmPose {
	float shoulder, shoulderY, shoulderZ, elbow, wrist;
	float paddlePitch, paddleYaw, paddleRoll, bodyYaw;
	ArmPose()
		: shoulder(0.0f), shoulderY(0.0f), shoulderZ(0.0f), elbow(0.0f), wrist(0.0f),
		  paddlePitch(0.0f), paddleYaw(0.0f), paddleRoll(0.0f), bodyYaw(0.0f) {}
	ArmPose(float sh, float shZ, float el, float wr)
		: shoulder(sh), shoulderY(0.0f), shoulderZ(shZ), elbow(el), wrist(wr),
		  paddlePitch(0.0f), paddleYaw(0.0f), paddleRoll(0.0f), bodyYaw(0.0f) {}
};
// 调试预览用：每种球取「预备 / 引拍 / 击球」三个手臂关键姿态
extern const ArmPose SWING_KEYS[3][3];

extern const float SWING_TIME;			// 一次挥拍的总时长（秒，展示厅节奏 0.78）
extern const float SWING_IMPACT_T;		// 击球瞬间在挥拍里的进度（0~1，0.47）
extern const float SWING_FOLLOW_T;		// 随挥最大幅度在挥拍里的进度（0~1，0.75）

void animateSwing(PersonRig& rig, float& timer, int type, float dt);
void poseStrokeArm(PersonRig& rig, const ArmPose& p);

// 挥拍进行到「击球瞬间」的进度（0~1，1 = 已经过了击球点）
float swingImpactT(float timer);

glm::vec3 paddleWorldPos(PersonRig& rig);

// ---------------------------------------------------------------------------
// 换脸：把第 idx 号头像贴到小人脸上（8 个表情，见 assets/avatars）
//   rig —— PersonRig&，要换脸的小人
//   idx —— int，头像编号（0~7，越界自动取模）
// 说明：贴图只在第一次用到时加载，之后走缓存，菜单里反复点左右不会漏纹理。
// ---------------------------------------------------------------------------
void setFaceAvatar(PersonRig& rig, int idx);

// ---------------------------------------------------------------------------
// AI 难度头像：把第 level 档难度的文字头像贴到小人脸上（assets/avatars/ai0..4.png）
//   rig   —— PersonRig&，要换脸的小人（单机里是 AI 小人）
//   level —— int，AI 难度 0..4（入门 / 简单 / 普通 / 困难 / 大师，越界自动钳到范围内）
// 说明：贴图第一次用到时加载并缓存，之后换难度只是换指针。
// ---------------------------------------------------------------------------
void setFaceAiLevel(PersonRig& rig, int level);

// ---------------------------------------------------------------------------
// 换球衣主色：球衣、短裤、袜口和鞋后跟按 bodyColor 重新上色，皮肤 / 头发 / 球袜保持原色
//   rig       —— PersonRig&，要换色的角色（buildPerson 时会登记好可换色部件）
//   bodyColor —— const glm::vec3&，球衣主色（RGB 0~1），默认蓝色
// 说明：只改衣服部件的 baseColor，不碰骨架节点位置 / 关节角，判定和动画完全不受影响。
// ---------------------------------------------------------------------------
void setBodyColor(PersonRig& rig, const glm::vec3& bodyColor);

// ---------------------------------------------------------------------------
// 坐姿：局间休息时把小人摆到椅子上坐着
//   rig —— PersonRig&，要摆的小人
//   t   —— float，0 = 完全站姿，1 = 完全坐姿（中间用于坐下/起身的过渡）
// 说明：只改腿（大腿前平、小腿垂下）和持拍臂（手搁在膝盖上），
//       根节点的高度由调用方按 t 往下压，正好让屁股落在椅面上。
// ---------------------------------------------------------------------------
void poseSit(PersonRig& rig, float t);

// ---------------------------------------------------------------------------
// 拍面（红色胶皮那块）中心的世界坐标
//   rig —— PersonRig&
// 和 paddleWorldPos 的区别：那个返回「球拍节点原点」（= 握把附近，判定盒用它），
// 这个返回真正击球的那块胶皮的中心，用来做「手要伸到哪」的 IK 目标。
// ---------------------------------------------------------------------------
glm::vec3 paddleFaceWorldPos(PersonRig& rig);

// ---------------------------------------------------------------------------
// 由挥拍类型 + 进度 t 算出关键帧角度（不含 IK 修正）
//   type —— int，0 放高球 / 1 扣杀 / 2 普通击球（即 swingType 的编号）
//   t    —— float，0~1 的挥拍进度
// 返回值：ArmPose，四个关节角（度）
// ---------------------------------------------------------------------------
ArmPose swingKeyframePose(int type, float t);

// ---------------------------------------------------------------------------
// 手臂 IK：调整 4 个关节角，让拍面中心尽量落在 target 上
//   rig    —— PersonRig&，要摆的小人骨架（函数内部会真的改关节角）
//   target —— const glm::vec3&，想让拍面中心到达的世界坐标
//   pose   —— ArmPose&，进来是初始解（一般给关键帧角度，保证风格不变），出去是解
//   iters  —— int，迭代次数（24~32 足够）
// 返回值：float，解完之后拍面中心到 target 的距离（米）
// 说明：数值解（有限差分的梯度下降），不要求解析式；关节角都被夹在人体合理范围内，
//       因为初值取关键帧姿势，解出来的动作仍然贴着这一拍原来的挥拍风格。
// ---------------------------------------------------------------------------
float solvePaddleIK(PersonRig& rig, const glm::vec3& target, ArmPose& pose, int iters);