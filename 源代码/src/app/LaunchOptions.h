#pragma once
// ===========================================================================
// app/LaunchOptions.h —— 命令行启动参数（含自检 / 出图开关）
//
// 解析统一在 LaunchOptions.cpp：一边填本结构，一边同步 Globals.h 里的
// 通用开关（autoMode / autoGame / menuPage / WIDTH / aiLevel 等）。
// ===========================================================================
#include <string>

struct LaunchOptions
{
	// 出图 / 自检：画面预设
	bool helpPreview;			// --help：主菜单展开「?」操作说明
	bool hallPreview;			// --hall：直接进馆内走动模式
	bool hallCamSet;			// --hallcam：摆好角色和机位
	float hallCamArg[4];		//   机位参数 x,z,yaw,pitch
	int hallHoverArg;			// --hallhover N：强制高亮第 N 张球台
	int hallPlayTable;			// --hallplay N：直接在第 N 张球台开局
	int hallPanelArg;			// --hallpanel N：在第 N 张球台弹出对战设置面板
	bool debugPick;				// --pick：直接生成一个台面道具
	bool debugCoin;				// --coin：直接进「猜球定发球」画面
	int debugItem;				// --item N：直接发第 N 个道具并用掉
	int tutorialDebugN;			// --tutorial N：直接摆到新手教程第 N 步（-2 = 开场对话）
	bool testMove;				// --test-move：验「按键卡住 → 回菜单清键 → 人能不能走」
	int debugRally;				// --rally N：把相持回合数按在 N
	bool roundsPending;			// --rounds：场景建好后把大比分写到牌子上
	// 联机自检
	int netAutoArgs;			// 0 无 / 3 远程房主 / 4 远程客机
	int netAutoBo;				// --bo：自检建房用的赛制
	bool netAutoBot;			// --netbot：联机自检机器人
	int netAutoFrames;			// --netframes：联机自检跑多少帧后退出
	std::string netShotName;	// --shotname：自检截图文件名
	std::string netSrvAddr;		// --srvhost/--srvjoin：中继服务器地址 host:port
	std::string netSrvCode;		// --srvjoin：6 位房间号
	bool lanEnterPreview;		// --lan-enter：直接进局域网大厅
	bool lanDirectPreview;		// --lan-direct IP：直接进大厅并单播直连该 IP
	std::string lanDirectIP;
	bool srvHostTest;			// --srvhost-test：自检游戏内启动中继 + cpolar
	bool frameDbg;				// 环境变量 FRAME_DBG：帧时采样开关

	LaunchOptions();
};

LaunchOptions parseLaunchOptions(int argc, char** argv);
