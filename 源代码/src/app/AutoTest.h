#pragma once
// ===========================================================================
// app/AutoTest.h —— 自动化自检入口（仅自检 / 出图 / 联机测试用，正常游玩不生效）
// ===========================================================================

// 自动联机大厅自检脚本（由环境变量 LT_ROLE 打开；在主循环 flowUpdate 之后、LT 脚本位置每帧调用）
void autotestLobbyScript();

// 自动对局自检（--auto-game 时每帧调用）：
//   自动发球 / 自动接球 / 自动走位；testMove = true 时还跑「Shift 卡键 → 清键 → 能走」复现
// 参数：dt —— float，本帧时间（秒）；testMove —— bool，是否跑卡键复现
void autotestAutoGameUpdate(float dt, bool testMove);

// 本局自检里玩家成功挥拍的次数（--auto-game 结束时打印用）
int autotestPlayerHits();