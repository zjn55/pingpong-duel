// ===========================================================================
// app/SelfCheck.cpp —— 自检 / 出图预设的收拢（对外见 SelfCheck.h）
//
// 游戏正常启动时本文件所有分支都不生效；只有命令行带了 --auto/--hall/
// --tutorial/--srvhost 等自检/出图参数时才会介入，把画面摆到指定状态并自动退出。
// ===========================================================================
#include "app/SelfCheck.h"
#include "app/LaunchOptions.h"
#include <glm/glm.hpp>
#include <iostream>
#include <vector>
#include <algorithm>

#include "core/Globals.h"
#include "core/Renderer.h"
#include "core/SceneGraph.h"
#include "world/Scene.h"
#include "world/Person.h"
#include "world/Hall.h"
#include "world/Scoreboard.h"
#include "game/Ball.h"
#include "game/Match.h"
#include "game/Appearance.h"
#include "game/HallWalk.h"
#include "ui/Menu.h"
#include "ui/Tutorial.h"
#include "app/GameFlow.h"
#include "app/AutoTest.h"
#include "net/NetGame.h"
#include "net/ServerHost.h"
#include "net/LanLobby.h"

// --rounds：场景建好（牌子存在了）后第一帧再把大比分写上去
static bool sRoundsPending = false;

void selfCheckStartup(const LaunchOptions& opts)
{
	sRoundsPending = opts.roundsPending;
	if (opts.srvHostTest) {
		std::cout << "[自检] 游戏内开房环境：" << (serverHostConfigured() ? "已配置" : serverHostConfigError()) << std::endl;
		serverHostBegin();
	}
	if (opts.helpPreview) menuShowHelp();		// 放在 init 之后，免得被菜单初始化覆盖掉

	// 动作预览：只摆姿势不跑玩法，方便截图检查（跳过主菜单，直接摆到 1 号球台上看）
	if (posePreview >= 0 || walkPreview) {
		menuPage = MP_NONE;
		gameSetState(GS_PLAYING);
		sceneSetArenaVisible(1);
		hallAlignToTable(1);
		camera->radius = 2.8f;
		camera->rotateAngle = 78.0f;
		camera->upAngle = 8.0f;
		viewTarget = playerState.pos + glm::vec3(0.0f, 0.85f, 0.0f);
	}
	if (posePreview >= 0) {
		float u = 0.12f;
		const ArmPose& b = SWING_KEYS[posePreview][1];
		const ArmPose& c = SWING_KEYS[posePreview][2];
		poseArm(playerRig,
			b.shoulder + (c.shoulder - b.shoulder) * u,
			b.elbow + (c.elbow - b.elbow) * u,
			b.wrist + (c.wrist - b.wrist) * u,
			b.shoulderZ + (c.shoulderZ - b.shoulderZ) * u);
	}
	if (walkPreview) {
		camera->radius = 4.4f;
		camera->rotateAngle = 40.0f;
		camera->upAngle = 10.0f;
		viewTarget = playerState.pos + glm::vec3(0.0f, 0.55f, 0.0f);
		playerRig.walkPhase = 3.14159265f * 0.5f;
		playerRig.walkLateral = 1.0f;
		poseLegs(playerRig, 1.0f, 1.0f);
	}

	// 自检模式：自动开局，跑够帧数后截图退出
	bool frameDbg = (getenv("FRAME_DBG") != NULL);	// 临时：帧时采样开关
	if (autoGame && !opts.debugPick && !opts.debugCoin) {
		sceneSetArenaVisible(1);		// 自检跳过主菜单直接开局：把比赛场地放到 1 号球台
		hallAlignToTable(1);
	}
	if (autoGame) {
		matchStart();
		if (AUTO_MODE_FRAMES == 30) AUTO_MODE_FRAMES = 400;
	}
	// ---- 球馆升级版自检：进馆 / 摆机位 / 弹面板 / 在指定球台开局 ----
	if (opts.hallPreview) {
		flowEnterHallKeepLobby();			// 流程层：收起菜单面板 + hallWalkEnter + 切 GS_HALL
		if (opts.hallCamSet) {
			hallWalkDebug(opts.hallCamArg[0], opts.hallCamArg[1], opts.hallCamArg[2], opts.hallCamArg[3], opts.hallHoverArg);
		}
	}
	if (opts.hallPanelArg >= 0) {
		menuOpenForTable(opts.hallPanelArg);
	}
	if (opts.hallPlayTable >= 0) {
		hallWalkBeginMatch(opts.hallPlayTable);
		matchStart();
		if (AUTO_MODE_FRAMES == 30) AUTO_MODE_FRAMES = 120;
	}
	// 自检：道具 / 猜球 / 教程画面直接跳过了「进馆选台」，这里替它把比赛场地放到 1 号球台
	if (opts.debugPick || opts.debugCoin || opts.tutorialDebugN >= 0) {
		sceneSetArenaVisible(1);
		hallAlignToTable(1);
	}
	if (opts.debugPick) {
		matchDebugPick();					// 自检：直接摆在「选道具」画面上
		if (AUTO_MODE_FRAMES == 30) AUTO_MODE_FRAMES = 60;
	}
	if (opts.debugCoin) {
		matchDebugCoin();					// 自检：直接摆在「猜球定发球」画面上
		if (AUTO_MODE_FRAMES == 30) AUTO_MODE_FRAMES = 60;
	}
	if (opts.debugItem >= 0) {
		matchDebugGiveItem(opts.debugItem);		// 自检：立刻用掉一个道具，看拍子大小变化
	}

	lastFrameTime = glfwGetTime();

	// ---- 联机自检：命令行直接建/加远程房间（建房/进房后进远程球馆大厅）----
	if (opts.netAutoArgs == 3) netBeginServerHost(opts.netSrvAddr.c_str(), opts.netAutoBo);
	if (opts.netAutoArgs == 4) netBeginServerJoin(opts.netSrvAddr.c_str(), opts.netSrvCode.c_str());
	if (opts.lanEnterPreview || opts.lanDirectPreview) {
		bool ok = opts.lanDirectPreview ? lanLobbyEnterWithIP(opts.lanDirectIP.c_str()) : lanLobbyEnter();
		if (ok) flowEnterHallKeepLobby();	// 大厅建好 → 流程层切到馆内（原先是 lanLobbyEnter 内部调 hallWalkEnter）
		if (AUTO_MODE_FRAMES == 30) AUTO_MODE_FRAMES = 150;
	}
	if (opts.netAutoBot) {
		netSetBot(true);
		if (opts.netAutoFrames > 0) netSetAutoExitFrames(opts.netAutoFrames);
	}

	// ---- 第一次玩：停在主菜单，弹一个小对话，确认后强制进新手教程 ----
	// 只在真正「双击开游戏」时弹：出图自检（--menu/--pick/...）和联机自检都不打扰
	if (opts.tutorialDebugN >= 0) {
		tutorialDebugStep(opts.tutorialDebugN);
		std::cout << "[自检] 新手教程第 " << opts.tutorialDebugN << " 步" << std::endl;
	}
	else if (opts.tutorialDebugN == -2) {
		// --tutorial -2：只弹「第一次来？」开场对话，停在主菜单（出图自检用）
		flowOpenMenu();
		tutorialIntroShow();
		std::cout << "[自检] 开场对话已弹出" << std::endl;
	}
	else if (!tutorialSeen() && !autoMode && !autoGame && opts.netAutoArgs == 0 && !opts.netAutoBot && menuPage == MP_MAIN) {
		tutorialIntroShow();
	}
}

void selfCheckBeforePoll(const LaunchOptions& opts)
{
	if (opts.srvHostTest) {
		static int lastHostState = -1;
		int hs = serverHostState();
		if (hs != lastHostState) {
			lastHostState = hs;
			std::cout << "[自检] ServerHost 状态=" << hs;
			if (hs == 3) std::cout << " 地址=" << serverHostAddr();
			if (hs == 4) std::cout << " 错误=" << serverHostError();
			std::cout << std::endl;
		}
	}
}

void selfCheckLateFrame(const LaunchOptions& opts)
{
	(void)opts;
	if (autoGame && frameCount > 0 && (frameCount % 60) == 0) {
		std::cout << "[自检] 帧 " << frameCount
			<< " 球(激活=" << ball.active << " 持球=" << ball.held
			<< ") 位置=(" << ball.pos.x << "," << ball.pos.y << "," << ball.pos.z << ")"
			<< " 玩家x=" << playerState.pos.x << " 玩家z=" << playerState.pos.z
			<< " AIx=" << aiState.pos.x << " AIz=" << aiState.pos.z << " 停顿=" << match.pointPause
			<< " 比分=" << match.scorePlayer << ":" << match.scoreAI
			<< " 第" << match.roundNo << "局 大局=" << match.roundsPlayer << ":" << match.roundsAI
			<< " 相持=" << match.rally << " 发球分=" << (match.servePoint ? 1 : 0) << std::endl;
	}
	if (sRoundsPending) {		// --rounds：场景建好了，把大比分写到牌子上
		sRoundsPending = false;
		setRoundDisplay(match.roundsPlayer, match.roundsAI);
	}
}

void selfCheckPostUpdate(const LaunchOptions& opts)
{
	// 出图用：--rally 强行把相持数按在某个值上，检查右上角徽标 / 火焰的样子
	if (opts.debugRally >= 0) match.rally = opts.debugRally;
}

void selfCheckAfterRender(const LaunchOptions& opts, GLFWwindow* window, double frameStart)
{
	// ---- 性能探针：设了环境变量 FRAME_DBG=1 才会生效，每 600 帧打一次帧时分位数 ----
	// 平时完全不影响游戏（一次 push_back），想量化"顺不顺"时用它看 p50/p95/p99。
	if (opts.frameDbg) {
		static std::vector<float> fms;
		fms.push_back((float)((glfwGetTime() - frameStart) * 1000.0));
		if (fms.size() >= 600) {
			std::vector<float> s = fms;
			std::sort(s.begin(), s.end());
			float sum = 0.0f;
			for (size_t i = 0; i < s.size(); i++) sum += s[i];
			std::cout << "[帧时] 平均 " << (sum / s.size()) << " ms  p50 " << s[s.size() / 2]
				<< "  p95 " << s[s.size() * 95 / 100] << "  p99 " << s[s.size() * 99 / 100]
				<< "  最大 " << s.back() << " ms" << std::endl;
			fms.clear();
		}
	}

	// ---- 联机自检跑完了就退出（顺便存一张图，方便对照两端的画面）----
	if (netShouldQuit()) {
		int fbW = WIDTH, fbH = HEIGHT;
		glfwGetFramebufferSize(window, &fbW, &fbH);
		saveScreenshotBMP(opts.netShotName.c_str(), fbW, fbH);
		glfwSetWindowShouldClose(window, GL_TRUE);
	}

	if (autoMode) {
		frameCount++;
		if (frameCount >= AUTO_MODE_FRAMES) {
			int fbWidth = WIDTH, fbHeight = HEIGHT;
			glfwGetFramebufferSize(window, &fbWidth, &fbHeight);
			saveScreenshotBMP(opts.netShotName.c_str(), fbWidth, fbHeight);
			std::cout << "[自检] 共渲染 " << frameCount << " 帧，程序正常结束" << std::endl;
			std::cout << "[自检] 撞网次数：" << netHits << std::endl;
			if (autoGame) std::cout << "[自检] 玩家成功挥拍次数：" << autotestPlayerHits() << std::endl;
			if (gameState == GS_PLAYING || gameState == GS_OVER) std::cout << "[自检] AI 成功回球次数：" << aiHitCount << std::endl;
			if (gameState == GS_PLAYING || gameState == GS_OVER) {
				std::cout << "[自检] 比赛模式比分：玩家 " << match.scorePlayer
					<< " : " << match.scoreAI << " AI" << std::endl;
			}
			glfwSetWindowShouldClose(window, GL_TRUE);
		}
	}
}
