#pragma once
// ===========================================================================
// core/TableConfig.h —— 球台 / 场地 / 角色尺寸常量（world 与 game 共用）
//
// 这些常量描述「世界长什么样、多大」，不归比赛规则（game/Match）也不归场景（world/Scene）：
// 之前声明写在 game/Match.h、定义写在 world/Scene.cpp，导致 world 要反向 include game。
// 现在统一放这里：world 与 game 各自只依赖 core，不再互相引用。
// 单位：米。
// ===========================================================================

// ---- 乒乓球台（国际乒联标准尺寸）----
extern const float TABLE_LENGTH;	// 沿 Z 方向
extern const float TABLE_WIDTH;		// 沿 X 方向
extern const float TABLE_HEIGHT;	// 台面高度
extern const float TABLE_THICK;		// 台面厚度
extern const float NET_HEIGHT;		// 球网高度

// ---- 角色 ----
extern const float PERSON_RADIUS;	// 小人身体半径（挡球桌用）
extern const float PLAYER_SPEED;	// 玩家移动速度 m/s