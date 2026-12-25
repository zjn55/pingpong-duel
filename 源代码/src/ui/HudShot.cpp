// ===========================================================================
// ui/HudShot.cpp —— 比赛世界空间 3D 甜区圆环（球过来时收拢到拍面附近 + 击打命中光环）
//   对外见 Hud.h：shotDraw3D()（在场景 drawNode 之后、drawHud 之前叠加绘制）
// ===========================================================================
#include "HudInternal.h"
#include "Hud.h"
#include "../core/Renderer.h"
#include "../core/Globals.h"
#include "../core/SceneGraph.h"
#include "../game/Match.h"
#include "../game/Ball.h"
#include "../net/NetGame.h"
#include "../net/LanLobby.h"
#include "Tutorial.h"
#include "../game/Appearance.h"
#include "TriMesh.h"
#include <cmath>

// ---------------------------------------------------------------------------
// 世界空间甜区圆环：球过来时提前出现、逐渐收拢到拍面附近；
// 按下 J/K/L 的瞬间落在哪一圈，就对应哪一档力度（内圈甜区重档 / 中圈正常中档 / 外圈轻档）。
// 说明：节点不挂在 rootNode 下，由 display() 在主场景之后单独加色绘制，
//       避免被不透明通道提前画一遍。
// ---------------------------------------------------------------------------
SceneNode* shotRingOuter = NULL;
SceneNode* shotRingInner = NULL;
SceneNode* shotRingBurst = NULL;
static void ensureShotRingNodes()
{
	if (shotRingOuter != NULL) return;
	TriMesh* ringA = new TriMesh();
	ringA->generateRing(64, 0.86f, 1.00f);
	shotRingOuter = addMeshNode("甜区外圈", NULL, glm::vec3(0.0f), glm::vec3(-28.0f, 0.0f, 0.0f),
		glm::vec3(0.3f), ringA, "", glm::vec3(0.4f, 0.85f, 1.0f), 0.0f, 8.0f, 1);
	if (shotRingOuter != NULL) { shotRingOuter->castShadow = 0; shotRingOuter->visible = 0; }

	TriMesh* ringB = new TriMesh();
	ringB->generateRing(64, 0.84f, 1.00f);
	shotRingInner = addMeshNode("甜区内圈", NULL, glm::vec3(0.0f), glm::vec3(-28.0f, 0.0f, 0.0f),
		glm::vec3(0.24f), ringB, "", glm::vec3(1.0f, 0.92f, 0.55f), 0.0f, 8.0f, 1);
	if (shotRingInner != NULL) { shotRingInner->castShadow = 0; shotRingInner->visible = 0; }

	TriMesh* ringC = new TriMesh();
	ringC->generateRing(64, 0.82f, 1.00f);
	shotRingBurst = addMeshNode("甜区命中光环", NULL, glm::vec3(0.0f), glm::vec3(0.0f),
		glm::vec3(0.3f), ringC, "", glm::vec3(1.0f, 0.86f, 0.36f), 0.0f, 8.0f, 1);
	if (shotRingBurst != NULL) { shotRingBurst->castShadow = 0; shotRingBurst->visible = 0; }
}
void shotDraw3D()
{
	if (gameState != GS_PLAYING && gameState != GS_OVER) return;
	if (match.coinPhase > 0 || match.pickPhase > 0 || match.pointPause > 0.0f || match.over) return;
	if (tutorialActive()) return;
	int ls = netInMatch() ? netLocalPlaySide() : 0;
	if (ls < 0) return;

	ensureShotRingNodes();
	if (shotRingOuter == NULL || shotRingInner == NULL || shotRingBurst == NULL) return;

	shotRingOuter->visible = 0;
	shotRingInner->visible = 0;
	shotRingBurst->visible = 0;

	bool valid = false;
	float left = matchSweetTimeLeft(ls, valid);
	if (valid && left <= 0.39f && left >= -0.14f) {
		glm::vec3 center = reachBoxCenter(ls, 1);
		float u = left / 0.32f;
		if (u < 0.0f) u = 0.0f;
		if (u > 1.0f) u = 1.0f;
		float outerD = 0.26f + 0.28f * u;			// 外圈从 0.54 米缩到 0.26 米
		if (left < 0.0f) {
			float k = 1.0f + left * 1.4f;			// 过了最佳时机略微放大并淡出
			if (k < 0.45f) k = 0.45f;
			outerD *= k;
		}
		float r, g, b;
		if (left <= SHOT_SWEET_WINDOW) {
			r = 1.00f; g = 0.96f; b = 0.72f;		// 甜窗：亮白金
		}
		else if (left <= SHOT_NORMAL_WINDOW) {
			r = 1.00f; g = 0.82f; b = 0.28f;		// 正常窗：金黄
		}
		else {
			r = 0.35f; g = 0.82f; b = 1.00f;		// 还早：青蓝
		}
		float alpha = 0.92f;
		if (left < -0.04f) {
			r = 1.0f; g = 0.36f; b = 0.22f;			// 晚了：转红提示
			alpha = 0.55f;
		}
		else if (left > 0.32f) {
			alpha *= (0.39f - left) / 0.07f;		// 刚出现时淡入
		}
		if (alpha < 0.0f) alpha = 0.0f;

		float pitch = -28.0f;
		float yaw = (ls == 1) ? 180.0f : 0.0f;

		shotRingInner->visible = 1;
		shotRingInner->position = center;
		shotRingInner->rotation = glm::vec3(pitch, yaw, 0.0f);
		shotRingInner->scale = glm::vec3(0.25f, 0.25f, 0.25f);
		shotRingInner->baseColor = glm::vec3(1.0f, 0.92f, 0.55f);
		shotRingInner->alpha = alpha * 0.75f;

		shotRingOuter->visible = 1;
		shotRingOuter->position = center;
		shotRingOuter->rotation = glm::vec3(pitch, yaw, 0.0f);
		shotRingOuter->scale = glm::vec3(outerD, outerD, outerD);
		shotRingOuter->baseColor = glm::vec3(r, g, b);
		shotRingOuter->alpha = alpha;
	}

	// 甜区命中后的金色扩散光环
	PlayerState& me = (ls == 0) ? playerState : aiState;
	if (me.shotFeedbackT > 0.0f && me.lastShotQuality == 0) {
		float life = me.shotFeedbackT / 0.95f;
		if (life < 0.0f) life = 0.0f;
		if (life > 1.0f) life = 1.0f;
		float prog = 1.0f - life;
		float d = 0.28f + 0.75f * prog;
		shotRingBurst->visible = 1;
		shotRingBurst->position = me.lastShotPos;
		shotRingBurst->rotation = glm::vec3(-28.0f, (ls == 1) ? 180.0f : 0.0f, 0.0f);
		shotRingBurst->scale = glm::vec3(d, d, d);
		shotRingBurst->baseColor = glm::vec3(1.0f, 0.84f, 0.30f);
		shotRingBurst->alpha = 0.90f * life;
	}

	if (shotRingOuter->visible || shotRingInner->visible || shotRingBurst->visible) {
		glEnable(GL_BLEND);
		glBlendFunc(GL_SRC_ALPHA, GL_ONE);
		glDepthMask(GL_FALSE);
		glm::mat4 identity(1.0f);
		if (shotRingInner->visible) drawNode(shotRingInner, identity);
		if (shotRingOuter->visible) drawNode(shotRingOuter, identity);
		if (shotRingBurst->visible) drawNode(shotRingBurst, identity);
		glDepthMask(GL_TRUE);
		glDisable(GL_BLEND);
	}
}
