// ===========================================================================
// ui/HudItems.cpp —— HUD·道具赛 / 开局猜球浮层（只画不改玩法）
//   · coinLayout / drawCoinHud / coinHudHitCard           开局猜球卡片
//   · drawItemEffects                                     道具生效面板（剩余对打回合）
//   对外接口见 Hud.h（点击判定）与 HudInternal.h（drawHud 调用的绘制入口）
// ===========================================================================
#include "HudInternal.h"
#include "Hud.h"
#include "Tutorial.h"
#include "../core/Renderer.h"
#include "../core/Globals.h"
#include "../core/SceneGraph.h"
#include "../game/Match.h"
#include "../game/Ball.h"
#include "../net/NetGame.h"
#include "../net/LanLobby.h"
#include "../game/Appearance.h"
#include "TriMesh.h"
#include <map>
#include <string>
#include <cstdio>
#include <cmath>

// ---------------------------------------------------------------------------
// 开局猜球：统一布局（绘制与鼠标点击判定共用）
// 参数：cx/hs —— 屏幕中心与 HUD 缩放；其余为输出：面板 + 左右两张卡片位置尺寸
// ---------------------------------------------------------------------------
static void coinLayout(float& cx, float& hs, float& px, float& py, float& pw, float& ph,
	float& cw, float& ch, float& gap, float& sx, float& cardY)
{
	cx = WIDTH * 0.5f;
	hs = HEIGHT / 640.0f;
	if (hs < 0.85f) hs = 0.85f;
	pw = 720.0f * hs;
	ph = 380.0f * hs;
	px = cx - pw * 0.5f;
	py = 86.0f * hs;
	cw = 230.0f * hs;
	ch = 198.0f * hs;
	gap = 56.0f * hs;
	sx = cx - (2.0f * cw + gap) * 0.5f;
	cardY = py + 100.0f * hs;
}
// 开局猜球：鼠标点中左/右哪张卡（0 左 / 1 右；没点中 -1）
int coinHudHitCard(float mx, float my)
{
	float cx, hs, px, py, pw, ph, cw, ch, gap, sx, cardY;
	coinLayout(cx, hs, px, py, pw, ph, cw, ch, gap, sx, cardY);
	for (int i = 0; i < 2; i++) {
		float x = sx + (float)i * (cw + gap);
		if (mx >= x && mx <= x + cw && my >= cardY && my <= cardY + ch) return i;
	}
	return -1;
}
// ---------------------------------------------------------------------------
// 猜球定发球：开局那一下（左右两张可见卡片 + 藏球/猜球/揭晓结果）
// 参数：cx —— float，屏幕中心 x；hs —— float，HUD 缩放倍率
// 说明：藏球方选左/右卡，猜球方在两张卡里猜；猜完两边都亮出球在哪张卡下面。
// ---------------------------------------------------------------------------
void drawCoinHud(float cx, float hs)
{
	float lcx, lhs, px, py, pw, ph, cw, ch, gap, sx, cardY;
	coinLayout(lcx, lhs, px, py, pw, ph, cw, ch, gap, sx, cardY);

	hudSetAdditive(false);

	// 面板底 + 上下青色细边
	hudDrawRect(px, py, pw, ph, 0.02f, 0.04f, 0.07f, 0.93f);
	hudDrawRect(px, py, pw, 2.0f * hs, 0.42f, 0.80f, 0.94f, 0.85f);
	hudDrawRect(px, py + ph - 2.0f * hs, pw, 2.0f * hs, 0.42f, 0.80f, 0.94f, 0.85f);

	drawHudCenter("m_coin_title", lcx, py + 8.0f * hs, 34.0f * hs);

	int rawLocal = netInMatch() ? netLocalPlaySide() : 0;
	bool spectating = (rawLocal < 0);
	int localSide = spectating ? 0 : rawLocal;
	bool localIsHider = (!spectating && localSide == match.coinHider);
	bool localIsGuesser = (!spectating && localSide == match.coinGuesser);

	// 轮次说明 + 倒计时
	if (match.coinPhase == 1 || match.coinPhase == 2) {
		const char* tip = "m_coin_wait_hide";
		if (match.coinPhase == 1) tip = localIsHider ? "m_coin_tip_hide" : "m_coin_wait_hide";
		else tip = localIsGuesser ? "m_coin_tip" : "m_coin_wait_guess";
		drawHudCenter(tip, lcx, py + 50.0f * hs, 22.0f * hs);

		float bw = 360.0f * hs;
		float bx = lcx - bw * 0.5f;
		float by = py + 82.0f * hs;
		float k = match.coinClock / 6.0f;
		if (k < 0.0f) k = 0.0f;
		if (k > 1.0f) k = 1.0f;
		hudDrawRect(bx, by, bw, 8.0f * hs, 0.10f, 0.14f, 0.20f, 0.92f);
		hudDrawRect(bx, by, bw * k, 8.0f * hs, 0.45f, 0.85f, 0.95f, 0.95f);
		int sec = (int)ceilf(match.coinClock);
		if (sec < 0) sec = 0;
		drawHudNumberSolid(sec, bx + bw + 12.0f * hs, by - 9.0f * hs, 22.0f * hs,
			0.85f, 0.96f, 1.0f, 0.95f);
	}

	// 藏球方在选完后 / 猜完后才看到球；猜球方在猜之前看不到球在哪边
	bool canPick = (match.coinPhase == 1 && localIsHider) || (match.coinPhase == 2 && localIsGuesser);
	bool showBall = (match.coinSide >= 0) && (localIsHider || match.coinPhase == 3);

	static const char* SIDE_TEX[2] = { "m_coin_left", "m_coin_right" };
	static const char* KEY_TEX[2] = { "m_coin_key_j", "m_coin_key_l" };
	for (int i = 0; i < 2; i++) {
		float x = sx + (float)i * (cw + gap);
		float y = cardY;
		float bx = x + cw * 0.5f;
		bool selected = showBall && (match.coinSide == i);

		hudDrawRect(x, y, cw, ch, selected ? 0.08f : 0.04f, selected ? 0.12f : 0.07f,
			selected ? 0.12f : 0.11f, 0.96f);

		// 边框：揭晓球在那边 → 金色；轮到自己选 → 亮青色；其余暗灰
		float br = 0.28f, bg = 0.34f, bb = 0.42f, ba = 0.85f;
		if (selected) { br = 1.0f; bg = 0.82f; bb = 0.30f; ba = 0.98f; }
		else if (canPick) { br = 0.45f; bg = 0.88f; bb = 0.98f; ba = 0.95f; }
		hudDrawRect(x, y, 3.0f * hs, ch, br, bg, bb, ba);
		hudDrawRect(x + cw - 3.0f * hs, y, 3.0f * hs, ch, br, bg, bb, ba);
		hudDrawRect(x, y, cw, 3.0f * hs, br, bg, bb, ba);
		hudDrawRect(x, y + ch - 3.0f * hs, cw, 3.0f * hs, br, bg, bb, ba);

		drawHudCenter(SIDE_TEX[i], bx, y + 16.0f * hs, 38.0f * hs);

		if (selected) {
			// 球在这张卡下面：画一个金色球 + 文字标注
			hudDrawCircle(bx, y + 108.0f * hs, 30.0f * hs, 1.0f, 0.80f, 0.22f, 1.0f);
			hudDrawCircle(bx - 8.0f * hs, y + 100.0f * hs, 7.0f * hs, 1.0f, 0.96f, 0.78f, 0.90f);
			drawHudCenter("m_coin_ball_tag", bx, y + 150.0f * hs, 19.0f * hs);
		}
		else if (canPick) {
			// 还没揭晓：显示大问号 + 按键提示（也可直接点击卡片）
			drawHudCenter("m_coin_q", bx, y + 66.0f * hs, 44.0f * hs);
			drawHudCenter(KEY_TEX[i], bx, y + 138.0f * hs, 20.0f * hs);
		}
	}

	// 底部：操作提示 / 揭晓结果
	if (match.coinPhase == 1 || match.coinPhase == 2) {
		drawHudCenter("m_coin_pick_tip", lcx, py + 312.0f * hs, 18.0f * hs);
	}
	else {
		bool localWon = (match.coinServFirst == localSide);
		drawHudCenter(localWon ? "m_coin_win" : "m_coin_lose", lcx, py + 300.0f * hs, 30.0f * hs);
		if (match.coinSide == 0) drawHudCenter("m_coin_side_l", lcx, py + 342.0f * hs, 22.0f * hs);
		else if (match.coinSide == 1) drawHudCenter("m_coin_side_r", lcx, py + 342.0f * hs, 22.0f * hs);
	}

	hudSetAdditive(true);
}
// ---------------------------------------------------------------------------
// 道具赛：双方当前挂着的效果 + 还剩几个对打回合
// 参数：hs —— float，HUD 缩放倍率
// 说明：放右下角、从下往上堆，一条一个效果。深色底板 + 实心白字，
//       压在球台、木椅、后面的墙上都能看清；「对面」的那几条也画出来，
//       不然自己被缩小了还以为是拍子坏了。
// ---------------------------------------------------------------------------
// 效果面板里的「效果名」贴图：按效果种类返回 assets/ui 下的贴图名
// 参数：kind —— int，0 球拍变大 / 1 球拍被缩小 / 2 力量 +30% / 3 力量被削弱
// 返回值：const char*，贴图名（不含 .png）
static const char* itemEffectLabel(int kind)
{
	switch (kind) {
	case 0: return "m_item_big";
	case 1: return "m_eff_shrunk";
	case 2: return "m_item_power";
	case 3: return "m_eff_weakened";
	}
	return "m_item_power";
}
void drawItemEffects(float hs)
{
	struct EffRow { int side; int kind; int turns; };
	EffRow rows[8];
	int n = 0;

	int myS = (netInMatch() && netLocalSide() == 1) ? 1 : 0;
	for (int k = 0; k < 2; k++) {
		int side = (k == 0) ? myS : (1 - myS);
		for (int kind = 0; kind < ITEM_KIND_COUNT; kind++) {
			int t = itemEffectTurns(side, kind);
			if (t <= 0) continue;
			rows[n].side = side;
			rows[n].kind = kind;
			rows[n].turns = t;
			n++;
		}
	}
	if (n <= 0) return;

	// 各段字号
	const float hLab = 15.0f * hs;		// 我方 / 对方
	const float hName = 17.0f * hs;		// 效果名
	const float hSmall = 14.0f * hs;	// 剩 / 对打回合
	const float hNum = 16.0f * hs;		// 对打回合数

	// 先算一条要多宽（所有行共用同一个板宽，右对齐才整齐）
	float wMax = 0.0f;
	for (int i = 0; i < n; i++) {
		const char* lab = (rows[i].side == myS) ? "m_eff_me" : "m_eff_foe";
		const char* nm = itemEffectLabel(rows[i].kind);
		float w = hudWidth(lab, hLab) + 8.0f * hs
			+ hudWidth(nm, hName) + 10.0f * hs
			+ hudWidth("m_eff_left", hSmall) + 4.0f * hs
			+ hudNumberWidth(rows[i].turns, hNum) + 4.0f * hs
			+ hudWidth("m_eff_round", hSmall);
		if (w > wMax) wMax = w;
	}
	float rowH = 26.0f * hs;
	float rowW = wMax + 22.0f * hs;
	float x0 = WIDTH - 20.0f * hs - rowW;

	// 普通 alpha 混合：这些贴图是 -Alpha 生成的（白笔画 + 透明底），
	// 用加色混合会被背景一路加亮变糊，必须切成普通混合
	hudSetAdditive(false);

	float y = HEIGHT - 26.0f * hs;
	for (int i = n - 1; i >= 0; i--) {
		y -= rowH;
		// 底板：我方偏青、对方偏红，一眼分清是谁的
		if (rows[i].side == myS) hudDrawRect(x0, y, rowW, rowH, 0.03f, 0.10f, 0.13f, 0.62f);
		else                    hudDrawRect(x0, y, rowW, rowH, 0.13f, 0.05f, 0.06f, 0.62f);

		float cx = x0 + 10.0f * hs;
		const char* lab = (rows[i].side == myS) ? "m_eff_me" : "m_eff_foe";
		drawHudImage(lab, cx, y + (rowH - hLab) * 0.5f, hLab);
		cx += hudWidth(lab, hLab) + 8.0f * hs;

		const char* nm = itemEffectLabel(rows[i].kind);
		drawHudImage(nm, cx, y + (rowH - hName) * 0.5f, hName);
		cx += hudWidth(nm, hName) + 10.0f * hs;

		drawHudImage("m_eff_left", cx, y + (rowH - hSmall) * 0.5f, hSmall);
		cx += hudWidth("m_eff_left", hSmall) + 4.0f * hs;

		drawHudNumberSolid(rows[i].turns, cx, y + (rowH - hNum) * 0.5f, hNum, 1.0f, 0.90f, 0.42f, 1.0f);
		cx += hudNumberWidth(rows[i].turns, hNum) + 4.0f * hs;

		drawHudImage("m_eff_round", cx, y + (rowH - hSmall) * 0.5f, hSmall);

		y -= 4.0f * hs;
	}

	hudSetAdditive(true);
}