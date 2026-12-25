// ===========================================================================
// ui/MenuInput.cpp —— 菜单·交互输入（鼠标 / 键盘 / 粘贴）
//
//   · menuHitAny  鼠标是否压在可点区域上
//   · menuClick   鼠标左键：按 layout() 矩形判定按钮
//   · menuKey      键盘：导航 / 文本输入 / 快捷键（Ctrl+V 粘贴、回车确认、Esc 返回）
//   · menuPaste / lanIpEditKey  各输入框的粘贴与编辑
//   · enterLanLobbyPage  联机大厅入口页：带着 netIP 进大厅（抛 MI_ENTER_HALL_KEEP_LOBBY 或提示）
//   · menuTypeIP（自检）、dropNetSession、ipValid
// 只改菜单状态 + 抛意图（MenuIntent），不直接切 gameState / 不开局（由 app/GameFlow 执行）
// ===========================================================================
#include "MenuInternal.h"
#include "Hud.h"
#include "../core/Globals.h"
#include "../game/Appearance.h"
#include "../game/Match.h"
#include "../net/NetGame.h"
#include "../net/LanLobby.h"
#include "../net/ServerHost.h"
#include "../audio/Audio.h"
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
void dropNetSession()
{
	if (netStatusCode() != 0) netShutdown();
}
// ---------------------------------------------------------------------------
// 判断一个字符串是不是合法的 IPv4 地址
// 参数：s —— const char*，待检查的字符串，例如 "192.168.1.7"
// 返回：bool，true = 4 段齐全、每段 0~255、没有多余字符，可以直接拿去连接
// ---------------------------------------------------------------------------
bool ipValid(const char* s)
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
void enterLanLobbyPage(bool direct)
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
bool lanIpEditKey(int key)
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
