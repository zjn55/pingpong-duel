#pragma once
// ===========================================================================
// ui/TutorialInternal.h —— 新手教程「内部」共享头（只给 ui/Tutorial*.cpp 用）
//
// 原 Tutorial.cpp 拆成三份后，绘制层（TutorialDraw.cpp）需要读取教程进度状态，
// 这些状态由 Tutorial.cpp 维护，在这里做内部声明；对外接口仍然只由 Tutorial.h 给出。
// ===========================================================================
#include <glm/glm.hpp>

// 教程步骤（0 起步，数值越大越靠后）
enum TutStep
{
	TS_MOVE = 0,		// W A S D 四个键都按过
	TS_SERVE,			// 按 J / K / L 打左 / 中 / 右三个落点各发一球
	TS_MOVE_SERVE,		// 先走一步，再按 J / K / L 发球（这一段没有 AI）
	TS_HIT,				// 球停住，用 J / K / L 各打回去一次（左 / 中 / 右落点）
	TS_HIT_KEYS,		// 认识 J / K / L 击球（Enter 继续）
	TS_MATCH,			// 和入门 AI 打一局
	TS_DONE				// 结束
};

extern const char* const STEP_TEX[];	// 每一步主提示贴图（定义在 Tutorial.cpp）
extern int gTutStep;					// 当前步骤
extern float gTutOkT;					// 「做得好」提示剩余时长
extern bool gTutKeyDone[4];				// 第 1 步：W/A/S/D 各按过没有
extern bool gTutServeDone[3];			// 第 2 步：左/中/右各发过没有
extern bool gTutHitDone[3];				// 第 4 步：左/中/右各打回去过没有
extern bool gTutFrozen;					// 第 4 步：球是否被冻住等按键
extern glm::vec3 gTutHoldPos;			// 第 4 步：冻球悬停的位置
