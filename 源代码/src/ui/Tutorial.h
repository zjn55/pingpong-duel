#pragma once
// ===========================================================================
// ui/Tutorial.h —— 新手教程（首次启动自动播放，设置页可以重看）
//
// 做法：教程不是另写一套玩法，而是直接开一局真实比赛（AI 固定「入门」），
// 在旁边叠一层引导。每一步只认一个「做到的动作」，做到了才往下走：
//   1. 左右走位      → 玩家沿着 X 轴移动够 0.55 米
//   2. 发球          → 球真的从手里飞出去（ball.active 且 lastHitter == 0）
//   3. 击球          → playerHitCount 增加过
//   4. 规则说明      → 按 Enter
//   5. 选道具        → 发球穿墙拿到一个道具（match.pickMine 有效）
//   6. 用道具        → 按空格用掉，itemUseSfxCount 增加
// 每一步都可以按 Enter 跳过，Esc 随时退出。
// ===========================================================================

// 开始新手教程（会自己切到比赛状态，替玩家开一局）
void tutorialStart();

// 现在是否在教程里（main.cpp 用它决定要不要把按键先交给教程）
bool tutorialActive();

// 每帧推进（在主循环 matchUpdate 之后调用）
void tutorialUpdate(float dt);

// 画引导层（在 drawHud() 之后调用，自己管 2D 层的 begin/end）
void tutorialDraw();

// 键盘入口。返回 true = 这个键被教程吃掉了，不要再往下传给比赛
bool tutorialKey(int key);

// 教程是否已经看过（读 %APPDATA%\PingPongDuel\profile.ini 里的 tutorial=1）
bool tutorialSeen();

// 把「已看过」标记清掉，下次启动又会自动弹（设置页「重看新手教程」用）
void tutorialResetSeen();

// 自检用：直接跳到第 n 步出图（0 起步），不改变「已看过」标记
void tutorialDebugStep(int n);