// ===========================================================================
// ui/Tutorial.cpp —— 新手教程
//
// 走法（按用户定的流程）：
//   进游戏先停在主菜单 → 弹一个小对话 →「开始教程」→ 强制进教程，按顺序走：
//     1. 走位：W A S D 四个键都按过才通过
//     2. 发球：R / F / V 三个落点各发一个球才通过
//     3. 移动后发球：先走一步再发球（这一段没有 AI 对手）
//     4. 接球：球飞到你面前停住，按 J / K / L 各打回去一次
//     5. 认识键位：告诉玩家 U I O / M , . 也是击球键（Enter 继续）
//     6. 实战：和入门 AI 打一局，不管输赢都算毕业
//
// 设计取舍：
//   教程不另写一套玩法，直接开一局真实比赛（AI 锁「入门」），在旁边叠一层引导，
//   玩家学到的手感、站位、击球判定和正式比赛完全一样。
//
//   第 4 步「停球」靠 core/Globals.h 的 tutorialFreezeBall：
//   一旦置 true，Match.cpp 那一帧就不跑球物理、也不判出界，
//   位置由这里每帧摆到玩家的判定框中心（reachBoxCenter(0,1)），
//   所以不管玩家站在哪，球一定停在他够得着的地方，按 J / K / L 都打得到。
//
//   「已看过」写在 %APPDATA%\PingPongDuel\profile.ini 里（tutorial=1）。
// ===========================================================================
#include "Angel.h"
#include "Tutorial.h"
#include "Hud.h"
#include "Menu.h"
#include "TriMesh.h"
#include "../core/Globals.h"
#include "../core/SceneGraph.h"
#include "../game/Match.h"
#include "../game/Ball.h"
#include "../world/Scoreboard.h"
#include "../audio/Audio.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <cmath>
#include <string>
#include <direct.h>

// ---------------------------------------------------------------------------
// 步骤
// ---------------------------------------------------------------------------
enum TutStep
{
	TS_MOVE = 0,		// W A S D 四个键都按过
	TS_SERVE,			// R / F / V 三个落点各发一球
	TS_MOVE_SERVE,		// 先走一步再发球（这一段没有 AI）
	TS_HIT,				// 球停住，按 J / K / L 各打回去一次
	TS_HIT_KEYS,		// 介绍 U I O / M , .（Enter 继续）
	TS_MATCH,			// 和入门 AI 打一局
	TS_DONE				// 结束
};

// 每一步的主提示贴图（assets/ui 下，gen_ui.ps1 生成）
static const char* STEP_TEX[] = {
	"m_tut_s1",
	"m_tut_s2",
	"m_tut_s3",
	"m_tut_s4",
	"m_tut_s5",
	"m_tut_s6",
	"m_tut_done"
};

// ---------------------------------------------------------------------------
// 状态
// ---------------------------------------------------------------------------
static bool active = false;
static int  step = TS_MOVE;
static float stepT = 0.0f;			// 这一步已经过了多少秒
static float okT = 0.0f;			// 「做得好」还挂多久

// 第 1 步：W / A / S / D 各按过没有
static bool keyDone[4] = { false, false, false, false };

// 第 2 步：R / F / V 三个落点各发过没有
static bool serveDone[3] = { false, false, false };
static int  lastServeZone = 1;		// 刚按下的是哪个落点（等球真的出去再记账）
static bool ballFlying = false;		// 上一帧球是不是在飞（用来做发球边沿检测）

// 第 2 / 3 步：最后一颗球发出去之后，还要等它飞一段（秒）再换下一步的提示。
// 不然球刚离手就跳步，玩家根本没看清这一球是怎么飞过去的。-1 = 还没开始等
static float serveWaitT = -1.0f;

// 第 3 步：这一步里走过没有
static bool movedThisStep = false;

// 第 4 步：J / K / L 各打回去过一次没有
static bool hitDone[3] = { false, false, false };
static int  hitBase = 0;			// 进这一步时 playerHitCount 的值
static bool frozen = false;			// 球现在是不是被冻住等按键
static float ballFlyT = 0.0f;		// 这一颗球飞了多久（防止一直不冻）
static float recycleT = -1.0f;		// >0 = 这颗球打完了，倒计时回收
static int  ballZone = 1;			// 这一颗球想练哪个键（0 左 / 1 中 / 2 右）

// 进教程前的设置，退出时还原，别把玩家的选择改坏
static int  savedAiLevel = 2;
static bool savedItemMode = false;
static int  savedBestOf = 3;

// 开场对话
static bool introOn = false;

// ---------------------------------------------------------------------------
// 开场对话的两个按钮（虚拟画布坐标，绘制时算好，点击时直接用）
// ---------------------------------------------------------------------------
struct DRect
{
	float x, y, w, h;
	bool has(double px, double py) const
	{
		return px >= x && px <= x + w && py >= y && py <= y + h;
	}
};
static DRect dlgGo;
static DRect dlgLater;

static const float MENU_VH = 640.0f;

// 虚拟画布宽度（和 Menu.cpp 的 menuVW 一致）
static float vwOf()
{
	float H = (float)HEIGHT;
	if (H < 1.0f) return 1000.0f;
	float vw = 640.0f * (float)WIDTH / H;
	if (vw < 640.0f) vw = 640.0f;
	return vw;
}

// ---------------------------------------------------------------------------
// 「已看过」标记
// ---------------------------------------------------------------------------
static std::string profilePath()
{
	const char* appdata = getenv("APPDATA");
	std::string dir;
	if (appdata != NULL && appdata[0] != '\0') {
		dir = std::string(appdata) + "\\PingPongDuel";
	}
	else {
		dir = ".";
	}
	_mkdir(dir.c_str());		// 已经有了会失败，无所谓
	return dir + "\\profile.ini";
}

bool tutorialSeen()
{
	FILE* fp = fopen(profilePath().c_str(), "r");
	if (fp == NULL) return false;

	char line[256];
	bool seen = false;
	while (fgets(line, sizeof(line), fp) != NULL) {
		if (strncmp(line, "tutorial=1", 10) == 0) seen = true;
	}
	fclose(fp);
	return seen;
}

void tutorialResetSeen()
{
	FILE* fp = fopen(profilePath().c_str(), "w");
	if (fp == NULL) return;
	fprintf(fp, "tutorial=0\n");
	fclose(fp);
}

static void markSeen()
{
	FILE* fp = fopen(profilePath().c_str(), "w");
	if (fp == NULL) return;
	fprintf(fp, "tutorial=1\n");
	fclose(fp);
}

// ---------------------------------------------------------------------------
// 小工具
// ---------------------------------------------------------------------------
// AI 小人显示 / 隐藏（第 1~3 步没有对手）
static void setAiVisible(bool on)
{
	if (aiRig.root != NULL) aiRig.root->visible = on ? 1 : 0;
}

// 把球收起来（不判分：lifeTime 归零，判分条件里的 lifeTime > 0.05 不成立）
static void hideBall()
{
	ball.active = false;
	ball.held = false;
	ball.lifeTime = 0.0f;
	tutorialFreezeBall = false;
	frozen = false;
}

// 球交回玩家手里（发球方 = 玩家）
static void handBallToPlayer()
{
	hideBall();
	match.serveSide = 0;
	ball.held = true;
	ball.bouncedOn[0] = false;
	ball.bouncedOn[1] = false;
	ball.lastHitter = 0;
	match.serveClock = 99.0f;
}

// 清掉可能残留的比分 / 停顿，保证教程不被判分打断
static void clearScoreNoise()
{
	match.pointPause = 0.0f;
	match.roundEnded = false;
	if (match.scorePlayer != 0 || match.scoreAI != 0) {
		match.scorePlayer = 0;
		match.scoreAI = 0;
		setScoreDisplay(0, 0);
	}
}

// ---------------------------------------------------------------------------
// 第 4 步：造一颗球从 AI 那边打过来
// 参数：zone —— int，0 左 / 1 中 / 2 右（回球落点，用来区分三个键）
// ---------------------------------------------------------------------------
static void launchTutBall(int zone)
{
	glm::vec3 from = handWorldPos(1);
	glm::vec3 v = solveShot(from, 1, 1, zone, 1.0f);
	ballLaunch(from, v, 1);
	ball.bouncedOn[0] = false;
	ball.bouncedOn[1] = false;
	tutorialFreezeBall = false;
	frozen = false;
	ballFlyT = 0.0f;
}

// 把球冻结在玩家判定框中心（保证在击球范围内）
// 说明：J / K / L 是三种不同动作（0 高球 / 1 正常 / 2 扣杀），三者的判定框高度不一样：
//   放高球 中心 -0.26 半高 0.22 → [-0.48, -0.04]
//   正常   中心 +0.06 半高 0.26 → [-0.20, +0.32]
//   扣杀   中心 -0.05 半高 0.22 → [-0.27, +0.17]
//   三个框的公共区在 -0.20 ~ -0.04 之间，所以把球压在「正常击球框中心再往下 0.18 米」，
//   这样不管玩家按 J、K 还是 L，球都在他的判定框里，不会出现「球停住了却打不到」。
// 球停住的那一点（世界坐标）。★冻结那一刻算一次就定死：
// 以前是每帧按 playerState.pos 重算的，结果球跟着人跑、人又被 IK 拖着去追球，
// 两边互相追，谁都追不上——按 J/K/L 一直挥空。现在球钉在这儿不动。
// 球停住的那一点（世界坐标）。★冻结那一刻算一次就定死：
// 以前是每帧按 playerState.pos 重算的，结果球跟着人跑、人又被 IK 拖着去追球，
// 两边互相追，谁都追不上——按 J/K/L 一直挥空。现在球钉在这儿不动。
static glm::vec3 holdPos(0.0f);

static glm::vec3 tutHoldPos()
{
	return holdPos;
}

// ---------------------------------------------------------------------------
// 停球：位置就用球自己飞到的那一刻，不再往玩家身前搬
//
// 只有高度会被「摆到击球高度」：三种动作（高球 / 正常 / 扣杀）判定框的盒子中心
// 都在拍面附近，彼此高度不同，球停得太低只有高球键够得着、太高只有正常击球够得着，
// 教程「J K L 各一次」就会卡在某个键上。
// 这里取三个框心高度的平均值——对三个框来说都在半高以内，三个键必然都能打到。
// 横向 x、纵深 z 一个都不动：玩家看到的就是「球停在它真的飞到的那个地方」，
// 必须自己走过去，而不是球自己凑到人面前。
// ---------------------------------------------------------------------------
static float tutHoldHeight()
{
	// 玩家站着不动时拍面大约在 0.85 米，三个动作的判定框中心分别是
	// 高球 -0.26、正常 +0.06、扣杀 -0.05 的相对偏移，
	// 取 0.72 米：三个框各自都罩得住（离中心最远的那个也只差 0.13~0.14 米，
	// 半高 0.22~0.26 米），所以 J / K / L 三个键按哪个都能把球打回去。
	// 不用「按当时的拍面高度现算」：玩家挥拍时拍子会抬起来，算出来的高度会跟着跳，
	// 球就会一上一下地飘。
	return 0.72f;
}

static void freezeTutBall()
{
	frozen = true;
	tutorialFreezeBall = true;
	holdPos = glm::vec3(ball.pos.x, tutHoldHeight(), ball.pos.z);
	ball.vel = glm::vec3(0.0f);
	ball.pos = holdPos;
	ball.bouncedOn[0] = true;		// 当作已经在本方台面弹过了，规则才允许击球
	ball.bouncedOn[1] = false;
	// 冻住之后 ballStep 不跑了，球节点不会自己跟着 ball.pos 走，这里手动同步一次
	if (ballNode != NULL) ballNode->position = ball.pos;
	std::cout << "[教程] 球停在 (" << ball.pos.x << "," << ball.pos.y << "," << ball.pos.z
		<< ") 玩家 (" << playerState.pos.x << "," << playerState.pos.z << ")" << std::endl;
}

// ---------------------------------------------------------------------------
// 步骤推进
// ---------------------------------------------------------------------------
static void enterStep(int n)
{
	if (n < TS_MOVE) n = TS_MOVE;
	if (n > TS_DONE) n = TS_DONE;

	step = n;
	stepT = 0.0f;
	recycleT = -1.0f;
	serveWaitT = -1.0f;
	frozen = false;
	tutorialFreezeBall = false;
	ballFlyT = 0.0f;
	ballFlying = false;

	switch (n) {
	case TS_MOVE:
		keyDone[0] = keyDone[1] = keyDone[2] = keyDone[3] = false;
		setAiVisible(false);
		handBallToPlayer();
		break;

	case TS_SERVE:
		serveDone[0] = serveDone[1] = serveDone[2] = false;
		setAiVisible(false);
		handBallToPlayer();
		break;

	case TS_MOVE_SERVE:
		movedThisStep = false;
		setAiVisible(false);
		handBallToPlayer();
		break;

	case TS_HIT:
		hitDone[0] = hitDone[1] = hitDone[2] = false;
		hitBase = playerHitCount;
		setAiVisible(true);
		hideBall();
		// ★先把两个人摆回标准站位，AI 再从那边发球：
		//   不然玩家可能刚在前几步走到桌边/角落，球停在一个他根本够不着的地方
		matchInitPositions();
		match.serveSide = 1;		// 球从 AI 那边过来
		ballZone = 0;
		launchTutBall(ballZone);
		break;

	case TS_HIT_KEYS:
		setAiVisible(true);
		handBallToPlayer();
		break;

	case TS_MATCH:
		// 正式打一局：猜球关掉，AI 入门，球员恢复显示
		hideBall();
		aiLevel = 0;
		itemMode = false;
		matchBestOf = 1;
		matchStart();
		match.coinPhase = 0;		// 教程不猜球，直接玩家发球
		match.serveSide = 0;
		match.firstServer = 0;
		matchResetBall();
		match.serveClock = 99.0f;	// 教程里不催发球
		setAiVisible(true);
		std::cout << "[教程] 开始和入门 AI 实战一局" << std::endl;
		break;

	default:
		break;
	}
}

static void finishTutorial()
{
	active = false;
	tutorialFreezeBall = false;
	frozen = false;
	hideBall();
	setAiVisible(true);
	aiLevel = savedAiLevel;
	itemMode = savedItemMode;
	matchBestOf = savedBestOf;
	markSeen();
	menuOpen();
	std::cout << "[教程] 结束，已记下「看过了」" << std::endl;
}

static void nextStep()
{
	if (step >= TS_DONE) return;
	okT = 1.2f;					// 先弹一句「做得好」
	enterStep(step + 1);
}

// ---------------------------------------------------------------------------
// 对外接口
// ---------------------------------------------------------------------------
void tutorialStart()
{
	if (active) return;

	savedAiLevel = aiLevel;
	savedItemMode = itemMode;
	savedBestOf = matchBestOf;

	aiLevel = 0;			// 入门：球软、反应慢，新手才接得到
	itemMode = false;		// 教程只走经典模式（道具赛不在新手流程里）
	matchBestOf = 1;		// 教程只打一局，别拖

	menuPage = MP_NONE;
	matchStart();			// 进 GS_PLAYING，球交到玩家手上
	match.coinPhase = 0;
	match.serveSide = 0;
	match.firstServer = 0;
	matchResetBall();
	match.serveClock = 99.0f;

	active = true;
	stepT = 0.0f;
	okT = 0.0f;
	enterStep(TS_MOVE);
	std::cout << "[教程] 开始新手教程（AI 入门）" << std::endl;
}

bool tutorialActive()
{
	return active;
}

bool tutorialShowHints()
{
	// 走到「和 AI 实战」这一步，教程就是一场普通比赛了：
	// 底部按键提示、发球条都该照常显示，不然新手刚学完键位就看不到键盘图
	return active && step >= TS_MATCH;
}

bool tutorialLockMove()
{
	// 现在不锁走位了：第 4 步改成「球停在它自己飞到的位置，玩家走过去打」，
	// 人要能动才叫走位练习；球也不再跟着人跑（位置冻结那一刻就定死），
	// 所以不会再出现以前那种「人追球、球追人」的死循环。
	return false;
}

// ---------------------------------------------------------------------------
// 停球的那一圈红色光圈：从球外面一圈圈产生、往球里收缩，提示「球就在这儿」
//
// 做法：三个共享同一环形网格的节点，各自错开 1/3 相位循环；
// 每帧把节点摆到球心、直径从 1.2 缩到 0.2，透明度跟着淡出。
// 场景统一绘制那一遍没开混合（所有物体都当不透明处理），所以光圈要在
// drawNode(rootNode) 之后单独画一次：开加色混合 + 不写深度，
// 叠在球台上会发亮，也不会挡住后面的东西。
// ---------------------------------------------------------------------------
static SceneNode* pulseNode[3] = { NULL, NULL, NULL };
static float pulseT = 0.0f;

static void ensurePulseNodes()
{
	if (pulseNode[0] != NULL) return;
	for (int i = 0; i < 3; ++i) {
		TriMesh* ring = new TriMesh();
		ring->generateRing(64, 0.86f, 1.00f);		// 外径 1、环带宽 14%
		SceneNode* node = addMeshNode("教程光圈", rootNode,
			glm::vec3(0.0f),
			glm::vec3(-90.0f, 0.0f, 0.0f),			// XY 平面转成水平的光环
			glm::vec3(0.4f),
			ring, "", glm::vec3(1.0f, 0.30f, 0.18f),
			0.0f, 8.0f, 1);							// unlit：红的自己发光，不吃光照
		if (node != NULL) {
			node->castShadow = 0;
			node->visible = 0;
		}
		pulseNode[i] = node;
	}
}

// 每帧更新（参数 dt 单位秒：这一帧过了多久）
static void pulseUpdate(float dt)
{
	bool on = active && frozen && ball.active && !ball.held;
	if (!on) {
		for (int i = 0; i < 3; ++i)
			if (pulseNode[i] != NULL) pulseNode[i]->visible = 0;
		return;
	}
	ensurePulseNodes();

	pulseT += dt;
	const float CYCLE = 0.9f;						// 一圈从生成到消失要多久
	for (int i = 0; i < 3; ++i) {
		SceneNode* n = pulseNode[i];
		if (n == NULL) continue;
		float ph = fmodf(pulseT / CYCLE + (float)i / 3.0f, 1.0f);	// 这一圈的进度 0→1
		float d = 0.46f - 0.36f * ph;				// 直径：0.46 → 0.10
		n->visible = 1;
		n->position = holdPos;
		n->scale = glm::vec3(d, d, d);
		n->alpha = 0.85f * (1.0f - ph * ph);		// 越缩越淡
	}
}

// 在世界空间里把光圈画出来（由 main.cpp 在场景绘制之后调用）
void tutorialDraw3D()
{
	if (!(active && frozen && ball.active)) return;
	ensurePulseNodes();

	glEnable(GL_BLEND);
	glBlendFunc(GL_SRC_ALPHA, GL_ONE);				// 加色：红圈自带发光感
	glDepthMask(GL_FALSE);							// 不写深度，免得挡住后面的东西
	for (int i = 0; i < 3; ++i)
		if (pulseNode[i] != NULL && pulseNode[i]->visible)
			drawNode(pulseNode[i], glm::mat4(1.0f));
	glDepthMask(GL_TRUE);
	glDisable(GL_BLEND);
}

void tutorialUpdate(float dt)
{
	if (!active) return;
	if (gameState != GS_PLAYING && gameState != GS_OVER) return;

	stepT += dt;
	if (okT > 0.0f) okT -= dt;

	// 教程全程不让判分 / 停顿打断（第 6 步正式比赛除外）
	if (step < TS_MATCH) {
		clearScoreNoise();
		if (match.pointPause <= 0.0f && match.pickPhase == 0) {
			match.serveClock = 99.0f;
		}
	}

	switch (step) {
	case TS_MOVE:
		if (keyDone[0] && keyDone[1] && keyDone[2] && keyDone[3]) {
			std::cout << "[教程] 走位完成（W A S D 都按过）" << std::endl;
			nextStep();
		}
		break;

	case TS_SERVE: {
		// 最后一颗球已经出去了：等它真的飞一段再换提示，
		// 不然第三球刚离手就跳到下一步，玩家根本没看清球是怎么飞过去的
		if (serveWaitT > 0.0f) {
			serveWaitT -= dt;
			if (serveWaitT <= 0.0f) {
				std::cout << "[教程] 发球看完了，进下一步" << std::endl;
				nextStep();
			}
			break;
		}

		// 只在「球刚从手里出去」那一帧记账，用的落点是按下去那一刻记下的
		bool nowFlying = ball.active && ball.lastHitter == 0 && !ball.held;
		if (nowFlying && !ballFlying) {
			int z = lastServeZone;
			if (z < 0) z = 0;
			if (z > 2) z = 2;
			if (!serveDone[z]) {
				serveDone[z] = true;
				std::cout << "[教程] 第 " << (z + 1) << " 个落点发球完成" << std::endl;
			}
		}
		ballFlying = nowFlying;
		if (nowFlying) {
			// 飞 0.9 秒就收回来（对面没人接，别让它落地判分）
			if (recycleT < 0.0f) recycleT = 0.9f;
		}
		if (recycleT > 0.0f) {
			recycleT -= dt;
			if (recycleT <= 0.0f) {
				recycleT = -1.0f;
				handBallToPlayer();
			}
		}
		if (serveDone[0] && serveDone[1] && serveDone[2]) {
			// 三个落点都发过了，但别急着走：让最后这颗球飞完再从这一步毕业
			serveWaitT = 1.15f;
			recycleT = -1.0f;			// 等待期间不许把球收走，要一直看得到它
			std::cout << "[教程] 三个落点都发过了（等球飞完再进下一步）" << std::endl;
		}
		break;
	}

	case TS_MOVE_SERVE: {
		// 这一球已经发出去了：等它飞完再进下一步（别球刚离手就换提示）
		if (serveWaitT > 0.0f) {
			serveWaitT -= dt;
			if (serveWaitT <= 0.0f) {
				std::cout << "[教程] 移动发球看完了，进下一步" << std::endl;
				nextStep();
			}
			break;
		}

		if (keyDown[GLFW_KEY_W] || keyDown[GLFW_KEY_A] || keyDown[GLFW_KEY_S] || keyDown[GLFW_KEY_D]) {
			movedThisStep = true;
		}
		bool nowFlying2 = ball.active && ball.lastHitter == 0 && !ball.held;
		ballFlying = nowFlying2;
		if (nowFlying2) {
			// 先走再发：这一步只要求「按过移动键，然后发出去」
			if (movedThisStep) {
				serveWaitT = 1.15f;
				recycleT = -1.0f;			// 等待期间不许收球，让玩家把这球看完
				std::cout << "[教程] 移动后发球完成（等球飞完再进下一步）" << std::endl;
				break;
			}
			if (recycleT < 0.0f) recycleT = 0.9f;
		}
		if (recycleT > 0.0f) {
			recycleT -= dt;
			if (recycleT <= 0.0f) {
				recycleT = -1.0f;
				handBallToPlayer();
			}
		}
		break;
	}

	case TS_HIT: {
		// 打出去之后：等一会儿再收球、抛下一颗
		if (playerHitCount > hitBase) {
			hitBase = playerHitCount;
			if (tutorialFreezeBall) {
				tutorialFreezeBall = false;
				frozen = false;
			}
			if (recycleT < 0.0f) recycleT = 0.55f;
		}

		if (recycleT > 0.0f) {
			recycleT -= dt;
			if (recycleT <= 0.0f) {
				recycleT = -1.0f;
				hideBall();
				if (hitDone[0] && hitDone[1] && hitDone[2]) {
					std::cout << "[教程] J K L 都打过了" << std::endl;
					nextStep();
					break;
				}
				// 挑一个还没练过的键，球落点跟着它走
				for (int k = 0; k < 3; k++) {
					if (!hitDone[k]) { ballZone = k; break; }
				}
				launchTutBall(ballZone);
			}
			break;
		}

		// 球在飞：等它真的飞出球台端线（端线 z ≈ 1.37，取 1.55）再停。
		// 停下的位置就是球本来要去的地方，玩家得自己走过去——
		// 以前是在「玩家身前 1.4 米」就冻住并把球摆到人身边，看着像瞬移。
		if (ball.active && ball.lastHitter == 1 && !frozen) {
			ballFlyT += dt;
			if ((ball.bouncedOn[0] && ball.pos.z > 1.55f) || ballFlyT > 2.2f) {
				freezeTutBall();
			}
		}
		// 冻住期间让球一直跟着判定框中心（玩家挪了位置也还在框里）
		if (frozen && ball.active) {
			ball.pos = tutHoldPos();
			ball.vel = glm::vec3(0.0f);
			ball.bouncedOn[0] = true;
			if (ballNode != NULL) ballNode->position = ball.pos;	// 冻结时球物理不跑，自己同步节点
		}
		break;
	}

	case TS_MATCH:
		// 打完（不管输赢）就毕业
		if (match.over) {
			std::cout << "[教程] 实战打完，教程结束" << std::endl;
			enterStep(TS_DONE);
			break;
		}
		// ★实战也带辅助：AI 把球打回来、球在我方台面弹过，并且**真的飞出球台端线**之后，
		//   才把它停在原处，让玩家自己走过去、站到了再按击球键——这一段教的是「跑位 + 出手」。
		//   球台端线在 z ≈ 1.37，取 1.55 让它明确飞出台面再停：
		//   球还在台面上方就冻住的话，中间隔着整张球桌，玩家怎么走都够不着（这就是上一版的 bug）。
		if (!frozen && ball.active && ball.lastHitter == 1 && ball.bouncedOn[0]
			&& ball.pos.z > 1.55f) {
			frozen = true;
			tutorialFreezeBall = true;
			// 高度同样摆到击球高度（横向、纵深一点都不动，球还是停在它自己飞到的位置）：
			// 不然球在 1.1 米高停住，三个动作的判定框都在拍面附近，玩家走过去也够不着
			holdPos = glm::vec3(ball.pos.x, tutHoldHeight(), ball.pos.z);
			ball.pos = holdPos;
			ball.vel = glm::vec3(0.0f);
			if (ballNode != NULL) ballNode->position = ball.pos;
			std::cout << "[教程] 实战：球停在 (" << ball.pos.x << "," << ball.pos.y << ","
				<< ball.pos.z << ")，走过去打" << std::endl;
		}
		if (frozen && ball.active) {
			ball.pos = holdPos;
			ball.vel = glm::vec3(0.0f);
			ball.bouncedOn[0] = true;
			if (ballNode != NULL) ballNode->position = ball.pos;
		}
		break;

	case TS_DONE:
		// 显示两秒「教程完成」，然后自动回主菜单
		if (stepT > 2.2f) finishTutorial();
		break;

	default:
		break;
	}

	// 停球时的红色光圈：位置、大小、透明度每帧跟着球走
	pulseUpdate(dt);
}

bool tutorialKey(int key)
{
	if (!active) return false;

	if (key == GLFW_KEY_ESCAPE || key == GLFW_KEY_TAB) {
		finishTutorial();
		return true;
	}

	// ---- 第 1 步：W / A / S / D 都按过一次 ----
	if (step == TS_MOVE) {
		switch (key) {
		case GLFW_KEY_W: keyDone[0] = true; break;
		case GLFW_KEY_A: keyDone[1] = true; break;
		case GLFW_KEY_S: keyDone[2] = true; break;
		case GLFW_KEY_D: keyDone[3] = true; break;
		default: break;
		}
	}

	// ---- 第 2 / 3 步：记下这一球发的是哪个落点 ----
	// 只在「球还在手里」的时候记：球飞出去以后再按 R/F/V 是无效的，
	// 不能拿它去污染下一次发球的落点记录。
	if ((step == TS_SERVE || step == TS_MOVE_SERVE) && !ball.active) {
		if (key == GLFW_KEY_R) lastServeZone = 0;
		if (key == GLFW_KEY_F) lastServeZone = 1;
		if (key == GLFW_KEY_V) lastServeZone = 2;
	}

	// ---- 第 4 步：J / K / L 各算一次（只有球停住了才算） ----
	if (step == TS_HIT && frozen) {
		int k = -1;
		if (key == GLFW_KEY_J) k = 0;
		if (key == GLFW_KEY_K) k = 1;
		if (key == GLFW_KEY_L) k = 2;
		if (k >= 0) {
			// 球不会自己凑到人跟前：玩家得把身位对上去，球进了这个动作的判定框才算到位。
			// 到位之后什么都不动，交给比赛正常挥拍——不再把球「贴」到框心（那就是瞬移）。
			if (!ballInReach(0, ball.pos, k, 1.0f)) {
				audioPlay("bounce", 0.45f);		// 听得出「这一下不算」，不是按键坏了
				float dx = holdPos.x - playerState.pos.x;
				float dz = holdPos.z - playerState.pos.z;
				std::cout << "[教程] 还没站到球跟前（水平距离 " << sqrtf(dx * dx + dz * dz)
					<< " 米），走过去再按" << std::endl;
				return true;		// 吞掉按键：原地别空挥
			}
			if (!hitDone[k]) {
				hitDone[k] = true;
				std::cout << "[教程] 按下 " << (k == 0 ? "J" : (k == 1 ? "K" : "L")) << " 接球" << std::endl;
			}
		}
	}

	// ---- 第 6 步实战：球停住了，先走过去，站到了再按键 ----
	if (step == TS_MATCH && frozen) {
		int k = -1;
		if (key == GLFW_KEY_U || key == GLFW_KEY_J || key == GLFW_KEY_M) k = 0;
		if (key == GLFW_KEY_I || key == GLFW_KEY_K || key == GLFW_KEY_COMMA) k = 1;
		if (key == GLFW_KEY_O || key == GLFW_KEY_L || key == GLFW_KEY_PERIOD) k = 2;
		if (k >= 0) {
			// 「走到了」直接看判定框有没有罩住球：球停在原地不动，
			// 位置对不对全看玩家自己走没走到（不再用「距离够近就把球贴过去」那一套）
			if (!ballInReach(0, holdPos, k, 1.0f)) {
				audioPlay("bounce", 0.45f);		// 让玩家听得出「这一下不算」，不是按键坏了
				float dx = holdPos.x - playerState.pos.x;
				float dz = holdPos.z - playerState.pos.z;
				std::cout << "[教程] 实战：还没走到球那儿（水平距离 "
					<< sqrtf(dx * dx + dz * dz) << " 米）" << std::endl;
				return true;		// 吞掉按键：原地别空挥，走过去再按
			}
			// 到位了：什么都不动，直接放开冻结，这一拍交给比赛正常挥拍
			frozen = false;
			tutorialFreezeBall = false;
			std::cout << "[教程] 实战：站到位了，出这一拍" << std::endl;
			return false;			// 交给比赛去挥拍
		}
	}

	if (key == GLFW_KEY_ENTER) {
		if (step == TS_DONE) {
			finishTutorial();
			return true;
		}
		// 第 5 步（认识键位）和最后：Enter 往下走
		if (step == TS_HIT_KEYS || step == TS_DONE) {
			nextStep();
			return true;
		}
		// 其它步骤不给跳过（用户要求「强制」跟着走），只有 Esc 能走人
	}
	return false;
}

void tutorialDebugStep(int n)
{
	// 自检出图：不写「已看过」，直接摆到某一步
	active = true;
	savedAiLevel = aiLevel;
	savedItemMode = itemMode;
	savedBestOf = matchBestOf;
	aiLevel = 0;
	itemMode = false;
	matchBestOf = 1;
	menuPage = MP_NONE;
	matchStart();
	match.coinPhase = 0;
	match.serveSide = 0;
	match.firstServer = 0;
	matchResetBall();
	match.serveClock = 99.0f;
	stepT = 0.0f;
	okT = 0.0f;
	enterStep(n);
}

// ---------------------------------------------------------------------------
// 开场对话
// ---------------------------------------------------------------------------
void tutorialIntroShow()
{
	introOn = true;
}

bool tutorialIntroActive()
{
	return introOn;
}

void tutorialIntroDraw()
{
	if (!introOn) return;

	float vw = vwOf();
	float vh = MENU_VH;

	float pw = 470.0f;
	float ph = 236.0f;
	float px = (vw - pw) * 0.5f;
	float py = (vh - ph) * 0.5f + 24.0f;

	hudBegin2DVirtual(vw, vh);
	hudSetAdditive(false);

	// 再压一层暗罩，让主菜单退到后面，注意力落在对话上
	hudDrawRect(0.0f, 0.0f, vw, vh, 0.02f, 0.02f, 0.04f, 0.38f);

	// 面板
	hudDrawRect(px, py, pw, ph, 0.05f, 0.07f, 0.10f, 0.94f);
	float b = 2.0f;
	hudDrawRect(px, py, pw, b, 0.35f, 0.88f, 1.00f, 0.90f);
	hudDrawRect(px, py + ph - b, pw, b, 0.35f, 0.88f, 1.00f, 0.90f);
	hudDrawRect(px, py, b, ph, 0.35f, 0.88f, 1.00f, 0.60f);
	hudDrawRect(px + pw - b, py, b, ph, 0.35f, 0.88f, 1.00f, 0.60f);

	hudSetAdditive(true);

	// 标题 + 两行正文
	{
		float h = 30.0f;
		float w = hudWidth("m_tut_dlg_title", h);
		drawHudImage("m_tut_dlg_title", px + (pw - w) * 0.5f, py + 22.0f, h);
	}
	{
		float h = 22.0f;
		float w = hudWidth("m_tut_dlg_l1", h);
		drawHudImage("m_tut_dlg_l1", px + (pw - w) * 0.5f, py + 70.0f, h);
		w = hudWidth("m_tut_dlg_l2", h);
		drawHudImage("m_tut_dlg_l2", px + (pw - w) * 0.5f, py + 100.0f, h);
		w = hudWidth("m_tut_dlg_l3", 19.0f);
		drawHudImage("m_tut_dlg_l3", px + (pw - w) * 0.5f, py + 132.0f, 19.0f);
	}

	// 主按钮：开始教程
	dlgGo.x = px + pw * 0.5f - 92.0f;
	dlgGo.y = py + ph - 62.0f;
	dlgGo.w = 184.0f;
	dlgGo.h = 40.0f;
	hudSetAdditive(false);
	hudDrawRect(dlgGo.x, dlgGo.y, dlgGo.w, dlgGo.h, 0.10f, 0.36f, 0.42f, 0.95f);
	hudDrawRect(dlgGo.x, dlgGo.y, dlgGo.w, 2.0f, 0.45f, 0.95f, 1.00f, 0.95f);
	hudDrawRect(dlgGo.x, dlgGo.y + dlgGo.h - 2.0f, dlgGo.w, 2.0f, 0.45f, 0.95f, 1.00f, 0.95f);
	hudSetAdditive(true);
	{
		float h = 22.0f;
		float w = hudWidth("m_tut_dlg_go", h);
		drawHudImage("m_tut_dlg_go", dlgGo.x + (dlgGo.w - w) * 0.5f, dlgGo.y + (dlgGo.h - h) * 0.5f + 1.0f, h);
	}

	// 次按钮：先去打（很小，放右下）
	dlgLater.x = px + pw - 96.0f;
	dlgLater.y = py + ph - 30.0f;
	dlgLater.w = 78.0f;
	dlgLater.h = 22.0f;
	{
		float h = 16.0f;
		float w = hudWidth("m_tut_dlg_later", h);
		drawHudImage("m_tut_dlg_later", dlgLater.x + (dlgLater.w - w) * 0.5f, dlgLater.y + 3.0f, h);
	}

	hudEnd2D();
}

bool tutorialIntroClick(double x, double y)
{
	if (!introOn) return false;

	double px = x * (double)MENU_VH / (double)HEIGHT;
	double py = y * (double)MENU_VH / (double)HEIGHT;

	if (dlgGo.has(px, py)) {
		introOn = false;
		tutorialStart();
		return true;
	}
	if (dlgLater.has(px, py)) {
		introOn = false;
		return true;
	}
	return true;			// 点在对话层上就别让菜单再吃这次点击
}

bool tutorialIntroKey(int key)
{
	if (!introOn) return false;

	if (key == GLFW_KEY_ENTER || key == GLFW_KEY_KP_ENTER || key == GLFW_KEY_SPACE) {
		introOn = false;
		tutorialStart();
		return true;
	}
	if (key == GLFW_KEY_ESCAPE) {
		introOn = false;		// 关掉对话，留在菜单（下次启动还会弹）
		return true;
	}
	return true;				// 对话开着的时候，其它键一律不往下传
}

// ---------------------------------------------------------------------------
// 绘制（教程进行中）
// ---------------------------------------------------------------------------
// 画一排按键字母块：done[i] == true 的亮青色，没按的暗灰
static void drawKeyRow(float cx, float cy, const char* const* texs, const bool* done,
	int n, float h, float gap)
{
	float total = 0.0f;
	for (int i = 0; i < n; i++) total += hudWidth(texs[i], h);
	total += gap * (float)(n - 1);

	float x = cx - total * 0.5f;
	for (int i = 0; i < n; i++) {
		float w = hudWidth(texs[i], h);

		// 每颗键先垫一块深色小方底 + 边框，黑底字贴图压在深色底上才看得清
		float pad = 7.0f;
		hudSetAdditive(false);
		hudDrawRect(x - pad, cy - pad, w + pad * 2.0f, h + pad * 2.0f, 0.04f, 0.06f, 0.09f, 0.88f);
		float cr = done[i] ? 0.35f : 0.42f;
		float cg = done[i] ? 0.92f : 0.50f;
		float cb = done[i] ? 0.70f : 0.58f;
		hudDrawRect(x - pad, cy - pad, w + pad * 2.0f, 2.0f, cr, cg, cb, 0.95f);
		hudDrawRect(x - pad, cy + h + pad - 2.0f, w + pad * 2.0f, 2.0f, cr, cg, cb, 0.95f);
		hudDrawRect(x - pad, cy - pad, 2.0f, h + pad * 2.0f, cr, cg, cb, 0.95f);
		hudDrawRect(x + w + pad - 2.0f, cy - pad, 2.0f, h + pad * 2.0f, cr, cg, cb, 0.95f);
		hudSetAdditive(true);

		if (done[i]) {
			drawHudImageColored(texs[i], x, cy, h, 0.50f, 1.00f, 0.70f);
		}
		else {
			drawHudImageColored(texs[i], x, cy, h, 0.92f, 0.94f, 1.00f);
		}
		x += w + gap;
	}
}

void tutorialDraw()
{
	if (!active) return;

	float hs = (float)HEIGHT / 640.0f;		// 跟 HUD 同一套缩放基准
	float cx = (float)WIDTH * 0.5f;

	hudBegin2D();
	hudSetAdditive(false);

	// 只做一条贴着屏幕上沿的横带（比分条下面），不压球台、不挡球飞行的路线
	float bandW = (float)WIDTH * 0.74f;
	float bandH = 58.0f * hs;
	float bandX = cx - bandW * 0.5f;
	float bandY = 62.0f * hs;
	hudDrawRect(bandX, bandY, bandW, bandH, 0.02f, 0.05f, 0.08f, 0.86f);
	hudDrawRect(bandX, bandY, bandW, 3.0f * hs, 0.35f, 0.88f, 1.0f, 0.90f);		// 顶部一条青色细边
	hudDrawRect(bandX, bandY + bandH - 3.0f * hs, bandW, 3.0f * hs, 0.35f, 0.88f, 1.0f, 0.90f);

	hudSetAdditive(true);

	// 当前这一步要做什么
	const char* tex = (step >= 0 && step <= TS_DONE) ? STEP_TEX[step] : "m_tut_s1";
	drawHudTextSolid(tex, cx, bandY + bandH * 0.5f, 27.0f * hs, 1.0f, 1.0f, 1.0f);

	// 「做得好！」短暂提示
	if (okT > 0.0f) {
		drawHudTextSolid("m_tut_ok", cx, bandY + bandH + 26.0f * hs, 30.0f * hs, 0.45f, 1.0f, 0.65f);
	}

	// 第 6 步实战：AI 把球打回来、球停住了 → 提醒「走过去再打」
	if (step == TS_MATCH && frozen) {
		drawHudTextSolid("m_tut_walk_hit", cx, bandY + bandH + 26.0f * hs, 28.0f * hs, 0.55f, 1.0f, 0.70f);
	}

	// ---- 进度：当前这一步还差什么 ----
	float progY = (float)HEIGHT - 76.0f * hs;		// 放到屏幕下方，别压住对面的小人
	if (okT <= 0.0f) {
		if (step == TS_MOVE) {
			static const char* const k[4] = { "m_key_w", "m_key_a", "m_key_s", "m_key_d" };
			drawKeyRow(cx, progY, k, keyDone, 4, 26.0f * hs, 12.0f * hs);
		}
		else if (step == TS_SERVE) {
			static const char* const k[3] = { "m_key_r", "m_key_f", "m_key_v" };
			drawKeyRow(cx, progY, k, serveDone, 3, 26.0f * hs, 12.0f * hs);
		}
		else if (step == TS_HIT) {
			static const char* const k[3] = { "m_key_j", "m_key_k", "m_key_l" };
			drawKeyRow(cx, progY, k, hitDone, 3, 26.0f * hs, 12.0f * hs);

			// 球停住了：先让玩家自己走过去；
			// 站到球跟前（正常击球框已经罩住球）才提示「按 J / K / L」
			if (frozen) {
				bool near = ballInReach(0, holdPos, 1, 1.0f);
				// 提示放到顶部横带正下方：以前压在屏幕中下部，正好被人物后脑勺挡住
				drawHudTextSolid(near ? "m_tut_hit_go" : "m_tut_walk_hit", cx,
					bandY + bandH + 26.0f * hs, 26.0f * hs, 0.55f, 1.0f, 0.70f);
			}
		}
	}

	// 两个出口放在屏幕最下面两个角，别和中间的球台抢位置
	{
		float ew = hudWidth("m_tut_esc", 21.0f * hs);
		hudSetAdditive(false);
		hudDrawRect(16.0f * hs, (float)HEIGHT - 44.0f * hs, ew + 26.0f * hs, 36.0f * hs,
			0.04f, 0.06f, 0.09f, 0.78f);
		hudSetAdditive(true);
		drawHudTextSolid("m_tut_esc", 16.0f * hs + (ew + 24.0f * hs) * 0.5f,
			(float)HEIGHT - 26.0f * hs, 21.0f * hs, 0.96f, 0.98f, 1.0f);
	}
	if (step == TS_HIT_KEYS) {
		float ew = hudWidth("m_tut_enter", 21.0f * hs);
		float bx = (float)WIDTH - 16.0f * hs - (ew + 24.0f * hs);
		hudSetAdditive(false);
		hudDrawRect(bx, (float)HEIGHT - 44.0f * hs, ew + 26.0f * hs, 36.0f * hs,
			0.04f, 0.06f, 0.09f, 0.78f);
		hudSetAdditive(true);
		drawHudTextSolid("m_tut_enter", bx + (ew + 24.0f * hs) * 0.5f,
			(float)HEIGHT - 26.0f * hs, 21.0f * hs, 0.96f, 0.98f, 1.0f);
	}

	hudEnd2D();
}