// ===========================================================================
// world/Scene.cpp —— 场景搭建（房间 / 球桌 / 长椅 / 吊灯 / 比分牌 / 小人）
// ===========================================================================
#include "Angel.h"
#include "Scene.h"
#include "../core/SceneGraph.h"
#include "../core/Renderer.h"
#include "Person.h"
#include "Hall.h"
#include "Scoreboard.h"
#include "TriMesh.h"
#include "MeshPainter.h"
#include "../core/Globals.h"
#include "../core/TableConfig.h"
// Scene.cpp 是比赛场地（球桌/球/选手骨架/长椅）的装配点：建人的节点必须拿到
// playerRig / aiRig / benchRig 与 ballNode，所以这里保留对 game 的装配依赖；
// 尺寸常量本身已改从 core/TableConfig.h 取，不再依赖 Match.h 的声明。
#include "../game/Ball.h"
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
// 角色升级后躯干是「分组节点 + 椭球球衣」（局部半边 0.19 × 0.205 × 0.115，缩放为 1），
// 所以校徽改成一块贴着球面的圆片（newFaceCap），这样贴在圆滚滚的球衣上不会悬空：
//   1) 圆片朝 -Z（小人正前方），不用再转 180°，所以换成未镜像的 szu_logo_round.png；
//   2) 圆片顶点（局部 z = -R）放在球衣表面外 1 毫米，边缘顺着球衣的弧度贴回去。
// ---------------------------------------------------------------------------
static void attachChestLogo(PersonRig& rig)
{
	if (rig.torso == NULL) return;

	const float capR = 0.072f;			// 校徽圆片半径（躯干局部坐标，米）
	const float R = 0.33f;				// 圆片所在球面的半径（和球衣胸口的弧度对齐，边缘不会陷进衣服里）
	const float chestY = -0.01f;		// 胸口高度（躯干局部；正好在球衣椭球最宽处，上下对称）
	const float b = 0.20f;				// 球衣椭球的上下半高
	const float c = 0.1125f;			// 球衣椭球的前后半厚
	const float jerseyY = -0.01f;		// 球衣椭球中心在躯干局部的 y（见 Person.cpp）
	const float yRel = (chestY - jerseyY) / b;
	const float surfZ = -c * glm::sqrt(1.0f - yRel * yRel);	// 球衣正面在 chestY 处的 z
	SceneNode* logo = addMeshNode("胸前校徽", rig.torso,
		glm::vec3(0.0f, chestY, surfZ - 0.002f + R), glm::vec3(0.0f), glm::vec3(1.0f),
		newFaceCap(R, capR, 28), "./assets/szu_logo_round.png", glm::vec3(1.0f), 0.05f, 8.0f, 0);
	logo->castShadow = 0;				// 衣服上的贴图不投影
}

// 尺寸常量 TABLE_LENGTH / TABLE_WIDTH / TABLE_HEIGHT / TABLE_THICK / NET_HEIGHT
// 已迁到 core/TableConfig.{h,cpp}（world 与 game 共用，不再反向依赖 game/Match.h）

// 房间尺寸（升级成深大乒乓球馆后，这里沿用球馆的尺寸给相机钳制 / 球的天花板用）
const float ROOM_SIZE = 2.0f * HALL_HX;
const float ROOM_HALF = HALL_HX;	// 17.0：球馆半宽（墙的位置）
const float ROOM_HEIGHT = HALL_H;	// 6.2 ：球馆层高（天花板高度）

// 比赛场地节点（球桌/球/选手/长椅/比分牌都挂在它下面）
SceneNode* arenaRoot = NULL;

// 造一个击球范围盒（定义在文件末尾；两侧各一个，颜色不同）
static SceneNode* buildReachBand(SceneNode* parent, const char* name, const glm::vec3& color, int action);

// 场景里的球节点（Ball.cpp 不再持有场景指针，由场景创建并在此定义）
SceneNode* ballNode = NULL;

void buildScene()
{
	// 说明：两个人的起始站位由调用方在 buildScene() 之前调 matchInitPositions() 设好
	// （见 main.cpp init()），场景层不再直接调用 game/Match 的函数。
	// 颜色
	const glm::vec3 tableColor(0.09f, 0.26f, 0.47f);	// 深蓝色台面
	const glm::vec3 lineColor(0.95f, 0.95f, 0.95f);		// 白线
	const glm::vec3 metalColor(0.20f, 0.21f, 0.23f);	// 桌腿金属
	const glm::vec3 netColor(0.85f, 0.86f, 0.88f);		// 球网
	const glm::vec3 floorColor(0.42f, 0.40f, 0.36f);	// 地面

	// ---- 根节点：整个世界 ----
	// 层级：世界根 → 比赛场地（球桌/球/两名选手/长椅/比分牌，全部在原点附近）
	//                 → 深圳大学北区乒乓球馆（Hall.cpp 搭的整座球馆）
	// 主菜单和馆内走动时比赛场地藏起来；开局时球馆整体平移，让选中的那张静态球台
	// 正好和原点的活动球台重合 —— 比赛的物理、相机、判定仍然全部在原点上算
	rootNode = addNode("场景", NULL, glm::vec3(0.0f), glm::vec3(0.0f), glm::vec3(1.0f));
	arenaRoot = addNode("比赛场地", rootNode, glm::vec3(0.0f), glm::vec3(0.0f), glm::vec3(1.0f));

	// ======================= 球桌（层级 2~4 层）=======================
	SceneNode* table = addNode("球桌", arenaRoot,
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

	// ---- 乒乓球 ----
	// 注意：这里的半径只影响「看起来多大」；物理半径是 Ball.cpp 里的 BALL_RADIUS（0.028）。
	// 画得比物理略大一圈（0.032），球员视角下才不至于小成一个像素点。
	ballNode = addMeshNode("乒乓球", arenaRoot,
		glm::vec3(0.0f, TABLE_HEIGHT + 0.05f, 0.75f), glm::vec3(0.0f),
		glm::vec3(1.0f),
		newSphere(0.032f, 20, 14), "", lookLocal.ball, 0.4f, 48.0f, 0);
	ballNode->cullBack = 1;			// 封闭球体：背面不画
	// 球初始收在球桌正上方（Ball 模块只管物理位置；节点位置由这里/表现层同步）
	ballReset();
	ballNode->position = ball.pos;

	// ---- 球的落地影子（半透明圆盘）----
	// 单独挂在场景根上、不进主绘制通道：它每帧都要按球的高度重新定位，
	// 由 main.cpp 在最后用「开混合、不写深度」的方式叠一层，
	// 玩家视角里就能看出球离自己多远、飞多高。
	// 用一个被压扁的球当圆盘（圆柱网格没有端盖，从上方看是一条线，不能用）。
	ballShadowNode = addMeshNode("球影", arenaRoot,
		glm::vec3(0.0f, 0.004f, 0.0f), glm::vec3(0.0f),
		glm::vec3(0.0f),						// 一开始缩成 0（球握在手里，不画）
		newSphere(0.075f, 24, 12), "",
		glm::vec3(0.01f, 0.015f, 0.01f), 0.0f, 1.0f, 1);
	ballShadowNode->alpha = 0.45f;
	ballShadowNode->castShadow = 0;				// 影子本身不再投影
	ballShadowNode->cullBack = 1;				// 压扁的球也是封闭体，背面不画

	// ---- 球的运动拖影（BALL_TRAIL_COUNT 颗半透明小球）----
	// 球每帧走 0.1~0.2 米，比球径（0.056 米）大好几倍，屏幕上就成了一串分离的点。
	// 这里在球身后按固定间距摆一圈淡出的小球，把「点」连成一条线。
	// 同样不进主绘制通道，由 main.cpp 用开混合的方式单独画一遍。
	for (int i = 0; i < BALL_TRAIL_COUNT; ++i) {
		char nm[32];
		sprintf_s(nm, "球影迹%d", i);
		ballTrailNodes[i] = addMeshNode(nm, arenaRoot,
			glm::vec3(0.0f), glm::vec3(0.0f),
			glm::vec3(0.0f),					// 先缩成 0，等球真飞起来再亮
			newSphere(0.031f, 12, 8), "",
			lookLocal.trail, 0.0f, 1.0f, 1);
		ballTrailNodes[i]->alpha = 0.0f;
		ballTrailNodes[i]->castShadow = 0;
		ballTrailNodes[i]->cullBack = 1;
	}

	// ======================= 两条长木椅（球桌左右两侧，离球桌较远）=======================
	// 球桌沿 Z 方向长 2.74、沿 X 方向宽 1.525，所以椅子摆在 ±X 侧、旋转 90° 与球桌平行
	buildBench("木椅_左侧", arenaRoot, glm::vec3(-2.85f, 0.0f, 0.0f), 90.0f);
	buildBench("木椅_右侧", arenaRoot, glm::vec3(2.85f, 0.0f, 0.0f), 90.0f);

	// ======================= 桌旁立式七段数码管比分牌 =======================
	// 摆在球桌左侧（玩家视角屏幕左边，世界 -X 侧）的长椅前面，整块牌子转 90°，
	// 面板正对球桌，像正式比赛的计分器那样立在场地边上
	buildScoreboard(arenaRoot, glm::vec3(-2.35f, 0.0f, 0.0f), 90.0f);
	// ======================= 两个小人 =======================
	// 玩家站在 +Z 这边、面朝球桌（默认朝 -Z，所以不用转）
	playerRig = buildPerson("玩家小人", arenaRoot, playerState.pos, glm::vec3(0.20f, 0.42f, 0.78f), 0.0f);
	// AI 站在 -Z 这边，转 180° 面朝球桌
	aiRig = buildPerson("AI小人", arenaRoot, aiState.pos, glm::vec3(0.78f, 0.26f, 0.24f), 180.0f);

	// 深圳大学校徽贴在两个小人的衣服胸口上（不再是挂墙上）
	attachChestLogo(playerRig);
	attachChestLogo(aiRig);

	// ======================= 场下观战的两个小人 =======================
	// 多人房间：两条长椅除了「局间休息」的两个位置，另外各留一个位置给排队的观战者。
	// 平时藏起来（visible = 0），有人下场才出现并坐下（见 Match.cpp 的 benchUpdate）。
	benchRig[0] = buildPerson("观战者A", arenaRoot, glm::vec3(2.72f, -0.02f, -0.62f), glm::vec3(0.30f, 0.62f, 0.52f), 90.0f);
	benchRig[1] = buildPerson("观战者B", arenaRoot, glm::vec3(-2.72f, -0.02f, 0.62f), glm::vec3(0.54f, 0.40f, 0.72f), -90.0f);
	for (int i = 0; i < 2; i++) {
		if (benchRig[i].root != NULL) benchRig[i].root->visible = 0;
		poseSit(benchRig[i], 1.0f);
	}

	// 脸和身体颜色：按「本机 / 对面」两套外观来（单机 AI 脸 = 难度文字，联机对面 = 对方头像）
	lookApplyFaces();
	lookApplyBodies();

	// ======================= 击球范围可视化（三段三色线框）=======================
	// 两个根节点：0 号位（近端 / 自己）、1 号位（远端 / 对手），各挂三个动作的判定盒：
	//   0 低球（蓝青）/ 1 正常（绿色）/ 2 高球扣杀（橙红）
	// 三个盒子高度段互不重叠、首尾相接，合起来就是「实际可击球范围的并集」；
	// 只画细边框、不填充，避免挡住球和人物。由 AppRender 在最后做半透明叠加绘制，
	// 默认隐藏，按 F1 显示（判定与显示共用 reachBoxCenter / reachHalfExtents）。
	reachBoxNode = addNode("击球范围0", NULL, glm::vec3(0.0f), glm::vec3(0.0f), glm::vec3(1.0f));
	reachBoxNode2 = addNode("击球范围1", NULL, glm::vec3(0.0f), glm::vec3(0.0f), glm::vec3(1.0f));
	static const glm::vec3 REACH_BAND_COLORS[3] = {
		glm::vec3(0.10f, 0.72f, 1.00f),		// 0 低球 / 放高球：青蓝
		glm::vec3(0.20f, 1.00f, 0.40f),		// 1 正常击球：绿色
		glm::vec3(1.00f, 0.38f, 0.12f)		// 2 高球 / 扣杀：橙红
	};
	static const char* REACH_BAND_NAMES[3] = { "低球范围", "正常范围", "高球范围" };
	for (int a = 0; a < 3; a++) {
		reachBandNode[0][a] = buildReachBand(reachBoxNode, REACH_BAND_NAMES[a], REACH_BAND_COLORS[a], a);
		reachBandNode[1][a] = buildReachBand(reachBoxNode2, REACH_BAND_NAMES[a], REACH_BAND_COLORS[a], a);
	}

	// ======================= 道具赛：悬在球网上方的三个道具 =======================
	// 三个发光的小方块悬在球网正上方（z = 0），高度约在球从网上方飞过的轨迹上。
	// 选道具时玩家发一球，球真正碰到哪个方块就拿到哪个道具（碰到就消失，不再用透明墙）。
	static const glm::vec3 PAD_COLOR[3] = {
		glm::vec3(0.96f, 0.26f, 0.22f),		// 左（红）= 球拍变大
		glm::vec3(0.98f, 0.78f, 0.18f),		// 中（黄）= 对手变小
		glm::vec3(0.20f, 0.58f, 0.98f)		// 右（蓝）= 力量 +30%
	};
	for (int i = 0; i < 3; i++) {
		char nm[32];
		sprintf_s(nm, "悬浮道具%d", i);
		itemPad[i] = addMeshNode(nm, arenaRoot,
			glm::vec3(ITEM_FLOAT_X[i], ITEM_FLOAT_Y, ITEM_FLOAT_Z), glm::vec3(0.0f, 45.0f, 45.0f),
			glm::vec3(0.20f, 0.20f, 0.20f),				// 悬空小方块（转 45° 像一颗悬浮结晶）
			newCube(), "",
			PAD_COLOR[i], 0.0f, 1.0f, 1);				// unlit：不受光照，颜色更亮更醒目
		itemPad[i]->alpha = 0.95f;
		itemPad[i]->castShadow = 0;
		itemPad[i]->visible = 0;
	}

	// ======================= 深圳大学北区乒乓球馆（Hall.cpp）=======================
	// 最后搭整座球馆：地面/墙/窗/吊灯/8 张双鱼球台/蓝色挡板/海报横幅/点光源/阴影贴图
	// 球馆挂在 rootNode 下，和 arenaRoot 是兄弟；开局时由 hallAlignToTable() 整体平移对齐
	buildHall(rootNode);
}

// ---------------------------------------------------------------------------
// 显示 / 隐藏比赛场地（球桌、球、两名选手、长椅、比分牌、道具墙）
//   on —— int，1 = 显示（进入比赛），0 = 藏起来（主菜单 / 馆内走动）
// ---------------------------------------------------------------------------
void sceneSetArenaVisible(int on)
{
	if (arenaRoot != NULL) arenaRoot->visible = on ? 1 : 0;
}

// ---------------------------------------------------------------------------
// 造一个动作的击球范围线框（只画 12 根细边，不填充，不遮挡视野）
// 参数：
//   parent —— SceneNode*，所属那一侧的根节点
//   name   —— const char*，节点名（低球范围 / 正常范围 / 高球范围）
//   color  —— const glm::vec3&，该动作段的线框颜色
//   action —— int，0 低球 / 1 正常 / 2 高球（决定边框粗细补偿用的长宽高比例）
// 返回：SceneNode*，线框盒子节点（运行时改 position / scale 即可摆在判定位置）
// 说明：线框本身建在单位立方体里；按该动作的判定盒尺寸反算每根边的局部粗细，
//       这样缩放后世界空间的边线粗细基本一致（约 1.2cm），不会因为正常段较矮就细到看不见。
// ---------------------------------------------------------------------------
static SceneNode* buildReachBand(SceneNode* parent, const char* name, const glm::vec3& color, int action)
{
	SceneNode* box = addNode(name, parent, glm::vec3(0.0f), glm::vec3(0.0f), glm::vec3(1.0f));
	glm::vec3 half = reachHalfExtents(action, true);
	const float thin = 0.012f;						// 世界空间边线粗细（米）
	const float tx = thin / (half.x * 2.0f);		// 单位空间里的局部粗细补偿
	const float ty = thin / (half.y * 2.0f);
	const float tz = thin / (half.z * 2.0f);

	// 12 根边框：4 根沿 X、4 根沿 Y、4 根沿 Z
	struct EdgeBar { glm::vec3 pos; glm::vec3 scale; };
	EdgeBar bars[12] = {
		{ glm::vec3(0.0f, -0.5f, -0.5f), glm::vec3(1.0f, ty, tz) },
		{ glm::vec3(0.0f, -0.5f,  0.5f), glm::vec3(1.0f, ty, tz) },
		{ glm::vec3(0.0f,  0.5f, -0.5f), glm::vec3(1.0f, ty, tz) },
		{ glm::vec3(0.0f,  0.5f,  0.5f), glm::vec3(1.0f, ty, tz) },
		{ glm::vec3(-0.5f, 0.0f, -0.5f), glm::vec3(tx, 1.0f, tz) },
		{ glm::vec3(0.5f,  0.0f, -0.5f), glm::vec3(tx, 1.0f, tz) },
		{ glm::vec3(-0.5f, 0.0f,  0.5f), glm::vec3(tx, 1.0f, tz) },
		{ glm::vec3(0.5f,  0.0f,  0.5f), glm::vec3(tx, 1.0f, tz) },
		{ glm::vec3(-0.5f, -0.5f, 0.0f), glm::vec3(tx, ty, 1.0f) },
		{ glm::vec3(0.5f, -0.5f,  0.0f), glm::vec3(tx, ty, 1.0f) },
		{ glm::vec3(-0.5f, 0.5f,  0.0f), glm::vec3(tx, ty, 1.0f) },
		{ glm::vec3(0.5f,  0.5f,  0.0f), glm::vec3(tx, ty, 1.0f) },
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
//   2) 间距固定 2.8 厘米（球径 5.6 厘米），所以相邻两颗一定接得上，
//      不管球飞多快，看上去都是一条连续的线；整条拖尾只保留几颗，长度克制；
//   3) 越靠后越小越淡，最后一颗完全不透明度为 0，看不出「硬尾巴」。
// ---------------------------------------------------------------------------
void updateBallTrail(const glm::vec3& ballPos, bool visible, int maxNodes)
{
	static const int HIST_MAX = 32;					// 最多记 32 帧的球位（约半秒）
	static glm::vec3 hist[HIST_MAX];
	static int histCount = 0;
	if (maxNodes < 1) maxNodes = 1;
	if (maxNodes > BALL_TRAIL_COUNT) maxNodes = BALL_TRAIL_COUNT;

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

	// 质量越好拖尾越长：轻档约 0.08 米，中档约 0.17 米，重档/甜区约 0.28 米（整体比旧版半米短）
	const float baseAlpha = (maxNodes >= 10) ? 0.38f : ((maxNodes <= 4) ? 0.24f : 0.29f);
	for (int i = 1; i < histCount && gi < maxNodes; ++i) {
		glm::vec3 a = hist[i - 1];
		glm::vec3 b = hist[i];
		float seg = glm::length(b - a);
		if (seg < 1e-5f) continue;					// 这一帧没动（比如停球），跳过

		while (gi < maxNodes && nextS <= traveled + seg) {
			float t = (nextS - traveled) / seg;
			glm::vec3 p = a + (b - a) * t;

			float u = (float)gi / (float)maxNodes;	// 0 = 最靠近球，1 = 最远
			ballTrailNodes[gi]->position = p;
			ballTrailNodes[gi]->scale = glm::vec3(1.0f - 0.40f * u);
			ballTrailNodes[gi]->alpha = baseAlpha * powf(1.0f - u, 0.7f);
			gi++;
			nextS += stepLen;
		}
		traveled += seg;
	}

	// 没铺满的 / 旧版更长的尾巴收起来，避免残影留在半空
	for (; gi < BALL_TRAIL_COUNT; ++gi) {
		ballTrailNodes[gi]->scale = glm::vec3(0.0f);
		ballTrailNodes[gi]->alpha = 0.0f;
	}
}
