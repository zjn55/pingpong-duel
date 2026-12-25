// ===========================================================================
// ui/HudInternal.h —— HUD 模块「内部」共享头（只给 ui/Hud*.cpp 用，不对外）
//
// 原 ui/Hud.cpp 拆成 HudGfx / HudMatch 后共用的一套私有状态与内部函数：
//   · 贴图缓存 hudCache、2D 四边形 hudVao / hudVbo（定义在 HudGfx.cpp）
//   · HudGfx.cpp 里给同模块其他文件用的几个内部画法
// 真正的对外接口仍然只由 ui/Hud.h 声明。
// ===========================================================================
#pragma once
#include "Angel.h"
#include "Hud.h"
#include "../core/Globals.h"
#include <glm/glm.hpp>
#include <map>
#include <string>

struct HudTex
{
	GLuint tex;		// 纹理句柄，0 表示没加载成功
	int w;			// 原始像素宽
	int h;			// 原始像素高

	HudTex() : tex(0), w(1), h(1) {}
};

extern std::map<std::string, HudTex> hudCache;	// 已经加载过的 HUD 贴图
extern GLuint hudVao;							// HUD 专用四边形
extern GLuint hudVbo;
extern int hudVertexCount;

HudTex& hudTex(const std::string& name);
void ensureHudQuad();
std::string hudDigitName(int d);
void drawHudImageTinted(const std::string& name, float left, float top, float height, float tint);
void drawHudImageAlpha(const char* name, float left, float top, float height, float r, float g, float b, float a);
void hudDrawCircle(float cx, float cy, float r, float cr, float cg, float cb, float ca);

// ---- ui/HudItems.cpp：道具 / 猜球 / 选道具浮层（HudMatch.cpp 的 drawHud 调用）----
const char* itemTexName(int kind);
void drawCoinHud(float cx, float hs);
void drawItemPickHud(float cx, float hs);
void drawItemBadge(float hs);
void drawItemEffects(float hs);
