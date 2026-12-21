// ===========================================================================
// main.cpp —— 入口：窗口 / 回调 / 主循环
//
// 这个文件只负责「把各模块串起来」：
//   init()     → 编译着色器、注册 uniform、buildScene()
//   display()  → 设相机、递归绘制场景图、投影阴影、叠 HUD
//   回调       → 把键盘鼠标事件翻译成玩法调用
//
// 各模块分工见 代码结构说明.md
// ===========================================================================
#ifdef _WIN32
#include <windows.h>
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
#include "ui/Menu.h"
#include "ui/Tutorial.h"
#include "audio/Audio.h"
#include "net/NetGame.h"

// ---------------------------------------------------------------------------
// 初始化：着色器 + uniform + 场景
// ---------------------------------------------------------------------------
// 出图用：--rounds 记下来的大比分，等场景建好（牌子存在了）再写上去
static bool debugRoundsPending = false;

// 出图用：--rally N 把相持回合数按在 N，方便截「5 回合」「10 回合冒火」的图
static int debugRally = -1;

// 出图用：--netwait 停在联机页并直接开一个房间，检查「取消房间」按钮
static bool netWaitPreview = false;
static bool netCancelPreview = false;	// --netcancel：再模拟点一下「取消房间」，看是否回到未连接
static bool scanPreview = false;		// --scan：直接进「扫描房间」结果页出图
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
//                      但 5×5 PCF 的 25 次采样是片元着色器里最贵的一块，倒影通道直接跳过省很多）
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

	// 阴影贴图（shadowOn=0 时片元着色器直接跳过 5×5 PCF）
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
	int n = (int)gPointLights.size();
	if (n > 16) n = 16;
	glUniform1i(uni.ptCount, n);
	for (int i = 0; i < n; i++) {
		// 球馆开局时会整座平移，灯具的世界坐标要跟着加 hallOrigin()
		glm::vec3 lp = gPointLights[i].pos + hallOrigin();
		glUniform3fv(ptPosLoc[i], 1, &lp[0]);
		glUniform3fv(ptColorLoc[i], 1, &gPointLights[i].color[0]);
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
// 球馆模式（GS_HALL）的 2D 提示层：馆名 / 操作提示 / 悬停提示
// ---------------------------------------------------------------------------
static void drawHallHud()
{
	static const float VH = 640.0f;
	float VW = 640.0f * (float)WIDTH / ((HEIGHT > 0) ? (float)HEIGHT : 1.0f);
	if (VW < 640.0f) VW = 640.0f;

	hudBegin2DVirtual(VW, VH);
	hudSetAdditive(true);
	drawHudCenter("m_hall_title", VW * 0.5f, 22.0f, 30.0f);
	drawHudCenter("m_hall_hint", VW * 0.5f, VH - 46.0f, 22.0f);
	if (hallWalkHover() >= 0) {
		drawHudCenter("m_hall_pick", VW * 0.5f, 82.0f, 32.0f);
	}
	hudEnd2D();
}

// ---------------------------------------------------------------------------
// 鼠标瞄准 → 对面半场的落点区（定义在下面鼠标回调那一节，display() 里每帧先调它）
// ---------------------------------------------------------------------------
static void updateMouseAim();

// ---------------------------------------------------------------------------
// 比赛准星（鼠标就是球拍）：画在鼠标位置上的十字 + 四角方框
// 参数：无（读全局 mouseFBX / mouseFBY / aimZone / aimOnTable）
// 说明：准星压在对面台面上时亮起，3 个落点区各用一种颜色（左青 / 中金 / 右橙），
//       旁边再标一个「左 / 中 / 右」；离开台面变暗灰，但点下去仍按左右远近估算落点区。
// ---------------------------------------------------------------------------
static void drawAimReticle()
{
	if (gameState != GS_PLAYING) return;
	if (netInMatch() && netLocalPlaySide() < 0) return;		// 观战不画
	if (match.coinPhase > 0 || match.pickPhase > 0) return;

	float hs = HEIGHT / 640.0f;
	if (hs < 0.85f) hs = 0.85f;
	float x = mouseFBX;
	float y = mouseFBY;

	float r = 0.90f, g = 0.92f, b = 0.96f, a = 0.55f;
	if (aimOnTable) {
		if (aimZone == 0)      { r = 0.35f; g = 0.88f; b = 1.00f; }	// 左：青
		else if (aimZone == 2) { r = 1.00f; g = 0.62f; b = 0.30f; }	// 右：橙
		else                   { r = 1.00f; g = 0.94f; b = 0.62f; }	// 中：金
		a = 1.0f;
	}

	float gap = 6.0f * hs;
	float arm = 10.0f * hs;
	float th  = 2.0f * hs;
	float hb  = 14.0f * hs;			// 外圈方框半边长
	float bl  = 6.0f * hs;			// 四角短线长度

	hudBegin2D();
	hudSetAdditive(true);

	// 十字的四条臂 + 中心点
	hudDrawRect(x - gap - arm, y - th * 0.5f, arm, th, r, g, b, a);
	hudDrawRect(x + gap, y - th * 0.5f, arm, th, r, g, b, a);
	hudDrawRect(x - th * 0.5f, y - gap - arm, th, arm, r, g, b, a);
	hudDrawRect(x - th * 0.5f, y + gap, th, arm, r, g, b, a);
	hudDrawRect(x - 1.5f * hs, y - 1.5f * hs, 3.0f * hs, 3.0f * hs, r, g, b, a);

	// 外圈四个角
	hudDrawRect(x - hb, y - hb, bl, th, r, g, b, a);
	hudDrawRect(x - hb, y - hb, th, bl, r, g, b, a);
	hudDrawRect(x + hb - bl, y - hb, bl, th, r, g, b, a);
	hudDrawRect(x + hb - th, y - hb, th, bl, r, g, b, a);
	hudDrawRect(x - hb, y + hb - th, bl, th, r, g, b, a);
	hudDrawRect(x - hb, y + hb - bl, th, bl, r, g, b, a);
	hudDrawRect(x + hb - bl, y + hb - th, bl, th, r, g, b, a);
	hudDrawRect(x + hb - th, y + hb - bl, th, bl, r, g, b, a);

	// 落点区文字：准星右下方标「左 / 中 / 右」
	if (aimOnTable) {
		const char* lab = (aimZone == 0) ? "m_aim_l" : ((aimZone == 2) ? "m_aim_r" : "m_aim_m");
		drawHudImageColored(lab, x + 18.0f * hs, y + 8.0f * hs, 22.0f * hs, r, g, b);
	}

	hudEnd2D();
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

	// 相机矩阵一更新就重算鼠标准星（鼠标点击在事件循环里读 aimZone）
	updateMouseAim();

	glm::mat4 identity(1.0f);

	// ======================= 通道 1：阴影贴图（只看深度）=======================
	// 用正交光空间的深度着色器把所有 castShadow == 1 的物体画进 2048² 深度图；
	// 主画面里每个片元再拿自己的光空间坐标去查这张图 → PCF 软阴影
	if (shadowProgram != 0 && shadowFBO != 0) {
		glBindFramebuffer(GL_FRAMEBUFFER, shadowFBO);
		glViewport(0, 0, SHADOW_SIZE, SHADOW_SIZE);
		glClear(GL_DEPTH_BUFFER_BIT);
		glUseProgram(shadowProgram);
		glUniformMatrix4fv(shadowUniLightSpace, 1, GL_FALSE, &lightSpaceMatrix[0][0]);
		drawShadowCaster(rootNode, identity);
		glBindFramebuffer(GL_FRAMEBUFFER, 0);
	}

	// ======================= 通道 2：地面倒影（镜像场景）=======================
	// 把整个世界关于 y = 0 平面镜像后画进一张 FBO：
	// 相机在 (x, y, z)，镜像相机就是 (x, -y, z)；观察矩阵左乘一个 y 取反的镜像矩阵。
	// 镜像后三角形绕序翻转，所以这趟临时把正面定义改成 CW，画完改回 CCW。
	//
	// 性能：倒影 FBO 只建「半分辨率」（窗口一半宽高），并且这一趟关掉阴影采样。
	// 倒影在地胶上经过水波扰动 + 5 次模糊采样，只占反射混合的 40% 左右，
	// 半分辨率肉眼几乎看不出差别，但片元数只剩 1/4；原来这一趟是全屏重画 + 25 次阴影采样，
	// 在核显上是最大头（1080p 会掉到 20 多帧）。纹理是线性过滤，采样时自动放大回全屏。
	int reflW2 = (WIDTH + 1) / 2;
	int reflH2 = (HEIGHT + 1) / 2;
	ensureReflectionFBO(reflW2, reflH2);
	bool reflOk = (reflFBO != 0);
	if (reflOk) {
		glBindFramebuffer(GL_FRAMEBUFFER, reflFBO);
		glViewport(0, 0, reflW2, reflH2);
		glClearColor(gFogColor.r, gFogColor.g, gFogColor.b, 1.0f);
		glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);

		glUseProgram(program);
		glm::mat4 mirror(1.0f);
		mirror[1][1] = -1.0f;
		glm::mat4 reflView = camera->viewMatrix * mirror;
		glm::vec3 eyeMirror(eye3.x, -eye3.y, eye3.z);
		setFrameUniforms(reflView, camera->projMatrix, eyeMirror, false, false);

		glFrontFace(GL_CW);
		reflectingPass = true;			// drawNode 会跳过 reflective 物体（地胶本身）
		drawNode(rootNode, identity);
		reflectingPass = false;
		glFrontFace(GL_CCW);
		glBindFramebuffer(GL_FRAMEBUFFER, 0);
	}

	// ======================= 通道 3：主画面 =======================
	glViewport(0, 0, WIDTH, HEIGHT);
	glClearColor(gFogColor.r, gFogColor.g, gFogColor.b, 1.0f);
	glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);

	glUseProgram(program);
	setFrameUniforms(camera->viewMatrix, camera->projMatrix, eye3, reflOk);

	// 递归绘制整个场景图（球馆 + 比赛场地）
	drawNode(rootNode, identity);

	// 吊灯光晕 + 球台悬停光圈（加色混合叠在主画面上）
	hallDrawOverlay();

	// ---- 球的落地影子：半透明叠在台面 / 地板上，帮玩家判断球的高度和远近 ----
	// 单独画一遍（开混合、不写深度），这样它既不会被台面挡住，也不会挡住后面的东西
	if (ballShadowNode != NULL) {
		updateBallShadow(ball.pos, !ball.held);
		glEnable(GL_BLEND);
		glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
		glDepthMask(GL_FALSE);
		drawNode(ballShadowNode, glm::mat4(1.0f));
		glDepthMask(GL_TRUE);
		glDisable(GL_BLEND);
	}

	// ---- 球的运动拖影：把「一帧一跳」的点连成一条淡出的线 ----
	// 球速快的时候单帧位移有十几厘米，只画一个球在屏幕上就是几个分离的点；
	// 沿最近半秒的轨迹按 4.5 厘米间距补一圈半透明小球，轨迹看起来才连续。
	{
		bool trailOn = ball.active && !ball.held &&
			(gameState == GS_PLAYING || gameState == GS_OVER);
		updateBallTrail(ball.pos, trailOn);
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

	// ---- 击球范围盒：两侧各一个，半透明叠加在最后，能看见里面的拍子和球（F1 开关）----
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

	// ---- 屏幕提示层 ----
	drawHud();

	// ---- 联机赛末「再来一局」的商量浮层（谁在等谁）----
	drawRematchOverlay(netRematchState(), netRematchTimer());

	// ---- 新手教程：叠在比赛 HUD 上面（只在教程进行时画）----
	tutorialDraw();

	// ---- 比赛准星：鼠标就是球拍，准星画在最上层（教程光圈/提示之上）----
	drawAimReticle();

	// ---- 球馆模式（GS_HALL）：馆名 / 操作提示 / 悬停提示 ----
	if (gameState == GS_HALL) {
		if (!menuPageOpen()) drawHallHud();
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
}

// ---------------------------------------------------------------------------
// 帮助
// ---------------------------------------------------------------------------
void printHelp()
{
	std::cout << "================ 乒乓对决 ================" << std::endl;
	std::cout << "【主菜单】  鼠标点「单机」→ 选 AI 强度（入门/简单/普通/困难）→ 开局" << std::endl;
	std::cout << "            「联机」→ 建立房间（自己是主机）/ 点 IP 框改地址后加入房间" << std::endl;
	std::cout << "              IP 框：点一下就能打字（第一笔输入直接替换旧地址）" << std::endl;
	std::cout << "                      Backspace 逐位删，Delete 清空，回车连接" << std::endl;
	std::cout << "              端口固定 45678，两端必须在同一个局域网；连上后按 Enter 开局" << std::endl;
	std::cout << "            「设置」里调音量、相机灵敏度、窗口/全屏、分辨率、帧率上限" << std::endl;
	std::cout << "            Enter 按当前强度快速开局，Esc 主菜单退出 / 子页返回" << std::endl;
	std::cout << "【自由浏览】鼠标左/右键拖动 → 旋转视角；滚轮 → 缩放" << std::endl;
	std::cout << "            u/U 左右环绕，i/I 抬高降低，o/O 拉近拉远" << std::endl;
	std::cout << "            空格 复位视角，F12 保存截图，q/ESC 退出" << std::endl;
	std::cout << "【比赛】    Tab 回主菜单（比赛中随时可回）" << std::endl;
	std::cout << "            W/A/S/D 移动小人（比赛里视角固定，不再用鼠标拖）" << std::endl;
	std::cout << "            鼠标移动 = 瞄准：准星压在对面台面左 / 中 / 右哪一块，这一拍就回哪儿" << std::endl;
	std::cout << "            鼠标左键 = 正常击球（轮到自己发球时也是左键发球）" << std::endl;
	std::cout << "            鼠标右键 = 扣杀    鼠标中键 / 滚轮向上 = 放高球" << std::endl;
	std::cout << "            猜球定发球：左键猜正面 / 右键猜反面（道具赛开局）" << std::endl;
	std::cout << "            F1 显示/隐藏「击球范围盒」（拍面前方的长方体判定区）" << std::endl;
	std::cout << "【相机调试】比赛中按住 Shift：↑↓ 调前后、←→ 调左右、W/S 调上下" << std::endl;
	std::cout << "            每按一次都会打印「相机相对人物的偏移」，Backspace 复位" << std::endl;
	std::cout << "【音效】    击球「啪」、球落台、脚步、回合开始提示音" << std::endl;
	std::cout << "【联机】    局域网：一方「创建房间」显示 IP，另一方填这个 IP 进" << std::endl;
	std::cout << "            异地：「服务器联机」——先双击 服务器\\启动中继.bat，两人都填同一个服务器地址，" << std::endl;
	std::cout << "            一方创建房间拿到 6 位房间号，另一方填房间号进；地址不互通时先做组网/隧道" << std::endl;
	std::cout << "            赛末按 Enter = 提议「再来一局」，对方按 Y 同意才一起开下一场" << std::endl;
	std::cout << "            （谁都不能单边重开；对面退出会立刻显示「对方已离开」并回主菜单）" << std::endl;
	std::cout << "【规则】    11 分制，必须领先 2 分；每 2 分换发球，10:10 后每 1 分换发球" << std::endl;
	std::cout << "            球必须先在自己半场弹一下才能击打；每得一分停 2 秒并回到中间站位" << std::endl;
	std::cout << "==========================================" << std::endl;
}

// ---------------------------------------------------------------------------
// 相机调试：把「相机相对人物的偏移」打到控制台，方便记录最佳位置
// 参数：tag —— const char*，这次是「调整」还是「复位」
// ---------------------------------------------------------------------------
static void printCamOffset(const char* tag)
{
	char buf[256];
	sprintf_s(buf, sizeof(buf),
		"[相机] %s → 相对人物偏移 (x=%.2f, y=%.2f, z=%.2f)  偏航 %.1f°  俯仰 %.1f°",
		tag, camOffset.x, camOffset.y, camOffset.z, playYaw, playPitch);
	std::cout << buf << std::endl;
}

// ---------------------------------------------------------------------------
// 清空所有「按住型」按键状态
//
// 为什么要这个：keyDown 只在 key_callback 的 RELEASE 里清。
// 一旦窗口失去焦点（切到别的程序、对方关游戏、Alt+Tab），这次 RELEASE 就收不到了，
// keyDown[某个键] 会永远停在 true。而 updatePlayerMove 里有一条
// 「按住 Shift = 调相机，人不许动」——Shift 一旦卡在 true，回到对局就彻底走不动，
// 看起来就像「进对局以后人物不动」。回菜单、失焦时都应该把这张表清干净。
// ---------------------------------------------------------------------------
static void clearKeyStates()
{
	for (int i = 0; i < 512; ++i) keyDown[i] = false;
}

// 窗口焦点变化：失去焦点时清空按键，免得按键卡在「按下」状态
static void focus_callback(GLFWwindow* window, int focused)
{
	if (!focused) clearKeyStates();
}

// ---------------------------------------------------------------------------
// 键盘回调
// ---------------------------------------------------------------------------
void key_callback(GLFWwindow* window, int key, int scancode, int action, int mode)
{
	// WASD 这类要「按住持续生效」的键，单独记状态
	if (key >= 0 && key < 512) {
		if (action == GLFW_PRESS || action == GLFW_REPEAT) keyDown[key] = true;
		if (action == GLFW_RELEASE) keyDown[key] = false;
	}

	if (action != GLFW_PRESS) {
		return;
	}

	// ---- 新手教程：Esc 退出 / Enter 继续或跳过，其它键照常交给比赛 ----
	if (tutorialActive() && tutorialKey(key)) {
		return;
	}

	// ---- 球馆模式（GS_HALL）：面板优先，其次选台 / Esc 回主菜单 ----
	if (gameState == GS_HALL) {
		if (menuPageOpen()) {
			menuKey(key);			// 面板开着：Tab/Esc 返回馆里、Enter 按当前选择开局都由菜单处理
			return;
		}
		if (key == GLFW_KEY_ESCAPE) {
			menuOpen();				// Esc：回主菜单
			return;
		}
		if (key == GLFW_KEY_E) {
			// E 键：选中鼠标指着的球台（和左键点击同效）
			int t = hallWalkPickAtMouse();
			if (t < 0) t = hallWalkHover();
			if (t >= 0) {
				audioPlay("bounce", 0.5f);
				menuOpenForTable(t);
			}
			return;
		}
		if (key == GLFW_KEY_F12) {
			saveScreenshotBMP("screenshot.bmp", WIDTH, HEIGHT);
			return;
		}
		return;						// 馆内不走比赛的按键逻辑
	}

	// ---- 菜单里：菜单先吃按键（Esc 退出/返回、Enter 开局）----
	if (gameState == GS_MENU) {
		// 开场小对话开着：先把按键交给它（Enter 开始教程 / Esc 关掉）
		if (tutorialIntroActive() && tutorialIntroKey(key)) return;

		// F3：随时打开新手教程（快捷上手入口）
		if (key == GLFW_KEY_F3 && !tutorialActive()) {
			tutorialStart();
			return;
		}

		// Ctrl+V：把剪贴板粘进当前的地址 / 房间号输入框（手打一串 IP 太难受）
		if ((mode & GLFW_MOD_CONTROL) && key == GLFW_KEY_V) {
			if (menuPaste()) return;
		}
		if (menuKey(key)) return;
		if (key == GLFW_KEY_F12) {
			saveScreenshotBMP("screenshot.bmp", WIDTH, HEIGHT);
			return;
		}
		if (key == GLFW_KEY_Q) {				// 菜单里 Q 也退出
			glfwSetWindowShouldClose(window, GL_TRUE);
			return;
		}
		return;									// 菜单里不响应移动 / 击球 / 相机
	}

	// ---- F3：比赛里也能随时叫出新手教程（联机中不给，免得打断房间）----
	if (key == GLFW_KEY_F3 && !tutorialActive() && !netInMatch()) {
		tutorialStart();
		return;
	}

	// ---- 相机调试模式（只在比赛中生效）----
	// 按住 Shift：↑↓ 调前后、←→ 调左右、W/S 调上下；Backspace 复位
	bool inPlay = (gameState == GS_PLAYING || gameState == GS_OVER);
	bool shiftDown = keyDown[GLFW_KEY_LEFT_SHIFT] || keyDown[GLFW_KEY_RIGHT_SHIFT];

	if (inPlay && key == GLFW_KEY_BACKSPACE) {
		camOffset = cameraDefaultOffset();
		playYaw = -0.6f;
		playPitch = 30.6f;
		printCamOffset("已复位");
		return;
	}

	if (inPlay && shiftDown) {
		const float step = 0.05f;
		bool handled = true;
		switch (key) {
		case GLFW_KEY_UP:    camOffset.z -= step; break;	// 往前（靠近球桌）
		case GLFW_KEY_DOWN:  camOffset.z += step; break;	// 往后（离人物更远）
		case GLFW_KEY_LEFT:  camOffset.x -= step; break;	// 往左
		case GLFW_KEY_RIGHT: camOffset.x += step; break;	// 往右
		case GLFW_KEY_W:     camOffset.y += step; break;	// 抬高
		case GLFW_KEY_S:     camOffset.y -= step; break;	// 降低
		default: handled = false; break;
		}
		if (handled) {
			printCamOffset("调整");
			return;			// 调试期间不要顺带触发移动 / 击球
		}
	}

	// 击球 / 发球全部交给鼠标（见 mouse_button_callback → mouseSwingNow），
	// 键盘这边只留 WASD 走位与 Enter / Tab / F1 / F2 / F12 这些功能键

	// ---- 联机赛末：对面在问「要不要再来一局」，Y 同意 / N 拒绝 ----
	// 这两个键只在被问的时候才吃掉，平时还是走相机/其它逻辑
	if (netInMatch() && netRematchState() == 2) {
		if (key == GLFW_KEY_Y) { netRematchAnswer(true); return; }
		if (key == GLFW_KEY_N) { netRematchAnswer(false); return; }
	}

	switch (key)
	{
	case GLFW_KEY_ENTER:
		// 联机赛末：Enter 不再「自己开一局」（那样只有本机重开、两边状态错位），
		// 而是发一个「要不要再来一局」的请求，等对面点头才真的开（见 net/NetGame.cpp）
		if (netRematchEnter()) break;
		matchStart();								// 单机：重开一局
		break;

	case GLFW_KEY_TAB:								// 回主菜单（比赛不销毁，停下来而已）
		menuOpen();
		std::cout << "[提示] 已回到主菜单（Enter 或点「单机」重开一局）" << std::endl;
		break;

	case GLFW_KEY_ESCAPE:
		// 联机里正等对面点头：Esc 只收回请求，不退出游戏
		if (netInMatch() && netRematchState() == 1) {
			netRematchCancel();
			break;
		}
	case GLFW_KEY_Q:
		glfwSetWindowShouldClose(window, GL_TRUE);
		break;

	case GLFW_KEY_F12:
		saveScreenshotBMP("screenshot.bmp", WIDTH, HEIGHT);
		break;

	case GLFW_KEY_F1:								// 击球范围可视化开关
		showReach = !showReach;
		std::cout << (showReach ? "[提示] 击球范围盒：显示" : "[提示] 击球范围盒：隐藏") << std::endl;
		break;

	case GLFW_KEY_F2:								// 帧率上限：跟随显示器 → 60 → 120 → 144 → 不限
		fpsMode = (fpsMode + 1) % 5;
		applyFpsMode();
		{
			const char* names[5] = { "跟随显示器（垂直同步）", "60 帧", "120 帧", "144 帧", "不限" };
			std::cout << "[提示] 帧率上限：" << names[fpsMode] << std::endl;
		}
		break;

	case GLFW_KEY_SPACE:
		if (gameState == GS_IDLE) {					// 未开局时空格复位自由视角
			camera->radius = 7.0f;
			camera->rotateAngle = 22.0f;
			camera->upAngle = 17.0f;
		}
		else if (gameState == GS_PLAYING) {
			// 比赛中按空格 = 释放手上的道具（道具赛）
			const char* used = itemHeldName();
			if (playerUseItem()) {
				std::cout << "[道具] 释放：" << used << std::endl;
			}
		}
		break;

	default:
		camera->keyboard(key, action, mode);
		break;
	}
}

// ---------------------------------------------------------------------------
// 鼠标：比赛里 = 球拍（瞄落点 + 点击挥拍）；球馆 / 菜单 / 观战 = 拖动看视角
// ---------------------------------------------------------------------------
// 鼠标像素坐标 → 帧缓冲像素坐标
// 为什么要换：HUD 与菜单是按帧缓冲尺寸（WIDTH/HEIGHT）画的，
// 而 glfwGetCursorPos 返回的是「窗口坐标」。高 DPI（125%、150% 缩放）下两者差一个倍数，
// 不换算的话鼠标看着在按钮上，实际点偏了。
// 参数：window —— GLFWwindow*，窗口；x / y —— double，窗口坐标（会被原地改成帧缓冲坐标）
// ---------------------------------------------------------------------------
static void cursorToFramebuffer(GLFWwindow* window, double& x, double& y)
{
	int ww = 0, wh = 0;
	glfwGetWindowSize(window, &ww, &wh);
	if (ww <= 0 || wh <= 0) return;
	x *= (double)WIDTH / (double)ww;
	y *= (double)HEIGHT / (double)wh;
}

// ---------------------------------------------------------------------------
// 鼠标瞄准 → 对面半场的落点区（写进全局 aimZone / aimOnTable）
// 参数：无（读 mouseFBX / mouseFBY、当前相机矩阵、本地玩家在哪一侧）
// 返回值：无；结果放在 aimZone（0 左 / 1 中 / 2 右）和 aimOnTable（准星是否压在对面台面上）
// 做法：把鼠标像素经「投影 × 观察」的逆矩阵反投影回世界，得到从眼睛出发的一条射线；
//       和台面平面 y = TABLE_HEIGHT 求交点——交点在对面半场的左 / 中 / 右哪一块，
//       这一拍就回哪儿（分段与 Ball.cpp 的 shotTarget 对齐：左 -0.60~-0.28、
//       中 -0.24~0.24、右 0.28~0.60，所以分界取 ±0.26 米）。
//       远端玩家（联机 1 号位）面向 +Z，左右要镜像。
// ---------------------------------------------------------------------------
static void updateMouseAim()
{
	aimZone = 1;
	aimOnTable = false;

	if (!(gameState == GS_PLAYING || gameState == GS_OVER)) return;
	int side = netInMatch() ? netLocalPlaySide() : 0;
	if (side < 0) return;							// 观战：不瞄准

	// 帧缓冲像素 → NDC（-1~1，y 向上）
	float nx = mouseFBX / (float)WIDTH * 2.0f - 1.0f;
	float ny = 1.0f - mouseFBY / (float)HEIGHT * 2.0f;

	glm::mat4 inv = glm::inverse(camera->projMatrix * camera->viewMatrix);
	glm::vec4 pf = inv * glm::vec4(nx, ny, 1.0f, 1.0f);
	if (fabsf(pf.w) < 1e-6f) return;
	glm::vec3 farP = glm::vec3(pf) / pf.w;
	glm::vec3 o(camera->eye.x, camera->eye.y, camera->eye.z);
	glm::vec3 d = farP - o;
	if (fabsf(d.y) < 1e-6f) return;

	float t = (TABLE_HEIGHT - o.y) / d.y;
	if (t <= 0.0f) return;							// 鼠标指到地平线以上：够不着台面，按默认中路算
	glm::vec3 hit = o + d * t;

	// 对面半场范围：0 号位（近端）打 z < 0；1 号位（远端）打 z > 0
	float fh = TABLE_LENGTH * 0.5f;
	float wh = TABLE_WIDTH * 0.5f;
	bool inZ = (side == 0) ? (hit.z >= -fh && hit.z <= 0.0f) : (hit.z >= 0.0f && hit.z <= fh);
	bool inX = fabsf(hit.x) <= wh;
	aimOnTable = inZ && inX;

	float ax = (side == 1) ? -hit.x : hit.x;		// 换成本地玩家视角的横向：左负右正
	if (ax < -0.26f) aimZone = 0;
	else if (ax > 0.26f) aimZone = 2;
	else aimZone = 1;
}

// ---------------------------------------------------------------------------
// 鼠标击球 / 发球（左键正常、右键扣杀、中键或滚轮高球都走这里）
// 参数：action —— int，0 高球 / 1 正常 / 2 扣杀
// 返回值：无
// 说明：落点区直接取当前准星 aimZone；轮到本地发球时这一下就是发球，否则是挥拍。
//       单机：永远是近端（0）；联机：我在哪一侧就控制哪一侧，观战（-1）不参与。
//       客机与原来键盘时代一样：本地先演这一拍（不等一个来回的快照），同时把按键报给主机。
// ---------------------------------------------------------------------------
static void mouseSwingNow(int action)
{
	if (gameState != GS_PLAYING) return;
	int ls = netInMatch() ? netLocalPlaySide() : 0;
	if (ls < 0) return;
	if (match.pointPause > 0.0f || match.coinPhase > 0 || match.pickPhase > 0) return;

	bool guest = netInMatch() && !netIsHost();

	// 轮到自己发球：球在手里，这一下是发球（落点 = 准星指的那一块）
	if (match.serveSide == ls && ball.held && !ball.active) {
		tutorialMouseServe(aimZone);				// 教程第 2 / 3 步：记下这一发瞄的是哪块
		if (guest) netPushServe(aimZone);
		sideServe(ls, aimZone);
		return;
	}

	// 教程第 4 步：球停着等击球；还没走到球跟前时这一下被教程吃掉，不空挥
	if (tutorialMouseHit(action)) return;

	if (guest) netPushSwing(action * 3 + aimZone + 1);	// 编号 1..9 = 动作*3 + 落点区 + 1
	sideSwing(ls, action, aimZone);
}

void mouse_button_callback(GLFWwindow* window, int button, int action, int mods)
{
	// ---- 球馆模式：面板开着先给面板；否则按住拖动 = 转视角，轻点 = 选台 ----
	if (gameState == GS_HALL) {
		double rx = 0.0, ry = 0.0;
		glfwGetCursorPos(window, &rx, &ry);
		double mx = rx, my = ry;
		cursorToFramebuffer(window, mx, my);
		hallWalkSetMouse(mx, my);

		if (action == GLFW_PRESS && (button == GLFW_MOUSE_BUTTON_LEFT || button == GLFW_MOUSE_BUTTON_RIGHT)) {
			if (menuPageOpen()) {
				if (button == GLFW_MOUSE_BUTTON_LEFT && menuHitAny(mx, my)) menuClick(mx, my);
				dragging = false;
				return;
			}
			dragging = true;
			lastMouseX = rx;
			lastMouseY = ry;
			pressX = rx;
			pressY = ry;
			pressMoved = 0.0;
			return;
		}
		if (action == GLFW_RELEASE) {
			if (dragging && button == GLFW_MOUSE_BUTTON_LEFT && !menuPageOpen() && pressMoved < 5.0) {
				// 没怎么拖动就松手 = 点击：点中球台就弹出「对战设置」面板
				int t = hallWalkPickAtMouse();
				if (t >= 0) {
					audioPlay("bounce", 0.5f);
					menuOpenForTable(t);
				}
			}
			dragging = false;
			return;
		}
		return;
	}

	// ---- 菜单里：点在按钮上 = 点按钮；点在空白处按下 = 拖动转场景视角 ----
	if (gameState == GS_MENU) {
		if (action == GLFW_PRESS && (button == GLFW_MOUSE_BUTTON_LEFT
			|| button == GLFW_MOUSE_BUTTON_RIGHT)) {
			double rx = 0.0, ry = 0.0;
			glfwGetCursorPos(window, &rx, &ry);
			double mx = rx, my = ry;
			cursorToFramebuffer(window, mx, my);
			// 开场小对话在最上层：先给它，点在对话上就别让菜单再处理
			if (tutorialIntroActive() && tutorialIntroClick(mx, my)) {
				dragging = false;
				return;
			}
			if (menuHitAny(mx, my)) {
				if (button == GLFW_MOUSE_BUTTON_LEFT) menuClick(mx, my);
				dragging = false;
			}
			else {
				// 空白处：不点按钮，改成按住拖动看场景（菜单背后那间球室可以随便转）
				dragging = true;
				lastMouseX = rx;			// 这里存窗口坐标，和 cursor_pos_callback 里的 dx 对齐
				lastMouseY = ry;
			}
			return;
		}
		if (action == GLFW_RELEASE) dragging = false;
		return;
	}

	// ---- 比赛（单机 / 联机）：鼠标就是球拍 ----
	// 左键 = 正常击球（轮到自己发球时是左键发球；猜球时 = 猜正面）
	// 右键 = 扣杀（猜球时 = 猜反面）　中键 = 高球　滚轮向上 = 高球（见 scroll_callback）
	if (gameState == GS_PLAYING || gameState == GS_OVER) {
		// 观战（多人房里坐在椅子上）：不击球，按住拖动 = 绕球桌看
		if (netInMatch() && !netAmPlaying()) {
			if (button == GLFW_MOUSE_BUTTON_LEFT || button == GLFW_MOUSE_BUTTON_RIGHT) {
				dragging = (action == GLFW_PRESS);
				if (action == GLFW_PRESS) glfwGetCursorPos(window, &lastMouseX, &lastMouseY);
			}
			return;
		}
		if (action != GLFW_PRESS) return;
		if (gameState != GS_PLAYING) return;				// 结算画面不击球

		// 道具赛开局猜球：左键猜正面，右键猜反面
		if (match.coinPhase == 1) {
			if (button == GLFW_MOUSE_BUTTON_LEFT) coinGuessFace(0);
			else if (button == GLFW_MOUSE_BUTTON_RIGHT) coinGuessFace(1);
			return;
		}

		int act = -1;
		if (button == GLFW_MOUSE_BUTTON_LEFT) act = 1;			// 左键：正常
		else if (button == GLFW_MOUSE_BUTTON_RIGHT) act = 2;	// 右键：扣杀
		else if (button == GLFW_MOUSE_BUTTON_MIDDLE) act = 0;	// 中键：高球
		if (act < 0) return;

		// 以点下去这一刻的鼠标位置为准重算准星（不依赖上一帧）
		double rx = 0.0, ry = 0.0;
		glfwGetCursorPos(window, &rx, &ry);
		cursorToFramebuffer(window, rx, ry);
		mouseFBX = (float)rx;
		mouseFBY = (float)ry;
		updateMouseAim();

		mouseSwingNow(act);
		return;
	}

	// 其它状态（GS_IDLE 等）：按住拖动看自由视角
	if (button == GLFW_MOUSE_BUTTON_LEFT || button == GLFW_MOUSE_BUTTON_RIGHT) {
		dragging = (action == GLFW_PRESS);
		if (action == GLFW_PRESS) {
			glfwGetCursorPos(window, &lastMouseX, &lastMouseY);
		}
	}
}

void cursor_pos_callback(GLFWwindow* window, double x, double y)
{
	// 每帧都记下鼠标（帧缓冲坐标）：馆内悬停高亮、比赛准星都靠它
	{
		double mx = x, my = y;
		cursorToFramebuffer(window, mx, my);
		hallWalkSetMouse(mx, my);
		mouseFBX = (float)mx;
		mouseFBY = (float)my;
	}

	if (!dragging) {
		lastMouseX = x;
		lastMouseY = y;
		return;
	}

	double dx = x - lastMouseX;
	double dy = y - lastMouseY;
	lastMouseX = x;
	lastMouseY = y;

	// 馆内拖动：转第三人称相机；同时累计位移，松手时区分「点击」和「拖动」
	if (gameState == GS_HALL) {
		pressMoved += fabs(dx) + fabs(dy);
		if (!menuPageOpen()) hallWalkMouse(dx, dy);
		return;
	}

	if (gameState == GS_PLAYING || gameState == GS_OVER) {
		// 观战（多人房里坐在椅子上）：拖动是绕球桌转，不是「转头」
		if (netInMatch() && !netAmPlaying()) {
			specYaw -= (float)dx * 0.30f * camSens;
			specPitch += (float)dy * 0.20f * camSens;
			if (specYaw > 180.0f) specYaw -= 360.0f;
			if (specYaw < -180.0f) specYaw += 360.0f;
			if (specPitch > 70.0f) specPitch = 70.0f;
			if (specPitch < 2.0f) specPitch = 2.0f;
			return;
		}
		// 自己在场上：鼠标专门用来瞄准击球，比赛视角固定不再被鼠标拖动
		return;
	}

	camera->rotateAngle -= (float)dx * 0.35f * camSens;
	camera->upAngle += (float)dy * 0.25f * camSens;
	if (camera->upAngle > 88.0f) camera->upAngle = 88.0f;
	if (camera->upAngle < -10.0f) camera->upAngle = -10.0f;
}

void scroll_callback(GLFWwindow* window, double xoffset, double yoffset)
{
	// 观战时滚轮拉近拉远（只改离球桌中心的距离）
	if ((gameState == GS_PLAYING || gameState == GS_OVER) && netInMatch() && !netAmPlaying()) {
		specDist -= (float)yoffset * 0.45f;
		if (specDist < 3.0f) specDist = 3.0f;
		if (specDist > 12.0f) specDist = 12.0f;
		return;
	}

	// 比赛里：滚轮向上 = 放高球（和鼠标中键同一拍），不再拿来缩放 / 调视角
	if (gameState == GS_PLAYING || gameState == GS_OVER) {
		if (gameState == GS_PLAYING && yoffset > 0.0) {
			double rx = 0.0, ry = 0.0;
			glfwGetCursorPos(window, &rx, &ry);
			cursorToFramebuffer(window, rx, ry);
			mouseFBX = (float)rx;
			mouseFBY = (float)ry;
			updateMouseAim();
			mouseSwingNow(0);
		}
		return;
	}

	camera->radius -= (float)yoffset * 0.25f;
	if (camera->radius < 1.2f) camera->radius = 1.2f;
	if (camera->radius > 15.0f) camera->radius = 15.0f;
}

void framebuffer_size_callback(GLFWwindow* window, int width, int height)
{
	WIDTH = width;
	HEIGHT = height;
	glViewport(0, 0, width, height);
}

// ---------------------------------------------------------------------------
// 释放
// ---------------------------------------------------------------------------
void cleanData()
{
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

// ---------------------------------------------------------------------------
// 主函数
// ---------------------------------------------------------------------------
int main(int argc, char** argv)
{
	// 联机自检参数（--host / --join / --netbot / --netframes）
	int netAutoArgs = 0;			// 0 无 / 1 主机 / 2 客机
	int netAutoNeed = 2;			// 自检自动开局要凑够几个人（--netneed）
	int netAutoBo = 3;				// 自检建房用的赛制（--bo，整场几局）
	std::string netJoinIP;
	bool netAutoBot = false;
	bool netAutoRematch = false;	// --rematch：自检里跑一遍「再来一局」的双方同意流程
	int netDebugShot = -1;			// --rm N：出图用，把重赛浮层强行按在第 N 种状态
	int netAutoFrames = 0;
	std::string netShotName = "screenshot.bmp";
	std::string netSrvAddr;			// --srvhost/--srvjoin：中继服务器地址（host:port）
	std::string netSrvCode;			// --srvjoin：6 位房间号

#ifdef _WIN32
	SetConsoleOutputCP(65001);
	SetConsoleCP(65001);
	switchToExeDirectory();
#endif

	bool debugPick = false;			// --pick：自检时直接进「选道具」画面
	bool debugCoin = false;			// --coin：自检时直接进「猜球定发球」画面
	int debugItem = -1;				// --item N：自检时直接发第 N 个道具并用掉
	int tutorialDebugN = -1;		// --tutorial N：自检时直接摆到新手教程的第 N 步
	bool testMove = false;			// --test-move：自检「按键卡住 → 回菜单清键 → 人能不能走」

	for (int i = 1; i < argc; i++) {
		std::string a = argv[i];
		if (a == "--auto") autoMode = true;
		if (a == "--auto-game") { autoMode = true; autoGame = true; }
		if (a == "--pick") { autoMode = true; autoGame = true; debugPick = true; itemMode = true; }	// 自检：直接看选道具界面
		if (a == "--coin") { autoMode = true; autoGame = true; debugCoin = true; itemMode = true; }	// 自检：直接看猜球界面
		if (a == "--item-mode") { itemMode = true; }						// 自检：按道具模式跑整局
		if (a == "--item" && i + 1 < argc) { autoMode = true; autoGame = true; debugItem = atoi(argv[i + 1]); itemMode = true; }
		if (a == "--noserve") noAutoServe = true;	// 自检用：不自动发球，验发球时限判罚
		if (a == "--test-move") {					// 自检：模拟「Shift 卡住 + 回菜单清键」，看人能不能走
			autoMode = true; autoGame = true; testMove = true; noAutoServe = true;
		}
		if (a == "--frames" && i + 1 < argc) AUTO_MODE_FRAMES = atoi(argv[i + 1]);
		if (a == "--shot" && i + 1 < argc) {
			autoShotType = atoi(argv[i + 1]);
			if (autoShotType < 0) autoShotType = 0;
			if (autoShotType > 2) autoShotType = 2;
		}
		if (a == "--pose" && i + 1 < argc) {
			posePreview = atoi(argv[i + 1]);
			if (posePreview < 0) posePreview = 0;
			if (posePreview > 2) posePreview = 2;
			autoMode = true;
		}
		if (a == "--walk") { walkPreview = true; autoMode = true; }
		if (a == "--idle") {					// 出图用：跳过菜单，直接看空闲全景（比分牌、场景细节）
			menuPage = MP_NONE;
			gameState = GS_IDLE;
			autoMode = true;
		}
		if (a == "--rounds" && i + 1 < argc) {	// 出图用：把大比分设成 "1:0"，检查牌子下排数字
			int rp = 0, ra = 0;
			if (sscanf_s(argv[i + 1], "%d:%d", &rp, &ra) == 2) {
				// 注意：场景还没建（buildScene 在后面），这里只记下来，
				// 等第一帧渲染前再写牌子，否则会被 buildScoreboard 里的 0:0 盖掉
				match.roundsPlayer = rp;
				match.roundsAI = ra;
				debugRoundsPending = true;
			}
		}
		if (a == "--reach" && i + 1 < argc) {	// 强制按某个动作显示击球范围（出图用）
			reachPreview = atoi(argv[i + 1]);
			if (reachPreview < 0) reachPreview = 0;
			if (reachPreview > 2) reachPreview = 2;
			showReach = true;					// 判定框默认隐藏，自检出图要显式打开
		}
		if (a == "--rally" && i + 1 < argc) {	// 出图用：把相持回合数按在 N（≥5 才显示，≥10 冒火）
			debugRally = atoi(argv[i + 1]);
			if (debugRally < 0) debugRally = -1;
		}
		if (a == "--size" && i + 1 < argc) {	// 出图用：指定窗口尺寸，写成 "1920x1080"
			int w = 0, h = 0;
			if (sscanf_s(argv[i + 1], "%dx%d", &w, &h) == 2 && w >= 320 && h >= 240) {
				WIDTH = w;
				HEIGHT = h;
			}
		}
		if (a == "--netwait") {				// 出图用：停在联机页并直接建房间（看「取消房间」按钮）
			menuPage = MP_NET;
			autoMode = true;
			netWaitPreview = true;
		}
		if (a == "--netcancel") {			// 出图用：建房间后第 60 帧模拟点「取消房间」
			menuPage = MP_NET;
			autoMode = true;
			netWaitPreview = true;
			netCancelPreview = true;
		}
		if (a == "--help") {				// 出图用：停主菜单并展开「?」操作说明
			menuPage = MP_MAIN;
			autoMode = true;
			helpPreview = true;
		}
		if (a == "--menu" && i + 1 < argc) {		// 出图用：0 主页 / 1 难度 / 2 设置 / 3 联机 / 4 外观 / 5 服务器联机
			int p = atoi(argv[i + 1]);
			if (p < 0) p = 0;
			if (p > 5) p = 5;
			menuPage = (MenuPage)(p + 1);			// MP_NONE=0，所以 +1 对上 MP_MAIN
			autoMode = true;
		}
		if (a == "--ai" && i + 1 < argc) {		// 自检用：直接指定 AI 强度 0~4
			aiLevel = atoi(argv[i + 1]);
			if (aiLevel < 0) aiLevel = 0;
			if (aiLevel > 4) aiLevel = 4;
		}
		if (a == "--ip-type" && i + 1 < argc) {	// 出图用：模拟在联机页输入一串 IP
			menuTypeIP(argv[i + 1]);
			autoMode = true;
		}
		// 出图用：直接摆到新手教程的第 N 步（0 欢迎 / 1 走位 / 2 发球 / 3 击球 /
		//        4 规则 / 5 选道具 / 6 用道具 / 7 完成）
		if (a == "--tutorial" && i + 1 < argc) {
			tutorialDebugN = atoi(argv[i + 1]);
			autoMode = true;
			i++;
		}

		// ---- 联机自检：--host 开房间 / --join IP 加入 ----
		// 配合 --netbot（双方机器人对打）和 --netframes N（跑够 N 帧退出）做连通与同步验证
		if (a == "--host") { netAutoArgs = 1; autoMode = false; menuPage = MP_NET; }
		// 出图用：直接进「扫描房间」的结果页（配合另一个已建房的进程看列表）
		if (a == "--scan") { autoMode = true; menuPage = MP_NET; scanPreview = true; }
		// 出图用：只切到联机中心的某个 tab（0 局域网 / 1 远程），不发起任何连接
		if (a == "--nettab" && i + 1 < argc) { autoMode = true; menuPage = MP_NET; menuNetTab(atoi(argv[i + 1])); i++; }
		// 出图用：连中继取一次房间列表，停在远程 tab 上截图
		if (a == "--relaylist" && i + 1 < argc) {
			autoMode = true;
			menuPage = MP_NET;
			menuNetTab(1);
			netRelayListRooms(argv[i + 1], 1.0f);
			i++;
		}
		if (a == "--join" && i + 1 < argc) { netAutoArgs = 2; netJoinIP = argv[i + 1]; autoMode = false; menuPage = MP_NET; }
		// 服务器联机（中继 + 房间号）自检：--srvhost 地址 / --srvjoin 地址 房间号
		// 配合 --netbot --netframes N 可以两个进程隔着中继打完整局，验证异地这条路
		if (a == "--srvhost" && i + 1 < argc) {
			netAutoArgs = 3;
			netSrvAddr = argv[i + 1];
			autoMode = false;
			menuPage = MP_NET;			// 输入已经搬到联机中心的「远程」tab
			menuNetTab(1);
			i++;
		}
		if (a == "--srvjoin" && i + 2 < argc) {
			netAutoArgs = 4;
			netSrvAddr = argv[i + 1];
			netSrvCode = argv[i + 2];
			autoMode = false;
			menuPage = MP_NET;
			menuNetTab(1);
			i += 2;
		}
		// 出图用：连中继、停在「房间大厅」截一张（配 --frames 240 让它握手完再拍）
		if (a == "--srvlobby" && i + 1 < argc) {
			netAutoArgs = 3;
			netSrvAddr = argv[i + 1];
			autoMode = true;
			menuPage = MP_NET;
			menuNetTab(1);
			i++;
		}
		if (a == "--netbot") { netAutoBot = true; }
		if (a == "--netneed" && i + 1 < argc) { netAutoNeed = atoi(argv[i + 1]); i++; }
		if (a == "--bo" && i + 1 < argc) { netAutoBo = atoi(argv[i + 1]); i++; }
		if (a == "--netframes" && i + 1 < argc) { netAutoFrames = atoi(argv[i + 1]); }
		// --rematch：自检专用，跑到一半假装比赛结束，然后主机按「提议再来一局」、
		// 客机自动点同意，用来验证两边都重开（不这么做要真打满三局才能看到结算画面）
		if (a == "--rematch") { netAutoRematch = true; }
		// --rm N：出图用，把「再来一局」浮层强行按在第 N 种状态（1 等对方 / 2 被问 / 3 被拒 / 4 对方走了）
		if (a == "--rm" && i + 1 < argc) { netDebugShot = atoi(argv[i + 1]); }
		if (a == "--shotname" && i + 1 < argc) { netShotName = argv[i + 1]; }
		// ---- 球馆升级版自检参数（出图验收用）----
		if (a == "--hall") { autoMode = true; hallPreview = true; }
		if (a == "--hallcam" && i + 1 < argc) {
			hallCamSet = true;
			// 两种写法都支持：--hallcam x,z,yaw,pitch（一个逗号串）或 --hallcam x z yaw pitch（四个参数）
			if (strchr(argv[i + 1], ',') != NULL) {
				sscanf(argv[i + 1], "%f,%f,%f,%f", &hallCamArg[0], &hallCamArg[1], &hallCamArg[2], &hallCamArg[3]);
			}
			else if (i + 4 < argc) {
				hallCamArg[0] = (float)atof(argv[i + 1]);
				hallCamArg[1] = (float)atof(argv[i + 2]);
				hallCamArg[2] = (float)atof(argv[i + 3]);
				hallCamArg[3] = (float)atof(argv[i + 4]);
				i += 4;
			}
			i += 1;
		}
		if (a == "--hallhover" && i + 1 < argc) { hallHoverArg = atoi(argv[i + 1]); i++; }
		if (a == "--hallplay" && i + 1 < argc) { autoMode = true; hallPlayTable = atoi(argv[i + 1]); i++; }
		if (a == "--hallpanel" && i + 1 < argc) { autoMode = true; hallPreview = true; hallPanelArg = atoi(argv[i + 1]); i++; }
	}

	glfwInit();
	glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR, 3);
	glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR, 3);
	glfwWindowHint(GLFW_OPENGL_PROFILE, GLFW_OPENGL_CORE_PROFILE);
	glfwWindowHint(GLFW_SAMPLES, 4);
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

	GLenum err = glGetError();
	if (err != GL_NO_ERROR) {
		std::cout << "[自检] 初始化后存在 OpenGL 错误：" << err << std::endl;
	}
	else {
		std::cout << "[自检] 场景与着色器初始化完成，无 OpenGL 错误" << std::endl;
	}

	printHelp();

	// 出图用：--netwait 先开一个房间，这样联机页会停在「等待对手」并显示「取消房间」
	if (netWaitPreview) netBeginHost();
	if (helpPreview) menuShowHelp();		// 放在 init 之后，免得被菜单初始化覆盖掉

	// 动作预览：只摆姿势不跑玩法，方便截图检查（跳过主菜单，直接摆到 1 号球台上看）
	if (posePreview >= 0 || walkPreview) {
		gameState = GS_PLAYING;
		menuPage = MP_NONE;
		sceneSetArenaVisible(1);
		hallAlignToTable(1);
		camera->radius = 2.8f;
		camera->rotateAngle = 78.0f;
		camera->upAngle = 8.0f;
		viewTarget = playerState.pos + glm::vec3(0.0f, 0.85f, 0.0f);
	}
	if (posePreview >= 0) {
		float u = 0.12f;
		const ArmPose& b = SWING_KEYS[posePreview][1];
		const ArmPose& c = SWING_KEYS[posePreview][2];
		poseArm(playerRig,
			b.shoulder + (c.shoulder - b.shoulder) * u,
			b.elbow + (c.elbow - b.elbow) * u,
			b.wrist + (c.wrist - b.wrist) * u,
			b.shoulderZ + (c.shoulderZ - b.shoulderZ) * u);
	}
	if (walkPreview) {
		camera->radius = 4.4f;
		camera->rotateAngle = 40.0f;
		camera->upAngle = 10.0f;
		viewTarget = playerState.pos + glm::vec3(0.0f, 0.55f, 0.0f);
		playerRig.walkPhase = 3.14159265f * 0.5f;
		playerRig.walkLateral = 1.0f;
		poseLegs(playerRig, 1.0f, 1.0f);
	}

	// 自检模式：自动开局，跑够帧数后截图退出
	float autoServeDelay = 0.6f;
	int autoPlayerHits = 0;			// 自检统计：玩家成功挥拍次数
	bool frameDbg = (getenv("FRAME_DBG") != NULL);	// 临时：帧时采样开关
	if (autoGame && !debugPick && !debugCoin) {
		sceneSetArenaVisible(1);		// 自检跳过主菜单直接开局：把比赛场地放到 1 号球台
		hallAlignToTable(1);
	}
	if (autoGame) {
		matchStart();
		if (AUTO_MODE_FRAMES == 30) AUTO_MODE_FRAMES = 400;
	}
	// ---- 球馆升级版自检：进馆 / 摆机位 / 弹面板 / 在指定球台开局 ----
	if (hallPreview) {
		hallWalkEnter();
		if (hallCamSet) {
			hallWalkDebug(hallCamArg[0], hallCamArg[1], hallCamArg[2], hallCamArg[3], hallHoverArg);
		}
	}
	if (hallPanelArg >= 0) {
		menuOpenForTable(hallPanelArg);
	}
	if (hallPlayTable >= 0) {
		hallWalkBeginMatch(hallPlayTable);
		matchStart();
		if (AUTO_MODE_FRAMES == 30) AUTO_MODE_FRAMES = 120;
	}
	// 自检：道具 / 猜球 / 教程画面直接跳过了「进馆选台」，这里替它把比赛场地放到 1 号球台
	if (debugPick || debugCoin || tutorialDebugN >= 0) {
		sceneSetArenaVisible(1);
		hallAlignToTable(1);
	}
	if (debugPick) {
		matchDebugPick();					// 自检：直接摆在「选道具」画面上
		if (AUTO_MODE_FRAMES == 30) AUTO_MODE_FRAMES = 60;
	}
	if (debugCoin) {
		matchDebugCoin();					// 自检：直接摆在「猜球定发球」画面上
		if (AUTO_MODE_FRAMES == 30) AUTO_MODE_FRAMES = 60;
	}
	if (debugItem >= 0) {
		matchDebugGiveItem(debugItem);		// 自检：立刻用掉一个道具，看拍子大小变化
	}

	lastFrameTime = glfwGetTime();

	// ---- 联机自检：命令行直接建/加房间，连上就自动开局 ----
	if (netAutoArgs == 1) netBeginHost();
	if (netAutoArgs == 2) netBeginJoin(netJoinIP.c_str());
	if (netAutoArgs == 3) netBeginServerHost(netSrvAddr.c_str(), netAutoBo);
	if (netAutoArgs == 4) netBeginServerJoin(netSrvAddr.c_str(), netSrvCode.c_str());
	if (netAutoBot) {
		netSetBot(true);
		if (netAutoFrames > 0) netSetAutoExitFrames(netAutoFrames);
	}
	if (netAutoRematch) netSetRematchBot(true);
	if (netDebugShot > 0) {
		// 只有「等对方」那种状态有等待条，其它的计时器给 0（给大了会被当成已经过期）
		netDebugRematch(netDebugShot, netDebugShot == 1 ? 6.0f : 0.0f);
	}

	// ---- 第一次玩：停在主菜单，弹一个小对话，确认后强制进新手教程 ----
	// 只在真正「双击开游戏」时弹：出图自检（--menu/--pick/...）和联机自检都不打扰
	if (tutorialDebugN >= 0) {
		tutorialDebugStep(tutorialDebugN);
		std::cout << "[自检] 新手教程第 " << tutorialDebugN << " 步" << std::endl;
	}
	else if (tutorialDebugN == -2) {
		// --tutorial -2：只弹「第一次来？」开场对话，停在主菜单（出图自检用）
		menuOpen();
		tutorialIntroShow();
		std::cout << "[自检] 开场对话已弹出" << std::endl;
	}
	else if (!tutorialSeen() && !autoMode && !autoGame && netAutoArgs == 0 && !netAutoBot) {
		tutorialIntroShow();
	}

	while (!glfwWindowShouldClose(window))
	{
		// ---- 状态切换（菜单 ↔ 对局 ↔ 结算）时把「按住型」按键表清空 ----
		// 联机中途对面退出会直接回菜单（netTakePeerGone）；如果在场上按着 Shift 调相机、
		// 又因为切窗口收不到 RELEASE，keyDown[Shift] 会一直为 true，
		// 而 updatePlayerMove 里「按着 Shift 人不许动」那条会把人锁死——
		// 表现就是「回到人机对战以后人物一步都走不了」。这里和失焦回调一起兜住。
		{
			static GameState prevState = GS_MENU;
			if (gameState != prevState) {
				clearKeyStates();
				prevState = gameState;
			}
		}

		// ---- 比赛里藏起系统箭头，只留自绘准星（菜单 / 球馆 / 观战 / 猜球 / 选道具时照常显示箭头）----
		{
			bool hide = (gameState == GS_PLAYING)
				&& !(netInMatch() && !netAmPlaying())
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

		// ---- 联机：菜单里也要轮询（握手、收开局通知都靠它）----
		netPoll(dt);

		// ---- 联机里对方退出了：立刻收拾干净回主菜单，别让人对着一个不再更新的画面 ----
		// （收到 BYE 才知道；等待重赛时对面直接关窗就是这条路径）
		if (netTakePeerGone()) {
			netShutdown();
			menuOpen();
			menuShowNotice("m_rm_back", 4.5f);
			std::cout << "[联机] 对方已离开，回到主菜单" << std::endl;
		}

		// 自检：人数凑够之后自动开局（不用手动按 Enter）
		// 只有房主该做这件事；--netneed N 可以把「凑够」的门槛提高到 3、4（测多人轮换）
		if (netAutoBot && netReady() && !netInMatch() && netIsHost() && netRoomMemberCount() >= netAutoNeed) {
			netRequestStart();
		}

		// ---- 菜单：更新悬浮位置、提示条倒计时（馆内弹出的对战设置面板也要更新）----
		if (gameState == GS_MENU || (gameState == GS_HALL && menuPageOpen())) {
			double mx = 0.0, my = 0.0;
			glfwGetCursorPos(window, &mx, &my);
			cursorToFramebuffer(window, mx, my);
			menuUpdate(dt, mx, my);
		}

		// ---- 球馆内的第三人称走动 + 悬停选台 ----
		if (gameState == GS_HALL) {
			hallWalkUpdate(dt);
		}

		// ---- 菜单状态下不推进玩法，只让相机慢慢绕场，画面不至于死板 ----
			// （matchUpdate 内部也会检查状态，这里显式跳过更清楚）

		// ---- 自检：自动发球 + 自动接球（走的是同一套 tryHitAt 接口）----
		if (autoGame && gameState == GS_PLAYING) {
			// 自检：手上有道具就立刻放掉，用来验证「效果管 2 个得分回合」
			if (itemPickPhase() == 0 && itemHeldName()[0] != '\0') playerUseItem();
			if (match.serveSide == 0 && !ball.active && match.pointPause <= 0.0f && !noAutoServe) {
				autoServeDelay -= dt;
				if (autoServeDelay <= 0.0f) {
					// 教程第 2 步要求三个落点各发一球：自检把准星依次摆到左 / 中 / 右，
					// 再走和真人点击完全相同的 mouseSwingNow（教程才能记下这一球是哪个落点）
					static int autoServeZone = 0;
					aimZone = autoServeZone % 3;
					aimOnTable = true;
					mouseSwingNow(1);
					autoServeZone++;
					autoServeDelay = 0.6f;
				}
			}
			// 自检专用：教程里球被冻住（第 4 步接球练习 / 第 6 步实战），
			// 下面那段走位会把人带到球边；这里等「站到位、球在判定框里」再点鼠标。
			// 第 4 步要求 左键（正常）/ 右键（扣杀）/ 中键（高球）各打一次，就轮着点
			//（用独立计数器，靠帧号取模会和冻结周期锁相，永远只点到同一个）
			if (tutorialActive() && tutorialFreezeBall) {
				static int tutKeySeq = 0;
				static const int tutActs[3] = { 1, 2, 0 };	// 左键正常 / 右键扣杀 / 中键高球
				int act = tutActs[tutKeySeq % 3];
				if (playerState.swing <= 0.0f && frameCount > 0 && (frameCount % 10) == 0
					&& ballInReach(0, ball.pos, act, 1.0f)) {
					aimZone = 1;
					aimOnTable = true;
					mouseSwingNow(act);
					tutKeySeq++;
				}
			}

			// 自检专用：按球的高度挑动作，球进盒就按（走的是同一套 tryHitAt 接口）
			// 球被教程冻住的时候不许走这条路：否则会绕开 tutorialKey，球也飞不出去
			// 自检专用：按球的高度挑动作，球进盒就按（走的是同一套 tryHitAt 接口）
			// 第 4 步是「球停着等玩家按键」，那一拍必须交给 tutorialKey 那条路，
			// 这里插一脚会把球在 freeze 之前就抽回去；第 6 步实战已经不停球了，照常要打
			if (!tutorialAwaitingHit() && ball.active && ball.lastHitter == 1 && ball.bouncedOn[0]
				&& playerState.swing <= 0.0f) {
				int act = (ball.pos.y > 1.30f) ? 2 : ((ball.pos.y < 0.90f) ? 0 : 1);
				if (ballInReach(0, ball.pos, act)) {

					playerSwing(act, 1);
					autoPlayerHits++;
				}
			}

			// 自检专用：让玩家按正常速度横向走到球的位置附近，模拟真人站位
			// （自动模式下没人按键，不这样跑就没法验证「拍面附近才接得住」）
			// 教程实战里只在球被冻住之后才走：不然会在球还在飞的时候提前贴上去，
			// 冻结判定就被带到球网附近，出图看着像「球停在桌子中间够不着」
			if (!testMove && !tutorialLockMove() && (!tutorialActive() || tutorialFreezeBall)
				&& ball.active && ball.lastHitter == 1) {
				float step = PLAYER_SPEED * dt;
				float dx = ball.pos.x - playerState.pos.x;
				if (dx > step) dx = step;
				if (dx < -step) dx = -step;
				playerState.pos.x += dx;

				// 前后也跟一下：让拍面大致停在球的 z 上（拍面在身前约 0.42 米）
				float dz = (ball.pos.z + 0.42f) - playerState.pos.z;
				if (dz > step) dz = step;
				if (dz < -step) dz = -step;
				playerState.pos.z += dz;
				if (playerState.pos.z < 0.95f) playerState.pos.z = 0.95f;	// 与 Match.cpp 的 PLAYER_Z_MIN 一致
				if (playerState.pos.z > 2.90f) playerState.pos.z = 2.90f;	// 与 Match.cpp 的 PLAYER_Z_MAX 一致
				// ★自检模式直接改坐标，必须自己补一次球桌碰撞，
				//   否则球一靠近球网，这里就把人挪到球台里面去了
				playerState.pos = resolveTableCollision(playerState.pos);
			}

			// 自检：复现并验证「联机中途退出 → 回菜单 → 进人机，人走不动」
			// 第 1 段：把 Shift 人为按死（模拟窗口失焦收不到 RELEASE），按住 D 不该能动
			// 第 2 段：清一次按键（就是回菜单时做的清理），再按住 D，人应该能走
			if (testMove) {
				static int tmPhase = 0, tmFrame = 0;
				static float tmX = 0.0f;
				if (tmPhase == 0) {
					keyDown[GLFW_KEY_LEFT_SHIFT] = true;
					keyDown[GLFW_KEY_D] = true;
					tmX = playerState.pos.x;
					std::cout << "[自检] Shift 卡住，按住 D 走 40 帧，起始 x=" << tmX << std::endl;
					tmPhase = 1; tmFrame = 0;
				}
				else if (tmPhase == 1) {
					if (++tmFrame >= 40) {
						std::cout << "[自检] 卡键状态 40 帧后 x=" << playerState.pos.x
							<< "（没变 = 被 Shift 锁死，这就是那个 bug）" << std::endl;
						clearKeyStates();			// 回到菜单时做的那一步清理
						keyDown[GLFW_KEY_D] = true;
						tmX = playerState.pos.x;
						tmPhase = 2; tmFrame = 0;
					}
				}
				else if (tmPhase == 2) {
					if (++tmFrame >= 40) {
						std::cout << "[自检] 清键后再走 40 帧 x=" << playerState.pos.x
							<< "（比 " << tmX << " 大 = 人能动，修好了）" << std::endl;
						tmPhase = 3;
					}
				}
			}
		}


		// ---- 自检：定时打印球与比赛状态，便于确认玩法真的在跑 ----

		if (autoGame && frameCount > 0 && (frameCount % 60) == 0) {
			std::cout << "[自检] 帧 " << frameCount
				<< " 球(激活=" << ball.active << " 持球=" << ball.held
				<< ") 位置=(" << ball.pos.x << "," << ball.pos.y << "," << ball.pos.z << ")"
				<< " 玩家x=" << playerState.pos.x << " 玩家z=" << playerState.pos.z
				<< " AIx=" << aiState.pos.x << " AIz=" << aiState.pos.z << " 停顿=" << match.pointPause
				<< " 比分=" << match.scorePlayer << ":" << match.scoreAI
				<< " 第" << match.roundNo << "局 大局=" << match.roundsPlayer << ":" << match.roundsAI
				<< " 相持=" << match.rally << " 发球分=" << (match.servePoint ? 1 : 0) << std::endl;
		}

		if (debugRoundsPending) {		// --rounds：场景建好了，把大比分写到牌子上
			debugRoundsPending = false;
			setRoundDisplay(match.roundsPlayer, match.roundsAI);
		}

		if (netInMatch()) {
			netStep(dt);			// 联机：主机推进物理并发快照 / 客机发按键收快照
		}
		else if (posePreview < 0 && !walkPreview) {
			matchUpdate(dt);
		}

		// 新手教程：只判断「这一步做到了没有」，不参与玩法
		tutorialUpdate(dt);

		// 出图用：--rally 强行把相持数按在某个值上，检查右上角徽标 / 火焰的样子
		if (debugRally >= 0) match.rally = debugRally;

		// 出图用：--netcancel 跑到第 60 帧就模拟一次「取消房间」
		if (netCancelPreview && frameCount == 60) {
			netShutdown();
			netCancelPreview = false;
			std::cout << "[自检] 已模拟点「取消房间」，状态码=" << netStatusCode() << std::endl;
		}

		// 出图用：--scan 第 1 帧就开一轮扫描并切到结果页
		if (scanPreview && frameCount == 5) {
			menuScanPreview();
			std::cout << "[自检] 已切到「扫描房间」结果页" << std::endl;
		}

		// 出图用：--rm N 时每帧都重新按一下（否则「被拒绝」那种 3 秒就自动消失了，截不到）
		if (netDebugShot > 0) {
			netDebugRematch(netDebugShot, netDebugShot == 1 ? 6.0f : 0.0f);
		}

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

		// ---- 性能探针：设了环境变量 FRAME_DBG=1 才会生效，每 600 帧打一次帧时分位数 ----
		// 平时完全不影响游戏（一次 push_back），想量化"顺不顺"时用它看 p50/p95/p99。
		if (frameDbg) {
			static std::vector<float> fms;
			fms.push_back((float)((glfwGetTime() - dbgT0) * 1000.0));
			if (fms.size() >= 600) {
				std::vector<float> s = fms;
				std::sort(s.begin(), s.end());
				float sum = 0.0f;
				for (size_t i = 0; i < s.size(); i++) sum += s[i];
				std::cout << "[帧时] 平均 " << (sum / s.size()) << " ms  p50 " << s[s.size() / 2]
					<< "  p95 " << s[s.size() * 95 / 100] << "  p99 " << s[s.size() * 99 / 100]
					<< "  最大 " << s.back() << " ms" << std::endl;
				fms.clear();
			}
		}

		// ---- 联机自检跑完了就退出（顺便存一张图，方便对照两端的画面）----
		if (netShouldQuit()) {
			int fbW = WIDTH, fbH = HEIGHT;
			glfwGetFramebufferSize(window, &fbW, &fbH);
			saveScreenshotBMP(netShotName.c_str(), fbW, fbH);
			glfwSetWindowShouldClose(window, GL_TRUE);
		}

		if (autoMode) {
			frameCount++;
			if (frameCount >= AUTO_MODE_FRAMES) {
				int fbWidth = WIDTH, fbHeight = HEIGHT;
				glfwGetFramebufferSize(window, &fbWidth, &fbHeight);
				saveScreenshotBMP(netShotName.c_str(), fbWidth, fbHeight);
				std::cout << "[自检] 共渲染 " << frameCount << " 帧，程序正常结束" << std::endl;
				std::cout << "[自检] 撞网次数：" << netHits << std::endl;
				if (autoGame) std::cout << "[自检] 玩家成功挥拍次数：" << autoPlayerHits << std::endl;
				if (gameState == GS_PLAYING || gameState == GS_OVER) std::cout << "[自检] AI 成功回球次数：" << aiHitCount << std::endl;
				if (gameState == GS_PLAYING || gameState == GS_OVER) {
					std::cout << "[自检] 比赛模式比分：玩家 " << match.scorePlayer
						<< " : " << match.scoreAI << " AI" << std::endl;
				}
				glfwSetWindowShouldClose(window, GL_TRUE);
			}
		}
	}

	// 联机：退出前先跟对面打个招呼，它会立刻显示「对方已离开」并回主菜单，
	// 不用干等 4 秒的心跳超时（心跳只是进程被强杀时的兜底）
	netShutdown();

	cleanData();
	glfwTerminate();
	return 0;
}