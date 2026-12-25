// ===========================================================================
// core/TableConfig.cpp —— 球台 / 场地 / 角色尺寸常量的定义
// ===========================================================================
#include "TableConfig.h"

// ---- 乒乓球台（国际乒联标准尺寸）----
const float TABLE_LENGTH = 2.74f;	// 沿 Z 方向
const float TABLE_WIDTH = 1.525f;	// 沿 X 方向
const float TABLE_HEIGHT = 0.76f;	// 台面高度
const float TABLE_THICK = 0.04f;	// 台面厚度
const float NET_HEIGHT = 0.1525f;	// 球网高度

// ---- 角色 ----
const float PERSON_RADIUS = 0.28f;	// 小人身体半径（挡球桌用）
const float PLAYER_SPEED = 2.09f;	// 玩家移动速度 m/s（原 2.6 → 2.2 → 再降 5% 到 2.09，让走位更从容）