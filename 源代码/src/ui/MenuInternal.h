// ===========================================================================
// ui/MenuInternal.h —— 菜单模块「内部」共享头（只给 ui/Menu*.cpp 用，不对外）
//
// ui/Menu.cpp 拆成 5 个实现文件后，它们共用同一套菜单私有状态与内部函数：
//   · 状态的「定义」全部留在 ui/Menu.cpp（去掉 static，改成外部链接）
//   · 本头文件只放 extern 声明 + 内联小工具 + 内部函数原型
//   · 真正的对外接口仍然只由 ui/Menu.h 声明
// ===========================================================================
#pragma once
#include "Angel.h"
#include "Menu.h"
#include "Hud.h"
#include "../core/Globals.h"
#include "../net/NetGame.h"
#include <glm/glm.hpp>
#include <cstdint>

// ---- 虚拟画布（按 640 高设计，绘制与点击判定共用同一套换算）----
const float MENU_VH = 640.0f;
inline float menuVW()
{
	float H = (float)HEIGHT;
	if (H < 1.0f) return 1000.0f;
	float vw = 640.0f * (float)WIDTH / H;
	if (vw < 640.0f) vw = 640.0f;		// 太窄的窗口别把面板挤扁
	return vw;
}
// 真实帧缓冲像素 → 虚拟画布像素
inline double vx(double x) { return (HEIGHT > 0) ? x * (double)MENU_VH / (double)HEIGHT : x; }

// 左上角「我的头像」徽标位置 / 大小（虚拟画布坐标）
const float BADGE_X = 22.0f;
const float BADGE_Y = 18.0f;
const float BADGE_S = 84.0f;

// 一个矩形（按钮 / 行）
struct Rect
{
	float x, y, w, h;
	bool has(double px, double py) const
	{
		return px >= x && px <= x + w && py >= y && py <= y + h;
	}
};

// ---- 菜单状态（定义在 ui/Menu.cpp）----
extern bool fromHall;					// 对战设置页是否从球馆选台弹出
extern int pendingTable;				// 球馆里选中的球台编号（-1 无）
extern double hoverX, hoverY;			// 鼠标位置（虚拟画布坐标，悬浮高亮用）
extern float toastTimer;				// 底部提示条剩余时间
extern const char* toastTex;			// 提示条文字贴图名

extern Rect panelRect;
extern Rect mainBtn[5];					// 进入球馆 / 联机对战 / 服务器联机 / 设置 / 外观
extern Rect modeBtn[2];					// 对战设置页：经典模式 / 道具模式
extern Rect boBtn[4];					// 对战设置页：单局 / 3 局 2 胜 / 5 局 3 胜 / 7 局 4 胜
extern Rect diffBtn[6];					// 入门 / 简单 / 普通 / 困难 / 大师 / 返回
extern Rect targetBtn[6];				// 联机大厅：邀请对象
extern uint32_t inviteTargetId;			// 当前选中的邀请对象 playerId（0 = 公开邀请）
extern Rect startBtn;					// 对战设置页：「开始比赛 / 和 AI 对练」
extern Rect lanVsBtn;					// 与「和 AI 对练」同一行：邀请按钮
extern Rect nickBox;					// 外观页：联机昵称输入框
extern bool nickFocus;					// 昵称输入框在编辑态
extern float nickCursorT;				// 昵称光标闪烁计时
extern Rect setBtn[12];					// 设置页按钮
extern Rect netBtn[4];					// 联机中心按钮
extern Rect lookBtn[8];					// 8 个表情头像
extern Rect ballSw[6];					// 球色色块
extern Rect trailSw[6];					// 拖尾色色块
extern Rect bodySw[6];					// 球衣主色色块
extern Rect lookBack;					// 外观页返回
extern Rect helpBtn;					// 右上角「?」操作说明按钮
extern Rect helpTutBtn;					// 操作说明面板底部「新手教程」按钮
extern bool helpOpen;					// 操作说明面板展开中

extern bool pauseOn;					// 单机对局暂停中
extern Rect pauseFrameBtn;				// 对局中右上角「暂停」按钮
extern Rect pauseBtn[3];				// 暂停浮层：继续游戏 / 结束对局 / 返回菜单
extern Rect pausePanel;					// 暂停浮层面板

extern char netIP[32];					// 联机页：对方 IP 输入内容
extern bool netIPFocus;					// IP 输入框编辑态
extern bool netIPFresh;					// 下一笔输入整体替换
extern bool netIPBad;					// 地址格式不对
extern float netCursorT;				// IP 输入框光标闪烁计时
extern NetLocalIP netMyIP[8];			// 本机地址缓存
extern int  netMyIPCount;
extern float netMyIPTimer;

extern char srvAddr[64];				// 服务器联机页：服务器地址（host:port）
extern char srvCode[8];					// 服务器联机页：6 位房间号
extern int  srvFocus;					// 0 = 地址框，1 = 房间号框
extern bool srvFresh[2];				// 下一笔输入整体替换
extern bool srvAddrTouched;				// 玩家手动改过地址
extern bool srvCodeBad;					// 房间号不是 6 位
extern float srvCursorT;				// 光标闪烁计时
extern float srvAutoTimer;				// 自动读取地址节拍
extern bool  srvCfgOk;					// 本机开房环境是否就绪
extern bool  srvHostPending;			// 游戏内服务器已就绪，等这一帧去连中继建房
extern float srvCfgTimer;				// 开房环境复查节拍

extern int  srvBo;						// 多人房间赛制（1 / 3 / 5 / 7 局）
extern Rect srvLeaveBtn;				// 大厅右上角：离开房间 / 解散房间
extern Rect srvStartBtn;				// 大厅底部：房主「开始比赛」
extern float srvLobbyT;					// 大厅动画计时

extern int  netTab;						// 联机中心：0 局域网 / 1 远程
extern Rect netTabBtn[2];
extern Rect netModeBtn;
extern Rect netBoBtn[4];
extern Rect netScanBtn;
extern Rect netRoomBtn[8];
extern Rect netLanJoinBtn;
extern Rect netLanHostBtn;
extern Rect netLanIpBox;
extern Rect netWanAddrBox;
extern Rect netWanCodeBox;
extern Rect netWanRefreshBtn;
extern Rect netWanHostBtn;
extern Rect netWanJoinBtn;

extern Rect lanJoinIpBox;				// 联机大厅入口页：对方 IP 输入框
extern Rect lanJoinDirectBtn;			// 「直接连接」
extern Rect lanJoinAutoBtn;				// 「自动发现」
extern Rect lanJoinBackBtn;				// 「返回」

extern Rect netChooseBtn[2];			// 联机方式选择页：0 局域网 / 1 远程
extern Rect netChooseBackBtn;

extern MenuIntent pendingIntent;		// 菜单抛给流程层的待执行意图

// ---- 内部函数（分散在 Menu*.cpp，靠这里互相调用）----
void layout();											// 算一遍全部按钮矩形（Menu.cpp）
void drawButton(const Rect& r, const char* label, float textH, bool active);
void drawPlayerButton(const Rect& r, uint32_t playerId, bool active);
void drawButtonDim(const Rect& r, const char* label, float textH);
void drawTitle(const char* title, const char* sub);
void pauseLayout();
void requestStartMatch();

bool keyIsHot(const char* tex);							// MenuDraw.cpp
void drawKeyCap(float ox, float oy, float unit, float kw, float x, float y, float w, float h,
	const char* tex, float textK);
void drawKeyMap(float ox, float oy, float kw);
void drawHelpPanel();
float drawIPText(const char* s, float x, float y, float h);
float measureGlyphText(const char* s, float h);
float drawGlyphText(const char* s, float x, float y, float h, bool keepCase = false);
void drawInputBox(const Rect& r, bool focus, const char* text, bool fresh, bool keepCase = false,
	const char* placeholderTex = NULL);
const char* avatarTexName(int idx);
int swatchIndexOf(const glm::vec3* pal, int count, const glm::vec3& c);
void drawPlayerBadge();
int inviteCandidates(uint32_t out[5]);
uint32_t selectedInviteTarget();

void dropNetSession();									// MenuInput.cpp
bool ipValid(const char* s);
void enterLanLobbyPage(bool direct);
bool lanIpEditKey(int key);

bool srvHostChar(char c);								// MenuServer.cpp
bool srvAddrValid(const char* s);
bool srvExtractAddr(const char* text, char* out, int cap);
bool srvExtractCode(const char* text, char* out, int cap);
bool srvReadAddrFile(const char* path, char* out, int cap);
void srvExeDir(char* out, int cap);
void srvAutoRefresh(bool readClipboard, bool forceAddr = false);
