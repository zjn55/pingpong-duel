// ===========================================================================
// world/Scene.cpp —— 场景搭建（房间 / 球桌 / 长椅 / 吊灯 / 比分牌 / 小人）
// ===========================================================================
#include "Angel.h"
#include "Scene.h"
#include "../core/SceneGraph.h"
#include "../core/Renderer.h"
#include "Person.h"
#include "Scoreboard.h"
#include "TriMesh.h"
#include "MeshPainter.h"
#include "../core/Globals.h"
#include "../game/Match.h"
#include "../game/Appearance.h"
#include <cmath>
#include <cstdio>
#include "../core/Meshes.h"
// ---------------------------------------------------------------------------
// 造一条长木椅（默认沿 X 方向摆；yaw = 90° 时沿 Z 方向摆）
// 层级：场景 → 木椅 → 座板 / 椅腿
// ---------------------------------------------------------------------------
void buildBench(const std::string& name, SceneNode* parent, const glm::vec3& position, float yaw)
{
	const glm::vec3 wood(0.62f, 0.44f, 0.26f);

	SceneNode* bench = addNode(name, parent, position, glm::vec3(0.0f, yaw, 0.0f), glm::vec3(1.0f));

	// 座面用三条木板拼，能看到板缝
	for (int i = -1; i <= 1; i++) {
		char part[32];
		sprintf(part, "座板%d", i + 2);
		addMeshNode(part, bench,
			glm::vec3(0.0f, 0.44f, (float)i * 0.125f), glm::vec3(0.0f),
			glm::vec3(2.0f, 0.045f, 0.105f),
			newCube(), "./assets/wood.png", wood, 0.15f, 24.0f, 0);
	}

	// 座面下的一根横撑
	addMeshNode("横撑", bench,
		glm::vec3(0.0f, 0.27f, 0.0f), glm::vec3(0.0f),
		glm::vec3(1.86f, 0.05f, 0.05f),
		newCube(), "./assets/wood.png", wood, 0.15f, 24.0f, 0);

	// 四条椅腿
	float legX = 0.88f, legZ = 0.13f;
	for (int i = 0; i < 4; i++) {
		float sx = (i % 2 == 0) ? -1.0f : 1.0f;
		float sz = (i < 2) ? -1.0f : 1.0f;
		char part[32];
		sprintf(part, "椅腿%d", i + 1);
		addMeshNode(part, bench,
			glm::vec3(sx * legX, 0.215f, sz * legZ), glm::vec3(0.0f),
			glm::vec3(0.07f, 0.43f, 0.07f),
			newCube(), "./assets/wood.png", wood, 0.15f, 24.0f, 0);
	}
}
// ---------------------------------------------------------------------------
// 构造场景
// ---------------------------------------------------------------------------

// ---------------------------------------------------------------------------
// 在躯干正面贴一块深圳大学校徽（就是「衣服上的 logo」）
// 参数：rig —— PersonRig&，要贴校徽的小人骨架
//
// 注意两件事：
//   1) 子节点会继承躯干的非均匀缩放（0.34 × 0.42 × 0.20），
//      所以位置要除以缩放（-0.10 / 0.20 = -0.5 才是躯干正面），
//      尺寸也要反缩放，否则贴图会被拉成长方形。
//   2) 平面法向默认朝 +Z，小人朝 -Z，要绕 Y 转 180° 才朝外；
//      180° 旋转会把贴图左右镜像，所以用预先镜像过的 szu_logo_sign.png。
// ---------------------------------------------------------------------------
static void attachChestLogo(PersonRig& rig)
{
	if (rig.torso == NULL) return;

	const float logoSize = 0.16f;					// 校徽在躯干局部坐标里的边长（米）
	SceneNode* logo = addMeshNode("胸前校徽", rig.torso,
		glm::vec3(0.0f, 0.05f, -0.505f), glm::vec3(0.0f, 180.0f, 0.0f),
		glm::vec3(logoSize / 0.34f, logoSize / 0.42f, 1.0f),
		newSquare(), "./assets/szu_logo_sign.png", glm::vec3(1.0f), 0.05f, 8.0f, 0);
	logo->castShadow = 0;							// 衣服上的贴图不投影
}

// 尺寸常量（单位：米，乒乓球台标准尺寸）
const float TABLE_LENGTH = 2.74f;	// 沿 Z 方向
const float TABLE_WIDTH = 1.525f;	// 沿 X 方向
const float TABLE_HEIGHT = 0.76f;	// 台面高度
const float TABLE_THICK = 0.04f;	// 台面厚度
const float NET_HEIGHT = 0.1525f;	// 球网高度

// 房间尺寸
const float ROOM_SIZE = 16.0f;		// 房间地面边长
const float ROOM_HALF = 8.0f;		// 房间半边长（墙的位置）
const float ROOM_HEIGHT = 4.6f;		// 层高（天花板高度，加高后空间更开阔）

// 造一个击球范围盒（定义在文件末尾；两侧各一个，颜色不同）
static SceneNode* buildReachBox(const glm::vec3& color);

void buildScene()
{
	// 先把两个人的起始站位定好（小人节点要按这个位置建）
	matchInitPositions();
	// 颜色
	const glm::vec3 tableColor(0.09f, 0.26f, 0.47f);	// 深蓝色台面
	const glm::vec3 lineColor(0.95f, 0.95f, 0.95f);		// 白线
	const glm::vec3 metalColor(0.20f, 0.21f, 0.23f);	// 桌腿金属
	const glm::vec3 netColor(0.85f, 0.86f, 0.88f);		// 球网
	const glm::vec3 floorColor(0.42f, 0.40f, 0.36f);	// 地面

	// ---- 根节点：整个世界 ----
	rootNode = addNode("场景", NULL, glm::vec3(0.0f), glm::vec3(0.0f), glm::vec3(1.0f));

	// ---- 地面 ----
	addMeshNode("地面", rootNode,
		glm::vec3(0.0f, 0.0f, 0.0f), glm::vec3(90.0f, 0.0f, 0.0f), glm::vec3(ROOM_SIZE, ROOM_SIZE, 1.0f),
		newSquare(), "./assets/floor.png", glm::vec3(1.0f), 0.02f, 8.0f, 0);

	// ======================= 房间（墙 + 天花板）=======================
	// 平面默认位于 XY 平面、法向朝 +Z，靠旋转把它摆到需要的位置
	addMeshNode("后墙", rootNode,
		glm::vec3(0.0f, ROOM_HEIGHT * 0.5f, -ROOM_HALF), glm::vec3(0.0f),
		glm::vec3(ROOM_SIZE, ROOM_HEIGHT, 1.0f),
		newSquare(), "./assets/wall.png", glm::vec3(1.0f), 0.02f, 8.0f, 0);
	addMeshNode("前墙", rootNode,
		glm::vec3(0.0f, ROOM_HEIGHT * 0.5f, ROOM_HALF), glm::vec3(0.0f, 180.0f, 0.0f),
		glm::vec3(ROOM_SIZE, ROOM_HEIGHT, 1.0f),
		newSquare(), "./assets/wall.png", glm::vec3(1.0f), 0.02f, 8.0f, 0);
	addMeshNode("左墙", rootNode,
		glm::vec3(-ROOM_HALF, ROOM_HEIGHT * 0.5f, 0.0f), glm::vec3(0.0f, 90.0f, 0.0f),
		glm::vec3(ROOM_SIZE, ROOM_HEIGHT, 1.0f),
		newSquare(), "./assets/wall.png", glm::vec3(1.0f), 0.02f, 8.0f, 0);
	addMeshNode("右墙", rootNode,
		glm::vec3(ROOM_HALF, ROOM_HEIGHT * 0.5f, 0.0f), glm::vec3(0.0f, -90.0f, 0.0f),
		glm::vec3(ROOM_SIZE, ROOM_HEIGHT, 1.0f),
		newSquare(), "./assets/wall.png", glm::vec3(1.0f), 0.02f, 8.0f, 0);
	addMeshNode("天花板", rootNode,
		glm::vec3(0.0f, ROOM_HEIGHT, 0.0f), glm::vec3(90.0f, 0.0f, 0.0f),
		glm::vec3(ROOM_SIZE, ROOM_SIZE, 1.0f),
		newSquare(), "./assets/wall.png", glm::vec3(0.85f, 0.85f, 0.88f), 0.0f, 8.0f, 0);

	// ======================= 球桌（层级 2~4 层）=======================
	SceneNode* table = addNode("球桌", rootNode,
		glm::vec3(0.0f, 0.0f, 0.0f), glm::vec3(0.0f), glm::vec3(1.0f));

	// ---- 第 3 层：桌面组 ----
	SceneNode* surface = addNode("桌面组", table,
		glm::vec3(0.0f, 0.0f, 0.0f), glm::vec3(0.0f), glm::vec3(1.0f));

	// 台面
	addMeshNode("台面", surface,
		glm::vec3(0.0f, TABLE_HEIGHT - TABLE_THICK * 0.5f, 0.0f), glm::vec3(0.0f),
		glm::vec3(TABLE_WIDTH, TABLE_THICK, TABLE_LENGTH),
		newCube(), "", tableColor, 0.35f, 42.0f, 0);

	// ---- 第 4 层：台面白线（边线 4 条 + 中线 1 条）----
	float lineY = TABLE_HEIGHT + 0.002f;
	float lineW = 0.02f;
	// 两侧边线（沿 Z）
	addMeshNode("左边线", surface,
		glm::vec3(-TABLE_WIDTH * 0.5f + lineW * 0.5f, lineY, 0.0f), glm::vec3(0.0f),
		glm::vec3(lineW, 0.002f, TABLE_LENGTH),
		newCube(), "", lineColor, 0.1f, 16.0f, 0);
	addMeshNode("右边线", surface,
		glm::vec3(TABLE_WIDTH * 0.5f - lineW * 0.5f, lineY, 0.0f), glm::vec3(0.0f),
		glm::vec3(lineW, 0.002f, TABLE_LENGTH),
		newCube(), "", lineColor, 0.1f, 16.0f, 0);
	// 两端端线（沿 X）
	addMeshNode("前端线", surface,
		glm::vec3(0.0f, lineY, TABLE_LENGTH * 0.5f - lineW * 0.5f), glm::vec3(0.0f),
		glm::vec3(TABLE_WIDTH, 0.002f, lineW),
		newCube(), "", lineColor, 0.1f, 16.0f, 0);
	addMeshNode("后端线", surface,
		glm::vec3(0.0f, lineY, -TABLE_LENGTH * 0.5f + lineW * 0.5f), glm::vec3(0.0f),
		glm::vec3(TABLE_WIDTH, 0.002f, lineW),
		newCube(), "", lineColor, 0.1f, 16.0f, 0);
	// 中线（沿 Z，把台面分成左右两半）
	addMeshNode("中线", surface,
		glm::vec3(0.0f, lineY, 0.0f), glm::vec3(0.0f),
		glm::vec3(lineW, 0.002f, TABLE_LENGTH),
		newCube(), "", lineColor, 0.1f, 16.0f, 0);

	// ---- 第 3 层：桌腿（4 条，属于球桌的直接子节点）----
	float legH = TABLE_HEIGHT - TABLE_THICK;
	float legOffsetX = TABLE_WIDTH * 0.5f - 0.10f;
	float legOffsetZ = TABLE_LENGTH * 0.5f - 0.14f;
	addMeshNode("桌腿01", table, glm::vec3(-legOffsetX, legH * 0.5f, -legOffsetZ), glm::vec3(0.0f), glm::vec3(0.05f, legH, 0.05f), newCube(), "", metalColor, 0.5f, 64.0f, 0);
	addMeshNode("桌腿02", table, glm::vec3(legOffsetX, legH * 0.5f, -legOffsetZ), glm::vec3(0.0f), glm::vec3(0.05f, legH, 0.05f), newCube(), "", metalColor, 0.5f, 64.0f, 0);
	addMeshNode("桌腿03", table, glm::vec3(-legOffsetX, legH * 0.5f, legOffsetZ), glm::vec3(0.0f), glm::vec3(0.05f, legH, 0.05f), newCube(), "", metalColor, 0.5f, 64.0f, 0);
	addMeshNode("桌腿04", table, glm::vec3(legOffsetX, legH * 0.5f, legOffsetZ), glm::vec3(0.0f), glm::vec3(0.05f, legH, 0.05f), newCube(), "", metalColor, 0.5f, 64.0f, 0);

	// ---- 第 3 层：球网组 ----
	SceneNode* net = addNode("球网组", table,
		glm::vec3(0.0f, TABLE_HEIGHT, 0.0f), glm::vec3(0.0f), glm::vec3(1.0f));

	// 第 4 层：网面（略宽于台面，标准 1.83 米）
	float netTop = NET_HEIGHT * 0.5f;
	addMeshNode("网面", net,
		glm::vec3(0.0f, netTop, 0.0f), glm::vec3(0.0f),
		glm::vec3(1.83f, NET_HEIGHT, 0.006f),
		newCube(), "", netColor, 0.05f, 8.0f, 0);
	// 第 4 层：两根网柱
	addMeshNode("网柱左", net,
		glm::vec3(-0.9f, NET_HEIGHT * 0.5f, 0.0f), glm::vec3(90.0f, 0.0f, 0.0f),
		glm::vec3(1.0f, 1.0f, 1.0f),
		newCylinder(16, 0.012f, 0.085f), "", metalColor, 0.5f, 64.0f, 0);
	addMeshNode("网柱右", net,
		glm::vec3(0.9f, NET_HEIGHT * 0.5f, 0.0f), glm::vec3(90.0f, 0.0f, 0.0f),
		glm::vec3(1.0f, 1.0f, 1.0f),
		newCylinder(16, 0.012f, 0.085f), "", metalColor, 0.5f, 64.0f, 0);

	// ======================= 吊灯（层级 2~4 层）=======================
	SceneNode* lamp = addNode("吊灯", rootNode,
		glm::vec3(0.0f, 0.0f, 0.0f), glm::vec3(0.0f), glm::vec3(1.0f));

	// 吊线：从天花板垂到灯罩顶部（灯罩顶点在 y = 2.86，天花板在 y = 3.6）
	addMeshNode("吊线", lamp,
		glm::vec3(0.0f, 2.86f + (ROOM_HEIGHT - 2.86f) * 0.5f, 0.0f), glm::vec3(90.0f, 0.0f, 0.0f),
		glm::vec3(1.0f),
		newCylinder(12, 0.006f, (ROOM_HEIGHT - 2.86f) * 0.5f), "", metalColor, 0.2f, 32.0f, 0);

	// ---- 第 3 层：灯罩组 ----
	SceneNode* shadeGroup = addNode("灯罩组", lamp,
		glm::vec3(0.0f, 2.62f, 0.0f), glm::vec3(0.0f), glm::vec3(1.0f));

	// ---- 第 4 层：灯罩 ----
	// 圆锥的底面在局部 z = 0、顶点在 z = height，轴向为 +Z；
	// 绕 X 轴旋转 -90° 后轴向变成 +Y，即底面（大口）朝下、顶点朝上，正好是灯罩的样子
	addMeshNode("灯罩", shadeGroup,
		glm::vec3(0.0f, 0.0f, 0.0f), glm::vec3(-90.0f, 0.0f, 0.0f),
		glm::vec3(1.0f),
		newCone(32, 0.30f, 0.24f), "", glm::vec3(0.80f, 0.78f, 0.74f), 0.25f, 24.0f, 0);

	// ---- 第 4 层：灯泡（自发光，不参与光照），挂在灯罩开口下方 ----
	addMeshNode("灯泡", shadeGroup,
		glm::vec3(0.0f, -0.02f, 0.0f), glm::vec3(0.0f),
		glm::vec3(1.0f),
		newSphere(0.075f, 24, 16), "", glm::vec3(1.0f, 0.95f, 0.78f), 0.0f, 8.0f, 1);

	// 点光源就放在灯泡的位置（灯罩组 y = 2.62，灯泡局部 -0.02 → 2.60）
	lightPos = glm::vec3(0.0f, 2.60f, 0.0f);

	// ---- 哪些物体不参与投影 ----
	// 地面/墙/天花板本身就是承接阴影的面；
	// 吊灯的各部件和光源几乎同高，投影会被拉到无穷远，必须排除
	for (size_t i = 0; i < allNodes.size(); i++) {
		SceneNode* n = allNodes[i];
		if (n->name == "地面" || n->name == "后墙" || n->name == "前墙" ||
			n->name == "左墙" || n->name == "右墙" || n->name == "天花板" ||
			n->name == "吊线" || n->name == "灯罩" || n->name == "灯泡") {
			n->castShadow = 0;
		}
	}

	// 光源位置确定后，算出地面阴影的投影矩阵
	shadowMatrix = buildShadowMatrix(lightPos);

	// ---- 乒乓球 ----
	// 注意：这里的半径只影响「看起来多大」；物理半径是 Ball.cpp 里的 BALL_RADIUS（0.028）。
	// 画得比物理略大一圈（0.032），球员视角下才不至于小成一个像素点。
	ballNode = addMeshNode("乒乓球", rootNode,
		glm::vec3(0.0f, TABLE_HEIGHT + 0.05f, 0.75f), glm::vec3(0.0f),
		glm::vec3(1.0f),
		newSphere(0.032f, 20, 14), "", lookLocal.ball, 0.4f, 48.0f, 0);
	ballInit(ballNode);			// 交给 game/Ball 管理（位置由 ballReset 决定）

	// ---- 球的落地影子（半透明圆盘）----
	// 单独挂在场景根上、不进主绘制通道：它每帧都要按球的高度重新定位，
	// 由 main.cpp 在最后用「开混合、不写深度」的方式叠一层，
	// 玩家视角里就能看出球离自己多远、飞多高。
	// 用一个被压扁的球当圆盘（圆柱网格没有端盖，从上方看是一条线，不能用）。
	ballShadowNode = addMeshNode("球影", rootNode,
		glm::vec3(0.0f, 0.004f, 0.0f), glm::vec3(0.0f),
		glm::vec3(0.0f),						// 一开始缩成 0（球握在手里，不画）
		newSphere(0.075f, 24, 12), "",
		glm::vec3(0.01f, 0.015f, 0.01f), 0.0f, 1.0f, 1);
	ballShadowNode->alpha = 0.45f;
	ballShadowNode->castShadow = 0;				// 影子本身不再投影

	// ---- 球的运动拖影（BALL_TRAIL_COUNT 颗半透明小球）----
	// 球每帧走 0.1~0.2 米，比球径（0.056 米）大好几倍，屏幕上就成了一串分离的点。
	// 这里在球身后按固定间距摆一圈淡出的小球，把「点」连成一条线。
	// 同样不进主绘制通道，由 main.cpp 用开混合的方式单独画一遍。
	for (int i = 0; i < BALL_TRAIL_COUNT; ++i) {
		char nm[32];
		sprintf_s(nm, "球影迹%d", i);
		ballTrailNodes[i] = addMeshNode(nm, rootNode,
			glm::vec3(0.0f), glm::vec3(0.0f),
			glm::vec3(0.0f),					// 先缩成 0，等球真飞起来再亮
			newSphere(0.031f, 12, 8), "",
			lookLocal.trail, 0.0f, 1.0f, 1);
		ballTrailNodes[i]->alpha = 0.0f;
		ballTrailNodes[i]->castShadow = 0;
	}

	// ======================= 两条长木椅（球桌左右两侧，离球桌较远）=======================
	// 球桌沿 Z 方向长 2.74、沿 X 方向宽 1.525，所以椅子摆在 ±X 侧、旋转 90° 与球桌平行
	buildBench("木椅_左侧", rootNode, glm::vec3(-2.85f, 0.0f, 0.0f), 90.0f);
	buildBench("木椅_右侧", rootNode, glm::vec3(2.85f, 0.0f, 0.0f), 90.0f);

	// ======================= 桌旁立式七段数码管比分牌 =======================
	// 摆在球桌左侧（玩家视角屏幕左边，世界 -X 侧）的长椅前面，整块牌子转 90°，
	// 面板正对球桌，像正式比赛的计分器那样立在场地边上
	buildScoreboard(rootNode, glm::vec3(-2.35f, 0.0f, 0.0f), 90.0f);
	// ======================= 两个小人 =======================
	// 玩家站在 +Z 这边、面朝球桌（默认朝 -Z，所以不用转）
	playerRig = buildPerson("玩家小人", rootNode, playerState.pos, glm::vec3(0.20f, 0.42f, 0.78f), 0.0f);
	// AI 站在 -Z 这边，转 180° 面朝球桌
	aiRig = buildPerson("AI小人", rootNode, aiState.pos, glm::vec3(0.78f, 0.26f, 0.24f), 180.0f);

	// 深圳大学校徽贴在两个小人的衣服胸口上（不再是挂墙上）
	attachChestLogo(playerRig);
	attachChestLogo(aiRig);

	// ======================= 场下观战的两个小人 =======================
	// 多人房间：两条长椅除了「局间休息」的两个位置，另外各留一个位置给排队的观战者。
	// 平时藏起来（visible = 0），有人下场才出现并坐下（见 Match.cpp 的 benchUpdate）。
	benchRig[0] = buildPerson("观战者A", rootNode, glm::vec3(2.72f, -0.02f, -0.62f), glm::vec3(0.30f, 0.62f, 0.52f), 90.0f);
	benchRig[1] = buildPerson("观战者B", rootNode, glm::vec3(-2.72f, -0.02f, 0.62f), glm::vec3(0.54f, 0.40f, 0.72f), -90.0f);
	for (int i = 0; i < 2; i++) {
		if (benchRig[i].root != NULL) benchRig[i].root->visible = 0;
		poseSit(benchRig[i], 1.0f);
	}

	// 脸：按「本机 / 对面」两套外观各贴一张表情包（联机时对面用对面上传的头像）
	lookApplyFaces();

	// ======================= 击球范围可视化盒子 =======================
	// 层级：场景 → 击球范围盒（父节点只做缩放）→ 12 根边框 + 1 个半透明填充体
	// 父节点在单位空间里是 1×1×1，运行时 scale = (2*halfX, 2*halfY, 2*halfZ)；
	// 故意不挂在 rootNode 下面：主绘制通道不会画它，
	// 由 main.cpp 在最后单独做一次「半透明、不写深度」的叠加绘制。
	// 两个盒子：0 号位（近端 / 自己）青色，1 号位（远端 / 对手）橙色，一眼能分开
	reachBoxNode = buildReachBox(glm::vec3(0.15f, 1.00f, 1.00f));
	reachBoxNode2 = buildReachBox(glm::vec3(1.00f, 0.55f, 0.15f));

	// ======================= 道具赛：立起的一面「三格透明墙」=======================
	// 每局结束选道具时，玩家发球让球从这面墙里穿过去；穿过哪一格，就拿那一格的道具。
	// 墙是半透明、不参与碰撞的（球直接穿过去），所以不会影响发球轨迹。
	// 三格的横向范围刻意和 Ball.cpp 的 shotTarget 落点区间对齐，
	// 这样 R / F / V 分别对应「左 / 中 / 右」，玩家按哪个键，球就从对应那一格穿过去：
	//   R → 落点 x ∈ [-0.60, -0.28] → 左格（x ∈ [-0.60, -0.26]）
	//   F → 落点 x ∈ [-0.24, +0.24] → 中格（x ∈ [-0.26, +0.26]）
	//   V → 落点 x ∈ [+0.28, +0.60] → 右格（x ∈ [+0.26, +0.60]）
	static const glm::vec3 PAD_COLOR[3] = {
		glm::vec3(0.95f, 0.28f, 0.26f),		// 左（红）= 球拍变大
		glm::vec3(0.96f, 0.78f, 0.22f),		// 中（黄）= 对手变小
		glm::vec3(0.26f, 0.62f, 0.96f)		// 右（蓝）= 力量 +30%
	};
	static const float PAD_CX[3] = { -0.43f, 0.0f, 0.43f };		// 每一格的中心
	static const float PAD_W[3]  = { 0.34f, 0.52f, 0.34f };		// 每一格的宽度（中间的更宽，正好罩住中间那块落点区）
	for (int i = 0; i < 3; i++) {
		char nm[32];
		sprintf_s(nm, "道具墙%d", i);
		itemPad[i] = addMeshNode(nm, rootNode,
			glm::vec3(PAD_CX[i], TABLE_HEIGHT + 0.45f, ITEM_WALL_Z), glm::vec3(0.0f),
			glm::vec3(PAD_W[i], 0.90f, 0.02f),			// 1×1×1 立方体压成一块竖着的薄板
			newCube(), "",
			PAD_COLOR[i], 0.0f, 1.0f, 1);				// unlit：不受光照，颜色更干净
		itemPad[i]->alpha = 0.16f;						// 半透明，隔着墙能看到对面的人
		itemPad[i]->castShadow = 0;
		itemPad[i]->visible = 0;
	}
}

// ---------------------------------------------------------------------------
// 造一个击球范围盒（1 号位 / 0 号位各一个，颜色不同）
// 参数：color —— const glm::vec3&，边框与填充体的颜色
// 返回：SceneNode*，盒子的父节点（运行时只用改它的 position / scale）
// ---------------------------------------------------------------------------
static SceneNode* buildReachBox(const glm::vec3& color)
{
	SceneNode* box = addNode("击球范围", NULL,
		glm::vec3(0.0f, 1.0f, 2.0f), glm::vec3(0.0f), glm::vec3(0.9f));

	// 填充体：淡淡一层，表示这是个「体积」而不是空架子
	SceneNode* reachFill = addMeshNode("范围体", box,
		glm::vec3(0.0f), glm::vec3(0.0f), glm::vec3(1.0f),
		newCube(), "", color, 0.0f, 8.0f, 1);
	reachFill->alpha = 0.10f;
	reachFill->castShadow = 0;

	// 12 根边框：4 根沿 X、4 根沿 Y、4 根沿 Z，粗 0.03（单位空间比例）
	const float bt = 0.03f;
	struct EdgeBar { glm::vec3 pos; glm::vec3 scale; };
	EdgeBar bars[12] = {
		{ glm::vec3(0.0f, -0.5f, -0.5f), glm::vec3(1.0f, bt, bt) },
		{ glm::vec3(0.0f, -0.5f,  0.5f), glm::vec3(1.0f, bt, bt) },
		{ glm::vec3(0.0f,  0.5f, -0.5f), glm::vec3(1.0f, bt, bt) },
		{ glm::vec3(0.0f,  0.5f,  0.5f), glm::vec3(1.0f, bt, bt) },
		{ glm::vec3(-0.5f, 0.0f, -0.5f), glm::vec3(bt, 1.0f, bt) },
		{ glm::vec3(0.5f,  0.0f, -0.5f), glm::vec3(bt, 1.0f, bt) },
		{ glm::vec3(-0.5f, 0.0f,  0.5f), glm::vec3(bt, 1.0f, bt) },
		{ glm::vec3(0.5f,  0.0f,  0.5f), glm::vec3(bt, 1.0f, bt) },
		{ glm::vec3(-0.5f, -0.5f, 0.0f), glm::vec3(bt, bt, 1.0f) },
		{ glm::vec3(0.5f, -0.5f,  0.0f), glm::vec3(bt, bt, 1.0f) },
		{ glm::vec3(-0.5f, 0.5f,  0.0f), glm::vec3(bt, bt, 1.0f) },
		{ glm::vec3(0.5f,  0.5f,  0.0f), glm::vec3(bt, bt, 1.0f) },
	};
	for (int i = 0; i < 12; i++) {
		SceneNode* bar = addMeshNode("范围边", box, bars[i].pos, glm::vec3(0.0f),
			bars[i].scale, newCube(), "", color, 0.0f, 8.0f, 1);
		bar->castShadow = 0;
	}
	return box;
}

// ---------------------------------------------------------------------------
// 球的落地影子：每帧按球的位置重算「影子落在哪、多大、多淡」
// 参数：
//   ballPos —— const glm::vec3&，球心的世界坐标
//   visible —— bool，true 才画（发球前球握在手里时传 false，缩成 0 藏起来）
//
// 说明：
//   1) 影子永远落在球正下方的支撑面上——球在球桌上方就落在台面（y = 台面 + 4mm），
//      否则落在地板上，所以玩家一眼就能看出球会落到哪儿、离自己多远；
//   2) 球越高，影子越大、越淡（投影面积变大、光线发散），这是判断高度的主要线索；
//   3) 用圆柱压成薄饼当圆盘，绕 X 转 90° 躺平，整体放大缩小就是半径变化。
// ---------------------------------------------------------------------------
void updateBallShadow(const glm::vec3& ballPos, bool visible)
{
	if (ballShadowNode == NULL) return;

	if (!visible) {									// 球在手里：不画影子
		ballShadowNode->scale = glm::vec3(0.0f);
		return;
	}

	const float halfX = TABLE_WIDTH * 0.5f;
	const float halfZ = TABLE_LENGTH * 0.5f;
	const bool overTable = (fabsf(ballPos.x) <= halfX)
		&& (fabsf(ballPos.z) <= halfZ)
		&& (ballPos.y > TABLE_HEIGHT);

	const float lift = 0.004f;						// 贴着面抬一点，避免 z-fighting
	const float surfaceY = overTable ? (TABLE_HEIGHT + lift) : lift;

	float h = ballPos.y - surfaceY;					// 球离支撑面多高
	if (h < 0.0f) h = 0.0f;

	const float baseR = 0.042f;						// 贴面时的影子半径（比球略大一圈，不要摊成大盘子）
	float radius = baseR * (1.0f + h * 0.30f);		// 球越高，影子略微变大
	float fade = 0.60f - h * 0.10f;					// 球越高，影子越淡
	if (fade < 0.16f) fade = 0.16f;

	// 压扁的球当圆盘：x / z 一起按半径缩放，y 永远是很薄的一层
	const float flat = 0.030f;
	ballShadowNode->position = glm::vec3(ballPos.x, surfaceY + baseR * flat, ballPos.z);
	ballShadowNode->scale = glm::vec3(radius / baseR, flat, radius / baseR);
	ballShadowNode->alpha = fade;
}

// ---------------------------------------------------------------------------
// 球的运动拖影：把最近若干帧的球位连成折线，沿折线每 4.5 厘米放一颗淡出的小球
// 参数：
//   ballPos —— const glm::vec3&，球心当前世界坐标（每帧调用，内部自己攒历史）
//   visible —— bool，true 才画（球握在手里 / 死球 / 菜单里传 false）
// 说明：
//   1) 拖影是「画」出来的，不参与物理，也不参与任何判定，删掉它球照样飞；
//   2) 间距固定 4.5 厘米（球径 5.6 厘米），所以相邻两颗一定接得上，
//      不管球飞多快，看上去都是一条连续的线；
//   3) 越靠后越小越淡，最后一颗完全不透明度为 0，看不出「硬尾巴」。
// ---------------------------------------------------------------------------
void updateBallTrail(const glm::vec3& ballPos, bool visible)
{
	static const int HIST_MAX = 32;					// 最多记 32 帧的球位（约半秒）
	static glm::vec3 hist[HIST_MAX];
	static int histCount = 0;

	// ---- 不显示：把整条尾巴收起来 ----
	if (!visible) {
		histCount = 0;
		for (int i = 0; i < BALL_TRAIL_COUNT; ++i)
			if (ballTrailNodes[i] != NULL) {
				ballTrailNodes[i]->scale = glm::vec3(0.0f);
				ballTrailNodes[i]->alpha = 0.0f;
			}
		return;
	}

	// ---- 记历史（头部是最新的位置）----
	for (int i = HIST_MAX - 1; i > 0; --i) hist[i] = hist[i - 1];
	hist[0] = ballPos;
	if (histCount < HIST_MAX) histCount++;

	// ---- 沿折线按固定弧长取点 ----
	const float stepLen = 0.028f;					// 相邻两颗拖影球的间距（半个球径，重叠着接上）
	int gi = 0;										// 已经放了几颗
	float traveled = 0.0f;							// 从球当前位置往后走了多远
	float nextS = stepLen;

	for (int i = 1; i < histCount && gi < BALL_TRAIL_COUNT; ++i) {
		glm::vec3 a = hist[i - 1];
		glm::vec3 b = hist[i];
		float seg = glm::length(b - a);
		if (seg < 1e-5f) continue;					// 这一帧没动（比如停球），跳过

		while (gi < BALL_TRAIL_COUNT && nextS <= traveled + seg) {
			float t = (nextS - traveled) / seg;
			glm::vec3 p = a + (b - a) * t;

			float u = (float)gi / (float)BALL_TRAIL_COUNT;	// 0 = 最靠近球，1 = 最远
			ballTrailNodes[gi]->position = p;
			ballTrailNodes[gi]->scale = glm::vec3(1.0f - 0.40f * u);
			ballTrailNodes[gi]->alpha = 0.30f * powf(1.0f - u, 0.7f);
			gi++;
			nextS += stepLen;
		}
		traveled += seg;
	}

	// 没铺满的（球刚起飞 / 刚弹完）收起来，避免上一帧的残影留在半空
	for (; gi < BALL_TRAIL_COUNT; ++gi) {
		ballTrailNodes[gi]->scale = glm::vec3(0.0f);
		ballTrailNodes[gi]->alpha = 0.0f;
	}
}
