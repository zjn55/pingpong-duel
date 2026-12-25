// ===========================================================================
// app/GameFlow.cpp —— 游戏流程总控（唯一状态机）的实现
//
// 原先这些流程散落在：main.cpp 主循环 + 键盘回调、Menu.cpp 的按钮回调与 menuOpen /
// menuStartMatch、LanLobby.cpp 的 hallWalkEnter、Tutorial.cpp 的 menuOpen、Match.cpp 的
// gameState 赋值。现在全部收拢到这里，各模块只做自己那一层的事。
// ===========================================================================
#include "GameFlow.h"

#include "../core/Globals.h"
#include "../ui/Menu.h"
#include "../ui/Tutorial.h"
#include "../game/Match.h"
#include "../game/HallWalk.h"
#include "../game/Appearance.h"
#include "../world/Hall.h"
#include "../world/Scene.h"
#include "../net/NetGame.h"
#include "../net/LanLobby.h"
#include "../net/ServerHost.h"
#include "../audio/Audio.h"

#include <iostream>

// ---------------------------------------------------------------------------
// 内部：立刻进馆（保留联机大厅连接）：收起菜单面板 → 球馆复位 → 切 GS_HALL
// 参数：restorePos —— bool，false（默认）= 从菜单 / 首次大厅入口进馆，回入口初始位置与默认视角；
//       true = 从对局退出回球馆，恢复赛前在球馆里的站位与视角
// 说明：菜单面板先收（hallWalkEnter 只管球馆自己的状态），gameSetState 负责清按住型按键
// ---------------------------------------------------------------------------
static void enterHallNow(bool restorePos = false)
{
	menuClosePanel();
	hallWalkEnter(restorePos);
	gameSetState(GS_HALL);
}

// ---------------------------------------------------------------------------
// 新手教程结束（通关 / Esc / Tab）→ 回主菜单
// ---------------------------------------------------------------------------
static void onTutorialExit()
{
	flowOpenMenu();
}

// ---------------------------------------------------------------------------
// 消费菜单抛来的意图（进馆 / 开局 / 开教程）
// ---------------------------------------------------------------------------
static void consumeMenuIntent()
{
	MenuIntent mi = menuTakeIntent();
	switch (mi)
	{
	case MI_NONE:
		break;

	case MI_ENTER_HALL:
		flowEnterHall();
		break;

	case MI_ENTER_HALL_KEEP_LOBBY:
		flowEnterHallKeepLobby();
		break;

	case MI_START_AI_MATCH:
		flowStartAiMatch();
		break;

	case MI_START_TUTORIAL:
		flowStartTutorial();
		break;

	default:
		break;
	}
}

// ---------------------------------------------------------------------------
// 消费大厅事件：联机大厅里双方接受邀请开局 / 对手外观更新 / 请回球馆
// （LanLobby 不再直接认识 Menu / HallWalk / Appearance，只置事件标志）
// ---------------------------------------------------------------------------
static void consumeLobbyEvents()
{
	if (!lanLobbyActive()) return;

	// -- 双方接受邀请（局域网握手完成 / 远程都点了接受）→ 对齐球台并同时开局 --
	LobbyStartInfo startInfo;
	if (!netInMatch() && lanLobbyTakeStart(startInfo)) {
		menuClosePanel();
		pauseResume();
		hallWalkBeginMatch(startInfo.table);		// 藏馆内角色、放出比赛场地、球馆平移到约定球台
		if (startInfo.remote) {
			// 远程球馆：任意两人开打，物理主机不一定是房主 0 号位
			netBeginLobbyMatch(startInfo.itemMode ? 1 : 0, startInfo.bo,
				startInfo.authoritySlot, startInfo.opponentSlot, startInfo.matchId);
		}
		else {
			netSetLanMatchConfig(startInfo.itemMode, startInfo.bo, startInfo.matchId);
			netBeginMatchNow();					// 局域网：主机算物理发快照，客机发按键收快照
		}
		lanLobbyOnMatchStarted(startInfo.table);
		audioPlay("round", 0.8f);
		std::cout << "[联机大厅] 联机对局开始：" << startInfo.table << " 号球台（"
			<< (startInfo.itemMode ? "道具赛" : "经典模式") << "，BO" << startInfo.bo << "）" << std::endl;
	}

	// -- 对手外观（球衣色 + 头像）更新 → 写进外观模块；对局中立刻刷新人物 --
	glm::vec3 body;
	int avatar = 0;
	if (lanLobbyTakeRemoteLook(body, avatar)) {
		lookRemote.body = body;
		lookRemote.avatar = avatar;
	}
	if (lanLobbyTakeLookApply() && netInMatch()) {
		lookApplyBodies();
		lookApplyFaces();
	}

	// -- 大厅请求切回球馆（对局里对手离开 / 主动回大厅）→ 保留房间连接进馆 --
	if (lanLobbyTakeHallEnter()) {
		enterHallNow(true);
		std::cout << (lanLobbyRemote() ? "[远程联机] 已回到远程球馆大厅"
			: "[联机大厅] 已回到联机大厅球馆") << std::endl;
	}
}

// ---------------------------------------------------------------------------
// 联机异常回退：对局里对手退出 / 掉线；远程大厅连接断开
//   在大厅模式下回球馆（房间继续）；兜底：不在大厅里却收到对手离开（异常断线）→ 关会话回主菜单
// ---------------------------------------------------------------------------
static void handleNetFallback()
{
	if (netTakePeerGone()) {
		if (lanLobbyActive()) {
			if (lanLobbyRemote() && !netRelayRoomOpen()) {
				lanLobbyLeave();
				flowOpenMenu();
				menuShowNotice("m_rm_back", 4.5f);
				std::cout << "[远程联机] 房间连接已断开，回到主菜单" << std::endl;
			}
			else {
				lanLobbyReturnToHall();
				if (lanLobbyTakeHallEnter()) enterHallNow(true);	// 消费「回大厅」标志并恢复赛前站位、视角
				std::cout << (lanLobbyRemote() ? "[远程联机] 对手已离开对局，回到球馆大厅（房间继续）"
					: "[联机大厅] 对手已离开对局，回到联机大厅球馆") << std::endl;
			}
		}
		else {
			netShutdown();
			serverHostShutdown();
			flowOpenMenu();
			menuShowNotice("m_rm_back", 4.5f);
			std::cout << "[联机] 对方已离开，回到主菜单" << std::endl;
		}
	}

	// 远程大厅里连接断了（房主解散房间 / 中继断开）：别把人困在空球馆里
	if (lanLobbyActive() && lanLobbyRemote() && !netRelayRoomOpen()) {
		lanLobbyLeave();
		flowOpenMenu();
		menuShowNotice("m_rm_back", 4.5f);
		std::cout << "[远程联机] 房间连接已断开，回到主菜单" << std::endl;
	}
}

// ===========================================================================
// 对外接口
// ===========================================================================

void flowInit()
{
	tutorialSetExitHandler(&onTutorialExit);
}

void flowUpdate(float dt)
{
	// 1) 菜单意图：点「进入球馆 / 开始比赛 / 新手教程」等（在点击/按键那一帧置下，这里执行）
	consumeMenuIntent();

	// 2) 远程联机：房间一建好 / 一进房就立刻进球馆大厅，不等第二个人
	if (gameState == GS_MENU && menuPage == MP_SERVER && netRelayRoomOpen()) {
		if (lanLobbyEnterRemote()) {
			audioPlay("bounce", 0.5f);
			enterHallNow();
			std::cout << "[远程联机] 已进入球馆大厅（可等人加入，也可先选球台）" << std::endl;
		}
	}

	// 3) 给大厅喂本机在馆里的位置 / 朝向 / 球衣色 / 头像（LanLobby 不再直接读 HallWalk / Appearance）
	lanLobbySetLocalPresence(hallWalkPos.x, hallWalkPos.z, hallWalkCamYawDeg(), lookLocal.body, lookLocal.avatar);

	// 4) 大厅每帧：收发广播、推进邀请 / 握手（不管在球馆还是练球都在跑）
	if (lanLobbyActive()) lanLobbyUpdate(dt);

	// 5) 消费大厅事件：开局 / 对手外观 / 回大厅
	consumeLobbyEvents();

	// 6) 联机异常回退：对手离开 / 断开
	handleNetFallback();

	// 7) 球馆走动：菜单面板盖在馆内时锁住移动（HallWalk 不再认识 Menu）
	hallWalkSetInputLocked(menuPageOpen());
}

void flowOpenMenu()
{
	if (lanLobbyActive()) lanLobbyLeave();	// 回主菜单 = 退出联机大厅（停广播、关会话）
	hallWalkLeave();						// 回菜单：藏馆内角色、收悬停光圈、球馆复位、藏比赛场地
	menuResetToMain();						// 菜单自己回主页面（清提示条 / 帮助 / 暂停 / 选台状态）
	audioLoop("step", 0.0f);				// 回菜单要停掉脚步循环
	gameSetState(GS_MENU);
}

void flowEnterHall()
{
	if (lanLobbyActive()) lanLobbyLeave();	// 从单机入口进馆 = 不是联机大厅
	enterHallNow();
}

void flowEnterHallKeepLobby()
{
	enterHallNow();
}

void flowReturnToHall()
{
	pauseResume();
	audioLoop("step", 0.0f);

	if (lanLobbyActive()) {
		// 联机大厅里：回球馆大厅（AI 练球 / 联机对局都回得去，大厅不掉线），恢复赛前站位与视角
		lanLobbyReturnToHall();				// 收拾大厅对局状态（内部置「回大厅」标志）
		if (lanLobbyTakeHallEnter()) enterHallNow(true);
		std::cout << (lanLobbyRemote() ? "[远程联机] 已回到远程球馆大厅"
			: "[联机大厅] 已回到联机大厅球馆") << std::endl;
		return;
	}

	// 单机：直接结束对局回球馆（gameSetState 会清掉按住型按键，防止 Shift 卡住），恢复赛前站位与视角
	enterHallNow(true);
	std::cout << "[提示] 已结束对局，返回球馆" << std::endl;
}

void flowStartAiMatch()
{
	if (!lanLobbyActive() && netStatusCode() != 0) netShutdown();	// 旧联机会话先断掉；联机大厅里要保留房间连接
	if (lanLobbyActive()) {
		lanLobbyCancelInvite();		// 去和 AI 练球就不挂着对战邀请了（大厅广播照常）
		lanLobbyOnAiPracticeStarted();
	}

	bool fromHall = menuFromHall();
	int table = menuPendingTable();
	menuClosePanel();
	pauseResume();

	if (fromHall && table >= 0) {
		hallWalkBeginMatch(table);			// 藏馆内角色、显示比赛场地、球馆平移到所选球台
	}
	else {
		sceneSetArenaVisible(1);			// 不是从球馆来的（比如旧入口）：把比赛场地摆到 1 号球台
		hallAlignToTable(1);
	}
	matchStart();							// 里面会把 gameState 置成 GS_PLAYING
	audioPlay("round", 0.8f);
}

void flowRestartMatch()
{
	pauseResume();
	matchStart();
}

void flowStartTutorial()
{
	pauseResume();
	menuClosePanel();
	tutorialStart();
}