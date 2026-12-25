#pragma once
// ===========================================================================
// ui/Tutorial.h —— 新手教程
//
// 走法（按用户定的流程，击球已改为鼠标）：
//   进游戏先停在主菜单 → 弹一个小对话 →「开始教程」→ 强制进教程，按顺序走：
//     1. 走位：W A S D 四个键都按过才通过
//     2. 发球：按 R / F / V 选左 / 中 / 右落点，各按一次左键才通过
//     3. 移动后发球：先走一步，再按 R / F / V 选落点、左键发球（这一段没有 AI 对手）
//     4. 接球：AI 发球过来，球停在你面前，用 左键 / 右键 / 中键 各打回去一次
//     5. 认识操作：R / F / V 选落点、三个鼠标键分别是哪种球（Enter 继续）
//     6. 实战：和入门 AI 打一局，不管输赢都算毕业
//
//   教程中途随时可以按 Esc / Tab 退出。
//   比赛里按 F3 可以随时重新打开教程（快捷入口）。
//
//   「已看过」写在 %APPDATA%\PingPongDuel\profile.ini 里（tutorial=1），
//   写不进去（比如目录只读）也只是每次都弹，不影响玩。
// ===========================================================================

// 开始新手教程（会自己切到比赛状态，替玩家开一局）
void tutorialStart();

// 教程结束（通关 / Esc / Tab 退出）时的回调：由 app/GameFlow 在启动时注册，负责回到主菜单。
// 教程不再直接调 menuOpen()（避免教程与菜单互相调对方的流程）。
typedef void (*TutorialExitFn)();
void tutorialSetExitHandler(TutorialExitFn fn);

// 现在是否在教程里（main.cpp 用它决定要不要把按键先交给教程）
bool tutorialActive();

// 教程进行到「和 AI 实战」这一步了吗？
// true = 已经进入正常比赛，HUD 的按键提示 / 发球条应该照常显示
bool tutorialShowHints();

// 现在要不要冻住玩家的走位？
// 已经不再锁了（第 4 步改成「球停在原地，玩家自己走过去打」），
// 接口留着是为了调用点不用大改，始终返回 false。
bool tutorialLockMove();

// 教程是不是正处在「第 4 步：球停着等你点鼠标（左键 / 右键 / 中键）」这一段？
// 自检要拿它判断「这一拍该由教程接管（别自动帮我打）」
bool tutorialAwaitingHit();

// 每帧推进（在主循环 matchUpdate 之后调用）
void tutorialUpdate(float dt);

// 画引导层（在 drawHud() 之后调用，自己管 2D 层的 begin/end）
void tutorialDraw();

// 画世界空间里的特效（停球时那圈向球心收缩的红色光圈）
// 必须在场景 drawNode(rootNode) 之后、drawHud() 之前调用
void tutorialDraw3D();

// 键盘击球（教程第 4 步：球停着等击球时，J / K / L 各打一次）。
// 参数：zone —— int，0 左（J）/ 1 中（K）/ 2 右（L）
// 返回：bool，true = 这一下被教程吃掉了（还没走到球跟前，别真的挥拍）；
//       false = 正常交给比赛去挥拍（到位时这里顺便把这一拍记进进度）
bool tutorialHitZone(int zone);

// 键盘发球（教程第 2 / 3 步）：记下这一发按的是 J / K / L 哪个落点区，等球真的飞出去再记账。
// 参数：zone —— int，0 左（J）/ 1 中（K）/ 2 右（L）
void tutorialServeZone(int zone);

// 键盘入口。返回 true = 这个键被教程吃掉了，不要再往下传给比赛
// 参数：key —— int，GLFW 键码（只处理 Esc / Tab / Enter 和 WASD 走位；击球全走鼠标）
bool tutorialKey(int key);

// ---- 开场对话（挂在主菜单最上层，只在「第一次玩」时弹）----
// 弹出对话（main 启动时调用一次）
void tutorialIntroShow();

// 对话是不是还开着
bool tutorialIntroActive();

// 画对话（在 menuDraw() 之后调用）
void tutorialIntroDraw();

// 鼠标点击。返回 true = 点在对话上（菜单不要再处理这次点击）
// 参数：x, y —— double，光标在帧缓冲里的坐标
bool tutorialIntroClick(double x, double y);

// 键盘。返回 true = 这个键被对话吃掉了
bool tutorialIntroKey(int key);

// 教程是否已经看过（读 %APPDATA%\PingPongDuel\profile.ini 里的 tutorial=1）
bool tutorialSeen();

// 把「已看过」标记清掉，下次启动又会自动弹（设置页「重看新手教程」用）
void tutorialResetSeen();

// 自检用：直接跳到第 n 步出图（0 起步），不改变「已看过」标记
// 参数：n —— int，0 走位 / 1 发球 / 2 移动发球 / 3 接球 / 4 认识键位 / 5 实战 / 6 完成
void tutorialDebugStep(int n);