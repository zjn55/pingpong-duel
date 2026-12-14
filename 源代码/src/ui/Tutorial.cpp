// ===========================================================================
// ui/Tutorial.cpp —— 新手教程
//
// 设计取舍：
//   教程不另写一套玩法，直接开一局真实比赛（AI 锁在「入门」），在旁边叠一层
//   引导。好处是玩家学到的手感、站位、击球判定跟正式比赛一模一样，
//   不会出现「教程里能打、真打就崩」。
//
//   每一步只认一个「真的做到了」的动作，做到了才往下走，也可以 Enter 跳过：
//     走位 → 发球 → 击球 → 规则读一遍 → 选道具 → 用道具
//
//   「已看过」写在 %APPDATA%\PingPongDuel\profile.ini 里（tutorial=1），
//   写不进去（比如目录只读）也只是每次都弹，不影响玩。
// ===========================================================================
#include "Angel.h"
#include "Tutorial.h"
#include "Hud.h"
#include "Menu.h"
#include "../core/Globals.h"
#include "../game/Match.h"
#include "../game/Ball.h"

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
	TS_INTRO = 0,		// 欢迎，Enter 开始
	TS_MOVE,			// 左右走位
	TS_SERVE,			// 发球
	TS_HIT,				// 击球
	TS_RULES,			// 规则说明，Enter 继续
	TS_ITEM_PICK,		// 道具赛：发球穿墙选道具
	TS_ITEM_USE,		// 空格用道具
	TS_DONE				// 结束
};

// 每一步的主提示贴图（assets/ui 下，gen_ui.ps1 生成）
static const char* STEP_TEX[] = {
	"m_tut_intro",
	"m_tut_move",
	"m_tut_serve",
	"m_tut_hit",
	"m_tut_rules",
	"m_tut_pick",
	"m_tut_use",
	"m_tut_done"
};

// ---------------------------------------------------------------------------
// 状态
// ---------------------------------------------------------------------------
static bool active = false;
static int  step = TS_INTRO;
static float stepT = 0.0f;			// 这一步已经过了多少秒
static float okT = 0.0f;			// 「做得好」还挂多久
static float startX = 0.0f;			// 走位那一步的起始 X
static int  hitBase = 0;			// 击球那一步开始时 playerHitCount 的值
static int  sfxBase = 0;			// 用道具那一步开始时 itemUseSfxCount 的值

// 进教程前的设置，退出时还原，别把玩家的选择改坏
static int  savedAiLevel = 2;
static bool savedItemMode = false;
static int  savedBestOf = 3;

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
// 步骤推进
// ---------------------------------------------------------------------------
static void enterStep(int n)
{
	if (n < TS_INTRO) n = TS_INTRO;
	if (n > TS_DONE)  n = TS_DONE;

	step = n;
	stepT = 0.0f;

	switch (n) {
	case TS_MOVE:
		startX = playerState.pos.x;
		break;
	case TS_HIT:
		hitBase = playerHitCount;
		break;
	case TS_ITEM_PICK:
		// 直接跳进「发球选道具」这一阶段（和正式道具赛用的是同一个流程）
		itemMode = true;
		matchDebugPick();
		std::cout << "[教程] 进入选道具阶段" << std::endl;
		break;
	case TS_ITEM_USE:
		sfxBase = itemUseSfxCount();
		break;
	default:
		break;
	}
}

static void finishTutorial()
{
	active = false;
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
	itemMode = false;		// 先打普通对打，到道具那一步再临时打开
	matchBestOf = 1;		// 教程只打一局，别拖

	menuPage = MP_NONE;
	matchStart();			// 进 GS_PLAYING，球交到玩家手上

	active = true;
	stepT = 0.0f;
	okT = 0.0f;
	enterStep(TS_INTRO);
	std::cout << "[教程] 开始新手教程（AI 入门）" << std::endl;
}

bool tutorialActive()
{
	return active;
}

void tutorialUpdate(float dt)
{
	if (!active) return;
	if (gameState != GS_PLAYING && gameState != GS_OVER) return;

	stepT += dt;
	if (okT > 0.0f) okT -= dt;

	// 教程期间不判发球超时（新手会盯着提示慢慢看）
	if (match.pointPause <= 0.0f && match.pickPhase == 0) {
		match.serveClock = 99.0f;
	}

	// 万一一局被 AI 打完了，直接重开一局，别让教程卡在结算画面
	if (match.over || match.roundEnded) {
		matchStart();
		std::cout << "[教程] 这一局打完了，重开一局继续教学" << std::endl;
		return;
	}

	switch (step) {
	case TS_MOVE:
		if (fabsf(playerState.pos.x - startX) > 0.55f) {
			std::cout << "[教程] 走位完成" << std::endl;
			nextStep();
		}
		break;

	case TS_SERVE:
		// 球真的从手里出去了，而且是玩家发的
		if (ball.active && ball.lastHitter == 0) {
			std::cout << "[教程] 发球完成" << std::endl;
			nextStep();
		}
		break;

	case TS_HIT:
		if (playerHitCount > hitBase) {
			std::cout << "[教程] 击球完成" << std::endl;
			nextStep();
		}
		break;

	case TS_ITEM_PICK:
		// finishItemPick() 会把 pickMine 写成选到的道具
		if (match.pickMine >= 0 && match.pickPhase == 0) {
			std::cout << "[教程] 选到道具：" << itemHeldName() << std::endl;
			nextStep();
		}
		break;

	case TS_ITEM_USE:
		if (itemUseSfxCount() > sfxBase || playerState.itemHeld == ITEM_NONE) {
			std::cout << "[教程] 道具已使用" << std::endl;
			nextStep();
		}
		break;

	default:
		break;		// INTRO / RULES / DONE 只等 Enter
	}
}

bool tutorialKey(int key)
{
	if (!active) return false;

	if (key == GLFW_KEY_ESCAPE) {
		finishTutorial();
		return true;
	}
	if (key == GLFW_KEY_TAB) {			// 教程里不让 Tab 抽身，免得回来状态错位
		finishTutorial();
		return true;
	}
	if (key == GLFW_KEY_ENTER) {
		if (step == TS_DONE) finishTutorial();
		else if (step == TS_INTRO || step == TS_RULES) nextStep();
		else nextStep();				// 其它步骤 Enter = 跳过这一步
		return true;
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
	matchBestOf = 1;
	if (n != TS_ITEM_PICK) itemMode = false;
	menuPage = MP_NONE;
	matchStart();
	stepT = 0.0f;
	okT = 0.0f;
	enterStep(n);
}

// ---------------------------------------------------------------------------
// 绘制
// ---------------------------------------------------------------------------
void tutorialDraw()
{
	if (!active) return;

	float hs = (float)HEIGHT / 640.0f;		// 跟 HUD 同一套缩放基准
	float cx = (float)WIDTH * 0.5f;

	hudBegin2D();
	hudSetAdditive(false);

	// 只做一条贴着屏幕上沿的横带（比分条下面），不压球台、不挡球飞行的路线
	float bandW = (float)WIDTH * 0.72f;
	float bandH = 58.0f * hs;
	float bandX = cx - bandW * 0.5f;
	float bandY = 62.0f * hs;
	hudDrawRect(bandX, bandY, bandW, bandH, 0.02f, 0.05f, 0.08f, 0.82f);
	hudDrawRect(bandX, bandY, bandW, 3.0f * hs, 0.35f, 0.88f, 1.0f, 0.90f);		// 顶部一条青色细边
	hudDrawRect(bandX, bandY + bandH - 3.0f * hs, bandW, 3.0f * hs, 0.35f, 0.88f, 1.0f, 0.90f);

	hudSetAdditive(true);

	// 当前这一步要做什么
	const char* tex = (step >= 0 && step <= TS_DONE) ? STEP_TEX[step] : "m_tut_intro";
	drawHudTextSolid(tex, cx, bandY + bandH * 0.5f, 28.0f * hs, 1.0f, 1.0f, 1.0f);

	// 「做得好！」短暂提示
	if (okT > 0.0f) {
		drawHudTextSolid("m_tut_ok", cx, bandY + bandH + 26.0f * hs, 32.0f * hs, 0.45f, 1.0f, 0.65f);
	}

	// 两个出口放在屏幕最下面两个角，别和中间的球台抢位置
	drawHudTextSolid("m_tut_esc", 110.0f * hs, (float)HEIGHT - 22.0f * hs, 19.0f * hs, 0.85f, 0.85f, 0.85f);
	drawHudTextSolid("m_tut_skip", (float)WIDTH - 150.0f * hs, (float)HEIGHT - 22.0f * hs, 19.0f * hs, 0.85f, 0.85f, 0.85f);

	hudEnd2D();
}