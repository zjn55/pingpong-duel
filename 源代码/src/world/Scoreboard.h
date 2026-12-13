#pragma once
// ===========================================================================
// world/Scoreboard.h —— 桌旁立式七段数码管比分牌
// 对外接口：buildScoreboard() 建牌子，setScoreDisplay() 写分数
// ===========================================================================

#include "Angel.h"
#include <glm/glm.hpp>
#include "../core/SceneGraph.h"

// 在 position 处立一块比分牌，整块绕 Y 轴转 yaw 度（90 = 面板朝 +X）
void buildScoreboard(SceneNode* parent, const glm::vec3& position, float yaw);

// 把分数写到牌子（十位为 0 时那一位熄灭）
void setScoreDisplay(int sp, int sa);

// 把局分（大比分）写到牌子下排的两小位数字
//   rp —— int，玩家赢了几局
//   ra —— int，AI 赢了几局
void setRoundDisplay(int rp, int ra);