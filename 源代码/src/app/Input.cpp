// ===========================================================================
// app/Input.cpp —— 窗口输入回调：键盘 / 鼠标 / 光标 / 滚轮 / 帧缓冲尺寸 / 焦点
//   对外见 Input.h；菜单/球馆/对局各状态下的按键与点击分发都在这里
// ===========================================================================
#ifdef _WIN32
#include <windows.h>
#include <timeapi.h>			// timeBeginPeriod：让帧率限制器的 Sleep 精确到 1ms
#endif
#include "Angel.h"
#include <glm/glm.hpp>
#include <glm/gtc/matrix_transform.hpp>
#include <iostream>
#include <fstream>
#include <string>
#include <vector>
#include <algorithm>
#include <cstring>
#include <cstdio>
#include <cmath>

#include "TriMesh.h"
#include "Camera.h"
#include "stb_image.h"

#include "core/Globals.h"
#include "app/GameFlow.h"
#include "app/AutoTest.h"
#include "core/Renderer.h"
#include "core/SceneGraph.h"
#include "world/Person.h"
#include "world/Scene.h"
#include "world/Hall.h"
#include "world/Scoreboard.h"
#include "game/Ball.h"
#include "game/Match.h"
#include "game/Appearance.h"
#include "game/HallWalk.h"
#include "ui/Hud.h"
#include "ui/HallHud.h"
#include "ui/Menu.h"
#include "ui/Tutorial.h"
#include "audio/Audio.h"
#include "net/NetGame.h"
#include "net/ServerHost.h"
#include "net/LanLobby.h"
#include "app/Input.h"

// 鼠标点击判定（GS_HALL 用）：按下位置和累计移动量，区分「点击选台」和「拖动转视角」
static double pressX = 0.0, pressY = 0.0, pressMoved = 0.0;

// ---------------------------------------------------------------------------
// 相机调试：把「相机相对人物的偏移」打到控制台，方便记录最佳位置
// 参数：tag —— const char*，这次是「调整」还是「复位」
// ---------------------------------------------------------------------------
static void printCamOffset(const char* tag)
{
	char buf[256];
	sprintf_s(buf, sizeof(buf),
		"[相机] %s → 相对人物偏移 (x=%.2f, y=%.2f, z=%.2f)  偏航 %.1f°  俯仰 %.1f°",
		tag, camOffset.x, camOffset.y, camOffset.z, playYaw, playPitch);
	std::cout << buf << std::endl;
}

// ---------------------------------------------------------------------------
// 清空所有「按住型」按键状态
//
// 为什么要这个：keyDown 只在 key_callback 的 RELEASE 里清。
// 一旦窗口失去焦点（切到别的程序、对方关游戏、Alt+Tab），这次 RELEASE 就收不到了，
// keyDown[某个键] 会永远停在 true。而 updatePlayerMove 里有一条
// 「按住 Shift = 调相机，人不许动」——Shift 一旦卡在 true，回到对局就彻底走不动，
// 看起来就像「进对局以后人物不动」。回菜单、失焦时都应该把这张表清干净。
// ---------------------------------------------------------------------------
static void clearKeyStates()
{
	for (int i = 0; i < 512; ++i) keyDown[i] = false;
}

// ---------------------------------------------------------------------------
// 单机对局中 / 结算时退出对局：回球馆 / 回主菜单 / 重开一局等流程切换
// 已统一收拢到 app/GameFlow（flowReturnToHall / flowOpenMenu / flowRestartMatch / flowStartTutorial）：
// 切 gameState、清按键、进馆/离馆、停脚步循环都在那边一处完成。
// ---------------------------------------------------------------------------
// 窗口焦点变化：失去焦点时清空按键，免得按键卡在「按下」状态
void focus_callback(GLFWwindow* window, int focused)
{
	if (!focused) clearKeyStates();
}

// ---------------------------------------------------------------------------
// 键盘回调
// ---------------------------------------------------------------------------
// 按下时机 → 联机同步用的时机编码（0 甜 / 1 正常偏早 / 2 正常偏晚 / 3 勉强偏早 / 4 勉强偏晚）
static int timingCodeFor(float offset, bool valid)
{
	if (!valid) return 3;
	float a = fabsf(offset);
	if (a <= SHOT_SWEET_WINDOW) return 0;
	if (a <= SHOT_NORMAL_WINDOW) return (offset >= 0.0f) ? 1 : 2;
	return (offset >= 0.0f) ? 3 : 4;
}

// ---------------------------------------------------------------------------
// 道具赛卡片选道具：本机点选 / 按键选走一张卡（联机客机把选择报给主机）
// 参数：zone —— int，0 左卡 / 1 中卡 / 2 右卡
// 说明：只有轮到自己选、且这张卡还没被选走时才生效；联机时由主机统一判定与广播。
// ---------------------------------------------------------------------------
static void pickCardNow(int zone)
{
	if (gameState != GS_PLAYING || match.pickPhase != 1) return;
	int ls = netInMatch() ? netLocalPlaySide() : 0;
	if (ls < 0 || ls != match.pickTurn) return;
	if (itemPickZoneOwner(zone) >= 0) return;
	if (netInMatch() && !netIsHost()) {
		netPushServe(zone, 1);				// 客机：选择随输入帧发给主机
		audioPlay("bounce", 0.55f);
	}
	else {
		itemPickChoose(ls, zone);
	}
}

// ---------------------------------------------------------------------------
// 开局猜球：本机选左/右卡（按键或鼠标点击都走这里）
// 参数：choice —— int，0 = 左卡 / 1 = 右卡
// 说明：藏球方先选球藏哪边，猜球方再猜哪边；联机客机把选择报给主机判定。
// ---------------------------------------------------------------------------
static void coinCardNow(int choice)
{
	if (gameState != GS_PLAYING) return;
	if (match.coinPhase != 1 && match.coinPhase != 2) return;
	int ls = netInMatch() ? netLocalPlaySide() : 0;
	if (ls < 0) return;
	bool myTurn = (match.coinPhase == 1) ? (ls == match.coinHider) : (ls == match.coinGuesser);
	if (!myTurn) return;
	int zone = (choice == 0) ? 0 : 2;
	if (netInMatch() && !netIsHost()) netPushServe(zone, 1);	// 客机把选择报给主机
	else coinAction(ls, choice);
}

// ---------------------------------------------------------------------------
// 键盘击球 / 发球（J / K / L = 打向左侧 / 中间 / 右侧）
// 参数：zone —— int，0 左（J）/ 1 中（K）/ 2 右（L）
// 返回值：无
// 说明：按下就立刻挥拍，不需要蓄力，也不等松开。
//       按下时机只决定击球质量：越靠近最佳时机力度越大，在渐近 0.90~1.10 之间连续变化（不再分档）；
//       偏早球偏短，偏晚球偏长，时机越差左右/纵深误差也越大。
//       落点直接由按的键决定；击球方式（高球 / 正常 / 扣杀）按来球高度自动选。
//       轮到本地发球时这一下是发球（同样的 J / K / L 定落点）；道具赛选卡片时 J/K/L = 左/中/右卡；
//       猜球时 J = 左、L = 右。
//       单机：永远打近端（0）；联机：我在哪一侧就控制哪一侧，观战（-1）不参与。
//       客机与原来一样：本地先演这一拍（不等一个来回的快照），同时把按键报给主机。
// ---------------------------------------------------------------------------
static void keyboardHitNow(int zone)
{
	if (gameState != GS_PLAYING) return;
	int ls = netInMatch() ? netLocalPlaySide() : 0;
	if (ls < 0) return;
	if (match.pointPause > 0.0f) return;

	// 道具赛卡片选道具阶段：J/K/L 选左/中/右卡
	if (match.pickPhase == 1) {
		pickCardNow(zone);
		return;
	}

	// 猜球阶段：J（左）= 选左边 / L（右）= 选右边（藏球方选放哪边，猜球方猜哪边）
	if (match.coinPhase == 1 || match.coinPhase == 2) {
		if (zone == 1) return;			// K 不参与
		coinCardNow((zone == 0) ? 0 : 1);
		return;
	}
	bool guest = netInMatch() && !netIsHost();

	// 轮到自己发球：球在手里，按下立刻发球（发球不判甜区，默认中档）
	if (match.serveSide == ls && ball.held && !ball.active) {
		tutorialServeZone(zone);					// 教程第 2 / 3 步：记下这一发选的是哪块
		if (guest) netPushServe(zone, 1);
		sideServe(ls, zone, 1);
		return;
	}

	// 教程第 4 步：球停着等击球；还没走到球跟前时这一下被教程吃掉，不空挥
	if (tutorialHitZone(zone)) return;

	// 教程里保持原来的即时击球，不把甜区判定带进教学
	if (tutorialActive()) {
		int act = autoSwingActionForCurrentBall(ls);
		if (guest) netPushSwing(1, zone, act, 0);
		sideSwingAuto(ls, zone);
		return;
	}

	// 按下时机：matchSweetTimeLeft 正 = 球还没进判定盒（偏早），负 = 已经进盒多久（偏晚）
	bool valid = false;
	float sweetLeft = matchSweetTimeLeft(ls, valid);
	float offset = 0.0f;
	int timingCode = 1;
	if (valid) {
		offset = sweetLeft;
		timingCode = timingCodeFor(offset, true);
	}
	else if (ball.active && !ball.held && ball.lastHitter != ls) {
		offset = 0.22f;				// 来球还太远就按 → 明显偏早
		timingCode = 3;
	}
	else {
		offset = 0.0f;				// 没来球纯空挥
		timingCode = 1;
	}

	int act = autoSwingActionForCurrentBall(ls);	// 报给主机的动作编号与本地自动选动作保持同一套判定
	if (guest) netPushSwing(1, zone, act, timingCode);
	sideSwingAutoTiered(ls, zone, 1, offset);
}

void key_callback(GLFWwindow* window, int key, int scancode, int action, int mode)
{
	// WASD 这类要「按住持续生效」的键，单独记状态
	if (key >= 0 && key < 512) {
		if (action == GLFW_PRESS || action == GLFW_REPEAT) keyDown[key] = true;
		if (action == GLFW_RELEASE) keyDown[key] = false;
	}

	if (action != GLFW_PRESS) {
		return;
	}

	// ---- 新手教程：Esc 退出 / Enter 继续或跳过，其它键照常交给比赛 ----
	if (tutorialActive() && tutorialKey(key)) {
		return;
	}

	// ---- 单机对局暂停浮层：P 继续游戏；Esc / Tab = 结束对局回球馆；其它按键一律吃掉 ----
	if (pauseActive()) {
		if (key == GLFW_KEY_P) {
			pauseResume();
			clearKeyStates();
			audioPlay("bounce", 0.45f);
			std::cout << "[提示] 继续比赛" << std::endl;
			return;
		}
		if (key == GLFW_KEY_ESCAPE || key == GLFW_KEY_TAB) flowReturnToHall();
		return;
	}

	// ---- 单机对局中按 P：暂停 / 继续（与右上角「暂停」按钮一致；联机与教程不可用）----
	if (key == GLFW_KEY_P && gameState == GS_PLAYING && !netInMatch() && !tutorialActive()) {
		pauseEnter();
		clearKeyStates();
		audioPlay("bounce", 0.45f);
		std::cout << "[提示] 已暂停" << std::endl;
		return;
	}

	// ---- 球馆模式（GS_HALL）：面板优先，其次选台 / Esc 回主菜单 ----
	if (gameState == GS_HALL) {
		if (menuPageOpen()) {
			menuKey(key);			// 面板开着：Tab/Esc 返回馆里、Enter 按当前选择开局都由菜单处理
			return;
		}
		if (key == GLFW_KEY_ESCAPE) {
			if (lanLobbyActive()) {
				// 联机大厅里：正发着对战邀请 → Esc 先取消邀请；否则退出大厅回主菜单
				if (lanLobbyMyInviteTable() >= 0) {
					lanLobbyCancelInvite();
					audioPlay("bounce", 0.4f);
					return;
				}
			}
			flowOpenMenu();			// Esc：回主菜单（流程层负责退出大厅 + 离馆 + 切 GS_MENU）
			return;
		}
		if (key == GLFW_KEY_SPACE) {
			// 空格：走近了哪张球台就选哪张（靠近时球台会高亮），弹出「对战设置」面板；
			// 鼠标正指着的球台也认（手不用离开鼠标）
			int t = hallWalkNearTable();
			if (t < 0) t = hallWalkPickAtMouse();
			if (t < 0) t = hallWalkHover();
			if (t >= 0) {
				// 联机大厅里：收到邀请也先打开球台面板，让按钮明确显示「接受邀请」，不再直接开局
				audioPlay("bounce", 0.5f);
				menuOpenForTable(t);
			}
			return;
		}
		if (key == GLFW_KEY_E) {
			// E 键：选中鼠标指着的球台（和左键点击同效）
			int t = hallWalkPickAtMouse();
			if (t < 0) t = hallWalkHover();
			if (t >= 0) {
				audioPlay("bounce", 0.5f);
				menuOpenForTable(t);
			}
			return;
		}
		if (key == GLFW_KEY_F12) {
			saveScreenshotBMP("screenshot.bmp", WIDTH, HEIGHT);
			return;
		}
		return;						// 馆内不走比赛的按键逻辑
	}

	// ---- 菜单里：菜单先吃按键（Esc 退出/返回、Enter 开局）----
	if (gameState == GS_MENU) {
		// 开场小对话开着：先把按键交给它（Enter 开始教程 / Esc 关掉）
		if (tutorialIntroActive() && tutorialIntroKey(key)) return;

		// F3：随时打开新手教程（快捷上手入口）
		if (key == GLFW_KEY_F3 && !tutorialActive()) {
			flowStartTutorial();
			return;
		}

		// Ctrl+V：把剪贴板粘进当前的地址 / 房间号输入框（手打一串 IP 太难受）
		if ((mode & GLFW_MOD_CONTROL) && key == GLFW_KEY_V) {
			if (menuPaste()) return;
		}
		if (menuKey(key)) return;
		if (key == GLFW_KEY_F12) {
			saveScreenshotBMP("screenshot.bmp", WIDTH, HEIGHT);
			return;
		}
		// 菜单里不再用 Q 退出：Q 紧挨着 WASD，误触就闪退太吓人；退出只认 Esc
		return;									// 菜单里不响应移动 / 击球 / 相机
	}

	// ---- F3：比赛里也能随时叫出新手教程（联机中不给，免得打断房间）----
	if (key == GLFW_KEY_F3 && !tutorialActive() && !netInMatch()) {
		flowStartTutorial();
		return;
	}

	// ---- 相机调试模式（只在比赛中生效）----
	// 按住 Shift：↑↓ 调前后、←→ 调左右、W/S 调上下；Backspace 复位
	bool inPlay = (gameState == GS_PLAYING || gameState == GS_OVER);
	bool shiftDown = keyDown[GLFW_KEY_LEFT_SHIFT] || keyDown[GLFW_KEY_RIGHT_SHIFT];

	if (inPlay && key == GLFW_KEY_BACKSPACE) {
		camOffset = cameraDefaultOffset();
		playYaw = -0.6f;
		playPitch = 30.6f;
		printCamOffset("已复位");
		return;
	}

	if (inPlay && shiftDown) {
		const float step = 0.05f;
		bool handled = true;
		switch (key) {
		case GLFW_KEY_UP:    camOffset.z -= step; break;	// 往前（靠近球桌）
		case GLFW_KEY_DOWN:  camOffset.z += step; break;	// 往后（离人物更远）
		case GLFW_KEY_LEFT:  camOffset.x -= step; break;	// 往左
		case GLFW_KEY_RIGHT: camOffset.x += step; break;	// 往右
		case GLFW_KEY_W:     camOffset.y += step; break;	// 抬高
		case GLFW_KEY_S:     camOffset.y -= step; break;	// 降低
		default: handled = false; break;
		}
		if (handled) {
			printCamOffset("调整");
			return;			// 调试期间不要顺带触发移动 / 击球
		}
	}

	// ---- 击球 / 发球：J / K / L = 打向左侧 / 中间 / 右侧（发球同理）----
	// 按下立刻挥拍，不需要蓄力；按下时机决定甜区档位（甜区重档 / 正常中档 / 勉强轻档）。
	// 猜球 / 新手教程照旧走即时击球。
	if (gameState == GS_PLAYING
		&& (key == GLFW_KEY_J || key == GLFW_KEY_K || key == GLFW_KEY_L)) {
		int zone = (key == GLFW_KEY_J) ? 0 : ((key == GLFW_KEY_L) ? 2 : 1);
		keyboardHitNow(zone);
		return;
	}

	// 鼠标在比赛里不再参与击球：走位 WASD，击球 J / K / L，功能键 Enter / Tab / F1 / F2 / F12

	switch (key)
	{
	case GLFW_KEY_ENTER:
		if (lanLobbyActive()) break;					// 球馆模式：结束/练球后按 Esc/Tab 回球馆，不在这里单机重开
		flowRestartMatch();							// 单机：重开一局（流程层负责清暂停并开局）
		break;

	case GLFW_KEY_TAB:								// 对局中：返回球馆
		flowReturnToHall();							// 联机大厅（保留房间）或单机对局都回球馆
		break;

	case GLFW_KEY_ESCAPE:
		// 联机大厅里 / 单机对局：Esc = 结束这一场，回球馆（大厅里保留房间连接）
		flowReturnToHall();
		break;

	case GLFW_KEY_F12:
		saveScreenshotBMP("screenshot.bmp", WIDTH, HEIGHT);
		break;

	case GLFW_KEY_F1:								// 击球范围可视化开关
		showReach = !showReach;
		std::cout << (showReach ? "[提示] 击球范围盒：显示" : "[提示] 击球范围盒：隐藏") << std::endl;
		break;

	case GLFW_KEY_F2:								// 帧率上限：跟随显示器 → 60 → 120 → 144 → 不限
		fpsMode = (fpsMode + 1) % 5;
		applyFpsMode();
		{
			const char* names[5] = { "跟随显示器（垂直同步）", "60 帧", "120 帧", "144 帧", "不限" };
			std::cout << "[提示] 帧率上限：" << names[fpsMode] << std::endl;
		}
		break;

	case GLFW_KEY_SPACE:
		if (gameState == GS_IDLE) {					// 未开局时空格复位自由视角
			camera->radius = 7.0f;
			camera->rotateAngle = 22.0f;
			camera->upAngle = 17.0f;
		}
		else if (gameState == GS_PLAYING) {
			// 比赛中按空格 = 释放手上的道具（道具赛）
			const char* used = itemHeldName();
			if (playerUseItem()) {
				std::cout << "[道具] 释放：" << used << std::endl;
			}
		}
		break;

	default:
		camera->keyboard(key, action, mode);
		break;
	}
}

// ---------------------------------------------------------------------------
// 鼠标：只负责界面点击 / 球馆与观战拖动看视角；比赛里击球全走键盘 J / K / L
// ---------------------------------------------------------------------------
// 鼠标像素坐标 → 帧缓冲像素坐标
// 为什么要换：HUD 与菜单是按帧缓冲尺寸（WIDTH/HEIGHT）画的，
// 而 glfwGetCursorPos 返回的是「窗口坐标」。高 DPI（125%、150% 缩放）下两者差一个倍数，
// 不换算的话鼠标看着在按钮上，实际点偏了。
// 参数：window —— GLFWwindow*，窗口；x / y —— double，窗口坐标（会被原地改成帧缓冲坐标）
// ---------------------------------------------------------------------------
void cursorToFramebuffer(GLFWwindow* window, double& x, double& y)
{
	int ww = 0, wh = 0;
	glfwGetWindowSize(window, &ww, &wh);
	if (ww <= 0 || wh <= 0) return;
	x *= (double)WIDTH / (double)ww;
	y *= (double)HEIGHT / (double)wh;
}

// ---------------------------------------------------------------------------
// 鼠标按键
// ---------------------------------------------------------------------------
void mouse_button_callback(GLFWwindow* window, int button, int action, int mods)
{
	// ---- 球馆模式：面板开着先给面板；否则按住拖动 = 转视角，轻点 = 选台 ----
	if (gameState == GS_HALL) {
		double rx = 0.0, ry = 0.0;
		glfwGetCursorPos(window, &rx, &ry);
		double mx = rx, my = ry;
		cursorToFramebuffer(window, mx, my);
		hallWalkSetMouse(mx, my);

		if (action == GLFW_PRESS && (button == GLFW_MOUSE_BUTTON_LEFT || button == GLFW_MOUSE_BUTTON_RIGHT)) {
			if (menuPageOpen()) {
				if (button == GLFW_MOUSE_BUTTON_LEFT && menuHitAny(mx, my)) menuClick(mx, my);
				dragging = false;
				return;
			}
			// 左上角可点击的邀请列表：点一下就接受，不用跑回球台
			if (button == GLFW_MOUSE_BUTTON_LEFT && hallHudClickInvite(mx, my)) {
				dragging = false;
				return;
			}
			dragging = true;
			lastMouseX = rx;
			lastMouseY = ry;
			pressX = rx;
			pressY = ry;
			pressMoved = 0.0;
			return;
		}
		if (action == GLFW_RELEASE) {
			if (dragging && button == GLFW_MOUSE_BUTTON_LEFT && !menuPageOpen() && pressMoved < 5.0) {
				// 没怎么拖动就松手 = 点击：点中球台就弹出「对战设置」面板
				int t = hallWalkPickAtMouse();
				if (t >= 0) {
					audioPlay("bounce", 0.5f);
					menuOpenForTable(t);
				}
			}
			dragging = false;
			return;
		}
		return;
	}

	// ---- 菜单里：点在按钮上 = 点按钮；点在空白处按下 = 拖动转场景视角 ----
	if (gameState == GS_MENU) {
		if (action == GLFW_PRESS && (button == GLFW_MOUSE_BUTTON_LEFT
			|| button == GLFW_MOUSE_BUTTON_RIGHT)) {
			double rx = 0.0, ry = 0.0;
			glfwGetCursorPos(window, &rx, &ry);
			double mx = rx, my = ry;
			cursorToFramebuffer(window, mx, my);
			// 开场小对话在最上层：先给它，点在对话上就别让菜单再处理
			if (tutorialIntroActive() && tutorialIntroClick(mx, my)) {
				dragging = false;
				return;
			}
			if (menuHitAny(mx, my)) {
				if (button == GLFW_MOUSE_BUTTON_LEFT) menuClick(mx, my);
				dragging = false;
			}
			else {
				// 空白处：不点按钮，改成按住拖动看场景（菜单背后那间球室可以随便转）
				dragging = true;
				lastMouseX = rx;			// 这里存窗口坐标，和 cursor_pos_callback 里的 dx 对齐
				lastMouseY = ry;
			}
			return;
		}
		if (action == GLFW_RELEASE) dragging = false;
		return;
	}

	// ---- 单机 / 联机对局（GS_PLAYING / GS_OVER）----
	// 单机对局：鼠标只用来点右上角「暂停」按钮和暂停浮层上的三个按钮，不参与击球；
	// 联机对局：没有暂停，只有观战（多人房里坐在椅子上）还能按住拖动绕球桌看。
	if (gameState == GS_PLAYING || gameState == GS_OVER) {
		double rx = 0.0, ry = 0.0;
		glfwGetCursorPos(window, &rx, &ry);
		double mx = rx, my = ry;
		cursorToFramebuffer(window, mx, my);

		// 开局猜球：左键点左/右卡片 = 选那一边（藏球 / 猜球都能点）
		if (button == GLFW_MOUSE_BUTTON_LEFT && action == GLFW_PRESS && gameState == GS_PLAYING
			&& (match.coinPhase == 1 || match.coinPhase == 2) && !pauseActive()) {
			int card = coinHudHitCard((float)mx, (float)my);
			if (card >= 0) {
				coinCardNow(card);
				return;
			}
		}

		// 道具赛卡片选道具：左键点中亮着的卡片 = 选走它（不需要拖视角）
		if (button == GLFW_MOUSE_BUTTON_LEFT && action == GLFW_PRESS && gameState == GS_PLAYING
			&& match.pickPhase == 1 && !pauseActive()) {
			int card = itemPickHitCard((float)mx, (float)my);
			if (card >= 0) {
				pickCardNow(card);
				return;
			}
		}

		if (button == GLFW_MOUSE_BUTTON_LEFT && action == GLFW_PRESS && !netInMatch() && !tutorialActive()) {
			if (pauseActive()) {
				int r = pauseClick(mx, my);
				if (r == 1) {				// 继续游戏
					pauseResume();
					clearKeyStates();
					audioPlay("bounce", 0.45f);
					std::cout << "[提示] 继续比赛" << std::endl;
				}
				else if (r == 2) {			// 结束对局：回球馆（流程层负责解除暂停、清键、进馆、切 GS_HALL）
					flowReturnToHall();
				}
				else if (r == 3) {			// 返回菜单：回主菜单（流程层负责解除暂停、离馆、切 GS_MENU）
					flowOpenMenu();
					std::cout << "[提示] 已返回主菜单" << std::endl;
				}
				return;
			}
			if (gameState == GS_PLAYING && pauseButtonHit(mx, my)) {
				pauseEnter();
				clearKeyStates();			// 清掉按住型按键，免得暂停时按着的 WASD 松在别处
				audioPlay("bounce", 0.45f);
				std::cout << "[提示] 已暂停" << std::endl;
				return;
			}
		}
		if (pauseActive()) return;

		if (netInMatch() && !netAmPlaying()) {
			if (button == GLFW_MOUSE_BUTTON_LEFT || button == GLFW_MOUSE_BUTTON_RIGHT) {
				dragging = (action == GLFW_PRESS);
				if (action == GLFW_PRESS) glfwGetCursorPos(window, &lastMouseX, &lastMouseY);
			}
		}
		return;
	}

	// 其它状态（GS_IDLE 等）：按住拖动看自由视角
	if (button == GLFW_MOUSE_BUTTON_LEFT || button == GLFW_MOUSE_BUTTON_RIGHT) {
		dragging = (action == GLFW_PRESS);
		if (action == GLFW_PRESS) {
			glfwGetCursorPos(window, &lastMouseX, &lastMouseY);
		}
	}
}

void cursor_pos_callback(GLFWwindow* window, double x, double y)
{
	// 每帧都记下鼠标（帧缓冲坐标）：馆内悬停高亮靠它
	{
		double mx = x, my = y;
		cursorToFramebuffer(window, mx, my);
		hallWalkSetMouse(mx, my);
	}

	if (!dragging) {
		lastMouseX = x;
		lastMouseY = y;
		return;
	}

	double dx = x - lastMouseX;
	double dy = y - lastMouseY;
	lastMouseX = x;
	lastMouseY = y;

	// 馆内拖动：转第三人称相机；同时累计位移，松手时区分「点击」和「拖动」
	if (gameState == GS_HALL) {
		pressMoved += fabs(dx) + fabs(dy);
		if (!menuPageOpen()) hallWalkMouse(dx, dy);
		return;
	}

	if (gameState == GS_PLAYING || gameState == GS_OVER) {
		// 观战（多人房里坐在椅子上）：拖动是绕球桌转，不是「转头」
		if (netInMatch() && !netAmPlaying()) {
			specYaw -= (float)dx * 0.30f * camSens;
			specPitch += (float)dy * 0.20f * camSens;
			if (specYaw > 180.0f) specYaw -= 360.0f;
			if (specYaw < -180.0f) specYaw += 360.0f;
			if (specPitch > 70.0f) specPitch = 70.0f;
			if (specPitch < 2.0f) specPitch = 2.0f;
			return;
		}
		// 自己在场上：比赛视角固定，鼠标不再用来瞄准 / 击球
		return;
	}

	camera->rotateAngle -= (float)dx * 0.35f * camSens;
	camera->upAngle += (float)dy * 0.25f * camSens;
	if (camera->upAngle > 88.0f) camera->upAngle = 88.0f;
	if (camera->upAngle < -10.0f) camera->upAngle = -10.0f;
}

void scroll_callback(GLFWwindow* window, double xoffset, double yoffset)
{
	// 观战时滚轮拉近拉远（只改离球桌中心的距离）
	if ((gameState == GS_PLAYING || gameState == GS_OVER) && netInMatch() && !netAmPlaying()) {
		specDist -= (float)yoffset * 0.45f;
		if (specDist < 3.0f) specDist = 3.0f;
		if (specDist > 12.0f) specDist = 12.0f;
		return;
	}

	// 比赛里滚轮不再击球 / 缩放 / 调视角（击球全走 J / K / L）
	if (gameState == GS_PLAYING || gameState == GS_OVER) return;

	camera->radius -= (float)yoffset * 0.25f;
	if (camera->radius < 1.2f) camera->radius = 1.2f;
	if (camera->radius > 15.0f) camera->radius = 15.0f;
}

void framebuffer_size_callback(GLFWwindow* window, int width, int height)
{
	WIDTH = width;
	HEIGHT = height;
	glViewport(0, 0, width, height);
}
