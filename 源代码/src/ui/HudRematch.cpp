// ===========================================================================
// ui/HudRematch.cpp —— HUD·联机结算重赛浮层（drawRematchOverlay）
//
// 按 kind 画「等待对方决定 / 对方想再来一局 / 对方拒绝 / 对方离开」等状态行，
// 以及等待进度条；只画界面，协商逻辑在 net/NetGame。
// ===========================================================================
#include "HudInternal.h"
#include "Hud.h"
#include "../core/Globals.h"
#include "../game/Match.h"
#include "../net/NetGame.h"
#include <string>
#include <cstdio>
#include <cmath>

// ---------------------------------------------------------------------------
// 联机赛末「再来一局」的商量浮层
//
// 为什么要有它：联机打完以后按 Enter 不会再自己重开（那样只会单边重开、两边错位），
// 而是发一个「要不要再来一局」的请求。于是玩家需要知道现在到底在等谁：
//   1 我在等对方点头（带一条 20 秒的等待条，免得以为是卡死了）
//   2 对面在问我，我得按 Y 或 N
//   3 对方拒绝
//   4 对方离开
//
// 参数：kind —— int，上面这四种 + 0（不画），由 net/NetGame.cpp 的 netRematchState() 给
//       t    —— float，这个状态已经持续了几秒（只给等待条用）
// ---------------------------------------------------------------------------
void drawRematchOverlay(int kind, float t)
{
	if (kind <= 0) return;
	if (gameState == GS_MENU) return;			// 菜单页是另一套界面，别叠上去

	hudBegin2D();
	if (hudVao == 0) { hudEnd2D(); return; }

	float hs = HEIGHT / 640.0f;					// 和比赛 HUD 同一套缩放
	if (hs < 0.85f) hs = 0.85f;
	float cx = WIDTH * 0.5f;

	// 要画的几行：贴图名 + 相对字高（乘 hs）+ 颜色
	struct Row { const char* tex; float h; float r, g, b; };
	Row row[3];
	int  n = 0;
	bool bar = false;

	switch (kind) {
	case 1:										// 我在等对方
		row[n++] = { "m_rm_title", 34.0f, 1.00f, 0.84f, 0.40f };
		row[n++] = { "m_rm_wait",  24.0f, 0.90f, 0.95f, 1.00f };
		row[n++] = { "m_rm_esc",   21.0f, 0.60f, 0.64f, 0.70f };
		bar = true;
		break;
	case 2:										// 对方在问我
		row[n++] = { "m_rm_title", 34.0f, 1.00f, 0.84f, 0.40f };
		row[n++] = { "m_rm_ask",   24.0f, 0.90f, 0.95f, 1.00f };
		row[n++] = { "m_rm_yesno", 28.0f, 0.40f, 1.00f, 0.60f };
		break;
	case 3:										// 被拒绝
		row[n++] = { "m_rm_no",    24.0f, 1.00f, 0.58f, 0.34f };
		break;
	default:									// 对方走了
		row[n++] = { "m_rm_gone",  28.0f, 1.00f, 0.52f, 0.30f };
		break;
	}

	// 量尺寸：卡片按最宽的一行撑开，绝不让字顶出边框
	float padX = 40.0f * hs, padY = 17.0f * hs, gap = 10.0f * hs;
	float barH = bar ? 7.0f * hs : 0.0f;
	float contentW = 0.0f, contentH = 0.0f;
	for (int i = 0; i < n; i++) {
		float w = hudWidth(row[i].tex, row[i].h * hs);
		if (w > contentW) contentW = w;
		contentH += row[i].h * hs;
	}
	contentH += gap * (n - 1) + (bar ? barH + gap : 0.0f);

	float cardW = contentW + padX * 2.0f;
	float cardH = contentH + padY * 2.0f;
	float minW = 300.0f * hs;
	if (cardW < minW) {
		cardW = minW;
		padX = (cardW - contentW) * 0.5f;		// 撑宽了就把文字重新居中
	}

	float x0 = cx - cardW * 0.5f;
	float y0 = HEIGHT * 0.60f;					// 放在球台下方：不挡两个人的头，也不压比分
	if (y0 + cardH > HEIGHT - 62.0f * hs) y0 = HEIGHT - 62.0f * hs - cardH;
	if (y0 < HEIGHT * 0.44f) y0 = HEIGHT * 0.44f;

	// 卡片底：几乎不透明的深色板 + 顶边一道琥珀线（普通 alpha 混合）
	hudSetAdditive(false);
	hudDrawRect(x0, y0, cardW, cardH, 0.03f, 0.03f, 0.035f, 0.76f);
	hudDrawRect(x0, y0, cardW, 2.0f * hs, 1.00f, 0.78f, 0.34f, 0.85f);

	// 文字：回到加色混合（黑底隐形，笔画发亮）
	hudSetAdditive(true);
	float y = y0 + padY;
	for (int i = 0; i < n; i++) {
		float h = row[i].h * hs;
		float w = hudWidth(row[i].tex, h);
		drawHudImageColored(row[i].tex, cx - w * 0.5f, y, h, row[i].r, row[i].g, row[i].b);
		y += h + gap;
	}

	if (bar) {
		// 等待条：20 秒走空（NetGame 那边 20 秒会自动取消请求）
		float u = 1.0f - t / 20.0f;
		if (u < 0.0f) u = 0.0f;
		if (u > 1.0f) u = 1.0f;
		float bw = cardW - padX * 2.0f;
		hudSetAdditive(false);
		hudDrawRect(x0 + padX, y, bw, barH, 0.12f, 0.13f, 0.15f, 0.90f);
		hudDrawRect(x0 + padX, y, bw * u, barH, 1.00f, 0.72f, 0.26f, 0.95f);
		hudSetAdditive(true);
	}

	hudEnd2D();
}
