// ===========================================================================
// world/Hall.cpp —— 深圳大学北区乒乓球馆（实景参考：紫色地胶 + 蓝色深大挡板 +
//                   双鱼球台 + 白色方柱 + 灰色裸顶吊灯 + 大窗米色窗帘）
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
static SceneNode* hallDoorLeaf[2] = { NULL, NULL };	// 入口两扇玻璃门（自动滑动）
static float hallDoorOpen = 0.0f;				// 0 = 关上，1 = 全开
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
// 馆外造型用的节点：统一 unlit=1（自发光 / 预打光贴图）、不投影、不参与光照
//   parent —— SceneNode*，挂到哪
//   name   —— 节点名（调试用）
//   pos / rot / scale —— 位置、旋转（度）、缩放
//   mesh   —— TriMesh*，几何体
//   tex    —— 贴图路径（"" 表示纯色）
//   color  —— 基色（有贴图时乘在贴图上，一般给 (1,1,1)）
// 返回新建的节点
// ---------------------------------------------------------------------------
static SceneNode* addExtNode(SceneNode* parent, const char* name,
	const glm::vec3& pos, const glm::vec3& rot, const glm::vec3& scale,
	TriMesh* mesh, const char* tex, const glm::vec3& color)
{
	SceneNode* n = addMeshNode(name, parent, pos, rot, scale, mesh, tex, color, 0.0f, 8.0f, 1);
	n->castShadow = 0;
	return n;
}

// ---------------------------------------------------------------------------
// 馆外建筑外观（夜景）
//   外立面三面（正立面留出入口门洞）+ 侧/后立面 + 屋顶 + 女儿墙 + 天窗
//   入口雨棚 + 两根立柱 + 门头招牌 + 门洞门套
//   广场地面（预烘焙的铺装与灯光光池）+ 广场灯杆 + 花坛 + 远景楼群
// 说明：全部是 unlit 的「预打光贴图 / 纯色」节点，不依赖馆内那套暖白吊灯光照，
//       所以从馆外看是稳定的校园夜景；它们都挂在 hallRoot 下，跟着球馆一起平移。
// ---------------------------------------------------------------------------
static void buildHallExterior(SceneNode* root)
{
	const float HX = HALL_HX, HZ = HALL_HZ, H = HALL_H;
	const float X1 = HX + 0.35f;			// 外墙皮：x = ±17.35
	const float Z1 = HZ + 0.35f;			// 外墙皮：z = ±11.85
	const float DOOR_HW = 1.42f;			// 入口门洞半宽
	const float DOOR_H = 2.70f;				// 入口门洞高
	const glm::vec3 white(1.0f);

	// ======================= 馆外广场地面（夜景预打光贴图）=======================
	// 平面中心 (0, 15)，覆盖 x ∈ [-70, 70]、z ∈ [-50, 80]
	addExtNode(root, "馆外广场", glm::vec3(0.0f, -0.02f, 15.0f), glm::vec3(90.0f, 0.0f, 0.0f),
		glm::vec3(140.0f, 130.0f, 1.0f), newSquare(), "./assets/hall_plaza.png", white);

	// ======================= 远景地面（深色底，接住远处的楼群）=======================
	addExtNode(root, "远景地面", glm::vec3(0.0f, -0.04f, 0.0f), glm::vec3(90.0f, 0.0f, 0.0f),
		glm::vec3(420.0f, 420.0f, 1.0f), newSquare(), "", glm::vec3(0.045f, 0.05f, 0.075f));

	// ======================= 远景楼群（校园夜景剪影）=======================
	{
		struct Dist { float x, z, sx, sy, sz; float k; };
		const Dist ds[] = {
			{ -46.0f, -62.0f, 26.0f, 18.0f, 16.0f, 0.52f },
			{  44.0f, -66.0f, 22.0f, 15.0f, 14.0f, 0.46f },
			{   0.0f, -86.0f, 34.0f, 22.0f, 16.0f, 0.36f },
			{ -70.0f,  -8.0f, 18.0f, 12.0f, 26.0f, 0.44f },
			{  70.0f, -14.0f, 18.0f, 14.0f, 28.0f, 0.48f },
			{  34.0f,  92.0f, 26.0f, 16.0f, 14.0f, 0.40f },
			{ -38.0f,  94.0f, 24.0f, 13.0f, 14.0f, 0.36f },
		};
		for (size_t i = 0; i < sizeof(ds) / sizeof(ds[0]); i++) {
			const Dist& b = ds[i];
			addExtNode(root, "远景楼群", glm::vec3(b.x, b.sy * 0.5f, b.z), glm::vec3(0.0f),
				glm::vec3(b.sx, b.sy, b.sz), newCube(), "./assets/hall_distant.png",
				glm::vec3(b.k, b.k * 1.02f, b.k * 1.14f));
		}
	}

	// ======================= 外立面：正立面两翼（留出中间门洞）=======================
	{
		float wingW = X1 - DOOR_HW;					// 17.35 - 1.42 = 15.93
		float wingCx = (X1 + DOOR_HW) * 0.5f;		// 9.385
		addExtNode(root, "正立面左翼", glm::vec3(-wingCx, H * 0.5f, Z1), glm::vec3(0.0f),
			glm::vec3(wingW, H, 1.0f), newSquare(), "./assets/hall_ext_front.png", white);
		addExtNode(root, "正立面右翼", glm::vec3(wingCx, H * 0.5f, Z1), glm::vec3(0.0f),
			glm::vec3(wingW, H, 1.0f), newSquare(), "./assets/hall_ext_front.png", white);
		// 门洞上方的小墙面
		addExtNode(root, "正立面门楣", glm::vec3(0.0f, (DOOR_H + H) * 0.5f, Z1), glm::vec3(0.0f),
			glm::vec3(DOOR_HW * 2.0f, H - DOOR_H, 1.0f), newSquare(), "./assets/hall_ext_front_top.png", white);
	}
	// 左右侧立面与后立面
	addExtNode(root, "左侧立面", glm::vec3(-X1, H * 0.5f, 0.0f), glm::vec3(0.0f, -90.0f, 0.0f),
		glm::vec3(Z1 * 2.0f, H, 1.0f), newSquare(), "./assets/hall_ext_side.png", white);
	addExtNode(root, "右侧立面", glm::vec3(X1, H * 0.5f, 0.0f), glm::vec3(0.0f, 90.0f, 0.0f),
		glm::vec3(Z1 * 2.0f, H, 1.0f), newSquare(), "./assets/hall_ext_side.png", white);
	addExtNode(root, "馆后立面", glm::vec3(0.0f, H * 0.5f, -Z1), glm::vec3(0.0f, 180.0f, 0.0f),
		glm::vec3(X1 * 2.0f, H, 1.0f), newSquare(), "./assets/hall_ext_back.png", white);

	// ======================= 入口门洞：内衬 + 金属门套 + 门槛石 ========================
	{
		const glm::vec3 steel(0.24f, 0.27f, 0.34f);
		const glm::vec3 bronze(0.40f, 0.34f, 0.24f);
		// 门洞左右 / 顶部内衬（挡住中空墙体，做出墙厚感；内沿对齐馆内门洞 1.35m × 2.64m）
		const float IN_HW = 1.35f, IN_H = 2.64f;
		float rz = (HZ + Z1) * 0.5f;				// 墙厚中点 z = 11.675
		float rd = (Z1 - HZ) + 0.06f;				// 内衬深度
		addExtNode(root, "门洞左衬", glm::vec3(-IN_HW - 0.05f, IN_H * 0.5f, rz), glm::vec3(0.0f),
			glm::vec3(0.10f, IN_H, rd), newCube(), "", steel);
		addExtNode(root, "门洞右衬", glm::vec3(IN_HW + 0.05f, IN_H * 0.5f, rz), glm::vec3(0.0f),
			glm::vec3(0.10f, IN_H, rd), newCube(), "", steel);
		addExtNode(root, "门洞顶衬", glm::vec3(0.0f, IN_H + 0.05f, rz), glm::vec3(0.0f),
			glm::vec3(IN_HW * 2.0f + 0.20f, 0.10f, rd), newCube(), "", steel);
		// 门套（金属包边，略凸出墙面；内沿同样对齐 1.35m × 2.64m 门洞）
		addExtNode(root, "门套左", glm::vec3(-1.42f, (2.70f + 0.40f) * 0.5f, Z1 + 0.05f), glm::vec3(0.0f),
			glm::vec3(0.26f, 3.10f, 0.10f), newCube(), "", bronze);
		addExtNode(root, "门套右", glm::vec3(1.42f, (2.70f + 0.40f) * 0.5f, Z1 + 0.05f), glm::vec3(0.0f),
			glm::vec3(0.26f, 3.10f, 0.10f), newCube(), "", bronze);
		addExtNode(root, "门套顶", glm::vec3(0.0f, 2.72f, Z1 + 0.05f), glm::vec3(0.0f),
			glm::vec3(3.10f, 0.30f, 0.10f), newCube(), "", bronze);
		// 门槛石
		addExtNode(root, "门槛石", glm::vec3(0.0f, 0.02f, rz), glm::vec3(0.0f),
			glm::vec3(IN_HW * 2.0f, 0.06f, 0.46f), newCube(), "", glm::vec3(0.46f, 0.46f, 0.50f));
	}

	// ======================= 入口雨棚：顶板 + 木格栅吊顶 + 檐口 + 两根立柱 ========================
	{
		const float CW = 9.8f;					// 雨棚宽
		const float CD = 3.3f;					// 雨棚挑出深度
		const float CY = 3.72f;					// 雨棚板中心高度（板厚 0.42：3.51 ~ 3.93）
		const float CZ = Z1 + CD * 0.5f;		// 雨棚中心 z = 13.50
		addExtNode(root, "雨棚顶板", glm::vec3(0.0f, CY, CZ), glm::vec3(0.0f),
			glm::vec3(CW, 0.42f, CD), newCube(), "", glm::vec3(0.17f, 0.19f, 0.25f));
		// 吊顶（朝下的木格栅 + 8 盏筒灯）
		addExtNode(root, "雨棚吊顶", glm::vec3(0.0f, CY - 0.215f, CZ), glm::vec3(90.0f, 0.0f, 0.0f),
			glm::vec3(CW - 0.10f, CD - 0.10f, 1.0f), newSquare(), "./assets/hall_canopy_under.png", white);
		// 檐口（朝 +Z 的深蓝灯箱条）
		addExtNode(root, "雨棚檐口", glm::vec3(0.0f, CY, Z1 + CD + 0.012f), glm::vec3(0.0f),
			glm::vec3(CW, 0.42f, 1.0f), newSquare(), "./assets/hall_canopy_fascia.png", white);
		// 两根立柱（带竖向渐变贴图，做出圆柱明暗）+ 柱脚
		for (int i = 0; i < 2; i++) {
			float cx = (i == 0) ? -4.2f : 4.2f;
			float cz = Z1 + CD - 0.60f;			// 柱子在雨棚靠外的位置
			addExtNode(root, "雨棚立柱", glm::vec3(cx, 1.75f, cz), glm::vec3(0.0f),
				glm::vec3(0.44f, 3.50f, 0.44f), newCube(), "./assets/hall_column.png",
				glm::vec3(0.92f, 0.90f, 0.86f));
			addExtNode(root, "雨棚柱脚", glm::vec3(cx, 0.22f, cz), glm::vec3(0.0f),
				glm::vec3(0.60f, 0.44f, 0.60f), newCube(), "", glm::vec3(0.22f, 0.24f, 0.30f));
		}
	}

	// ======================= 门头招牌（雨棚上方，发光字）=======================
	addExtNode(root, "门头招牌", glm::vec3(0.0f, 5.26f, Z1 + 0.07f), glm::vec3(0.0f),
		glm::vec3(12.6f, 1.30f, 1.0f), newSquare(), "./assets/hall_sign.png", white);
	// 招牌背后垫一层略大、略厚的深色底板，有一点厚度感（前表面在招牌后面 2cm，别把字挡了）
	addExtNode(root, "招牌底板", glm::vec3(0.0f, 5.26f, Z1 + 0.02f), glm::vec3(0.0f),
		glm::vec3(12.9f, 1.56f, 0.06f), newCube(), "", glm::vec3(0.07f, 0.10f, 0.18f));

	// ======================= 屋顶 + 天窗 + 设备 + 女儿墙 ========================
	{
		// 屋面板（盖住馆内天花板 y = 6.2 之上）
		addExtNode(root, "屋顶板", glm::vec3(0.0f, H + 0.15f, 0.0f), glm::vec3(0.0f),
			glm::vec3(X1 * 2.0f, 0.30f, Z1 * 2.0f), newCube(), "", glm::vec3(0.10f, 0.11f, 0.16f));
		// 屋顶防水层（朝上的屋面）
		addExtNode(root, "屋顶面层", glm::vec3(0.0f, H + 0.31f, 0.0f), glm::vec3(90.0f, 0.0f, 0.0f),
			glm::vec3(X1 * 2.0f - 0.4f, Z1 * 2.0f - 0.4f, 1.0f), newSquare(), "./assets/hall_roof.png", white);
		// 三条发光天窗（沿 X 方向长条）
		const float skZ[3] = { -5.6f, 0.0f, 5.6f };
		for (int i = 0; i < 3; i++) {
			addExtNode(root, "天窗框", glm::vec3(0.0f, H + 0.36f, skZ[i]), glm::vec3(0.0f),
				glm::vec3(22.4f, 0.10f, 1.70f), newCube(), "", glm::vec3(0.12f, 0.13f, 0.18f));
			addExtNode(root, "天窗玻璃", glm::vec3(0.0f, H + 0.425f, skZ[i]), glm::vec3(90.0f, 0.0f, 0.0f),
				glm::vec3(22.0f, 1.36f, 1.0f), newSquare(), "./assets/hall_skylight.png", white);
		}
		// 屋顶空调 / 排风机组
		const float acX[4] = { -9.0f, -9.0f, 9.0f, 9.0f };
		const float acZ[4] = { -8.6f, 8.6f, -8.6f, 8.6f };
		for (int i = 0; i < 4; i++) {
			addExtNode(root, "屋顶空调", glm::vec3(acX[i], H + 0.66f, acZ[i]), glm::vec3(0.0f),
				glm::vec3(3.0f, 0.70f, 1.6f), newCube(), "", glm::vec3(0.26f, 0.28f, 0.34f));
		}
		// 女儿墙（四面矮墙）+ 压顶
		const glm::vec3 parCol(0.36f, 0.38f, 0.46f);
		const glm::vec3 capCol(0.56f, 0.58f, 0.66f);
		const float PH = 0.80f;					// 女儿墙高
		const float PT = 0.30f;					// 厚
		const float PCY = H + PH * 0.5f;
		addExtNode(root, "女儿墙前", glm::vec3(0.0f, PCY, Z1 - PT * 0.5f), glm::vec3(0.0f),
			glm::vec3(X1 * 2.0f, PH, PT), newCube(), "", parCol);
		addExtNode(root, "女儿墙后", glm::vec3(0.0f, PCY, -Z1 + PT * 0.5f), glm::vec3(0.0f),
			glm::vec3(X1 * 2.0f, PH, PT), newCube(), "", parCol);
		addExtNode(root, "女儿墙左", glm::vec3(-X1 + PT * 0.5f, PCY, 0.0f), glm::vec3(0.0f),
			glm::vec3(PT, PH, Z1 * 2.0f - PT * 2.0f), newCube(), "", parCol);
		addExtNode(root, "女儿墙右", glm::vec3(X1 - PT * 0.5f, PCY, 0.0f), glm::vec3(0.0f),
			glm::vec3(PT, PH, Z1 * 2.0f - PT * 2.0f), newCube(), "", parCol);
		const float CAPY = H + PH + 0.04f;
		addExtNode(root, "压顶前", glm::vec3(0.0f, CAPY, Z1 - PT * 0.5f), glm::vec3(0.0f),
			glm::vec3(X1 * 2.0f + 0.10f, 0.08f, PT + 0.10f), newCube(), "", capCol);
		addExtNode(root, "压顶后", glm::vec3(0.0f, CAPY, -Z1 + PT * 0.5f), glm::vec3(0.0f),
			glm::vec3(X1 * 2.0f + 0.10f, 0.08f, PT + 0.10f), newCube(), "", capCol);
		addExtNode(root, "压顶左", glm::vec3(-X1 + PT * 0.5f, CAPY, 0.0f), glm::vec3(0.0f),
			glm::vec3(PT + 0.10f, 0.08f, Z1 * 2.0f - PT * 2.0f), newCube(), "", capCol);
		addExtNode(root, "压顶右", glm::vec3(X1 - PT * 0.5f, CAPY, 0.0f), glm::vec3(0.0f),
			glm::vec3(PT + 0.10f, 0.08f, Z1 * 2.0f - PT * 2.0f), newCube(), "", capCol);
	}

	// ======================= 广场灯杆（4 盏，摆在广场两侧，别挡住正门）=======================
	{
		const float lx[4] = { -21.0f, 21.0f, -30.0f, 30.0f };
		const float lz[4] = { 24.0f, 24.0f, 42.0f, 42.0f };
		const glm::vec3 poleDim(0.52f, 0.52f, 0.56f);
		for (int i = 0; i < 4; i++) {
			// 杆身：圆柱轴向是 z，绕 x 转 90° 立起来（半高 2.0 → 总高 4.0）
			addExtNode(root, "广场灯杆", glm::vec3(lx[i], 2.0f, lz[i]), glm::vec3(90.0f, 0.0f, 0.0f),
				glm::vec3(1.0f), newCylinder(12, 0.09f, 2.0f), "./assets/hall_column.png", poleDim);
			addExtNode(root, "广场灯座", glm::vec3(lx[i], 0.15f, lz[i]), glm::vec3(0.0f),
				glm::vec3(0.32f, 0.30f, 0.32f), newCube(), "", glm::vec3(0.20f, 0.22f, 0.28f));
			// 发光灯球 + 灯帽
			addExtNode(root, "广场灯球", glm::vec3(lx[i], 4.26f, lz[i]), glm::vec3(0.0f),
				glm::vec3(1.0f), newSphere(0.26f, 16, 12), "", glm::vec3(1.00f, 0.88f, 0.62f));
			addExtNode(root, "广场灯帽", glm::vec3(lx[i], 4.58f, lz[i]), glm::vec3(0.0f),
				glm::vec3(0.58f, 0.07f, 0.58f), newCube(), "", glm::vec3(0.16f, 0.18f, 0.24f));
		}
	}

	// ======================= 入口两侧花坛（石沿 + 深绿灌木）=======================
	{
		const float px[2] = { -5.8f, 5.8f };
		for (int i = 0; i < 2; i++) {
			addExtNode(root, "花坛石沿", glm::vec3(px[i], 0.24f, 18.2f), glm::vec3(0.0f),
				glm::vec3(2.6f, 0.48f, 1.4f), newCube(), "./assets/hall_column.png",
				glm::vec3(0.42f, 0.44f, 0.50f));
			addExtNode(root, "花坛灌木", glm::vec3(px[i], 0.72f, 18.2f), glm::vec3(0.0f),
				glm::vec3(2.3f, 0.60f, 1.1f), newCube(), "", glm::vec3(0.07f, 0.19f, 0.12f));
		}
	}
}

// ---------------------------------------------------------------------------
// 搭整座球馆
// ---------------------------------------------------------------------------
void buildHall(SceneNode* parent)
{
	hallRoot = addNode("深圳大学北区乒乓球馆", parent, glm::vec3(0.0f), glm::vec3(0.0f), glm::vec3(1.0f));

	const float HX = HALL_HX, HZ = HALL_HZ, H = HALL_H;
	const float WX = HX * 2.0f, WZ = HZ * 2.0f;

	// ======================= 地面（紫色反光地胶）=======================
	SceneNode* floor = addMeshNode("球馆地面", hallRoot, glm::vec3(0.0f, 0.0f, 0.0f),
		glm::vec3(90.0f, 0.0f, 0.0f), glm::vec3(WX, WZ, 1.0f),
		newSquare(), "./assets/hall_floor.png", glm::vec3(1.0f), 0.42f, 64.0f, 0);
	floor->castShadow = 0;
	floor->reflective = 1;				// 采样倒影（镜像场景）

	// ======================= 墙与天花板 =======================
	addMeshNode("球馆后墙", hallRoot, glm::vec3(0.0f, H * 0.5f, -HZ), glm::vec3(0.0f),
		glm::vec3(WX, H, 1.0f), newSquare(), "./assets/hall_wall.png", glm::vec3(1.0f), 0.05f, 8.0f, 0)->castShadow = 0;
	// 前墙：正中留出 2.70m × 2.64m 的入口门洞（左 / 右 / 上三块拼起来），
	// 人才能真的从大门走出球馆到广场上
	{
		const float DHW = 1.35f, DH = 2.64f;
		float lw = HX - DHW;						// 单侧墙宽 15.65
		addMeshNode("球馆前墙左", hallRoot, glm::vec3(-(DHW + lw * 0.5f), H * 0.5f, HZ), glm::vec3(0.0f, 180.0f, 0.0f),
			glm::vec3(lw, H, 1.0f), newSquare(), "./assets/hall_wall.png", glm::vec3(1.0f), 0.05f, 8.0f, 0)->castShadow = 0;
		addMeshNode("球馆前墙右", hallRoot, glm::vec3(DHW + lw * 0.5f, H * 0.5f, HZ), glm::vec3(0.0f, 180.0f, 0.0f),
			glm::vec3(lw, H, 1.0f), newSquare(), "./assets/hall_wall.png", glm::vec3(1.0f), 0.05f, 8.0f, 0)->castShadow = 0;
		addMeshNode("球馆前墙门楣", hallRoot, glm::vec3(0.0f, (DH + H) * 0.5f, HZ), glm::vec3(0.0f, 180.0f, 0.0f),
			glm::vec3(DHW * 2.0f, H - DH, 1.0f), newSquare(), "./assets/hall_wall.png", glm::vec3(1.0f), 0.05f, 8.0f, 0)->castShadow = 0;
	}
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
	float curtainX[4] = { -14.3f, -4.7f, 4.7f, 14.3f };
	for (int i = 0; i < 4; i++) {
		addMeshNode("米色窗帘", hallRoot, glm::vec3(curtainX[i], 3.15f, -HZ + 0.08f), glm::vec3(0.0f),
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
			pl.color = glm::vec3(0.55f, 0.50f, 0.42f);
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

		// 两张侧挡板（蓝底深圳大学校徽），摆在长椅外侧，不挡人走动
		sprintf(nm, "挡板%02d_L", i + 1);
		buildBarrier(nm, hallRoot, c + glm::vec3(-3.15f, 0.38f, 0.0f), 0.0f);
		sprintf(nm, "挡板%02d_R", i + 1);
		buildBarrier(nm, hallRoot, c + glm::vec3(3.15f, 0.38f, 0.0f), 0.0f);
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

	// ======================= 入口大门（前墙正中）=======================
	// 门框做成「左 / 右 / 上」三根门套条（中间是空的，门洞才通）
	{
		const glm::vec3 frameCol(0.16f, 0.18f, 0.22f);
		addMeshNode("入口门框左", hallRoot, glm::vec3(-1.32f, 1.32f, HZ - 0.06f), glm::vec3(0.0f),
			glm::vec3(0.10f, 2.64f, 0.10f), newCube(), "", frameCol, 0.3f, 32.0f, 0)->castShadow = 0;
		addMeshNode("入口门框右", hallRoot, glm::vec3(1.32f, 1.32f, HZ - 0.06f), glm::vec3(0.0f),
			glm::vec3(0.10f, 2.64f, 0.10f), newCube(), "", frameCol, 0.3f, 32.0f, 0)->castShadow = 0;
		addMeshNode("入口门框顶", hallRoot, glm::vec3(0.0f, 2.60f, HZ - 0.06f), glm::vec3(0.0f),
			glm::vec3(2.74f, 0.10f, 0.10f), newCube(), "", frameCol, 0.3f, 32.0f, 0)->castShadow = 0;
	}
	for (int i = 0; i < 2; i++) {
		float dx = (i == 0) ? -0.62f : 0.62f;
		SceneNode* leaf = addMeshNode("入口玻璃门", hallRoot, glm::vec3(dx, 1.28f, HZ - 0.12f), glm::vec3(0.0f),
			glm::vec3(1.16f, 2.50f, 0.05f), newCube(), "", glm::vec3(0.34f, 0.46f, 0.58f), 0.85f, 96.0f, 0);
		leaf->castShadow = 0;
		leaf->alpha = 0.42f;					// 半透明玻璃：主通道跳过，改由 hallDrawGlass() 开混合单独画
		leaf->visible = 0;
		hallDoorLeaf[i] = leaf;
	}
	hallDoorOpen = 0.0f;
	// 门顶绿色「出口」小灯箱（自发光，给入口一个视觉锚点）
	addMeshNode("出口灯箱", hallRoot, glm::vec3(0.0f, 2.95f, HZ - 0.10f), glm::vec3(0.0f),
		glm::vec3(0.9f, 0.26f, 0.08f), newCube(), "", glm::vec3(0.15f, 0.95f, 0.45f), 0.0f, 8.0f, 1)->castShadow = 0;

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

	// ======================= 馆外建筑外观（外墙/屋顶/雨棚/招牌/广场/远景）=======================
	buildHallExterior(hallRoot);

	// ======================= 阴影贴图：覆盖整座球馆 =======================
	initShadowMap(glm::vec3(0.0f, 0.0f, 0.0f), HX, HZ);

	// ======================= 主光源 / 环境光 / 雾（球馆口径）=======================
	// 主光源放在馆顶正中偏前，主要任务是「产生阴影 + 给一点基础亮度」，
	// 真正把馆内照亮的是上面 12 盏吊灯点光源
	lightPos = glm::vec3(2.0f, 8.5f, 2.5f);
	lightColor = glm::vec3(0.42f, 0.40f, 0.38f);
	ambientColor = glm::vec3(0.30f, 0.28f, 0.34f);
	gFogColor = glm::vec3(0.10f, 0.09f, 0.14f);
	gFogDensity = 0.012f;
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
	// 人已经站在馆外时不做拾取：别隔着一堵外墙把馆里的球台点亮了
	if (rayOrigin.z - hallOrigin().z > HALL_HZ + 0.1f) return -1;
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
// 入口玻璃门自动滑动
//   dt        —— float，本帧时间（秒）
//   playerPos —— 世界坐标：角色脚底位置
// 说明：门洞中心在球馆自身坐标 (0, HALL_HZ)，换算成世界坐标要加 hallOrigin()；
//       角色离门 2.6 米内目标「全开」，否则「关上」，以每秒 3.2 的速度平滑过渡，
//       两扇门叶从 ±0.62 滑到 ±1.70（正好退到门框两侧的墙后面）。
// ---------------------------------------------------------------------------
void hallUpdateDoors(float dt, const glm::vec3& playerPos)
{
	if (hallDoorLeaf[0] == NULL || hallDoorLeaf[1] == NULL) return;
	glm::vec3 local = playerPos - hallOrigin();
	float dx = local.x;
	float dz = local.z - HALL_HZ;
	bool nearDoor = (dx * dx + dz * dz) < (2.6f * 2.6f);

	float target = nearDoor ? 1.0f : 0.0f;
	float step = dt * 3.2f;
	if (hallDoorOpen < target) hallDoorOpen += step;
	if (hallDoorOpen > target) hallDoorOpen -= step;
	if (hallDoorOpen < 0.0f) hallDoorOpen = 0.0f;
	if (hallDoorOpen > 1.0f) hallDoorOpen = 1.0f;

	// 缓动一点，开关门带点加减速
	float k = hallDoorOpen * hallDoorOpen * (3.0f - 2.0f * hallDoorOpen);
	hallDoorLeaf[0]->position.x = -0.62f - 1.08f * k;
	hallDoorLeaf[1]->position.x = 0.62f + 1.08f * k;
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
// 画入口的半透明玻璃门（开混合、不写深度）
// 必须在主场景 drawNode 之后、hallDrawOverlay 之前调；
// 门叶平时 visible=0，主绘制通道不画它们，只在这里单独画一遍，才能透出馆内的灯光
// ---------------------------------------------------------------------------
void hallDrawGlass()
{
	if (hallDoorLeaf[0] == NULL || hallDoorLeaf[1] == NULL) return;
	if (hallRoot == NULL || !hallRoot->visible) return;

	glEnable(GL_BLEND);
	glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
	glDepthMask(GL_FALSE);
	glm::mat4 rootWorld = worldMatrix(hallRoot);
	for (int i = 0; i < 2; i++) {
		hallDoorLeaf[i]->visible = 1;
		drawNode(hallDoorLeaf[i], rootWorld);
		hallDoorLeaf[i]->visible = 0;
	}
	glDepthMask(GL_TRUE);
	glDisable(GL_BLEND);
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