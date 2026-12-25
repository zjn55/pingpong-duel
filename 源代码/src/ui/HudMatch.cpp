// ===========================================================================
// ui/HudMatch.cpp —— HUD·比赛内界面（比分 / 发球条 / 甜区环 / 道具 / 猜球 / 信号格）
//
//   · drawHud            总入口：按 gameState 分支（菜单 / 球馆不画比赛层）
//   · drawMatchBar       甜区圆环；drawServeBar 发球时限条
//   · drawScoreLine / drawRoundLine / drawRoundPair  本局小分与大比分
//   · drawRallyBadge     相持回合徽标；drawHitKeyHints 击球键位提示
//   · coinLayout / drawCoinHud / coinHudHitCard           开局猜球卡片
//   · pickCardLayout / drawItemPickHud / itemPickHitCard  选道具卡片
//   · drawItemBadge / drawItemEffects / itemTexName       道具角标与剩余回合面板
//   · drawNetQuality     联机信号格
//   · ensureShotRingNodes / shotDraw3D   世界空间 3D 甜区光环
// 只读 MatchState / 联机状态并画，不改玩法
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
// 顶部比分条：局 1:0 ｜ 我方 3:2 对方
//
// 用户要求把「大比分 + 本局比分」一起压到屏幕最上面一条，别杵在视野中间挡球。
// 所以这里把两段横排成一行：左边「局」是本次比赛赢了几局（小一号），
// 中间一根竖线分隔，右边「我方 X:Y 对方」是本局小分（大一号）。
//
// 参数：
//   cx —— float，整条的水平中心（像素）
//   cy —— float，整条的垂直中心（像素）
//   hs —— float，HUD 缩放系数（= 屏高/640）
// ---------------------------------------------------------------------------
void drawMatchBar(float cx, float cy, float hs)
{
	// 联机客机的「我方」是 1 号位，左右要对调，不然自己的分会显示在对面
	int mySide = (netInMatch() && netLocalSide() == 1) ? 1 : 0;
	int myR = (mySide == 1) ? match.roundsAI : match.roundsPlayer;
	int opR = (mySide == 1) ? match.roundsPlayer : match.roundsAI;
	int myS = (mySide == 1) ? match.scoreAI : match.scorePlayer;
	int opS = (mySide == 1) ? match.scorePlayer : match.scoreAI;

	float hS = 17.0f * hs;			// 「局」那一段（小）
	float hB = 26.0f * hs;			// 本局比分（大）
	float gS = 5.0f * hs;
	float gB = 7.0f * hs;
	float edge = 24.0f * hs;		// 竖线两侧留白

	float wLbl = hudWidth("m_round", hS);
	float wColS = hudWidth("colon", hS);
	float wRS = hudNumberWidth(myR, hS) + hudNumberWidth(opR, hS) + wColS + gS * 2.0f;

	float wYou = hudWidth("you", hB);
	float wAI = hudWidth("ai", hB);
	float wColB = hudWidth("colon", hB);
	float wScore = hudNumberWidth(myS, hB) + hudNumberWidth(opS, hB) + wColB + gB * 2.0f;

	float total = wLbl + gS + wRS + edge * 2.0f + 2.0f + wYou + gB + wScore + gB + wAI;
	float x = cx - total * 0.5f;

	// 一条很淡的深色底衬：对面小人正好站在球台远端中间，比分条会跟他的头撞上，
	// 加这层底衬字才不糊在人身上（很淡，看着不像「黑板」）。
	float padX = 18.0f * hs;
	float bandH = hB * 1.58f;
	hudSetAdditive(false);
	hudDrawRect(cx - total * 0.5f - padX, cy - bandH * 0.5f, total + padX * 2.0f, bandH,
		0.02f, 0.04f, 0.06f, 0.62f);
	hudDrawRect(cx - total * 0.5f - padX, cy - bandH * 0.5f, total + padX * 2.0f, 1.2f,
		0.35f, 0.70f, 0.88f, 0.50f);
	hudSetAdditive(true);

	// 每一段都按 cy 垂直居中，大小不同也不会歪
	float yS = cy - hS * 0.5f;
	float yB = cy - hB * 0.5f;

	// 左：局 1:0（大比分也不能太暗，否则一眼扫不到「局」这一层）
	drawHudImageColored("m_round", x, yS, hS, 0.86f, 0.96f, 1.0f);
	x += wLbl + gS;
	drawHudNumberColored(myR, x, yS, hS, 1.0f, 1.0f, 1.0f);
	x += hudNumberWidth(myR, hS) + gS;
	drawHudImageColored("colon", x, yS, hS, 0.86f, 0.96f, 1.0f);
	x += wColS + gS;
	drawHudNumberColored(opR, x, yS, hS, 1.0f, 0.86f, 0.74f);
	x += hudNumberWidth(opR, hS) + edge;

	// 中间竖线
	hudSetAdditive(false);
	hudDrawRect(x - 1.0f, cy - hB * 0.66f, 4.0f, hB * 1.32f, 0.30f, 0.66f, 0.86f, 0.55f);
	hudDrawRect(x, cy - hB * 0.60f, 2.0f, hB * 1.20f, 0.62f, 0.92f, 1.0f, 0.95f);
	hudSetAdditive(true);
	x += 2.0f + edge;

	// 右：我方 3:2 对方
	drawHudImageColored("you", x, yB, hB, 0.55f, 0.95f, 1.0f);
	x += wYou + gB;
	drawHudNumberColored(myS, x, yB, hB, 1.0f, 1.0f, 1.0f);
	x += hudNumberWidth(myS, hB) + gB;
	drawHudImageColored("colon", x, yB, hB, 0.75f, 0.92f, 1.0f);
	x += wColB + gB;
	drawHudNumberColored(opS, x, yB, hB, 1.0f, 0.72f, 0.55f);
	x += hudNumberWidth(opS, hB) + gB;
	drawHudImageColored("ai", x, yB, hB, 1.0f, 0.80f, 0.62f);
}
// ---------------------------------------------------------------------------
// 发球时限进度条
//
// 用户要求：发球要有时间限制，条子一直减少，条里写着「到谁发球」，
// 超时不发球直接判这一分输（判罚在 Match.cpp 里做，这里只负责画）。
//
// 画法（从下往上叠）：
//   深色外框 → 条内底 → 已耗时的暗色调 → 条底一条亮色进度线 → 文字 → 右侧剩余秒数
// 之所以把「进度」放成底部一条线而不是整块填充，是因为整块彩色会顶掉文字对比度，
// 而底下一条线既清楚又不抢字。
//
// 参数：
//   cx —— float，条子中心 X（像素）
//   cy —— float，条子中心 Y（像素）
//   hs —— float，HUD 缩放系数（= 屏高/640）
// ---------------------------------------------------------------------------
void drawServeBar(float cx, float cy, float hs)
{
	int mySide = (netInMatch() && netLocalSide() == 1) ? 1 : 0;
	bool mine = (match.serveSide == mySide);

	float w = 196.0f * hs;
	float h = 38.0f * hs;
	float left = cx - w * 0.5f;
	float top = cy - h * 0.5f;

	float f = (SERVE_TIME > 0.0f) ? (match.serveClock / SERVE_TIME) : 0.0f;
	if (f < 0.0f) f = 0.0f;
	if (f > 1.0f) f = 1.0f;

	// 颜色：我方差青蓝、对方橙；只剩不到三成时变红并闪
	float r = mine ? 0.35f : 1.0f;
	float g = mine ? 0.92f : 0.60f;
	float b = mine ? 1.0f : 0.30f;
	if (f < 0.30f) {
		float k = 0.55f + 0.45f * sinf(match.serveClock * 22.0f);
		r = 1.0f; g = 0.18f + 0.22f * k; b = 0.14f + 0.10f * k;
	}

	hudSetAdditive(false);
	// 外框（比条子大一圈，看着像嵌进去的）
	hudDrawRect(left - 3.0f * hs, top - 3.0f * hs, w + 6.0f * hs, h + 6.0f * hs,
		0.02f, 0.04f, 0.06f, 0.70f);
	// 条内底
	hudDrawRect(left, top, w, h, 0.05f, 0.08f, 0.11f, 0.72f);
	// 剩余时间对应的淡色块（从右往左缩）
	hudDrawRect(left, top, w * f, h, r, g, b, 0.28f);
	// 底部亮线：这才是「进度条」本体
	float barH = 6.0f * hs;
	hudDrawRect(left, top + h - barH, w * f, barH, r, g, b, 0.98f);
	// 顶边一条极细的高光线，让框看起来有厚度
	hudDrawRect(left, top, w, 1.0f * hs, 1.0f, 1.0f, 1.0f, 0.16f);
	hudSetAdditive(true);

	// 条里写字：到谁发球
	float txtH = 22.0f * hs;
	drawHudCenter(mine ? "serveYou" : "serveAI", cx, cy - txtH * 0.5f - 1.0f * hs, txtH);

	// 右侧：还剩几秒（整数，向上取整，0 停住）
	// 用实心白字：加色画法压在青色填充上会糊成一片，实心字才看得清
	int sec = (int)ceilf(match.serveClock);
	if (sec < 0) sec = 0;
	drawHudNumberSolid(sec, left + w - 24.0f * hs, cy - 10.0f * hs, 21.0f * hs,
		1.0f, 1.0f, 1.0f, 1.0f);
}
// ---------------------------------------------------------------------------
// 画整条比分：你 3 : 5 AI（以 cx 为中心水平居中）
// ---------------------------------------------------------------------------
void drawScoreLine(float cx, float top, float height)
{
	float gap = height * 0.14f;

	// 联机客机的「我方」是 1 号位，比分左右要对调，不然自己的分会显示在对面
	int mySide = (netInMatch() && netLocalSide() == 1) ? 1 : 0;
	int myScore = (mySide == 1) ? match.scoreAI : match.scorePlayer;
	int opScore = (mySide == 1) ? match.scorePlayer : match.scoreAI;

	float wYou = hudWidth("you", height);
	float wAI = hudWidth("ai", height);
	float wP = hudNumberWidth(myScore, height);
	float wA = hudNumberWidth(opScore, height);
	float wColon = hudWidth("colon", height);

	float total = wYou + gap + wP + gap + wColon + gap + wA + gap + wAI;
	float x = cx - total * 0.5f;

	drawHudImage("you", x, top, height);
	x += wYou + gap;
	drawHudNumber(myScore, x, top, height);
	x += wP + gap;
	drawHudImage("colon", x, top, height);
	x += wColon + gap;
	drawHudNumber(opScore, x, top, height);
	x += wA + gap;
	drawHudImage("ai", x, top, height);
}
// ---------------------------------------------------------------------------
// 画一行大比分（局分）：局 1 : 0（以 cx 为中心水平居中）
// 参数：cx —— float，屏幕水平中心；top —— float，行顶；height —— float，行高
// 说明：联机客机的「我方」是 1 号位，左右同样要对调
// ---------------------------------------------------------------------------
void drawRoundLine(float cx, float top, float height)
{
	int mySide = (netInMatch() && netLocalSide() == 1) ? 1 : 0;
	int myR = (mySide == 1) ? match.roundsAI : match.roundsPlayer;
	int opR = (mySide == 1) ? match.roundsPlayer : match.roundsAI;

	float gap = height * 0.16f;
	float wLbl = hudWidth("m_round", height);
	float wP = hudNumberWidth(myR, height);
	float wA = hudNumberWidth(opR, height);
	float wC = hudWidth("colon", height);

	float total = wLbl + gap + wP + gap + wC + gap + wA;
	float x = cx - total * 0.5f;

	drawHudImage("m_round", x, top, height);
	x += wLbl + gap;
	drawHudNumber(myR, x, top, height);
	x += wP + gap;
	drawHudImage("colon", x, top, height);
	x += wC + gap;
	drawHudNumber(opR, x, top, height);
}
// ---------------------------------------------------------------------------
// 画「我方 : 对方」两个数字（局间、赛末显示大比分用），以 cx 居中
// ---------------------------------------------------------------------------
void drawRoundPair(float cx, float top, float height)
{
	int mySide = (netInMatch() && netLocalSide() == 1) ? 1 : 0;
	int myR = (mySide == 1) ? match.roundsAI : match.roundsPlayer;
	int opR = (mySide == 1) ? match.roundsPlayer : match.roundsAI;

	float gap = height * 0.14f;
	float wP = hudNumberWidth(myR, height);
	float wA = hudNumberWidth(opR, height);
	float wC = hudWidth("colon", height);

	float total = wP + gap + wC + gap + wA;
	float x = cx - total * 0.5f;

	// 局间这一对大比分数字要压在球台、白线、球网上，加色白字会虚，
	// 所以改用实心字（贴图带 alpha，切普通混合），笔画边缘是硬的。
	drawHudNumberSolid(myR, x, top, height, 1.0f, 1.0f, 0.92f, 1.0f);
	x += wP + gap;
	drawHudTextSolid("colon", x + wC * 0.5f, top + height * 0.5f, height, 0.95f, 0.98f, 1.0f);
	x += wC + gap;
	drawHudNumberSolid(opR, x, top, height, 1.0f, 0.90f, 0.82f, 1.0f);
}
// ---------------------------------------------------------------------------
// 「相持 N 回合」徽标（球台左侧上方那块空地，不挡球也不挡人）
// 参数：
//   cx       —— float，数字的水平中心 x（像素）
//   cyCenter —— float，数字的垂直中心 y（像素）；弹跳时以这个点为中心放大再收回
// 说明：
//   · 5 回合以下（或不在比赛中）直接不画；
//   · 刚出现、以及之后每 +1，match.rallyPopT 都会从 0.36 秒开始倒计时，
//     这里用 t = rallyPopT/0.36 算 k = 1 + 0.9 t²：出现瞬间 1.9 倍大，再快速收回 1.0，
//     就是「先弹出来变大、再缩回去停住」；
//   · 10 回合及以上进「火爆」：火苗直接长在数字笔画上（贴着数字底边往上舔，
//     横向铺满整个数字 + 每道竖笔画各一簇），再加几颗往上飘的火星；
//   · 数字很大、「回合」两个字很小，主次分明；不加任何底板，纯靠数字本身。
//   · 本分一判完（match.rally 被清 0）它就消失。
// ---------------------------------------------------------------------------
void drawRallyBadge(float cx, float cyCenter)
{
	if (gameState != GS_PLAYING) return;
	if (match.rally < 5) return;

	float t = match.rallyPopT / 0.36f;
	if (t < 0.0f) t = 0.0f;
	if (t > 1.0f) t = 1.0f;
	float k = 1.0f + 0.9f * t * t;			// 1.9 → 1.0

	bool hot = (match.rally >= 10);
	float now = (float)glfwGetTime();

	// 数字很大：640 高时约 99 px，1080 全屏时约 167 px，隔老远也看得见。
	// sc 是相对 1000×640 的放大倍数，火焰、火星、间隙全都乘它。
	float base = HEIGHT * 0.155f;
	if (base < 90.0f) base = 90.0f;
	float sc = base / 99.0f;

	int val = match.rally;
	float dh = base * k;
	float dw = hudNumberWidth(val, dh);

	// 「回合」两个字只有数字的 1/6 高，明显是附注
	float labH = dh * 0.17f;
	float lw = hudWidth("m_rally", labH);
	float gap = dh * 0.06f;

	float x0 = cx - dw * 0.5f;				// 数字左边缘（数字本身居中，标签挂在右边）
	float dTop = cyCenter - dh * 0.5f;		// 数字顶边
	float bottomY = dTop + dh;				// 数字底边

	// 火：数字本身当柴火，三簇真火从数字底部烧起来（贴图是程序生成的火焰，
// 黑底 + 加色混合，所以火直接「长」在数字上，没有底板也没有方块感）。
	// 每簇每帧换一张火形贴图（4 张轮播）并轻微抖高度，看起来是活的火。
	if (hot) {
		float fw0 = dw * 0.98f;						// 主火宽度
		float bottom = bottomY - dh * 0.02f;		// 火根压在数字底边，别落到地板上起雾
		const float lobeCx[3] = { 0.18f, 0.50f, 0.82f };
		const float lobeWk[3] = { 0.72f, 1.00f, 0.68f };

		for (int i = 0; i < 3; i++) {
			int idx = ((int)(now * 11.0f) + i * 2) & 3;			// 0..3 轮播
			char nm[16];
			sprintf(nm, "m_flame%d", idx + 1);

			float w = fw0 * lobeWk[i];
			// 贴图 96x120，宽高比 0.8；火要比数字高（翻过字顶）才有「烧起来」的感觉
			float h = w * 1.55f * (0.90f + 0.11f * sinf(now * 9.0f + i * 2.1f));
			float cxp = x0 + dw * lobeCx[i] + sinf(now * 2.7f + i * 1.9f) * dw * 0.02f;
			// 每簇火根高低错开一点，三簇叠起来才不像一排蜡烛
			float b0 = bottom + dh * 0.05f * sinf(now * 6.3f + i * 1.7f);

			hudSetAdditive(true);
			drawHudImageTinted(nm, cxp - w * 0.5f, b0 - h, h, 0.85f);
		}

		// 几颗往上飘的火星（从数字身上冒出来，飘过数字顶就消失）
		for (int i = 0; i < 8; i++) {
			float life = fmodf(now * (0.75f + 0.16f * i) + i * 0.37f, 1.0f);		// 0→1 的生命周期
			float sx = x0 + dw * (0.10f + 0.80f * ((i * 0.618f) - floorf(i * 0.618f)));
			float sy = (bottomY - dh * 0.15f) - life * dh * 1.05f;					// 沿数字往上飘
			float s = (3.4f * (1.0f - life) + 1.2f) * sc;
			float fade = 1.0f - life;
			hudDrawRect(sx, sy, s, s, 1.0f * fade, 0.62f * fade, 0.18f * fade, 1.0f);
		}
	}

	// 数字：青色实心笔画（火焰是橙黄，青是它的补色，对比最高）。
	// 先用一圈深色描边把字从火光里「拔」出来，再画青蓝本体。
	// 这里必须走 drawHudNumberSolid（alpha 混合）：加色混合下青色叠到亮橙火上
	// 会一路加到 1.0 变白，怎么调色都是白字。
	{
		const float nr = 0.30f, ng = 0.94f, nb = 1.02f;
		float o = dh * 0.030f;
		for (int i = 0; i < 8; i++) {
			float ang = (float)i * 0.7853982f;					// 8 个方向描边
			drawHudNumberSolid(val, x0 + cosf(ang) * o, dTop + sinf(ang) * o, dh,
				0.02f, 0.09f, 0.12f, 0.95f);
		}
		drawHudNumberSolid(val, x0, dTop, dh, nr, ng, nb, 1.0f);
	}

	// 「回合」跟着数字走，同样染青
	hudSetAdditive(true);
	drawHudImageColored("m_rally", x0 + dw + gap, bottomY - labH, labH, 0.45f, 0.92f, 1.0f);
}
// ---------------------------------------------------------------------------
// 绘制整个 HUD 层（在场景画完之后调用，盖在最上面）
// ---------------------------------------------------------------------------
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
void coinLayout(float& cx, float& hs, float& px, float& py, float& pw, float& ph,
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
void pickCardLayout(float& cx, float& hs, float& px, float& py, float& pw, float& ph,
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
// ---------------------------------------------------------------------------
// 屏幕底部固定的「J 左 · K 中 · L 右」击球指示条
// 参数：cx —— float，屏幕水平中线（像素）
//       y  —— float，这一行顶部的 y（像素）
//       hs —— float，HUD 统一缩放
// 说明：取代原来的鼠标准星——击球键固定是 J / K / L，各自对应左 / 中 / 右落点，
//       没有「选中态」，三组「键帽 + 落点字」一直亮着；配色沿用过去准星：
//       左青 / 中金 / 右橙，扫一眼就知道按哪个键打哪边。
// ---------------------------------------------------------------------------
void drawHitKeyHints(float cx, float y, float hs)
{
	static const char* const keyTex[3] = { "m_key_j", "m_key_k", "m_key_l" };
	static const char* const aimTex[3] = { "m_aim_l", "m_aim_m", "m_aim_r" };
	static const float col[3][3] = {
		{ 0.35f, 0.88f, 1.00f },		// 左：青
		{ 1.00f, 0.94f, 0.62f },		// 中：金
		{ 1.00f, 0.62f, 0.30f }			// 右：橙
	};
	float hk = 22.0f * hs;				// 键帽字高
	float ha = 18.0f * hs;				// 落点字高
	float gapIn = 4.0f * hs;			// 键帽和落点字之间
	float gapItem = 22.0f * hs;			// 三组之间
	float padX = 14.0f * hs;

	float widths[3], total = 0.0f;
	for (int i = 0; i < 3; i++) {
		widths[i] = hudWidth(keyTex[i], hk) + gapIn + hudWidth(aimTex[i], ha);
		total += widths[i];
	}
	total += gapItem * 2.0f;

	// 底板：压暗一点衬底，别让字和地胶混在一起
	float x = cx - total * 0.5f;
	hudSetAdditive(false);
	hudDrawRect(x - padX, y - 3.0f * hs, total + padX * 2.0f, hk + 6.0f * hs,
		0.03f, 0.05f, 0.08f, 0.55f);
	hudSetAdditive(true);

	for (int i = 0; i < 3; i++) {
		drawHudImageColored(keyTex[i], x, y, hk, 1.0f, 1.0f, 1.0f);
		x += hudWidth(keyTex[i], hk) + gapIn;
		drawHudImageColored(aimTex[i], x, y + (hk - ha) * 0.5f, ha, col[i][0], col[i][1], col[i][2]);
		x += hudWidth(aimTex[i], ha) + gapItem;
	}
}
// ---------------------------------------------------------------------------
// 世界空间甜区圆环：球过来时提前出现、逐渐收拢到拍面附近；
// 按下 J/K/L 的瞬间落在哪一圈，就对应哪一档力度（内圈甜区重档 / 中圈正常中档 / 外圈轻档）。
// 说明：节点不挂在 rootNode 下，由 display() 在主场景之后单独加色绘制，
//       避免被不透明通道提前画一遍。
// ---------------------------------------------------------------------------
SceneNode* shotRingOuter = NULL;
SceneNode* shotRingInner = NULL;
SceneNode* shotRingBurst = NULL;
void ensureShotRingNodes()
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
// ---------------------------------------------------------------------------
// 联机对局右上角：网络质量（信号格 + 良好/一般/很差）—— 远程看中继 RTT，局域网看 UDP 探针
// ---------------------------------------------------------------------------
void drawNetQuality(float hs)
{
	if (!netInMatch()) return;
	int rtt = netRttMs();
	int bars = 2;
	float cr = 0.55f, cg = 0.75f, cb = 0.85f;
	const char* qt = "m_net_checking";
	if (rtt >= 0) {
		if (rtt <= 60) { bars = 4; cr = 0.35f; cg = 0.95f; cb = 0.55f; qt = "m_sig_ok"; }
		else if (rtt <= 150) { bars = 3; cr = 1.0f; cg = 0.82f; cb = 0.30f; qt = "m_sig_mid"; }
		else { bars = 1; cr = 1.0f; cg = 0.35f; cb = 0.30f; qt = "m_sig_bad"; }
	}
	float h = 17.0f * hs;
	float lw = hudWidth("m_net_label", h);
	float qw = hudWidth(qt, h);
	float barW = 5.0f * hs, barGap = 2.0f * hs;
	float barsW = barW * 4.0f + barGap * 3.0f;
	float total = lw + 8.0f * hs + barsW + 8.0f * hs + qw;
	float x = (float)WIDTH - 20.0f * hs - total;
	float y = 20.0f * hs;

	hudSetAdditive(true);
	drawHudImage("m_net_label", x, y, h);
	float bx = x + lw + 8.0f * hs;
	for (int i = 0; i < 4; i++) {
		float bh = (6.0f + 3.0f * i) * hs;
		float by = y + h - bh - 2.0f * hs;
		// 未点亮的格子用很暗的底色，点亮的用状态色
		if (i < bars) hudDrawRect(bx + i * (barW + barGap), by, barW, bh, cr, cg, cb, 1.0f);
		else hudDrawRect(bx + i * (barW + barGap), by, barW, bh, 0.22f, 0.26f, 0.30f, 0.75f);
	}
	drawHudImageColored(qt, bx + barsW + 8.0f * hs, y, h, cr, cg, cb);
}
void drawHud()
{
	if (gameState == GS_MENU || gameState == GS_HALL) {
		return;					// 菜单页 / 球馆走动页由 ui/Menu.cpp 与 main.cpp 的 drawHallHud() 自己画
	}

	hudBegin2D();
	if (hudVao == 0) {
		hudEnd2D();
		return;
	}

	float cx = WIDTH * 0.5f;

	// 比赛 HUD 的统一缩放：以 1000×640 为基准，1080p 下大约是 1.69 倍。
	// 比分、发球提示、得分提示、局间提示、底部按键提示都乘它，全屏才不会显得小。
	float hs = HEIGHT / 640.0f;
	if (hs < 0.85f) hs = 0.85f;

	if (gameState == GS_IDLE) {
		// 还没开始：告诉玩家怎么开局
		drawHudCenter("idle", cx, HEIGHT * 0.30f, 44.0f * hs);
		drawHudCenter("rule", cx, HEIGHT * 0.30f + 58.0f * hs, 26.0f * hs);
		drawHudCenter("help", cx, HEIGHT - 52.0f * hs, 24.0f * hs);
	}
	else {
		// 本机在联机里是几号位（决定「我方 / 对方」怎么翻译）
		int mySide = (netInMatch() && netLocalSide() == 1) ? 1 : 0;
		int myScore = (mySide == 1) ? match.scoreAI : match.scorePlayer;
		int opScore = (mySide == 1) ? match.scorePlayer : match.scoreAI;

		// 顶部一条：局 1:0 ｜ 我方 3:2 对方（大比分 + 本局小分都在最上面，
		// 不再占屏幕中间那块视野，抬头看比分、低头看球互不干扰）
		drawMatchBar(cx, 23.0f * hs, hs);

		// 道具赛：局间选道具的浮层（三块板 + 选中的结果）
		if (match.coinPhase > 0) {
			drawCoinHud(cx, hs);
		}
		if (match.pickPhase > 0) {
			drawItemPickHud(cx, hs);
		}

		// 比分下面：发球时限进度条（条里写着到谁发球，超时不发球直接判这一分输）。
		// 只在「球还在发球方手里、这一分正在进行」时出现——已经发出去就不该再催了。
		// 位置放在屏幕底部：这条要一直挂着看，搁在顶上会压住对面小人的脸。
		if (gameState == GS_PLAYING && !match.roundEnded && match.pointPause <= 0.0f
			&& ball.held && match.pickPhase == 0 && match.coinPhase == 0
			&& (!tutorialActive() || tutorialShowHints())) {
			drawServeBar(cx, HEIGHT - 96.0f * hs, hs);
		}

		// （击球时机 / 甜区 / 档位不再弹提示文字，避免挡视野；手感只通过球速、弧线和拖尾体现）

		// 右上角：相持回合数（≥5 才出来，≥10 冒火）
		drawRallyBadge(WIDTH * 0.88f, HEIGHT * 0.185f);

		// 联机对局：最右上角显示网络好坏（信号格 + 良好 / 一般 / 很差）
		drawNetQuality(hs);

		// 中间：谁得分 + 回合倒计时
		// 本局刚打完时优先显示「本局结束」+ 大比分，盖住「你得分」，否则两条会叠在一起
		if (match.roundEnded && !match.over && match.pointPause > 0.0f) {
			drawHudTextSolid("m_round_end", cx, HEIGHT * 0.19f + 24.0f * hs, 48.0f * hs,
				1.0f, 0.93f, 0.55f);
			drawRoundPair(cx, HEIGHT * 0.19f + 82.0f * hs, 46.0f * hs);
			// 局间有 10 秒（敲锣 + 看大比分），得让玩家知道还有多久开下一局
			int sec = (int)ceilf(match.pointPause);
			if (sec < 1) sec = 1;
			float nc = hudNumberWidth(sec, 44.0f * hs);
			drawHudNumberSolid(sec, cx - nc * 0.5f, HEIGHT * 0.19f + 146.0f * hs, 44.0f * hs,
				0.86f, 0.97f, 1.0f, 1.0f);
		}
		else if (gameState == GS_PLAYING && match.pointPause > 0.0f && match.lastPointWinner >= 0) {
			// 发球方发球、对手一拍没碰到 → 显示「发球得分」；否则是谁得分就显示谁得分
			// 用实心描边字（不用加色发光）：笔画边缘是硬的，压在球台/白线上也不糊
			float pop = 1.0f;
			if (match.pointPause > 1.75f) {
				float u = (match.pointPause - 1.75f) / 0.25f;		// 1 → 0
				pop = 1.0f + 0.22f * u;
			}
			float hTxt = 64.0f * hs * pop;
			float cyTxt = HEIGHT * 0.155f;

			if (match.servePoint) {
				// 发球得分：金色（最亮眼的一档）
				drawHudTextSolid("m_serve_point", cx, cyTxt, hTxt, 1.0f, 0.80f, 0.16f);
			}
			else if (match.lastPointWinner == mySide) {
				drawHudTextSolid("pointYou", cx, cyTxt, hTxt, 0.30f, 1.0f, 0.52f);	// 我方得分：青绿
			}
			else {
				drawHudTextSolid("pointAI", cx, cyTxt, hTxt, 1.0f, 0.30f, 0.22f);	// 对方得分：橙红
			}

			// 下面一行：发球超时判罚就写明原因，否则是下一回合的读秒
			if (match.serveTimeout) {
				drawHudTextSolid("m_serve_timeout", cx, cyTxt + 74.0f * hs, 34.0f * hs,
					1.0f, 0.72f, 0.28f);
			}
			else {
				int sec = (int)ceilf(match.pointPause);
				if (sec < 1) sec = 1;
				drawHudCenter(hudDigitName(sec), cx, cyTxt + 68.0f * hs, 42.0f * hs);
			}
		}

		// 比赛结束：按大比分判胜负（最后一局的小分不一定领先，看局分才准）
		if (gameState == GS_OVER) {
			int myR = (mySide == 1) ? match.roundsAI : match.roundsPlayer;
			int opR = (mySide == 1) ? match.roundsPlayer : match.roundsAI;
			drawHudTextSolid(myR > opR ? "winYou" : "winAI", cx, HEIGHT * 0.30f + 34.0f * hs,
				68.0f * hs, 1.0f, 0.96f, 0.72f);
			drawRoundPair(cx, HEIGHT * 0.30f + 84.0f * hs, 54.0f * hs);	// 最终大比分
			// 联机球馆模式：回球馆重新选台设模式，不走旧版「Enter 提议再来一局」
			drawHudCenter((netInMatch() && lanLobbyActive()) ? "m_lobby_over_back"
				: (netInMatch() ? "m_rm_enter" : "idle"), cx,
				HEIGHT * 0.30f + 152.0f * hs, 32.0f * hs);
		}


		// 道具赛：手上有道具时，左下角挂一个「空格释放 XXX」的角标
		if (gameState == GS_PLAYING && match.pickPhase == 0) {
			drawItemBadge(hs);
		}

		// 道具赛：右下角显示双方生效中的增益和剩余回合（只在道具模式、对局中）
		if (itemMode && (gameState == GS_PLAYING || gameState == GS_OVER)) {
			drawItemEffects(hs);
		}

		// 底部：按键提示（选道具 / 猜球阶段由上面的说明代替，不再重复画）
		// 新手教程期间也不画：教程自己在屏幕下半部有一条更具体的提示，两条一起糊成一团
		if (match.pickPhase == 0 && match.coinPhase == 0 && (!tutorialActive() || tutorialShowHints())) {
			if (netInMatch() && !netAmPlaying())
				drawHudCenter("m_lobby_watch_tip", cx, HEIGHT - 44.0f * hs, 22.0f * hs);
			else
				drawHudCenter("help", cx, HEIGHT - 44.0f * hs, 22.0f * hs);
		}

		// 屏幕底部固定的「J 左 · K 中 · L 右」指示条：只在对局进行中、自己上场时画，
		// 夹在发球进度条（-96hs）和 help 提示行（-44hs）中间那一格
		if (gameState == GS_PLAYING && match.pickPhase == 0 && match.coinPhase == 0
			&& !(netInMatch() && !netAmPlaying())
			&& (!tutorialActive() || tutorialShowHints())) {
			drawHitKeyHints(cx, HEIGHT - 70.0f * hs, hs);
		}
	}

	hudEnd2D();
}
