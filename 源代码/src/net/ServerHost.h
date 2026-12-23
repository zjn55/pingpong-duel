#pragma once
// ===========================================================================
// net/ServerHost.h —— 游戏内一键开启「远程联机房」（中继 + cpolar 隧道）
//
// 不再需要玩家双击 一键开房.bat：
//   · 进入远程联机页时调 serverHostConfigured() 检查本机是否装好
//     Python 3 / 服务器/relay_server.py / cpolar / cpolar authtoken；
//   · 没配好就禁用「创建房间」，只允许加入别人的房间；
//   · 配好了点「创建房间」→ serverHostBegin() 后台启动中继和 cpolar（无终端窗口），
//     每帧 serverHostPump() 轮询日志，拿到公网地址后状态变 READY；
//   · 页面随后用公网地址连回本机中继建房，并把地址显示在大厅里给对面。
//   · 离开房间 / 退出程序时 serverHostShutdown() 把两个子进程一起关掉。
// ===========================================================================

// 检查本机开房环境；返回 true = 可以创建房间
bool serverHostConfigured();

// 最近一次检查失败的原因（UTF-8 短句，用于控制台日志 / 调试；界面显示固定贴图）
const char* serverHostConfigError();

// 开始后台启动中继 + cpolar（异步，不阻塞界面）。重复调用无副作用
void serverHostBegin();

// 每帧调用：等待中继端口起来 → 启动 cpolar → 从日志解析公网地址
void serverHostPump();

// 状态：0 空闲 / 1 正在启动中继 / 2 正在等 cpolar 公网地址 / 3 地址已就绪 / 4 启动失败
int serverHostState();

// 状态 3 时的公网地址（host:port）；其他状态返回空串
const char* serverHostAddr();

// 状态 4 时的失败原因（UTF-8 短句）
const char* serverHostError();

// 停止自己启动的子进程并回到状态 0（可重复调用）
void serverHostShutdown();