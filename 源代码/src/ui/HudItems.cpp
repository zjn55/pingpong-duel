// ===========================================================================
// ui/HudItems.cpp —— HUD·道具赛 / 开局猜球浮层（只画不改玩法）
//   · itemTexName                 道具 → 贴图名
//   · coinLayout / drawCoinHud / coinHudHitCard           开局猜球卡片
//   · pickCardLayout / drawItemPickHud / itemPickHitCard  选道具卡片
//   · drawItemBadge / drawItemEffects                     道具角标与生效面板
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
// 道具 → 文字贴图名（HUD 用）
// 参数：kind —— int，ItemKind（ITEM_BIG_PADDLE / ITEM_SHRINK_FOE / ITEM_POWER）
// 返回值：const char*，assets/ui 里对应的 png 文件名（没有道具返回空串）
// ---------------------------------------------------------------------------
const char* itemTexName(int kind)
{
	switch (kind) {
	case ITEM_BIG_PADDLE: return "m_item_big";
	case ITEM_SHRINK_FOE: return "m_item_small";
	case ITEM_POWER:      return "m_item_power";
	}
	return "";
}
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
// 道具赛选道具卡片：统一的布局计算（绘制与鼠标点击判定共用，保证点哪是哪）
// 参数：cx/hs —— 屏幕中心与 HUD 缩放；其余为输出：面板、三张卡的位置尺寸
// ---------------------------------------------------------------------------
static void pickCardLayout(float& cx, float& hs, float& px, float& py, float& pw, float& ph,
	float& cardW, float& cardH, float& gap, float& startX, float& cardY)
{
	cx = WIDTH * 0.5f;
	hs = HEIGHT / 640.0f;
	if (hs < 0.85f) hs = 0.85f;
	pw = 720.0f * hs;
	ph = 456.0f * hs;
	px = cx - pw * 0.5f;
	py = 76.0f * hs;
	cardW = 184.0f * hs;
	cardH = 238.0f * hs;
	gap = 28.0f * hs;
	startX = cx - (3.0f * cardW + 2.0f * gap) * 0.5f;
	cardY = py + 110.0f * hs;
}
// 鼠标命中哪张道具卡：返回 0 左 / 1 中 / 2 右；没点中返回 -1
// 参数：mx/my —— float，帧缓冲像素坐标（main.cpp 鼠标回调已换算好）
int itemPickHitCard(float mx, float my)
{
	float cx, hs, px, py, pw, ph, cardW, cardH, gap, startX, cardY;
	pickCardLayout(cx, hs, px, py, pw, ph, cardW, cardH, gap, startX, cardY);
	for (int i = 0; i < 3; i++) {
		float x = startX + (float)i * (cardW + gap);
		if (mx >= x && mx <= x + cardW && my >= cardY && my <= cardY + cardH) return i;
	}
	return -1;
}
// ---------------------------------------------------------------------------
// 道具赛：卡片轮流选道具浮层（标题 + 轮次提示 + 三张卡 + 双方已选结果）
// 参数：cx —— float，屏幕中心 x；hs —— float，HUD 缩放倍率
// 说明：三张卡双方看到的是同一套状态；被选走的卡会变灰并标明「你已选走 / 对手已选走」。
// ---------------------------------------------------------------------------
void drawItemPickHud(float cx, float hs)
{
	float lcx, lhs, px, py, pw, ph, cardW, cardH, gap, startX, cardY;
	pickCardLayout(lcx, lhs, px, py, pw, ph, cardW, cardH, gap, startX, cardY);

	// 整块浮层用普通 alpha 混合（贴图都是 -Alpha 生成的，白笔画 + 透明底）
	hudSetAdditive(false);

	// 面板底板 + 上下青色细边
	hudDrawRect(px, py, pw, ph, 0.02f, 0.04f, 0.07f, 0.93f);
	hudDrawRect(px, py, pw, 2.0f * hs, 0.42f, 0.80f, 0.94f, 0.85f);
	hudDrawRect(px, py + ph - 2.0f * hs, pw, 2.0f * hs, 0.42f, 0.80f, 0.94f, 0.85f);

	drawHudCenter("m_pick_title", lcx, py + 12.0f * hs, 36.0f * hs);

	int localSide = netInMatch() ? netLocalPlaySide() : 0;
	bool spectating = (localSide < 0);
	int dispSide = spectating ? 0 : localSide;

	// 轮次提示 / 倒计时
	if (match.pickPhase == 1) {
		const char* turnTex = "m_pick_foe_turn";
		if (spectating) turnTex = "m_pick_watch";
		else if (match.pickTurn == dispSide) turnTex = "m_pick_you";
		drawHudCenter(turnTex, lcx, py + 56.0f * hs, 24.0f * hs);

		float bw = 340.0f * hs;
		float bx = lcx - bw * 0.5f;
		float by = py + 90.0f * hs;
		float k = match.pickClock / 10.0f;
		if (k < 0.0f) k = 0.0f;
		if (k > 1.0f) k = 1.0f;
		hudDrawRect(bx, by, bw, 8.0f * hs, 0.10f, 0.14f, 0.20f, 0.92f);
		hudDrawRect(bx, by, bw * k, 8.0f * hs, 0.45f, 0.85f, 0.95f, 0.95f);
		int sec = (int)ceilf(match.pickClock);
		if (sec < 0) sec = 0;
		drawHudNumberSolid(sec, bx + bw + 12.0f * hs, by - 9.0f * hs, 22.0f * hs,
			0.85f, 0.96f, 1.0f, 0.95f);
	}
	else {
		drawHudCenter("m_pick_done", lcx, py + 56.0f * hs, 24.0f * hs);
	}

	// 三张卡片：左（红）= 球拍变大 / 中（黄）= 对手变小 / 右（蓝）= 力量 +30%
	static const char* NAME_TEX[3] = { "m_item_big", "m_item_small", "m_item_power" };
	static const char* DESC_TEX[3] = { "m_item_big_desc", "m_item_small_desc", "m_item_power_desc" };
	static const char* KEY_TEX[3] = { "m_card_key_j", "m_card_key_k", "m_card_key_l" };
	static const float COL[3][3] = {
		{ 0.95f, 0.28f, 0.26f },
		{ 0.96f, 0.78f, 0.22f },
		{ 0.26f, 0.62f, 0.96f }
	};

	bool myTurn = (match.pickPhase == 1 && !spectating && match.pickTurn == dispSide);
	for (int i = 0; i < 3; i++) {
		float x = startX + (float)i * (cardW + gap);
		float y = cardY;
		float bx = x + cardW * 0.5f;
		int owner = itemPickZoneOwner(i);
		bool avail = (owner < 0);

		// 卡片底
		hudDrawRect(x, y, cardW, cardH,
			avail ? 0.04f : 0.02f, avail ? 0.07f : 0.04f, avail ? 0.11f : 0.06f, 0.96f);

		// 顶部彩条：被选走后压暗
		float cr = COL[i][0], cg = COL[i][1], cb = COL[i][2];
		float ca = 0.95f;
		if (owner >= 0) { cr *= 0.38f; cg *= 0.38f; cb *= 0.38f; ca = 0.55f; }
		hudDrawRect(x, y, cardW, 7.0f * hs, cr, cg, cb, ca);

		// 边框：轮到自己时亮青色，其余暗灰；被选走更深
		float br = 0.28f, bg = 0.34f, bb = 0.42f, ba = 0.85f;
		if (owner >= 0) { br = 0.16f; bg = 0.18f; bb = 0.21f; ba = 0.75f; }
		else if (myTurn) { br = 0.45f; bg = 0.88f; bb = 0.98f; ba = 0.95f; }
		hudDrawRect(x, y, 2.0f * hs, cardH, br, bg, bb, ba);
		hudDrawRect(x + cardW - 2.0f * hs, y, 2.0f * hs, cardH, br, bg, bb, ba);
		hudDrawRect(x, y + cardH - 2.0f * hs, cardW, 2.0f * hs, br, bg, bb, ba);

		// 道具名 + 简短说明（被选走的卡用暗色底板压住，文字保持可读）
		float nh = 27.0f * hs;
		drawHudCenter(NAME_TEX[i], bx, y + 42.0f * hs, nh);
		float dh = 16.0f * hs;
		drawHudCenter(DESC_TEX[i], bx, y + 88.0f * hs, dh);

		if (owner >= 0) {
			// 被选走：整张卡压暗 + 标明归谁（双方都看得见）
			hudDrawRect(x + 2.0f * hs, y + 7.0f * hs, cardW - 4.0f * hs, cardH - 9.0f * hs,
				0.0f, 0.0f, 0.0f, 0.42f);
			const char* takenTex = "m_pick_broken";
			if (!spectating) takenTex = (owner == dispSide) ? "m_card_taken_me" : "m_card_taken_foe";
			float th = 21.0f * hs;
			float tw = hudWidth(takenTex, th);
			hudDrawRect(bx - tw * 0.5f - 10.0f * hs, y + cardH - 78.0f * hs, tw + 20.0f * hs, th + 10.0f * hs,
				0.02f, 0.04f, 0.07f, 0.88f);
			drawHudCenter(takenTex, bx, y + cardH - 75.0f * hs, th);
		}
		else {
			// 亮着的卡底部显示按键提示
			float kh = 18.0f * hs;
			float kw = hudWidth(KEY_TEX[i], kh);
			float kbw = kw + 20.0f * hs;
			float kbh = kh + 10.0f * hs;
			float ky = y + cardH - kbh - 14.0f * hs;
			hudDrawRect(bx - kbw * 0.5f, ky, kbw, kbh, 0.10f, 0.16f, 0.22f, 0.92f);
			drawHudCenter(KEY_TEX[i], bx, ky + 5.0f * hs, kh);
		}
	}

	// 底部说明 / 结果
	if (match.pickPhase == 1) {
		drawHudCenter("m_pick_card_tip", lcx, py + 366.0f * hs, 18.0f * hs);
	}
	else {
		int mineKind = match.pickGot[dispSide];
		int foeKind = match.pickGot[1 - dispSide];
		const char* mine = itemTexName(mineKind);
		const char* foe = itemTexName(foeKind);
		float y1 = py + 358.0f * hs;

		if (mine[0] != '\0') {
			float h1 = 26.0f * hs;
			float wGot = hudWidth("m_item_got", h1);
			float wMine = hudWidth(mine, 22.0f * hs);
			float total1 = wGot + 10.0f * hs + wMine;
			float x1 = lcx - total1 * 0.5f;
			drawHudImage("m_item_got", x1, y1, h1);
			drawHudImage(mine, x1 + wGot + 10.0f * hs, y1 + 2.0f * hs, 22.0f * hs);
		}
		if (foe[0] != '\0') {
			float h2 = 22.0f * hs;
			float wFoe = hudWidth("m_item_foe", h2);
			float wFoeItem = hudWidth(foe, 19.0f * hs);
			float total2 = wFoe + 8.0f * hs + wFoeItem;
			float x2 = lcx - total2 * 0.5f;
			drawHudImage("m_item_foe", x2, y1 + 31.0f * hs, h2);
			drawHudImage(foe, x2 + wFoe + 8.0f * hs, y1 + 33.0f * hs, 19.0f * hs);
		}
		if (match.pickHalfOf[dispSide]) {
			drawHudCenter("m_item_half", lcx, y1 + 62.0f * hs, 16.0f * hs);
		}
	}

	hudSetAdditive(true);
}
// ---------------------------------------------------------------------------
// 道具赛：对局中「手上有道具」的角标（屏幕左下，提醒按空格用）
// 参数：hs —— float，HUD 缩放倍率
// ---------------------------------------------------------------------------
void drawItemBadge(float hs)
{
	if (playerState.itemHeld == ITEM_NONE) return;

	float bh = 44.0f * hs;
	float bx = 22.0f * hs, by = HEIGHT - 132.0f * hs;

	float wKey = hudWidth("m_item_space", 18.0f * hs);
	const char* nm = itemTexName(playerState.itemHeld);
	if (nm[0] == '\0') return;				// 联机客机可能收到 -1 之类的占位值，别去读空文件名
	float wNm = hudWidth(nm, 22.0f * hs);
	float bw = wKey + wNm + 40.0f * hs;

	hudDrawRect(bx, by, bw, bh, 0.05f, 0.09f, 0.14f, 0.58f);
	drawHudImage("m_item_space", bx + 12.0f * hs, by + 13.0f * hs, 18.0f * hs);
	drawHudImage(nm, bx + 12.0f * hs + wKey + 10.0f * hs, by + 9.0f * hs, 22.0f * hs);
}
// ---------------------------------------------------------------------------
// 道具赛：双方当前挂着的增益 + 还剩几个得分回合
// 参数：hs —— float，HUD 缩放倍率
// 说明：放右下角、从下往上堆，一条一个效果。深色底板 + 实心白字，
//       压在球台、木椅、后面的墙上都能看清；「对面」的那几条也画出来，
//       不然自己被缩小了还以为是拍子坏了。
// ---------------------------------------------------------------------------
void drawItemEffects(float hs)
{
	struct EffRow { int side; int kind; int turns; bool half; };
	EffRow rows[6];
	int n = 0;

	int myS = (netInMatch() && netLocalSide() == 1) ? 1 : 0;
	for (int k = 0; k < 2; k++) {
		int side = (k == 0) ? myS : (1 - myS);
		for (int kind = 0; kind < 3; kind++) {
			int t = itemEffectTurns(side, kind);
			if (t <= 0) continue;
			rows[n].side = side;
			rows[n].kind = kind;
			rows[n].turns = t;
			rows[n].half = itemEffectHalf(side, kind);
			n++;
		}
	}
	if (n <= 0) return;

	// 各段字号
	const float hLab = 15.0f * hs;		// 我方 / 对方
	const float hName = 17.0f * hs;		// 效果名
	const float hSmall = 14.0f * hs;	// 剩 / 回合
	const float hNum = 16.0f * hs;		// 回合数

	// 先算一条要多宽（所有行共用同一个板宽，右对齐才整齐）
	float wMax = 0.0f;
	for (int i = 0; i < n; i++) {
		const char* lab = (rows[i].side == myS) ? "m_eff_me" : "m_eff_foe";
		const char* nm = (rows[i].kind == 0) ? "m_item_big"
			: (rows[i].kind == 1) ? "m_eff_shrunk" : "m_item_power";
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
		float cy = y + (rowH - hLab) * 0.5f;

		const char* lab = (rows[i].side == myS) ? "m_eff_me" : "m_eff_foe";
		drawHudImage(lab, cx, cy, hLab);
		cx += hudWidth(lab, hLab) + 8.0f * hs;

		const char* nm = (rows[i].kind == 0) ? "m_item_big"
			: (rows[i].kind == 1) ? "m_eff_shrunk" : "m_item_power";
		// 减半版挂个「半」字：效果只有一半，光看名字看不出来
		drawHudImage(nm, cx, y + (rowH - hName) * 0.5f, hName);
		cx += hudWidth(nm, hName) + 10.0f * hs;

		drawHudImage("m_eff_left", cx, y + (rowH - hSmall) * 0.5f, hSmall);
		cx += hudWidth("m_eff_left", hSmall) + 4.0f * hs;

		drawHudNumberSolid(rows[i].turns, cx, y + (rowH - hNum) * 0.5f, hNum, 1.0f, 0.90f, 0.42f, 1.0f);
		cx += hudNumberWidth(rows[i].turns, hNum) + 4.0f * hs;

		drawHudImage("m_eff_round", cx, y + (rowH - hSmall) * 0.5f, hSmall);

		if (rows[i].half) {
			drawHudImage("m_item_half", cx + hudWidth("m_eff_round", hSmall) + 6.0f * hs,
				y + (rowH - 11.0f * hs) * 0.5f, 11.0f * hs);
		}

		y -= 4.0f * hs;
	}

	hudSetAdditive(true);
}
