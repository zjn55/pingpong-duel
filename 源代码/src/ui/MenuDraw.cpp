// ===========================================================================
// ui/MenuDraw.cpp —— 菜单·绘制小组件（按钮之外的可复用画法）
//
//   · 键盘示意图（键帽 / 整块键盘 / 操作说明面板）
//   · 动态字形文字（地址 / 房间号 / 昵称的逐字符贴图：量宽、绘制、输入框）
//   · 头像与色板小工具、左上角「我的头像 + 绕圈球」徽标
//   · 联机大厅可邀请玩家列表（inviteCandidates / selectedInviteTarget）
// 全部只负责画或纯计算，不改菜单页面状态；页面状态定义在 ui/Menu.cpp
// ===========================================================================
#include "MenuInternal.h"
#include "Hud.h"
#include "../core/Globals.h"
#include "../game/Appearance.h"
#include "../game/Match.h"
#include "../net/NetGame.h"
#include "../net/LanLobby.h"

#include <cstring>
#include <cmath>
#include <cstdio>
#include <cstdlib>

// ---------------------------------------------------------------------------
// 键盘示意图：画一颗键帽
// 参数：
//   ox, oy —— float，键盘左上角（像素）
//   unit   —— float，一个键距 = 键宽 + 缝
//   kw     —— float，一颗标准键的宽度（像素）
//   x, y   —— float，这颗键在键盘里的「单位坐标」（x 每 +1 前进一个键距）
//   w, h   —— float，键宽 / 键高，单位同上（1 = 标准键）
//   tex    —— const char*，键面文字贴图（NULL = 空白键帽）
//   textK  —— float，文字高度占键高的比例
// 说明：本局真正用得到的键画成亮青色（hot），其余键压暗，一眼就能看出该按哪儿。
// ---------------------------------------------------------------------------
bool keyIsHot(const char* tex)
{
	if (tex == NULL) return false;

	// 一个一个比对，别用 strstr —— "m_k_l" 会误命中 "m_k_lb"
	// 击球键固定是 J / K / L（打左 / 中 / 右），加上走位和功能键要亮
	static const char* hot[] = {
		"m_k_w", "m_k_a", "m_k_s", "m_k_d",						// 移动
		"m_k_j", "m_k_k", "m_k_l",								// 击球：左 / 中 / 右（发球同理）
		"m_k_space",											// 释放道具 / 球馆里选台
		"m_k_enter", "m_k_esc", "m_k_tab",						// 开局 / 退出 / 回菜单
		"m_k_f1", "m_k_f2", "m_k_f12"							// 判定框 / 帧率 / 截图
	};
	for (int i = 0; i < (int)(sizeof(hot) / sizeof(hot[0])); i++) {
		if (strcmp(hot[i], tex) == 0) return true;
	}
	return false;
}
void drawKeyCap(float ox, float oy, float unit, float kw,
	float x, float y, float w, float h, const char* tex, float textK)
{
	float px = ox + x * unit;
	float py = oy + y * unit;
	float cw = w * unit - (unit - kw);		// w 个单位宽 → 实际像素宽
	float ch = h * unit - (unit - kw);
	bool hot = keyIsHot(tex);

	// 键帽底：热键偏蓝绿，普通键压暗
	hudSetAdditive(false);
	if (hot) hudDrawRect(px, py, cw, ch, 0.11f, 0.36f, 0.48f, 0.96f);
	else     hudDrawRect(px, py, cw, ch, 0.09f, 0.11f, 0.15f, 0.92f);

	// 边框：热键亮青，普通键灰
	float b = 1.5f;
	float br = hot ? 0.35f : 0.24f;
	float bg = hot ? 0.92f : 0.28f;
	float bb = hot ? 1.00f : 0.34f;
	hudDrawRect(px, py, cw, b, br, bg, bb, 0.95f);
	hudDrawRect(px, py + ch - b, cw, b, br, bg, bb, 0.95f);
	hudDrawRect(px, py, b, ch, br, bg, bb, 0.95f);
	hudDrawRect(px + cw - b, py, b, ch, br, bg, bb, 0.95f);

	// 键面文字：太长就按比例压扁，保证不出键帽
	if (tex != NULL) {
		float th = ch * textK;
		float tw = hudWidth(tex, th);
		float maxw = cw - 8.0f;
		if (tw > maxw && tw > 0.0f) {
			th *= maxw / tw;
			tw = maxw;
		}
		hudSetAdditive(true);
		drawHudImage(tex, px + (cw - tw) * 0.5f, py + (ch - th) * 0.5f, th);
	}
}
// 整块键盘（不含方向键右侧留白），单位坐标范围 x∈[0,18.6]、y∈[0,5]
void drawKeyMap(float ox, float oy, float kw)
{
	float gap = kw * 0.10f;
	float unit = kw + gap;

	// ---- 第 0 行：Esc + F1~F12（半高）----
	drawKeyCap(ox, oy, unit, kw, 0.00f, 0.00f, 1.00f, 0.62f, "m_k_esc", 0.46f);
	for (int i = 1; i <= 12; i++) {
		char nm[16];
		sprintf(nm, "m_k_f%d", i);
		drawKeyCap(ox, oy, unit, kw, 1.40f + (i - 1) * 1.05f, 0.00f, 1.00f, 0.62f, nm, 0.54f);
	}

	// ---- 第 1 行：Tab + QWERTYUIOP + [ ] \ ----
	drawKeyCap(ox, oy, unit, kw, 0.00f, 1.00f, 1.50f, 1.00f, "m_k_tab", 0.38f);
	static const char* r1[10] = {
		"m_k_q", "m_k_w", "m_k_e", "m_k_r", "m_k_t",
		"m_k_y", "m_k_u", "m_k_i", "m_k_o", "m_k_p"
	};
	for (int i = 0; i < 10; i++) {
		drawKeyCap(ox, oy, unit, kw, 1.60f + i, 1.00f, 1.00f, 1.00f, r1[i], 0.62f);
	}
	drawKeyCap(ox, oy, unit, kw, 11.60f, 1.00f, 1.00f, 1.00f, "m_k_lb", 0.62f);
	drawKeyCap(ox, oy, unit, kw, 12.60f, 1.00f, 1.00f, 1.00f, "m_k_rb", 0.62f);
	drawKeyCap(ox, oy, unit, kw, 13.60f, 1.00f, 1.40f, 1.00f, "m_k_bslash", 0.62f);

	// ---- 第 2 行：Caps + ASDFGHJKL + ; ' + Enter ----
	drawKeyCap(ox, oy, unit, kw, 0.00f, 2.00f, 1.75f, 1.00f, "m_k_caps", 0.36f);
	static const char* r2[9] = {
		"m_k_a", "m_k_s", "m_k_d", "m_k_f", "m_k_g",
		"m_k_h", "m_k_j", "m_k_k", "m_k_l"
	};
	for (int i = 0; i < 9; i++) {
		drawKeyCap(ox, oy, unit, kw, 1.85f + i, 2.00f, 1.00f, 1.00f, r2[i], 0.62f);
	}
	drawKeyCap(ox, oy, unit, kw, 10.85f, 2.00f, 1.00f, 1.00f, "m_k_semi", 0.62f);
	drawKeyCap(ox, oy, unit, kw, 11.85f, 2.00f, 1.00f, 1.00f, "m_k_quote", 0.62f);
	drawKeyCap(ox, oy, unit, kw, 12.85f, 2.00f, 2.15f, 1.00f, "m_k_enter", 0.38f);

	// ---- 第 3 行：Shift + ZXCVBNM + , . + / + Shift ----
	drawKeyCap(ox, oy, unit, kw, 0.00f, 3.00f, 2.15f, 1.00f, "m_k_shift", 0.38f);
	static const char* r3[7] = {
		"m_k_z", "m_k_x", "m_k_c", "m_k_v", "m_k_b", "m_k_n", "m_k_m"
	};
	for (int i = 0; i < 7; i++) {
		drawKeyCap(ox, oy, unit, kw, 2.25f + i, 3.00f, 1.00f, 1.00f, r3[i], 0.62f);
	}
	drawKeyCap(ox, oy, unit, kw, 9.25f, 3.00f, 1.00f, 1.00f, "m_k_comma", 0.62f);
	drawKeyCap(ox, oy, unit, kw, 10.25f, 3.00f, 1.00f, 1.00f, "m_k_dot", 0.62f);
	drawKeyCap(ox, oy, unit, kw, 11.25f, 3.00f, 1.00f, 1.00f, "m_k_slash", 0.62f);
	drawKeyCap(ox, oy, unit, kw, 12.25f, 3.00f, 2.75f, 1.00f, "m_k_shift", 0.38f);

	// ---- 第 4 行：Ctrl Alt Space Alt Ctrl ----
	drawKeyCap(ox, oy, unit, kw, 1.60f, 4.00f, 1.30f, 1.00f, "m_k_ctrl", 0.38f);
	drawKeyCap(ox, oy, unit, kw, 2.90f, 4.00f, 1.30f, 1.00f, "m_k_alt", 0.38f);
	drawKeyCap(ox, oy, unit, kw, 4.20f, 4.00f, 6.20f, 1.00f, "m_k_space", 0.48f);
	drawKeyCap(ox, oy, unit, kw, 10.40f, 4.00f, 1.30f, 1.00f, "m_k_alt", 0.38f);
	drawKeyCap(ox, oy, unit, kw, 11.70f, 4.00f, 1.30f, 1.00f, "m_k_ctrl", 0.38f);

	// ---- 右下角方向键：↑ 上面，← ↓ → 下面 ----
	drawKeyCap(ox, oy, unit, kw, 15.60f, 3.00f, 1.00f, 1.00f, "m_k_up", 0.54f);
	drawKeyCap(ox, oy, unit, kw, 15.60f, 4.00f, 1.00f, 1.00f, "m_k_left", 0.54f);
	drawKeyCap(ox, oy, unit, kw, 16.60f, 4.00f, 1.00f, 1.00f, "m_k_down", 0.54f);
	drawKeyCap(ox, oy, unit, kw, 17.60f, 4.00f, 1.00f, 1.00f, "m_k_right", 0.54f);
}
// ---------------------------------------------------------------------------
// 画「操作说明」面板（点右上角「?」弹出来）
// 版式：上面一整块键盘示意图（用得到的键亮起来），下面五行文字补上每个键的含义。
// 键盘是程序画的（不是贴图），所以窗口缩放时键帽、字号一起等比变化。
// ---------------------------------------------------------------------------
void drawHelpPanel()
{
	float W = menuVW();
	float H = MENU_VH;

	static const char* rows[5] = { "m_hkE", "m_hkF", "m_hkG", "m_hkH", "m_hkI" };
	int rowCount = 5;
	// 字号随窗口微微放大（1080 全屏看着不费劲），上限 1.15 倍免得撑出面板
	float hs = H / 640.0f;
	if (hs < 1.0f) hs = 1.0f;
	if (hs > 1.15f) hs = 1.15f;

	float rowH = 23.0f * hs;
	float lineH = rowH + 11.0f * hs;
	float titleH = 34.0f * hs;

	// 面板宽：键盘一共 18.6 个单位宽，一并算进去
	float maxTextW = 0.0f;
	for (int i = 0; i < rowCount; i++) {
		float w = hudWidth(rows[i], rowH);
		if (w > maxTextW) maxTextW = w;
	}
	float tw = hudWidth("m_help_title", titleH);
	if (tw > maxTextW) maxTextW = tw;

	float pw = maxTextW + 90.0f;
	if (pw < 780.0f) pw = 780.0f;			// 键盘至少要有这么宽才画得开
	if (pw > 980.0f) pw = 980.0f;
	if (pw > W * 0.92f) pw = W * 0.92f;

	// 面板高度按「内容真实高度」算，不再跟着菜单面板走：
	// 菜单面板为了不挡场地已经缩到 400 高，而键盘 + 五行说明要 450 多，
	// 跟着它走文字就会顶出边框（第 37 轮出图时发现的）。
	float unit = (pw - 60.0f) / 19.0f;
	float kw = unit * 0.90f;					// 键宽，剩下 10% 当缝
	float gap = unit - kw;
	float kmapH = 5.0f * unit;

	// 底部还要放一颗「新手教程」按钮：想重练的人不用再翻到设置页去找
	float btnH = 34.0f * hs;
	float btnW = 170.0f * hs;

	float contentH = titleH + 14.0f + kmapH + 18.0f + (float)rowCount * lineH + 12.0f + btnH;
	float ph = contentH + 40.0f;
	if (ph > H * 0.94f) ph = H * 0.94f;
	float px = (W - pw) * 0.5f;
	float py = (H - ph) * 0.5f;

	float startY = py + (ph - contentH) * 0.5f;
	if (startY < py + 8.0f) startY = py + 8.0f;

	// 整屏再压一层，把底下的菜单压暗
	hudSetAdditive(false);
	hudDrawRect(0.0f, 0.0f, W, H, 0.0f, 0.0f, 0.0f, 0.86f);

	// 面板底 + 边框
	hudDrawRect(px, py, pw, ph, 0.07f, 0.09f, 0.13f, 0.97f);
	float b = 2.0f;
	hudDrawRect(px, py, pw, b, 0.40f, 0.72f, 0.88f, 0.95f);
	hudDrawRect(px, py + ph - b, pw, b, 0.40f, 0.72f, 0.88f, 0.95f);
	hudDrawRect(px, py, b, ph, 0.40f, 0.72f, 0.88f, 0.95f);
	hudDrawRect(px + pw - b, py, b, ph, 0.40f, 0.72f, 0.88f, 0.95f);

	// 标题居中
	hudSetAdditive(true);
	if (tw > pw - 40.0f) tw = pw - 40.0f;
	drawHudImage("m_help_title", px + (pw - tw) * 0.5f, startY, titleH);

	// 键盘（左右居中；整块宽 18.6 个单位）
	float mapW = 18.6f * unit - gap;
	drawKeyMap(px + (pw - mapW) * 0.5f, startY + titleH + 14.0f, kw);

	// 五行补充说明（在键盘下面，居中排）
	float y = startY + titleH + 14.0f + kmapH + 16.0f;
	for (int i = 0; i < rowCount; i++) {
		float h = rowH;
		float w = hudWidth(rows[i], h);
		float limit = pw - 40.0f;
		if (w > limit && w > 0.0f) {
			h *= limit / w;
			w = limit;
		}
		hudSetAdditive(true);
		drawHudImage(rows[i], px + (pw - w) * 0.5f, y, h);
		y += lineH;
	}

	// 底部：新手教程入口（点一下就从第一步开始重练，不用先去设置页）
	float bw = btnW;
	if (bw > pw - 80.0f) bw = pw - 80.0f;
	helpTutBtn.x = px + (pw - bw) * 0.5f;
	helpTutBtn.y = y + 4.0f;
	helpTutBtn.w = bw;
	helpTutBtn.h = btnH;
	drawButton(helpTutBtn, "m_tut_btn", 22.0f * hs, false);
}
// ---------------------------------------------------------------------------
// 画 IP 字符串：HUD 只有数字贴图，所以数字用贴图、小数点用一个小方块
// 参数：s —— const char*，例如 "192.168.1.5"
//       x / y —— float，左上角；h —— float，字高
// 返回：float，这段文字占的宽度
// ---------------------------------------------------------------------------
float drawIPText(const char* s, float x, float y, float h)
{
	float cur = x;
	for (const char* p = s; *p != '\0'; ++p) {
		if (*p >= '0' && *p <= '9') {
			int d = *p - '0';
			hudSetAdditive(true);
			drawHudNumber(d, cur, y, h);
			cur += hudNumberWidth(d, h) - 6.0f;	// 数字贴图自带一点留白，这里往回减一点更紧
		}
		else if (*p == '.') {
			float dot = h * 0.16f;
			hudSetAdditive(false);
			hudDrawRect(cur + 2.0f, y + h - dot - 2.0f, dot, dot, 0.85f, 0.92f, 1.0f, 0.95f);
			hudSetAdditive(true);
			cur += dot + 9.0f;
		}
	}
	return cur - x;
}
// ---------------------------------------------------------------------------
// 只量宽度不画：地址框要按框宽自动缩字号（cpolar 那种域名二十多个字符，硬画会溢出去）
// 参数：s —— const char*，要量的串；h —— float，字高
// 返回：float，这串按字高 h 画出来会有多宽
// ---------------------------------------------------------------------------
float measureGlyphText(const char* s, float h)
{
	char name[16];
	float cur = 0.0f;
	for (const char* p = s; *p != '\0'; ++p) {
		char c = *p;
		if (c >= '0' && c <= '9')           snprintf(name, sizeof(name), "s_d%c", c);
		else if (c >= 'A' && c <= 'Z')      snprintf(name, sizeof(name), "s_%c", (char)(c - 'A' + 'a'));
		else if (c >= 'a' && c <= 'z')      snprintf(name, sizeof(name), "sl_%c", c);
		else if (c == '.')                  snprintf(name, sizeof(name), "s_dot");
		else if (c == ':')                  snprintf(name, sizeof(name), "s_colon");
		else if (c == '-')                  snprintf(name, sizeof(name), "s_dash");
		else continue;
		float w = hudWidth(name, h);
		if (c >= '0' && c <= '9') w -= h * 0.10f;		// 数字贴图自带留白，收紧一点才像个数字串
		else if (c == '.')        w -= h * 0.04f;
		cur += w + h * 0.04f;
	}
	return cur;
}
// ---------------------------------------------------------------------------
// 画一串「地址/房间号」字符：数字 + 字母 + . : -
//   为什么要单独一套：HUD 只有数字贴图（d0..d9），地址里有字母和点、冒号，
//   而房间号是 6 位「字母+数字」。这里用 s_* / sl_* 那批 -Alpha 贴图（白笔画、透明底），
//   用普通 alpha 混合画，压在深色输入框上也清楚。
// 参数：s —— const char*，要画的串
//       x / y —— float，左上角；h —— float，字高
//       keepCase —— bool，true = 保留大小写（地址框：域名本来就是小写，照原样画）；
//                   false = 小写一律转大写（房间号，口头报号看大写不容易错）
// 返回：float，整串占的宽度
// ---------------------------------------------------------------------------
float drawGlyphText(const char* s, float x, float y, float h, bool keepCase)
{
	char name[16];
	float cur = x;
	hudSetAdditive(false);
	for (const char* p = s; *p != '\0'; ++p) {
		char c = *p;
		if (!keepCase && c >= 'a' && c <= 'z') c = (char)(c - 'a' + 'A');
		if (c >= '0' && c <= '9')           snprintf(name, sizeof(name), "s_d%c", c);
		else if (c >= 'A' && c <= 'Z')      snprintf(name, sizeof(name), "s_%c", (char)(c - 'A' + 'a'));
		else if (c >= 'a' && c <= 'z')      snprintf(name, sizeof(name), "sl_%c", c);
		else if (c == '.')                  snprintf(name, sizeof(name), "s_dot");
		else if (c == ':')                  snprintf(name, sizeof(name), "s_colon");
		else if (c == '-')                  snprintf(name, sizeof(name), "s_dash");
		else continue;											// 不认识的字符直接跳过，别画出方块
		drawHudImage(name, cur, y, h);
		float w = hudWidth(name, h);
		if (c >= '0' && c <= '9') w -= h * 0.10f;		// 同 measureGlyphText，数字收紧
		else if (c == '.')        w -= h * 0.04f;
		cur += w + h * 0.04f;
	}
	return cur - x;
}
// 对外暴露给 main.cpp 的球馆 HUD（玩家列表 / 昵称）用
float menuGlyphWidth(const char* s, float h)
{
	return measureGlyphText(s, h);
}
float menuDrawGlyph(const char* s, float x, float y, float h, bool keepCase)
{
	return drawGlyphText(s, x, y, h, keepCase);
}
// 深色输入框：底 + 边框（编辑态是青色边框）+ 光标
// 参数：r     —— const Rect&，框的位置
//       focus —— bool，true = 正在编辑（边框变亮、画闪烁光标）
//       text  —— const char*，框里的内容
//       fresh —— bool，true = 下一笔会整体替换（光标贴最左边）
//       keepCase —— bool，true = 地址框（保留小写），false = 房间号（转大写）
//       placeholderTex —— const char*，空内容时的灰底提示贴图（可为 NULL）
void drawInputBox(const Rect& r, bool focus, const char* text, bool fresh, bool keepCase,
	const char* placeholderTex)
{
	hudSetAdditive(false);
	hudDrawRect(r.x, r.y, r.w, r.h, 0.10f, 0.13f, 0.18f, 0.95f);

	float bb = 2.0f;
	float cr = focus ? 0.45f : 0.32f, cg = focus ? 0.85f : 0.60f, cb = focus ? 0.95f : 0.75f;
	hudDrawRect(r.x, r.y, r.w, bb, cr, cg, cb, 0.95f);
	hudDrawRect(r.x, r.y + r.h - bb, r.w, bb, cr, cg, cb, 0.95f);
	hudDrawRect(r.x, r.y, bb, r.h, cr, cg, cb, 0.95f);
	hudDrawRect(r.x + r.w - bb, r.y, bb, r.h, cr, cg, cb, 0.95f);

	float gh = r.h - 14.0f;
	// 内容太长就整串等比缩字，保证始终留在框里（长域名常见）
	float avail = r.w - 28.0f;
	float need = measureGlyphText(text, gh);
	if (need > avail && need > 1.0f) gh *= avail / need;
	if (text[0] == '\0' && placeholderTex != NULL) {
		float ph = r.h - 18.0f;
		float pw2 = hudWidth(placeholderTex, ph);
		if (pw2 > avail && pw2 > 0.0f) ph *= avail / pw2;
		hudSetAdditive(true);
		drawHudImage(placeholderTex, r.x + 14.0f, r.y + (r.h - ph) * 0.5f, ph);
		hudSetAdditive(false);
	}
	float tw = drawGlyphText(text, r.x + 14.0f, r.y + (r.h - gh) * 0.5f, gh, keepCase);

	if (focus && fmod(srvCursorT, 1.0f) < 0.62f) {
		float cxp = r.x + 14.0f + (fresh ? 0.0f : tw) + 2.0f;
		hudSetAdditive(false);
		hudDrawRect(cxp, r.y + 8.0f, 2.0f, r.h - 16.0f, 0.70f, 0.92f, 1.0f, 0.90f);
	}
}
// 第 idx 个表情头像的 HUD 贴图名。'@' 前缀让 Hud 去 assets/avatars/ 下找，
// 和贴在小人脸上的那张 PNG 是同一个文件，改一版脸两处一起变。
// 参数：idx —— int，头像序号（0..AVATAR_COUNT-1，越界自动取模）
// 返回：const char*，形如 "@avatars/av3"
const char* avatarTexName(int idx)
{
	static char buf[64];
	int n = AVATAR_COUNT > 0 ? AVATAR_COUNT : 1;
	int i = idx % n;
	if (i < 0) i += n;
	snprintf(buf, sizeof(buf), "@avatars/av%d", i);
	return buf;
}
// 在色板里找当前颜色是第几格（找不到就返回 0，画面上就显示成第一格被选中）
// 参数：pal —— const glm::vec3*，色板首地址；count —— int，色板长度；c —— const glm::vec3&，要比的颜色
// 返回：int，命中的下标
int swatchIndexOf(const glm::vec3* pal, int count, const glm::vec3& c)
{
	for (int i = 0; i < count; i++) {
		if (std::fabs(pal[i].r - c.r) < 0.004f &&
			std::fabs(pal[i].g - c.g) < 0.004f &&
			std::fabs(pal[i].b - c.b) < 0.004f) return i;
	}
	return 0;
}
// ---------------------------------------------------------------------------
// 左上角「我的头像」+ 一颗球绕着头像转圈
//   · 头像 = 玩家在外观页选的那张黄脸，透明底直接贴
//   · 球   = lookLocal.ball 染色的 m_ball 白球贴图（加色混合）
//   · 拖尾 = 球后面 4 颗越来越暗的球，颜色是 lookLocal.trail
//   · 绕圈 = 球沿椭圆轨道绕头像中心转（横向比纵向圆一点，像球贴着球台绕人转，
//            而不是上下点头）。转到上半圈时球在头像背后、会被挡住，
//            所以画法是「先画后半球 → 画头像 → 再画前半球」，
//            靠这个遮挡顺序做出「绕过去」的立体感。
// 位置固定用虚拟画布坐标，所以窗口放大缩小它跟着一起变。
// ---------------------------------------------------------------------------
void drawPlayerBadge()
{
	float x = BADGE_X, y = BADGE_Y, s = BADGE_S;

	// 头像中心 + 椭圆轨道半径（rx 略大于 ry）
	// 半径要略大于头像半径（s/2）:球才是在「绕着」脸转，而不是压在脸上；
	// 但左上角离屏幕边只有 22px、离顶只有 18px，所以 rx/ry 不能太大，否则球会被切掉
	float cx = x + s * 0.5f;
	float cy = y + s * 0.5f;
	float rx = s * 0.58f;
	float ry = s * 0.54f;

	// 转一圈 3.2 秒
	float t = (float)(fmod(glfwGetTime(), 3.2) / 3.2);
	float a0 = t * 6.2831853f;

	float bs = s * 0.24f;						// 球本身的大小

	// 采样 5 个点：k=0 是球，k=1..4 是后面的拖尾
	// sinA > 0 表示在头像前方（屏幕下方），< 0 表示绕到了头像后面
	struct Dot { float bx, by, size, lum, sinA; };
	Dot dot[5];
	for (int k = 0; k <= 4; k++) {
		float a = a0 - (float)k * 0.42f;		// 拖尾落后 0.42 弧度一格
		float sa = sinf(a), ca = cosf(a);
		float sz = (k == 0) ? bs : bs * (1.0f - 0.13f * (float)k);
		// 转到前方时略大略亮，转到后方略小，透视感全靠这个
		float depth = 0.90f + 0.10f * sa;
		dot[k].size = sz * depth;
		dot[k].bx = cx + rx * ca - dot[k].size * 0.5f;
		dot[k].by = cy + ry * sa - dot[k].size * 0.5f;
		dot[k].sinA = sa;
		dot[k].lum = (k == 0) ? 1.25f : (0.10f + 0.55f * (1.0f - (float)k / 4.0f));
	}

	// back=true 只画绕到头像后面那半，false 只画前面那半
	auto paint = [&](bool back) {
		hudSetAdditive(true);
		for (int k = 4; k >= 0; k--) {
			if ((dot[k].sinA < 0.0f) != back) continue;
			glm::vec3 c = (k == 0) ? lookLocal.ball : lookLocal.trail;
			c *= dot[k].lum;
			drawHudImageColored("m_ball", dot[k].bx, dot[k].by, dot[k].size, c.r, c.g, c.b);
		}
	};

	paint(true);

	// 头像本体（圆外是透明的，用普通 alpha 混合才透得过去）
	hudSetAdditive(false);
	drawHudImage(avatarTexName(lookLocal.avatar), x, y, s);

	paint(false);
}
// 联机大厅球台面板：可以邀请的玩家（没在打球 / 没在 AI 对练）
int inviteCandidates(uint32_t out[5])
{
	int n = 0;
	for (int i = 0; i < 5 && n < 5; i++) {
		uint32_t id = 0;
		glm::vec3 pos(0.0f), body(0.0f);
		float yaw = 0.0f;
		bool busy = false, ai = false;
		int bt = -1;
		if (!lanLobbyPeerAt(i, id, pos, yaw, body, busy, bt, ai)) break;
		if (busy) continue;
		out[n++] = id;
	}
	return n;
}
uint32_t selectedInviteTarget()
{
	// 0 = 公开邀请（任意空闲玩家都可以接受），也是默认选项
	if (inviteTargetId == 0) return 0;
	uint32_t cands[5];
	int n = inviteCandidates(cands);
	for (int i = 0; i < n; i++) {
		if (cands[i] == inviteTargetId) return inviteTargetId;
	}
	inviteTargetId = 0;			// 之前选的人已经忙了/离开了 → 回到公开邀请
	return 0;
}
