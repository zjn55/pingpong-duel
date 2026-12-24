#pragma once
// ===========================================================================
// ui/Hud.h —— 屏幕 2D 层（中文贴图 + 纯色矩形 + 正交投影）
//
// 中文没法直接画，做法是：gen_ui.ps1 预先把文字渲染成「白字黑底」PNG，
// 运行时用加色混合（GL_ONE, GL_ONE）叠在场景上，黑底自然隐形。
// 菜单面板那种半透明底色则用 hudDrawRect() 画纯色方块（普通 alpha 混合）。
//
// 对外接口：
//   hudInit()              预加载几张常用贴图（可选，懒加载也能跑）
//   drawHud()              比赛/空闲页的提示（display() 末尾调用）
//   hudBegin2D()/hudEnd2D() 自己画 2D 内容时，先 begin 再 end
//   hudSetAdditive(bool)   切换「加色混合」和「普通半透明混合」
//   hudDrawRect(...)       画一个纯色矩形（面板、按钮底）
//   drawHudImage/...       贴一张文字图片
// ===========================================================================

#include <string>

void hudInit();
void drawHud();

// ---- 2D 绘制基础（菜单模块也用这套）----
void hudBegin2D();			// 切到像素正交投影 + 开混合 + 关深度测试
void hudBegin2DVirtual(float vw, float vh);	// 用「虚拟画布」投影（菜单按 640 高设计，随窗口缩放）
void hudEnd2D();			// 复原（重新开深度测试、关混合）
void hudSetAdditive(bool on);	// true = 加色（文字），false = 普通 alpha（面板）
void hudDrawRect(float left, float top, float w, float h,
	float r, float g, float b, float a);

float hudWidth(const std::string& name, float height);			// 按高度算显示宽度
void drawHudImage(const std::string& name, float left, float top, float height);
void drawHudCenter(const std::string& name, float cx, float top, float height);
float hudNumberWidth(int value, float height);
float drawHudNumber(int value, float left, float top, float height);

// ---- 带颜色 / 带发光的画法 ----
// drawHudImageColored：给白字贴图染色（r/g/b 0~1），用于青色的相持数字、分色的得分提示
void drawHudImageColored(const std::string& name, float left, float top, float height,
	float r, float g, float b);
float drawHudNumberColored(int value, float left, float top, float height,
	float r, float g, float b);
// drawHudNumberSolid：不透明彩色数字（普通 alpha 混合 + 贴图 alpha）。
// 压在火焰这类亮背景上用，避免加色混合把字加到过白。
float drawHudNumberSolid(int value, float left, float top, float height,
	float r, float g, float b, float a);
// drawGlowText：居中 + 同色外发光的大字（得分 / 发球得分 / 本局结束）
void drawGlowText(const char* name, float cx, float cy, float h,
	float r, float g, float b, float glow);
// drawMatchBar：顶部一条「局 1:0 ｜ 我方 3:2 对方」
void drawMatchBar(float cx, float cy, float hs);
// 甜区圆环与甜区命中光环（世界空间 3D，由 display() 在场景绘制后调用）
void shotDraw3D();
// drawHudTextSolid：居中 + 深色描边 + 实心彩色字。
// 得分提示专用：加色发光压在亮球台上会整片发白，换成「描边 + 实心」才清楚。
void drawHudTextSolid(const char* name, float cx, float cy, float h,
	float r, float g, float b);
// drawServeBar：发球时限进度条（条里写着到谁发球，超时不发球判这一分输）
void drawServeBar(float cx, float cy, float hs);

// drawRematchOverlay：联机赛末「再来一局」的商量浮层（自己 begin/end 2D 层）
// 参数：kind —— int，0 不画 / 1 我在等对方 / 2 对方在问我 / 3 对方拒绝了 / 4 对方离开了
//       t    —— float，这个状态已经持续了多少秒（用来画「等对方」的倒计时条）
void drawRematchOverlay(int kind, float t);

// ---- 比分 / 大比分 ----
void drawScoreLine(float cx, float top, float height);		// 本局小分：你 X : Y AI
void drawRoundLine(float cx, float top, float height);		// 大比分一行：局 X : Y
void drawRoundPair(float cx, float top, float height);		// 只有两个数字：X : Y
// 道具赛卡片选道具：鼠标点中哪张卡（0 左 / 1 中 / 2 右，没点中 -1）
int itemPickHitCard(float mx, float my);
// 开局猜球：鼠标点中左/右哪张可见卡片（0 左 / 1 右；没点中 -1）
int coinHudHitCard(float mx, float my);