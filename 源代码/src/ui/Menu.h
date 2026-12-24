#pragma once
// ===========================================================================
// ui/Menu.h —— 主菜单（单机 / 联机 / 设置）
//
// 菜单本身不画 3D 场景，它只是在 HUD 层上叠几个矩形按钮 + 预渲染文字贴图，
// 所以需要 ui/Hud.h 提供的那套 2D 画法（正交投影 + 贴图 / 纯色矩形）。
//
// 状态：
//   menuPage == MP_NONE      不在菜单里（比赛中）
//   MP_MAIN                  主菜单：单机 / 联机 / 设置
//   MP_DIFFICULTY            选 AI 强度（入门 / 简单 / 普通 / 困难 / 大师）
//   MP_NET                   联机（建立房间 / 加入房间）
//   MP_LAN_JOIN              联机大厅入口（自动发现 / 输入对方 IP 直连）
//   MP_LOOKS                 外观（头像 / 球色 / 拖尾色）
//
// 对外接口：
//   menuOpen()                回到主菜单（gameState 置 GS_MENU）
//   menuUpdate(dt, mx, my)    每帧推进（悬浮高亮 + 提示条倒计时）
//   menuDraw()                画菜单（在 drawHud() 之后调用）
//   menuClick(x, y)           鼠标左键，返回 true = 点到了菜单
//   menuKey(key)              键盘，返回 true = 这个键被菜单吃掉了
// ===========================================================================

enum MenuPage { MP_NONE = 0, MP_MAIN, MP_DIFFICULTY, MP_SETTINGS, MP_NET, MP_LOOKS, MP_SERVER, MP_LAN_JOIN, MP_NET_CHOOSE };
extern MenuPage menuPage;

void menuOpen();								// 开菜单（主页面）
void menuStartMatch();							// 按当前强度开局（从球馆选台来时先对齐球馆）

// ---- 球馆选台流程 ----
bool menuPageOpen();							// 当前是否有菜单页盖在画面上（MP_NONE 以外）
void menuOpenForTable(int table);				// 馆内点中第 table 张球台：弹出「对战设置」页
bool menuFromHall();							// 当前对战设置页是不是从球馆选台弹出来的
int  menuPendingTable();						// 球馆里选中的球台编号（-1 = 没有）
void menuUpdate(float dt, double mx, double my);	// 每帧
void menuDraw();								// 画
bool menuClick(double x, double y);				// 鼠标左键
// 鼠标位置是不是压在「可点的东西」上（按钮 / 输入框 / ？面板）。
// main.cpp 用它区分「点按钮」和「按空白处拖动看场景」。
bool menuHitAny(double x, double y);
bool menuKey(int key);							// 键盘
// Ctrl+V：把剪贴板内容粘进当前输入框（IP / 服务器地址 / 房间号）
// 返回：bool，true = 这次粘贴被菜单吃掉了
bool menuPaste();

// ---- 动态 ASCII 文字（和地址/房间号输入框同一套字形贴图）：球馆 HUD 显示玩家昵称用 ----
// 只支持 0-9 / A-Z / a-z / '.' / ':' / '-'；不认识的字符自动跳过
float menuGlyphWidth(const char* s, float h);
float menuDrawGlyph(const char* s, float x, float y, float h, bool keepCase = true);

// ---- 自检入口（--ip-type 用）：等价于「点一下输入框，再逐字符敲进去」----
void menuTypeIP(const char* s);

// ---- 自检入口（--help 用）：等价于「点一下右上角的 ?」，直接把操作说明展开 ----
void menuShowHelp();

// ---- 自检入口（--scan 用）：等价于「点一下『扫描房间』」，开一轮扫描 ----
void menuScanPreview();

// ---- 自检入口（--nettab 用）：切到联机中心的某个 tab（0 局域网 / 1 远程）----
void menuNetTab(int t);

// ---- 底部红色提示条：临时说一句（默认是「联机暂未开放」，联机异常时换成别的）----
// 参数：tex —— const char*，assets/ui 下的贴图名（不带 .png），例如 "m_rm_back"
//       sec —— float，挂多少秒
void menuShowNotice(const char* tex, float sec);

// ---- 单机对局暂停（对局中右上角「暂停」按钮 + 暂停浮层）----
// 只有单机对局（非联机、非新手教程）会用到；联机对局没有暂停
bool pauseActive();								// 当前是否停在暂停浮层里（true = 对局冻结）
void pauseEnter();								// 进入暂停（主循环据此冻结 matchUpdate / tutorialUpdate）
void pauseResume();								// 继续游戏（解除暂停）
bool pauseButtonHit(double x, double y);		// 鼠标是否点在右上角「暂停」按钮上（x/y 为帧缓冲像素）
// 画右上角「暂停」按钮：mx/my —— double，鼠标帧缓冲像素坐标（算悬浮高亮）
void pauseDrawButton(double mx, double my);
// 画暂停遮罩 + 面板 +「继续游戏 / 结束对局 / 返回菜单」三个按钮：mx/my 同上
void pauseDrawOverlay(double mx, double my);
// 暂停浮层点击：x/y —— double，鼠标帧缓冲像素坐标
// 返回 int：0 没点到按钮 / 1 继续游戏 / 2 结束对局（回球馆）/ 3 返回菜单
int  pauseClick(double x, double y);

// ---- 显示设置（也放在菜单模块里，因为它只碰窗口，不碰场景）----
void applyFullscreen(bool on);					// 全屏 / 窗口切换
void applyResolution(int idx);					// 换窗口分辨率（0/1/2 三档）