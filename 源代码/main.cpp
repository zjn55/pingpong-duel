// ===========================================================================
// main.cpp —— 入口：建窗口 → 注册回调 → 主循环 → 清理
//
// 具体职责已拆到 app/ 下各模块：
//   app/LaunchOptions.cpp → 命令行参数解析（含自检/出图开关）
//   app/AppRender.cpp     → init() / display()：着色器、场景、各渲染通道与 HUD
//   app/Input.cpp         → 键盘 / 鼠标 / 滚轮等输入回调
//   app/SelfCheck.cpp     → 自检 / 出图预设（启动摆画面、运行中日志与自动退出）
//   app/GameFlow.cpp      → 菜单 / 球馆 / 对局 / 联机大厅之间的流程切换
//   app/AutoTest.cpp      → 自动对局（自动发球/接球/走位）自检脚本
//
// main() 只做四件事：解析参数 → 创建 GLFW 窗口与 GL 上下文 → init/flowInit → 主循环 → cleanData
// ===========================================================================
#ifdef _WIN32
#include <windows.h>
#include <timeapi.h>			// timeBeginPeriod：让帧率限制器的 Sleep 精确到 1ms
#endif
#include "Angel.h"
#include <glm/glm.hpp>
#include <glm/gtc/matrix_transform.hpp>
#include <iostream>
#include <string>
#include <vector>
#include <algorithm>
#include <cstdio>
#include <cmath>

#include "core/Globals.h"
#include "core/Renderer.h"
#include "world/Hall.h"
#include "world/Scene.h"
#include "game/Ball.h"
#include "game/BallAudio.h"
#include "game/Match.h"
#include "game/Appearance.h"
#include "game/HallWalk.h"
#include "ui/Menu.h"
#include "ui/Tutorial.h"
#include "net/NetGame.h"
#include "net/ServerHost.h"
#include "net/LanLobby.h"

#include "app/GameFlow.h"
#include "app/AutoTest.h"
#include "app/AppRender.h"
#include "app/Input.h"
#include "app/Help.h"
#include "app/LaunchOptions.h"
#include "app/SelfCheck.h"

// ---------------------------------------------------------------------------
// 主函数
// ---------------------------------------------------------------------------
int main(int argc, char** argv)
{
#ifdef _WIN32
	SetConsoleOutputCP(65001);
	SetConsoleCP(65001);
	switchToExeDirectory();
#endif
	LaunchOptions opts = parseLaunchOptions(argc, argv);

	glfwInit();
	glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR, 3);
	glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR, 3);
	glfwWindowHint(GLFW_OPENGL_PROFILE, GLFW_OPENGL_CORE_PROFILE);
	int msaa = 4;
	glfwWindowHint(GLFW_SAMPLES, msaa);
#ifdef __APPLE__
	glfwWindowHint(GLFW_OPENGL_FORWARD_COMPAT, GL_TRUE);
#endif

	GLFWwindow* window = glfwCreateWindow(WIDTH, HEIGHT, WINDOW_TITLE, NULL, NULL);
	if (window == NULL) {
		std::cout << "[自检] 创建 GLFW 窗口失败" << std::endl;
		glfwTerminate();
		return -1;
	}
	glfwMakeContextCurrent(window);
	gWindow = window;
#ifdef _WIN32
	// 把系统定时器精度调到 1ms：设置里选了 60 / 120 / 144 帧上限时，帧率限制器靠 Sleep 掐时间，
	// Windows 默认 15.6ms 一格的 Sleep 会把 144 帧（6.9ms/帧）睡成一格 15.6ms，帧间隔忽长忽短
	timeBeginPeriod(1);
#endif

	// ---- 垂直同步（帧率节拍）----
	// 原来没开垂直同步，实测 300~400 帧/秒还在往上冲：画面会被撕裂成几条，
	// 帧间隔也在 1.4 ms ~ 7.6 ms 之间乱跳（p50 1.4 / p95 5.1），看着就是"发卡"。
	// 默认开自适应垂直同步（掉帧时才撕裂，平时锁在刷新率），F2 可以随时关掉。
	applyFpsMode();
	// 自检模式要的是"尽快跑完 N 帧"，限速会把 3000 帧拖成 50 秒，所以自检一律放开
	if (autoMode) {
		vsyncOn = false;
		applyVsync(false);
	}
	std::cout << (vsyncOn ? "[自检] 帧率：跟随显示器（垂直同步）" : "[自检] 帧率：已关闭垂直同步") << std::endl;
	glfwSetKeyCallback(window, key_callback);
	glfwSetWindowFocusCallback(window, focus_callback);		// 失焦清按键，防止 Shift 卡住把人锁死
	glfwSetMouseButtonCallback(window, mouse_button_callback);
	glfwSetCursorPosCallback(window, cursor_pos_callback);
	glfwSetScrollCallback(window, scroll_callback);
	glfwSetFramebufferSizeCallback(window, framebuffer_size_callback);

	if (!gladLoadGLLoader((GLADloadproc)glfwGetProcAddress)) {
		std::cout << "[自检] GLAD 初始化失败" << std::endl;
		return -1;
	}

	printEnvironmentInfo();

	// 自由浏览相机初始参数
	camera->radius = 7.0f;
	camera->rotateAngle = 22.0f;
	camera->upAngle = 17.0f;
	camera->near = 0.05f;
	camera->far = 100.0f;

	glEnable(GL_DEPTH_TEST);
	glEnable(GL_MULTISAMPLE);

	init();
	flowInit();				// 流程层初始化（注册教程结束回调等）

	GLenum err = glGetError();
	if (err != GL_NO_ERROR) {
		std::cout << "[自检] 初始化后存在 OpenGL 错误：" << err << std::endl;
	}
	else {
		std::cout << "[自检] 场景与着色器初始化完成，无 OpenGL 错误" << std::endl;
	}

	printHelp();

	selfCheckStartup(opts);

	while (!glfwWindowShouldClose(window))
	{
		// 说明：状态切换时清空「按住型」按键表已并入 gameSetState（core/Globals.cpp），
		// 所有状态切换都走它，主循环不再自己对比 prevState。

		// ---- 比赛里藏起系统箭头（只留自绘准星）；单机对局要露出箭头去点右上角「暂停」按钮 ----
		{
			bool hide = (gameState == GS_PLAYING)
				&& netInMatch() && netAmPlaying()
				&& match.coinPhase == 0 && match.pickPhase == 0;
			static bool cursorHidden = false;
			if (hide != cursorHidden) {
				cursorHidden = hide;
				glfwSetInputMode(window, GLFW_CURSOR, hide ? GLFW_CURSOR_HIDDEN : GLFW_CURSOR_NORMAL);
			}
		}

		double dbgT0 = glfwGetTime();
		double now = glfwGetTime();
		float dt = (float)(now - lastFrameTime);
		lastFrameTime = now;
		if (dt > 0.05f) dt = 0.05f;
		if (autoMode) dt = 1.0f / 60.0f;

		selfCheckBeforePoll(opts);

		// ---- 联机：菜单里也要轮询（握手、收开局通知都靠它）----
		netPoll(dt);
		serverHostPump();				// 远程房主：进了等待页/球馆后也继续推进后台中继与隧道

		// ---- 流程层推进（app/GameFlow）：消费菜单意图 → 远程房间建好自动进馆 → 喂大厅本机在场数据
		//      并推进大厅 → 消费大厅事件（开局 / 对手外观 / 回大厅）→ 联机对手离开或断线回退 →
		//      每帧同步「菜单面板开着」给 HallWalk 当移动锁 ----
		flowUpdate(dt);

		autotestLobbyScript();

		// ---- 菜单：更新悬浮位置、提示条倒计时（馆内弹出的对战设置面板也要更新）----
		if (gameState == GS_MENU || (gameState == GS_HALL && menuPageOpen())) {
			double mx = 0.0, my = 0.0;
			glfwGetCursorPos(window, &mx, &my);
			cursorToFramebuffer(window, mx, my);
			menuUpdate(dt, mx, my);
		}

		// ---- 球馆内的第三人称走动 + 悬停选台 + 联机大厅队友角色 ----
		if (gameState == GS_HALL) {
			hallWalkUpdate(dt);
			// 联机大厅：把所有在线玩家角色都画出来（最多 5 个其他人）
			if (lanLobbyActive()) {
				glm::vec3 pPos[5], pBody[5];
				float pYaw[5];
				int pAvatar[5];
				int n = 0;
				for (int i = 0; i < 5; i++) {
					uint32_t pid = 0;
					bool busy = false, ai = false;
					int btable = -1;
					if (!lanLobbyPeerAt(i, pid, pPos[n], pYaw[n], pBody[n], busy, btable, ai)) break;
					pAvatar[n] = lanLobbyPeerAvatar(pid);
					n++;
				}
				hallWalkPeersSync(n, pPos, pYaw, pBody, pAvatar, dt);
			}
			else {
				hallWalkPeersSync(0, NULL, NULL, NULL, NULL, dt);
			}
		}
		else {
			// 不在球馆里（比赛 / 菜单）：其他玩家角色藏起来
			hallWalkPeersSync(0, NULL, NULL, NULL, NULL, dt);
		}

		// ---- 菜单状态下不推进玩法，只让相机慢慢绕场，画面不至于死板 ----
			// （matchUpdate 内部也会检查状态，这里显式跳过更清楚）


		autotestAutoGameUpdate(dt, opts.testMove);


		selfCheckLateFrame(opts);

		if (netInMatch()) {
			netStep(dt);			// 联机：主机推进物理并发快照 / 客机发按键收快照
		}
		else if (posePreview < 0 && !walkPreview && !pauseActive()) {
			matchUpdate(dt);		// 单机暂停时整局冻结：球、AI、倒计时、挥拍全都不推进
		}

		// 新手教程：只判断「这一步做到了没有」，不参与玩法（暂停时同样冻结）
		if (!pauseActive()) tutorialUpdate(dt);
		ballAudioPump();		// 取出本帧球模块产生的音效事件（击球/落台）统一播放

		
		selfCheckPostUpdate(opts);

		// ---- 球馆每帧更新：灯晕 billboard + 悬停光圈呼吸 ----
		{
			float hyaw = 0.0f;
			if (gameState == GS_MENU || gameState == GS_IDLE) hyaw = camera->rotateAngle;
			else if (gameState == GS_HALL) hyaw = hallWalkCamYawDeg();
			hallUpdate(dt, glm::vec3(0.0f), hyaw);
		}

		display();
		glfwSwapBuffers(window);
		glfwPollEvents();

		// ---- 帧率限制器（设置里选了 60/120/144 时才生效）----
		// 先睡掉大部分空余时间（粗睡，不占 CPU），最后几百微秒自旋补齐，
		// 这样既不会忙等烧 CPU，也不会因为 Sleep 精度不够而抖。
		{
			float targetFps = autoMode ? 0.0f : fpsTargetFps();
			if (targetFps > 0.0f) {
				double budget = 1.0 / (double)targetFps;
				double used = glfwGetTime() - dbgT0;
				double left = budget - used;
				if (left > 0.0) {
					if (left > 0.0015) {				// 还剩 1.5 ms 以上：先粗睡
						Sleep((DWORD)((left - 0.0012) * 1000.0));
					}
					while (glfwGetTime() - dbgT0 < budget) { /* 自旋补齐 */ }
				}
			}
		}

		selfCheckAfterRender(opts, window, dbgT0);
	}

	// 联机：退出前先跟对面打个招呼，它会立刻显示「对方已离开」并回主菜单，
	// 不用干等 4 秒的心跳超时（心跳只是进程被强杀时的兜底）
	lanLobbyLeave();					// 联机大厅：广播一句「我走了」并关掉大厅 socket
	netShutdown();
	serverHostShutdown();			// 关掉游戏内启动的中继 / cpolar 子进程

	cleanData();
	glfwTerminate();
	return 0;
}