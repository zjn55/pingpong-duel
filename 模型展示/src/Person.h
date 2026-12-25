#pragma once
// ===========================================================================
// world/Person.h —— 动物吉祥物角色：骨架 + 姿势 + 全身挥拍动画
//
// 层级（最深 6 层）：
//   场景 → 角色 → 肩 → 肘 → 腕 → 球拍
//   场景 → 角色 → 髋 → 膝 → 踝 → 脚
//   场景 → 角色 → 肩(左) → 肘(左) → 腕(左)
//   场景 → 角色 → 头
//
// 对外接口：
//   buildPerson()   在指定位置造一个动物角色，返回可操控的骨架句柄
//   poseArm()       摆持拍臂（肩抬头 / 肩侧摆 / 肘 / 腕）
//   poseLegs()      摆腿（前后步 / 侧移碎步）
//   updateWalk()    按这一帧的实际位移推进步态
//   animateSwing()  全身挥拍动画（转腰 → 引拍 → 击球 → 随挥 → 还原）
//   poseBody()      待机呼吸 / 走位律动 / 左手动作编排 / 腿部站姿与重心转移
//   paddleWorldPos()拍面的世界坐标
// ===========================================================================

#include "Angel.h"
#include <glm/glm.hpp>
#include "SceneGraph.h"
#include <string>
#include <vector>

// 角色身上会跟着「配饰主色」变色的部件（围巾 / 领结 / 头巾等）：
//   node  —— 部件网格节点
//   shade —— 相对主色的明暗系数（1 = 主色，<1 = 压暗）
struct PersonBodyPart {
	SceneNode* node;
	float      shade;
};

// 一个可动的骨架：所有关节指针 + 动作状态
struct PersonRig {
	SceneNode* root;		// 角色根节点（脚底为原点）
	SceneNode* thighL;		// 左大腿（绕 X 前后摆 / 绕 Z 侧摆）
	SceneNode* shinL;		// 左小腿（膝盖）
	SceneNode* footL;		// 左脚
	SceneNode* thighR;		// 右大腿
	SceneNode* shinR;		// 右小腿（膝盖）
	SceneNode* footR;		// 右脚
	SceneNode* shoulder;	// 持拍侧上臂（肩关节）
	SceneNode* elbow;		// 前臂（肘关节）
	SceneNode* wrist;		// 手腕关节
	SceneNode* paddle;		// 球拍
	SceneNode* torso;		// 躯干
	SceneNode* face;		// 脸（贴头像用；模型展示厅不用，留空）
	SceneNode* head;		// 头（挥拍时抬头盯球、抵消身体转动）
	SceneNode* lShoulder;	// 左肩（不持拍那只手）
	SceneNode* lElbow;		// 左肘
	SceneNode* lWrist;		// 左手腕（左手掌 / 手指单独可动）
	// ---- 走位 / 发力时的身体律动（角度：度；位移：米；都是当前值）----
	float walkPhase;		// 走路相位（按走过的距离累加）
	float walkAmount;		// 走的幅度 0~1（平滑过）
	float walkLateral;		// 侧移比例 -1~+1（螃蟹步）
	float walkFwd;			// 前后比例 -1~+1（+ 往前，- 倒退）
	float bodyLeanFwd;		// 身体前倾（正 = 往前压）
	float bodyLeanSide;		// 身体侧倾（正 = 往自己的右边压）
	float bodyDrop;			// 重心下沉（正 = 往下沉，单位米）
	float idlePhase;		// 待机计时（秒，呼吸 / 重心微摆用）
	float bodyYawDeg;		// 当前转体角（度，正 = 向左转腰；头部做反向补偿用）
	// ---- 左臂关节状态（肩抬头 / 肩水平转 / 肩侧摆 / 肘弯 / 腕）----
	float lShX, lShY, lShZ, lElX, lWrX;
	std::vector<PersonBodyPart> bodyParts;	// 会被 setBodyColor 改色的配饰部件

	PersonRig() : root(NULL), thighL(NULL), shinL(NULL), footL(NULL),
		thighR(NULL), shinR(NULL), footR(NULL),
		shoulder(NULL), elbow(NULL), wrist(NULL), paddle(NULL), torso(NULL), face(NULL), head(NULL),
		lShoulder(NULL), lElbow(NULL), lWrist(NULL),
		walkPhase(0.0f), walkAmount(0.0f), walkLateral(0.0f), walkFwd(0.0f),
		bodyLeanFwd(0.0f), bodyLeanSide(0.0f), bodyDrop(0.0f), idlePhase(0.0f), bodyYawDeg(-6.0f),
		lShX(34.0f), lShY(-8.0f), lShZ(-10.0f), lElX(64.0f), lWrX(-4.0f) {}
};

// 展示厅的模型种类
enum MascotSpecies {
	SPECIES_CAT = 0,		// 橘猫
	SPECIES_SHIBA,			// 柴犬
	SPECIES_PANDA,			// 熊猫
	SPECIES_RABBIT,			// 兔子
	SPECIES_PENGUIN,		// 企鹅
	SPECIES_FOX,			// 狐狸
	SPECIES_CORGI,			// 柯基
	SPECIES_HAMSTER,		// 仓鼠
	SPECIES_BEAR,			// 小熊
	SPECIES_COUNT
};
extern int gMascotSpecies;

extern const float PERSON_SCALE;
extern const float SHOULDER_BASE;
extern const float ELBOW_BASE;
extern const float WRIST_BASE;

PersonRig buildPerson(const std::string& name, SceneNode* parent, const glm::vec3& position,
	const glm::vec3& shirtColor, float faceYaw);

// ---------------------------------------------------------------------------
// 摆一个手臂姿势（肩抬头 / 肘 / 腕 / 肩侧摆 / 肩水平转，单位：度）
// ---------------------------------------------------------------------------
void poseArm(PersonRig& rig, float shoulderDeg, float elbowDeg, float wristDeg, float shoulderZ = 0.0f, float shoulderY = 0.0f);

// 摆腿走路姿势：amount 0~1，lateral -1~+1（正 = 往自己右边侧移）
void poseLegs(PersonRig& rig, float amount, float lateral = 0.0f);

// 按这一帧实际位移推进步态并摆腿
void updateWalk(PersonRig& rig, float dx, float dz, float maxPerFrame, float dt);

// ---------------------------------------------------------------------------
// 身体律动：走位时的前倾 / 侧倾 / 每步一沉；
// 挥拍时的全身发力（转腰送髋、重心在两脚间转移、屈膝沉重心、后脚脚跟抬起、抬头盯球）
// 与左手的完整动作轨迹（引拍前伸 → 击球回收 → 随挥后摆 → 还原）；
// 待机时有呼吸、重心左右微摆，左手和头也随之轻轻活动。
// 参数：
//   rig       —— PersonRig&，要摆的角色（改 root 的倾斜、头、左臂、双腿）
//   swingType —— int，-1 = 这一帧没在挥拍；否则 0 放高球 / 1 扣杀 / 2 普通攻球
//   swingT    —— float，挥拍进度 0~1（只在 swingType >= 0 时看）
//   dt        —— float，这一帧的时间（秒）
//   playMode  —— bool，true = 准备姿势（屈膝压重心、左臂端在身前）；false = 日常走路摆臂
// 返回值：float，这一帧根节点该加的竖直偏移（米，负数 = 重心下沉）
// ---------------------------------------------------------------------------
float poseBody(PersonRig& rig, int swingType, float swingT, float dt, bool playMode = true);

// ---------------------------------------------------------------------------
// 挥拍动作：0 = 放高球（下→上提拉）、1 = 扣杀（上→下压）、2 = 普通攻球（右后→左前）
// ---------------------------------------------------------------------------
// 持拍臂 + 球拍的世界朝向关键帧（角度均为度）：
//   shoulder / shoulderY / shoulderZ / elbow / wrist —— 肩抬头 / 肩水平转 / 肩侧摆 / 肘 / 腕
//   paddlePitch / paddleYaw / paddleRoll —— 拍面世界朝向：前倾压拍 / 左右瞄准 / 拍柄侧倾
//   bodyYaw —— 整个人的转体角度（负 = 向右转腰蓄力，正 = 向左转腰送拍）
struct ArmPose {
	float shoulder, shoulderY, shoulderZ, elbow, wrist;
	float paddlePitch, paddleYaw, paddleRoll, bodyYaw;
};

extern const float SWING_TIME;			// 一次挥拍的总时长（秒）
extern const float SWING_IMPACT_T;		// 击球瞬间在挥拍里的进度（0~1，0.40）
extern const float SWING_FOLLOW_T;		// 随挥最大幅度在挥拍里的进度（0~1，0.60）

void animateSwing(PersonRig& rig, float& timer, int type, float dt);

// 挥拍进行到「击球瞬间」的进度（0~1，1 = 已经过了击球点）
float swingImpactT(float timer);

glm::vec3 paddleWorldPos(PersonRig& rig);

// 拍面（胶皮中心）的世界坐标：球拍节点再往下偏 0.07
glm::vec3 paddleFaceWorldPos(PersonRig& rig);

// 由挥拍类型 + 进度 t 算出持拍臂关键帧角度
ArmPose swingKeyframePose(int type, float t);

// 手臂 IK：调 4 个关节角让拍面中心尽量落到 target 上，返回最终残差（米）
float solvePaddleIK(PersonRig& rig, const glm::vec3& target, ArmPose& pose, int iters);

// 换配饰颜色（围巾 / 领结 / 头巾等登记过的部件）
void setBodyColor(PersonRig& rig, const glm::vec3& bodyColor);

// 坐姿（局间休息）：t 0 = 站姿，1 = 坐姿
void poseSit(PersonRig& rig, float t);

// 兼容旧接口：展示厅里没有头像贴片，这两个函数留空实现
void setFaceAvatar(PersonRig& rig, int idx);
void setFaceAiLevel(PersonRig& rig, int level);