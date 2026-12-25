// ===========================================================================
// game/Appearance.cpp —— 头像 / 球色 / 拖尾色
//
// 这个模块只做三件事：
//   1) 存两份外观（本机 / 对面），菜单和联机都往这里写；
//   2) 把颜色刷到「球 + 18 颗拖影」的节点上；
//   3) 把头像贴到两个小人的脸上（球面贴片，见 Meshes::newFaceCap）。
// 它不碰任何物理与判定，删掉它游戏照样能跑（只是外观回默认值）。
// ===========================================================================
#include "Appearance.h"
#include "Ball.h"
#include "Match.h"
#include "HallWalk.h"
#include "../core/Globals.h"
#include "../world/Person.h"
#include "../net/NetGame.h"

#include <cstdio>

Look lookLocal;
Look lookRemote;

const int LOOK_SWATCH_COUNT = 6;

// 身体颜色：蓝 / 红 / 绿 / 黄 / 紫 / 青（对应球衣、短裤、球袜袜口和鞋后跟）
const glm::vec3 BODY_SWATCH[6] = {
	glm::vec3(0.15f, 0.42f, 0.82f),
	glm::vec3(0.86f, 0.24f, 0.22f),
	glm::vec3(0.22f, 0.64f, 0.38f),
	glm::vec3(0.92f, 0.72f, 0.20f),
	glm::vec3(0.58f, 0.36f, 0.82f),
	glm::vec3(0.10f, 0.62f, 0.70f)
};

// 球色：白 / 橙 / 青 / 粉 / 绿 / 紫
const glm::vec3 BALL_SWATCH[6] = {
	glm::vec3(0.98f, 0.96f, 0.90f),
	glm::vec3(1.00f, 0.58f, 0.20f),
	glm::vec3(0.30f, 0.90f, 1.00f),
	glm::vec3(1.00f, 0.45f, 0.66f),
	glm::vec3(0.50f, 0.95f, 0.55f),
	glm::vec3(0.72f, 0.55f, 1.00f)
};

// 拖尾：青 / 橙 / 粉 / 绿 / 金 / 蓝紫
const glm::vec3 TRAIL_SWATCH[6] = {
	glm::vec3(0.25f, 0.95f, 1.00f),
	glm::vec3(1.00f, 0.55f, 0.15f),
	glm::vec3(1.00f, 0.35f, 0.75f),
	glm::vec3(0.35f, 1.00f, 0.50f),
	glm::vec3(1.00f, 0.82f, 0.25f),
	glm::vec3(0.55f, 0.55f, 1.00f)
};

const int AVATAR_COUNT = 8;

const char* avatarPath(int idx)
{
	static char buf[64];
	int i = idx % AVATAR_COUNT;
	if (i < 0) i += AVATAR_COUNT;
	std::sprintf(buf, "assets/avatars/av%d.png", i);
	return buf;
}

void lookInit()
{
	lookLocal.avatar = 0;
	lookLocal.body = BODY_SWATCH[0];
	lookLocal.ball = BALL_SWATCH[0];
	lookLocal.trail = TRAIL_SWATCH[0];

	// 对面的默认外观：笑得更夸张的那个，颜色跟本机错开，联机时一眼能分出来
	lookRemote.avatar = 1;
	lookRemote.body = BODY_SWATCH[1];
	lookRemote.ball = BALL_SWATCH[1];
	lookRemote.trail = TRAIL_SWATCH[1];
}

void lookApplyScene()
{
	lookApplyBall(0);
}

// 某一号位的人用的是哪一套外观：本机位 = lookLocal，另一侧 = lookRemote
static const Look& lookOfSide(int side)
{
	return (side == lookLocalSide()) ? lookLocal : lookRemote;
}

void lookApplyBall(int ownerSide)
{
	const Look& lk = lookOfSide(ownerSide);
	if (ballNode != NULL) {
		ballNode->baseColor = lk.ball;
	}
	for (int i = 0; i < BALL_TRAIL_COUNT; ++i) {
		if (ballTrailNodes[i] != NULL) {
			ballTrailNodes[i]->baseColor = lk.trail;
		}
	}
}

int lookLocalSide()
{
	return matchIsNetMode() ? netLocalSide() : 0;
}

void lookApplyFaces()
{
	int ls = lookLocalSide();
	PersonRig& own = (ls == 0) ? playerRig : aiRig;
	PersonRig& oth = (ls == 0) ? aiRig : playerRig;

	setFaceAvatar(own, lookLocal.avatar);
	if (matchIsNetMode()) {
		setFaceAvatar(oth, lookRemote.avatar);		// 联机：对面真人上传的头像
	}
	else {
		setFaceAiLevel(oth, aiLevel);				// 单机：AI 难度对应的文字头像
	}
	hallWalkApplyLook();							// 球馆里操控的角色头像也立刻跟着换
}

void lookApplyBodies()
{
	int ls = lookLocalSide();
	PersonRig& own = (ls == 0) ? playerRig : aiRig;
	PersonRig& oth = (ls == 0) ? aiRig : playerRig;

	setBodyColor(own, lookLocal.body);
	// 单机对面是 AI：固定红色球衣；联机对面是真人：用对面的身体颜色
	setBodyColor(oth, matchIsNetMode() ? lookRemote.body : BODY_SWATCH[1]);

	hallWalkApplyLook();		// 球馆里操控的角色也跟着换色（没进过馆时什么都不做）
}

// ---------------------------------------------------------------------------
// 8 字节打包：avatar / ballRGB / trailRGB / 保留
// 颜色按 0~255 取整，误差 1/255，肉眼看不出
// ---------------------------------------------------------------------------
static uint8_t toByte(float v)
{
	if (v < 0.0f) v = 0.0f;
	if (v > 1.0f) v = 1.0f;
	return (uint8_t)(v * 255.0f + 0.5f);
}

void lookPack(const Look& lk, uint8_t out[8])
{
	out[0] = (uint8_t)(((lk.avatar % AVATAR_COUNT) + AVATAR_COUNT) % AVATAR_COUNT);
	out[1] = toByte(lk.ball.r);
	out[2] = toByte(lk.ball.g);
	out[3] = toByte(lk.ball.b);
	out[4] = toByte(lk.trail.r);
	out[5] = toByte(lk.trail.g);
	out[6] = toByte(lk.trail.b);
	out[7] = 0;
}

void lookUnpack(const uint8_t in[8], Look& lk)
{
	int a = in[0];
	if (a >= AVATAR_COUNT) a = 0;
	lk.avatar = a;
	lk.ball = glm::vec3(in[1] / 255.0f, in[2] / 255.0f, in[3] / 255.0f);
	lk.trail = glm::vec3(in[4] / 255.0f, in[5] / 255.0f, in[6] / 255.0f);
}