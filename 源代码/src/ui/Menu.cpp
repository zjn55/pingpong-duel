// ===========================================================================
// ui/Menu.cpp —— 主菜单（单机 / 联机 / 设置）·核心：状态、布局、更新与暂停浮层
//
// 本文件只保留「菜单状态 + 布局计算 + 按钮基础画法 + 暂停浮层 + 每帧更新」；
// 其余菜单代码已按职责拆到同目录：
//   ui/MenuServer.cpp   服务器地址 / 房间号的自动读取与校验
//   ui/MenuDraw.cpp     键盘示意图、操作说明面板、字形文字、输入框、头像徽标等绘制小组件
//   ui/MenuPages.cpp    各页面整套绘制（menuDraw）
//   ui/MenuInput.cpp    鼠标 / 键盘 / 粘贴交互与意图抛出
//   ui/MenuInternal.h   以上文件共享的菜单私有状态与函数声明（不对外）
// 对外接口见 ui/Menu.h；切状态 / 开局 / 进馆由 app/GameFlow 消费意图后执行。
// ===========================================================================
#include "MenuInternal.h"
#include "Hud.h"
#include "Menu.h"
#include "../core/Globals.h"
#include "../game/Match.h"
#include "../game/Appearance.h"
#include "../audio/Audio.h"
#include "../net/NetGame.h"
#include "../net/LanLobby.h"
#include "../net/ServerHost.h"
#include "../ui/Tutorial.h"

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
bool fromHall = false;
int pendingTable = -1;

// ---------------------------------------------------------------------------
// 虚拟画布：整个菜单按「640 高」设计（跟 HUD 的基准一致），画的时候投影再缩放到
// 真实窗口。这样 1080 全屏下按钮、字号、键盘示意图一起变大，小窗口里也不会挤成一团。
// 鼠标坐标进来时也要按同一个比例换算，不然点击位置会整体偏。
// ---------------------------------------------------------------------------
// 真实帧缓冲像素 → 虚拟画布像素
double hoverX = -1.0;			// 鼠标位置（悬浮高亮用）
double hoverY = -1.0;
float toastTimer = 0.0f;			// 底部提示条剩余时间
const char* toastTex = "m_toast";	// 提示条显示哪张文字贴图（联机异常时会被换掉）

// 布局结果（每帧算一次）
Rect panelRect;
Rect mainBtn[5];			// 进入球馆 / 联机对战 / 服务器联机 / 设置 / 外观
Rect modeBtn[2];			// 对战设置页：经典模式 / 道具模式
Rect boBtn[4];			// 对战设置页：单局 / 3 局 2 胜 / 5 局 3 胜 / 7 局 4 胜
Rect diffBtn[6];			// 入门 / 简单 / 普通 / 困难 / 大师 / 返回
Rect targetBtn[6];		// 联机大厅：邀请对象（[0] = 任意玩家/公开邀请，[1..5] = 其他空闲玩家）
uint32_t inviteTargetId = 0;	// 当前选中的邀请对象 playerId（0 = 公开邀请任意玩家）
Rect startBtn;			// 对战设置页：「开始比赛 / 和 AI 对练」独立按钮
Rect lanVsBtn;			// 与「和 AI 对练」同一行：「邀请任意玩家 / 邀请对方 / 接受邀请」按钮
Rect nickBox;			// 外观页：联机昵称输入框
bool nickFocus = false;	// true = 昵称输入框在编辑态
float nickCursorT = 0.0f;	// 昵称输入框光标闪烁计时
Rect setBtn[12];			// 音量- 音量+ 灵敏度- 灵敏度+ 显示 分辨率 帧率- 帧率+ 返回 帧率数值 赛制 新手教程
Rect netBtn[4];			// 联机中心：只用到 [3]（返回）
Rect lookBtn[8];			// 8 个表情头像
Rect ballSw[6];			// 球色色块
Rect trailSw[6];			// 拖尾色色块
Rect bodySw[6];			// 球衣主色色块
Rect lookBack;			// 外观页的返回
Rect helpBtn;			// 右上角「?」操作说明按钮
Rect helpTutBtn;		// 操作说明面板底部的「新手教程」按钮（面板画的时候算，点击时用）


// 左上角「我的头像」：头像 + 一颗球绕着头像转圈（球色 / 拖尾色都用玩家自己选的）

// 操作说明面板（点「?」展开，Esc 或再点一下收起来）
bool helpOpen = false;

// ---- 单机对局暂停浮层 ----
bool pauseOn = false;			// true = 对局已暂停（暂停浮层显示中）
Rect pauseFrameBtn;				// 对局中右上角「暂停」按钮
Rect pauseBtn[3];				// 暂停浮层：继续游戏 / 结束对局 / 返回菜单
Rect pausePanel;					// 暂停浮层面板

// 联机页的 IP 输入（点一下输入框就能改，Esc 返回）
// 编辑规则：点进输入框之后的第一笔输入会整体替换旧地址（不用先按一堆 Backspace）
//           之后 Backspace 逐位删、Delete 一键清空、主键盘和小键盘的数字都认
char netIP[32] = "127.0.0.1";
bool netIPFocus = false;		// true = 输入框在编辑态（边框高亮、光标闪烁）
bool netIPFresh = false;		// true = 下一笔输入整体替换（刚点进框 / 刚敲第一个键）
bool netIPBad = false;		// true = 地址格式不对（状态行显示红字）
float netCursorT = 0.0f;		// 光标闪烁计时（秒）

// 本机地址缓存（联机页显示用）：每 2 秒刷一次，别每帧都去解析主机名
// 带网卡信息：真实 WLAN/以太网排在前面，VMware/Hyper-V/WSL 等虚拟网卡排在后面并标记
NetLocalIP netMyIP[8];
int  netMyIPCount = 0;
float netMyIPTimer = 10.0f;	// 初值给大一点，进页面第一帧就取一次

// ---- 服务器联机页（服务器地址 + 房间号，均可手输，也支持自动读取）----
// 服务器地址可从环境变量 / server_addr.txt / 剪贴板自动读取，也可以直接点击
// 地址框手动输入或 Ctrl+V 粘贴；手动改过的地址不会被后台自动读取覆盖。
char srvAddr[64] = "";			// 服务器地址（host:port）
char srvCode[8] = "";			// 6 位房间号（大写字母 + 数字）
int  srvFocus = 1;				// 0 = 服务器地址框，1 = 房间号框
bool srvFresh[2] = { false, false };	// true = 下一笔输入整体替换旧内容
bool srvAddrTouched = false;		// true = 玩家手动改过地址，自动读取不再覆盖
bool srvCodeBad = false;			// true = 房间号不是 6 位
float srvCursorT = 0.0f;			// 光标闪烁计时
float srvAutoTimer = 10.0f;		// 自动读取地址的节拍（进页面立刻读一次）
bool  srvCfgOk = false;			// 本机是否配好 Python + relay + cpolar 登录（决定「创建房间」能不能点）
bool  srvHostPending = false;	// 游戏内服务器已就绪，等这一帧去连本机中继建房
float srvCfgTimer = 1.0f;		// 后台每秒复查一次开房环境（装好 cpolar 不用重启游戏）








// ---- 多人房间：建房赛制 + 大厅 ----
// srvBo 存「整场打几局」：1 单局 / 3 / 5 / 7（赢一半局数拿下整场，和 matchBestOf 同一个口径）
int  srvBo = 3;
Rect srvLeaveBtn;				// 大厅右上角：离开房间 / 解散房间
Rect srvStartBtn;				// 大厅底部：房主「开始比赛」
float srvLobbyT = 0.0f;			// 大厅动画计时（信号格呼吸、等待点点点）

// ---- 联机中心页：上面选模式/赛制，下面两个 tab 展开各自的「找房」面板 ----
// netTab：0 = 局域网（同一 WiFi，广播找房）1 = 远程（中继 + 房间号）
int  netTab = 0;
Rect netTabBtn[2];				// 局域网联机 / 远程联机
Rect netModeBtn;					// 模式：经典 / 道具（建房的一方定）
Rect netBoBtn[4];				// 赛制：单局 / 3 / 5 / 7
Rect netScanBtn;					// 局域网：「扫描房间」按钮（也是「重新扫描」）
Rect netRoomBtn[8];				// 房间列表：2 列 × 4 行，局域网 8 个、远程 6 个（用前几个）
Rect netLanJoinBtn;				// 局域网：手填 IP 后「加入房间」
Rect netLanHostBtn;				// 局域网：「建立房间」（等别人扫到我）
Rect netLanIpBox;				// 局域网：对方 IP 输入框
Rect netWanAddrBox;				// 远程：服务器地址输入框
Rect netWanCodeBox;				// 远程：房间号输入框
Rect netWanRefreshBtn;			// 远程：「刷新房间」
Rect netWanHostBtn;				// 远程：「创建房间」
Rect netWanJoinBtn;				// 远程：「进入房间」

// ---- 联机大厅入口页（自动发现 / 输入对方 IP 直连）----
Rect lanJoinIpBox;				// 对方 IP 输入框
Rect lanJoinDirectBtn;			// 「直接连接」
Rect lanJoinAutoBtn;				// 「自动发现」
Rect lanJoinBackBtn;				// 「返回」

// ---- 联机对战入口页（先选 局域网联机 / 远程联机）----
Rect netChooseBtn[2];			// 0 局域网联机 / 1 远程联机
Rect netChooseBackBtn;			// 「返回」

// ---------------------------------------------------------------------------
// 算布局：所有按钮的位置都从当前窗口尺寸推出来，窗口缩放后照常能点
// ---------------------------------------------------------------------------
void layout()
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
void drawButton(const Rect& r, const char* label, float textH, bool active)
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
void drawPlayerButton(const Rect& r, uint32_t playerId, bool active)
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
void drawButtonDim(const Rect& r, const char* label, float textH)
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
// 画标题 + 副标题
// ---------------------------------------------------------------------------
void drawTitle(const char* title, const char* sub)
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
MenuIntent pendingIntent = MI_NONE;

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
void pauseLayout()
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
void requestStartMatch()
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
// 头像 / 色块的几个小工具
// ---------------------------------------------------------------------------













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
