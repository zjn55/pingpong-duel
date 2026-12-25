// ===========================================================================
// ui/TutorialDraw.cpp —— 新手教程·引导绘制层（屏幕上方提示带 + 底部按键进度）
//   对外见 Tutorial.h：tutorialDraw()（在 drawHud() 之后调用）
//   只是把 Tutorial.cpp 维护的进度状态画出来，不改玩法
// ===========================================================================
#include "Angel.h"
#include "Tutorial.h"
#include "TutorialInternal.h"
#include "Hud.h"
#include "../core/Globals.h"
#include "../game/Match.h"
#include "../game/Ball.h"

// ---------------------------------------------------------------------------
// 绘制（教程进行中）
// ---------------------------------------------------------------------------
// 画一排按键字母块：done[i] == true 的亮青色，没按的暗灰
static void drawKeyRow(float cx, float cy, const char* const* texs, const bool* done,
	int n, float h, float gap)
{
	float total = 0.0f;
	for (int i = 0; i < n; i++) total += hudWidth(texs[i], h);
	total += gap * (float)(n - 1);

	float x = cx - total * 0.5f;
	for (int i = 0; i < n; i++) {
		float w = hudWidth(texs[i], h);

		// 每颗键先垫一块深色小方底 + 边框，黑底字贴图压在深色底上才看得清
		float pad = 7.0f;
		hudSetAdditive(false);
		hudDrawRect(x - pad, cy - pad, w + pad * 2.0f, h + pad * 2.0f, 0.04f, 0.06f, 0.09f, 0.88f);
		float cr = done[i] ? 0.35f : 0.42f;
		float cg = done[i] ? 0.92f : 0.50f;
		float cb = done[i] ? 0.70f : 0.58f;
		hudDrawRect(x - pad, cy - pad, w + pad * 2.0f, 2.0f, cr, cg, cb, 0.95f);
		hudDrawRect(x - pad, cy + h + pad - 2.0f, w + pad * 2.0f, 2.0f, cr, cg, cb, 0.95f);
		hudDrawRect(x - pad, cy - pad, 2.0f, h + pad * 2.0f, cr, cg, cb, 0.95f);
		hudDrawRect(x + w + pad - 2.0f, cy - pad, 2.0f, h + pad * 2.0f, cr, cg, cb, 0.95f);
		hudSetAdditive(true);

		if (done[i]) {
			drawHudImageColored(texs[i], x, cy, h, 0.50f, 1.00f, 0.70f);
		}
		else {
			drawHudImageColored(texs[i], x, cy, h, 0.92f, 0.94f, 1.00f);
		}
		x += w + gap;
	}
}

void tutorialDraw()
{
	if (!tutorialActive()) return;

	float hs = (float)HEIGHT / 640.0f;		// 跟 HUD 同一套缩放基准
	float cx = (float)WIDTH * 0.5f;

	hudBegin2D();
	hudSetAdditive(false);

	// 只做一条贴着屏幕上沿的横带（比分条下面），不压球台、不挡球飞行的路线
	float bandW = (float)WIDTH * 0.74f;
	float bandH = 58.0f * hs;
	float bandX = cx - bandW * 0.5f;
	float bandY = 62.0f * hs;
	hudDrawRect(bandX, bandY, bandW, bandH, 0.02f, 0.05f, 0.08f, 0.86f);
	hudDrawRect(bandX, bandY, bandW, 3.0f * hs, 0.35f, 0.88f, 1.0f, 0.90f);		// 顶部一条青色细边
	hudDrawRect(bandX, bandY + bandH - 3.0f * hs, bandW, 3.0f * hs, 0.35f, 0.88f, 1.0f, 0.90f);

	hudSetAdditive(true);

	// 当前这一步要做什么
	const char* tex = (gTutStep >= 0 && gTutStep <= TS_DONE) ? STEP_TEX[gTutStep] : "m_tut_s1";
	drawHudTextSolid(tex, cx, bandY + bandH * 0.5f, 27.0f * hs, 1.0f, 1.0f, 1.0f);

	// 「做得好！」短暂提示
	if (gTutOkT > 0.0f) {
		drawHudTextSolid("m_tut_ok", cx, bandY + bandH + 26.0f * hs, 30.0f * hs, 0.45f, 1.0f, 0.65f);
	}

	// 第 6 步实战：不再停球，也就没有「走过去再打」的提示了
	// （前四步练完，这一局就让玩家按真实节奏自己熟悉）

	// ---- 进度：当前这一步还差什么 ----
	float progY = (float)HEIGHT - 76.0f * hs;		// 放到屏幕下方，别压住对面的小人
	if (gTutOkT <= 0.0f) {
		if (gTutStep == TS_MOVE) {
			static const char* const k[4] = { "m_key_w", "m_key_a", "m_key_s", "m_key_d" };
			drawKeyRow(cx, progY, k, gTutKeyDone, 4, 26.0f * hs, 12.0f * hs);
		}
		else if (gTutStep == TS_SERVE) {
			// 三个落点对应 J（左）/ K（中）/ L（右），发过哪块哪块键帽亮起来
			static const char* const k[3] = { "m_key_j", "m_key_k", "m_key_l" };
			drawKeyRow(cx, progY, k, gTutServeDone, 3, 26.0f * hs, 12.0f * hs);
		}
		else if (gTutStep == TS_HIT) {
			// J（左）/ K（中）/ L（右）各打一次，和 gTutHitDone 的下标一一对应
			static const char* const k[3] = { "m_key_j", "m_key_k", "m_key_l" };
			drawKeyRow(cx, progY, k, gTutHitDone, 3, 26.0f * hs, 12.0f * hs);

			// 球停住了：先让玩家自己走过去；
			// 站到球跟前（任意一种击球框罩住球）才提示「按 J / K / L 打回去」
			if (gTutFrozen) {
				bool near = ballInReach(0, gTutHoldPos, 0, 1.0f)
					|| ballInReach(0, gTutHoldPos, 1, 1.0f)
					|| ballInReach(0, gTutHoldPos, 2, 1.0f);
				// 提示放到顶部横带正下方：以前压在屏幕中下部，正好被人物后脑勺挡住
				drawHudTextSolid(near ? "m_tut_hit_go" : "m_tut_walk_hit", cx,
					bandY + bandH + 26.0f * hs, 26.0f * hs, 0.55f, 1.0f, 0.70f);
			}
		}
	}

	// 两个出口放在屏幕最下面两个角，别和中间的球台抢位置
	{
		float ew = hudWidth("m_tut_esc", 21.0f * hs);
		hudSetAdditive(false);
		hudDrawRect(16.0f * hs, (float)HEIGHT - 44.0f * hs, ew + 26.0f * hs, 36.0f * hs,
			0.04f, 0.06f, 0.09f, 0.78f);
		hudSetAdditive(true);
		drawHudTextSolid("m_tut_esc", 16.0f * hs + (ew + 24.0f * hs) * 0.5f,
			(float)HEIGHT - 26.0f * hs, 21.0f * hs, 0.96f, 0.98f, 1.0f);
	}
	if (gTutStep == TS_HIT_KEYS) {
		float ew = hudWidth("m_tut_enter", 21.0f * hs);
		float bx = (float)WIDTH - 16.0f * hs - (ew + 24.0f * hs);
		hudSetAdditive(false);
		hudDrawRect(bx, (float)HEIGHT - 44.0f * hs, ew + 26.0f * hs, 36.0f * hs,
			0.04f, 0.06f, 0.09f, 0.78f);
		hudSetAdditive(true);
		drawHudTextSolid("m_tut_enter", bx + (ew + 24.0f * hs) * 0.5f,
			(float)HEIGHT - 26.0f * hs, 21.0f * hs, 0.96f, 0.98f, 1.0f);
	}

	hudEnd2D();
}
