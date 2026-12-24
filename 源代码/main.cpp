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
#include "net/ServerHost.h"
#include "net/LanLobby.h"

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

// 一行「贴图片段 + 彩色数字」混排居中（联机大厅邀请信号用）
struct HudSeg {
	const char* tex;		// 非空 = 画这张文字贴图
	int number;				// >=0 = 画这个数字
	float r, g, b;
};
static void drawSegLine(float cx, float y, float h, const HudSeg* segs, int n)
{
	float total = 0.0f;
	for (int i = 0; i < n; i++) {
		if (segs[i].tex != NULL) total += hudWidth(segs[i].tex, h) + 2.0f;
		else total += hudNumberWidth(segs[i].number, h) + 4.0f;
	}
	float x = cx - total * 0.5f;
	for (int i = 0; i < n; i++) {
		if (segs[i].tex != NULL) {
			drawHudImage(segs[i].tex, x, y, h);
			x += hudWidth(segs[i].tex, h) + 2.0f;
		}
		else {
			drawHudNumberColored(segs[i].number, x, y, h, segs[i].r, segs[i].g, segs[i].b);
			x += hudNumberWidth(segs[i].number, h) + 4.0f;
		}
	}
}

// 左上角「可接受的邀请」列表项（绘制和点击判定共用同一份矩形）
struct HallInviteRow
{
	float x, y, w, h;
	uint32_t fromId;
	int table;
	bool pub;
};

static int hallInviteRows(HallInviteRow rows[5], float* outTitleY)
{
	int n = lanLobbyActive() ? lanLobbyIncomingInviteCount() : 0;
	if (n > 5) n = 5;
	int pc = lanLobbyRoomCount();
	if (pc < 1) pc = 1;
	if (pc > 6) pc = 6;
	float titleY = 46.0f + (float)pc * 24.0f + 6.0f;
	if (outTitleY != NULL) *outTitleY = titleY;
	float y = titleY + 24.0f;
	for (int i = 0; i < n; i++) {
		uint32_t fromId = 0, targetId = 0;
		int table = -1, bo = 3;
		bool item = false;
		if (!lanLobbyIncomingInviteAt(i, &fromId, &table, &item, &bo, &targetId)) break;
		rows[i].x = 16.0f;
		rows[i].y = y;
		rows[i].w = 368.0f;
		rows[i].h = 40.0f;
		rows[i].fromId = fromId;
		rows[i].table = table;
		rows[i].pub = (targetId == 0);
		y += 46.0f;
	}
	return n;
}

// 鼠标点左上角邀请列表：换算到虚拟画布（高 640），命中就接受该玩家的邀请
static bool hallHudClickInvite(double mx, double my)
{
	if (gameState != GS_HALL || menuPageOpen() || !lanLobbyActive()) return false;
	if (HEIGHT <= 0) return false;
	float scale = 640.0f / (float)HEIGHT;
	double vx = mx * scale;
	double vy = my * scale;
	HallInviteRow rows[5];
	int n = hallInviteRows(rows, NULL);
	for (int i = 0; i < n; i++) {
		const HallInviteRow& r = rows[i];
		if (vx >= r.x && vx <= r.x + r.w && vy >= r.y && vy <= r.y + r.h) {
			if (lanLobbyAcceptFrom(r.fromId, -1)) {
				audioPlay("ui", 0.6f);
				return true;
			}
		}
	}
	return false;
}

// ---------------------------------------------------------------------------
// 球馆模式（GS_HALL）的 2D 提示层：馆名 / 房间人数 / 邀请信号 / 操作提示
// ---------------------------------------------------------------------------
static void drawHallHud()
{
	static const float VH = 640.0f;
	float VW = 640.0f * (float)WIDTH / ((HEIGHT > 0) ? (float)HEIGHT : 1.0f);
	if (VW < 640.0f) VW = 640.0f;

	hudBegin2DVirtual(VW, VH);
	hudSetAdditive(true);

	// 右上角远程房主面板的显示条件（标题排布和后面画面板共用）
	const char* rc = netRoomCode();
	const char* pubAddr = serverHostAddr();
	bool showRemoteHostPanel = lanLobbyActive() && lanLobbyRemote() && netIsHost()
		&& rc != NULL && rc[0] != '\0' && pubAddr != NULL && pubAddr[0] != '\0';
	// 大厅状态行统一放屏幕底部（操作提示上方）：上方要留给左上玩家列表 /
	// 邀请列表和右上远程房间面板，居中压在顶部会互相遮挡。
	float statusY = VH - 80.0f;

	// 馆名：联机大厅里上移到玩家列表上方，并避开右上房间面板与左上房间人数
	// （窗口较窄时标题会自动左移 / 等比缩小，不会钻到面板底下）
	{
		float titleH = 30.0f;
		float titleCx = VW * 0.5f;
		float titleY = lanLobbyActive() ? 8.0f : 22.0f;
		if (lanLobbyActive()) {
			float leftEdge = 150.0f;
			float rightEdge = showRemoteHostPanel ? (VW - 280.0f - 16.0f - 12.0f) : (VW - 24.0f);
			float avail = rightEdge - leftEdge;
			if (avail < 120.0f) {
				leftEdge = 24.0f;
				avail = rightEdge - leftEdge;
				if (avail < 80.0f) avail = 80.0f;
			}
			float tw = hudWidth("m_hall_title", titleH);
			if (tw > avail && tw > 1.0f) {
				titleH *= avail / tw;
				tw = hudWidth("m_hall_title", titleH);
			}
			if (titleCx + tw * 0.5f > rightEdge) titleCx = rightEdge - tw * 0.5f;
			if (titleCx - tw * 0.5f < leftEdge) titleCx = leftEdge + tw * 0.5f;
		}
		drawHudCenter("m_hall_title", titleCx, titleY, titleH);
	}
	if (lanLobbyActive()) {
		// ---- 左上角：房间人数 / 最多 6 人 ----
		{
			float h = 20.0f;
			float x = 24.0f, y = 22.0f;
			drawHudImage("m_room_pre", x, y, h);
			x += hudWidth("m_room_pre", h) + 8.0f;
			int rc = lanLobbyRoomCount();
			drawHudNumberColored(rc, x, y, h, 0.55f, 0.95f, 1.0f);
			x += hudNumberWidth(rc, h) + 6.0f;
			drawHudImage("m_room_suf", x, y + 1.0f, 17.0f);
		}

		// ---- 左上角：玩家列表（编号 + 昵称；没起昵称显示「玩家 N」；自己那行标「你」）----
		// 排序按玩家编号（1..6），保证同房间所有人看到的列表顺序一致
		{
			uint32_t ids[6];
			int pc = 0;
			uint32_t me = lanLobbyMyId();
			ids[pc++] = me;
			int peerN = lanLobbyPeerCount();
			for (int i = 0; i < peerN && pc < 6; i++) {
				uint32_t pid = 0;
				glm::vec3 ppos(0.0f), pbody(0.0f);
				float pyaw = 0.0f;
				bool busy = false, aiP = false;
				int bt = -1;
				if (lanLobbyPeerAt(i, pid, ppos, pyaw, pbody, busy, bt, aiP)) ids[pc++] = pid;
			}
			for (int i = 1; i < pc; i++) {
				uint32_t key = ids[i];
				int kn = lanLobbyPlayerNo(key);
				int j = i - 1;
				while (j >= 0 && lanLobbyPlayerNo(ids[j]) > kn) {
					ids[j + 1] = ids[j];
					j--;
				}
				ids[j + 1] = key;
			}
			static const char* pnumTex[6] = { "m_pnum1", "m_pnum2", "m_pnum3", "m_pnum4", "m_pnum5", "m_pnum6" };
			float ly = 46.0f;
			for (int k = 0; k < pc; k++) {
				uint32_t pid = ids[k];
				int no = lanLobbyPlayerNo(pid);
				if (no < 1) no = 1;
				if (no > 6) no = 6;
				bool self = (pid == me);
				hudSetAdditive(false);
				if (self) hudDrawRect(18.0f, ly, 250.0f, 22.0f, 0.10f, 0.24f, 0.28f, 0.80f);
				else      hudDrawRect(18.0f, ly, 250.0f, 22.0f, 0.04f, 0.06f, 0.09f, 0.62f);
				hudSetAdditive(true);
				if (self) drawHudNumberColored(no, 26.0f, ly + 2.0f, 18.0f, 0.50f, 0.98f, 0.92f);
				else      drawHudNumberColored(no, 26.0f, ly + 2.0f, 18.0f, 1.00f, 0.84f, 0.40f);
				const char* nick = self ? lanLobbyMyNickname() : lanLobbyPeerNickname(pid);
				float nx = 46.0f;
				float nw = 0.0f;
				if (nick != NULL && nick[0] != '\0') {
					menuDrawGlyph(nick, nx, ly + 2.5f, 17.0f, true);
					nw = menuGlyphWidth(nick, 17.0f);
					hudSetAdditive(true);
				}
				else {
					hudSetAdditive(true);
					drawHudImage(pnumTex[no - 1], nx, ly + 2.0f, 18.0f);
					nw = hudWidth(pnumTex[no - 1], 18.0f);
				}
				if (self) {
					hudSetAdditive(true);
					drawHudImage("m_lobby_you", nx + nw + 8.0f, ly + 2.5f, 16.0f);
				}
				ly += 24.0f;
			}
		}

		// ---- 玩家列表下方：可点击的邀请列表（直接点「接受」就能接，不用跑回球台）----
		{
			HallInviteRow rows[5];
			float titleY = 0.0f;
			int n = hallInviteRows(rows, &titleY);
			if (n > 0) {
				static const char* pnumTex[6] = { "m_pnum1", "m_pnum2", "m_pnum3", "m_pnum4", "m_pnum5", "m_pnum6" };
				hudSetAdditive(true);
				drawHudImage("m_inv_title", 20.0f, titleY, 18.0f);
				for (int i = 0; i < n; i++) {
					const HallInviteRow& r = rows[i];
					hudSetAdditive(false);
					hudDrawRect(r.x, r.y, r.w, r.h, 0.08f, 0.16f, 0.15f, 0.88f);
					hudDrawRect(r.x, r.y, r.w, 2.0f, 0.35f, 0.80f, 0.55f, 0.90f);
					hudDrawRect(r.x, r.y + r.h - 2.0f, r.w, 2.0f, 0.35f, 0.80f, 0.55f, 0.90f);
					hudDrawRect(r.x, r.y, 2.0f, r.h, 0.35f, 0.80f, 0.55f, 0.90f);
					hudDrawRect(r.x + r.w - 2.0f, r.y, 2.0f, r.h, 0.35f, 0.80f, 0.55f, 0.90f);
					hudSetAdditive(true);

					float cx = r.x + 10.0f;
					float ty = r.y + 11.0f;
					int fromNo = lanLobbyPlayerNo(r.fromId);
					if (fromNo < 1) fromNo = 1;
					if (fromNo > 6) fromNo = 6;
					drawHudNumberColored(fromNo, cx, ty, 17.0f, 0.55f, 0.95f, 1.0f);
					cx += hudNumberWidth(fromNo, 17.0f) + 5.0f;
					const char* nick = lanLobbyPeerNickname(r.fromId);
					if (nick != NULL && nick[0] != '\0') {
						menuDrawGlyph(nick, cx, ty, 16.0f, true);
						cx += menuGlyphWidth(nick, 16.0f) + 8.0f;
						hudSetAdditive(true);
					}
					else {
						hudSetAdditive(true);
						drawHudImage(pnumTex[fromNo - 1], cx, r.y + 10.0f, 18.0f);
						cx += hudWidth(pnumTex[fromNo - 1], 18.0f) + 8.0f;
					}
					drawHudImage("m_sig_at", cx, ty, 17.0f);
					cx += hudWidth("m_sig_at", 17.0f) + 2.0f;
					drawHudNumberColored(r.table + 1, cx, ty, 17.0f, 1.0f, 0.84f, 0.40f);
					cx += hudNumberWidth(r.table + 1, 17.0f) + 2.0f;
					drawHudImage("m_myinv_end", cx, ty, 17.0f);
					cx += hudWidth("m_myinv_end", 17.0f) + 5.0f;
					if (r.pub) drawHudImage("m_inv_public", cx, ty + 1.0f, 15.0f);

					// 右侧「接受」小按钮
					float bx = r.x + r.w - 78.0f, by = r.y + 6.0f, bw = 68.0f, bh = 28.0f;
					hudSetAdditive(false);
					hudDrawRect(bx, by, bw, bh, 0.16f, 0.52f, 0.30f, 0.95f);
					hudDrawRect(bx, by, bw, 2.0f, 0.55f, 0.95f, 0.65f, 0.95f);
					hudDrawRect(bx, by + bh - 2.0f, bw, 2.0f, 0.55f, 0.95f, 0.65f, 0.95f);
					hudSetAdditive(true);
					float ah = 16.0f;
					float aw = hudWidth("m_hall_accept", ah);
					drawHudImage("m_hall_accept", bx + (bw - aw) * 0.5f, by + (bh - ah) * 0.5f, ah);
				}
			}
		}

		// 右上角：远程联机房主信息（地址 + 6 位房间号一直显示，方便随时发给朋友）
		{
			if (showRemoteHostPanel) {
				float pw = 280.0f, ph = 80.0f;
				float px = VW - pw - 16.0f, py = 18.0f;
				hudSetAdditive(false);
				hudDrawRect(px, py, pw, ph, 0.04f, 0.08f, 0.11f, 0.82f);
				hudDrawRect(px, py, pw, 2.0f, 0.35f, 0.80f, 0.90f, 0.90f);
				hudDrawRect(px, py + ph - 2.0f, pw, 2.0f, 0.35f, 0.80f, 0.90f, 0.90f);
				hudDrawRect(px, py, 2.0f, ph, 0.35f, 0.80f, 0.90f, 0.90f);
				hudDrawRect(px + pw - 2.0f, py, 2.0f, ph, 0.35f, 0.80f, 0.90f, 0.90f);

				hudSetAdditive(true);
				float lh = 15.0f;
				drawHudImage("m_srv_code", px + 10.0f, py + 9.0f, lh);
				float cw = hudWidth("m_srv_code", lh);
				menuDrawGlyph(rc, px + 10.0f + cw + 8.0f, py + 5.0f, 24.0f, false);

				hudSetAdditive(true);
				float ah = 13.0f;
				float labW = hudWidth("m_srv_addr", ah);
				drawHudImage("m_srv_addr", px + 10.0f, py + 39.0f, ah);
				float avail = pw - 20.0f - labW - 6.0f;
				float addrH = ah;
				float addrW = menuGlyphWidth(pubAddr, addrH);
				if (addrW > avail && addrW > 1.0f) {
					addrH *= avail / addrW;
					addrW = menuGlyphWidth(pubAddr, addrH);
				}
				menuDrawGlyph(pubAddr, px + 10.0f + labW + 6.0f, py + 39.0f, addrH, true);

				hudSetAdditive(true);
				float tipH = 12.0f;
				float tipW = hudWidth("m_lobby_remote_tip", tipH);
				float tipAvail = pw - 20.0f;
				if (tipW > tipAvail && tipW > 1.0f) tipH *= tipAvail / tipW;
				drawHudImage("m_lobby_remote_tip", px + 10.0f, py + 60.0f, tipH);
			}
		}

		// ---- 馆名下面一行：优先显示发给我的邀请 / 等待接受 / 其他邀请信号 / 正在对局 ----
		uint32_t incFrom = 0;
		int incTable = -1;
		bool incItem = false;
		int incBo = 3;
		bool hasIncoming = lanLobbyIncomingInvite(&incFrom, &incTable, &incItem, &incBo);
		uint32_t sigFrom = 0, sigTarget = 0;
		int sigTable = -1;
		uint32_t ma = 0, mb = 0;
		int mTable = -1;
		if (lanLobbyConnecting()) {
			drawHudCenter("m_lan_conn", VW * 0.5f, statusY, 28.0f);
		}
		else if (lanLobbyPublicWait()) {
			// 公开邀请：我已经点了接受，等发起人确认选中我（多人同时点只会成一人）
			drawHudCenter("m_hall_wait_confirm", VW * 0.5f, statusY, 24.0f);
		}
		else if (hasIncoming) {
			float h = 25.0f;
			int fromNo = lanLobbyPlayerNo(incFrom);
			HudSeg segs[5] = {
				{ "m_sig_who", 0, 0, 0, 0 },
				{ NULL, fromNo, 1.0f, 0.84f, 0.40f },
				{ "m_sig_me_mid", 0, 0, 0, 0 },
				{ NULL, incTable + 1, 1.0f, 0.84f, 0.40f },
				{ "m_sig_me_end", 0, 0, 0, 0 }
			};
			drawSegLine(VW * 0.5f, statusY, h, segs, 5);
		}
		else if (lanLobbyActiveInvite(sigFrom, sigTable, sigTarget)) {
			if (sigFrom == lanLobbyMyId()) {
				float h = 24.0f;
				if (sigTarget == 0) {
					// 我发出的公开邀请：不点名，等任意空闲玩家接受
					HudSeg segs[3] = {
						{ "m_myinv_any_pre", 0, 0, 0, 0 },
						{ NULL, sigTable + 1, 1.0f, 0.84f, 0.40f },
						{ "m_myinv_end", 0, 0, 0, 0 }
					};
					drawSegLine(VW * 0.5f, statusY + 2.0f, 23.0f, segs, 3);
				}
				else {
					HudSeg segs[5] = {
						{ "m_myinv_pre", 0, 0, 0, 0 },
						{ NULL, lanLobbyPlayerNo(sigTarget), 0.55f, 0.95f, 1.0f },
						{ "m_myinv_mid", 0, 0, 0, 0 },
						{ NULL, sigTable + 1, 1.0f, 0.84f, 0.40f },
						{ "m_myinv_end", 0, 0, 0, 0 }
					};
					drawSegLine(VW * 0.5f, statusY + 2.0f, h, segs, 5);
				}
			}
			else {
				float h = 24.0f;
				if (sigTarget == 0) {
					HudSeg segs[5] = {
						{ "m_sig_who", 0, 0, 0, 0 },
						{ NULL, lanLobbyPlayerNo(sigFrom), 0.55f, 0.95f, 1.0f },
						{ "m_sig_at", 0, 0, 0, 0 },
						{ NULL, sigTable + 1, 1.0f, 0.84f, 0.40f },
						{ "m_sig_all_inv_end", 0, 0, 0, 0 }
					};
					drawSegLine(VW * 0.5f, statusY + 2.0f, h, segs, 5);
				}
				else {
					HudSeg segs[8] = {
						{ "m_sig_who", 0, 0, 0, 0 },
						{ NULL, lanLobbyPlayerNo(sigFrom), 0.55f, 0.95f, 1.0f },
						{ "m_sig_at", 0, 0, 0, 0 },
						{ NULL, sigTable + 1, 1.0f, 0.84f, 0.40f },
						{ "m_sig_inv_mid", 0, 0, 0, 0 },
						{ "m_sig_who", 0, 0, 0, 0 },
						{ NULL, lanLobbyPlayerNo(sigTarget), 0.55f, 0.95f, 1.0f },
						{ "m_sig_inv_end", 0, 0, 0, 0 }
					};
					drawSegLine(VW * 0.5f, statusY + 2.0f, h, segs, 8);
				}
			}
		}
		else if (lanLobbyActiveMatch(ma, mb, mTable)) {
			float h = 24.0f;
			HudSeg segs[8] = {
				{ "m_sig_who", 0, 0, 0, 0 },
				{ NULL, lanLobbyPlayerNo(ma), 0.55f, 0.95f, 1.0f },
				{ "m_match_and", 0, 0, 0, 0 },
				{ NULL, lanLobbyPlayerNo(mb), 0.80f, 0.70f, 1.0f },
				{ "m_sig_at", 0, 0, 0, 0 },
				{ NULL, mTable + 1, 1.0f, 0.84f, 0.40f },
				{ "m_match_sig_end", 0, 0, 0, 0 },
				{ NULL, -1, 0, 0, 0 }
			};
			drawSegLine(VW * 0.5f, statusY + 2.0f, h, segs, 7);
		}
		else if (lanLobbyPeerOnline()) {
			drawHudCenter("m_lan_peer_ok", VW * 0.5f, statusY, 24.0f);
		}
		else if (lanLobbyDirectWaiting()) {
			drawHudCenter("m_lan_direct_wait", VW * 0.5f, statusY, 19.0f);
		}
		else {
			drawHudCenter("m_lan_wait_peer", VW * 0.5f, statusY, 24.0f);
		}
		drawHudCenter("m_lan_hint", VW * 0.5f, VH - 46.0f, 20.0f);
	}
	else {
		drawHudCenter("m_hall_hint", VW * 0.5f, VH - 46.0f, 22.0f);
	}
	if (hallWalkHover() >= 0) {
		drawHudCenter("m_hall_pick", VW * 0.5f, lanLobbyActive() ? 102.0f : 82.0f, 32.0f);
	}
	hudEnd2D();
}

// ---------------------------------------------------------------------------
// 取当前鼠标位置并换算成帧缓冲像素坐标（和 cursorToFramebuffer 同一套换算）
// 参数：mx / my —— double&，写回换算后的帧缓冲坐标
// ---------------------------------------------------------------------------
static void getMouseFramebuffer(double& mx, double& my)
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
		int trailNodes = 8;						// 正常基准力度（1.00）：适中拖尾，不挡视野
		if (trailOn && (ball.lastHitter == 0 || ball.lastHitter == 1)) {
			const PlayerState& hs = (ball.lastHitter == 1) ? aiState : playerState;
			// 连续力度渐近 0.90~1.15 → 拖尾 6~14 颗：力度越大拖尾越长，球越好越显眼
			float p = hs.lastShotPower;
			if (p < 0.90f) p = 0.90f;
			if (p > 1.15f) p = 1.15f;
			trailNodes = 6 + (int)((p - 0.90f) / 0.25f * 8.0f + 0.5f);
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

	// 击球甜区不再在场景里画光圈，避免挡视野；只保留击球后的文字/拖尾反馈。

	// ---- 屏幕提示层 ----
	drawHud();

	// ---- 联机赛末「再来一局」的商量浮层（谁在等谁）----
	drawRematchOverlay(netRematchState(), netRematchTimer());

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
// 帮助
// ---------------------------------------------------------------------------
void printHelp()
{
	std::cout << "================ 乒乓对决 ================" << std::endl;
	std::cout << "【主菜单】  鼠标点「单机」→ 选 AI 强度（入门/简单/普通/困难）→ 开局" << std::endl;
	std::cout << "            「联机」→ 选择 局域网联机 / 远程联机；远程页点「创建房间」自动在后台启动中继与隧道" << std::endl;
	std::cout << "              IP 框：点一下就能打字（第一笔输入直接替换旧地址）" << std::endl;
	std::cout << "                      Backspace 逐位删，Delete 清空，回车连接" << std::endl;
	std::cout << "              端口固定 45678，两端必须在同一个局域网；连上后按 Enter 开局" << std::endl;
	std::cout << "            「设置」里调音量、相机灵敏度、窗口/全屏、分辨率、帧率上限" << std::endl;
	std::cout << "            Enter 回到球馆 / 菜单里回车进球馆，Esc 主菜单退出程序（子页返回）" << std::endl;
	std::cout << "【自由浏览】鼠标左/右键拖动 → 旋转视角；滚轮 → 缩放" << std::endl;
	std::cout << "            u/U 左右环绕，i/I 抬高降低，o/O 拉近拉远" << std::endl;
	std::cout << "            空格 复位视角，F12 保存截图，Esc 退出（比赛中 Esc 只回主菜单）" << std::endl;
	std::cout << "【比赛】    Tab 返回球馆；单机对局点右上角「暂停」可继续 / 结束对局回球馆 / 返回菜单" << std::endl;
	std::cout << "            W/A/S/D 移动小人（比赛里视角固定，不再用鼠标拖）" << std::endl;
	std::cout << "            J / K / L = 击球：按下立刻打向左侧 / 中间 / 右侧（轮到自己发球时也是按下就发）" << std::endl;
	std::cout << "            单机对局中右上角有「暂停」按钮（继续游戏 / 结束对局回球馆 / 返回菜单）" << std::endl;
	std::cout << "            Tab = 返回球馆；Esc = 通用退出键，逐级退出：对局→球馆→主菜单→退出游戏；单机对局按 P 暂停 / 继续" << std::endl;
	std::cout << "            击球方式不用选：低于台面的球自动放高球，来球够高自动扣杀，其余正常击球" << std::endl;
	std::cout << "            按下时机连续决定力度（90%~115%）：越准越有力，太早 / 太晚只是变弱，不会把正常击球变成高球" << std::endl;
	std::cout << "            屏幕底部有固定的「J 左 · K 中 · L 右」指示条，随时对照" << std::endl;
	std::cout << "            猜球定发球：随机一人把球藏到球台下左边/右边（J 放左 / L 放右），另一人猜（J 猜左 / L 猜右）；空格 = 释放手上的道具" << std::endl;
	std::cout << "            道具赛选道具：三张卡片轮流选（J/K/L 或点击卡片，选过的卡会变灰并标明归属），双方都选完后开下一局" << std::endl;
	std::cout << "【球馆】    WASD 走动，拖动鼠标转视角；走近球台后球台亮起，按 空格 开局（点球台也行）" << std::endl;
	std::cout << "【联机大厅】主菜单点「联机对战」→ 选「局域网联机」或「远程联机」；建房/加入后直接进入球馆大厅（最多 6 人）" << std::endl;
	std::cout << "            左上角显示「房间人数 N / 6」+ 玩家列表（编号 / 昵称，外观页可起昵称），下面直接列出可接受的邀请，点「接受」即可" << std::endl;
	std::cout << "            开局都在球台面板里设置（面板顶部写明几号球台）：模式（经典/道具）、赛制（BO1/3/5/7）；和 AI 对练 / 邀请按钮同一行居中" << std::endl;
	std::cout << "            邀请对象可选「任意玩家」（公开邀请，任何空闲玩家都能接）或指定某位玩家；发出后 HUD 会提示，左上邀请列表点接受 → 开局" << std::endl;
	std::cout << "            对局中 Esc / Tab = 回球馆（仍在原房间），可重新选台改模式 / 赛制再开；大厅里 Esc = 离开房间回主菜单" << std::endl;
	std::cout << "            对局右上角显示网络信号（远程看中继延迟，局域网看 UDP 延迟）" << std::endl;
	std::cout << "            大厅走 UDP 45682（广播 + 可单播直连），打球走 UDP 45678；跨网段直连需允许 Windows 防火墙" << std::endl;
	std::cout << "            F1 显示/隐藏「击球范围盒」（拍面前方的长方体判定区）" << std::endl;
	std::cout << "【相机调试】比赛中按住 Shift：↑↓ 调前后、←→ 调左右、W/S 调上下" << std::endl;
	std::cout << "            每按一次都会打印「相机相对人物的偏移」，Backspace 复位" << std::endl;
	std::cout << "【音效】    击球「啪」、球落台、脚步、回合开始提示音" << std::endl;
	std::cout << "【联机】    主菜单「联机对战」→ 先选「局域网联机」或「远程联机」" << std::endl;
	std::cout << "            局域网：自动发现同网段队友，或填对方 IP 直连（UDP 45682）" << std::endl;
	std::cout << "            远程：房主在游戏内点「创建房间」，自动后台启动中继 + cpolar 隧道并直接进球馆；" << std::endl;
	std::cout << "            房主建房进入球馆后，球馆右上角常驻显示「联机地址 + 6 位房间号」，把这两项发给朋友即可；客机填地址 + 房间号进房即进球馆" << std::endl;
	std::cout << "            客机填服务器地址 + 6 位房间号进房即进球馆，流程与局域网完全一致；最多 6 人，开局中也能加入" << std::endl;
	std::cout << "            本机未安装 Python / cpolar 或未配置 cpolar authtoken 时，「创建房间」会禁用" << std::endl;
	std::cout << "            对局中 Esc / Tab 回球馆（保留房间连接），可重新选台设模式；不再用 Enter 单边重赛" << std::endl;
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

// ---------------------------------------------------------------------------
// 单机对局中 / 结算时退出对局：直接回球馆继续走动（不是回主菜单）
// 参数：无
// 说明：暂停浮层的「结束对局」、对局中的 Tab / Esc 都走这里：
//       解除暂停 → 清掉按住型按键 → 停脚步循环 → hallWalkEnter()（藏比赛场地、
//       放回馆内角色、切回 GS_HALL）；下一场开局时 matchStart() 会重新重置比赛状态。
// ---------------------------------------------------------------------------
static void singleMatchReturnToHall()
{
	pauseResume();
	clearKeyStates();
	audioLoop("step", 0.0f);
	hallWalkEnter();
	std::cout << "[提示] 已结束对局，返回球馆" << std::endl;
}

// 窗口焦点变化：失去焦点时清空按键，免得按键卡在「按下」状态
static void focus_callback(GLFWwindow* window, int focused)
{
	if (!focused) clearKeyStates();
}

// ---------------------------------------------------------------------------
// 键盘回调
// ---------------------------------------------------------------------------
// 按下时机 → 联机同步用的时机编码（0 甜 / 1 正常偏早 / 2 正常偏晚 / 3 勉强偏早 / 4 勉强偏晚）
static int timingCodeFor(float offset, bool valid)
{
	if (!valid) return 3;
	float a = fabsf(offset);
	if (a <= SHOT_SWEET_WINDOW) return 0;
	if (a <= SHOT_NORMAL_WINDOW) return (offset >= 0.0f) ? 1 : 2;
	return (offset >= 0.0f) ? 3 : 4;
}

// ---------------------------------------------------------------------------
// 道具赛卡片选道具：本机点选 / 按键选走一张卡（联机客机把选择报给主机）
// 参数：zone —— int，0 左卡 / 1 中卡 / 2 右卡
// 说明：只有轮到自己选、且这张卡还没被选走时才生效；联机时由主机统一判定与广播。
// ---------------------------------------------------------------------------
static void pickCardNow(int zone)
{
	if (gameState != GS_PLAYING || match.pickPhase != 1) return;
	int ls = netInMatch() ? netLocalPlaySide() : 0;
	if (ls < 0 || ls != match.pickTurn) return;
	if (itemPickZoneOwner(zone) >= 0) return;
	if (netInMatch() && !netIsHost()) {
		netPushServe(zone, 1);				// 客机：选择随输入帧发给主机
		audioPlay("bounce", 0.55f);
	}
	else {
		itemPickChoose(ls, zone);
	}
}

// ---------------------------------------------------------------------------
// 开局猜球：本机选左/右卡（按键或鼠标点击都走这里）
// 参数：choice —— int，0 = 左卡 / 1 = 右卡
// 说明：藏球方先选球藏哪边，猜球方再猜哪边；联机客机把选择报给主机判定。
// ---------------------------------------------------------------------------
static void coinCardNow(int choice)
{
	if (gameState != GS_PLAYING) return;
	if (match.coinPhase != 1 && match.coinPhase != 2) return;
	int ls = netInMatch() ? netLocalPlaySide() : 0;
	if (ls < 0) return;
	bool myTurn = (match.coinPhase == 1) ? (ls == match.coinHider) : (ls == match.coinGuesser);
	if (!myTurn) return;
	int zone = (choice == 0) ? 0 : 2;
	if (netInMatch() && !netIsHost()) netPushServe(zone, 1);	// 客机把选择报给主机
	else coinAction(ls, choice);
}

// ---------------------------------------------------------------------------
// 键盘击球 / 发球（J / K / L = 打向左侧 / 中间 / 右侧）
// 参数：zone —— int，0 左（J）/ 1 中（K）/ 2 右（L）
// 返回值：无
// 说明：按下就立刻挥拍，不需要蓄力，也不等松开。
//       按下时机只决定击球质量：越靠近最佳时机力度越大，在渐近 0.90~1.15 之间连续变化（不再分档）；
//       偏早球偏短，偏晚球偏长，时机越差左右/纵深误差也越大。
//       落点直接由按的键决定；击球方式（高球 / 正常 / 扣杀）按来球高度自动选。
//       轮到本地发球时这一下是发球（同样的 J / K / L 定落点）；道具赛选卡片时 J/K/L = 左/中/右卡；
//       猜球时 J = 左、L = 右。
//       单机：永远打近端（0）；联机：我在哪一侧就控制哪一侧，观战（-1）不参与。
//       客机与原来一样：本地先演这一拍（不等一个来回的快照），同时把按键报给主机。
// ---------------------------------------------------------------------------
static void keyboardHitNow(int zone)
{
	if (gameState != GS_PLAYING) return;
	int ls = netInMatch() ? netLocalPlaySide() : 0;
	if (ls < 0) return;
	if (match.pointPause > 0.0f) return;

	// 道具赛卡片选道具阶段：J/K/L 选左/中/右卡
	if (match.pickPhase == 1) {
		pickCardNow(zone);
		return;
	}

	// 猜球阶段：J（左）= 选左边 / L（右）= 选右边（藏球方选放哪边，猜球方猜哪边）
	if (match.coinPhase == 1 || match.coinPhase == 2) {
		if (zone == 1) return;			// K 不参与
		coinCardNow((zone == 0) ? 0 : 1);
		return;
	}
	bool guest = netInMatch() && !netIsHost();

	// 轮到自己发球：球在手里，按下立刻发球（发球不判甜区，默认中档）
	if (match.serveSide == ls && ball.held && !ball.active) {
		tutorialServeZone(zone);					// 教程第 2 / 3 步：记下这一发选的是哪块
		if (guest) netPushServe(zone, 1);
		sideServe(ls, zone, 1);
		return;
	}

	// 教程第 4 步：球停着等击球；还没走到球跟前时这一下被教程吃掉，不空挥
	if (tutorialHitZone(zone)) return;

	// 教程里保持原来的即时击球，不把甜区判定带进教学
	if (tutorialActive()) {
		int act = autoSwingActionForCurrentBall(ls);
		if (guest) netPushSwing(1, zone, act, 0);
		sideSwingAuto(ls, zone);
		return;
	}

	// 按下时机：matchSweetTimeLeft 正 = 球还没进判定盒（偏早），负 = 已经进盒多久（偏晚）
	bool valid = false;
	float sweetLeft = matchSweetTimeLeft(ls, valid);
	float offset = 0.0f;
	int timingCode = 1;
	if (valid) {
		offset = sweetLeft;
		timingCode = timingCodeFor(offset, true);
	}
	else if (ball.active && !ball.held && ball.lastHitter != ls) {
		offset = 0.22f;				// 来球还太远就按 → 明显偏早
		timingCode = 3;
	}
	else {
		offset = 0.0f;				// 没来球纯空挥
		timingCode = 1;
	}

	int act = autoSwingActionForCurrentBall(ls);	// 报给主机的动作编号与本地自动选动作保持同一套判定
	if (guest) netPushSwing(1, zone, act, timingCode);
	sideSwingAutoTiered(ls, zone, 1, offset);
}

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

	// ---- 单机对局暂停浮层：P 继续游戏；Esc / Tab = 结束对局回球馆；其它按键一律吃掉 ----
	if (pauseActive()) {
		if (key == GLFW_KEY_P) {
			pauseResume();
			clearKeyStates();
			audioPlay("bounce", 0.45f);
			std::cout << "[提示] 继续比赛" << std::endl;
			return;
		}
		if (key == GLFW_KEY_ESCAPE || key == GLFW_KEY_TAB) singleMatchReturnToHall();
		return;
	}

	// ---- 单机对局中按 P：暂停 / 继续（与右上角「暂停」按钮一致；联机与教程不可用）----
	if (key == GLFW_KEY_P && gameState == GS_PLAYING && !netInMatch() && !tutorialActive()) {
		pauseEnter();
		clearKeyStates();
		audioPlay("bounce", 0.45f);
		std::cout << "[提示] 已暂停" << std::endl;
		return;
	}

	// ---- 球馆模式（GS_HALL）：面板优先，其次选台 / Esc 回主菜单 ----
	if (gameState == GS_HALL) {
		if (menuPageOpen()) {
			menuKey(key);			// 面板开着：Tab/Esc 返回馆里、Enter 按当前选择开局都由菜单处理
			return;
		}
		if (key == GLFW_KEY_ESCAPE) {
			if (lanLobbyActive()) {
				// 联机大厅里：正发着对战邀请 → Esc 先取消邀请；否则退出大厅回主菜单
				if (lanLobbyMyInviteTable() >= 0) {
					lanLobbyCancelInvite();
					audioPlay("bounce", 0.4f);
					return;
				}
				lanLobbyLeave();
			}
			menuOpen();				// Esc：回主菜单
			return;
		}
		if (key == GLFW_KEY_SPACE) {
			// 空格：走近了哪张球台就选哪张（靠近时球台会高亮），弹出「对战设置」面板；
			// 鼠标正指着的球台也认（手不用离开鼠标）
			int t = hallWalkNearTable();
			if (t < 0) t = hallWalkPickAtMouse();
			if (t < 0) t = hallWalkHover();
			if (t >= 0) {
				// 联机大厅里：收到邀请也先打开球台面板，让按钮明确显示「接受邀请」，不再直接开局
				audioPlay("bounce", 0.5f);
				menuOpenForTable(t);
			}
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
		// 菜单里不再用 Q 退出：Q 紧挨着 WASD，误触就闪退太吓人；退出只认 Esc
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

	// ---- 击球 / 发球：J / K / L = 打向左侧 / 中间 / 右侧（发球同理）----
	// 按下立刻挥拍，不需要蓄力；按下时机决定甜区档位（甜区重档 / 正常中档 / 勉强轻档）。
	// 猜球 / 新手教程照旧走即时击球。
	if (gameState == GS_PLAYING
		&& (key == GLFW_KEY_J || key == GLFW_KEY_K || key == GLFW_KEY_L)) {
		int zone = (key == GLFW_KEY_J) ? 0 : ((key == GLFW_KEY_L) ? 2 : 1);
		keyboardHitNow(zone);
		return;
	}

	// 鼠标在比赛里不再参与击球：走位 WASD，击球 J / K / L，功能键 Enter / Tab / F1 / F2 / F12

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
		if (lanLobbyActive()) break;					// 球馆模式：结束/练球后按 Esc/Tab 回球馆，不在这里单机重开
		matchStart();								// 单机：重开一局
		break;

	case GLFW_KEY_TAB:								// 对局中：返回球馆
		if (lanLobbyActive()) {						// 联机大厅里：Tab = 回球馆大厅（AI 练球 / 联机对局都回得去，大厅不掉线）
			lanLobbyReturnToHall();
			std::cout << "[联机大厅] 已回到联机大厅球馆" << std::endl;
			break;
		}
		if (!netInMatch()) {						// 单机对局：直接结束对局回球馆
			singleMatchReturnToHall();
			break;
		}
		menuOpen();
		std::cout << "[提示] 已回到主菜单（Enter 或点「单机」重开一局）" << std::endl;
		break;

	case GLFW_KEY_ESCAPE:
		// 联机里正等对面点头：Esc 只收回请求，不退出游戏
		if (netInMatch() && netRematchState() == 1) {
			netRematchCancel();
			break;
		}
		// 联机大厅里（和 AI 练球 / 联机对局）：Esc = 离开这一场，回联机大厅球馆（对方会收到离开通知）
		if (lanLobbyActive()) {
			lanLobbyReturnToHall();
			std::cout << "[联机大厅] 已回到联机大厅球馆" << std::endl;
			break;
		}
		// 单机对局：Esc = 通用退出键的一级，直接结束对局回球馆（球馆里再按 = 回主菜单，主菜单再按 = 退出游戏）
		if (!netInMatch()) {
			singleMatchReturnToHall();
			break;
		}
		// 旧版联机（非大厅）：Esc 回主菜单，不直接关程序
		menuOpen();
		std::cout << "[提示] 已回到主菜单（要退出请再按一次 Esc）" << std::endl;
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
// 鼠标：只负责界面点击 / 球馆与观战拖动看视角；比赛里击球全走键盘 J / K / L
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
// 鼠标按键
// ---------------------------------------------------------------------------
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
			// 左上角可点击的邀请列表：点一下就接受，不用跑回球台
			if (button == GLFW_MOUSE_BUTTON_LEFT && hallHudClickInvite(mx, my)) {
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

	// ---- 单机 / 联机对局（GS_PLAYING / GS_OVER）----
	// 单机对局：鼠标只用来点右上角「暂停」按钮和暂停浮层上的三个按钮，不参与击球；
	// 联机对局：没有暂停，只有观战（多人房里坐在椅子上）还能按住拖动绕球桌看。
	if (gameState == GS_PLAYING || gameState == GS_OVER) {
		double rx = 0.0, ry = 0.0;
		glfwGetCursorPos(window, &rx, &ry);
		double mx = rx, my = ry;
		cursorToFramebuffer(window, mx, my);

		// 开局猜球：左键点左/右卡片 = 选那一边（藏球 / 猜球都能点）
		if (button == GLFW_MOUSE_BUTTON_LEFT && action == GLFW_PRESS && gameState == GS_PLAYING
			&& (match.coinPhase == 1 || match.coinPhase == 2) && !pauseActive()) {
			int card = coinHudHitCard((float)mx, (float)my);
			if (card >= 0) {
				coinCardNow(card);
				return;
			}
		}

		// 道具赛卡片选道具：左键点中亮着的卡片 = 选走它（不需要拖视角）
		if (button == GLFW_MOUSE_BUTTON_LEFT && action == GLFW_PRESS && gameState == GS_PLAYING
			&& match.pickPhase == 1 && !pauseActive()) {
			int card = itemPickHitCard((float)mx, (float)my);
			if (card >= 0) {
				pickCardNow(card);
				return;
			}
		}

		if (button == GLFW_MOUSE_BUTTON_LEFT && action == GLFW_PRESS && !netInMatch() && !tutorialActive()) {
			if (pauseActive()) {
				int r = pauseClick(mx, my);
				if (r == 1) {				// 继续游戏
					pauseResume();
					clearKeyStates();
					audioPlay("bounce", 0.45f);
					std::cout << "[提示] 继续比赛" << std::endl;
				}
				else if (r == 2) {			// 结束对局：回球馆
					pauseResume();
					singleMatchReturnToHall();
				}
				else if (r == 3) {			// 返回菜单：回主菜单
					pauseResume();
					menuOpen();
					std::cout << "[提示] 已返回主菜单" << std::endl;
				}
				return;
			}
			if (gameState == GS_PLAYING && pauseButtonHit(mx, my)) {
				pauseEnter();
				clearKeyStates();			// 清掉按住型按键，免得暂停时按着的 WASD 松在别处
				audioPlay("bounce", 0.45f);
				std::cout << "[提示] 已暂停" << std::endl;
				return;
			}
		}
		if (pauseActive()) return;

		if (netInMatch() && !netAmPlaying()) {
			if (button == GLFW_MOUSE_BUTTON_LEFT || button == GLFW_MOUSE_BUTTON_RIGHT) {
				dragging = (action == GLFW_PRESS);
				if (action == GLFW_PRESS) glfwGetCursorPos(window, &lastMouseX, &lastMouseY);
			}
		}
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
	// 每帧都记下鼠标（帧缓冲坐标）：馆内悬停高亮靠它
	{
		double mx = x, my = y;
		cursorToFramebuffer(window, mx, my);
		hallWalkSetMouse(mx, my);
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
		// 自己在场上：比赛视角固定，鼠标不再用来瞄准 / 击球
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

	// 比赛里滚轮不再击球 / 缩放 / 调视角（击球全走 J / K / L）
	if (gameState == GS_PLAYING || gameState == GS_OVER) return;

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
	bool lanEnterPreview = false;	// --lan-enter：自检直接进联机大厅（广播自动发现）
	bool lanDirectPreview = false;	// --lan-direct IP：自检直接进联机大厅并单播直连该 IP
	std::string lanDirectIP;
	bool srvHostTest = false;		// --srvhost-test：自检游戏内启动中继 + cpolar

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
		if (a == "--menu" && i + 1 < argc) {		// 出图用：0 主页 / 1 难度 / 2 设置 / 3 联机 / 4 外观 / 5 远程页 / 6 联机大厅入口 / 7 联机选择页
			int p = atoi(argv[i + 1]);
			if (p < 0) p = 0;
			if (p > 7) p = 7;
			menuPage = (MenuPage)(p + 1);			// MP_NONE=0，所以 +1 对上 MP_MAIN
			autoMode = true;
		}
		if (a == "--srvpage") {				// 一键开房脚本带这个参数：直接进「远程联机」页
			menuPage = MP_NET;
			menuNetTab(1);
		}
		if (a == "--srvhost-test") {		// 自检：进远程页并直接触发游戏内开房
			autoMode = true;
			menuPage = MP_NET;
			menuNetTab(1);
			srvHostTest = true;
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
		// 联机大厅自检：直接进大厅（--lan-enter）或带对方 IP 直连（--lan-direct IP）
		if (a == "--lan-enter") { lanEnterPreview = true; autoMode = true; menuPage = MP_NONE; }
		if (a == "--lan-direct" && i + 1 < argc) {
			lanDirectPreview = true;
			lanDirectIP = argv[i + 1];
			autoMode = true;
			menuPage = MP_NONE;
			i++;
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
	if (srvHostTest) {
		std::cout << "[自检] 游戏内开房环境：" << (serverHostConfigured() ? "已配置" : serverHostConfigError()) << std::endl;
		serverHostBegin();
	}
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
	if (lanEnterPreview || lanDirectPreview) {
		if (lanDirectPreview) lanLobbyEnterWithIP(lanDirectIP.c_str());
		else                  lanLobbyEnter();
		if (AUTO_MODE_FRAMES == 30) AUTO_MODE_FRAMES = 150;
	}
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
	else if (!tutorialSeen() && !autoMode && !autoGame && netAutoArgs == 0 && !netAutoBot && menuPage == MP_MAIN) {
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

		if (srvHostTest) {
			static int lastHostState = -1;
			int hs = serverHostState();
			if (hs != lastHostState) {
				lastHostState = hs;
				std::cout << "[自检] ServerHost 状态=" << hs;
				if (hs == 3) std::cout << " 地址=" << serverHostAddr();
				if (hs == 4) std::cout << " 错误=" << serverHostError();
				std::cout << std::endl;
			}
		}

		// ---- 联机：菜单里也要轮询（握手、收开局通知都靠它）----
		netPoll(dt);
		serverHostPump();				// 远程房主：进了等待页/球馆后也继续推进后台中继与隧道

		// ---- 远程联机：房间一建好 / 一进房就立刻进和局域网一样的球馆大厅，不等第二个人 ----
		if (gameState == GS_MENU && menuPage == MP_SERVER && netRelayRoomOpen()) {
			if (lanLobbyEnterRemote()) {
				audioPlay("bounce", 0.5f);
				std::cout << "[远程联机] 已进入球馆大厅（可等人加入，也可先选球台）" << std::endl;
			}
		}

		// ---- 联机大厅：收发广播、推进邀请/握手（不管在球馆还是练球都在跑）----
		lanLobbyUpdate(dt);

		// ---- 联机大厅：双方接受邀请（局域网握手完成）→ 对齐球台并同时开局 ----
		if (lanLobbyActive()) {
			LobbyStartInfo startInfo;
			if (!netInMatch() && lanLobbyTakeStart(startInfo)) {
				hallWalkBeginMatch(startInfo.table);		// 藏馆内角色、放出比赛场地、球馆平移到约定球台
				menuPage = MP_NONE;
				if (startInfo.remote) {
					// 远程球馆：任意两人开打，物理主机不一定是房主 0 号位
					netBeginLobbyMatch(startInfo.itemMode ? 1 : 0, startInfo.bo,
						startInfo.authoritySlot, startInfo.opponentSlot, startInfo.matchId);
				}
				else {
					netSetLanMatchConfig(startInfo.itemMode, startInfo.bo, startInfo.matchId);
					netBeginMatchNow();					// 局域网：主机算物理发快照，客机发按键收快照
				}
				lanLobbyOnMatchStarted(startInfo.table);
				audioPlay("round", 0.8f);
				std::cout << "[联机大厅] 联机对局开始：" << startInfo.table << " 号球台（"
					<< (startInfo.itemMode ? "道具赛" : "经典模式") << "，BO" << startInfo.bo << "）" << std::endl;
			}
		}

		// ---- 对局里对手退出 / 掉线：大厅模式下回球馆（房间继续），不在大厅时才回主菜单 ----
		if (netTakePeerGone()) {
			if (lanLobbyActive()) {
				if (lanLobbyRemote()) {
					if (!netRelayRoomOpen()) {
						lanLobbyLeave();
						menuOpen();
						menuShowNotice("m_rm_back", 4.5f);
						std::cout << "[远程联机] 房间连接已断开，回到主菜单" << std::endl;
					}
					else {
						lanLobbyReturnToHall();
						std::cout << "[远程联机] 对手已离开对局，回到球馆大厅（房间继续）" << std::endl;
					}
				}
				else {
					lanLobbyReturnToHall();
					std::cout << "[联机大厅] 对手已离开对局，回到联机大厅球馆" << std::endl;
				}
			}
			else {
				netShutdown();
				serverHostShutdown();
				menuOpen();
				menuShowNotice("m_rm_back", 4.5f);
				std::cout << "[联机] 对方已离开，回到主菜单" << std::endl;
			}
		}

		// 远程大厅里连接断了（房主解散房间 / 中继断开）：别把人困在空球馆里
		if (lanLobbyActive() && lanLobbyRemote() && !netRelayRoomOpen()) {
			lanLobbyLeave();
			menuOpen();
			menuShowNotice("m_rm_back", 4.5f);
			std::cout << "[远程联机] 房间连接已断开，回到主菜单" << std::endl;
		}

		// ---- 自动联机大厅自检（无键鼠注入，仅用真实大厅 API 驱动流程；由环境变量打开）----
		// LT_ROLE=host|guest|watch  LT_TARGET_NO=N  LT_RETURN_ROUND=N  LT_EXIT=秒  LT_TABLE=N
		if (getenv("LT_ROLE") != NULL) {
			static double ltStart = glfwGetTime();
			static bool ltWasMatch = false;
			static int ltMatches = 0;
			static double ltNextTry = 0.0;
			static double ltAcceptAt = -1.0;
			static double ltReturnAt = -1.0;
			static double ltWatchLog = 0.0;
			static bool ltInited = false;
			double ltInviteAt = 0.0;
			if (const char* ia = getenv("LT_INVITE_AT")) ltInviteAt = atof(ia);
			if (!ltInited) {
				ltInited = true;
				if (const char* nn = getenv("LT_NICK")) lanLobbySetNickname(nn);
				if (const char* av = getenv("LT_AVATAR")) {
					int a = atoi(av);
					if (a >= 0 && a < 8) lookLocal.avatar = a;
				}
			}
			double ltNow = glfwGetTime() - ltStart;
			static bool ltOpenedPanel = false;
			if (getenv("LT_OPEN_PANEL") && !ltOpenedPanel && gameState == GS_HALL && lanLobbyActive()
				&& !menuPageOpen() && ltNow > 1.5) {
				ltOpenedPanel = true;
				int pt = 2;
				if (const char* tb = getenv("LT_TABLE")) pt = atoi(tb);
				menuOpenForTable(pt);
			}
			const char* ltRole = getenv("LT_ROLE");
			static bool ltShotDone = false;
			if (const char* sp = getenv("LT_SHOT")) {
				double shotAt = 3.0;
				if (const char* sa = getenv("LT_SHOT_AT")) shotAt = atof(sa);
				if (!ltShotDone && ltNow >= shotAt) {
					ltShotDone = true;
					saveScreenshotBMP(sp, WIDTH, HEIGHT);
					std::cout << "[LT] shot saved: " << sp << std::endl;
				}
			}
			// 自检：道具卡片选道具阶段替本机点一张卡（LT_PICK=0/1/2）
			if (const char* lp = getenv("LT_PICK")) {
				static bool ltPickDone = false;
				if (!ltPickDone && match.pickPhase == 1 && ltNow > 0.5 && match.pickTurn == 0) {
					ltPickDone = true;
					int z = atoi(lp);
					itemPickChoose(0, z);
				}
			}

			if (const char* ex = getenv("LT_EXIT")) {
				double lim = atof(ex);
				if (lim > 0.0 && ltNow >= lim) glfwSetWindowShouldClose(window, 1);
			}

			if (netInMatch()) {
				if (!ltWasMatch) {
					ltWasMatch = true;
					ltMatches++;
					ltNextTry = 0.0;
					std::cout << "[LT] match start #" << ltMatches
						<< " matchId=" << netMatchId() << " host=" << (netIsMatchHost() ? 1 : 0)
						<< " room=" << lanLobbyRoomCount() << std::endl;
				}
				else if (ltReturnAt < 0.0 && ltRole != NULL && strcmp(ltRole, "watch") != 0) {
					const char* rr = getenv("LT_RETURN_ROUND");
					int wantRound = (rr != NULL) ? atoi(rr) : 0;
					if (wantRound == ltMatches) ltReturnAt = ltNow + 4.5;
				}
				if (ltReturnAt > 0.0 && ltNow >= ltReturnAt) {
					ltReturnAt = -1.0;
					std::cout << "[LT] call lanLobbyReturnToHall at t=" << ltNow << std::endl;
					lanLobbyReturnToHall();
					ltNextTry = ltNow + 3.0;
				}
			}
			else if (ltWasMatch) {
				ltWasMatch = false;
				ltReturnAt = -1.0;
				std::cout << "[LT] back to hall state=" << (int)gameState << " netInMatch=" << (netInMatch() ? 1 : 0)
					<< " lobbyActive=" << (lanLobbyActive() ? 1 : 0) << " room=" << lanLobbyRoomCount()
					<< " peers=" << lanLobbyPeerCount() << std::endl;
			}

			if (ltRole != NULL && strcmp(ltRole, "host") == 0) {
				if (gameState == GS_HALL && lanLobbyActive() && !netInMatch() && !lanLobbyConnecting()
					&& lanLobbyMyInviteTable() < 0 && ltMatches < 2 && ltNow >= ltNextTry && ltNow >= ltInviteAt) {
					int targetNo = 2;
					if (const char* tn = getenv("LT_TARGET_NO")) targetNo = atoi(tn);
					bool pub = (getenv("LT_PUBLIC") != NULL);
					uint32_t targetId = 0;
					bool anyIdle = false;
					for (int i = 0; i < 5; i++) {
						uint32_t pid = 0;
						glm::vec3 pos(0.0f), body(0.0f);
						float yaw = 0.0f;
						bool busy = false, ai = false;
						int bt = -1;
						if (!lanLobbyPeerAt(i, pid, pos, yaw, body, busy, bt, ai)) break;
						if (busy) continue;
						anyIdle = true;
						if (!pub && (targetNo <= 0 || lanLobbyPlayerNo(pid) == targetNo)) { targetId = pid; break; }
					}
					if (pub) targetId = 0;		// 公开邀请：不指定任何人，谁先接受谁打
					if (pub ? anyIdle : (targetId != 0)) {
						int table = 2;
						if (const char* tb = getenv("LT_TABLE")) table = atoi(tb);
						bool item = (ltMatches >= 1);
						int bo = (ltMatches >= 1) ? 5 : 3;
						if (lanLobbyInvite(table, targetId, item, bo)) {
							std::cout << "[LT] host invited " << (pub ? "ANY(public)" : "target")
								<< (pub ? "" : (" p" + std::to_string(targetNo)).c_str())
								<< " table=" << table
								<< " item=" << (item ? 1 : 0) << " bo=" << bo << " t=" << ltNow << std::endl;
							ltNextTry = ltNow + 2.0;
						}
						else {
							ltNextTry = ltNow + 0.5;
						}
					}
				}
			}
			else if (ltRole != NULL && strcmp(ltRole, "guest") == 0) {
				uint32_t incFrom = 0;
				int incTable = -1;
				bool incItem = false;
				int incBo = 3;
				if (gameState == GS_HALL && lanLobbyActive() && !netInMatch()
					&& lanLobbyIncomingInvite(&incFrom, &incTable, &incItem, &incBo)) {
					if (ltAcceptAt < 0.0) {
						ltAcceptAt = ltNow + 0.6;
						std::cout << "[LT] guest sees invite from p" << lanLobbyPlayerNo(incFrom)
							<< " nick=" << lanLobbyPeerNickname(incFrom)
							<< " avatar=" << lanLobbyPeerAvatar(incFrom)
							<< " table=" << incTable << " item=" << (incItem ? 1 : 0) << " bo=" << incBo << std::endl;
					}
					else if (ltNow >= ltAcceptAt) {
						ltAcceptAt = -1.0;
						bool ok = (getenv("LT_ACCEPT_FROM") != NULL)
							? lanLobbyAcceptFrom(incFrom, -1) : lanLobbyAccept(-1);
						std::cout << "[LT] guest accept=" << (ok ? 1 : 0) << " publicWait=" << (lanLobbyPublicWait() ? 1 : 0)
							<< " t=" << ltNow << std::endl;
					}
				}
				else {
					ltAcceptAt = -1.0;
				}
			}
			else if (ltRole != NULL && strcmp(ltRole, "watch") == 0) {
				if (ltNow >= ltWatchLog) {
					ltWatchLog = ltNow + 2.0;
					uint32_t a = 0, b = 0;
					int tb = -1;
					bool am = lanLobbyActiveMatch(a, b, tb);
					uint32_t inf = 0, tgt = 0;
					int itb = -1;
					bool ai2 = lanLobbyActiveInvite(inf, itb, tgt);
					std::cout << "[LT] watch t=" << ltNow << " state=" << (int)gameState
						<< " room=" << lanLobbyRoomCount() << " peers=" << lanLobbyPeerCount()
						<< " activeMatch=" << (am ? 1 : 0) << (am ? (" table=" + std::to_string(tb)).c_str() : "")
						<< " activeInv=" << (ai2 ? 1 : 0) << std::endl;
				}
			}
		}

		// 自检：人数凑够之后自动开局（不用手动按 Enter）
		// 只有房主该做这件事；--netneed N 可以把「凑够」的门槛提高到 3、4（测多人轮换）
		if (netAutoBot && netReady() && !netInMatch() && netIsHost() && netRoomMemberCount() >= netAutoNeed && !lanLobbyActive()) {
			netRequestStart();
		}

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

		// ---- 自检：自动发球 + 自动接球（走的是同一套 tryHitAt 接口）----
		if (autoGame && gameState == GS_PLAYING && !pauseActive()) {
			// 自检：手上有道具就立刻放掉，用来验证「效果管 2 个得分回合」
			if (itemPickPhase() == 0 && itemHeldName()[0] != '\0') playerUseItem();
			if (match.serveSide == 0 && !ball.active && match.pointPause <= 0.0f && !noAutoServe) {
				autoServeDelay -= dt;
				if (autoServeDelay <= 0.0f) {
					// 教程第 2 步要求三个落点各发一球：自检把落点依次切到左 / 中 / 右（等同按 J / K / L），
					// 走真实按键同一条路（tutorialServeZone + sideServe），教程才能记下这一球是哪个落点
					static int autoServeZone = 0;
					int az = autoServeZone % 3;
					tutorialServeZone(az);
					sideServe(0, az);
					autoServeZone++;
					autoServeDelay = 0.6f;
				}
			}
			// 自检专用：教程里球被冻住（第 4 步接球练习 / 第 6 步实战），
			// 下面那段走位会把人带到球边；这里等「站到位、球在判定框里」再按 J / K / L。
			// 第 4 步要求 J（左）/ K（中）/ L（右）各打一次，就轮着按
			//（用独立计数器，靠帧号取模会和冻结周期锁相，永远只按到同一个）
			if (tutorialActive() && tutorialFreezeBall) {
				static int tutKeySeq = 0;
				static const int tutZones[3] = { 0, 1, 2 };	// J 打左 / K 打中 / L 打右
				bool nearBall = ballInReach(0, ball.pos, 0, 1.0f)
					|| ballInReach(0, ball.pos, 1, 1.0f)
					|| ballInReach(0, ball.pos, 2, 1.0f);
				if (playerState.swing <= 0.0f && frameCount > 0 && (frameCount % 10) == 0 && nearBall) {
					int z = tutZones[tutKeySeq % 3];
					if (!tutorialHitZone(z)) {			// false = 到位记账了，接着真挥拍
						sideSwingAuto(0, z);
						tutKeySeq++;
					}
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

					sideSwingAuto(0, 1);			// 等同按 K 打中间：动作由比赛按球高自动选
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
				if (playerState.pos.z > 6.00f) playerState.pos.z = 6.00f;	// 与 Match.cpp 的 PLAYER_Z_MAX 一致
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
		else if (posePreview < 0 && !walkPreview && !pauseActive()) {
			matchUpdate(dt);		// 单机暂停时整局冻结：球、AI、倒计时、挥拍全都不推进
		}

		// 新手教程：只判断「这一步做到了没有」，不参与玩法（暂停时同样冻结）
		if (!pauseActive()) tutorialUpdate(dt);

		
		// 出图用：--rally 强行把相持数按在某个值上，检查右上角徽标 / 火焰的样子
		if (debugRally >= 0) match.rally = debugRally;

		// 出图用：--netcancel 跑到第 60 帧就模拟一次「取消房间」
		if (netCancelPreview && frameCount == 60) {
			netShutdown();
			serverHostShutdown();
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
	lanLobbyLeave();					// 联机大厅：广播一句「我走了」并关掉大厅 socket
	netShutdown();
	serverHostShutdown();			// 关掉游戏内启动的中继 / cpolar 子进程

	cleanData();
	glfwTerminate();
	return 0;
}