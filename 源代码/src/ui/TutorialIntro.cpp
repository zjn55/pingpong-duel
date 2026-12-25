// ===========================================================================
// ui/TutorialIntro.cpp —— 新手教程·开场对话（第一次进游戏时压在主菜单上的小弹窗）
//   对外见 Tutorial.h：tutorialIntroShow / Active / Draw / Click / Key
// ===========================================================================
#include "Angel.h"
#include "Hud.h"
#include "Tutorial.h"
#include "../core/Globals.h"

// ---------------------------------------------------------------------------
// 开场对话（挂主菜单最上层）：状态与按钮矩形
// ---------------------------------------------------------------------------
static bool introOn = false;

// 虚拟画布坐标（与 Menu.cpp 的 menuVW 同口径）
struct DRect
{
	float x, y, w, h;
	bool has(double px, double py) const
	{
		return px >= x && px <= x + w && py >= y && py <= y + h;
	}
};
static DRect dlgGo;
static DRect dlgLater;

static const float MENU_VH = 640.0f;

// 虚拟画布宽度（和 Menu.cpp 的 menuVW 一致）
static float vwOf()
{
	float H = (float)HEIGHT;
	if (H < 1.0f) return 1000.0f;
	float vw = 640.0f * (float)WIDTH / H;
	if (vw < 640.0f) vw = 640.0f;
	return vw;
}

// ---------------------------------------------------------------------------
// 开场对话
// ---------------------------------------------------------------------------
void tutorialIntroShow()
{
	introOn = true;
}

bool tutorialIntroActive()
{
	return introOn;
}

void tutorialIntroDraw()
{
	if (!introOn) return;

	float vw = vwOf();
	float vh = MENU_VH;

	float pw = 470.0f;
	float ph = 236.0f;
	float px = (vw - pw) * 0.5f;
	float py = (vh - ph) * 0.5f + 24.0f;

	hudBegin2DVirtual(vw, vh);
	hudSetAdditive(false);

	// 再压一层暗罩，让主菜单退到后面，注意力落在对话上
	hudDrawRect(0.0f, 0.0f, vw, vh, 0.02f, 0.02f, 0.04f, 0.38f);

	// 面板
	hudDrawRect(px, py, pw, ph, 0.05f, 0.07f, 0.10f, 0.94f);
	float b = 2.0f;
	hudDrawRect(px, py, pw, b, 0.35f, 0.88f, 1.00f, 0.90f);
	hudDrawRect(px, py + ph - b, pw, b, 0.35f, 0.88f, 1.00f, 0.90f);
	hudDrawRect(px, py, b, ph, 0.35f, 0.88f, 1.00f, 0.60f);
	hudDrawRect(px + pw - b, py, b, ph, 0.35f, 0.88f, 1.00f, 0.60f);

	hudSetAdditive(true);

	// 标题 + 两行正文
	{
		float h = 30.0f;
		float w = hudWidth("m_tut_dlg_title", h);
		drawHudImage("m_tut_dlg_title", px + (pw - w) * 0.5f, py + 22.0f, h);
	}
	{
		float h = 22.0f;
		float w = hudWidth("m_tut_dlg_l1", h);
		drawHudImage("m_tut_dlg_l1", px + (pw - w) * 0.5f, py + 70.0f, h);
		w = hudWidth("m_tut_dlg_l2", h);
		drawHudImage("m_tut_dlg_l2", px + (pw - w) * 0.5f, py + 100.0f, h);
		w = hudWidth("m_tut_dlg_l3", 19.0f);
		drawHudImage("m_tut_dlg_l3", px + (pw - w) * 0.5f, py + 132.0f, 19.0f);
	}

	// 主按钮：开始教程
	dlgGo.x = px + pw * 0.5f - 92.0f;
	dlgGo.y = py + ph - 62.0f;
	dlgGo.w = 184.0f;
	dlgGo.h = 40.0f;
	hudSetAdditive(false);
	hudDrawRect(dlgGo.x, dlgGo.y, dlgGo.w, dlgGo.h, 0.10f, 0.36f, 0.42f, 0.95f);
	hudDrawRect(dlgGo.x, dlgGo.y, dlgGo.w, 2.0f, 0.45f, 0.95f, 1.00f, 0.95f);
	hudDrawRect(dlgGo.x, dlgGo.y + dlgGo.h - 2.0f, dlgGo.w, 2.0f, 0.45f, 0.95f, 1.00f, 0.95f);
	hudSetAdditive(true);
	{
		float h = 22.0f;
		float w = hudWidth("m_tut_dlg_go", h);
		drawHudImage("m_tut_dlg_go", dlgGo.x + (dlgGo.w - w) * 0.5f, dlgGo.y + (dlgGo.h - h) * 0.5f + 1.0f, h);
	}

	// 次按钮：先去打（很小，放右下）
	dlgLater.x = px + pw - 96.0f;
	dlgLater.y = py + ph - 30.0f;
	dlgLater.w = 78.0f;
	dlgLater.h = 22.0f;
	{
		float h = 16.0f;
		float w = hudWidth("m_tut_dlg_later", h);
		drawHudImage("m_tut_dlg_later", dlgLater.x + (dlgLater.w - w) * 0.5f, dlgLater.y + 3.0f, h);
	}

	hudEnd2D();
}

bool tutorialIntroClick(double x, double y)
{
	if (!introOn) return false;

	double px = x * (double)MENU_VH / (double)HEIGHT;
	double py = y * (double)MENU_VH / (double)HEIGHT;

	if (dlgGo.has(px, py)) {
		introOn = false;
		tutorialStart();
		return true;
	}
	if (dlgLater.has(px, py)) {
		introOn = false;
		return true;
	}
	return true;			// 点在对话层上就别让菜单再吃这次点击
}

bool tutorialIntroKey(int key)
{
	if (!introOn) return false;

	if (key == GLFW_KEY_ENTER || key == GLFW_KEY_KP_ENTER || key == GLFW_KEY_SPACE) {
		introOn = false;
		tutorialStart();
		return true;
	}
	if (key == GLFW_KEY_ESCAPE) {
		introOn = false;		// 关掉对话，留在菜单（下次启动还会弹）
		return true;
	}
	return true;				// 对话开着的时候，其它键一律不往下传
}
