#pragma once
// ===========================================================================
// game/Ball.h —— 乒乓球：状态 + 物理 + 轨迹解算
//
// 设计要点：
//   1. 球的位置只由物理积分改变，任何模块都不许直接「挪」球（禁止瞬移）；
//      发球前球被"握在手里"时用 holdAt() 跟随手的位置，这属于持球，不是瞬移。
//   2. 反弹信息（在哪一侧台面弹过）记在 Ball 里，供规则判断「必须先过台再击球」。
//   3. 轨迹不写死速度方向，而是先用 solveShot() 由「起点 + 落点 + 弧顶高度」反解，
//      保证球一定落在指定的左/中/右区域，纵向弧线由动作决定。
// ===========================================================================

#include "Angel.h"
#include <glm/glm.hpp>
#include "../core/SceneGraph.h"		// SceneNode（球节点指针的类型）

// ---- 球的飞行状态 ----
struct Ball
{
	glm::vec3 pos = glm::vec3(0.0f);
	glm::vec3 vel = glm::vec3(0.0f);
	bool active = false;		// true = 正在飞；false = 握在手里 / 死球
	bool held = false;			// true = 被发球方握在手里（跟随手移动）
	int lastHitter = 0;			// 这一拍是谁打的（0 玩家 / 1 AI）
	bool bouncedOn[2] = { false, false };	// 这一拍之后球是否已经在某一侧台面弹过
	int lastBounceSide = -1;	// 最近一次落地的半场（-1 没弹过）
	float lifeTime = 0.0f;		// 飞了多久
};

extern Ball ball;
extern SceneNode* ballNode;		// 场景里的球节点（位置每帧同步）

extern const float BALL_RADIUS;
extern const float GRAVITY;

// ---- 动作 / 落点区域 ----
// 动作：0 = 放高球、1 = 正常击球、2 = 扣杀
// 区域：0 = 左、1 = 中、2 = 右（以「击球者面向对面」的左右为准）
extern const float ACTION_APEX[3];		// 每种动作的弧顶高度（相对台面，米）
extern const float ACTION_DEPTH[3][2];	// 每种动作的落点纵深范围（离网多远，米）

void ballInit(SceneNode* node);
void ballReset();										// 收起来（不显示）
void ballHoldAt(const glm::vec3& handPos);				// 发球前握在手里，跟随手
// 参数：tier —— int，击球档位（0 轻 / 1 中 / 2 重），决定播放哪一档击球音效
void ballLaunch(const glm::vec3& from, const glm::vec3& vel, int hitter, int tier = 1);	// 给速度起飞
void ballStep(float dt);								// 物理积分 + 台面/地面/球网碰撞

// ---- 轨迹解算 ----
// 由「起点 + 想落到的区域 + 动作 + 力度」算出初速度
//   side   —— 0 玩家（打向 -Z 半场）/ 1 AI（打向 +Z 半场）
//   action —— 0 高球 / 1 正常 / 2 扣杀
//   zone   —— 0 左 / 1 中 / 2 右
//   power  —— 力度系数（目前固定 1.0，越大落点越深、弧线略微压低）
glm::vec3 solveShot(const glm::vec3& from, int side, int action, int zone, float power);

// 时机质量版：quality 0 甜区 / 1 正常 / 2 勉强。
// 动作（高球 / 正常 / 扣杀）仍按原来的高度规则选，并保留各自的弧线与落点深浅；
// quality 越好 power 越大：高球更高，正常球与扣杀球更快更冲；勉强回球削弱力度，
// 且不会把低球突然放大成完整高球（弧顶最多略高于正常球）。
// aimErrX 是左右偏差（米，世界坐标），depthDelta 是纵深偏差（米，正 = 更深/更长，
// 负 = 更短）。power 是整体速度倍率（含道具加成与甜区微调）。
glm::vec3 solveShotTiered(const glm::vec3& from, int side, int action, int zone,
	float power, int tier, float aimErrX, float depthDelta, int quality = 1);

// 发球专用轨迹解算：先落在发球方自己半场，再越过球网落到对方半场
// 参数：
//   from  —— glm::vec3，出球点（发球瞬间球在手心的世界坐标）
//   side  —— int，发球方：0 玩家（向 -Z 发）/ 1 AI（向 +Z 发）
//   zone  —— int，对方半场落点区域：0 左 / 1 中 / 2 右（以发球方视角为准）
//   power —— float，力度倍率（发球档位与道具力量加成；略微加深第二落点）
// 返回值：glm::vec3，球的初速度（m/s）
// 说明：发球必须符合真实乒乓球规则——第一次弹跳落在发球方自己的台面，
//       弹起后过网，第二次弹跳落在对方台面；两跳都保证在台内并留出过网余量。
glm::vec3 solveServe(const glm::vec3& from, int side, int zone, float power);

// 落点（只算不飞，调试与自检用）
glm::vec3 shotTarget(int side, int action, int zone, float power);

// ---------------------------------------------------------------------------
// 预推：按当前速度往后推 t 秒，返回那时球心大概会在哪（不改变球本身）
//   t —— float，往后预测的时间（秒），例如挥拍到击球点还要多久
// 说明：只考虑重力与台面反弹（撞网/出界的情况本来就打不到，没必要精确）。
//       用来给「手臂 IK」算接触点：人提前朝那儿伸手，拍面才真的迎上球。
// ---------------------------------------------------------------------------
glm::vec3 predictBallPos(float t);