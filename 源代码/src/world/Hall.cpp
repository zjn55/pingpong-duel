// ===========================================================================
// world/Hall.cpp —— 深圳大学粤海校区「至柔馆（小球馆）」二楼乒乓球馆
//   馆内实拍：紫色地胶 + 蓝色深大挡板 + 双鱼球台 + 白色方柱 + 灰色裸顶吊灯 + 大窗米色窗帘
//   馆外实拍：浅蓝白方砖平顶楼 + 屋顶 3 片围网露天球场（蓝场绿底红跑道）+ 正面 3 组深色玻璃幕墙
//             + 门前灰石台阶与红看台（按 720real 至柔馆航拍还原）
// ===========================================================================
#include "Angel.h"
#include "Hall.h"
#include "../core/SceneGraph.h"
#include "../core/Renderer.h"
#include "../core/Globals.h"
#include "../core/Meshes.h"
#include "Person.h"
#include "Scene.h"
#include "../game/Match.h"
#include <cstdio>
#include <cmath>
#include <vector>

// ---- 球馆尺寸 ----
const float HALL_HX = 17.0f;			// X 方向半宽
const float HALL_HZ = 11.5f;			// Z 方向半深
const float HALL_H = 6.2f;				// 层高
const float HALL_BARRIER_OFFSET = 3.15f;	// 挡板中心离球台中心的 X 距离
const float HALL_BARRIER_HALF_LEN = 1.20f;	// 挡板沿 Z 方向半长
const float HALL_BARRIER_HALF_THICK = 0.025f;	// 挡板半厚

// ---- 8 张球台的落点：4 列 × 2 排（两排中间是过道和方柱）----
static const float SLOT_X[4] = { -11.4f, -3.8f, 3.8f, 11.4f };
static const float SLOT_Z[2] = { 5.8f, -5.8f };
static const float LAMP_Y = 5.0f;		// 吊灯发光面离地高度

// 球台尺寸（和 Scene.cpp 里活动球台完全一致，这样静态/活动球台无缝互换）
static const float HTBL_H = 0.76f;
static const float HTBL_L = 2.74f;
static const float HTBL_W = 1.525f;
static const float HNET_H = 0.1525f;

// ---- 全局状态 ----
SceneNode* hallRoot = NULL;
glm::vec3 hallLampPos[HALL_LAMP_COUNT] = {};
static SceneNode* hallTableRoot[HALL_TABLE_COUNT] = {};
static SceneNode* hallFxGroup = NULL;			// 灯晕 / 悬停光圈（单独加色混合画）
static SceneNode* hallHighlight = NULL;			// 悬停光圈
static std::vector<SceneNode*> hallGlowNodes;	// 灯晕面片
static int hoverTable = -1;
static float hallTime = 0.0f;

// ---------------------------------------------------------------------------
// 造一张双鱼球台（静态展品；活动球台仍然用 Scene.cpp 里那张）
// 层级：球馆 → 球台 → 台面 / 白线 / 裙边 / 桌腿 / 球网
// ---------------------------------------------------------------------------
static void buildStaticTable(const std::string& name, SceneNode* parent, const glm::vec3& pos)
{
	const glm::vec3 topColor(0.085f, 0.24f, 0.50f);
	const glm::vec3 lineColor(0.95f, 0.95f, 0.96f);
	const glm::vec3 metal(0.22f, 0.25f, 0.31f);
	const glm::vec3 dark(0.09f, 0.10f, 0.14f);
	const float TH = HTBL_H;		// 0.76
	const float TW = HTBL_W;		// 1.525
	const float TL = HTBL_L;		// 2.74

	SceneNode* table = addNode(name, parent, pos, glm::vec3(0.0f), glm::vec3(1.0f));

	// 台面（蓝，带一点光泽）
	addMeshNode("台面", table, glm::vec3(0.0f, TH - 0.02f, 0.0f), glm::vec3(0.0f),
		glm::vec3(TW, 0.04f, TL), newCube(), "", topColor, 0.55f, 72.0f, 0);

	// 白线（4 边 + 中线）
	float ly = TH + 0.002f, lw = 0.02f;
	addMeshNode("左边线", table, glm::vec3(-TW * 0.5f + lw * 0.5f, ly, 0.0f), glm::vec3(0.0f),
		glm::vec3(lw, 0.002f, TL), newCube(), "", lineColor, 0.1f, 16.0f, 0)->castShadow = 0;
	addMeshNode("右边线", table, glm::vec3(TW * 0.5f - lw * 0.5f, ly, 0.0f), glm::vec3(0.0f),
		glm::vec3(lw, 0.002f, TL), newCube(), "", lineColor, 0.1f, 16.0f, 0)->castShadow = 0;
	addMeshNode("前端线", table, glm::vec3(0.0f, ly, TL * 0.5f - lw * 0.5f), glm::vec3(0.0f),
		glm::vec3(TW, 0.002f, lw), newCube(), "", lineColor, 0.1f, 16.0f, 0)->castShadow = 0;
	addMeshNode("后端线", table, glm::vec3(0.0f, ly, -TL * 0.5f + lw * 0.5f), glm::vec3(0.0f),
		glm::vec3(TW, 0.002f, lw), newCube(), "", lineColor, 0.1f, 16.0f, 0)->castShadow = 0;
	addMeshNode("中线", table, glm::vec3(0.0f, ly, 0.0f), glm::vec3(0.0f),
		glm::vec3(lw, 0.002f, TL), newCube(), "", lineColor, 0.1f, 16.0f, 0)->castShadow = 0;

	// 裙边：两侧长边贴「DOUBLE FISH」贴图的竖板，两端是深色挡板
	SceneNode* apiR = addMeshNode("裙边右", table, glm::vec3(TW * 0.5f + 0.012f, 0.60f, 0.0f),
		glm::vec3(0.0f, 90.0f, 0.0f), glm::vec3(2.28f, 0.25f, 1.0f),
		newSquare(), "./assets/table_apron.png", glm::vec3(1.0f), 0.2f, 24.0f, 0);
	apiR->castShadow = 0;
	SceneNode* apiL = addMeshNode("裙边左", table, glm::vec3(-TW * 0.5f - 0.012f, 0.60f, 0.0f),
		glm::vec3(0.0f, -90.0f, 0.0f), glm::vec3(2.28f, 0.25f, 1.0f),
		newSquare(), "./assets/table_apron.png", glm::vec3(1.0f), 0.2f, 24.0f, 0);
	apiL->castShadow = 0;
	addMeshNode("裙边前", table, glm::vec3(0.0f, 0.60f, TL * 0.5f + 0.01f), glm::vec3(0.0f),
		glm::vec3(TW, 0.22f, 0.03f), newCube(), "", dark, 0.2f, 24.0f, 0);
	addMeshNode("裙边后", table, glm::vec3(0.0f, 0.60f, -TL * 0.5f - 0.01f), glm::vec3(0.0f),
		glm::vec3(TW, 0.22f, 0.03f), newCube(), "", dark, 0.2f, 24.0f, 0);

	// 桌腿（4 条）+ 横撑 + 脚轮
	for (int i = 0; i < 4; i++) {
		float sx = (i % 2 == 0) ? -1.0f : 1.0f;
		float sz = (i < 2) ? -1.0f : 1.0f;
		char nm[32];
		sprintf(nm, "桌腿%d", i + 1);
		addMeshNode(nm, table, glm::vec3(sx * 0.62f, 0.34f, sz * 1.10f), glm::vec3(0.0f),
			glm::vec3(0.07f, 0.68f, 0.07f), newCube(), "", metal, 0.5f, 48.0f, 0);
		sprintf(nm, "脚轮%d", i + 1);
		addMeshNode(nm, table, glm::vec3(sx * 0.62f, 0.06f, sz * 1.10f), glm::vec3(0.0f),
			glm::vec3(1.0f), newSphere(0.055f, 12, 8), "", dark, 0.1f, 16.0f, 0);
	}
	addMeshNode("纵撑左", table, glm::vec3(-0.62f, 0.30f, 0.0f), glm::vec3(0.0f),
		glm::vec3(0.045f, 0.045f, 2.05f), newCube(), "", metal, 0.4f, 32.0f, 0);
	addMeshNode("纵撑右", table, glm::vec3(0.62f, 0.30f, 0.0f), glm::vec3(0.0f),
		glm::vec3(0.045f, 0.045f, 2.05f), newCube(), "", metal, 0.4f, 32.0f, 0);
	addMeshNode("横撑前", table, glm::vec3(0.0f, 0.38f, 1.10f), glm::vec3(0.0f),
		glm::vec3(1.18f, 0.045f, 0.045f), newCube(), "", metal, 0.4f, 32.0f, 0);
	addMeshNode("横撑后", table, glm::vec3(0.0f, 0.38f, -1.10f), glm::vec3(0.0f),
		glm::vec3(1.18f, 0.045f, 0.045f), newCube(), "", metal, 0.4f, 32.0f, 0);

	// 球网：网面 + 白色网带 + 两根黑柱
	addMeshNode("网面", table, glm::vec3(0.0f, TH + 0.075f, 0.0f), glm::vec3(0.0f),
		glm::vec3(1.80f, 0.14f, 0.006f), newCube(), "", glm::vec3(0.20f, 0.22f, 0.28f), 0.1f, 8.0f, 0);
	addMeshNode("网带", table, glm::vec3(0.0f, TH + HNET_H - 0.006f, 0.0f), glm::vec3(0.0f),
		glm::vec3(1.83f, 0.022f, 0.014f), newCube(), "", glm::vec3(0.96f, 0.96f, 0.97f), 0.2f, 32.0f, 0)->castShadow = 0;
	for (int i = 0; i < 2; i++) {
		float sx = (i == 0) ? -1.0f : 1.0f;
		addMeshNode("网柱", table, glm::vec3(sx * 0.90f, TH + HNET_H * 0.5f - 0.04f, 0.0f),
			glm::vec3(90.0f, 0.0f, 0.0f), glm::vec3(1.0f),
			newCylinder(12, 0.013f, HNET_H * 0.5f + 0.04f), "", dark, 0.5f, 48.0f, 0);
	}
}

// ---------------------------------------------------------------------------
// 造一块深大蓝色挡板（球场围挡）
// ---------------------------------------------------------------------------
static void buildBarrier(const std::string& name, SceneNode* parent, const glm::vec3& pos, float yawDeg)
{
	// 底座：蓝色实心薄板（侧面 / 顶面都是干净的蓝色）
	SceneNode* board = addNode(name, parent, pos, glm::vec3(0.0f, yawDeg, 0.0f), glm::vec3(1.0f));
	SceneNode* body = addMeshNode("板身", board, glm::vec3(0.0f), glm::vec3(0.0f),
		glm::vec3(0.05f, 0.72f, 2.40f), newCube(), "", glm::vec3(0.06f, 0.24f, 0.62f), 0.18f, 24.0f, 0);
	body->castShadow = 1;
	// 正反两面各贴一张「深圳大学」校徽 + 文字（面片稍微离板身 1.5 厘米，避免深度冲突）
	addMeshNode("挡板面A", board, glm::vec3(0.028f, 0.0f, 0.0f), glm::vec3(0.0f, 90.0f, 0.0f),
		glm::vec3(2.34f, 0.70f, 1.0f), newSquare(), "./assets/barrier.png",
		glm::vec3(1.0f), 0.15f, 24.0f, 0)->castShadow = 0;
	addMeshNode("挡板面B", board, glm::vec3(-0.028f, 0.0f, 0.0f), glm::vec3(0.0f, -90.0f, 0.0f),
		glm::vec3(2.34f, 0.70f, 1.0f), newSquare(), "./assets/barrier.png",
		glm::vec3(1.0f), 0.15f, 24.0f, 0)->castShadow = 0;
	// 支架脚
	addMeshNode("挡板脚", board, glm::vec3(0.0f, -0.36f, 0.0f), glm::vec3(0.0f),
		glm::vec3(0.16f, 0.03f, 2.40f), newCube(), "", glm::vec3(0.05f, 0.07f, 0.12f), 0.2f, 16.0f, 0);
}

// ---------------------------------------------------------------------------
// 搭一座吊灯（吊杆 + 圆盘灯壳 + 发光灯面 + 光晕面片）
// 参数：parent —— 球馆根；pos —— 灯的位置 (x, y, z)，y 是发光面高度
//       idx —— 灯编号 0..11，用来登记点光源
// ---------------------------------------------------------------------------
static void buildLamp(SceneNode* parent, SceneNode* fx, const glm::vec3& pos, int idx)
{
	char nm[32];
	sprintf(nm, "吊灯%02d", idx + 1);
	SceneNode* lamp = addNode(nm, parent, pos, glm::vec3(0.0f), glm::vec3(1.0f));

	// 吊杆：从天花板垂到灯顶
	float rodTop = HALL_H;
	float rodLen = rodTop - (pos.y + 0.06f);
	addMeshNode("吊杆", lamp, glm::vec3(0.0f, 0.06f + rodLen * 0.5f, 0.0f), glm::vec3(90.0f, 0.0f, 0.0f),
		glm::vec3(1.0f), newCylinder(8, 0.014f, rodLen * 0.5f), "", glm::vec3(0.18f, 0.19f, 0.22f), 0.3f, 32.0f, 0)->castShadow = 0;

	// 灯壳：深灰圆盘
	addMeshNode("灯壳", lamp, glm::vec3(0.0f, 0.05f, 0.0f), glm::vec3(90.0f, 0.0f, 0.0f),
		glm::vec3(1.0f), newCylinder(28, 0.38f, 0.035f), "", glm::vec3(0.19f, 0.20f, 0.23f), 0.5f, 48.0f, 0)->castShadow = 0;

	// 发光灯面：暖白自发光圆盘（朝下）
	addMeshNode("灯面", lamp, glm::vec3(0.0f, -0.006f, 0.0f), glm::vec3(90.0f, 0.0f, 0.0f),
		glm::vec3(1.0f), newCylinder(28, 0.32f, 0.012f), "", glm::vec3(1.0f, 0.97f, 0.88f), 0.0f, 8.0f, 1)->castShadow = 0;

	// 光晕面片：挂在单独的特效组里（加色混合，每帧朝相机转）
	sprintf(nm, "灯晕%02d", idx + 1);
	SceneNode* glow = addMeshNode(nm, fx, pos + glm::vec3(0.0f, -0.03f, 0.0f), glm::vec3(0.0f),
		glm::vec3(3.0f, 3.0f, 1.0f), newSquare(), "./assets/lamp_glow.png",
		glm::vec3(0.95f, 0.88f, 0.72f), 0.0f, 8.0f, 1);
	glow->castShadow = 0;
	hallGlowNodes.push_back(glow);
}

// ---------------------------------------------------------------------------
// 场边长椅（蓝色塑料椅，简化版）
// ---------------------------------------------------------------------------
static void buildBlueBench(const std::string& name, SceneNode* parent, const glm::vec3& pos, float yawDeg)
{
	const glm::vec3 blue(0.12f, 0.30f, 0.62f);
	SceneNode* bench = addNode(name, parent, pos, glm::vec3(0.0f, yawDeg, 0.0f), glm::vec3(1.0f));
	for (int i = -1; i <= 1; i++) {
		char nm[32];
		sprintf(nm, "座板%d", i + 2);
		addMeshNode(nm, bench, glm::vec3(0.0f, 0.44f, (float)i * 0.13f), glm::vec3(0.0f),
			glm::vec3(1.8f, 0.04f, 0.11f), newCube(), "", blue, 0.3f, 32.0f, 0);
	}
	for (int i = 0; i < 2; i++) {
		addMeshNode("椅腿", bench, glm::vec3(i == 0 ? -0.75f : 0.75f, 0.21f, 0.0f), glm::vec3(0.0f),
			glm::vec3(0.07f, 0.42f, 0.38f), newCube(), "", glm::vec3(0.10f, 0.14f, 0.30f), 0.25f, 24.0f, 0);
	}
}

// ---------------------------------------------------------------------------
// 搭整座球馆
// ---------------------------------------------------------------------------
void buildHall(SceneNode* parent)
{
	hallRoot = addNode("深圳大学小球馆", parent, glm::vec3(0.0f), glm::vec3(0.0f), glm::vec3(1.0f));

	const float HX = HALL_HX, HZ = HALL_HZ, H = HALL_H;
	const float WX = HX * 2.0f, WZ = HZ * 2.0f;

	// ======================= 地面（红色地毯，哑光、不反光）=======================
	SceneNode* floor = addMeshNode("球馆地面", hallRoot, glm::vec3(0.0f, 0.0f, 0.0f),
		glm::vec3(90.0f, 0.0f, 0.0f), glm::vec3(WX, WZ, 1.0f),
		newSquare(), "./assets/hall_floor.png", glm::vec3(1.0f), 0.03f, 6.0f, 0);
	floor->castShadow = 0;
	floor->reflective = 0;				// 红地毯是哑光布料：取消镜面倒影

	// ======================= 墙与天花板 =======================
	addMeshNode("球馆后墙", hallRoot, glm::vec3(0.0f, H * 0.5f, -HZ), glm::vec3(0.0f),
		glm::vec3(WX, H, 1.0f), newSquare(), "./assets/hall_wall.png", glm::vec3(1.0f), 0.05f, 8.0f, 0)->castShadow = 0;
	// 前墙（整面；至柔馆外立面没有对外的正门，玩家不能走出去，馆外只能从高空俯瞰）
	addMeshNode("球馆前墙", hallRoot, glm::vec3(0.0f, H * 0.5f, HZ), glm::vec3(0.0f, 180.0f, 0.0f),
		glm::vec3(WX, H, 1.0f), newSquare(), "./assets/hall_wall.png", glm::vec3(1.0f), 0.05f, 8.0f, 0)->castShadow = 0;
	addMeshNode("球馆左墙", hallRoot, glm::vec3(-HX, H * 0.5f, 0.0f), glm::vec3(0.0f, 90.0f, 0.0f),
		glm::vec3(WZ, H, 1.0f), newSquare(), "./assets/hall_wall.png", glm::vec3(1.0f), 0.05f, 8.0f, 0)->castShadow = 0;
	addMeshNode("球馆右墙", hallRoot, glm::vec3(HX, H * 0.5f, 0.0f), glm::vec3(0.0f, -90.0f, 0.0f),
		glm::vec3(WZ, H, 1.0f), newSquare(), "./assets/hall_wall.png", glm::vec3(1.0f), 0.05f, 8.0f, 0)->castShadow = 0;
	addMeshNode("球馆天花板", hallRoot, glm::vec3(0.0f, H, 0.0f), glm::vec3(90.0f, 0.0f, 0.0f),
		glm::vec3(WX, WZ, 1.0f), newSquare(), "./assets/hall_ceiling.png", glm::vec3(1.0f), 0.0f, 8.0f, 0)->castShadow = 0;

	// ======================= 大窗 + 米色窗帘（后墙）=======================
	for (int i = -1; i <= 1; i++) {
		float cx = (float)i * 9.4f;
		addMeshNode("球馆大窗", hallRoot, glm::vec3(cx, 3.45f, -HZ + 0.05f), glm::vec3(0.0f),
			glm::vec3(5.4f, 2.9f, 1.0f), newSquare(), "./assets/hall_window.png",
			glm::vec3(1.0f), 0.0f, 8.0f, 1)->castShadow = 0;
	}
	// 前墙也开 3 组同款大窗 + 米色窗帘（对应外立面 3 组玻璃幕墙）
	for (int i = -1; i <= 1; i++) {
		float cx = (float)i * 9.4f;
		addMeshNode("前墙大窗", hallRoot, glm::vec3(cx, 3.45f, HZ - 0.05f), glm::vec3(0.0f, 180.0f, 0.0f),
			glm::vec3(5.4f, 2.9f, 1.0f), newSquare(), "./assets/hall_window.png",
			glm::vec3(1.0f), 0.0f, 8.0f, 1)->castShadow = 0;
	}
	float curtainX[4] = { -14.3f, -4.7f, 4.7f, 14.3f };
	for (int i = 0; i < 4; i++) {
		addMeshNode("米色窗帘", hallRoot, glm::vec3(curtainX[i], 3.15f, -HZ + 0.08f), glm::vec3(0.0f),
			glm::vec3(2.2f, 4.6f, 1.0f), newSquare(), "./assets/curtain.png",
			glm::vec3(1.0f), 0.02f, 8.0f, 0)->castShadow = 0;
		addMeshNode("前墙窗帘", hallRoot, glm::vec3(curtainX[i], 3.15f, HZ - 0.08f), glm::vec3(0.0f, 180.0f, 0.0f),
			glm::vec3(2.2f, 4.6f, 1.0f), newSquare(), "./assets/curtain.png",
			glm::vec3(1.0f), 0.02f, 8.0f, 0)->castShadow = 0;
	}

	// ======================= 白色方柱（两排球台中间）=======================
	const float pillarX[4] = { -15.0f, -7.6f, 7.6f, 15.0f };
	for (int i = 0; i < 4; i++) {
		addMeshNode("白色方柱", hallRoot, glm::vec3(pillarX[i], H * 0.5f, 0.0f), glm::vec3(0.0f),
			glm::vec3(0.62f, H, 0.62f), newCube(), "", glm::vec3(0.90f, 0.91f, 0.94f), 0.12f, 24.0f, 0);
		// 柱脚深色踢脚线
		addMeshNode("柱脚", hallRoot, glm::vec3(pillarX[i], 0.18f, 0.0f), glm::vec3(0.0f),
			glm::vec3(0.68f, 0.36f, 0.68f), newCube(), "", glm::vec3(0.16f, 0.22f, 0.42f), 0.15f, 24.0f, 0);
	}

	// ======================= 裸顶：横梁 + 风管 =======================
	const float beamZ[5] = { -8.6f, -4.3f, 0.0f, 4.3f, 8.6f };
	for (int i = 0; i < 5; i++) {
		addMeshNode("顶梁", hallRoot, glm::vec3(0.0f, H - 0.17f, beamZ[i]), glm::vec3(0.0f),
			glm::vec3(WX, 0.34f, 0.28f), newCube(), "", glm::vec3(0.14f, 0.15f, 0.19f), 0.2f, 16.0f, 0)->castShadow = 0;
	}
	for (int i = 0; i < 2; i++) {
		float dz = (i == 0) ? -6.2f : 6.2f;
		addMeshNode("风管", hallRoot, glm::vec3(0.0f, H - 0.55f, dz), glm::vec3(0.0f, 90.0f, 0.0f),
			glm::vec3(1.0f), newCylinder(14, 0.26f, HX - 0.6f), "", glm::vec3(0.40f, 0.42f, 0.46f), 0.35f, 32.0f, 0)->castShadow = 0;
	}

	// ======================= 灯晕 / 悬停光圈的特效组 =======================
	// 这个组平时 visible = 0，不会进主绘制通道（否则不透明方块会把灯糊住），
	// 只在 hallDrawOverlay() 里临时打开，用加色混合单独画
	hallFxGroup = addNode("球馆特效组", hallRoot, glm::vec3(0.0f), glm::vec3(0.0f), glm::vec3(1.0f));
	hallFxGroup->visible = 0;

	// ======================= 12 盏吊灯 + 12 个点光源 =======================
	gPointLights.clear();
	int lampIdx = 0;
	for (int r = 0; r < 3; r++) {
		float lz = (r == 0) ? -7.6f : ((r == 1) ? 0.0f : 7.6f);
		for (int c = 0; c < 4; c++) {
			glm::vec3 lp(SLOT_X[c], LAMP_Y, lz);
			buildLamp(hallRoot, hallFxGroup, lp, lampIdx);
			hallLampPos[lampIdx] = lp;
			// 点光源：暖白，12 盏一起把球馆照亮
			PointLight pl;
			pl.pos = lp + glm::vec3(0.0f, -0.1f, 0.0f);
			// 现在片元着色器只算离相机最近的 2 盏灯（为了帧率），单盏的亮度要往上补，
			// 否则画面只剩 2 盏灯的光、整体偏暗：这里从 0.55 提到 0.95（暖白略偏亮）
			pl.color = glm::vec3(0.95f, 0.87f, 0.74f);
			gPointLights.push_back(pl);
			lampIdx++;
		}
	}

	// ======================= 8 张球台 + 两侧深大挡板 =======================
	for (int i = 0; i < HALL_TABLE_COUNT; i++) {
		glm::vec3 c = hallTableCenter(i);
		char nm[32];
		sprintf(nm, "球台%02d", i + 1);
		buildStaticTable(nm, hallRoot, c);
		hallTableRoot[i] = hallRoot->children.back();

		// 两张侧挡板（蓝底深圳大学校徽），摆在球台左右两侧（挡路，见 HallWalk 碰撞）
		sprintf(nm, "挡板%02d_L", i + 1);
		buildBarrier(nm, hallRoot, c + glm::vec3(-HALL_BARRIER_OFFSET, 0.38f, 0.0f), 0.0f);
		sprintf(nm, "挡板%02d_R", i + 1);
		buildBarrier(nm, hallRoot, c + glm::vec3(HALL_BARRIER_OFFSET, 0.38f, 0.0f), 0.0f);
	}

	// ======================= 悬停光圈（金色发光描边，躺在球台四周地上）=======================
	hallHighlight = addMeshNode("球台高亮", hallFxGroup, glm::vec3(0.0f), glm::vec3(90.0f, 0.0f, 0.0f),
		glm::vec3(2.15f, 3.45f, 1.0f), newSquare(), "./assets/table_highlight.png",
		glm::vec3(1.0f), 0.0f, 8.0f, 1);
	hallHighlight->castShadow = 0;
	hallHighlight->visible = 0;

	// ======================= 墙面海报 + 横幅 =======================
	// 后墙大横幅（窗户上方）
	addMeshNode("球馆横幅", hallRoot, glm::vec3(0.0f, 5.42f, -HZ + 0.07f), glm::vec3(0.0f),
		glm::vec3(11.0f, 1.05f, 1.0f), newSquare(), "./assets/banner.png",
		glm::vec3(1.0f), 0.0f, 8.0f, 1)->castShadow = 0;

	// 左右墙各 4 张海报（蓝底校徽 + 文字）
	const float posterZ[4] = { -8.4f, -4.0f, 4.0f, 8.4f };
	for (int i = 0; i < 4; i++) {
		const char* tex = (i % 2 == 0) ? "./assets/poster1.png" : "./assets/poster2.png";
		addMeshNode("左墙海报", hallRoot, glm::vec3(-HX + 0.06f, 2.95f, posterZ[i]), glm::vec3(0.0f, 90.0f, 0.0f),
			glm::vec3(1.0f, 1.5f, 1.0f), newSquare(), tex, glm::vec3(1.0f), 0.0f, 8.0f, 1)->castShadow = 0;
		addMeshNode("右墙海报", hallRoot, glm::vec3(HX - 0.06f, 2.95f, posterZ[i]), glm::vec3(0.0f, -90.0f, 0.0f),
			glm::vec3(1.0f, 1.5f, 1.0f), newSquare(), tex, glm::vec3(1.0f), 0.0f, 8.0f, 1)->castShadow = 0;
	}

	// ======================= 场边蓝长椅 =======================
	buildBlueBench("蓝长椅1", hallRoot, glm::vec3(-15.6f, 0.0f, -5.8f), 90.0f);
	buildBlueBench("蓝长椅2", hallRoot, glm::vec3(15.6f, 0.0f, 5.8f), 90.0f);
	buildBlueBench("蓝长椅3", hallRoot, glm::vec3(-15.6f, 0.0f, 5.8f), 90.0f);

	// ======================= 场边站着看球的小人（纯装饰，不动）=======================
	{
		PersonRig p0 = buildPerson("练球同学1", hallRoot, glm::vec3(-11.4f + 1.9f, 0.0f, -5.8f - 2.0f), glm::vec3(0.25f, 0.62f, 0.45f), 40.0f);
		PersonRig p1 = buildPerson("练球同学2", hallRoot, glm::vec3(11.4f - 1.9f, 0.0f, -5.8f - 2.0f), glm::vec3(0.82f, 0.55f, 0.22f), -40.0f);
		PersonRig p2 = buildPerson("练球同学3", hallRoot, glm::vec3(11.4f + 1.8f, 0.0f, 5.8f + 1.9f), glm::vec3(0.55f, 0.40f, 0.72f), 210.0f);
		(void)p0; (void)p1; (void)p2;
	}


	// ======================= 阴影贴图：覆盖整座球馆 =======================
	initShadowMap(glm::vec3(0.0f, 0.0f, 0.0f), HX, HZ);

	// ======================= 主光源 / 环境光 / 雾（球馆口径）=======================
	// 主光源放在馆顶正中偏前，主要任务是「产生阴影 + 给一点基础亮度」，
	// 真正把馆内照亮的是上面 12 盏吊灯点光源
	lightPos = glm::vec3(2.0f, 8.5f, 2.5f);
	lightColor = glm::vec3(0.56f, 0.53f, 0.49f);
	ambientColor = glm::vec3(0.44f, 0.41f, 0.47f);
	gFogColor = glm::vec3(0.12f, 0.11f, 0.16f);
	gFogDensity = 0.010f;
}

// ---------------------------------------------------------------------------
// 第 i 张球台在球馆自身坐标系里的位置
// ---------------------------------------------------------------------------
glm::vec3 hallTableCenter(int i)
{
	if (i < 0) i = 0;
	if (i >= HALL_TABLE_COUNT) i = HALL_TABLE_COUNT - 1;
	return glm::vec3(SLOT_X[i % 4], 0.0f, SLOT_Z[i / 4]);
}

// ---------------------------------------------------------------------------
// 开局对齐：球馆整体平移，让第 i 张球台的中心落在世界原点（活动球台在原点）
// ---------------------------------------------------------------------------
void hallAlignToTable(int i)
{
	if (hallRoot == NULL) return;
	if (i < 0) i = 0;
	if (i >= HALL_TABLE_COUNT) i = HALL_TABLE_COUNT - 1;
	glm::vec3 c = hallTableCenter(i);
	hallRoot->position = -c;
	for (int k = 0; k < HALL_TABLE_COUNT; k++) {
		hallTableRoot[k]->visible = (k == i) ? 0 : 1;		// 被选中的静态球台藏掉，让活动球台顶替
	}
	hallSetHover(-1);
}

void hallReset()
{
	if (hallRoot == NULL) return;
	hallRoot->position = glm::vec3(0.0f);
	for (int k = 0; k < HALL_TABLE_COUNT; k++) {
		if (hallTableRoot[k] != NULL) hallTableRoot[k]->visible = 1;
	}
	hallSetHover(-1);
}

void hallSetHover(int i)
{
	hoverTable = i;
	if (hallHighlight != NULL) {
		if (i >= 0 && i < HALL_TABLE_COUNT) {
			glm::vec3 c = hallTableCenter(i);
			hallHighlight->position = glm::vec3(c.x, 0.025f, c.z);
			hallHighlight->visible = 1;
		}
		else {
			hallHighlight->visible = 0;
		}
	}
}

int hallHover()
{
	return hoverTable;
}

glm::vec3 hallOrigin()
{
	if (hallRoot == NULL) return glm::vec3(0.0f);
	return hallRoot->position;
}

// ---------------------------------------------------------------------------
// 射线拾取：射线与 y = 0.85 平面求交，再判断落点在不在某张球台的占位矩形内
//   rayOrigin / rayDir —— 世界坐标
// 返回 0..7 = 球台编号，-1 = 没命中
// ---------------------------------------------------------------------------
int hallPickTable(const glm::vec3& rayOrigin, const glm::vec3& rayDir)
{
	if (rayDir.y > -1e-4f) return -1;					// 平着或朝上看不会打中球台
	float t = (0.85f - rayOrigin.y) / rayDir.y;
	if (t <= 0.0f) return -1;
	glm::vec3 hit = rayOrigin + rayDir * t;
	glm::vec3 local = hit - hallOrigin();				// 换算到球馆自身坐标

	int best = -1;
	float bestD = 1e9f;
	for (int i = 0; i < HALL_TABLE_COUNT; i++) {
		if (hallRoot != NULL && hallTableRoot[i] != NULL && hallTableRoot[i]->visible == 0) continue;	// 被活动球台顶替的那张
		glm::vec3 c = hallTableCenter(i);
		float dx = fabsf(local.x - c.x);
		float dz = fabsf(local.z - c.z);
		if (dx <= 1.20f && dz <= 1.85f) {				// 半宽 1.2 / 半长 1.85（比球台略大一圈，好点中）
			float d = dx + dz;
			if (d < bestD) { bestD = d; best = i; }
		}
	}
	return best;
}

// ---------------------------------------------------------------------------
// 每帧更新：灯晕 billboard（永远正对相机）+ 悬停光圈呼吸
//   camYawDeg —— float，相机水平朝向（度）：主菜单自由轨道相机用 rotateAngle，馆内走动用相机的 yaw
// ---------------------------------------------------------------------------
void hallUpdate(float dt, const glm::vec3& camPos, float camYawDeg)
{
	hallTime += dt;
	(void)camPos;
	for (size_t i = 0; i < hallGlowNodes.size(); i++) {
		hallGlowNodes[i]->rotation.y = camYawDeg;
		// 轻微呼吸，灯看起来不是死亮着
		float k = 1.0f + 0.03f * sinf(hallTime * 2.4f + (float)i * 1.7f);
		hallGlowNodes[i]->scale = glm::vec3(3.0f * k, 3.0f * k, 1.0f);
	}
	if (hallHighlight != NULL && hallHighlight->visible) {
		float k = 1.0f + 0.025f * sinf(hallTime * 5.0f);
		hallHighlight->scale = glm::vec3(2.15f * k, 3.45f * k, 1.0f);
	}
}

// ---------------------------------------------------------------------------
// 画特效叠层：灯晕 + 悬停光圈（加色混合，不写深度）
// 必须在主场景 drawNode 之后、HUD 之前调用
// ---------------------------------------------------------------------------
void hallDrawOverlay()
{
	if (hallFxGroup == NULL || hallRoot == NULL || !hallRoot->visible) return;

	glEnable(GL_BLEND);
	glBlendFunc(GL_SRC_ALPHA, GL_ONE);			// 加色混合：叠加出光晕
	glDepthMask(GL_FALSE);

	hallFxGroup->visible = 1;
	glm::mat4 rootWorld = worldMatrix(hallRoot);
	drawNode(hallFxGroup, rootWorld);
	hallFxGroup->visible = 0;

	glDepthMask(GL_TRUE);
	glDisable(GL_BLEND);
}