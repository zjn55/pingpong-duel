// ===========================================================================
// 模型展示厅（ModelGallery）—— 独立于《乒乓对决》的角色预览程序
//
// 只复用角色建模与动作（Person / SceneGraph / Renderer），不读写游戏的任何状态，
// 也不与游戏进程共享窗口或输入；关掉它不会影响正在运行的游戏。
//
// 操作：
//   1-9 / ← →   切换动物模型（橘猫 / 柴犬 / 熊猫 / 兔子 / 企鹅 / 狐狸 / 柯基 / 仓鼠 / 小熊）
//   J / K / L   放高球 / 扣杀 / 普通击球
//   空格        普通击球
//   按住 W      绕台座走路（松开自动回中心并回到准备姿势）
//   C           换配饰颜色
//   鼠标左键拖动 旋转视角；滚轮缩放；R 复位视角；Esc 退出
//
// 命令行（自动出图自检，窗口隐藏、不抢焦点）：
//   ModelGallery.exe --shot out.bmp [--species 0..8] [--color 0..5]
//                    [--action 0|1|2 --at 0.19] [--walk 0.6]
//                    [--cam yaw,pitch,dist]
// ===========================================================================
#include "Angel.h"
#include "SceneGraph.h"
#include "Renderer.h"
#include "Meshes.h"
#include "TriMesh.h"
#include "Person.h"

#include <glm/glm.hpp>
#include <glm/gtc/matrix_transform.hpp>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>

static const int WINDOW_W = 1180;
static const int WINDOW_H = 760;

static const wchar_t* SPECIES_NAME[SPECIES_COUNT] = {
	L"橘猫", L"柴犬", L"熊猫", L"兔子", L"企鹅", L"狐狸", L"柯基", L"仓鼠", L"小熊"
};

static const glm::vec3 SHIRT_COLORS[6] = {
	glm::vec3(0.16f, 0.38f, 0.86f),	// 蓝
	glm::vec3(0.84f, 0.16f, 0.18f),	// 红
	glm::vec3(0.14f, 0.62f, 0.32f),	// 绿
	glm::vec3(0.92f, 0.72f, 0.14f),	// 黄
	glm::vec3(0.52f, 0.28f, 0.78f),	// 紫
	glm::vec3(0.10f, 0.66f, 0.72f)	// 青
};
static const wchar_t* COLOR_NAME[6] = {
	L"蓝", L"红", L"绿", L"黄", L"紫", L"青"
};

static PersonRig gRigs[SPECIES_COUNT];
static PersonRig* gActive = NULL;
static int gSpecies = SPECIES_CAT;
static int gColorIdx = 0;

static SceneNode* gPedestal = NULL;
static SceneNode* gFloor = NULL;

// ---- 交互状态 ----
static float gYaw = 20.0f;
static float gPitch = 10.0f;
static float gDist = 3.35f;
static float gAlpha = 3.14159265f;		// 绕台座的圆周参数（起点在正前方）
static float gSwingTimer = 0.0f;
static int gSwingType = 2;
static bool gWasWalking = false;
static bool gReturning = false;
static bool gMouseDown = false;
static double gMouseX = 0.0, gMouseY = 0.0;

// ---- HUD（GDI 渲染文字 -> 加色贴图）----
static HDC gHudDC = NULL;
static HBITMAP gHudBmp = NULL;
static void* gHudBits = NULL;
static GLuint gHudTex = 0;
static GLuint gHudProgram = 0;
static GLuint gHudVAO = 0;
static GLuint gHudVBO = 0;
static std::string gHudKey;

// ---- 阴影 / 窗口 ----
static GLFWwindow* gWindow = NULL;
static GLuint gTargetFBO = 0;		// 0 = 默认帧缓冲；自检模式改绑离屏 FBO
static bool gShowHud = true;

// ===========================================================================
// HUD：把文字画到 32 位 DIB 上再上传成贴图；用加色混合叠到画面上
// ===========================================================================
static std::wstring widen(const wchar_t* s)
{
	return std::wstring(s);
}

static void drawHudText(HDC dc, int x, int y, int px, int r, int g, int b, const std::wstring& text, bool bold = false)
{
	HFONT font = CreateFontW(-px, 0, 0, 0, bold ? FW_SEMIBOLD : FW_NORMAL, FALSE, FALSE, FALSE,
		DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, ANTIALIASED_QUALITY,
		DEFAULT_PITCH | FF_SWISS, L"Microsoft YaHei UI");
	HFONT old = (HFONT)SelectObject(dc, font);
	SetBkMode(dc, TRANSPARENT);
	SetTextColor(dc, RGB(r, g, b));
	TextOutW(dc, x, y, text.c_str(), (int)text.size());
	SelectObject(dc, old);
	DeleteObject(font);
}

static void rebuildHud(int species, int colorIdx, const std::wstring& status)
{
	if (gHudDC == NULL) {
		HDC screen = GetDC(NULL);
		gHudDC = CreateCompatibleDC(screen);
		BITMAPINFO bmi;
		std::memset(&bmi, 0, sizeof(bmi));
		bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
		bmi.bmiHeader.biWidth = WINDOW_W;
		bmi.bmiHeader.biHeight = -WINDOW_H;		// 顶朝下，行 0 = 画面顶部
		bmi.bmiHeader.biPlanes = 1;
		bmi.bmiHeader.biBitCount = 32;
		bmi.bmiHeader.biCompression = BI_RGB;
		gHudBmp = CreateDIBSection(screen, &bmi, DIB_RGB_COLORS, &gHudBits, NULL, 0);
		ReleaseDC(NULL, screen);
		SelectObject(gHudDC, gHudBmp);
	}
	std::memset(gHudBits, 0, (size_t)WINDOW_W * WINDOW_H * 4);

	drawHudText(gHudDC, 34, 22, 30, 235, 246, 255, L"动物模型展示厅", true);
	drawHudText(gHudDC, 36, 64, 16, 130, 188, 228, L"《乒乓对决》独立模型预览程序 · 与游戏互不干扰");

	std::wstring cur = L"当前模型：";
	cur += SPECIES_NAME[species];
	cur += L"（";
	cur += std::to_wstring(species + 1);
	cur += L" / ";
	cur += std::to_wstring((int)SPECIES_COUNT);
	cur += L"）   配饰：";
	cur += COLOR_NAME[colorIdx];
	cur += L"   状态：";
	cur += status;
	drawHudText(gHudDC, 36, 98, 21, 255, 230, 170, cur, true);

	int y = WINDOW_H - 158;
	drawHudText(gHudDC, 34, y, 20, 130, 220, 255, L"操作", true);
	drawHudText(gHudDC, 34, y + 30, 17, 235, 238, 242, L"1-9 / ← →  切换模型        C  换配饰颜色");
	drawHudText(gHudDC, 34, y + 56, 17, 235, 238, 242, L"J  放高球        K  扣杀        L / 空格  普通击球");
	drawHudText(gHudDC, 34, y + 82, 17, 235, 238, 242, L"按住 W  走路（绕台座移动，松开自动回到中心）");
	drawHudText(gHudDC, 34, y + 108, 17, 200, 210, 222, L"鼠标左键拖动旋转视角    滚轮缩放    R 复位视角    Esc 退出");

	if (gHudTex == 0) {
		glGenTextures(1, &gHudTex);
	}
	glBindTexture(GL_TEXTURE_2D, gHudTex);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
	glPixelStorei(GL_UNPACK_ALIGNMENT, 4);
	glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, WINDOW_W, WINDOW_H, 0, GL_BGRA, GL_UNSIGNED_BYTE, gHudBits);
}

static void updateHudTexture()
{
	std::wstring status;
	if (gWasWalking) {
		if (gSwingTimer > 0.0f) status = L"挥拍中 + 走动中";
		else status = L"走动中";
	}
	else if (gReturning) status = L"走回中心";
	else if (gSwingTimer > 0.0f) {
		if (gSwingType == 0) status = L"放高球挥拍";
		else if (gSwingType == 1) status = L"扣杀挥拍";
		else status = L"普通击球挥拍";
	}
	else status = L"准备姿势";

	std::string key = std::to_string(gSpecies) + "|" + std::to_string(gColorIdx) + "|" + std::to_string((int)status[0]) + "|" + std::to_string((int)status[1]) + "|" + std::to_string((int)status[2]);
	if (key == gHudKey) return;
	gHudKey = key;
	rebuildHud(gSpecies, gColorIdx, status);
}

static void initHudProgram()
{
	const char* vs = "#version 330 core\n"
		"layout(location=0) in vec2 aPos;\n"
		"out vec2 vUV;\n"
		"uniform vec2 uScreen;\n"
		"void main(){ gl_Position = vec4(aPos.x/uScreen.x*2.0-1.0, 1.0-aPos.y/uScreen.y*2.0, 0.0, 1.0); vUV = aPos/uScreen; }\n";
	const char* fs = "#version 330 core\n"
		"in vec2 vUV; out vec4 fColor; uniform sampler2D uTex;\n"
		"void main(){ fColor = vec4(texture(uTex, vUV).rgb, 1.0); }\n";

	GLuint v = glCreateShader(GL_VERTEX_SHADER);
	glShaderSource(v, 1, &vs, NULL);
	glCompileShader(v);
	GLuint f = glCreateShader(GL_FRAGMENT_SHADER);
	glShaderSource(f, 1, &fs, NULL);
	glCompileShader(f);
	gHudProgram = glCreateProgram();
	glAttachShader(gHudProgram, v);
	glAttachShader(gHudProgram, f);
	glLinkProgram(gHudProgram);
	glDeleteShader(v);
	glDeleteShader(f);

	float verts[] = {
		0.0f, 0.0f,   (float)WINDOW_W, 0.0f,   (float)WINDOW_W, (float)WINDOW_H,
		0.0f, 0.0f,   (float)WINDOW_W, (float)WINDOW_H,   0.0f, (float)WINDOW_H
	};
	glGenVertexArrays(1, &gHudVAO);
	glGenBuffers(1, &gHudVBO);
	glBindVertexArray(gHudVAO);
	glBindBuffer(GL_ARRAY_BUFFER, gHudVBO);
	glBufferData(GL_ARRAY_BUFFER, sizeof(verts), verts, GL_STATIC_DRAW);
	glEnableVertexAttribArray(0);
	glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 2 * sizeof(float), (void*)0);
	glBindVertexArray(0);
}

static void drawHudOverlay()
{
	if (!gShowHud) return;
	updateHudTexture();
	glDisable(GL_DEPTH_TEST);
	glEnable(GL_BLEND);
	glBlendFunc(GL_ONE, GL_ONE);			// 加色：黑底不改变画面，文字叠加发光
	glUseProgram(gHudProgram);
	glActiveTexture(GL_TEXTURE0);
	glBindTexture(GL_TEXTURE_2D, gHudTex);
	glUniform1i(glGetUniformLocation(gHudProgram, "uTex"), 0);
	glUniform2f(glGetUniformLocation(gHudProgram, "uScreen"), (float)WINDOW_W, (float)WINDOW_H);
	glBindVertexArray(gHudVAO);
	glDrawArrays(GL_TRIANGLES, 0, 6);
	glBindVertexArray(0);
	glDisable(GL_BLEND);
	glEnable(GL_DEPTH_TEST);
}

// ===========================================================================
// 角色的初始化 / 切换
// ===========================================================================
static void resetRigState(PersonRig& rig)
{
	if (rig.root == NULL) return;
	rig.root->position = glm::vec3(0.0f, 0.0f, 0.0f);
	rig.root->rotation = glm::vec3(0.0f, 0.0f, 0.0f);
	rig.walkAmount = 0.0f;
	rig.walkLateral = 0.0f;
	rig.walkFwd = 0.0f;
	rig.walkPhase = 0.0f;
	rig.bodyLeanFwd = 0.0f;
	rig.bodyLeanSide = 0.0f;
	rig.bodyDrop = 0.0f;
	rig.idlePhase = 0.0f;
}

static void selectSpecies(int species)
{
	int n = (int)SPECIES_COUNT;
	species = ((species % n) + n) % n;
	if (gActive != NULL) gActive->root->visible = 0;
	gSpecies = species;
	gActive = &gRigs[species];
	gActive->root->visible = 1;
	resetRigState(*gActive);
	gSwingTimer = 0.0f;
	gWasWalking = false;
	gReturning = false;
	gAlpha = 3.14159265f;
	gHudKey.clear();
}

static void applyColor()
{
	if (gActive != NULL) {
		setBodyColor(*gActive, SHIRT_COLORS[gColorIdx]);
	}
	gHudKey.clear();
}

static void cycleColor()
{
	gColorIdx = (gColorIdx + 1) % 6;
	applyColor();
}

static void startSwing(int type)
{
	if (gWasWalking || gReturning) return;
	gSwingType = type;
	gSwingTimer = SWING_TIME;
	gHudKey.clear();
}

// ===========================================================================
// 每一帧更新角色（输入 walkingInput = 这一帧是否按住 W）
// ===========================================================================
static void updatePerson(PersonRig& rig, bool walkingInput, float dt)
{
	if (rig.root == NULL) return;

	if (walkingInput) {
		if (!gWasWalking) {
			float d = sqrtf(rig.root->position.x * rig.root->position.x + rig.root->position.z * rig.root->position.z);
			if (d > 0.05f) gAlpha = atan2f(rig.root->position.x, rig.root->position.z);
		}
		gWasWalking = true;
		gReturning = false;
		gSwingTimer = 0.0f;

		const float R = 0.46f;
		const float SPEED = 0.62f;
		gAlpha += (SPEED / R) * dt;
		rig.root->position.x = R * sinf(gAlpha);
		rig.root->position.z = R * cosf(gAlpha);
		rig.root->rotation.y = gAlpha * 57.2957795f - 90.0f;

		float moved = SPEED * dt;
		updateWalk(rig, 0.0f, moved, moved, dt);
		float drop = poseBody(rig, -1, 0.0f, dt, false);
		rig.root->position.y = drop;
		gHudKey.clear();
		return;
	}

	gWasWalking = false;

	// 回到中心 / 朝向摆正
	float k = 1.0f - expf(-dt * 7.0f);
	glm::vec3 p = rig.root->position;
	p.x += (0.0f - p.x) * k;
	p.z += (0.0f - p.z) * k;
	float y = rig.root->rotation.y;
	while (y > 180.0f) y -= 360.0f;
	while (y < -180.0f) y += 360.0f;
	y += (0.0f - y) * k;
	rig.root->position.x = p.x;
	rig.root->position.z = p.z;
	rig.root->rotation.y = y;

	bool returning = (fabsf(p.x) + fabsf(p.z) > 0.004f) || fabsf(y) > 0.3f || rig.walkAmount > 0.02f;
	if (returning != gReturning) {
		gReturning = returning;
		gHudKey.clear();
	}
	if (returning) {
		updateWalk(rig, 0.0f, 0.0f, 0.5f, dt);
		float drop = poseBody(rig, -1, 0.0f, dt, false);
		rig.root->position.y = drop;
		return;
	}

	rig.root->position.x = 0.0f;
	rig.root->position.z = 0.0f;
	rig.root->rotation.y = 0.0f;

	if (gSwingTimer > 0.0f) {
		animateSwing(rig, gSwingTimer, gSwingType, dt);
		float t = 1.0f - gSwingTimer / SWING_TIME;
		if (t < 0.0f) t = 0.0f;
		if (t > 1.0f) t = 1.0f;
		float drop = poseBody(rig, gSwingType, t, dt, true);
		rig.root->position.y = drop;
	}
	else {
		animateSwing(rig, gSwingTimer, 2, dt);		// timer <= 0：恢复持拍准备姿势
		float drop = poseBody(rig, -1, 0.0f, dt, true);
		rig.root->position.y = drop;
	}
}

// ===========================================================================
// 渲染一帧
// ===========================================================================
static void renderFrame(int fbW, int fbH)
{
	// ---- 阴影通道 ----
	glViewport(0, 0, SHADOW_SIZE, SHADOW_SIZE);
	glBindFramebuffer(GL_FRAMEBUFFER, shadowFBO);
	glClear(GL_DEPTH_BUFFER_BIT);
	glUseProgram(shadowProgram);
	glUniformMatrix4fv(shadowUniLightSpace, 1, GL_FALSE, &lightSpaceMatrix[0][0]);
	setCullEnabled(false);
	reflectingPass = false;
	if (gActive != NULL && gActive->root != NULL) {
		drawShadowCaster(gActive->root, glm::mat4(1.0f));
	}

	// ---- 主画面 ----
	glBindFramebuffer(GL_FRAMEBUFFER, gTargetFBO);
	glViewport(0, 0, fbW, fbH);
	glClearColor(0.075f, 0.085f, 0.115f, 1.0f);
	glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);

	glm::vec3 target(0.0f, 0.82f, 0.0f);
	float yawR = glm::radians(gYaw);
	float pitchR = glm::radians(gPitch);
	glm::vec3 eye = target + gDist * glm::vec3(sinf(yawR) * cosf(pitchR), sinf(pitchR), -cosf(yawR) * cosf(pitchR));
	glm::mat4 view = glm::lookAt(eye, target, glm::vec3(0.0f, 1.0f, 0.0f));
	glm::mat4 proj = glm::perspective(glm::radians(40.0f), (float)fbW / (float)(fbH > 0 ? fbH : 1), 0.05f, 80.0f);

	glUseProgram(program);
	glUniformMatrix4fv(uni.view, 1, GL_FALSE, &view[0][0]);
	glUniformMatrix4fv(uni.projection, 1, GL_FALSE, &proj[0][0]);
	glUniform3fv(uni.eyePosition, 1, &eye[0]);

	glUniform3f(uni.lightPos, 2.3f, 3.9f, 2.9f);
	glUniform3f(uni.lightColor, 1.32f, 1.27f, 1.18f);
	glUniform3f(uni.ambientColor, 0.34f, 0.36f, 0.40f);
	glUniform1f(uni.lightConstant, 1.0f);
	glUniform1f(uni.lightLinear, 0.035f);
	glUniform1f(uni.lightQuadratic, 0.012f);

	glUniformMatrix4fv(uni.lightSpaceMatrix, 1, GL_FALSE, &lightSpaceMatrix[0][0]);
	glUniform1i(uni.shadowOn, 1);
	glUniform1f(uni.shadowTexel, 1.0f / (float)SHADOW_SIZE);
	glUniform1i(uni.ptCount, 0);
	glUniform3f(uni.fogColor, 0.075f, 0.085f, 0.115f);
	glUniform1f(uni.fogDensity, 0.0f);
	glUniform2f(uni.screenSize, (float)fbW, (float)fbH);
	glUniform1i(uni.useTexAlpha, 0);

	glActiveTexture(GL_TEXTURE1);
	glBindTexture(GL_TEXTURE_2D, shadowTex);
	glActiveTexture(GL_TEXTURE0);
	glUniform1i(uni.shadowMap, 1);
	glUniform1i(uni.texture0, 0);

	setCullFrustum(proj * view);
	setCullEnabled(true);
	reflectingPass = false;
	if (gFloor != NULL) drawNode(gFloor, glm::mat4(1.0f));
	if (gPedestal != NULL) drawNode(gPedestal, glm::mat4(1.0f));
	if (gActive != NULL && gActive->root != NULL) drawNode(gActive->root, glm::mat4(1.0f));
	setCullEnabled(false);

	drawHudOverlay();
}

// ===========================================================================
// 输入回调
// ===========================================================================
static void key_callback(GLFWwindow* window, int key, int scancode, int action, int mods)
{
	(void)scancode; (void)mods;
	if (action != GLFW_PRESS && action != GLFW_REPEAT) {
		if (key == GLFW_KEY_ESCAPE && action == GLFW_RELEASE) return;
		return;
	}
	if (action == GLFW_PRESS) {
		if (key >= GLFW_KEY_1 && key <= GLFW_KEY_9) {
			selectSpecies(key - GLFW_KEY_1);
			return;
		}
		if (key == GLFW_KEY_LEFT) { selectSpecies(gSpecies - 1); return; }
		if (key == GLFW_KEY_RIGHT) { selectSpecies(gSpecies + 1); return; }
		if (key == GLFW_KEY_C) { cycleColor(); return; }
		if (key == GLFW_KEY_R) { gYaw = 20.0f; gPitch = 10.0f; gDist = 3.35f; return; }
		if (key == GLFW_KEY_ESCAPE) { glfwSetWindowShouldClose(window, GLFW_TRUE); return; }
		if (key == GLFW_KEY_J) { startSwing(0); return; }		// 放高球
		if (key == GLFW_KEY_K) { startSwing(1); return; }		// 扣杀
		if (key == GLFW_KEY_L || key == GLFW_KEY_SPACE) { startSwing(2); return; }
	}
}

static void mouse_button_callback(GLFWwindow* window, int button, int action, int mods)
{
	(void)window; (void)mods;
	if (button == GLFW_MOUSE_BUTTON_LEFT) {
		gMouseDown = (action == GLFW_PRESS);
		if (gMouseDown) glfwGetCursorPos(window, &gMouseX, &gMouseY);
	}
}

static void cursor_pos_callback(GLFWwindow* window, double x, double y)
{
	(void)window;
	if (!gMouseDown) return;
	double dx = x - gMouseX;
	double dy = y - gMouseY;
	gMouseX = x;
	gMouseY = y;
	gYaw += (float)dx * 0.35f;
	gPitch -= (float)dy * 0.28f;
	if (gPitch < -8.0f) gPitch = -8.0f;
	if (gPitch > 72.0f) gPitch = 72.0f;
}

static void scroll_callback(GLFWwindow* window, double xoffset, double yoffset)
{
	(void)window; (void)xoffset;
	gDist -= (float)yoffset * 0.28f;
	if (gDist < 1.55f) gDist = 1.55f;
	if (gDist > 6.5f) gDist = 6.5f;
}

// ===========================================================================
// 场景初始化
// ===========================================================================
static void buildStage()
{
	// 圆形台座：顶面在 y = 0，角色站在上面（generateDisk 只有面、没有厚度，侧壁另加一圈）
	gPedestal = addNode("台座", NULL, glm::vec3(0.0f), glm::vec3(0.0f), glm::vec3(1.0f));
	TriMesh* pedTop = new TriMesh();
	pedTop->generateDisk(72, 0.72f);
	SceneNode* pedTopNode = addMeshNode("台座面", gPedestal, glm::vec3(0.0f, 0.0f, 0.0f),
		glm::vec3(-90.0f, 0.0f, 0.0f), glm::vec3(1.0f), pedTop, "",
		glm::vec3(0.215f, 0.235f, 0.285f), 0.18f, 30.0f, 0);
	pedTopNode->cullBack = 0;
	pedTopNode->castShadow = 0;
	pedTopNode->reflective = 0;

	TriMesh* pedSide = newCylinder(72, 0.72f, 0.04f);
	SceneNode* pedSideNode = addMeshNode("台座侧壁", gPedestal, glm::vec3(0.0f, -0.04f, 0.0f),
		glm::vec3(-90.0f, 0.0f, 0.0f), glm::vec3(1.0f), pedSide, "",
		glm::vec3(0.16f, 0.175f, 0.215f), 0.12f, 26.0f, 0);
	pedSideNode->cullBack = 1;
	pedSideNode->castShadow = 0;
	pedSideNode->reflective = 0;

	// 台座外圈地面
	gFloor = addNode("地面", NULL, glm::vec3(0.0f), glm::vec3(0.0f), glm::vec3(1.0f));
	TriMesh* floorMesh = new TriMesh();
	floorMesh->generateDisk(96, 2.7f);
	SceneNode* floorNode = addMeshNode("地面圆盘", gFloor, glm::vec3(0.0f, -0.082f, 0.0f),
		glm::vec3(-90.0f, 0.0f, 0.0f), glm::vec3(1.0f), floorMesh, "",
		glm::vec3(0.135f, 0.145f, 0.175f), 0.08f, 20.0f, 0);
	floorNode->cullBack = 0;
	floorNode->castShadow = 0;
	floorNode->reflective = 0;

	// 一次把全部动物都建好，切换时只改 visible，不重建网格也不影响其它模型
	for (int sp = 0; sp < SPECIES_COUNT; sp++) {
		gMascotSpecies = sp;
		gRigs[sp] = buildPerson("展示动物", NULL, glm::vec3(0.0f, 0.0f, 0.0f), SHIRT_COLORS[0], 0.0f);
		gRigs[sp].root->visible = 0;
	}
	gMascotSpecies = SPECIES_CAT;
}

static void initGL()
{
	std::string vshader = "shaders/vshader_win.glsl";
	std::string fshader = "shaders/fshader_win.glsl";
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
	uni.lightSpaceMatrix = glGetUniformLocation(program, "lightSpaceMatrix");
	uni.shadowMap = glGetUniformLocation(program, "shadowMap");
	uni.shadowOn = glGetUniformLocation(program, "shadowOn");
	uni.shadowTexel = glGetUniformLocation(program, "shadowTexel");
	uni.ptCount = glGetUniformLocation(program, "ptCount");
	uni.ptPos = glGetUniformLocation(program, "ptPos[0]");
	uni.ptColor = glGetUniformLocation(program, "ptColor[0]");
	uni.reflective = glGetUniformLocation(program, "reflective");
	uni.reflectionTex = glGetUniformLocation(program, "reflectionTex");
	uni.screenSize = glGetUniformLocation(program, "screenSize");
	uni.fogColor = glGetUniformLocation(program, "fogColor");
	uni.fogDensity = glGetUniformLocation(program, "fogDensity");

	glEnable(GL_DEPTH_TEST);
	glEnable(GL_MULTISAMPLE);

	initShadowMap(glm::vec3(0.0f, 0.78f, 0.0f), 1.55f, 1.55f);
	initHudProgram();
	buildStage();
	selectSpecies(gSpecies);
	applyColor();
}

// ===========================================================================
// 入口
// ===========================================================================
int main(int argc, char** argv)
{
	// 资源（shaders / assets）按 exe 所在目录查找，双击或从任意目录启动都能跑
	{
		wchar_t exePath[MAX_PATH];
		DWORD n = GetModuleFileNameW(NULL, exePath, MAX_PATH);
		if (n > 0 && n < MAX_PATH) {
			std::wstring dir(exePath);
			size_t pos = dir.find_last_of(L"\\/");
			if (pos != std::wstring::npos) {
				dir.resize(pos);
				SetCurrentDirectoryW(dir.c_str());
			}
		}
	}

	std::string shotPath;
	int autoSpecies = 0;
	int autoColor = 0;
	int autoAction = -1;
	float autoAt = 0.19f;
	float autoWalk = 0.0f;
	bool autoCamSet = false;
	float autoYaw = 20.0f, autoPitch = 10.0f, autoDist = 3.35f;
	bool autoHud = true;

	for (int i = 1; i < argc; i++) {
		std::string a = argv[i];
		if (a == "--shot" && i + 1 < argc) { shotPath = argv[++i]; }
		else if (a == "--species" && i + 1 < argc) { autoSpecies = atoi(argv[++i]); }
		else if (a == "--color" && i + 1 < argc) { autoColor = atoi(argv[++i]); }
		else if (a == "--action" && i + 1 < argc) { autoAction = atoi(argv[++i]); }
		else if (a == "--at" && i + 1 < argc) { autoAt = (float)atof(argv[++i]); }
		else if (a == "--walk" && i + 1 < argc) { autoWalk = (float)atof(argv[++i]); }
		else if (a == "--cam" && i + 1 < argc) {
			sscanf(argv[++i], "%f,%f,%f", &autoYaw, &autoPitch, &autoDist);
			autoCamSet = true;
		}
		else if (a == "--nohud") { autoHud = false; }
	}
	gShowHud = autoHud;
	bool shotMode = !shotPath.empty();

	if (!glfwInit()) {
		fprintf(stderr, "GLFW 初始化失败\n");
		return 1;
	}
	glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR, 3);
	glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR, 3);
	glfwWindowHint(GLFW_OPENGL_PROFILE, GLFW_OPENGL_CORE_PROFILE);
	glfwWindowHint(GLFW_SAMPLES, 4);
	if (shotMode) {
		// 自检出图时不显示窗口、不抢焦点，避免打断用户正在玩的游戏
		glfwWindowHint(GLFW_VISIBLE, GLFW_FALSE);
		glfwWindowHint(GLFW_FOCUSED, GLFW_FALSE);
	}
	gWindow = glfwCreateWindow(WINDOW_W, WINDOW_H, "动物模型展示厅 — 乒乓对决", NULL, NULL);
	if (gWindow == NULL) {
		fprintf(stderr, "创建 GLFW 窗口失败\n");
		glfwTerminate();
		return 1;
	}
	glfwMakeContextCurrent(gWindow);
	glfwSwapInterval(1);
	if (!gladLoadGLLoader((GLADloadproc)glfwGetProcAddress)) {
		fprintf(stderr, "GLAD 初始化失败\n");
		glfwTerminate();
		return 1;
	}

	if (!shotMode) {
		glfwSetKeyCallback(gWindow, key_callback);
		glfwSetMouseButtonCallback(gWindow, mouse_button_callback);
		glfwSetCursorPosCallback(gWindow, cursor_pos_callback);
		glfwSetScrollCallback(gWindow, scroll_callback);
	}

	initGL();

	int fbW = WINDOW_W, fbH = WINDOW_H;
	glfwGetFramebufferSize(gWindow, &fbW, &fbH);

	if (autoSpecies < 0 || autoSpecies >= SPECIES_COUNT) autoSpecies = 0;
	selectSpecies(autoSpecies);
	gColorIdx = ((autoColor % 6) + 6) % 6;
	applyColor();
	if (autoCamSet) {
		gYaw = autoYaw; gPitch = autoPitch; gDist = autoDist;
	}

	if (shotMode) {
		// 离屏 FBO：窗口隐藏时默认帧缓冲读不到像素，改用 FBO 出图
		GLuint shotFBO = 0, colorRB = 0, depthRB = 0;
		glGenFramebuffers(1, &shotFBO);
		glBindFramebuffer(GL_FRAMEBUFFER, shotFBO);
		glGenRenderbuffers(1, &colorRB);
		glBindRenderbuffer(GL_RENDERBUFFER, colorRB);
		glRenderbufferStorage(GL_RENDERBUFFER, GL_RGBA8, fbW, fbH);
		glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_RENDERBUFFER, colorRB);
		glGenRenderbuffers(1, &depthRB);
		glBindRenderbuffer(GL_RENDERBUFFER, depthRB);
		glRenderbufferStorage(GL_RENDERBUFFER, GL_DEPTH_COMPONENT24, fbW, fbH);
		glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_RENDERBUFFER, depthRB);
		if (glCheckFramebufferStatus(GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE) {
			fprintf(stderr, "自检离屏 FBO 不完整\n");
		}
		gTargetFBO = shotFBO;

		const float dt = 1.0f / 60.0f;
		int frames = 0;
		float simTime = 0.0f;
		if (autoAction >= 0) {
			gSwingType = autoAction;
			gSwingTimer = SWING_TIME;
			frames = (int)ceilf(autoAt / dt) + 2;
		}
		else {
			frames = 20;
		}
		if (autoWalk > 0.0f) {
			frames = (int)ceilf(autoWalk / dt) + 1;
			simTime = 0.0f;
		}
		for (int f = 0; f < frames; f++) {
			bool walkingInput = (autoWalk > 0.0f) && (simTime < autoWalk);
			updatePerson(*gActive, walkingInput, dt);
			simTime += dt;
			renderFrame(fbW, fbH);
		}
		glBindFramebuffer(GL_FRAMEBUFFER, shotFBO);
		glReadBuffer(GL_COLOR_ATTACHMENT0);
		glFinish();
		bool ok = saveScreenshotBMP(shotPath.c_str(), fbW, fbH);
		gTargetFBO = 0;
		glBindFramebuffer(GL_FRAMEBUFFER, 0);
		glDeleteRenderbuffers(1, &colorRB);
		glDeleteRenderbuffers(1, &depthRB);
		glDeleteFramebuffers(1, &shotFBO);
		glfwDestroyWindow(gWindow);
		glfwTerminate();
		return ok ? 0 : 2;
	}

	double lastTime = glfwGetTime();
	while (!glfwWindowShouldClose(gWindow)) {
		double now = glfwGetTime();
		float dt = (float)(now - lastTime);
		lastTime = now;
		if (dt < 0.0f) dt = 0.0f;
		if (dt > 0.05f) dt = 0.05f;

		glfwGetFramebufferSize(gWindow, &fbW, &fbH);
		bool walkingInput = glfwGetKey(gWindow, GLFW_KEY_W) == GLFW_PRESS;
		updatePerson(*gActive, walkingInput, dt);
		renderFrame(fbW, fbH);
		glfwSwapBuffers(gWindow);
		glfwPollEvents();
	}

	glfwDestroyWindow(gWindow);
	glfwTerminate();
	return 0;
}