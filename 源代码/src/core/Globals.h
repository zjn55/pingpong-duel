#pragma once
// ===========================================================================
// core/Globals.h —— 全局上下文（窗口 / 相机 / 光源 / 场景根 / 游戏状态 / 自检开关）
//
// 这些量被多个模块共享，集中放在这里统一声明，定义都在 Globals.cpp。
// 各模块只读自己需要的部分，不在这里塞业务数据（球、比分在 game/ 里）。
// ===========================================================================

#include "Angel.h"
#include <glm/glm.hpp>
#include "Camera.h"
#include "SceneGraph.h"

// ---- 窗口 ----
extern int WIDTH;
extern int HEIGHT;
extern const char* WINDOW_TITLE;
extern GLFWwindow* gWindow;

// ---- 相机 ----
extern Camera* camera;
extern glm::vec3 viewTarget;		// 自由浏览时的注视点
extern bool dragging;
extern double lastMouseX;
extern double lastMouseY;

// ---- 场景 ----
extern SceneNode* rootNode;

// ---- 房间尺寸（定义在 world/Scene.cpp）----
extern const float ROOM_HALF;		// 墙到中心的距离
extern const float ROOM_HEIGHT;		// 层高

// ---- 光源 ----
extern glm::vec3 lightPos;
extern glm::vec3 lightColor;
extern glm::vec3 ambientColor;
extern glm::mat4 shadowMatrix;

// ---- 游戏阶段 ----
// GS_MENU：停在主菜单（单机 / 联机 / 设置），相机还是自由环绕
enum GameState { GS_MENU = 0, GS_IDLE, GS_PLAYING, GS_OVER, GS_HALL };
extern GameState gameState;
// 切换游戏阶段的唯一入口：状态真的变了才赋值，并顺手清空「按住型」按键表
// （避免 Shift / WASD 在切窗口或切状态时收不到 RELEASE 而卡在按下状态）。
// 主菜单 / 球馆 / 回对局的流程切换统一由 app/GameFlow 调用；对局模块只在开局 / 整场结束时调。
void gameSetState(GameState s);

// ---- 菜单里的可调项 ----
extern int aiLevel;				// AI 强度：0 入门 / 1 简单 / 2 普通 / 3 困难 / 4 大师
extern float volumeMaster;		// 主音量 0~1（设置页可调）
extern float camSens;			// 鼠标转视角灵敏度倍率（0.3~2.0）
extern bool fullscreenOn;		// 当前是不是全屏
extern int resolutionIndex;		// 窗口分辨率档位：0 1000x640 / 1 1280x800 / 2 1600x900
extern int matchBestOf;			// 赛制：3 / 5 / 7 局几胜（赢 (matchBestOf+1)/2 局拿下整场）
extern bool itemMode;			// 模式：false = 经典（纯对打）/ true = 道具赛（局间选道具）
// 联机时谁在跑规则（主机权威）：道具赛只由这一侧推进流程，另一侧照抄快照
extern bool netHostAuthority;

// ---- 键盘状态（WASD 之类的持续按键）----
extern bool keyDown[512];

// ---- 玩家视角（鼠标拖动改这两个值）----
extern float playYaw;				// 水平偏航角（度）
extern float playPitch;				// 俯仰角（度，正数向下看）
// 观战（坐椅子上）的环绕轨道相机：鼠标拖动改 yaw/pitch，dist 固定
extern float specYaw;
extern float specPitch;
extern float specDist;

// ---- 比赛操作：WASD 走位，J / K / L 击球（打左 / 中 / 右，击球方式按球高自动选）----
// 鼠标在比赛里不再参与击球，原 mouseFBX / mouseFBY / shotZone 已随准星一起移除。

// ---- 比赛相机相对玩家脚底的位置偏移（米，世界坐标）----
// 按住 Shift + 方向键 / W S 可以现场调试，Backspace 复位
extern glm::vec3 camOffset;
glm::vec3 cameraDefaultOffset();	// 默认偏移（复位用）

// ---- 新手教程：把球「停住」----
// 教程教接球那一步，球飞进玩家判定框后要悬停等他按键。
// true = 这一帧跳过球物理积分（球停在原地、也不判出界），由 Tutorial.cpp 每帧摆位置。
extern bool tutorialFreezeBall;

// ---- 击球范围可视化（F1 切换）----
extern bool showReach;			// true = 画出双方三个动作的击球范围（三段并集，三色线框）
extern SceneNode* reachBoxNode;		// 0 号位（近端 / 自己）的范围根节点（三个动作带子节点）
extern SceneNode* reachBoxNode2;	// 1 号位（远端 / 对手）的范围根节点
extern SceneNode* reachBandNode[2][3];	// [side][action] 三个动作的判定盒节点（0 低球 / 1 正常 / 2 高球）
extern SceneNode* ballNode;			// 场景里的球节点（在 world/Scene.cpp 里创建）
extern SceneNode* ballShadowNode;	// 球的落地影子（半透明圆盘，也在 world/Scene.cpp 里创建）

// ---- 道具赛：悬在球网上方的三个悬浮道具（左 / 中 / 右）----
// 只在「局间选道具」时显示，平时 visible = 0，不参与遮挡，也不挡球
extern SceneNode* itemPad[3];		// 0 左（红）/ 1 中（黄）/ 2 右（蓝）
extern const float ITEM_FLOAT_X[3];	// 三个悬浮道具的中心 x（-0.36 / 0 / +0.36）
extern const float ITEM_FLOAT_Y;	// 悬浮道具的中心高度（台面上方，球网之上）
extern const float ITEM_FLOAT_Z;	// 悬浮道具所在平面（球网正上方 z = 0）
extern const float ITEM_WALL_Z;		// 旧名保留，等于 ITEM_FLOAT_Z

// ---- 球的运动拖影（让轨迹看起来是连续的线，不是一串点）----
const int BALL_TRAIL_COUNT = 18;			// 一共几颗拖影球
extern SceneNode* ballTrailNodes[BALL_TRAIL_COUNT];
extern int reachPreview;			// -1 / 3 = 显示全部三段；0/1/2 = 只显示该动作段（出图调试用）

// ---- 自检 / 预览开关（命令行参数）----
extern bool autoMode;			// --auto：渲染若干帧后截图退出
extern bool autoGame;			// --auto-game：自动开局跑一段
extern bool noAutoServe;		// --noserve：自检时故意不发球，验「发球时限」判罚
extern int frameCount;
extern int AUTO_MODE_FRAMES;
extern int autoShotType;		// --shot N：自动击球时用第 N 种动作
extern int netHits;				// 撞网次数统计
extern int posePreview;			// --pose N：只摆第 N 种挥拍姿势
extern bool walkPreview;		// --walk：摆成侧移碎步姿势
extern double lastFrameTime;

// ---- 垂直同步（F2 切换；默认开，画面不撕裂、帧间隔稳定）----
extern bool vsyncOn;
void applyVsync(bool on);			// 立刻把当前的垂直同步状态应用到窗口

// ---- 帧率上限（设置页第 5 行 / F2 循环切换）----
// 0 = 跟随显示器（垂直同步）  1 = 60  2 = 120  3 = 144  4 = 不限
extern int fpsMode;
void applyFpsMode();			// 按 fpsMode 设置垂直同步与限速
float fpsTargetFps();			// 当前限速（帧/秒），返回 0 表示不额外限速

// ---- 伪随机（固定种子，自检可复现）----
float rand01();
float randRange(float a, float b);