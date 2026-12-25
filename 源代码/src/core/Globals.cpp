// ===========================================================================
// core/Globals.cpp —— 全局上下文定义
// ===========================================================================
#include "Angel.h"
#include "Globals.h"

// ---- 窗口 ----
int WIDTH = 1000;
int HEIGHT = 640;
const char* WINDOW_TITLE = "乒乓对决";
GLFWwindow* gWindow = NULL;

// ---- 相机 ----
Camera* camera = new Camera();
glm::vec3 viewTarget = glm::vec3(0.0f, 1.15f, 0.0f);
bool dragging = false;
double lastMouseX = 0.0;
double lastMouseY = 0.0;

// ---- 场景根 ----
SceneNode* rootNode = NULL;

// ---- 光源 ----
glm::vec3 lightPos = glm::vec3(0.0f, 2.32f, 0.0f);
glm::vec3 lightColor = glm::vec3(1.15f, 1.08f, 0.98f);
glm::vec3 ambientColor = glm::vec3(0.34f, 0.35f, 0.39f);
glm::mat4 shadowMatrix(1.0f);

// ---- 游戏阶段：一进来就停在主菜单 ----
GameState gameState = GS_MENU;

// ---- 菜单可调项 ----
int aiLevel = 2;				// 默认「普通」
float volumeMaster = 0.7f;		// 默认 70% 音量
float camSens = 1.0f;			// 默认灵敏度
bool fullscreenOn = false;
int resolutionIndex = 0;
int matchBestOf = 5;			// 默认 5 局 3 胜，设置页可改 3 / 5 / 7
bool itemMode = false;			// 默认经典模式；在「对战设置」里切到道具赛
bool netHostAuthority = false;	// 联机时本机是不是跑规则的那一侧（主机）

// ---- 键盘状态 ----
bool keyDown[512] = { false };

// ---------------------------------------------------------------------------
// 切换游戏阶段（唯一入口）
// 参数：s —— GameState，目标阶段
// 说明：状态真的变化时才赋值，并把 keyDown 整张表清空——按住 Shift 调相机 / 按住 WASD
//       走位时如果切状态（或切窗口丢 RELEASE），不收这一下就会永远卡在「按下」。
// ---------------------------------------------------------------------------
void gameSetState(GameState s)
{
	if (gameState == s) return;
	gameState = s;
	for (int i = 0; i < 512; ++i) keyDown[i] = false;
}

// ---- 玩家视角：略向下看一点，站在后脑勺后面
// （第 40 轮：按用户要求整体上抬 5°，35.6 → 30.6，看球更平、天花板少一点）
// 现在比赛中鼠标专门用来点鼠标键击球，这两个值固定不再被鼠标改（Shift+方向键调试仍可改）
float playYaw = -0.6f;
float playPitch = 30.6f;

// ---- 比赛操作：鼠标不再参与击球（J / K / L 打左 / 中 / 右），原鼠标准星 / shotZone 已移除 ----

// ---- 观战（坐在椅子上）的环绕轨道相机 ----
// specYaw 绕 Y 转、specPitch 抬降、specDist 离球桌中心的距离；鼠标拖动改前两个
float specYaw = 0.0f;
float specPitch = 16.0f;
float specDist = 6.2f;

// ---------------------------------------------------------------------------
// 比赛相机相对玩家脚底的默认偏移
// 参数：无
// 返回值：glm::vec3，x 向右、y 向上、z 向后（玩家朝 -Z，所以 +z 就是后退）
// 说明：这是调出来的「脑后视角」起点，按 Backspace 就回到这里
// ---------------------------------------------------------------------------
glm::vec3 cameraDefaultOffset()
{
	return glm::vec3(0.10f, 2.77f, 1.65f);
}

glm::vec3 camOffset = cameraDefaultOffset();

// ---- 击球范围可视化：默认开着，方便看清「拍子附近才算够得着」，F1 切换 ----
bool tutorialFreezeBall = false;	// 教程「教接球」那一步把球悬停住（见 Tutorial.cpp）
bool showReach = false;		// 默认不显示判定框（F1 打开，自检出图时再加 --reach）
SceneNode* reachBoxNode = NULL;
SceneNode* reachBoxNode2 = NULL;	// 1 号位（远端）的范围根节点
SceneNode* reachBandNode[2][3] = { { NULL, NULL, NULL }, { NULL, NULL, NULL } };	// [side][action] 三个动作的判定盒
int reachPreview = -1;					// -1 / 3 = 全部三段；0/1/2 = 只显示该动作段（出图调试）
SceneNode* ballShadowNode = NULL;		// 球的落地影子（Scene.cpp 里创建）
SceneNode* itemPad[3] = { NULL, NULL, NULL };	// 道具赛三个悬浮道具
const float ITEM_FLOAT_X[3] = { -0.30f, 0.0f, 0.30f };
const float ITEM_FLOAT_Y = 1.09f;
const float ITEM_FLOAT_Z = 0.0f;
const float ITEM_WALL_Z = 0.0f;					// 旧名保留
SceneNode* ballTrailNodes[BALL_TRAIL_COUNT] = { NULL };

// ---- 自检 / 预览 ----
bool autoMode = false;
bool autoGame = false;
bool noAutoServe = false;
int frameCount = 0;
int AUTO_MODE_FRAMES = 30;
int autoShotType = 1;
int netHits = 0;
int posePreview = -1;
bool walkPreview = false;
double lastFrameTime = 0.0;

// ---------------------------------------------------------------------------
// 垂直同步开关（F2 切换）
// 默认开着：不锁帧的话实测会跑到 300~400 帧/秒，画面被撕成几条、帧间隔在
// 1.4 ms ~ 7.6 ms 之间乱跳，看着就是"发卡"；开了之后帧间隔稳定在一个刷新周期。
// ---------------------------------------------------------------------------
bool vsyncOn = true;

// ---------------------------------------------------------------------------
// 把当前的垂直同步状态应用到窗口
// 参数：on —— bool，true = 开（自适应优先，退回普通垂直同步）、false = 关（帧率不封顶）
// ---------------------------------------------------------------------------
void applyVsync(bool on)
{
	if (gWindow == NULL) {
		return;
	}
	if (!on) {
		glfwSwapInterval(0);
		return;
	}
	// 先试自适应（GLFW 的 -1）：掉一帧就撕一下，不会被强行压到半速；
	// 显卡/驱动不支持时会报错，这时退回普通垂直同步（1）
	glfwSwapInterval(-1);
	if (glfwGetError(NULL) != GLFW_NO_ERROR) {
		glfwSwapInterval(1);
	}
}

// ---------------------------------------------------------------------------
// 帧率上限：0 = 跟随显示器（垂直同步），1/2/3 = 60/120/144，4 = 不限
// 说明：
//   前四种里只有 0 走垂直同步（由显示器决定节拍），1~4 都关掉垂直同步，
//   由主循环里的「帧率限制器」自己掐时间，所以选 60 也能得到干净的 60 帧。
// ---------------------------------------------------------------------------
int fpsMode = 0;

// ---------------------------------------------------------------------------
// 当前限速（帧/秒）；0 表示不额外限速
// ---------------------------------------------------------------------------
float fpsTargetFps()
{
	if (fpsMode == 1) return 60.0f;
	if (fpsMode == 2) return 120.0f;
	if (fpsMode == 3) return 144.0f;
	return 0.0f;						// 0（跟随显示器）与 4（不限）都不额外限速
}

// ---------------------------------------------------------------------------
// 把 fpsMode 应用到窗口：只有「跟随显示器」才开垂直同步
// ---------------------------------------------------------------------------
void applyFpsMode()
{
	vsyncOn = (fpsMode == 0);
	applyVsync(vsyncOn);
}

// ---------------------------------------------------------------------------
// 伪随机：固定种子，保证 --auto 截图每次一样，方便对比改动
// 参数：无
// 返回值：float，[0,1) 之间的均匀随机数
// ---------------------------------------------------------------------------
float rand01()
{
	static unsigned int seed = 2024150114u;
	seed = seed * 1664525u + 1013904223u;
	return (float)((seed >> 8) & 0xFFFFFF) / 16777216.0f;
}

// ---------------------------------------------------------------------------
// 区间随机
// 参数：a, b —— float，区间下限与上限
// 返回值：float，[a,b) 之间的随机数
// ---------------------------------------------------------------------------
float randRange(float a, float b)
{
	return a + (b - a) * rand01();
}
