#pragma once
// ===========================================================================
// app/SelfCheck.h —— 自检 / 出图预设的收拢
//
//   selfCheckStartup(opts)      启动初始化之后：按命令行把画面摆到指定状态
//   selfCheckBeforePoll(opts)   每帧最前：--srvhost-test 后台开房状态打印
//   selfCheckLateFrame(opts)    自动对局摘要（每 60 帧）、--rounds 补写大比分
//   selfCheckPostUpdate(opts)   玩法更新后：--rally 固定相持回合数
//   selfCheckAfterRender(...)   渲染后：帧时探针、联机/自检自动截图退出
// ===========================================================================
#include "Angel.h"
#include "app/LaunchOptions.h"

void selfCheckStartup(const LaunchOptions& opts);
void selfCheckBeforePoll(const LaunchOptions& opts);
void selfCheckLateFrame(const LaunchOptions& opts);
void selfCheckPostUpdate(const LaunchOptions& opts);
void selfCheckAfterRender(const LaunchOptions& opts, GLFWwindow* window, double frameStart);
