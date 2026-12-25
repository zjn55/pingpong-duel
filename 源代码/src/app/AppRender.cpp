// ===========================================================================
// app/AppRender.cpp —— 渲染与运行环境
//   对外见 AppRender.h：init() / display() / printEnvironmentInfo() /
//                       switchToExeDirectory() / cleanData()
// ===========================================================================
#ifdef _WIN32
#include <windows.h>
#include <timeapi.h>			// timeBeginPeriod：让帧率限制器的 Sleep 精确到 1ms
#endif
#include "Angel.h"
#include <glm/glm.hpp>
#include <glm/gtc/matrix_transform.hpp>
#include <iostream>
#include <fstream>
#include <string>
#include <vector>
#include <algorithm>
#include <cstring>
#include <cstdio>
#include <cmath>

#include "TriMesh.h"
#include "Camera.h"
#include "stb_image.h"

#include "core/Globals.h"
#include "app/GameFlow.h"
#include "app/AutoTest.h"
#include "core/Renderer.h"
#include "core/SceneGraph.h"
#include "world/Person.h"
#include "world/Scene.h"
#include "world/Hall.h"
#include "world/Scoreboard.h"
#include "game/Ball.h"
#include "game/Match.h"
#include "game/Appearance.h"
#include "game/HallWalk.h"
#include "ui/Hud.h"
#include "ui/HallHud.h"
#include "ui/Menu.h"
#include "ui/Tutorial.h"
#include "audio/Audio.h"
#include "net/NetGame.h"
#include "net/ServerHost.h"
#include "net/LanLobby.h"
#include "app/AppRender.h"
#include "app/Input.h"

// ---------------------------------------------------------------------------
// 初始化：着色器 + uniform + 场景
// ---------------------------------------------------------------------------
// 出图用：--rounds 记下来的大比分，等场景建好（牌子存在了）再写上去
static bool debugRoundsPending = false;

// 出图用：--rally N 把相持回合数按在 N，方便截「5 回合」「10 回合冒火」的图
static int debugRally = -1;

static bool helpPreview = false;		// --help：主菜单展开「?」操作说明，出图用

// 出图用：球馆升级版的新自检参数
static bool hallPreview = false;		// --hall：直接进馆内走动模式
static bool hallCamSet = false;			// --hallcam x,z,yaw,pitch：摆好角色和机位
static float hallCamArg[4] = { 0.0f, 9.4f, 0.0f, 14.0f };
static int hallHoverArg = -1;			// --hallhover N：强制高亮第 N 张球台
static int hallPlayTable = -1;			// --hallplay N：直接在第 N 张球台开局
static int hallPanelArg = -1;			// --hallpanel N：在第 N 张球台弹出对战设置面板

// 鼠标点击判定（GS_HALL 用）：按下位置和累计移动量，区分「点击选台」和「拖动转视角」
static double pressX = 0.0, pressY = 0.0, pressMoved = 0.0;

void init()
{
	std::string vshader, fshader;
#ifdef __APPLE__
	vshader = "shaders/vshader_mac.glsl";
	fshader = "shaders/fshader_mac.glsl";
#else
	vshader = "shaders/vshader_win.glsl";
	fshader = "shaders/fshader_win.glsl";
#endif

	program = Angel::InitShader(vshader.c_str(), fshader.c_str());
	glUseProgram(program);

	uni.model = glGetUniformLocation(program, "model");
	uni.view = glGetUniformLocation(program, "view");
	uni.projection = glGetUniformLocation(program, "projection");
	uni.normalMatrix = glGetUniformLocation(program, "normalMatrix");
	uni.eyePosition = glGetUniformLocation(program, "eye_position");
	uni.lightPos = glGetUniformLocation(program, "lightPos");
	uni.lightColor = glGetUniformLocation(program, "lightColor");
	uni.ambientColor = glGetUniformLocation(program, "ambientColor");
	uni.lightConstant = glGetUniformLocation(program, "lightConstant");
	uni.lightLinear = glGetUniformLocation(program, "lightLinear");
	uni.lightQuadratic = glGetUniformLocation(program, "lightQuadratic");
	uni.baseColor = glGetUniformLocation(program, "baseColor");
	uni.specularStrength = glGetUniformLocation(program, "specularStrength");
	uni.shininess = glGetUniformLocation(program, "shininess");
	uni.useTexture = glGetUniformLocation(program, "useTexture");
	uni.useTexAlpha = glGetUniformLocation(program, "useTexAlpha");
	uni.unlit = glGetUniformLocation(program, "unlit");
	uni.texture0 = glGetUniformLocation(program, "texture0");
	uni.alpha = glGetUniformLocation(program, "alpha");

	// ---- 球馆升级版着色器新增的 uniform ----
	uni.lightSpaceMatrix = glGetUniformLocation(program, "lightSpaceMatrix");
	uni.shadowMap = glGetUniformLocation(program, "shadowMap");
	uni.shadowOn = glGetUniformLocation(program, "shadowOn");
	uni.shadowTexel = glGetUniformLocation(program, "shadowTexel");
	uni.ptCount = glGetUniformLocation(program, "ptCount");
	uni.reflective = glGetUniformLocation(program, "reflective");
	uni.reflectionTex = glGetUniformLocation(program, "reflectionTex");
	uni.screenSize = glGetUniformLocation(program, "screenSize");
	uni.fogColor = glGetUniformLocation(program, "fogColor");
	uni.fogDensity = glGetUniformLocation(program, "fogDensity");

	// 主光源 / 环境光（具体数值会在 buildScene → buildHall 里按球馆口径重设）
	glUniform1f(uni.lightConstant, 1.0f);
	glUniform1f(uni.lightLinear, 0.035f);
	glUniform1f(uni.lightQuadratic, 0.012f);
	glUniform1i(uni.useTexAlpha, 0);		// 默认不用纹理 alpha（只有画不透明彩色字时才开）

	// 外观（头像 / 球色 / 拖尾色）必须在建场景之前初始化：
	// Scene 建球和拖影时就要读 lookLocal 的颜色，Person 建完还要靠 lookApplyFaces() 贴脸
	lookInit();

	// 起始站位要先于建场景设好（小人节点按这个位置建）；场景层不再直接调 game/Match
	matchInitPositions();

	buildScene();

	// 主菜单背景 = 球馆内部（比赛场地先藏起来，只留整座球馆和 8 张静态球台），
	// 相机在馆内自由浏览：半径 7 米、偏右前方俯视（和原来的自由视角一致）
	sceneSetArenaVisible(0);
	camera->radius = 7.0f;
	camera->rotateAngle = 22.0f;
	camera->upAngle = 17.0f;
	viewTarget = glm::vec3(0.0f, 1.15f, 0.0f);

	// 音效：读 assets/sounds/*.wav，起 waveOut 混音线程（没声卡就静音跑）
	audioInit("assets/sounds");
	audioSetMaster(volumeMaster);

	glClearColor(0.10f, 0.11f, 0.13f, 1.0f);
}

// ---------------------------------------------------------------------------
// 自由浏览时把相机夹在房间内部，绝不允许跑到墙外（否则会穿过墙看到外面）
// 参数：eye —— glm::vec3&，相机世界坐标，原地修改
// 说明：房间是 ±ROOM_HALF 的方盒、层高 ROOM_HEIGHT；留 0.35 米余量，
//       保证近裁剪面也碰不到墙面和天花板
// ---------------------------------------------------------------------------
static void clampCameraInRoom(glm::vec3& eye)
{
	const float margin = 0.35f;
	const float lim = ROOM_HALF - margin;

	if (eye.x > lim) eye.x = lim;
	if (eye.x < -lim) eye.x = -lim;
	if (eye.z > lim) eye.z = lim;
	if (eye.z < -lim) eye.z = -lim;

	float top = ROOM_HEIGHT - margin;
	if (eye.y > top) eye.y = top;
	if (eye.y < margin) eye.y = margin;		// 也不许钻到地板下面去
}

// ---------------------------------------------------------------------------
// 每一帧的三趟绘制共用的一份 uniform（主画面 / 倒影通道各设一次）
//   viewM / projM —— 本趟的观察矩阵、投影矩阵（倒影通道传镜像后的观察矩阵）
//   eyePos        —— 本趟的相机位置（倒影通道传 y 取反的相机位置）
//   useReflTex    —— true = 把倒影贴图绑到 2 号贴图单元（主画面）；
//                    false = 正在画倒影本身，2 号单元改绑阴影贴图占位，避免「自己采自己」
//   shadowEnabled —— bool，本趟要不要采样阴影贴图：主画面 true；倒影通道传 false
//                    （倒影本来就带水波扰动、叠在亮面地胶上只占 40% 左右，影子在里面根本看不出来，
//                      但 3×3 PCF 的 9 次采样是片元着色器里最贵的一块，倒影通道直接跳过省很多）
// ---------------------------------------------------------------------------
static void setFrameUniforms(const glm::mat4& viewM, const glm::mat4& projM,
	const glm::vec3& eyePos, bool useReflTex, bool shadowEnabled = true)
{
	glUniformMatrix4fv(uni.view, 1, GL_FALSE, &viewM[0][0]);
	glUniformMatrix4fv(uni.projection, 1, GL_FALSE, &projM[0][0]);
	glUniform3fv(uni.eyePosition, 1, &eyePos[0]);

	// 光照
	glUniform3fv(uni.lightPos, 1, &lightPos[0]);
	glUniform3fv(uni.lightColor, 1, &lightColor[0]);
	glUniform3fv(uni.ambientColor, 1, &ambientColor[0]);
	glUniform1f(uni.lightConstant, 1.0f);
	glUniform1f(uni.lightLinear, 0.035f);
	glUniform1f(uni.lightQuadratic, 0.012f);

	// 阴影贴图（shadowOn=0 时片元着色器直接跳过 3×3 PCF）
	glUniformMatrix4fv(uni.lightSpaceMatrix, 1, GL_FALSE, &lightSpaceMatrix[0][0]);
	glUniform1i(uni.shadowOn, shadowEnabled ? 1 : 0);
	glUniform1f(uni.shadowTexel, 1.0f / (float)SHADOW_SIZE);

	// 多光源（吊灯）：逐个灯传位置和颜色（数组元素位置只查一次，缓存起来）
	static GLint ptPosLoc[16] = { 0 };
	static GLint ptColorLoc[16] = { 0 };
	static bool ptLocReady = false;
	if (!ptLocReady) {
		ptLocReady = true;
		for (int i = 0; i < 16; i++) {
			char nm[32];
			sprintf_s(nm, "ptPos[%d]", i);
			ptPosLoc[i] = glGetUniformLocation(program, nm);
			sprintf_s(nm, "ptColor[%d]", i);
			ptColorLoc[i] = glGetUniformLocation(program, nm);
		}
	}
	// 多光源（吊灯）：只传离相机最近的 2 盏。
	// 片元着色器里点光源循环是每像素最大开销（实测 1080p 每多一盏约 +1.35 ms）：
	// 12 盏全算 1080p 只有 ~37 帧；削到最近的 4 盏能上 60 帧；再削到最近的 2 盏，
	// 1080p 无垂直同步实测约 11ms（~90 帧），弱一点的核显也能稳住 60。
	// 离得远的灯有 1/d² 衰减 + 14 米窗口收尾，剩下的亮度差由环境光兜底，对比截图几乎看不出。
	int n = (int)gPointLights.size();
	if (n > 16) n = 16;
	{
		const int MAX_ACTIVE = 2;
		struct PickLight { float d2; glm::vec3 pos; glm::vec3 col; };
		PickLight best[MAX_ACTIVE];
		int cnt = 0;
		for (int i = 0; i < n; i++) {
			glm::vec3 lp = gPointLights[i].pos + hallOrigin();	// 灯具世界坐标（球馆会整体平移）
			glm::vec3 dv = lp - eyePos;
			PickLight cur;
			cur.d2 = glm::dot(dv, dv);
			cur.pos = lp;
			cur.col = gPointLights[i].color;
			if (cnt < MAX_ACTIVE) {
				int j = cnt++;
				while (j > 0 && best[j - 1].d2 > cur.d2) { best[j] = best[j - 1]; j--; }
				best[j] = cur;
			}
			else if (cur.d2 < best[MAX_ACTIVE - 1].d2) {
				int j = MAX_ACTIVE - 1;
				while (j > 0 && best[j - 1].d2 > cur.d2) { best[j] = best[j - 1]; j--; }
				best[j] = cur;
			}
		}
		glUniform1i(uni.ptCount, cnt);
		for (int i = 0; i < cnt; i++) {
			glUniform3fv(ptPosLoc[i], 1, &best[i].pos[0]);
			glUniform3fv(ptColorLoc[i], 1, &best[i].col[0]);
		}
	}

	// 距离雾
	glUniform3fv(uni.fogColor, 1, &gFogColor[0]);
	glUniform1f(uni.fogDensity, gFogDensity);
	glUniform2f(uni.screenSize, (float)WIDTH, (float)HEIGHT);

	// 贴图单元：0 = 物体贴图（drawMesh 里绑），1 = 阴影贴图，2 = 倒影贴图
	glActiveTexture(GL_TEXTURE1);
	glBindTexture(GL_TEXTURE_2D, shadowTex);
	glActiveTexture(GL_TEXTURE2);
	glBindTexture(GL_TEXTURE_2D, useReflTex ? reflTex : shadowTex);
	glActiveTexture(GL_TEXTURE0);
	glUniform1i(uni.shadowMap, 1);
	glUniform1i(uni.reflectionTex, 2);
	glUniform1i(uni.texture0, 0);
}

// ---------------------------------------------------------------------------
// 取当前鼠标位置并换算成帧缓冲像素坐标（和 cursorToFramebuffer 同一套换算）
// 参数：mx / my —— double&，写回换算后的帧缓冲坐标
// ---------------------------------------------------------------------------
void getMouseFramebuffer(double& mx, double& my)
{
	mx = 0.0;
	my = 0.0;
	if (gWindow == NULL) return;
	double rx = 0.0, ry = 0.0;
	glfwGetCursorPos(gWindow, &rx, &ry);
	int ww = 0, wh = 0;
	glfwGetWindowSize(gWindow, &ww, &wh);
	mx = rx;
	my = ry;
	if (ww > 0 && wh > 0) {
		mx *= (double)WIDTH / (double)ww;
		my *= (double)HEIGHT / (double)wh;
	}
}

// ---------------------------------------------------------------------------
// 每帧绘制
// ---------------------------------------------------------------------------
void display()
{
	camera->aspect = (HEIGHT > 0) ? (float)WIDTH / (float)HEIGHT : 1.0f;

	glm::vec3 eye3, at3;
	if (gameState == GS_PLAYING || gameState == GS_OVER) {
		// 比赛视角：贴在玩家后脑勺后面（身临其境），由 Match 模块算好
		updatePlayCamera();
		eye3 = glm::vec3(camera->eye.x, camera->eye.y, camera->eye.z);
		at3 = glm::vec3(camera->at.x, camera->at.y, camera->at.z);
	}
	else if (gameState == GS_HALL) {
		// 馆内第三人称：相机跟在馆内角色后上方
		hallWalkCamera(eye3, at3);
	}
	else {
		camera->updateCamera();
		eye3 = glm::vec3(camera->eye.x, camera->eye.y, camera->eye.z);
		clampCameraInRoom(eye3);
		at3 = viewTarget;
	}

	camera->viewMatrix = glm::lookAt(eye3, at3, glm::vec3(0.0f, 1.0f, 0.0f));
	camera->projMatrix = glm::perspective(glm::radians(camera->fov), camera->aspect,
		camera->near, camera->far);

	glm::mat4 identity(1.0f);

	// ======================= 通道 1：阴影贴图（只看深度）=======================
	// 用正交光空间的深度着色器把所有 castShadow == 1 的物体画进 2048² 深度图；
	// 主画面里每个片元再拿自己的光空间坐标去查这张图 → PCF 软阴影
	if (shadowProgram != 0 && shadowFBO != 0) {
		setCullEnabled(false);				// 光空间按 depth 图范围画，不吃主相机视锥，先关掉剔除
		glBindFramebuffer(GL_FRAMEBUFFER, shadowFBO);
		glViewport(0, 0, SHADOW_SIZE, SHADOW_SIZE);
		glClear(GL_DEPTH_BUFFER_BIT);
		glUseProgram(shadowProgram);
		glUniformMatrix4fv(shadowUniLightSpace, 1, GL_FALSE, &lightSpaceMatrix[0][0]);
		drawShadowCaster(rootNode, identity);
		glBindFramebuffer(GL_FRAMEBUFFER, 0);
	}

	// ======================= 通道 2：地面倒影 —— 已取消 =======================
	// 地板换成红色哑光地毯后不再需要镜面反射：
	// 这一趟镜像场景渲染（FBO + 第二遍整场景绘制）整个去掉，省一笔帧时间；
	// 主画面里 reflective 恒为 0，片元着色器不再采样 reflectionTex。
	bool reflOk = false;

	// ======================= 通道 3：主画面 =======================
	glViewport(0, 0, WIDTH, HEIGHT);
	glClearColor(gFogColor.r, gFogColor.g, gFogColor.b, 1.0f);
	glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);

	glUseProgram(program);
	setFrameUniforms(camera->viewMatrix, camera->projMatrix, eye3, reflOk);

	// 主画面的视锥剔除：相机视锥外的整块网格（背后/侧面的球台、椅子、灯、角色）直接跳过
	setCullFrustum(camera->projMatrix * camera->viewMatrix);
	setCullEnabled(true);

	// 递归绘制整个场景图（球馆 + 比赛场地）
	drawNode(rootNode, identity);

	// 吊灯光晕 + 球台悬停光圈（加色混合叠在主画面上）
	hallDrawOverlay();

	// ---- 球的落地影子：半透明叠在台面 / 地板上，帮玩家判断球的高度和远近 ----
	// 单独画一遍（开混合、不写深度），这样它既不会被台面挡住，也不会挡住后面的东西
	if (ballShadowNode != NULL) {
		// 球影是 arenaRoot 的子节点，但这里为了叠混合单独画它：
		// 必须自己判断比赛场地是否可见，否则在主菜单 / 球馆里会残留一个贴在旧球位的黑圆盘
		bool arenaOn = (arenaRoot != NULL && arenaRoot->visible != 0);
		updateBallShadow(ball.pos, arenaOn && !ball.held);
		if (arenaOn) {
			glEnable(GL_BLEND);
			glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
			glDepthMask(GL_FALSE);
			drawNode(ballShadowNode, glm::mat4(1.0f));
			glDepthMask(GL_TRUE);
			glDisable(GL_BLEND);
		}
	}

	// ---- 球的运动拖影：把「一帧一跳」的点连成一条淡出的线 ----
	// 球速快的时候单帧位移有十几厘米，只画一个球在屏幕上就是几个分离的点；
	// 沿最近半秒的轨迹按 4.5 厘米间距补一圈半透明小球，轨迹看起来才连续。
	{
		bool trailOn = ball.active && !ball.held &&
			(gameState == GS_PLAYING || gameState == GS_OVER);
		int trailNodes = 8;						// 正常基准力度（1.00）：适中拖尾，不挡视野
		if (trailOn && (ball.lastHitter == 0 || ball.lastHitter == 1)) {
			const PlayerState& hs = (ball.lastHitter == 1) ? aiState : playerState;
			// 连续力度渐近 0.90~1.10 → 拖尾 6~14 颗：力度越大拖尾越长，球越好越显眼
			float p = hs.lastShotPower;
			if (p < 0.90f) p = 0.90f;
			if (p > 1.10f) p = 1.10f;
			trailNodes = 6 + (int)((p - 0.90f) / 0.20f * 8.0f + 0.5f);
		}
		updateBallTrail(ball.pos, trailOn, trailNodes);
		if (trailOn) {
			glEnable(GL_BLEND);
			glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
			glDepthMask(GL_FALSE);
			for (int i = 0; i < BALL_TRAIL_COUNT; ++i)
				if (ballTrailNodes[i] != NULL)
					drawNode(ballTrailNodes[i], glm::mat4(1.0f));
			glDepthMask(GL_TRUE);
			glDisable(GL_BLEND);
		}
	}

	// ---- 击球范围盒：双方各三个动作段（低球青蓝 / 正常绿 / 高球橙红）的细线框，不填充，F1 开关 ----
	if (showReach && (gameState == GS_PLAYING || gameState == GS_OVER)) {
		if (reachBoxNode != NULL || reachBoxNode2 != NULL) {
			glEnable(GL_BLEND);
			glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
			glDepthMask(GL_FALSE);				// 不写深度，避免挡住后面的东西
			if (reachBoxNode != NULL)  drawNode(reachBoxNode, glm::mat4(1.0f));
			if (reachBoxNode2 != NULL) drawNode(reachBoxNode2, glm::mat4(1.0f));
			glDepthMask(GL_TRUE);
			glDisable(GL_BLEND);
		}
	}

	// ---- 新手教程：停球时球外面那圈向里收缩的红色光圈（世界空间，带透明混合）----
	tutorialDraw3D();

	// 击球甜区不再在场景里画光圈，避免挡视野；只保留击球后的文字/拖尾反馈。

	// ---- 屏幕提示层 ----
	drawHud();

	// ---- 新手教程：叠在比赛 HUD 上面（只在教程进行时画）----
	tutorialDraw();

	// ---- 球馆模式（GS_HALL）：馆名 / 操作提示 / 悬停提示 ----
	if (gameState == GS_HALL) {
		if (!menuPageOpen()) drawHallHud();
	}

	// ---- 联机大厅里和 AI 练球时：屏幕上提醒一句「Esc 回大厅」----
	if (lanLobbyActive() && !netInMatch() && (gameState == GS_PLAYING || gameState == GS_OVER)) {
		float VW = 640.0f * (float)WIDTH / ((HEIGHT > 0) ? (float)HEIGHT : 1.0f);
		if (VW < 640.0f) VW = 640.0f;
		hudBegin2DVirtual(VW, 640.0f);
		hudSetAdditive(true);
		drawHudCenter("m_lan_ai_hint", VW * 0.5f, 78.0f, 24.0f);
		hudEnd2D();
	}

	// ---- 主菜单（进入球馆 / 设置 / 外观）：盖在球馆实景之上 ----
	if (gameState == GS_MENU) {
		menuDraw();
		// 第一次玩的开场小对话：压在主菜单最上面
		tutorialIntroDraw();
	}
	// ---- 球馆里点球台弹出的「对战设置」面板 ----
	else if (gameState == GS_HALL && menuPageOpen()) {
		menuDraw();
	}

	// ---- 单机对局暂停：右上角「暂停」按钮 / 暂停浮层（盖在所有画面最上面）----
	if (gameState == GS_PLAYING && !netInMatch() && !tutorialActive()) {
		double pmx = 0.0, pmy = 0.0;
		getMouseFramebuffer(pmx, pmy);
		if (pauseActive()) pauseDrawOverlay(pmx, pmy);
		else pauseDrawButton(pmx, pmy);
	}
}

// ---------------------------------------------------------------------------
// 释放
// ---------------------------------------------------------------------------
void cleanData()
{
#ifdef _WIN32
	timeEndPeriod(1);					// 还原系统定时器精度（和启动时的 timeBeginPeriod(1) 配对）
#endif
	audioShutdown();					// 先停混音线程，再拆显卡资源

	for (size_t i = 0; i < allNodes.size(); i++) {
		if (allNodes[i]->gpu != NULL) {
			glDeleteVertexArrays(1, &allNodes[i]->gpu->vao);
			glDeleteBuffers(1, &allNodes[i]->gpu->vbo);
			if (allNodes[i]->gpu->texture != 0) {
				glDeleteTextures(1, &allNodes[i]->gpu->texture);
			}
			delete allNodes[i]->gpu;
		}
		delete allNodes[i];
	}
	allNodes.clear();

	for (size_t i = 0; i < allMeshes.size(); i++) {
		delete allMeshes[i];
	}
	allMeshes.clear();
	rootNode = NULL;
}
// ---------------------------------------------------------------------------
// 环境自检
// ---------------------------------------------------------------------------
void printEnvironmentInfo()
{
	const GLubyte* renderer = glGetString(GL_RENDERER);
	const GLubyte* version = glGetString(GL_VERSION);
	const GLubyte* glsl = glGetString(GL_SHADING_LANGUAGE_VERSION);

	std::cout << "[自检] OpenGL 渲染器：" << (renderer ? (const char*)renderer : "未知") << std::endl;
	std::cout << "[自检] OpenGL 版本：" << (version ? (const char*)version : "未知") << std::endl;
	std::cout << "[自检] GLSL 版本：" << (glsl ? (const char*)glsl : "未知") << std::endl;

	const char* files[] = {
		"shaders/vshader_win.glsl",
		"shaders/fshader_win.glsl",
		"assets/floor.png"
	};
	int missing = 0;
	for (int i = 0; i < (int)(sizeof(files) / sizeof(files[0])); i++) {
		std::ifstream f(files[i], std::ios::binary);
		if (!f.good()) {
			std::cout << "[自检] 缺少资源文件：" << files[i] << std::endl;
			missing++;
		}
	}
	std::cout << "[自检] 资源文件检查：" << (missing == 0 ? "全部存在" : "有文件缺失") << std::endl;

#ifdef _WIN32
	std::cout << "[自检] 控制台输出代码页：" << GetConsoleOutputCP() << "（65001 = UTF-8）" << std::endl;
#endif
}
// ---------------------------------------------------------------------------
// 把工作目录切到 exe 所在目录，保证相对路径资源都能找到
// ---------------------------------------------------------------------------
void switchToExeDirectory()
{
#ifdef _WIN32
	char buffer[2048];
	unsigned int n = GetModuleFileNameA(NULL, buffer, (unsigned int)sizeof(buffer));
	if (n == 0) {
		return;
	}
	std::string path(buffer, n);
	size_t pos = path.find_last_of("\\/");
	if (pos != std::string::npos) {
		SetCurrentDirectoryA(path.substr(0, pos).c_str());
	}
#endif
}
