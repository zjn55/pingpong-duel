// ===========================================================================
// app/LaunchOptions.cpp —— 命令行参数解析
//   对外见 LaunchOptions.h：parseLaunchOptions() 返回全部自检/出图开关，
//   并同步 Globals.h 中的通用开关（autoMode / autoGame / menuPage / WIDTH / aiLevel 等）
// ===========================================================================
#include "app/LaunchOptions.h"
#include <cstdio>
#include <cstdlib>
#include <cstring>

#include "core/Globals.h"
#include "world/Person.h"
#include "game/Appearance.h"
#include "ui/Menu.h"
#include "game/Match.h"
#include "ui/Tutorial.h"
#include "net/NetGame.h"

LaunchOptions::LaunchOptions()
	: helpPreview(false), hallPreview(false), hallCamSet(false),
	  hallHoverArg(-1), hallPlayTable(-1), hallPanelArg(-1),
	  debugPick(false), debugCoin(false), debugItem(-1),
	  tutorialDebugN(-1), testMove(false), debugRally(-1), roundsPending(false),
	  netAutoArgs(0), netAutoBo(3), netAutoBot(false), netAutoFrames(0),
	  netShotName("screenshot.bmp"),
	  lanEnterPreview(false), lanDirectPreview(false), srvHostTest(false), frameDbg(false)
{
	hallCamArg[0] = 0.0f;
	hallCamArg[1] = 9.4f;
	hallCamArg[2] = 0.0f;
	hallCamArg[3] = 14.0f;
}

LaunchOptions parseLaunchOptions(int argc, char** argv)
{
	LaunchOptions opts;
	for (int i = 1; i < argc; i++) {
		std::string a = argv[i];
		if (a == "--auto") autoMode = true;
		if (a == "--auto-game") { autoMode = true; autoGame = true; }
		if (a == "--pick") { autoMode = true; autoGame = true; opts.debugPick = true; itemMode = true; }	// 自检：直接看选道具界面
		if (a == "--coin") { autoMode = true; autoGame = true; opts.debugCoin = true; itemMode = true; }	// 自检：直接看猜球界面
		if (a == "--item-mode") { itemMode = true; }						// 自检：按道具模式跑整局
		if (a == "--item" && i + 1 < argc) { autoMode = true; autoGame = true; opts.debugItem = atoi(argv[i + 1]); itemMode = true; }
		if (a == "--noserve") noAutoServe = true;	// 自检用：不自动发球，验发球时限判罚
		if (a == "--test-move") {					// 自检：模拟「Shift 卡住 + 回菜单清键」，看人能不能走
			autoMode = true; autoGame = true; opts.testMove = true; noAutoServe = true;
		}
		if (a == "--frames" && i + 1 < argc) AUTO_MODE_FRAMES = atoi(argv[i + 1]);
		if (a == "--shot" && i + 1 < argc) {
			autoShotType = atoi(argv[i + 1]);
			if (autoShotType < 0) autoShotType = 0;
			if (autoShotType > 2) autoShotType = 2;
		}
		if (a == "--pose" && i + 1 < argc) {
			posePreview = atoi(argv[i + 1]);
			if (posePreview < 0) posePreview = 0;
			if (posePreview > 2) posePreview = 2;
			autoMode = true;
		}
		if (a == "--walk") { walkPreview = true; autoMode = true; }
		if (a == "--idle") {					// 出图用：跳过菜单，直接看空闲全景（比分牌、场景细节）
			menuPage = MP_NONE;
			gameSetState(GS_IDLE);
			autoMode = true;
		}
		if (a == "--rounds" && i + 1 < argc) {	// 出图用：把大比分设成 "1:0"，检查牌子下排数字
			int rp = 0, ra = 0;
			if (sscanf_s(argv[i + 1], "%d:%d", &rp, &ra) == 2) {
				// 注意：场景还没建（buildScene 在后面），这里只记下来，
				// 等第一帧渲染前再写牌子，否则会被 buildScoreboard 里的 0:0 盖掉
				match.roundsPlayer = rp;
				match.roundsAI = ra;
				opts.roundsPending = true;
			}
		}
		if (a == "--reach" && i + 1 < argc) {	// 强制显示击球范围（出图用）：0/1/2 只显示某个动作段，-1 或 ≥3 三个动作段全显示
			reachPreview = atoi(argv[i + 1]);
			if (reachPreview < 0) reachPreview = -1;
			if (reachPreview > 2) reachPreview = 3;
			showReach = true;					// 判定框默认隐藏，自检出图要显式打开
		}
		if (a == "--rally" && i + 1 < argc) {	// 出图用：把相持回合数按在 N（≥5 才显示，≥10 冒火）
			opts.debugRally = atoi(argv[i + 1]);
			if (opts.debugRally < 0) opts.debugRally = -1;
		}
		if (a == "--size" && i + 1 < argc) {	// 出图用：指定窗口尺寸，写成 "1920x1080"
			int w = 0, h = 0;
			if (sscanf_s(argv[i + 1], "%dx%d", &w, &h) == 2 && w >= 320 && h >= 240) {
				WIDTH = w;
				HEIGHT = h;
			}
		}
		if (a == "--help") {				// 出图用：停主菜单并展开「?」操作说明
			menuPage = MP_MAIN;
			autoMode = true;
			opts.helpPreview = true;
		}
		if (a == "--menu" && i + 1 < argc) {		// 出图用：0 主页 / 1 难度 / 2 设置 / 3 联机 / 4 外观 / 5 远程页 / 6 联机大厅入口 / 7 联机选择页
			int p = atoi(argv[i + 1]);
			if (p < 0) p = 0;
			if (p > 7) p = 7;
			menuPage = (MenuPage)(p + 1);			// MP_NONE=0，所以 +1 对上 MP_MAIN
			autoMode = true;
		}
		if (a == "--srvpage") {				// 一键开房脚本带这个参数：直接进「远程联机」页
			menuPage = MP_NET;
		}
		if (a == "--srvhost-test") {		// 自检：进远程页并直接触发游戏内开房
			autoMode = true;
			menuPage = MP_NET;
			opts.srvHostTest = true;
		}
		if (a == "--ai" && i + 1 < argc) {		// 自检用：直接指定 AI 强度 0~4
			aiLevel = atoi(argv[i + 1]);
			if (aiLevel < 0) aiLevel = 0;
			if (aiLevel > 4) aiLevel = 4;
		}
		if (a == "--ip-type" && i + 1 < argc) {	// 出图用：模拟在联机页输入一串 IP
			menuTypeIP(argv[i + 1]);
			autoMode = true;
		}
		// 联机大厅自检：直接进大厅（--lan-enter）或带对方 IP 直连（--lan-direct IP）
		if (a == "--lan-enter") { opts.lanEnterPreview = true; autoMode = true; menuPage = MP_NONE; }
		if (a == "--lan-direct" && i + 1 < argc) {
			opts.lanDirectPreview = true;
			opts.lanDirectIP = argv[i + 1];
			autoMode = true;
			menuPage = MP_NONE;
			i++;
		}
		// 出图用：直接摆到新手教程的第 N 步（0 欢迎 / 1 走位 / 2 发球 / 3 击球 /
		//        4 规则 / 5 选道具 / 6 用道具 / 7 完成）
		if (a == "--tutorial" && i + 1 < argc) {
			opts.tutorialDebugN = atoi(argv[i + 1]);
			autoMode = true;
			i++;
		}

		// 出图用：连中继取一次房间列表，停在远程 tab 上截图
		if (a == "--relaylist" && i + 1 < argc) {
			autoMode = true;
			menuPage = MP_NET;
			netRelayListRooms(argv[i + 1], 1.0f);
			i++;
		}
		// 服务器联机（中继 + 房间号）自检：--srvhost 地址 / --srvjoin 地址 房间号
		// 配合 --netbot --netframes N 可以两个进程隔着中继打完整局，验证异地这条路
		if (a == "--srvhost" && i + 1 < argc) {
			opts.netAutoArgs = 3;
			opts.netSrvAddr = argv[i + 1];
			autoMode = false;
			menuPage = MP_NET;			// 输入已经搬到联机中心的「远程」tab
			i++;
		}
		if (a == "--srvjoin" && i + 2 < argc) {
			opts.netAutoArgs = 4;
			opts.netSrvAddr = argv[i + 1];
			opts.netSrvCode = argv[i + 2];
			autoMode = false;
			menuPage = MP_NET;
			i += 2;
		}
		// 出图用：连中继、停在「房间大厅」截一张（配 --frames 240 让它握手完再拍）
		if (a == "--srvlobby" && i + 1 < argc) {
			opts.netAutoArgs = 3;
			opts.netSrvAddr = argv[i + 1];
			autoMode = true;
			menuPage = MP_NET;
			i++;
		}
		if (a == "--netbot") { opts.netAutoBot = true; }
		if (a == "--bo" && i + 1 < argc) { opts.netAutoBo = atoi(argv[i + 1]); i++; }
		if (a == "--netframes" && i + 1 < argc) { opts.netAutoFrames = atoi(argv[i + 1]); }
		if (a == "--shotname" && i + 1 < argc) { opts.netShotName = argv[i + 1]; }
		// ---- 球馆升级版自检参数（出图验收用）----
		if (a == "--hall") { autoMode = true; opts.hallPreview = true; }
		if (a == "--hallcam" && i + 1 < argc) {
			opts.hallCamSet = true;
			// 两种写法都支持：--hallcam x,z,yaw,pitch（一个逗号串）或 --hallcam x z yaw pitch（四个参数）
			if (strchr(argv[i + 1], ',') != NULL) {
				sscanf_s(argv[i + 1], "%f,%f,%f,%f", &opts.hallCamArg[0], &opts.hallCamArg[1], &opts.hallCamArg[2], &opts.hallCamArg[3]);
			}
			else if (i + 4 < argc) {
				opts.hallCamArg[0] = (float)atof(argv[i + 1]);
				opts.hallCamArg[1] = (float)atof(argv[i + 2]);
				opts.hallCamArg[2] = (float)atof(argv[i + 3]);
				opts.hallCamArg[3] = (float)atof(argv[i + 4]);
				i += 4;
			}
			i += 1;
		}
		if (a == "--hallhover" && i + 1 < argc) { opts.hallHoverArg = atoi(argv[i + 1]); i++; }
		if (a == "--hallplay" && i + 1 < argc) { autoMode = true; opts.hallPlayTable = atoi(argv[i + 1]); i++; }
		if (a == "--hallpanel" && i + 1 < argc) { autoMode = true; opts.hallPreview = true; opts.hallPanelArg = atoi(argv[i + 1]); i++; }
	}
	opts.frameDbg = (getenv("FRAME_DBG") != NULL);
	return opts;
}
