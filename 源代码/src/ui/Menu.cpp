// ===========================================================================
// ui/Menu.cpp —— 主菜单（单机 / 联机 / 设置）
//
// 画法：全部用 ui/Hud.cpp 提供的 2D 原语
//   1) hudDrawRect()  画暗色遮罩、面板底、按钮底（普通 alpha 混合）
//   2) drawHudImage() 贴预渲染的中文文字（加色混合，黑底透明）
// 交互：每一帧先算一遍按钮矩形（layout()），画和点用同一份矩形，
//       所以窗口大小变了也不会点错位置。
// ===========================================================================
#include "Angel.h"
#include "Menu.h"
#include "Hud.h"
#include "Tutorial.h"
#include "../core/Globals.h"
#include "../game/Match.h"
#include "../game/Appearance.h"
#include "../game/HallWalk.h"
#include "../world/Scene.h"			// sceneSetArenaVisible：放出比赛场地
#include "../world/Hall.h"			// hallAlignToTable：球馆对齐到球台
#include "../audio/Audio.h"
#include "../net/NetGame.h"
#include "../net/LanLobby.h"
#include "../net/ServerHost.h"

#include <string>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <cstdlib>
#ifdef _WIN32
#include <windows.h>
#endif

// ---------------------------------------------------------------------------
// 菜单状态
// ---------------------------------------------------------------------------
MenuPage menuPage = MP_MAIN;		// 一启动就是主菜单（gameState 初值也是 GS_MENU）

// ---- 球馆流程：从馆里点中球台弹出来的「对战设置」页 ----
// fromHall = true  面板是从球馆选台弹出来的：返回键回球馆而不是回主菜单，
//                  点 AI 强度开局时先把球馆对齐到 pendingTable 那张球台
static bool fromHall = false;
static int pendingTable = -1;

// ---------------------------------------------------------------------------
// 虚拟画布：整个菜单按「640 高」设计（跟 HUD 的基准一致），画的时候投影再缩放到
// 真实窗口。这样 1080 全屏下按钮、字号、键盘示意图一起变大，小窗口里也不会挤成一团。
// 鼠标坐标进来时也要按同一个比例换算，不然点击位置会整体偏。
// ---------------------------------------------------------------------------
static float menuVW()
{
	float H = (float)HEIGHT;
	if (H < 1.0f) return 1000.0f;
	float vw = 640.0f * (float)WIDTH / H;
	if (vw < 640.0f) vw = 640.0f;		// 太窄的窗口别把面板挤扁
	return vw;
}
static const float MENU_VH = 640.0f;
// 真实帧缓冲像素 → 虚拟画布像素
static double vx(double x) { return (HEIGHT > 0) ? x * (double)MENU_VH / (double)HEIGHT : x; }
static double hoverX = -1.0;			// 鼠标位置（悬浮高亮用）
static double hoverY = -1.0;
static float toastTimer = 0.0f;			// 底部提示条剩余时间
static const char* toastTex = "m_toast";	// 提示条显示哪张文字贴图（联机异常时会被换掉）

// 一个矩形（按钮 / 行）
struct Rect
{
	float x, y, w, h;
	bool has(double px, double py) const
	{
		return px >= x && px <= x + w && py >= y && py <= y + h;
	}
};

// 布局结果（每帧算一次）
static Rect panelRect;
static Rect mainBtn[5];			// 进入球馆 / 联机对战 / 服务器联机 / 设置 / 外观
static Rect modeBtn[2];			// 对战设置页：经典模式 / 道具模式
static Rect boBtn[4];			// 对战设置页：单局 / 3 局 2 胜 / 5 局 3 胜 / 7 局 4 胜
static Rect diffBtn[6];			// 入门 / 简单 / 普通 / 困难 / 大师 / 返回
static Rect targetBtn[6];		// 联机大厅：邀请对象（[0] = 任意玩家/公开邀请，[1..5] = 其他空闲玩家）
static uint32_t inviteTargetId = 0;	// 当前选中的邀请对象 playerId（0 = 公开邀请任意玩家）
static Rect startBtn;			// 对战设置页：「开始比赛 / 和 AI 对练」独立按钮
static Rect lanVsBtn;			// 与「和 AI 对练」同一行：「邀请任意玩家 / 邀请对方 / 接受邀请」按钮
static Rect nickBox;			// 外观页：联机昵称输入框
static bool nickFocus = false;	// true = 昵称输入框在编辑态
static float nickCursorT = 0.0f;	// 昵称输入框光标闪烁计时
static Rect setBtn[12];			// 音量- 音量+ 灵敏度- 灵敏度+ 显示 分辨率 帧率- 帧率+ 返回 帧率数值 赛制 新手教程
static Rect netBtn[4];			// 联机中心：只用到 [3]（返回）
static Rect lookBtn[8];			// 8 个表情头像
static Rect ballSw[6];			// 球色色块
static Rect trailSw[6];			// 拖尾色色块
static Rect bodySw[6];			// 球衣主色色块
static Rect lookBack;			// 外观页的返回
static Rect helpBtn;			// 右上角「?」操作说明按钮
static Rect helpTutBtn;		// 操作说明面板底部的「新手教程」按钮（面板画的时候算，点击时用）

static int inviteCandidates(uint32_t out[5]);	// 前向声明：布局和绘制都要用空闲玩家列表
static float measureGlyphText(const char* s, float h);
static float drawGlyphText(const char* s, float x, float y, float h, bool keepCase);

// 左上角「我的头像」：头像 + 一颗球绕着头像转圈（球色 / 拖尾色都用玩家自己选的）
static const float BADGE_X = 22.0f;
static const float BADGE_Y = 18.0f;
static const float BADGE_S = 84.0f;

// 操作说明面板（点「?」展开，Esc 或再点一下收起来）
static bool helpOpen = false;

// ---- 单机对局暂停浮层 ----
static bool pauseOn = false;			// true = 对局已暂停（暂停浮层显示中）
static Rect pauseFrameBtn;				// 对局中右上角「暂停」按钮
static Rect pauseBtn[3];				// 暂停浮层：继续游戏 / 结束对局 / 返回菜单
static Rect pausePanel;					// 暂停浮层面板
static void pauseLayout();				// 算按钮矩形（画和点共用同一份）

// 联机页的 IP 输入（点一下输入框就能改，Esc 返回）
// 编辑规则：点进输入框之后的第一笔输入会整体替换旧地址（不用先按一堆 Backspace）
//           之后 Backspace 逐位删、Delete 一键清空、主键盘和小键盘的数字都认
static char netIP[32] = "127.0.0.1";
static bool netIPFocus = false;		// true = 输入框在编辑态（边框高亮、光标闪烁）
static bool netIPFresh = false;		// true = 下一笔输入整体替换（刚点进框 / 刚敲第一个键）
static bool netIPBad = false;		// true = 地址格式不对（状态行显示红字）
static float netCursorT = 0.0f;		// 光标闪烁计时（秒）

// 本机地址缓存（联机页显示用）：每 2 秒刷一次，别每帧都去解析主机名
// 带网卡信息：真实 WLAN/以太网排在前面，VMware/Hyper-V/WSL 等虚拟网卡排在后面并标记
static NetLocalIP netMyIP[8];
static int  netMyIPCount = 0;
static float netMyIPTimer = 10.0f;	// 初值给大一点，进页面第一帧就取一次

// ---- 服务器联机页（服务器地址 + 房间号，均可手输，也支持自动读取）----
// 服务器地址可从环境变量 / server_addr.txt / 剪贴板自动读取，也可以直接点击
// 地址框手动输入或 Ctrl+V 粘贴；手动改过的地址不会被后台自动读取覆盖。
static char srvAddr[64] = "";			// 服务器地址（host:port）
static char srvCode[8] = "";			// 6 位房间号（大写字母 + 数字）
static int  srvFocus = 1;				// 0 = 服务器地址框，1 = 房间号框
static bool srvFresh[2] = { false, false };	// true = 下一笔输入整体替换旧内容
static bool srvAddrTouched = false;		// true = 玩家手动改过地址，自动读取不再覆盖
static bool srvCodeBad = false;			// true = 房间号不是 6 位
static float srvCursorT = 0.0f;			// 光标闪烁计时
static float srvAutoTimer = 10.0f;		// 自动读取地址的节拍（进页面立刻读一次）
static bool  srvCfgOk = false;			// 本机是否配好 Python + relay + cpolar 登录（决定「创建房间」能不能点）
static bool  srvHostPending = false;	// 游戏内服务器已就绪，等这一帧去连本机中继建房
static float srvCfgTimer = 1.0f;		// 后台每秒复查一次开房环境（装好 cpolar 不用重启游戏）

// ---------------------------------------------------------------------------
// 服务器地址自动读取
// 地址来源优先级：环境变量 PINGPONG_SERVER_ADDR → exe 同目录 server_addr.txt
//                  → 当前目录 server_addr.txt → 剪贴板里的 host:port
// 一键开房脚本拿到 cpolar 公网地址后会写进 server_addr.txt；客机把房主发来的
// 地址（可以连房间号一起）复制到剪贴板，打开服务器联机页也会自动填好。
// ---------------------------------------------------------------------------
static bool srvHostChar(char c)
{
	return (c >= '0' && c <= '9') || (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z')
		|| c == '.' || c == '-' || c == '_';
}

// 参数：s —— const char*，待检查的 host:port
// 返回：bool，true = 主机部分合法且端口在 1~65535 之间
static bool srvAddrValid(const char* s)
{
	if (s == NULL || s[0] == '\0') return false;
	const char* colon = strrchr(s, ':');
	if (colon == NULL || colon == s || colon[1] == '\0') return false;
	for (const char* p = s; p < colon; ++p) {
		if (!srvHostChar(*p)) return false;
	}
	int port = 0, digits = 0;
	for (const char* p = colon + 1; *p != '\0'; ++p) {
		if (*p < '0' || *p > '9') return false;
		if (++digits > 5) return false;
		port = port * 10 + (*p - '0');
	}
	return digits > 0 && port >= 1 && port <= 65535;
}

// 从一段文字里找出第一个形如 host:port 的地址片段
// 参数：text —— const char*，文件内容 / 剪贴板文字
//       out  —— char*，找到后写进这里；cap —— int，out 缓冲区大小
// 返回：bool，true = 找到了合法地址
static bool srvExtractAddr(const char* text, char* out, int cap)
{
	if (text == NULL || out == NULL || cap < 8) return false;
	for (const char* p = text; *p != '\0'; ++p) {
		if (!srvHostChar(*p)) continue;
		if (p > text && srvHostChar(p[-1])) continue;	// 从一段主机名的开头找起
		const char* q = p;
		bool hasDot = false;
		while (*q != '\0' && srvHostChar(*q) && (q - p) < 63) {
			if (*q == '.') hasDot = true;
			++q;
		}
		if (q == p || *q != ':' || !hasDot) continue;
		const char* d = q + 1;
		int digits = 0, port = 0;
		while (*d >= '0' && *d <= '9' && digits < 6) {
			port = port * 10 + (*d - '0');
			++digits;
			++d;
		}
		if (digits < 1 || digits > 5 || port < 1 || port > 65535) continue;
		if (*d != '\0' && (srvHostChar(*d) || *d == ':')) continue;
		int len = (int)(d - p);
		if (len >= cap) continue;
		memcpy(out, p, (size_t)len);
		out[len] = '\0';
		return true;
	}
	return false;
}

// 从剪贴板文字里找 6 位房间号（形如「房间号：ABC234」或整段文字就只有 6 位字母数字）
// 参数：text —— const char*，剪贴板文字；out —— char*，输出；cap —— int，out 大小
// 返回：bool，true = 找到了
static bool srvExtractCode(const char* text, char* out, int cap)
{
	if (text == NULL || out == NULL || cap < 7) return false;
	const char* key = "\xE6\x88\xBF\xE9\x97\xB4\xE5\x8F\xB7";	// UTF-8「房间号」
	const char* p = strstr(text, key);
	if (p != NULL) {
		p += strlen(key);
		for (int k = 0; k < 16 && *p != '\0'; ++k) {
			bool alnum = (*p >= '0' && *p <= '9') || (*p >= 'A' && *p <= 'Z') || (*p >= 'a' && *p <= 'z');
			if (alnum) break;
			++p;
		}
	}
	else {
		// 不是「房间号：xxxx」的整段输入时，只接受整段恰好 6 位字母数字
		const char* s = text;
		while (*s == ' ' || *s == '\t' || *s == '\r' || *s == '\n') ++s;
		size_t n = strlen(s);
		while (n > 0 && (s[n - 1] == ' ' || s[n - 1] == '\t' || s[n - 1] == '\r' || s[n - 1] == '\n')) --n;
		if (n != 6) return false;
		p = s;
	}
	char tmp[8];
	int n = 0;
	while (n < 6 && *p != '\0') {
		char c = *p;
		if (c >= 'a' && c <= 'z') c = (char)(c - 'a' + 'A');
		bool alnum = (c >= '0' && c <= '9') || (c >= 'A' && c <= 'Z');
		if (!alnum) break;
		tmp[n++] = c;
		++p;
	}
	if (n != 6) return false;
	if (*p != '\0') {
		char c = *p;
		if ((c >= '0' && c <= '9') || (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z')) return false;
	}
	memcpy(out, tmp, 6);
	out[6] = '\0';
	return true;
}

// 读一个文本文件里的服务器地址
static bool srvReadAddrFile(const char* path, char* out, int cap)
{
#ifdef _WIN32
	wchar_t wpath[MAX_PATH * 2];
	MultiByteToWideChar(CP_UTF8, 0, path, -1, wpath, MAX_PATH * 2);
	FILE* f = _wfopen(wpath, L"rb");
#else
	FILE* f = fopen(path, "rb");
#endif
	if (f == NULL) return false;
	char buf[1024];
	size_t n = fread(buf, 1, sizeof(buf) - 1, f);
	fclose(f);
	buf[n] = '\0';
	return srvExtractAddr(buf, out, cap);
}

// 取当前 exe 所在目录（Windows 下用 GetModuleFileNameA；其它平台退回当前目录）
static void srvExeDir(char* out, int cap)
{
#ifdef _WIN32
	wchar_t wpath[MAX_PATH * 2];
	DWORD n = GetModuleFileNameW(NULL, wpath, MAX_PATH * 2);
	if (n > 0 && n < MAX_PATH * 2) {
		wpath[n] = L'\0';
		wchar_t* slash = wcsrchr(wpath, L'\\');
		if (slash != NULL) {
			*slash = L'\0';
			WideCharToMultiByte(CP_UTF8, 0, wpath, -1, out, cap, NULL, NULL);
			return;
		}
	}
#endif
	snprintf(out, (size_t)cap, ".");
}

// 自动刷新服务器地址（以及空着时的房间号）
// 参数：readClipboard —— bool，true = 本地文件都没有时读剪贴板
//       forceAddr —— bool，true = 即使玩家手动改过/正在编辑，也强制用读取结果覆盖（仅点「刷新」且地址为空时用）
static void srvAutoRefresh(bool readClipboard, bool forceAddr = false)
{
	char found[64] = "";
	const char* env = getenv("PINGPONG_SERVER_ADDR");
	if (env != NULL && srvAddrValid(env)) {
		snprintf(found, sizeof(found), "%s", env);
	}
	if (found[0] == '\0') {
		char dir[512];
		srvExeDir(dir, (int)sizeof(dir));
		char path[640];
		snprintf(path, sizeof(path), "%s/server_addr.txt", dir);
		if (!srvReadAddrFile(path, found, (int)sizeof(found))) {
			srvReadAddrFile("server_addr.txt", found, (int)sizeof(found));
		}
	}

	const char* clip = NULL;
	if (readClipboard && gWindow != NULL) clip = glfwGetClipboardString(gWindow);
	if (found[0] == '\0' && clip != NULL) srvExtractAddr(clip, found, (int)sizeof(found));

	// 玩家手动输入 / 正在编辑地址框时，别让后台自动读取把字覆盖掉
	bool canFillAddr = forceAddr || (!srvAddrTouched && srvFocus != 0);
	if (found[0] != '\0' && canFillAddr && strcmp(found, srvAddr) != 0) {
		snprintf(srvAddr, sizeof(srvAddr), "%s", found);
		srvFresh[0] = false;
		std::cout << "[服务器联机] 已自动读取服务器地址：" << srvAddr << std::endl;
	}
	if (clip != NULL && srvCode[0] == '\0') {
		char code[8];
		if (srvExtractCode(clip, code, (int)sizeof(code))) {
			snprintf(srvCode, sizeof(srvCode), "%s", code);
			srvFresh[1] = false;
			srvCodeBad = false;
		}
	}
}

// ---- 多人房间：建房赛制 + 大厅 ----
// srvBo 存「整场打几局」：1 单局 / 3 / 5 / 7（赢一半局数拿下整场，和 matchBestOf 同一个口径）
static int  srvBo = 3;
static Rect srvLeaveBtn;				// 大厅右上角：离开房间 / 解散房间
static Rect srvStartBtn;				// 大厅底部：房主「开始比赛」
static float srvLobbyT = 0.0f;			// 大厅动画计时（信号格呼吸、等待点点点）

// ---- 联机中心页：上面选模式/赛制，下面两个 tab 展开各自的「找房」面板 ----
// netTab：0 = 局域网（同一 WiFi，广播找房）1 = 远程（中继 + 房间号）
static int  netTab = 0;
static Rect netTabBtn[2];				// 局域网联机 / 远程联机
static Rect netModeBtn;					// 模式：经典 / 道具（建房的一方定）
static Rect netBoBtn[4];				// 赛制：单局 / 3 / 5 / 7
static Rect netScanBtn;					// 局域网：「扫描房间」按钮（也是「重新扫描」）
static Rect netRoomBtn[8];				// 房间列表：2 列 × 4 行，局域网 8 个、远程 6 个（用前几个）
static Rect netLanJoinBtn;				// 局域网：手填 IP 后「加入房间」
static Rect netLanHostBtn;				// 局域网：「建立房间」（等别人扫到我）
static Rect netLanIpBox;				// 局域网：对方 IP 输入框
static Rect netWanAddrBox;				// 远程：服务器地址输入框
static Rect netWanCodeBox;				// 远程：房间号输入框
static Rect netWanRefreshBtn;			// 远程：「刷新房间」
static Rect netWanHostBtn;				// 远程：「创建房间」
static Rect netWanJoinBtn;				// 远程：「进入房间」

// ---- 联机大厅入口页（自动发现 / 输入对方 IP 直连）----
static Rect lanJoinIpBox;				// 对方 IP 输入框
static Rect lanJoinDirectBtn;			// 「直接连接」
static Rect lanJoinAutoBtn;				// 「自动发现」
static Rect lanJoinBackBtn;				// 「返回」

// ---- 联机对战入口页（先选 局域网联机 / 远程联机）----
static Rect netChooseBtn[2];			// 0 局域网联机 / 1 远程联机
static Rect netChooseBackBtn;			// 「返回」

// ---------------------------------------------------------------------------
// 算布局：所有按钮的位置都从当前窗口尺寸推出来，窗口缩放后照常能点
// ---------------------------------------------------------------------------
static void layout()
{
	float W = menuVW();
	float H = MENU_VH;
	float cx = W * 0.5f;

	// 面板
	// 「小一点、透明一点」：原来 0.62W × 0.74H、不透明度 0.92，整块把球台盖死了。
	// 现在收到 0.46W × 0.60H、不透明度 0.55，后面的场地（球桌、两个人）能透出来。
	float pw = W * 0.44f;
	if (pw > 460.0f) pw = 460.0f;
	if (pw < 360.0f) pw = 360.0f;
	float ph = H * 0.74f;
	if (ph > 470.0f) ph = 470.0f;
	if (menuPage == MP_MAIN) {					// 主菜单就四个按钮，面板矮一点，别挡住球台
		ph = H * 0.60f;
		if (ph > 400.0f) ph = 400.0f;
	}
	if (menuPage == MP_SERVER) {				// 服务器页多两行输入框，面板要高一点
		ph = H * 0.875f;
		if (ph > 560.0f) ph = 560.0f;
	}
	if (menuPage == MP_DIFFICULTY) {			// 对战设置页：模式 + 强度 + 赛制 + 开始比赛 + 返回，要够高
		pw = 520.0f;
		if (pw > W * 0.90f) pw = W * 0.90f;
		ph = 470.0f;
	}
	if (menuPage == MP_NET_CHOOSE) {			// 联机对战入口：两个大按钮选局域网 / 远程
		pw = 460.0f;
		if (pw > W * 0.90f) pw = W * 0.90f;
		ph = 360.0f;
		if (ph > H * 0.90f) ph = H * 0.90f;
	}
	if (menuPage == MP_NET) {					// 联机中心：模式/赛制 + 找房面板
		pw = 620.0f;
		if (pw > W * 0.92f) pw = W * 0.92f;
		ph = 590.0f;
		if (ph > H * 0.94f) ph = H * 0.94f;
	}
	if (menuPage == MP_SETTINGS) {				// 设置页多了一行「重看新手教程」，面板要再高一点
		ph = H * 0.78f;
		if (ph > 500.0f) ph = 500.0f;
	}
	if (menuPage == MP_LOOKS) {					// 外观页：头像 + 身体颜色 + 球色 + 拖尾色 + 昵称，再高一点放昵称输入框
		ph = 620.0f;
		if (ph > H * 0.94f) ph = H * 0.94f;
	}
	if (menuPage == MP_LAN_JOIN) {				// 联机大厅入口：本机地址 + 对方 IP + 两个入口按钮
		pw = 560.0f;
		if (pw > W * 0.92f) pw = W * 0.92f;
		ph = 500.0f;
		if (ph > H * 0.94f) ph = H * 0.94f;
	}
	panelRect.x = cx - pw * 0.5f;
	panelRect.y = H * 0.5f - ph * 0.5f;
	panelRect.w = pw;
	panelRect.h = ph;

	// 主菜单四个按钮：进入球馆 / 联机对战 / 设置 / 外观
	float bw = pw * 0.56f;
	float bh = 46.0f;
	float gap = 9.0f;
	float by = panelRect.y + ph * 0.28f;
	for (int i = 0; i < 4; i++) {
		mainBtn[i].x = cx - bw * 0.5f;
		mainBtn[i].y = by + i * (bh + gap);
		mainBtn[i].w = bw;
		mainBtn[i].h = bh;
	}

	// 联机大厅里弹出的对战设置页：面板正下方再挂一个「邀请对方 / 接受邀请」大按钮
	lanVsBtn.x = cx - 190.0f;
	lanVsBtn.y = panelRect.y + ph + 14.0f;
	lanVsBtn.w = 380.0f;
	lanVsBtn.h = 44.0f;

	// 对战设置页：模式（经典 / 道具）→ 邀请对象/AI 强度 → 赛制 → 底部按钮行 → 返回
	bool lobbyPanel = (lanLobbyAvailable() && lanLobbyActive() && fromHall);
	float mw = 196.0f, mh = 50.0f, mgap = 16.0f;
	float mx0 = cx - (mw * 2.0f + mgap) * 0.5f;
	for (int i = 0; i < 2; i++) {
		modeBtn[i].x = mx0 + i * (mw + mgap);
		modeBtn[i].y = panelRect.y + 96.0f;
		modeBtn[i].w = mw;
		modeBtn[i].h = mh;
	}

	float dw = 84.0f, dh = 46.0f, dgap = 10.0f;
	float dx0 = cx - (dw * 5.0f + dgap * 4.0f) * 0.5f;
	for (int i = 0; i < 5; i++) {
		diffBtn[i].x = dx0 + i * (dw + dgap);
		diffBtn[i].y = panelRect.y + 188.0f;
		diffBtn[i].w = dw;
		diffBtn[i].h = dh;
		targetBtn[i] = diffBtn[i];
	}
	targetBtn[5] = diffBtn[5];
	if (lobbyPanel) {
		// 联机大厅：第一枚是「任意玩家（公开邀请）」，后面跟最多 5 个空闲玩家；整行按实际数量居中
		uint32_t cands[5];
		int cn = inviteCandidates(cands);
		int total = 1 + cn;
		float tw = (total >= 5) ? 78.0f : 84.0f;
		float tg = 10.0f;
		float rowW = tw * (float)total + tg * (float)(total - 1);
		float tx0 = cx - rowW * 0.5f;
		for (int i = 0; i < total; i++) {
			targetBtn[i].x = tx0 + i * (tw + tg);
			targetBtn[i].y = panelRect.y + 188.0f;
			targetBtn[i].w = tw;
			targetBtn[i].h = dh;
		}
	}

	float bw4 = 96.0f, bh4 = 44.0f, bgap4 = 10.0f;
	float bx4 = cx - (bw4 * 4.0f + bgap4 * 3.0f) * 0.5f;
	for (int i = 0; i < 4; i++) {
		boBtn[i].x = bx4 + i * (bw4 + bgap4);
		boBtn[i].y = panelRect.y + 276.0f;
		boBtn[i].w = bw4;
		boBtn[i].h = bh4;
	}

	// 底部按钮行：单机 = 居中的「开始比赛」；联机大厅 = 「和 AI 对练」与「邀请」同一行居中
	startBtn.y = panelRect.y + 334.0f;
	startBtn.h = 54.0f;
	if (lobbyPanel) {
		startBtn.x = cx - 212.0f;
		startBtn.w = 200.0f;
		lanVsBtn.x = cx + 12.0f;
		lanVsBtn.y = startBtn.y;
		lanVsBtn.w = 200.0f;
		lanVsBtn.h = startBtn.h;
	}
	else {
		startBtn.x = cx - 140.0f;
		startBtn.w = 280.0f;
		lanVsBtn.x = cx - 190.0f;
		lanVsBtn.y = panelRect.y + ph + 14.0f;
		lanVsBtn.w = 380.0f;
		lanVsBtn.h = 44.0f;
	}

	diffBtn[5].x = cx - 75.0f;
	diffBtn[5].y = panelRect.y + 398.0f;
	diffBtn[5].w = 150.0f;
	diffBtn[5].h = 40.0f;

	// 设置页：七行 + 返回（多了「赛制」和「重看新手教程」，行距收到 46，起点上提到 0.22）
	float rowH = 44.0f;
	float rowY = panelRect.y + ph * 0.22f;
	float stepY = 46.0f;
	float rightX = panelRect.x + pw - 40.0f;
	float smallW = 46.0f;

	for (int i = 0; i < 2; i++) {				// 音量 / 灵敏度两行
		float y = rowY + i * stepY - rowH * 0.5f;
		setBtn[i * 2 + 0].x = rightX - 250.0f;
		setBtn[i * 2 + 0].y = y;
		setBtn[i * 2 + 0].w = smallW;
		setBtn[i * 2 + 0].h = rowH;

		setBtn[i * 2 + 1].x = rightX - smallW;
		setBtn[i * 2 + 1].y = y;
		setBtn[i * 2 + 1].w = smallW;
		setBtn[i * 2 + 1].h = rowH;
	}

	// 显示：切换窗口/全屏
	setBtn[4].x = rightX - 170.0f;
	setBtn[4].y = rowY + 2.0f * stepY - rowH * 0.5f;
	setBtn[4].w = 170.0f;
	setBtn[4].h = rowH;

	// 分辨率
	setBtn[5].x = rightX - 170.0f;
	setBtn[5].y = rowY + 3.0f * stepY - rowH * 0.5f;
	setBtn[5].w = 170.0f;
	setBtn[5].h = rowH;

	// 帧率上限：－ 数值 ＋
	{
		float y = rowY + 4.0f * stepY - rowH * 0.5f;
		setBtn[6].x = rightX - 250.0f;
		setBtn[6].y = y;
		setBtn[6].w = smallW;
		setBtn[6].h = rowH;

		setBtn[7].x = rightX - smallW;
		setBtn[7].y = y;
		setBtn[7].w = smallW;
		setBtn[7].h = rowH;

		// 数值本身也是一块可点的区域（点一下就直接切下一档）
		setBtn[9].x = setBtn[6].x + smallW;
		setBtn[9].y = y;
		setBtn[9].w = (setBtn[7].x - setBtn[6].x - smallW);
		setBtn[9].h = rowH;
	}

	// 赛制：整块按钮，点一下在 3 局 2 胜 / 5 局 3 胜 / 7 局 4 胜之间循环
	setBtn[10].x = rightX - 170.0f;
	setBtn[10].y = rowY + 5.0f * stepY - rowH * 0.5f;
	setBtn[10].w = 170.0f;
	setBtn[10].h = rowH;

	// 重看新手教程：点一下立刻重开教程（不影响「已看过」以外的任何设置）
	setBtn[11].x = rightX - 170.0f;
	setBtn[11].y = rowY + 6.0f * stepY - rowH * 0.5f;
	setBtn[11].w = 170.0f;
	setBtn[11].h = rowH;

	// 返回
	setBtn[8].x = cx - 90.0f;
	setBtn[8].y = panelRect.y + ph - 72.0f;
	setBtn[8].w = 180.0f;
	setBtn[8].h = 46.0f;

	// ---- 联机中心：模式/赛制 → 两个 tab → 展开的找房面板 ----
	{
		float px = panelRect.x;
		float py = panelRect.y;

		// 模式（经典 / 道具）：左边两枚
		float mw = 96.0f, mh = 34.0f;
		netModeBtn.x = px + 40.0f;
		netModeBtn.y = py + 92.0f;
		netModeBtn.w = mw * 2.0f + 8.0f;
		netModeBtn.h = mh;
		// 拆成两半用：drawButton 只能画一整块，所以这里留整块做「点在哪个半区」的判断
		// （点击处理里按 x 落在左半还是右半分经典/道具）

		// 赛制：右边四枚，右对齐
		{
			float bw4 = 66.0f, bgap4 = 8.0f;
			float x0 = px + pw - 40.0f - (bw4 * 4.0f + bgap4 * 3.0f);
			for (int i = 0; i < 4; i++) {
				netBoBtn[i].x = x0 + i * (bw4 + bgap4);
				netBoBtn[i].y = py + 92.0f;
				netBoBtn[i].w = bw4;
				netBoBtn[i].h = mh;
			}
		}

		// 两个 tab：局域网联机 / 远程联机
		{
			float tw = 190.0f, th = 42.0f, tg = 12.0f;
			float tx = px + (pw - (tw * 2.0f + tg)) * 0.5f;
			for (int i = 0; i < 2; i++) {
				netTabBtn[i].x = tx + i * (tw + tg);
				netTabBtn[i].y = py + 140.0f;
				netTabBtn[i].w = tw;
				netTabBtn[i].h = th;
			}
		}

		// 房间列表：单列宽行（局域网 4 行、远程 3 行）——两列太窄，IP + 模式 + 人数挤不下
		{
			float rowH = 30.0f, rowGap = 6.0f;
			float fullW = pw - 80.0f;
			float listY = (netTab == 0) ? (py + 250.0f) : (py + 276.0f);
			for (int i = 0; i < 8; i++) {
				netRoomBtn[i].x = px + 40.0f;
				netRoomBtn[i].y = listY + i * (rowH + rowGap);
				netRoomBtn[i].w = fullW;
				netRoomBtn[i].h = rowH;
			}
		}

		// 局域网面板：扫描房间 + 手填 IP 加入 + 建立房间
		netScanBtn.x = px + 40.0f;
		netScanBtn.y = py + 206.0f;
		netScanBtn.w = 190.0f;
		netScanBtn.h = 38.0f;

		netLanIpBox.x = px + 40.0f;
		netLanIpBox.y = py + 402.0f;
		netLanIpBox.w = pw - 40.0f - 40.0f - 190.0f - 10.0f;
		netLanIpBox.h = 40.0f;

		netLanJoinBtn.x = netLanIpBox.x + netLanIpBox.w + 10.0f;
		netLanJoinBtn.y = netLanIpBox.y;
		netLanJoinBtn.w = 190.0f;
		netLanJoinBtn.h = 40.0f;

		netLanHostBtn.x = cx - 120.0f;
		netLanHostBtn.y = py + 470.0f;
		netLanHostBtn.w = 240.0f;
		netLanHostBtn.h = 40.0f;

		// 远程面板：服务器地址 / 房间号 + 刷新 + 创建 / 进入（不再显示局域网 tab，上面整体上移）
		netWanAddrBox.x = px + 40.0f;
		netWanAddrBox.y = py + 162.0f;
		netWanAddrBox.w = pw - 80.0f;
		netWanAddrBox.h = 38.0f;

		netWanRefreshBtn.w = 120.0f;
		netWanRefreshBtn.h = 38.0f;
		netWanRefreshBtn.x = px + pw - 40.0f - netWanRefreshBtn.w;
		netWanRefreshBtn.y = py + 228.0f;

		netWanCodeBox.x = px + 40.0f;
		netWanCodeBox.y = py + 228.0f;
		netWanCodeBox.w = netWanRefreshBtn.x - 10.0f - netWanCodeBox.x;
		netWanCodeBox.h = 38.0f;

		netWanHostBtn.x = cx - 205.0f;
		netWanHostBtn.y = py + 470.0f;
		netWanHostBtn.w = 200.0f;
		netWanHostBtn.h = 40.0f;

		netWanJoinBtn.x = cx + 5.0f;
		netWanJoinBtn.y = py + 470.0f;
		netWanJoinBtn.w = 200.0f;
		netWanJoinBtn.h = 40.0f;

		netBtn[3].x = cx - 90.0f;
		netBtn[3].y = py + ph - 56.0f;
		netBtn[3].w = 180.0f;
		netBtn[3].h = 42.0f;
	}

	// ---- 联机大厅入口页：本机地址 / 对方 IP + 直接连接 / 自动发现 / 返回 ----
	{
		float px = panelRect.x;
		float py = panelRect.y;
		lanJoinIpBox.x = px + 50.0f;
		lanJoinIpBox.y = py + 272.0f;
		lanJoinIpBox.w = pw - 100.0f;
		lanJoinIpBox.h = 40.0f;

		lanJoinDirectBtn.x = px + 50.0f;
		lanJoinDirectBtn.y = py + 382.0f;
		lanJoinDirectBtn.w = (pw - 100.0f - 14.0f) * 0.5f;
		lanJoinDirectBtn.h = 46.0f;

		lanJoinAutoBtn.x = lanJoinDirectBtn.x + lanJoinDirectBtn.w + 14.0f;
		lanJoinAutoBtn.y = lanJoinDirectBtn.y;
		lanJoinAutoBtn.w = lanJoinDirectBtn.w;
		lanJoinAutoBtn.h = 46.0f;

		lanJoinBackBtn.x = cx - 80.0f;
		lanJoinBackBtn.y = py + 446.0f;
		lanJoinBackBtn.w = 160.0f;
		lanJoinBackBtn.h = 40.0f;
	}

	// ---- 联机对战入口页：局域网联机 / 远程联机 ----
	{
		float px = panelRect.x;
		float py = panelRect.y;
		float cw = 320.0f, chh = 58.0f, cgap = 22.0f;
		for (int i = 0; i < 2; i++) {
			netChooseBtn[i].x = cx - cw * 0.5f;
			netChooseBtn[i].y = py + 120.0f + i * (chh + cgap);
			netChooseBtn[i].w = cw;
			netChooseBtn[i].h = chh;
		}
		netChooseBackBtn.x = cx - 85.0f;
		netChooseBackBtn.y = py + ph - 66.0f;
		netChooseBackBtn.w = 170.0f;
		netChooseBackBtn.h = 40.0f;
	}

	// ---- 房间大厅（服务器页只剩大厅：输入都搬去联机中心的「远程」tab 了）----
	{
		// 大厅右上角：离开 / 解散（面板内右上，别跟顶部的「?」撞）
		srvLeaveBtn.w = 132.0f;
		srvLeaveBtn.h = 36.0f;
		srvLeaveBtn.x = panelRect.x + pw - srvLeaveBtn.w - 20.0f;
		srvLeaveBtn.y = panelRect.y + 20.0f;

		// 大厅底部：房主的「开始比赛」
		srvStartBtn.w = 220.0f;
		srvStartBtn.h = 46.0f;
		srvStartBtn.x = cx - srvStartBtn.w * 0.5f;
		srvStartBtn.y = panelRect.y + ph - 138.0f;
	}

	// 右上角「?」：所有菜单页都在同一个位置，顺手就能点到
	{
		float s = (H < 700.0f) ? 44.0f : 56.0f;
		helpBtn.w = s;
		helpBtn.h = s;
		helpBtn.x = W - s - 24.0f;
		helpBtn.y = 20.0f;
	}

	// ---- 外观页：4×2 头像 + 三排色块（球色 / 拖尾色 / 身体颜色）+ 返回 ----
	{
		float cell = 54.0f;
		float cgap = 8.0f;
		float gw = 4.0f * cell + 3.0f * cgap;
		float gx = cx - gw * 0.5f;
		float gy = panelRect.y + 104.0f;
		for (int i = 0; i < 8; i++) {
			lookBtn[i].x = gx + (i % 4) * (cell + cgap);
			lookBtn[i].y = gy + (i / 4) * (cell + cgap);
			lookBtn[i].w = cell;
			lookBtn[i].h = cell;
		}

		float sw = 40.0f;
		float sgap = 10.0f;
		float swTotal = 6.0f * sw + 5.0f * sgap;
		float sx = cx - swTotal * 0.5f;
		float syB = gy + 2.0f * cell + cgap + 34.0f;		// 球色
		float syT = syB + sw + 36.0f;						// 拖尾
		float syBody = syT + sw + 36.0f;					// 身体颜色
		Rect* rows[3] = { ballSw, trailSw, bodySw };
		float rowY[3] = { syB, syT, syBody };
		for (int k = 0; k < 3; k++) {
			for (int i = 0; i < 6; i++) {
				rows[k][i].x = sx + i * (sw + sgap);
				rows[k][i].y = rowY[k];
				rows[k][i].w = sw;
				rows[k][i].h = sw;
			}
		}

		lookBack.x = cx - 90.0f;
		lookBack.y = panelRect.y + ph - 56.0f;
		lookBack.w = 180.0f;
		lookBack.h = 42.0f;

		// 联机昵称输入框：三排色块下面、返回按钮上面，水平居中
		nickBox.x = cx - 150.0f;
		nickBox.y = panelRect.y + 482.0f;
		nickBox.w = 300.0f;
		nickBox.h = 36.0f;
	}
}

// ---------------------------------------------------------------------------
// 画一个按钮：底色 + 边框 + 居中的文字
// 参数：
//   r      —— const Rect&，按钮矩形
//   label  —— const char*，assets/ui 里的文字贴图名
//   textH  —— float，文字高度（像素）
//   active —— bool，true = 这一项是当前选中（难度按钮用）
// ---------------------------------------------------------------------------
static void drawButton(const Rect& r, const char* label, float textH, bool active)
{
	bool hover = r.has(hoverX, hoverY);
	hudSetAdditive(false);

	// 底色：悬浮变亮；选中项偏绿
	if (active)      hudDrawRect(r.x, r.y, r.w, r.h, 0.16f, 0.46f, 0.30f, 0.92f);
	else if (hover)  hudDrawRect(r.x, r.y, r.w, r.h, 0.24f, 0.42f, 0.52f, 0.92f);
	else             hudDrawRect(r.x, r.y, r.w, r.h, 0.13f, 0.16f, 0.21f, 0.88f);

	// 边框（细四条）
	float b = 2.0f;
	float br = hover ? 0.55f : 0.34f;
	float bg = hover ? 0.82f : 0.62f;
	float bb = hover ? 0.95f : 0.78f;
	hudDrawRect(r.x, r.y, r.w, b, br, bg, bb, 0.9f);
	hudDrawRect(r.x, r.y + r.h - b, r.w, b, br, bg, bb, 0.9f);
	hudDrawRect(r.x, r.y, b, r.h, br, bg, bb, 0.9f);
	hudDrawRect(r.x + r.w - b, r.y, b, r.h, br, bg, bb, 0.9f);

	// 文字
	hudSetAdditive(true);
	float tw = hudWidth(label, textH);
	drawHudImage(label, r.x + (r.w - tw) * 0.5f, r.y + (r.h - textH) * 0.5f, textH);
}

// 玩家按钮：底色/边框和 drawButton 一致，文字优先画对方起的昵称，没起昵称就画「玩家 N」
static void drawPlayerButton(const Rect& r, uint32_t playerId, bool active)
{
	bool hover = r.has(hoverX, hoverY);
	hudSetAdditive(false);
	if (active)      hudDrawRect(r.x, r.y, r.w, r.h, 0.16f, 0.46f, 0.30f, 0.92f);
	else if (hover)  hudDrawRect(r.x, r.y, r.w, r.h, 0.24f, 0.42f, 0.52f, 0.92f);
	else             hudDrawRect(r.x, r.y, r.w, r.h, 0.13f, 0.16f, 0.21f, 0.88f);

	float b = 2.0f;
	float br = hover ? 0.55f : 0.34f;
	float bg = hover ? 0.82f : 0.62f;
	float bb = hover ? 0.95f : 0.78f;
	hudDrawRect(r.x, r.y, r.w, b, br, bg, bb, 0.9f);
	hudDrawRect(r.x, r.y + r.h - b, r.w, b, br, bg, bb, 0.9f);
	hudDrawRect(r.x, r.y, b, r.h, br, bg, bb, 0.9f);
	hudDrawRect(r.x + r.w - b, r.y, b, r.h, br, bg, bb, 0.9f);

	const char* nick = lanLobbyPeerNickname(playerId);
	if (nick != NULL && nick[0] != '\0') {
		float gh = 18.0f;
		float tw = measureGlyphText(nick, gh);
		drawGlyphText(nick, r.x + (r.w - tw) * 0.5f, r.y + (r.h - gh) * 0.5f, gh, true);
	}
	else {
		static const char* pnumTex[6] = { "m_pnum1", "m_pnum2", "m_pnum3", "m_pnum4", "m_pnum5", "m_pnum6" };
		int no = lanLobbyPlayerNo(playerId);
		if (no < 1) no = 1;
		if (no > 6) no = 6;
		float th = 20.0f;
		float tw = hudWidth(pnumTex[no - 1], th);
		hudSetAdditive(true);
		drawHudImage(pnumTex[no - 1], r.x + (r.w - tw) * 0.5f, r.y + (r.h - th) * 0.5f, th);
	}
}

// 禁用态按钮：底色 / 边框 / 文字全部压暗，表示「这一项现在不能点」
static void drawButtonDim(const Rect& r, const char* label, float textH)
{
	(void)textH;
	hudSetAdditive(false);
	hudDrawRect(r.x, r.y, r.w, r.h, 0.08f, 0.09f, 0.11f, 0.62f);
	float b = 2.0f;
	hudDrawRect(r.x, r.y, r.w, b, 0.20f, 0.22f, 0.25f, 0.65f);
	hudDrawRect(r.x, r.y + r.h - b, r.w, b, 0.20f, 0.22f, 0.25f, 0.65f);
	hudDrawRect(r.x, r.y, b, r.h, 0.20f, 0.22f, 0.25f, 0.65f);
	hudDrawRect(r.x + r.w - b, r.y, b, r.h, 0.20f, 0.22f, 0.25f, 0.65f);
	hudSetAdditive(true);
	float tw = hudWidth(label, textH);
	drawHudImageColored(label, r.x + (r.w - tw) * 0.5f, r.y + (r.h - textH) * 0.5f, textH, 0.38f, 0.40f, 0.44f);
}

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
static bool keyIsHot(const char* tex)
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

static void drawKeyCap(float ox, float oy, float unit, float kw,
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
static void drawKeyMap(float ox, float oy, float kw)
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
static void drawHelpPanel()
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
// 画标题 + 副标题
// ---------------------------------------------------------------------------
static void drawTitle(const char* title, const char* sub)
{
	hudSetAdditive(true);
	float cx = menuVW() * 0.5f;
	float th = 56.0f;
	float tw = hudWidth(title, th);
	drawHudImage(title, cx - tw * 0.5f, panelRect.y + 24.0f, th);
	if (sub != NULL) {
		float sh = 22.0f;
		float sw = hudWidth(sub, sh);
		drawHudImage(sub, cx - sw * 0.5f, panelRect.y + 24.0f + th + 6.0f, sh);
	}
}

// ---------------------------------------------------------------------------
// 意图队列：菜单只置一个待执行的意图，由 app/GameFlow::flowUpdate 取走执行
// （切 gameState / 进馆 / 开局都在流程层；菜单不再直接调 hallWalkEnter / matchStart）
// ---------------------------------------------------------------------------
static MenuIntent pendingIntent = MI_NONE;

MenuIntent menuTakeIntent()
{
	MenuIntent mi = pendingIntent;
	pendingIntent = MI_NONE;
	return mi;
}

// ---------------------------------------------------------------------------
// 菜单自己回到主页面（由 app/GameFlow::flowOpenMenu 调用：离馆、离大厅、切 GS_MENU 由流程层做）
// ---------------------------------------------------------------------------
void menuResetToMain()
{
	fromHall = false;
	pendingTable = -1;
	menuPage = MP_MAIN;
	toastTimer = 0.0f;
	toastTex = "m_toast";
	helpOpen = false;					// 回菜单时操作说明一律收起
	pauseOn = false;					// 回菜单也解除暂停
}

// ---------------------------------------------------------------------------
// 收起菜单面板（流程层进馆 / 开局前调用）：清掉页面与「从球馆选台」的临时状态
// ---------------------------------------------------------------------------
void menuClosePanel()
{
	menuPage = MP_NONE;
	fromHall = false;
	pendingTable = -1;
	helpOpen = false;
}

// ---------------------------------------------------------------------------
// 单机对局暂停浮层
// ---------------------------------------------------------------------------
// 版式：屏幕正中间一块面板，标题「已暂停」，下面三个按钮竖着排：
//   继续游戏 / 结束对局（回球馆）/ 返回菜单；下方一行小字提示 P 继续、Esc / Tab 直接回球馆
// 坐标统一用虚拟画布（高 640），按钮矩形由 pauseLayout() 统一算，画和点击共用
// ---------------------------------------------------------------------------
static void pauseLayout()
{
	float W = menuVW();
	float H = MENU_VH;
	float cx = W * 0.5f;

	// 对局中右上角「暂停」按钮
	pauseFrameBtn.x = W - 18.0f - 96.0f;
	pauseFrameBtn.y = 16.0f;
	pauseFrameBtn.w = 96.0f;
	pauseFrameBtn.h = 40.0f;

	float pw = 360.0f;
	float ph = 340.0f;
	pausePanel.x = cx - pw * 0.5f;
	pausePanel.y = (H - ph) * 0.5f;
	pausePanel.w = pw;
	pausePanel.h = ph;

	float bw = 250.0f;
	float bh = 48.0f;
	float gap = 14.0f;
	float by = pausePanel.y + 94.0f;
	for (int i = 0; i < 3; i++) {
		pauseBtn[i].x = cx - bw * 0.5f;
		pauseBtn[i].y = by + i * (bh + gap);
		pauseBtn[i].w = bw;
		pauseBtn[i].h = bh;
	}
}

bool pauseActive()
{
	return pauseOn;
}

void pauseEnter()
{
	pauseOn = true;
}

void pauseResume()
{
	pauseOn = false;
}

bool pauseButtonHit(double x, double y)
{
	pauseLayout();
	return pauseFrameBtn.has(vx(x), vx(y));
}

void pauseDrawButton(double mx, double my)
{
	hoverX = vx(mx);
	hoverY = vx(my);
	hudBegin2DVirtual(menuVW(), MENU_VH);
	pauseLayout();
	drawButton(pauseFrameBtn, "m_pause_btn", 24.0f, false);
	hudEnd2D();
}

void pauseDrawOverlay(double mx, double my)
{
	hoverX = vx(mx);
	hoverY = vx(my);
	float W = menuVW();
	float H = MENU_VH;
	hudBegin2DVirtual(W, H);
	pauseLayout();

	// 整屏压暗，表示对局已经停住
	hudSetAdditive(false);
	hudDrawRect(0.0f, 0.0f, W, H, 0.0f, 0.0f, 0.0f, 0.55f);

	// 面板底 + 四边细框（和操作说明面板同一套配色）
	const Rect& p = pausePanel;
	hudDrawRect(p.x, p.y, p.w, p.h, 0.07f, 0.09f, 0.13f, 0.97f);
	float b = 2.0f;
	hudDrawRect(p.x, p.y, p.w, b, 0.40f, 0.72f, 0.88f, 0.95f);
	hudDrawRect(p.x, p.y + p.h - b, p.w, b, 0.40f, 0.72f, 0.88f, 0.95f);
	hudDrawRect(p.x, p.y, b, p.h, 0.40f, 0.72f, 0.88f, 0.95f);
	hudDrawRect(p.x + p.w - b, p.y, b, p.h, 0.40f, 0.72f, 0.88f, 0.95f);

	// 标题
	float th = 44.0f;
	float tw = hudWidth("m_pause_title", th);
	hudSetAdditive(true);
	drawHudImage("m_pause_title", p.x + (p.w - tw) * 0.5f, p.y + 24.0f, th);

	// 三个按钮：继续游戏 / 结束对局 / 返回菜单
	static const char* labels[3] = { "m_pause_continue", "m_pause_end", "m_pause_menu" };
	for (int i = 0; i < 3; i++) {
		drawButton(pauseBtn[i], labels[i], 24.0f, false);
	}

	// 底部小字：P 继续 / Esc / Tab 直接返回球馆
	float hh = 20.0f;
	float hw = hudWidth("m_pause_hint", hh);
	hudSetAdditive(true);
	drawHudImage("m_pause_hint", p.x + (p.w - hw) * 0.5f, p.y + 288.0f, hh);

	hudEnd2D();
}

int pauseClick(double x, double y)
{
	pauseLayout();
	double px = vx(x);
	double py = vx(y);
	for (int i = 0; i < 3; i++) {
		if (pauseBtn[i].has(px, py)) return i + 1;
	}
	return 0;
}

// ---------------------------------------------------------------------------
// 球馆选台：馆里点中一张球台 → 弹出「对战设置」页（记住是哪张球台）
//   table —— int，球台编号 0..7
// ---------------------------------------------------------------------------
void menuOpenForTable(int table)
{
	pendingTable = table;
	fromHall = true;
	menuPage = MP_DIFFICULTY;
	nickFocus = false;
	toastTimer = 0.0f;
	helpOpen = false;
}

bool menuPageOpen()
{
	return menuPage != MP_NONE;
}

bool menuFromHall()
{
	return fromHall;
}

int menuPendingTable()
{
	return pendingTable;
}

// ---------------------------------------------------------------------------
// 点「开始比赛」/ 回车：收起面板并抛出 MI_START_AI_MATCH，真正开局由 app/GameFlow 执行
// ---------------------------------------------------------------------------
static void requestStartMatch()
{
	fromHall = false;
	pendingTable = -1;
	menuPage = MP_NONE;
	helpOpen = false;
	pendingIntent = MI_START_AI_MATCH;
}

// ---------------------------------------------------------------------------
// 自检用：直接把「?」操作说明展开（等价于点一下右上角按钮），出图时用
// ---------------------------------------------------------------------------
void menuShowHelp()
{
	helpOpen = true;
}

// ---------------------------------------------------------------------------
// 自检入口（--scan 用）：等价于点一下「扫描房间」——切到局域网 tab，开一轮扫描
// ---------------------------------------------------------------------------
void menuScanPreview()
{
	// 自检时窗口关着垂直同步，帧数跑得飞快，2 秒的扫描等不到结束就截图了，
	// 所以这条专用入口只扫 0.6 秒；真实点击「扫描房间」还是 2 秒。
	netTab = 0;
	netScanStart(0.6f);
}

// ---------------------------------------------------------------------------
// 自检入口（--nettab 用）：直接切到联机中心的某个 tab
// 参数：t —— int，0 局域网 / 1 远程
// ---------------------------------------------------------------------------
void menuNetTab(int t)
{
	netTab = (t == 1) ? 1 : 0;
	if (netTab == 1) {
		srvFocus = 1;
		srvAutoTimer = 10.0f;
	}
}

// ---------------------------------------------------------------------------
// 底部提示条：临时说一句（联机里对方跑了之类）
// 参数：tex —— const char*，assets/ui 下的贴图名（不带 .png）
//       sec —— float，挂多少秒；≤0 就当 3 秒
// 说明：要在 menuOpen() 之后调 —— menuOpen 会把提示条清掉（它是「新页面」的意思）
// ---------------------------------------------------------------------------
void menuShowNotice(const char* tex, float sec)
{
	if (tex == NULL || tex[0] == '\0') return;
	toastTex = tex;
	toastTimer = (sec > 0.0f) ? sec : 3.0f;
}

// ---------------------------------------------------------------------------
// 每帧推进：记住鼠标位置、提示条倒计时
// 参数：dt —— float，本帧时间；mx/my —— double，鼠标像素坐标
// ---------------------------------------------------------------------------
void menuUpdate(float dt, double mx, double my)
{
	// 鼠标是真实帧缓冲像素，先换算到虚拟画布，才能和按钮矩形对上
	hoverX = vx(mx);
	hoverY = vx(my);
	if (toastTimer > 0.0f) toastTimer -= dt;
	if (toastTimer < 0.0f) toastTimer = 0.0f;

	netCursorT += dt;					// 输入框光标闪烁
	if (netCursorT > 1000.0f) netCursorT = 0.0f;
	srvCursorT += dt;					// 服务器页两个输入框的光标
	if (srvCursorT > 1000.0f) srvCursorT = 0.0f;

	// 本机地址：每 2 秒重取一次（插拔网线、开虚拟网卡后能自己更新）
	netMyIPTimer += dt;
	if (netMyIPTimer > 2.0f) {
		netMyIPTimer = 0.0f;
		netMyIPCount = netLocalIPv4Info(netMyIP, 8);
	}

	// 远程联机页：推进游戏内启动的中继 / cpolar 状态机
	bool hostBusy = false;
	if (menuPage == MP_NET && netTab == 1) {
		srvCfgTimer += dt;
		if (srvCfgTimer >= 1.0f) {
			srvCfgTimer = 0.0f;
			srvCfgOk = serverHostConfigured();
		}
		serverHostPump();

		// 公网地址拿到了 → 用本机中继建房（房主连 127.0.0.1:45679，客机连公网地址）
		if (serverHostState() == 3 && !srvHostPending && netStatusCode() == 0) {
			srvHostPending = true;
			snprintf(srvAddr, sizeof(srvAddr), "%s", serverHostAddr());
			srvFresh[0] = false;
			srvAddrTouched = false;
		}
		// 本机建房失败（极少见）：关掉后台中继，恢复成可重试的状态
		if (serverHostState() == 3 && !srvHostPending && netStatusCode() == 3) {
			serverHostShutdown();
			srvAddr[0] = '\0';
		}
		if (srvHostPending) {
			srvHostPending = false;
			std::cout << "[远程联机] 服务器地址就绪：" << srvAddr << "，正在创建房间…" << std::endl;
			netBeginServerHost("127.0.0.1:45679", srvBo);
		}

		hostBusy = (serverHostState() == 1 || serverHostState() == 2 || serverHostState() == 3 ||
			(netStatusCode() == 1 && netIsHost()));

		// 不是自己在开房时，才定时重读 server_addr.txt / 剪贴板（客机用）
		if (!hostBusy) {
			srvAutoTimer += dt;
			if (srvAutoTimer >= 1.0f) {
				srvAutoTimer = 0.0f;
				srvAutoRefresh(true);
			}
		}
	}

	// 远程房建好了（或已经进房）：自动切到大厅，别让人还盯着输入框等
	if (menuPage == MP_NET) {
		const char* rcU = netRoomCode();
		if (rcU != NULL && rcU[0] != '\0') menuPage = MP_SERVER;
	}
}

// ---------------------------------------------------------------------------
// 自检：把一串字符当作「用户点进输入框后逐个按键」喂给 menuKey
// 参数：s —— const char*，只能含数字和点，例如 "192.168.1.7"
// 说明：走的是真实按键分支，所以能验证「第一笔输入整体替换旧地址」有没有生效
// ---------------------------------------------------------------------------
void menuTypeIP(const char* s)
{
	if (menuPage != MP_LAN_JOIN) menuPage = MP_NET;	// 从大厅入口页自检时保留在当前页
	netIPFocus = true;			// 等价于点了一下输入框
	netIPFresh = true;
	netIPBad = false;

	for (const char* p = s; p != NULL && *p != '\0'; ++p) {
		if (*p >= '0' && *p <= '9') {
			menuKey(GLFW_KEY_0 + (*p - '0'));
		}
		else if (*p == '.') {
			menuKey(GLFW_KEY_PERIOD);
		}
	}
}

// ---------------------------------------------------------------------------
// 离开联机页时调用：只要还挂着会话（正在等对手 / 已经连上）就把它关掉
// 说明：不关的话 socket 会一直在后台监听，界面上就成了「取消不掉的匹配」
// ---------------------------------------------------------------------------
static void dropNetSession()
{
	if (netStatusCode() != 0) netShutdown();
}

// ---------------------------------------------------------------------------
// 判断一个字符串是不是合法的 IPv4 地址
// 参数：s —— const char*，待检查的字符串，例如 "192.168.1.7"
// 返回：bool，true = 4 段齐全、每段 0~255、没有多余字符，可以直接拿去连接
// ---------------------------------------------------------------------------
static bool ipValid(const char* s)
{
	if (s == NULL || *s == '\0') return false;

	int seg = 0;			// 已经数完的段数
	int digits = 0;			// 当前段的位数
	int val = 0;			// 当前段的数值
	for (const char* p = s; ; ++p) {
		if (*p >= '0' && *p <= '9') {
			val = val * 10 + (*p - '0');
			if (++digits > 3 || val > 255) return false;
		}
		else if (*p == '.' || *p == '\0') {
			if (digits == 0) return false;		// 空段，例如 "1..2"、".1.2.3"、末尾是点
			++seg;
			if (*p == '\0') break;
			if (seg >= 4) return false;			// 点太多
			digits = 0;
			val = 0;
		}
		else {
			return false;						// 混进了数字和点以外的字符
		}
	}
	return seg == 4;
}

// ---------------------------------------------------------------------------
// 画 IP 字符串：HUD 只有数字贴图，所以数字用贴图、小数点用一个小方块
// 参数：s —— const char*，例如 "192.168.1.5"
//       x / y —— float，左上角；h —— float，字高
// 返回：float，这段文字占的宽度
// ---------------------------------------------------------------------------
static float drawIPText(const char* s, float x, float y, float h)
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
static float measureGlyphText(const char* s, float h)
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
static float drawGlyphText(const char* s, float x, float y, float h, bool keepCase = false)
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
static void drawInputBox(const Rect& r, bool focus, const char* text, bool fresh, bool keepCase = false,
	const char* placeholderTex = NULL)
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

// ---------------------------------------------------------------------------
// 头像 / 色块的几个小工具
// ---------------------------------------------------------------------------

// 第 idx 个表情头像的 HUD 贴图名。'@' 前缀让 Hud 去 assets/avatars/ 下找，
// 和贴在小人脸上的那张 PNG 是同一个文件，改一版脸两处一起变。
// 参数：idx —— int，头像序号（0..AVATAR_COUNT-1，越界自动取模）
// 返回：const char*，形如 "@avatars/av3"
static const char* avatarTexName(int idx)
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
static int swatchIndexOf(const glm::vec3* pal, int count, const glm::vec3& c)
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
static void drawPlayerBadge()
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
static int inviteCandidates(uint32_t out[5])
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

static uint32_t selectedInviteTarget()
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

// ---------------------------------------------------------------------------
// 画整套菜单
// ---------------------------------------------------------------------------
void menuDraw()
{
	if (menuPage == MP_NONE) return;

	layout();

	float W = menuVW();
	float H = MENU_VH;

	// 用虚拟画布投影：菜单按 640 高画，真实窗口多大就整体放大到多大
	hudBegin2DVirtual(W, H);
	hudSetAdditive(false);

	// 全屏暗罩（让 3D 场景退到后面）
	// 主菜单现在是馆外全景夜景：暗罩轻一点（0.26），别把整栋建筑压黑
	float veilA = 0.42f;
	hudDrawRect(0.0f, 0.0f, W, H, 0.02f, 0.03f, 0.05f, veilA);

	// 面板：联机已经连上时整块收起来，屏幕上只留一句提示（见下面 MP_NET 分支）
	bool netReadyPage = (menuPage == MP_NET && netReady());
	if (!netReadyPage) {
		hudDrawRect(panelRect.x, panelRect.y, panelRect.w, panelRect.h, 0.05f, 0.07f, 0.10f, 0.44f);
		float b = 2.0f;
		hudDrawRect(panelRect.x, panelRect.y, panelRect.w, b, 0.20f, 0.55f, 0.60f, 0.80f);
		hudDrawRect(panelRect.x, panelRect.y + panelRect.h - b, panelRect.w, b, 0.20f, 0.55f, 0.60f, 0.80f);
	}

	if (menuPage == MP_MAIN) {
		drawTitle("m_title", "m_sub");

		drawButton(mainBtn[0], "m_hall", 30.0f, false);		// 进入球馆（单机）
		drawButton(mainBtn[1], "m_online", 28.0f, false);	// 联机对战（里面再选 局域网 / 远程）
		drawButton(mainBtn[2], "m_settings", 27.0f, false);
		drawButton(mainBtn[3], "m_looks", 27.0f, false);

		// 底部提示挪到面板外面：面板矮了，塞在里面会压住「外观」按钮
		hudSetAdditive(true);
		float hintH = 18.0f;
		float hw = hudWidth("m_hint", hintH);
		drawHudImage("m_hint", (W - hw) * 0.5f, panelRect.y + panelRect.h + 16.0f, hintH);
	}
	else if (menuPage == MP_NET_CHOOSE) {
		drawTitle("m_online", NULL);
		drawButton(netChooseBtn[0], "m_tab_lan", 28.0f, false);
		drawButton(netChooseBtn[1], "m_tab_wan", 28.0f, false);
		drawButton(netChooseBackBtn, "m_back", 21.0f, false);
	}
	else if (menuPage == MP_DIFFICULTY) {
		drawTitle("m_setup", NULL);

		// 从球馆选台弹出来的：面板顶上写清楚当前是第几号球台，别再让玩家自己猜
		if (fromHall && pendingTable >= 0) {
			hudSetAdditive(true);
			float pkh = 26.0f;
			float w0 = hudWidth("m_table_cur_pre", pkh);
			float wn = hudNumberWidth(pendingTable + 1, pkh);
			float w1 = hudWidth("m_myinv_end", pkh);
			float total = w0 + 8.0f + wn + 8.0f + w1;
			float px = (W - total) * 0.5f;
			float py = panelRect.y - 44.0f;
			drawHudImage("m_table_cur_pre", px, py, pkh);
			px += w0 + 8.0f;
			drawHudNumber(pendingTable + 1, px, py, pkh);
			px += wn + 8.0f;
			drawHudImage("m_myinv_end", px, py, pkh);
		}

		// 第一行：模式（经典 / 道具），当前选中的那个变绿
		drawButton(modeBtn[0], "m_mode_classic", 24.0f, !itemMode);
		drawButton(modeBtn[1], "m_mode_item", 24.0f, itemMode);

		// 第二行：联机大厅里是「邀请对象」，单机 / AI 练球时是「AI 强度」
		bool lobbyPanel = (lanLobbyAvailable() && lanLobbyActive() && fromHall);
		float lh = 24.0f;
		hudSetAdditive(true);
		if (lobbyPanel) {
			float lw = hudWidth("m_target_label", lh);
			drawHudImage("m_target_label", (W - lw) * 0.5f, panelRect.y + 158.0f, lh);
			uint32_t cands[5];
			int cn = inviteCandidates(cands);
			uint32_t sel = selectedInviteTarget();
			// 第一枚「任意玩家」= 公开邀请，任何空闲玩家都能接受
			drawButton(targetBtn[0], "m_target_any", 16.0f, sel == 0);
			for (int i = 0; i < cn; i++) {
				drawPlayerButton(targetBtn[1 + i], cands[i], cands[i] == sel);
			}
		}
		else {
			float lw = hudWidth("m_lv_label", lh);
			drawHudImage("m_lv_label", (W - lw) * 0.5f, panelRect.y + 158.0f, lh);
			const char* names[5] = { "m_lv0", "m_lv1", "m_lv2", "m_lv3", "m_lv4" };
			for (int i = 0; i < 5; i++) {
				drawButton(diffBtn[i], names[i], 22.0f, aiLevel == i);
			}
		}

		// 第三行：赛制（单局 / 3 局 2 胜 / 5 局 3 胜 / 7 局 4 胜）
		float bh = 24.0f;
		float bwid = hudWidth("m_bo_label", bh);
		drawHudImage("m_bo_label", (W - bwid) * 0.5f, panelRect.y + 246.0f, bh);

		static const int boVals[4] = { 1, 3, 5, 7 };
		const char* boNames[4] = { "m_bo1", "m_bo3", "m_bo5", "m_bo7" };
		for (int i = 0; i < 4; i++) {
			drawButton(boBtn[i], boNames[i], 19.0f, matchBestOf == boVals[i]);
		}
		// 选项都选完之后，必须专门点这个主按钮才开局（单机 = 开始比赛；球馆联机 = 和 AI 对练）
		drawButton(startBtn, lobbyPanel ? "m_hall_ai_play" : "m_start_game", lobbyPanel ? 32.0f : 34.0f, true);
		drawButton(diffBtn[5], "m_back", 20.0f, false);

		// 球馆联机：和「和 AI 对练」同一行，显示接受邀请 / 取消邀请 / 邀请任意玩家 / 邀请指定玩家
		if (lobbyPanel) {
			uint32_t incFrom = 0;
			int incTable = -1;
			bool incItem = false;
			int incBo = 3;
			bool incoming = lanLobbyIncomingInvite(&incFrom, &incTable, &incItem, &incBo);
			uint32_t cands[5];
			int cn = inviteCandidates(cands);
			uint32_t sel = selectedInviteTarget();
			if (incoming) {
				drawButton(lanVsBtn, "m_hall_accept", 30.0f, true);
			}
			else if (lanLobbyMyInviteTable() >= 0) {
				drawButton(lanVsBtn, "m_hall_cancel_inv", 24.0f, false);
			}
			else if (lanLobbyPublicWait()) {
				drawButtonDim(lanVsBtn, "m_hall_wait_confirm", 24.0f);
			}
			else if (sel == 0 && cn > 0) {
				drawButton(lanVsBtn, "m_hall_invite_any_btn", 26.0f, true);
			}
			else if (sel != 0) {
				drawButton(lanVsBtn, "m_hall_invite_btn", 24.0f, true);
			}
			else {
				drawButtonDim(lanVsBtn, "m_hall_invite_wait", 22.0f);
			}
		}
	}
	else if (menuPage == MP_SETTINGS) {
		drawTitle("m_settings", NULL);

		layout();

		// ---- 第 1 行：音量 ----
		float labelH = 26.0f;
		float leftX = panelRect.x + 40.0f;
		float rowY0 = setBtn[0].y + (setBtn[0].h - labelH) * 0.5f;
		hudSetAdditive(true);
		drawHudImage("m_volume", leftX, rowY0, labelH);

		drawButton(setBtn[0], "m_minus", 26.0f, false);
		drawButton(setBtn[1], "m_plus", 26.0f, false);

		// 数值（0~100）居中放在两个按钮之间
		int vol = (int)(volumeMaster * 100.0f + 0.5f);
		float digitH = 32.0f;
		float dw = hudNumberWidth(vol, digitH);
		float dx = (setBtn[0].x + setBtn[0].w + setBtn[1].x) * 0.5f - dw * 0.5f;
		drawHudNumber(vol, dx, setBtn[0].y + (setBtn[0].h - digitH) * 0.5f, digitH);

		// ---- 第 2 行：相机灵敏度（显示成百分比 50~200）----
		float rowY1 = setBtn[2].y + (setBtn[2].h - labelH) * 0.5f;
		drawHudImage("m_sens", leftX, rowY1, labelH);
		drawButton(setBtn[2], "m_minus", 26.0f, false);
		drawButton(setBtn[3], "m_plus", 26.0f, false);

		int sens = (int)(camSens * 100.0f + 0.5f);
		float sw2 = hudNumberWidth(sens, digitH);
		float sx = (setBtn[2].x + setBtn[2].w + setBtn[3].x) * 0.5f - sw2 * 0.5f;
		drawHudNumber(sens, sx, setBtn[2].y + (setBtn[2].h - digitH) * 0.5f, digitH);

		// ---- 第 3 行：显示（窗口 / 全屏）----
		float rowY2 = setBtn[4].y + (setBtn[4].h - labelH) * 0.5f;
		drawHudImage("m_display", leftX, rowY2, labelH);
		drawButton(setBtn[4], fullscreenOn ? "m_full" : "m_window", 26.0f, fullscreenOn);

		// ---- 第 4 行：分辨率 ----
		float rowY3 = setBtn[5].y + (setBtn[5].h - labelH) * 0.5f;
		drawHudImage("m_res", leftX, rowY3, labelH);
		const char* resNames[3] = { "m_res0", "m_res1", "m_res2" };
		drawButton(setBtn[5], resNames[resolutionIndex], 24.0f, false);

		// ---- 第 5 行：帧率上限（跟随显示器 / 60 / 120 / 144 / 不限）----
		float rowY4 = setBtn[6].y + (setBtn[6].h - labelH) * 0.5f;
		drawHudImage("m_fps", leftX, rowY4, labelH);
		drawButton(setBtn[6], "m_minus", 26.0f, false);
		drawButton(setBtn[7], "m_plus", 26.0f, false);

		// 数值：数字档位用数字贴图，另外两档用文字贴图，都居中塞在 － 和 ＋ 之间
		float gapL = setBtn[6].x + setBtn[6].w;
		float gapR = setBtn[7].x;
		float gapC = (gapL + gapR) * 0.5f;
		if (fpsMode == 0) {
			float h = 24.0f;
			float w = hudWidth("m_fps_vsync", h);
			drawHudImage("m_fps_vsync", gapC - w * 0.5f, setBtn[6].y + (setBtn[6].h - h) * 0.5f, h);
		}
		else if (fpsMode == 4) {
			float h = 24.0f;
			float w = hudWidth("m_fps_inf", h);
			drawHudImage("m_fps_inf", gapC - w * 0.5f, setBtn[6].y + (setBtn[6].h - h) * 0.5f, h);
		}
		else {
			int val = (fpsMode == 1) ? 60 : ((fpsMode == 2) ? 120 : 144);
			float h = 30.0f;
			float w = hudNumberWidth(val, h);
			drawHudNumber(val, gapC - w * 0.5f, setBtn[6].y + (setBtn[6].h - h) * 0.5f, h);
		}

		// ---- 第 6 行：赛制（3 局 2 胜 / 5 局 3 胜 / 7 局 4 胜）----
		float rowY5 = setBtn[10].y + (setBtn[10].h - labelH) * 0.5f;
		drawHudImage("m_rounds", leftX, rowY5, labelH);
		{
			const char* boNames[3] = { "m_bo3", "m_bo5", "m_bo7" };
			int idx = (matchBestOf == 3) ? 0 : ((matchBestOf == 7) ? 2 : 1);
			drawButton(setBtn[10], boNames[idx], 24.0f, false);
		}

		// ---- 第 7 行：重看新手教程 ----
		float rowY6 = setBtn[11].y + (setBtn[11].h - labelH) * 0.5f;
		drawHudImage("m_tut_title", leftX, rowY6, labelH);
		drawButton(setBtn[11], "m_tut_replay", 24.0f, false);

		drawButton(setBtn[8], "m_back", 24.0f, false);
	}
	else if (menuPage == MP_LAN_JOIN) {
		// ================= 联机大厅入口：自动发现 / 输入对方 IP 直连 =================
		drawTitle("m_lan_title", NULL);

		float px = panelRect.x;
		float py = panelRect.y;

		// 本机可用地址：只显示真实 WLAN / 以太网（虚拟网卡的 .1 地址别人连不到，不列出来误导人）
		hudSetAdditive(true);
		drawHudImage("m_lan_myip", px + 50.0f, py + 98.0f, 19.0f);
		{
			int shown = 0;
			for (int i = 0; i < netMyIPCount && shown < 4; i++) {
				if (netMyIP[i].virtualAdapter) continue;
				drawGlyphText(netMyIP[i].ip, px + 50.0f, py + 130.0f + shown * 25.0f, 22.0f);
				++shown;
			}
			// 极端情况（只开了一张虚拟网卡）：才退回显示虚拟地址，并注明“虚拟”
			if (shown == 0) {
				for (int i = 0; i < netMyIPCount && i < 4; i++) {
					char line[48];
					snprintf(line, sizeof(line), "%s  (虚拟)", netMyIP[i].ip);
					drawGlyphText(line, px + 50.0f, py + 130.0f + i * 25.0f, 22.0f);
				}
			}
		}

		// 对方 IP 输入框
		hudSetAdditive(true);
		drawHudImage("m_ip", lanJoinIpBox.x, lanJoinIpBox.y - 26.0f, 22.0f);
		drawInputBox(lanJoinIpBox, netIPFocus, netIP, netIPFresh, true);

		// 说明与错误提示
		{
			float th = 17.0f;
			float tw = hudWidth("m_lan_direct_tip", th);
			float maxW = panelRect.w - 100.0f;
			if (tw > maxW && tw > 0.0f) {
				th *= maxW / tw;
				tw = maxW;
			}
			hudSetAdditive(true);
			drawHudImage("m_lan_direct_tip", px + 50.0f, py + 322.0f, th);
		}
		if (netIPBad) {
			hudSetAdditive(true);
			drawHudImage("m_ip_bad", px + 50.0f, py + 348.0f, 19.0f);
		}

		// 两个入口按钮：直接连接（主按钮）/ 自动发现（同网段广播）/ 返回
		drawButton(lanJoinDirectBtn, "m_lan_direct", 24.0f, true);
		drawButton(lanJoinAutoBtn, "m_lan_auto", 24.0f, false);
		drawButton(lanJoinBackBtn, "m_back", 20.0f, false);
	}
	else if (menuPage == MP_NET) {
		// ================= 联机中心 =================
		// 结构：标题 → 模式/赛制 → 两个 tab → 展开的面板（局域网 / 远程）
		drawTitle(netTab == 1 ? "m_remote_title" : "m_net_title", NULL);

		float px = panelRect.x, py = panelRect.y;
		float pwd = panelRect.w;

		// 这里不再预先选模式 / 赛制：进房间后直接进入球馆，在球台面板里设置
		{
			float th = 19.0f;
			float tw = hudWidth("m_net_hall_tip", th);
			float maxW = pwd - 60.0f;
			if (tw > maxW && tw > 0.0f) { th *= maxW / tw; tw = maxW; }
			hudSetAdditive(true);
			drawHudImage("m_net_hall_tip", (W - tw) * 0.5f, py + 102.0f, th);
		}

		// ---- 旧版局域网 tab：入口已挪到联机对战选择页（MP_LAN_JOIN），这里不再显示 ----
		if (netTab == 0) {
			const char* tex[2] = { "m_tab_lan", "m_tab_wan" };
			for (int i = 0; i < 2; i++) {
				bool sel = (netTab == i);
				Rect& r = netTabBtn[i];
				bool hov = r.has(hoverX, hoverY);
				hudSetAdditive(false);
				if (sel)      hudDrawRect(r.x, r.y, r.w, r.h, 0.15f, 0.36f, 0.48f, 0.92f);
				else if (hov) hudDrawRect(r.x, r.y, r.w, r.h, 0.18f, 0.26f, 0.32f, 0.90f);
				else          hudDrawRect(r.x, r.y, r.w, r.h, 0.08f, 0.10f, 0.14f, 0.72f);
				float b = 2.0f;
				float br = sel ? 0.45f : 0.26f, bg = sel ? 0.92f : 0.34f, bb = sel ? 1.00f : 0.42f;
				hudDrawRect(r.x, r.y, r.w, b, br, bg, bb, 0.95f);
				hudDrawRect(r.x, r.y + r.h - b, r.w, b, br, bg, bb, 0.95f);
				hudDrawRect(r.x, r.y, b, r.h, br, bg, bb, 0.95f);
				hudDrawRect(r.x + r.w - b, r.y, b, r.h, br, bg, bb, 0.95f);
				hudSetAdditive(true);
				float th = sel ? 21.0f : 19.0f;
				float tw = hudWidth(tex[i], th);
				drawHudImage(tex[i], r.x + (r.w - tw) * 0.5f, r.y + (r.h - th) * 0.5f, th);
			}
		}

		// ---- 局域网面板 ----
		if (netTab == 0) {
			// 扫描按钮 + 右上角本机地址（房主照着念就行）
			drawButton(netScanBtn, netScanRunning() ? "m_scanning" : "m_scan", 21.0f, false);

			if (netMyIPCount > 0) {
				float ih = 20.0f;
				hudSetAdditive(true);
				float lw = hudWidth("m_myip", ih);
				float ix0 = px + pwd - 40.0f - lw - 160.0f;
				drawHudImage("m_myip", ix0, netScanBtn.y + 9.0f, ih);
				float ix = ix0 + lw + 12.0f;
				drawGlyphText(netMyIP[0].ip, ix, netScanBtn.y + 9.0f, ih, true);
			}

			// 房间列表（最多 4 个）
			int cnt = netScanCount();
			if (cnt > 4) cnt = 4;
			for (int i = 0; i < cnt; i++) {
				Rect& r = netRoomBtn[i];
				bool hov = r.has(hoverX, hoverY);
				hudSetAdditive(false);
				if (hov) hudDrawRect(r.x, r.y, r.w, r.h, 0.18f, 0.30f, 0.40f, 0.90f);
				else     hudDrawRect(r.x, r.y, r.w, r.h, 0.10f, 0.13f, 0.17f, 0.82f);
				hudSetAdditive(true);

				drawGlyphText(netScanIP(i), r.x + 14.0f, r.y + 4.0f, 19.0f);

				// 右边：模式小标 + 几个人
				const char* mt = netScanMode(i) ? "m_mode_item" : "m_mode_classic";
				float mh = 14.0f;
				float mw = hudWidth(mt, mh);
				float mxr = r.x + r.w - mw - 12.0f;
				drawHudImage(mt, mxr, r.y + 7.0f, mh);

				char nb[8];
				snprintf(nb, sizeof(nb), "%d", netScanPlayers(i));
				drawHudImage("m_pl_icon", mxr - 56.0f, r.y + 7.0f, 15.0f);
				drawGlyphText(nb, mxr - 38.0f, r.y + 4.0f, 16.0f);
			}

			// 扫描中 / 没找到（铺在列表区中间，别让这块显得空）
			if (netScanRunning()) {
				float nh = 22.0f;
				float nw = hudWidth("m_scan_ing", nh);
				hudSetAdditive(true);
				drawHudImage("m_scan_ing", (W - nw) * 0.5f, py + 296.0f, nh);
			}
			else if (cnt == 0) {
				float nh = 22.0f;
				float nw = hudWidth("m_scan_none", nh);
				hudSetAdditive(true);
				drawHudImage("m_scan_none", (W - nw) * 0.5f, py + 296.0f, nh);
			}

			// 手填 IP 加入（扫不到时兜底）
			float labH = 18.0f;
			hudSetAdditive(true);
			drawHudImage("m_ip", netLanIpBox.x, netLanIpBox.y - labH - 4.0f, labH);
			drawInputBox(netLanIpBox, netIPFocus, netIP, netIPFresh, true);
			drawButton(netLanJoinBtn, netReady() ? "m_net_start" : "m_join", 20.0f, netReady());

			// 建立房间：正在等对手时变成「取消房间」
			bool netWaiting = (netStatusCode() == 1);
			drawButton(netLanHostBtn, netWaiting ? "m_cancel" : "m_host", 22.0f, false);

			// 状态行：和「返回」并排，靠左，不额外占高度
			const char* st = NULL;
			int code = netStatusCode();
			if (netIPBad) st = "m_ip_bad";
			else if (code == 1) st = netIsHost() ? "m_net_host_wait" : "m_net_wait";
			else if (code == 2) st = "m_net_ok";
			else if (code == 3) st = "m_net_fail";
			if (st != NULL) {
				float sh = 18.0f;
				hudSetAdditive(true);
				drawHudImage(st, px + 40.0f, netBtn[3].y + (netBtn[3].h - sh) * 0.5f, sh);
			}
		}
		// ---- 远程面板 ----
		else {
			float labH = 18.0f;
			hudSetAdditive(true);

			drawHudImage("m_srv_addr", netWanAddrBox.x, netWanAddrBox.y - labH - 4.0f, labH);
			{
				float autoH = 14.0f;
				float autoW = hudWidth("m_srv_tip", autoH);
				drawHudImage("m_srv_tip", netWanAddrBox.x + netWanAddrBox.w - autoW,
					netWanAddrBox.y - labH - 2.0f, autoH);
			}

			// 服务器地址：可点击手动输入 / Ctrl+V 粘贴；空着时也会自动读 server_addr.txt / 剪贴板
			drawInputBox(netWanAddrBox, srvFocus == 0, srvAddr, srvFresh[0], true, "m_srv_need_addr");
			hudSetAdditive(true);

			drawHudImage("m_srv_code", netWanCodeBox.x, netWanCodeBox.y - labH - 4.0f, labH);
			drawInputBox(netWanCodeBox, srvFocus == 1, srvCode, srvFresh[1]);
			drawButton(netWanRefreshBtn, "m_refresh", 17.0f, false);

			// 房间列表（最多 3 个）：左边房间号，右边赛制 / 人数 / 模式
			int cnt = netRelayListCount();
			if (cnt > 3) cnt = 3;
			for (int i = 0; i < cnt; i++) {
				Rect& r = netRoomBtn[i];
				bool hov = r.has(hoverX, hoverY);
				hudSetAdditive(false);
				if (hov) hudDrawRect(r.x, r.y, r.w, r.h, 0.18f, 0.30f, 0.40f, 0.90f);
				else     hudDrawRect(r.x, r.y, r.w, r.h, 0.10f, 0.13f, 0.17f, 0.82f);
				hudSetAdditive(true);

				drawGlyphText(netRelayListCode(i), r.x + 14.0f, r.y + 4.0f, 19.0f);

				// 右边从右往左排：人数 → 模式小标 → 赛制，互相留 20px
				float rx = r.x + r.w - 14.0f;

				char nb[8];
				snprintf(nb, sizeof(nb), "%d", netRelayListPlayers(i));
				rx -= 11.0f;
				drawGlyphText(nb, rx, r.y + 4.0f, 16.0f);
				rx -= 22.0f;
				drawHudImage("m_pl_icon", rx, r.y + 7.0f, 15.0f);
				rx -= 20.0f;

				{
					const char* mt = netRelayListMode(i) ? "m_mode_item" : "m_mode_classic";
					float mh2 = 14.0f;
					float mw2 = hudWidth(mt, mh2);
					rx -= mw2;
					drawHudImage(mt, rx, r.y + 7.0f, mh2);
					rx -= 20.0f;
				}

				{
					int bo = netRelayListBo(i);
					const char* btx = (bo == 1) ? "m_bo1" : (bo == 7) ? "m_bo7" : (bo == 5) ? "m_bo5" : "m_bo3";
					float bh = 13.0f;
					float bw = hudWidth(btx, bh);
					rx -= bw;
					drawHudImage(btx, rx, r.y + 8.0f, bh);
				}
			}

			if (cnt == 0) {
				float nh = 22.0f;
				float nw = hudWidth("m_scan_none2", nh);
				hudSetAdditive(true);
				drawHudImage("m_scan_none2", (W - nw) * 0.5f, py + 308.0f, nh);
			}

			// 创建 / 进入
			bool srvStarting = (serverHostState() == 1 || serverHostState() == 2 || srvHostPending);
			bool srvWaiting = (netStatusCode() == 1 && netIsHost());
			if (srvWaiting) {
				drawButton(netWanHostBtn, "m_cancel", 21.0f, false);
			}
			else if (srvStarting) {
				drawButtonDim(netWanHostBtn, "m_srv_host", 21.0f);	// 正在启动服务器，不能重复点
			}
			else if (!srvCfgOk) {
				drawButtonDim(netWanHostBtn, "m_srv_host", 21.0f);	// 本机没配好开房环境：禁用「创建房间」
			}
			else {
				drawButton(netWanHostBtn, "m_srv_host", 21.0f, false);
			}
			drawButton(netWanJoinBtn, "m_srv_join", 21.0f, false);
			// 一句话说明：房主把地址 + 6 位房间号一起发给客机，客机填好后点「进入房间」
			{
				float tipH = 15.0f;
				float tipW = hudWidth("m_srv_tip2", tipH);
				float maxW = pwd - 80.0f;
				if (tipW > maxW && tipW > 0.0f) { tipH *= maxW / tipW; tipW = maxW; }
				hudSetAdditive(true);
				drawHudImage("m_srv_tip2", (W - tipW) * 0.5f, py + 513.0f, tipH);
			}

			// 状态行：和「返回」并排，靠左
			const char* st = NULL;
			int code = netStatusCode();
			if (srvCodeBad) st = "m_srv_code_bad";
			else if (srvStarting) st = "m_srv_starting";
			else if (serverHostState() == 4) st = "m_srv_start_fail";
			else if (code == 2) st = "m_srv_peer";
			else if (code == 3) st = (netServerErrorKind() == 1) ? "m_srv_noroom" : "m_srv_fail";
			else if (code == 1) st = "m_srv_wait";
			else if (!srvCfgOk) st = "m_srv_noconfig";
			if (st != NULL) {
				bool longSt = (strcmp(st, "m_srv_noconfig") == 0 ||
					strcmp(st, "m_srv_starting") == 0 ||
					strcmp(st, "m_srv_start_fail") == 0);
				if (longSt) {
					// 长状态放在列表与创建按钮之间的空档，居中显示，避免压到「返回」
					float sh = 19.0f;
					float sw = hudWidth(st, sh);
					float maxW = pwd - 80.0f;
					if (sw > maxW && sw > 0.0f) { sh *= maxW / sw; sw = maxW; }
					hudSetAdditive(true);
					drawHudImage(st, (W - sw) * 0.5f, py + 414.0f, sh);
				}
				else {
					float sh = 18.0f;
					hudSetAdditive(true);
					drawHudImage(st, px + 40.0f, netBtn[3].y + (netBtn[3].h - sh) * 0.5f, sh);
				}
			}
		}

		drawButton(netBtn[3], "m_back", 22.0f, false);
	}
	else if (menuPage == MP_SERVER) {
		const char* rc = netRoomCode();
		bool inLobby = (rc != NULL && rc[0] != '\0') || netReady();

		if (inLobby) {
			// ================= 房间大厅 =================
			float px = panelRect.x, py = panelRect.y;
			float pwd = panelRect.w, phh = panelRect.h;

			// 标题缩到左上角：右上角要留给「解散 / 离开」
			hudSetAdditive(true);
			drawHudImage("m_lobby_title", px + 24.0f, py + 24.0f, 26.0f);

			// 标题右边跟一个模式标签：进房后模式跟着房主定，这里只是「看得见」
			float tw3 = hudWidth("m_lobby_title", 26.0f);
			drawHudImage(itemMode ? "m_mode_item" : "m_mode_classic",
				px + 24.0f + tw3 + 12.0f, py + 27.0f, 18.0f);

			// 房间号：房主这边有号，客机没号就空着
			if (rc != NULL && rc[0] != '\0') {
				float rh = 30.0f;
				float codeW = 0.0f;
				for (const char* p = rc; *p != '\0'; ++p) codeW += rh * 0.62f + rh * 0.06f;
				hudSetAdditive(true);
				drawGlyphText(rc, px + (pwd - codeW) * 0.5f, py + 64.0f, rh);
			}
			// 远程联机：把当前公网地址显示在房间号下方，方便房主直接念/复制给客机
			if (srvAddr[0] != '\0') {
				float ah = 16.0f;
				float aw = measureGlyphText(srvAddr, ah);
				float maxAw = pwd - 80.0f;
				if (aw > maxAw && aw > 1.0f) ah *= maxAw / aw;
				hudSetAdditive(true);
				drawGlyphText(srvAddr, px + (pwd - measureGlyphText(srvAddr, ah)) * 0.5f, py + 96.0f, ah, true);
			}

			// 信号格：三根竖条，rtt 越小亮得越多（<90ms 满 / <180ms 两格 / 更差一格）
			int rtt = netRttMs();
			int bars = (rtt < 0) ? 0 : (rtt < 90 ? 3 : (rtt < 180 ? 2 : 1));
			float bx = srvLeaveBtn.x - 60.0f;
			float byy = srvLeaveBtn.y + 8.0f;
			hudSetAdditive(false);
			for (int i = 0; i < 3; i++) {
				float bh2 = 8.0f + i * 5.0f;
				if (i < bars) hudDrawRect(bx + i * 10.0f, byy + (20.0f - bh2), 6.0f, bh2, 0.35f, 0.95f, 0.55f, 0.95f);
				else         hudDrawRect(bx + i * 10.0f, byy + (20.0f - bh2), 6.0f, bh2, 0.28f, 0.30f, 0.34f, 0.85f);
			}
			hudSetAdditive(true);
			drawHudImage("m_lobby_sig", bx - hudWidth("m_lobby_sig", 16.0f) - 6.0f, byy + 3.0f, 16.0f);

			// 右上角：房主 = 解散房间，其他人 = 离开房间
			drawButton(srvLeaveBtn, netIsHost() ? "m_lobby_dismiss" : "m_lobby_leave", 18.0f, false);

			// 座位表：固定 4 行，空位也画出来（一眼看出还能进几个人）
			NetMemberInfo slotInfo[NET_MAX_MEMBERS];
			bool slotHas[NET_MAX_MEMBERS] = { false, false, false, false };
			int cnt = netRoomMemberCount();
			for (int i = 0; i < cnt && i < NET_MAX_MEMBERS; i++) {
				NetMemberInfo mi;
				if (netRoomMemberAt(i, mi) && mi.slot < NET_MAX_MEMBERS) {
					slotInfo[mi.slot] = mi;
					slotHas[mi.slot] = true;
				}
			}

			// 远程联机改成 1v1 球馆大厅流程：等待页只显示 2 个座位，两人到齐自动进馆
			const int SLOTS_SHOWN = 2;
			for (int s = 0; s < SLOTS_SHOWN; s++) {
				float ry = py + 122.0f + s * 54.0f;
				float rx = px + 40.0f;
				float rw = pwd - 80.0f;
				bool me = (s == netMySlot());

				hudSetAdditive(false);
				if (slotHas[s]) {
					if (me) hudDrawRect(rx, ry, rw, 46.0f, 0.16f, 0.24f, 0.32f, 0.85f);
					else    hudDrawRect(rx, ry, rw, 46.0f, 0.10f, 0.12f, 0.16f, 0.80f);
				}
				else {
					hudDrawRect(rx, ry, rw, 46.0f, 0.10f, 0.10f, 0.12f, 0.45f);
				}

				// 座位号（1..4）
				char nb[2] = { (char)('1' + s), 0 };
				hudSetAdditive(true);
				drawGlyphText(nb, rx + 14.0f, ry + 11.0f, 22.0f);

				float tx = rx + 42.0f;
				if (!slotHas[s]) {
					drawHudImage("m_lobby_empty", tx, ry + 14.0f, 17.0f);
				}
				else {
					bool playing = (slotInfo[s].flags & NET_MB_PLAYING) != 0;
					const char* stt = playing ? "m_lobby_playing" : "m_lobby_bench";
					drawHudImage(stt, tx, ry + 14.0f, 17.0f);
					tx += hudWidth(stt, 17.0f) + 12.0f;
					if (slotInfo[s].flags & NET_MB_HOST) {
						drawHudImage("m_lobby_host", tx, ry + 14.0f, 17.0f);
						tx += hudWidth("m_lobby_host", 17.0f) + 10.0f;
					}
					if (me) {
						drawHudImage("m_lobby_you", tx, ry + 14.0f, 17.0f);
					}

					// 这个人的胜场
					int wins = slotInfo[s].roundWins;
					if (wins < 0) wins = 0;
					char wb[8];
					sprintf(wb, "%d", wins);
					float ww = hudWidth("m_lobby_win", 15.0f);
					drawHudImage("m_lobby_win", rx + rw - ww - 30.0f, ry + 15.0f, 15.0f);
					drawGlyphText(wb, rx + rw - 24.0f, ry + 12.0f, 19.0f);
				}
			}

			// 底部：两人到齐后自动进入球馆选球台，这里不再需要点「开始比赛」
			hudSetAdditive(true);
			{
				float nh = 19.0f;
				float nw = hudWidth("m_srv_hall_auto", nh);
				float maxNw = pwd - 60.0f;
				if (nw > maxNw && nw > 1.0f) { nh *= maxNw / nw; nw = maxNw; }
				drawHudImage("m_srv_hall_auto", (W - nw) * 0.5f, srvStartBtn.y + 10.0f, nh);
			}

			// 底部小字：把地址和房间号发给朋友
			float th2 = 16.0f;
			const char* tip = "m_lobby_remote_tip";
			float tw2 = hudWidth(tip, th2);
			drawHudImage(tip, (W - tw2) * 0.5f, py + phh - 26.0f, th2);
		}
		else {
			// 兜底：正常流程不会走到这里（输入都搬去联机中心的「远程」tab 了，
			// 有房间号才切到本页）。万一手滑进来了，给一个「返回」能回去。
			drawTitle("m_srv_title", NULL);
			drawButton(netBtn[3], "m_back", 24.0f, false);
		}
	}
	else if (menuPage == MP_LOOKS) {
		// ---- 外观：头像 / 球色 / 拖尾色 / 身体颜色 ----
		drawTitle("m_looks", NULL);

		float labelH = 20.0f;

		// 头像 4×2
		hudSetAdditive(true);
		drawHudImage("m_lab_av", lookBtn[0].x, lookBtn[0].y - labelH - 10.0f, labelH);
		for (int i = 0; i < 8; i++) {
			const Rect& r = lookBtn[i];
			bool sel = (lookLocal.avatar == i);
			bool hov = r.has(hoverX, hoverY);

			hudSetAdditive(false);
			hudDrawRect(r.x, r.y, r.w, r.h, 0.10f, 0.12f, 0.16f, sel ? 0.90f : 0.55f);

			float b = sel ? 3.0f : 2.0f;
			float cr = sel ? 0.35f : (hov ? 0.62f : 0.26f);
			float cg = sel ? 0.95f : (hov ? 0.80f : 0.34f);
			float cb = sel ? 1.00f : (hov ? 0.92f : 0.42f);
			hudDrawRect(r.x, r.y, r.w, b, cr, cg, cb, 0.95f);
			hudDrawRect(r.x, r.y + r.h - b, r.w, b, cr, cg, cb, 0.95f);
			hudDrawRect(r.x, r.y, b, r.h, cr, cg, cb, 0.95f);
			hudDrawRect(r.x + r.w - b, r.y, b, r.h, cr, cg, cb, 0.95f);

			drawHudImage(avatarTexName(i), r.x + 5.0f, r.y + 5.0f, r.w - 10.0f);
		}

		// 三排色块：球色 / 拖尾色 / 身体颜色
		const glm::vec3* pal[3] = { BALL_SWATCH, TRAIL_SWATCH, BODY_SWATCH };
		const Rect*      row[3] = { ballSw, trailSw, bodySw };
		const char*      lab[3] = { "m_lab_ball", "m_lab_trail", "m_lab_body" };
		int              cur[3] = { swatchIndexOf(BALL_SWATCH, LOOK_SWATCH_COUNT, lookLocal.ball),
		                            swatchIndexOf(TRAIL_SWATCH, LOOK_SWATCH_COUNT, lookLocal.trail),
		                            swatchIndexOf(BODY_SWATCH, LOOK_SWATCH_COUNT, lookLocal.body) };

		for (int k = 0; k < 3; k++) {
			hudSetAdditive(true);
			drawHudImage(lab[k], row[k][0].x, row[k][0].y - labelH - 8.0f, labelH);

			for (int i = 0; i < 6; i++) {
				const Rect& r = row[k][i];
				bool sel = (cur[k] == i);
				bool hov = r.has(hoverX, hoverY);

				hudSetAdditive(false);
				hudDrawRect(r.x, r.y, r.w, r.h, pal[k][i].r, pal[k][i].g, pal[k][i].b, 0.95f);
				hudDrawRect(r.x, r.y, r.w, 2.0f, 0.03f, 0.04f, 0.06f, 0.8f);
				hudDrawRect(r.x, r.y + r.h - 2.0f, r.w, 2.0f, 0.03f, 0.04f, 0.06f, 0.8f);
				hudDrawRect(r.x, r.y, 2.0f, r.h, 0.03f, 0.04f, 0.06f, 0.8f);
				hudDrawRect(r.x + r.w - 2.0f, r.y, 2.0f, r.h, 0.03f, 0.04f, 0.06f, 0.8f);

				if (sel || hov) {
					float b = sel ? 4.0f : 2.0f;
					float a = sel ? 1.0f : 0.55f;
					hudDrawRect(r.x - b, r.y - b, r.w + 2 * b, b, 1.0f, 1.0f, 1.0f, a);
					hudDrawRect(r.x - b, r.y + r.h, r.w + 2 * b, b, 1.0f, 1.0f, 1.0f, a);
					hudDrawRect(r.x - b, r.y - b, b, r.h + 2 * b, 1.0f, 1.0f, 1.0f, a);
					hudDrawRect(r.x + r.w, r.y - b, b, r.h + 2 * b, 1.0f, 1.0f, 1.0f, a);
				}
			}
		}

		// 联机昵称输入框：三排色块下面、返回上面，居中
		{
			hudSetAdditive(true);
			float nh = 18.0f;
			float nw = hudWidth("m_nick_label", nh);
			drawHudImage("m_nick_label", (W - nw) * 0.5f, nickBox.y - nh - 6.0f, nh);
			drawInputBox(nickBox, nickFocus, lanLobbyMyNickname(), false, true, "m_nick_ph");
		}

		drawButton(lookBack, "m_back", 24.0f, false);
	}

	// 左上角：我的头像 + 一颗球绕着头像转圈（球色 / 拖尾色就是玩家选的）
	drawPlayerBadge();

	// 提示条（联机点了会说「暂未开放」；联机里对方跑了会说「对方离开了」）
	if (toastTimer > 0.0f) {
		float th = 28.0f;
		float tw = hudWidth(toastTex, th);
		float tx = (W - tw) * 0.5f;
		float ty = panelRect.y + panelRect.h + 14.0f;
		hudSetAdditive(false);
		hudDrawRect(tx - 16.0f, ty - 8.0f, tw + 32.0f, th + 16.0f, 0.45f, 0.14f, 0.14f, 0.92f);
		hudSetAdditive(true);
		drawHudImage(toastTex, tx, ty, th);
	}

	// 右上角「?」：所有菜单页都挂一个，点开就是操作说明
	drawButton(helpBtn, "m_qmark", 30.0f, false);

	if (helpOpen) drawHelpPanel();

	hudEnd2D();
}

// ---------------------------------------------------------------------------
// 鼠标位置是不是压在「可点的东西」上
// 参数：x / y —— double，真实帧缓冲像素坐标（内部换算到虚拟画布）
// 返回：bool，true = 这里有按钮（点下去应该当点击，而不是拖动视角）
// 说明：面板展开（操作说明）时整块都吃点击，点了就是收起，所以一律返回 true。
// ---------------------------------------------------------------------------
bool menuHitAny(double x, double y)
{
	if (menuPage == MP_NONE) return false;
	x = vx(x);
	y = vx(y);
	layout();

	if (helpBtn.has(x, y)) return true;
	if (helpOpen) return true;

	if (menuPage == MP_MAIN) {
		for (int i = 0; i < 4; i++) if (mainBtn[i].has(x, y)) return true;
	}
	else if (menuPage == MP_NET_CHOOSE) {
		return true;			// 选择页整页吃掉
	}
	else if (menuPage == MP_DIFFICULTY) {
		for (int i = 0; i < 2; i++) if (modeBtn[i].has(x, y)) return true;
		for (int i = 0; i < 4; i++) if (boBtn[i].has(x, y)) return true;
		for (int i = 0; i < 6; i++) if (diffBtn[i].has(x, y)) return true;
		for (int i = 0; i < 6; i++) if (targetBtn[i].has(x, y)) return true;
		if (startBtn.has(x, y)) return true;
		if (lanLobbyAvailable() && lanLobbyActive() && fromHall && lanVsBtn.has(x, y)) return true;
	}
	else if (menuPage == MP_SETTINGS) {
		for (int i = 0; i < 12; i++) if (setBtn[i].has(x, y)) return true;
	}
	else if (menuPage == MP_LAN_JOIN) {
		// 联机大厅入口页整页都吃掉，点空白处别让相机跟着飘
		return true;
	}
	else if (menuPage == MP_NET) {
		// 联机中心整页都吃掉：点空白处也别让相机跟着飘
		return true;
	}
	else if (menuPage == MP_SERVER) {
		// 服务器页（输入法/点击都在这一页），整页吃掉，别让相机跟着飘
		return true;
	}
	else if (menuPage == MP_LOOKS) {
		// 外观页里点空白处也不该拖场景（会让相机飘），整页都吃掉
		return true;
	}
	return false;
}

// ---------------------------------------------------------------------------
// 从「联机大厅入口页」真正进大厅
// 参数：direct —— bool，true = 带上 netIP 里的对方 IP 单播直连；false = 纯广播自动发现
// ---------------------------------------------------------------------------
static void enterLanLobbyPage(bool direct)
{
	fromHall = false;
	pendingTable = -1;
	helpOpen = false;
	netIPFocus = false;
	menuPage = MP_NONE;
	if (!lanLobbyAvailable()) {
		pendingIntent = MI_ENTER_HALL;	// 没编联机：直接进馆（由流程层执行）
		menuShowNotice("m_toast", 3.0f);
		return;
	}
	bool ok = direct ? lanLobbyEnterWithIP(netIP) : lanLobbyEnter();
	if (ok) pendingIntent = MI_ENTER_HALL_KEEP_LOBBY;	// 大厅建好后由流程层切到馆内
}

// ---------------------------------------------------------------------------
// 鼠标左键：返回 true 表示点到了菜单里的东西（场景就不用管这次点击了）
// 参数：x / y —— double，鼠标像素坐标
// ---------------------------------------------------------------------------
bool menuClick(double x, double y)
{
	if (menuPage == MP_NONE) return false;

	// 先换算到虚拟画布坐标（按钮矩形都是按 640 高算的）
	x = vx(x);
	y = vx(y);

	layout();

	// 「?」在最上层：面板展开时点它收起，再点一下展开
	if (helpBtn.has(x, y)) {
		helpOpen = !helpOpen;
		audioPlay("ui", 0.5f);
		return true;
	}
	// 面板展开时：点底部「新手教程」就进教程，点别处只负责收起面板，不穿透到下面的按钮
	if (helpOpen) {
		// 按钮矩形要等面板真的画过一次才算得出来；没画过（宽为 0）时一律当「收起」
		if (helpTutBtn.w > 1.0f && helpTutBtn.has(x, y)) {
			helpOpen = false;
			audioPlay("ui", 0.5f);
			pendingIntent = MI_START_TUTORIAL;		// 由流程层开始教程
			return true;
		}
		helpOpen = false;
		return true;
	}

	if (menuPage == MP_MAIN) {
		if (mainBtn[0].has(x, y)) {			// 进入球馆（单机）：切到馆内第三人称走动选台
			audioPlay("ui", 0.5f);
			fromHall = false;
			pendingTable = -1;
			menuPage = MP_NONE;
			helpOpen = false;
			pendingIntent = MI_ENTER_HALL;	// 流程层负责：离开大厅（若在）+ 进馆
			return true;
		}
		if (mainBtn[1].has(x, y)) {			// 联机对战：先进「局域网联机 / 远程联机」选择页
			audioPlay("ui", 0.5f);
			fromHall = false;
			pendingTable = -1;
			helpOpen = false;
			menuPage = MP_NET_CHOOSE;
			return true;
		}
		if (mainBtn[2].has(x, y)) { audioPlay("ui", 0.5f); menuPage = MP_SETTINGS; return true; }
		if (mainBtn[3].has(x, y)) { audioPlay("ui", 0.5f); nickFocus = false; menuPage = MP_LOOKS; return true; }
	}
	else if (menuPage == MP_NET_CHOOSE) {
		if (netChooseBtn[0].has(x, y)) {			// 局域网联机：本地大厅（自动发现 / IP 直连）
			audioPlay("ui", 0.5f);
			fromHall = false;
			pendingTable = -1;
			helpOpen = false;
			menuPage = MP_LAN_JOIN;
			netIP[0] = '\0';
			netIPFocus = false;
			netIPFresh = false;
			netIPBad = false;
			return true;
		}
		if (netChooseBtn[1].has(x, y)) {			// 远程联机：中继 + 房间号
			audioPlay("ui", 0.5f);
			fromHall = false;
			pendingTable = -1;
			helpOpen = false;
			if (lanLobbyActive()) lanLobbyLeave();
			dropNetSession();
			netTab = 1;
			srvFocus = 1;
			srvAddr[0] = '\0';
			srvCode[0] = '\0';
			srvFresh[0] = false;
			srvFresh[1] = false;
			srvAddrTouched = false;
			srvCodeBad = false;
			srvAutoTimer = 10.0f;
			srvCfgOk = serverHostConfigured();
			if (!srvCfgOk) std::cout << "[远程联机] 本机未配置开房环境：" << serverHostConfigError() << std::endl;
			menuPage = MP_NET;
			srvAutoRefresh(true);
			return true;
		}
		if (netChooseBackBtn.has(x, y)) { audioPlay("ui", 0.5f); menuPage = MP_MAIN; return true; }
		return true;
	}
	else if (menuPage == MP_DIFFICULTY) {
		if (modeBtn[0].has(x, y)) { itemMode = false; audioPlay("ui", 0.4f); return true; }
		if (modeBtn[1].has(x, y)) { itemMode = true; audioPlay("ui", 0.4f); return true; }
		static const int boVals[4] = { 1, 3, 5, 7 };
		for (int i = 0; i < 4; i++) {
			if (boBtn[i].has(x, y)) { matchBestOf = boVals[i]; audioPlay("ui", 0.4f); return true; }
		}
		bool lobbyPanel = (lanLobbyAvailable() && lanLobbyActive() && fromHall);
		if (lobbyPanel) {
			// 选邀请对象：0 号按钮 = 任意玩家（公开邀请），后面是具体空闲玩家
			uint32_t cands[5];
			int cn = inviteCandidates(cands);
			if (targetBtn[0].has(x, y)) {
				inviteTargetId = 0;
				audioPlay("ui", 0.4f);
				return true;
			}
			for (int i = 0; i < cn; i++) {
				if (targetBtn[1 + i].has(x, y)) {
					inviteTargetId = cands[i];
					audioPlay("ui", 0.4f);
					return true;
				}
			}
			// 和「和 AI 对练」同一行的按钮：接受邀请 / 取消邀请 / 邀请任意玩家 / 邀请选中玩家
			if (lanVsBtn.has(x, y)) {
				audioPlay("ui", 0.5f);
				uint32_t incFrom = 0;
				int incTable = -1;
				bool incItem = false;
				int incBo = 3;
				if (lanLobbyIncomingInvite(&incFrom, &incTable, &incItem, &incBo)) {
					if (lanLobbyAccept(-1)) {
						fromHall = false;
						pendingTable = -1;
						menuPage = MP_NONE;
					}
				}
				else if (lanLobbyMyInviteTable() >= 0) {
					lanLobbyCancelInvite();
				}
				else if (lanLobbyPublicWait()) {
					// 已接受公开邀请，等发起人确认：这里不给重复点
				}
				else {
					uint32_t tgt = selectedInviteTarget();
					bool canInvite = (tgt != 0) || (cn > 0);
					int bo = (matchBestOf == 1 || matchBestOf == 3 || matchBestOf == 5 || matchBestOf == 7) ? matchBestOf : 3;
					if (canInvite && lanLobbyInvite(pendingTable, tgt, itemMode, bo)) {
						// 发出邀请（或公开邀请），收起面板；HUD 会一直显示邀请状态，Esc 或再开面板可取消
						fromHall = false;
						pendingTable = -1;
						menuPage = MP_NONE;
					}
				}
				return true;
			}
		}
		else {
			// 单机：点 AI 强度只是选中难度（变绿），不再一碰就开局
			for (int i = 0; i < 5; i++) {
				if (diffBtn[i].has(x, y)) {
					aiLevel = i;
					audioPlay("ui", 0.4f);
					return true;
				}
			}
		}
		// 专门的「开始比赛」按钮：选项（模式 / 强度 / 赛制）都选好了，点它才真正开局（和 AI 打）
		if (startBtn.has(x, y)) {
			audioPlay("ui", 0.5f);
			requestStartMatch();
			return true;
		}
		if (diffBtn[5].has(x, y)) {
			// 从球馆选台弹出来的：返回 = 收起面板回到馆里继续逛
			if (fromHall) { fromHall = false; pendingTable = -1; menuPage = MP_NONE; }
			else menuPage = MP_MAIN;
			return true;
		}
	}
	else if (menuPage == MP_SETTINGS) {
		if (setBtn[0].has(x, y)) volumeMaster -= 0.05f;
		if (setBtn[1].has(x, y)) volumeMaster += 0.05f;
		if (volumeMaster < 0.0f) volumeMaster = 0.0f;
		if (volumeMaster > 1.0f) volumeMaster = 1.0f;
		audioSetMaster(volumeMaster);

		if (setBtn[2].has(x, y)) camSens -= 0.1f;
		if (setBtn[3].has(x, y)) camSens += 0.1f;
		if (camSens < 0.3f) camSens = 0.3f;
		if (camSens > 2.0f) camSens = 2.0f;

		if (setBtn[4].has(x, y)) applyFullscreen(!fullscreenOn);
		if (setBtn[5].has(x, y)) applyResolution((resolutionIndex + 1) % 3);

		// 帧率上限：－ / 数值 / ＋ 都能点，数值点了就切下一档（到头绕回）
		if (setBtn[6].has(x, y)) { fpsMode--; if (fpsMode < 0) fpsMode = 0; applyFpsMode(); }
		if (setBtn[7].has(x, y)) { fpsMode++; if (fpsMode > 4) fpsMode = 4; applyFpsMode(); }
		if (setBtn[9].has(x, y)) { fpsMode = (fpsMode + 1) % 5; applyFpsMode(); }

		// 赛制：点一下循环 3 局 2 胜 → 5 局 3 胜 → 7 局 4 胜 → 3 …
		if (setBtn[10].has(x, y)) {
			matchBestOf = (matchBestOf == 3) ? 5 : ((matchBestOf == 5) ? 7 : 3);
		}

		// 怎么打：点一下就从这个设置页直接进新手教程（「已看过」以外的设置都不动）
		if (setBtn[11].has(x, y)) {
			tutorialResetSeen();
			pendingIntent = MI_START_TUTORIAL;		// 由流程层开始教程
			return true;
		}

		if (setBtn[8].has(x, y)) { menuPage = MP_MAIN; return true; }

		return true;			// 设置页里点哪儿都算菜单自己处理
	}
	else if (menuPage == MP_LAN_JOIN) {
		if (lanJoinIpBox.has(x, y)) {			// 点输入框 = 编辑（第一笔整体替换旧内容）
			netIPFocus = true;
			netIPFresh = true;
			netIPBad = false;
			netCursorT = 0.0f;
			audioPlay("ui", 0.3f);
			return true;
		}
		if (lanJoinDirectBtn.has(x, y)) {		// 直接连接：校验 IP 后单播进大厅
			if (ipValid(netIP)) {
				audioPlay("ui", 0.5f);
				netIPBad = false;
				netIPFocus = false;
				enterLanLobbyPage(true);
			}
			else {
				netIPBad = true;
				netIPFocus = true;
				netIPFresh = true;
				audioPlay("ui", 0.3f);
			}
			return true;
		}
		if (lanJoinAutoBtn.has(x, y)) {			// 自动发现：和原来一样广播找同网段队友
			audioPlay("ui", 0.5f);
			netIPBad = false;
			enterLanLobbyPage(false);
			return true;
		}
		if (lanJoinBackBtn.has(x, y)) {
			netIPFocus = false;
			netIPBad = false;
			audioPlay("ui", 0.4f);
			menuPage = MP_NET_CHOOSE;
			return true;
		}
		return true;
	}
	else if (menuPage == MP_NET) {
		// 这里不再有预先的模式 / 赛制选择：都进馆后在球台处设置
		// ---- 旧 tab：远程页不再显示，局域网入口已独立 ----
		if (netTab == 0) {
			for (int i = 0; i < 2; i++) {
				if (netTabBtn[i].has(x, y)) {
					if (netTab != i) {
						netTab = i;
						audioPlay("ui", 0.4f);
					}
					return true;
				}
			}
		}

		// ---- 局域网面板 ----
		if (netTab == 0) {
			if (netScanBtn.has(x, y)) {				// 扫描 / 重新扫描
				netScanStart(2.0f);
				audioPlay("ui", 0.45f);
				return true;
			}

			// 列表里的房：点一行直接进
			int cnt = netScanCount();
			if (cnt > 4) cnt = 4;
			for (int i = 0; i < cnt; i++) {
				if (netRoomBtn[i].has(x, y)) {
					strncpy_s(netIP, sizeof(netIP), netScanIP(i), _TRUNCATE);
					netIPFresh = false;
					netIPBad = false;
					netIPFocus = false;
					netBeginJoin(netIP);
					return true;
				}
			}

			if (netLanIpBox.has(x, y)) {				// 点输入框 = 编辑
				netIPFocus = true;
				netIPFresh = true;
				netIPBad = false;
				netCursorT = 0.0f;
				return true;
			}
			if (netLanJoinBtn.has(x, y)) {				// 加入：已连上就是「开局」
				if (netReady()) {
					netRequestStart();
				}
				else if (ipValid(netIP)) {
					netIPBad = false;
					netIPFocus = false;
					netBeginJoin(netIP);
				}
				else {
					netIPBad = true;
					netIPFocus = true;
					netIPFresh = true;
				}
				return true;
			}
			if (netLanHostBtn.has(x, y)) {				// 建立房间 / 取消房间
				netIPFocus = false;
				if (netStatusCode() == 1) {
					netShutdown();
					std::cout << "[联机] 已取消房间" << std::endl;
				}
				else {
					netBeginHost();
				}
				return true;
			}
		}
		// ---- 远程面板 ----
		else {
			if (netWanAddrBox.has(x, y)) {			// 点地址框：手动输入 / 粘贴服务器地址
				srvFocus = 0;
				srvFresh[0] = true;
				srvAddrTouched = true;
				srvCursorT = 0.0f;
				return true;
			}
			if (netWanCodeBox.has(x, y)) {
				srvFocus = 1;
				srvFresh[1] = true;
				srvCodeBad = false;
				srvCursorT = 0.0f;
				return true;
			}
			if (netWanRefreshBtn.has(x, y)) {			// 刷新：地址空着就重读一次，再问服务器上有哪些房
				if (srvAddr[0] == '\0') srvAutoRefresh(true, true);
				if (srvAddrValid(srvAddr)) {
					netRelayListRooms(srvAddr, 0.8f);
					audioPlay("ui", 0.45f);
				}
				else {
					srvFocus = 0;
					srvFresh[0] = true;
				}
				return true;
			}

			// 列表里的房：点一行就把房间号填进框（地址已经在那儿了，直接进）
			int cnt = netRelayListCount();
			if (cnt > 3) cnt = 3;
			for (int i = 0; i < cnt; i++) {
				if (netRoomBtn[i].has(x, y)) {
					strncpy_s(srvCode, sizeof(srvCode), netRelayListCode(i), _TRUNCATE);
					srvFresh[1] = false;
					srvCodeBad = false;
					if (srvAddrValid(srvAddr)) netBeginServerJoin(srvAddr, srvCode);
					return true;
				}
			}

			if (netWanHostBtn.has(x, y)) {				// 创建房间 / 取消
				bool srvStarting = (serverHostState() == 1 || serverHostState() == 2 || srvHostPending);
				if (netStatusCode() == 1 && netIsHost()) {
					netShutdown();
					serverHostShutdown();
					srvHostPending = false;
					srvAddr[0] = '\0';
					srvCode[0] = '\0';
					srvFresh[0] = false;
					srvAddrTouched = false;
					srvAutoTimer = 10.0f;
					std::cout << "[联机] 已取消服务器房间" << std::endl;
				}
				else if (srvStarting) {
					// 后台正在起中继 / 等 cpolar 地址，按钮此时不可点
				}
				else if (!srvCfgOk) {
					// 本机缺 Python / relay_server.py / cpolar / authtoken：禁用创建房间
				}
				else {
					audioPlay("ui", 0.45f);
					dropNetSession();			// 清掉上一次失败 / 连接状态，但不动 ServerHost（下面单独重启）
					srvHostPending = false;
					srvAddr[0] = '\0';
					srvFresh[0] = false;
					srvAddrTouched = false;
					srvCodeBad = false;
					serverHostShutdown();
					serverHostBegin();
				}
				return true;
			}
			if (netWanJoinBtn.has(x, y)) {				// 进入房间
				if (srvAddr[0] == '\0') srvAutoRefresh(true, true);
				if (!srvAddrValid(srvAddr)) {
					srvFocus = 0;
					srvFresh[0] = true;
				}
				else if (strlen(srvCode) == 6) {
					srvCodeBad = false;
					srvFresh[1] = false;
					netBeginServerJoin(srvAddr, srvCode);
				}
				else {
					srvCodeBad = true;
					srvFocus = 1;
					srvFresh[1] = true;
				}
				return true;
			}
		}

		if (netBtn[3].has(x, y)) {					// 返回「联机对战」选择页
			netIPFocus = false;
			dropNetSession();
			serverHostShutdown();
			srvHostPending = false;
			srvAddrTouched = false;
			audioPlay("ui", 0.4f);
			menuPage = MP_NET_CHOOSE;
			return true;
		}
		return true;
	}
	else if (menuPage == MP_SERVER) {
		const char* rc = netRoomCode();
		bool inLobby = (rc != NULL && rc[0] != '\0') || netReady();

		if (inLobby) {
			// 右上角：房主解散整个房间，其他人只退出自己
			if (srvLeaveBtn.has(x, y)) {
				bool wasHost = netIsHost();
				netLeaveRoom();
				if (wasHost) {
					serverHostShutdown();
					srvHostPending = false;
					srvAddr[0] = '\0';
					srvAutoTimer = 10.0f;
				}
				audioPlay("ui", 0.5f);
				menuPage = MP_NET;
				return true;
			}
			// 两人到齐后主循环会自动进入球馆大厅，这里不用再点开始
			return true;
		}

		// 不在房里（理论上不该出现）：返回按钮能回去
		if (netBtn[3].has(x, y)) { menuPage = MP_NET; return true; }
		return true;
	}
	else if (menuPage == MP_LOOKS) {
		// 联机昵称输入框：点进去开始编辑（再点别处 / 选头像时自动收起焦点）
		if (nickBox.has(x, y)) {
			nickFocus = true;
			srvCursorT = 0.0f;
			audioPlay("ui", 0.35f);
			return true;
		}
		nickFocus = false;
		// 选头像：存下来立刻刷到小人的脸上
		for (int i = 0; i < AVATAR_COUNT && i < 8; i++) {
			if (lookBtn[i].has(x, y)) {
				lookLocal.avatar = i;
				lookApplyFaces();
				audioPlay("ui", 0.45f);
				return true;
			}
		}
		// 选球色
		for (int i = 0; i < LOOK_SWATCH_COUNT; i++) {
			if (ballSw[i].has(x, y)) {
				lookLocal.ball = BALL_SWATCH[i];
				lookApplyScene();
				audioPlay("ui", 0.45f);
				return true;
			}
		}
		// 选拖尾色
		for (int i = 0; i < LOOK_SWATCH_COUNT; i++) {
			if (trailSw[i].has(x, y)) {
				lookLocal.trail = TRAIL_SWATCH[i];
				lookApplyScene();
				audioPlay("ui", 0.45f);
				return true;
			}
		}
		// 选球衣主色：立刻刷到自己角色身上（球馆里 / 比赛里 / 联机对局都生效）
		for (int i = 0; i < LOOK_SWATCH_COUNT; i++) {
			if (bodySw[i].has(x, y)) {
				lookLocal.body = BODY_SWATCH[i];
				lookApplyBodies();
				audioPlay("ui", 0.45f);
				return true;
			}
		}
		if (lookBack.has(x, y)) {
			nickFocus = false;
			menuPage = MP_MAIN;
			return true;
		}
		// 点到外观页其它空白处：取消输入框编辑态，但别让鼠标拖动场景
		nickFocus = false;
		return true;
	}
	return false;
}

// ---------------------------------------------------------------------------
// 键盘：返回 true 表示这个键被菜单吃掉了（不要再传给比赛逻辑）
// ---------------------------------------------------------------------------
// ---------------------------------------------------------------------------
// Ctrl+V：把剪贴板里的地址粘进「当前哪个框」
// 返回：bool，true = 这次粘贴被菜单吃掉了（不在输入页 / 剪贴板是空的返回 false）
// 说明：剪贴板里常混着空格、换行、http:// 前缀和中文说明，这里按目标框的字符集
//       逐个筛一遍再写进去，粘完光标照常闪，用户还能继续用键盘改。
// ---------------------------------------------------------------------------
bool menuPaste()
{
	if (menuPage != MP_NET && menuPage != MP_LAN_JOIN) return false;

	const char* raw = glfwGetClipboardString(gWindow);
	if (raw == NULL || raw[0] == '\0') return false;

	char buf[128];
	int n = 0;

	if (menuPage == MP_LAN_JOIN || netTab == 0) {
		// IP 框：只要数字和点，最长 15 位（255.255.255.255）
		for (const char* p = raw; *p != '\0' && n < 15; ++p)
			if ((*p >= '0' && *p <= '9') || *p == '.') buf[n++] = *p;
		buf[n] = '\0';
		if (n == 0) return false;
		snprintf(netIP, sizeof(netIP), "%s", buf);
		netIPFocus = true;
		netIPFresh = false;					// 粘进来的内容不该被下一次按键整体替换
		netIPBad = false;
		return true;
	}

	// 服务器页：粘贴优先从文字里提取地址 + 6 位房间号；单独粘地址/房间号也都支持
	if (menuPage == MP_NET && netTab == 1) {
		char a[64], c[8];
		bool gotA = srvExtractAddr(raw, a, (int)sizeof(a));
		if (gotA) {
			snprintf(srvAddr, sizeof(srvAddr), "%s", a);
			srvAddrTouched = true;			// 粘进来的地址也算手动输入，别被自动读取覆盖
			srvFresh[0] = false;
		}
		if (srvExtractCode(raw, c, (int)sizeof(c))) {
			snprintf(srvCode, sizeof(srvCode), "%s", c);
			srvFresh[1] = false;
			srvCodeBad = false;
			return true;
		}
		if (gotA) return true;
	}

	// 房间号：字母数字，统一转大写，最多 6 位
	for (const char* p = raw; *p != '\0' && n < 6; ++p) {
		char c = *p;
		if (c >= 'a' && c <= 'z') c = (char)(c - 'a' + 'A');
		bool ok = (c >= '0' && c <= '9') || (c >= 'A' && c <= 'Z');
		if (ok) buf[n++] = c;
	}
	buf[n] = '\0';
	if (n == 0) return false;
	snprintf(srvCode, sizeof(srvCode), "%s", buf);
	srvFresh[1] = false;
	srvCodeBad = false;
	return true;
}

// ---------------------------------------------------------------------------
// 联机大厅入口页的 IP 输入：数字 / 小数点 / Backspace / Delete
// 参数：key —— int，GLFW 键码
// 返回：bool，true = 这个键已经被输入框吃掉；false = 不是编辑 IP 的键，交给上层处理
// ---------------------------------------------------------------------------
static bool lanIpEditKey(int key)
{
	int digit = -1;
	if (key >= GLFW_KEY_0 && key <= GLFW_KEY_9)   digit = key - GLFW_KEY_0;
	if (key >= GLFW_KEY_KP_0 && key <= GLFW_KEY_KP_9) digit = key - GLFW_KEY_KP_0;

	if (digit >= 0) {
		if (!netIPFocus || netIPFresh) netIP[0] = '\0';
		netIPFocus = true;
		netIPFresh = false;
		netIPBad = false;
		size_t n = strlen(netIP);
		if (n < 15) {
			netIP[n] = (char)('0' + digit);
			netIP[n + 1] = '\0';
		}
		return true;
	}
	if (key == GLFW_KEY_PERIOD || key == GLFW_KEY_KP_DECIMAL ||
	    key == GLFW_KEY_KP_SUBTRACT || key == GLFW_KEY_KP_DIVIDE) {
		if (!netIPFocus || netIPFresh) netIP[0] = '\0';
		netIPFocus = true;
		netIPFresh = false;
		netIPBad = false;
		size_t n = strlen(netIP);
		if (n < 15) {
			netIP[n] = '.';
			netIP[n + 1] = '\0';
		}
		return true;
	}
	if (key == GLFW_KEY_BACKSPACE) {
		netIPFocus = true;
		netIPBad = false;
		if (netIPFresh) {
			netIP[0] = '\0';
			netIPFresh = false;
		}
		else {
			size_t n = strlen(netIP);
			if (n > 0) netIP[n - 1] = '\0';
		}
		return true;
	}
	if (key == GLFW_KEY_DELETE) {
		netIP[0] = '\0';
		netIPFocus = true;
		netIPFresh = false;
		netIPBad = false;
		return true;
	}
	return false;
}

bool menuKey(int key)
{
	if (menuPage == MP_NONE) return false;

	if (key == GLFW_KEY_ESCAPE) {
		// 操作说明展开着 → Esc 只收面板，不退出 / 不返回
		if (menuPage == MP_LOOKS) nickFocus = false;
		if (helpOpen) {
			helpOpen = false;
			return true;
		}
		if (menuPage == MP_MAIN) {
			glfwSetWindowShouldClose(gWindow, GL_TRUE);	// 主菜单按 Esc 退出程序
		}
		else if (menuPage == MP_NET_CHOOSE) {
			menuPage = MP_MAIN;
		}
		else if (menuPage == MP_SERVER) {
			bool wasHost = netIsHost();
			dropNetSession();							// 匹配中按 Esc = 中断匹配
			if (wasHost) {
				serverHostShutdown();
				srvHostPending = false;
				srvAddr[0] = '\0';
				srvAutoTimer = 10.0f;
			}
			menuPage = MP_NET;
		}
		else if (menuPage == MP_LAN_JOIN) {
			netIPFocus = false;
			netIPBad = false;
			menuPage = MP_NET_CHOOSE;
			return true;
		}
		else if (menuPage == MP_NET) {
			dropNetSession();
			serverHostShutdown();
			srvHostPending = false;
			srvAddrTouched = false;
			menuPage = MP_NET_CHOOSE;
		}
		else if (menuPage == MP_DIFFICULTY && fromHall) {
			fromHall = false;							// 从球馆选台弹出来的：Esc 回馆里
			pendingTable = -1;
			menuPage = MP_NONE;
		}
		else {
			menuPage = MP_MAIN;
		}
		return true;
	}

	if (key == GLFW_KEY_ENTER && menuPage == MP_MAIN) {
		// 主菜单回车 = 进入球馆（老朋友快捷路径；单机入口，流程层负责先离开大厅）
		fromHall = false;
		pendingTable = -1;
		menuPage = MP_NONE;
		pendingIntent = MI_ENTER_HALL;
		return true;
	}
	if (key == GLFW_KEY_ENTER && menuPage == MP_DIFFICULTY) {
		// 对战设置页回车 = 按当前选好的模式 / 强度 / 赛制直接开始比赛
		requestStartMatch();
		return true;
	}

	// ---- 外观页：昵称输入框编辑（字母 / 数字 / '-'，最多 12 个字符）----
	if (menuPage == MP_LOOKS) {
		if (!nickFocus) return false;		// 没在编辑昵称时放行 F12 等按键
		if (key == GLFW_KEY_ENTER || key == GLFW_KEY_KP_ENTER) {
			nickFocus = false;
			return true;
		}
		if (key == GLFW_KEY_BACKSPACE) {
			char buf[16];
			snprintf(buf, sizeof(buf), "%s", lanLobbyMyNickname());
			size_t n = strlen(buf);
			if (n > 0) buf[n - 1] = '\0';
			lanLobbySetNickname(buf);
			return true;
		}
		if (key == GLFW_KEY_DELETE) {
			lanLobbySetNickname("");
			return true;
		}
		char ch = 0;
		if (key >= GLFW_KEY_A && key <= GLFW_KEY_Z) ch = (char)('A' + (key - GLFW_KEY_A));
		else if (key >= GLFW_KEY_0 && key <= GLFW_KEY_9) ch = (char)('0' + (key - GLFW_KEY_0));
		else if (key >= GLFW_KEY_KP_0 && key <= GLFW_KEY_KP_9) ch = (char)('0' + (key - GLFW_KEY_KP_0));
		else if (key == GLFW_KEY_MINUS || key == GLFW_KEY_KP_SUBTRACT) ch = '-';
		if (ch != 0) {
			char buf[16];
			snprintf(buf, sizeof(buf), "%s", lanLobbyMyNickname());
			size_t n = strlen(buf);
			if (n < 12) {
				buf[n] = ch;
				buf[n + 1] = '\0';
				lanLobbySetNickname(buf);
			}
		}
		return true;
	}

	if (menuPage == MP_LAN_JOIN) {
		if (lanIpEditKey(key)) return true;
		if (key == GLFW_KEY_ENTER || key == GLFW_KEY_KP_ENTER) {
			if (ipValid(netIP)) {
				netIPBad = false;
				netIPFocus = false;
				enterLanLobbyPage(true);			// 回车 = 直接连接
			}
			else {
				netIPBad = true;
				netIPFocus = true;
				netIPFresh = true;
			}
			return true;
		}
		return true;				// 其它键在大厅入口页也吃掉，别漏到镜头控制
	}

	// ---- 联机中心：局域网 tab 改 IP，远程 tab 改地址/房间号 ----
	if (menuPage == MP_NET) {
		// ============ 局域网：只认数字和点 ============
		if (netTab == 0) {
			// 主键盘和小键盘的数字都认（小键盘的键值不在 '0'~'9' 那一段里）
			int digit = -1;
			if (key >= GLFW_KEY_0 && key <= GLFW_KEY_9)   digit = key - GLFW_KEY_0;
			if (key >= GLFW_KEY_KP_0 && key <= GLFW_KEY_KP_9) digit = key - GLFW_KEY_KP_0;

			if (digit >= 0) {
				if (!netIPFocus || netIPFresh) {		// 刚进编辑：第一笔就整体替换旧地址
					netIP[0] = '\0';
				}
				netIPFocus = true;
				netIPFresh = false;
				netIPBad = false;
				size_t n = strlen(netIP);
				if (n < 15) {						// "255.255.255.255" 正好 15 个字符
					netIP[n] = (char)('0' + digit);
					netIP[n + 1] = '\0';
				}
				return true;
			}

			if (key == GLFW_KEY_PERIOD || key == GLFW_KEY_KP_DECIMAL ||
			    key == GLFW_KEY_KP_SUBTRACT || key == GLFW_KEY_KP_DIVIDE) {
				if (!netIPFocus || netIPFresh) {
					netIP[0] = '\0';
				}
				netIPFocus = true;
				netIPFresh = false;
				netIPBad = false;
				size_t n = strlen(netIP);
				if (n < 15) {
					netIP[n] = '.';
					netIP[n + 1] = '\0';
				}
				return true;
			}

			if (key == GLFW_KEY_BACKSPACE) {		// 逐位删
				netIPFocus = true;
				netIPBad = false;
				if (netIPFresh) {					// 还没输入过：清空整个旧地址
					netIP[0] = '\0';
					netIPFresh = false;
				}
				else {
					size_t n = strlen(netIP);
					if (n > 0) netIP[n - 1] = '\0';
				}
				return true;
			}

			if (key == GLFW_KEY_DELETE) {			// 一键清空
				netIP[0] = '\0';
				netIPFocus = true;
				netIPFresh = false;
				netIPBad = false;
				return true;
			}

			if (key == GLFW_KEY_ENTER || key == GLFW_KEY_KP_ENTER) {
				if (netReady()) {
					netRequestStart();				// 已连上 → 开局
				}
				else if (ipValid(netIP)) {
					netIPBad = false;
					netIPFocus = false;
					netBeginJoin(netIP);			// 还没连 → 按当前 IP 去连
				}
				else {
					netIPBad = true;				// 格式不对，不浪费一次连接超时
					netIPFocus = true;
					netIPFresh = true;
				}
				return true;
			}

			return true;			// 局域网 tab 把其它键都吃掉，别漏到比赛逻辑
		}

		// ============ 远程：地址框和房间号框都能输入，Tab 切换焦点 ============
		if (key == GLFW_KEY_TAB) {
			srvFocus = (srvFocus == 0) ? 1 : 0;
			srvFresh[srvFocus] = true;
			srvCursorT = 0.0f;
			srvCodeBad = false;
			return true;
		}

		if (srvFocus == 0) {
			char ch = 0;
			if (key >= GLFW_KEY_A && key <= GLFW_KEY_Z)              ch = (char)('a' + (key - GLFW_KEY_A));
			else if (key >= GLFW_KEY_0 && key <= GLFW_KEY_9)         ch = (char)('0' + (key - GLFW_KEY_0));
			else if (key >= GLFW_KEY_KP_0 && key <= GLFW_KEY_KP_9)   ch = (char)('0' + (key - GLFW_KEY_KP_0));
			else if (key == GLFW_KEY_PERIOD || key == GLFW_KEY_KP_DECIMAL) ch = '.';
			else if (key == GLFW_KEY_MINUS || key == GLFW_KEY_KP_SUBTRACT) ch = '-';
			else if (key == GLFW_KEY_SEMICOLON) ch = ':';	// 不用按 Shift，直接打冒号

			if (ch != 0) {
				if (srvFresh[0]) { srvAddr[0] = '\0'; srvFresh[0] = false; }
				size_t n = strlen(srvAddr);
				if (n + 1 < sizeof(srvAddr)) {
					srvAddr[n] = ch;
					srvAddr[n + 1] = '\0';
				}
				srvAddrTouched = true;
				return true;
			}
			if (key == GLFW_KEY_BACKSPACE) {
				if (srvFresh[0]) {
					srvAddr[0] = '\0';
					srvFresh[0] = false;
				}
				else {
					size_t n = strlen(srvAddr);
					if (n > 0) srvAddr[n - 1] = '\0';
				}
				srvAddrTouched = true;
				return true;
			}
			if (key == GLFW_KEY_DELETE) {
				srvAddr[0] = '\0';
				srvFresh[0] = false;
				srvAddrTouched = true;
				return true;
			}
		}
		else {
			char* buf = srvCode;
			size_t cap = 6;
			bool& fresh = srvFresh[1];

			char ch = 0;
			if (key >= GLFW_KEY_A && key <= GLFW_KEY_Z) {
				ch = (char)('A' + (key - GLFW_KEY_A));		// 房间号一律大写，口头报号不容易错
			}
			else if (key >= GLFW_KEY_0 && key <= GLFW_KEY_9)          ch = (char)('0' + (key - GLFW_KEY_0));
			else if (key >= GLFW_KEY_KP_0 && key <= GLFW_KEY_KP_9)    ch = (char)('0' + (key - GLFW_KEY_KP_0));

			if (ch != 0) {
				if (fresh) { buf[0] = '\0'; fresh = false; }
				size_t n = strlen(buf);
				if (n < cap) {
					buf[n] = ch;
					buf[n + 1] = '\0';
				}
				srvCodeBad = false;
				srvFresh[1] = false;
				return true;
			}

			if (key == GLFW_KEY_BACKSPACE) {
				if (fresh) { buf[0] = '\0'; }		// 还没输入过：一下清空旧内容
				else {
					size_t n = strlen(buf);
					if (n > 0) buf[n - 1] = '\0';
				}
				srvFresh[1] = false;
				srvCodeBad = false;
				return true;
			}

			if (key == GLFW_KEY_DELETE) {
				buf[0] = '\0';
				srvFresh[1] = false;
				srvCodeBad = false;
				return true;
			}
		}

		if (key == GLFW_KEY_ENTER || key == GLFW_KEY_KP_ENTER) {
			if (srvAddr[0] == '\0') srvAutoRefresh(true, true);
			if (!srvAddrValid(srvAddr)) {
				srvFocus = 0;
				srvFresh[0] = true;
				srvCursorT = 0.0f;
				srvCodeBad = false;
				return true;
			}
			if (strlen(srvCode) == 6) {
				srvCodeBad = false;
				srvFresh[1] = false;
				netBeginServerJoin(srvAddr, srvCode);	// 填了 6 位房间号 = 进房
			}
			else {
				srvCodeBad = true;
				srvFocus = 1;
				srvFresh[1] = true;
				srvCursorT = 0.0f;
			}
			return true;
		}

		return true;			// 其它键留给 F12 截图之类
	}

	// ---- 房间等待页：两人到齐后自动进馆，不需要按 Enter 开局 ----
	if (menuPage == MP_SERVER) {
		return true;
	}

	// 设置页也能用左右键微调
	if (menuPage == MP_SETTINGS) {
		if (key == GLFW_KEY_LEFT) volumeMaster -= 0.05f;
		if (key == GLFW_KEY_RIGHT) volumeMaster += 0.05f;
		if (volumeMaster < 0.0f) volumeMaster = 0.0f;
		if (volumeMaster > 1.0f) volumeMaster = 1.0f;
		audioSetMaster(volumeMaster);
	}

	return false;			// 其它键交给外面的逻辑（比如 F12 截图）
}

// ---------------------------------------------------------------------------
// 窗口 / 全屏切换（显示设置用）
// 参数：on —— bool，true = 全屏（用主显示器当前分辨率），false = 回到窗口
// ---------------------------------------------------------------------------
void applyFullscreen(bool on)
{
	if (gWindow == NULL) return;

	if (on) {
		GLFWmonitor* mon = glfwGetPrimaryMonitor();
		const GLFWvidmode* mode = (mon != NULL) ? glfwGetVideoMode(mon) : NULL;
		if (mode != NULL) {
			glfwSetWindowMonitor(gWindow, mon, 0, 0, mode->width, mode->height, mode->refreshRate);
			fullscreenOn = true;
		}
	}
	else {
		glfwSetWindowMonitor(gWindow, NULL, 80, 60, 1000, 640, 0);
		fullscreenOn = false;
		resolutionIndex = 0;
	}
}

// ---------------------------------------------------------------------------
// 改窗口分辨率（窗口模式下才有意义）
// 参数：idx —— int，0 = 1000x640，1 = 1280x800，2 = 1600x900
// ---------------------------------------------------------------------------
void applyResolution(int idx)
{
	if (gWindow == NULL) return;
	if (idx < 0) idx = 0;
	if (idx > 2) idx = 2;
	resolutionIndex = idx;

	static const int sizes[3][2] = { { 1000, 640 }, { 1280, 800 }, { 1600, 900 } };
	glfwSetWindowSize(gWindow, sizes[idx][0], sizes[idx][1]);
}



