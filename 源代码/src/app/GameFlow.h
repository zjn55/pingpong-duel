#pragma once
// ===========================================================================
// app/GameFlow.h —— 游戏流程总控（唯一状态机）
//
// 职责：所有「阶段切换」与「跨模块流程」只在这里发生：
//   主菜单 ↔ 球馆 ↔ 对局 ↔ 结算 / 新手教程 / 联机大厅（局域网 · 远程）
//
// 边界（谁负责什么）：
//   · ui/Menu       只管页面与按钮；要进馆 / 开局 / 开教程时抛「意图」（menuTakeIntent）
//   · ui/Tutorial   只管教程步骤；结束时回调 flowOpenMenu（启动时由 flowInit 注册）
//   · game/Match    只管比赛规则；联机上下文由 net 层用 matchSetNetMode/matchSetBenchCount 推入
//   · game/HallWalk 只管球馆走动；菜单遮罩是否锁移动由流程层每帧推入（hallWalkSetInputLocked）
//   · net/LanLobby  只管大厅协议；本机位置/外观由流程层喂入，回大厅等事件由流程层取走
//   · main.cpp      只管窗口、输入回调、渲染与把每帧交给 flowUpdate()
//
// 状态归属：
//   GS_MENU / GS_HALL / GS_IDLE 只由本模块通过 gameSetState() 写入；
//   GS_PLAYING 由 matchStart() 写入（开局即比赛）；GS_OVER 由 Match / NetGame 在整场结束时写入。
// ===========================================================================

// 启动时调一次（注册教程结束回调等）
void flowInit();

// 每帧推进：在主循环里 netPoll / serverHostPump 之后、各模块 update 之前调用
// 做的事：消费菜单意图 → 远程房间建好自动进馆 → 给大厅喂本机在场数据并推进大厅 →
//         消费大厅事件（开局 / 对手外观 / 回大厅）→ 联机对手离开或断线时回退 →
//         每帧把「菜单面板开着」同步给 HallWalk 当移动锁
// 参数：dt —— float，本帧时间（秒）
void flowUpdate(float dt);

// ---- 流程动作（输入回调等地方需要切状态时调用）----
void flowOpenMenu();          // 回主菜单：离开联机大厅、离馆、菜单回主页面、停脚步、切 GS_MENU
void flowEnterHall();         // 进馆（单机入口）：若在联机大厅先离开，再进馆
void flowEnterHallKeepLobby();// 进馆并保留联机大厅连接（刚进大厅成功 / 自检直接进大厅时用）
void flowReturnToHall();      // 从对局 / 练球 / 教程回球馆：在联机大厅里保留房间连接，否则直接回球馆
void flowStartAiMatch();      // 按菜单当前设置开局（单机；在联机大厅里 = 和 AI 练球）
void flowRestartMatch();      // 结算画面单机重开一局
void flowStartTutorial();     // 开始新手教程（会收起菜单面板并暂停状态）