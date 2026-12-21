#pragma once
// ===========================================================================
// world/Hall.h —— 深圳大学粤海校区「至柔馆（小球馆）」二楼乒乓球馆（球馆场景 + 选台）
//
// 整座球馆挂在 rootNode 下的独立子树 hallRoot 里，包含：
//   馆内：紫色反光地胶、白色方柱、灰色裸顶 + 吊装圆灯、大窗与米色窗帘、蓝色深大挡板、
//         8 张双鱼球台、横幅海报、场边长椅、场边站着的小人
//   馆外：浅蓝白方砖平顶楼（约三层高）、屋顶 3 片围网露天球场 + 4 根高杆灯 + 设备房、
//         正立面 3 组深色玻璃幕墙 +「至柔馆」铭牌、门前灰石台阶看台 + 红色露天看台、
//         广场夜景 + 行道树 + 校园路灯（只能在主菜单俯瞰，不可到馆外走动）
//
// 球馆与「比赛场地（arenaRoot）」各管各的：
//   - 主菜单 / 馆内走动：hallRoot 在原点，8 张静态球台都在，比赛场地藏起来
//   - 开局：把 hallRoot 平移 -所选球台坐标，让那张静态球台正好和原点上的活动球台重合，
//           同时把那张静态球台藏起来 —— 比赛物理仍然全部在原点算，一行都不用改
// ===========================================================================

#include "Angel.h"
#include "../core/SceneGraph.h"
#include <glm/glm.hpp>

// ---- 球馆尺寸（米）----
extern const float HALL_HX;			// 17.0：X 方向半宽（-17 ~ 17）
extern const float HALL_HZ;			// 11.5：Z 方向半深（-11.5 ~ 11.5）
extern const float HALL_H;

// ---- 挡板位置（和 Hall.cpp buildBarrier 的摆放一致，HallWalk 碰撞共用）----
// 每张球台左右各一块，沿 Z 方向长条摆放
extern const float HALL_BARRIER_OFFSET;		// 3.15：挡板中心离球台中心的 X 距离
extern const float HALL_BARRIER_HALF_LEN;	// 1.20：挡板沿 Z 方向半长（板长 2.40）
extern const float HALL_BARRIER_HALF_THICK;	// 0.025：挡板半厚（板厚 0.05）			// 6.2 ：层高

// ---- 8 张球台 / 12 盏吊灯（编译期常量，可作数组长度）----
enum { HALL_TABLE_COUNT = 8, HALL_LAMP_COUNT = 12 };

// 球馆根节点（比赛时整座球馆平移，让选中的球台正好落在原点）
extern SceneNode* hallRoot;

// 搭球馆：parent 一般是 rootNode
void buildHall(SceneNode* parent);

// 第 i 张球台在「球馆自身坐标系」里的中心 (x, 0, z)
glm::vec3 hallTableCenter(int i);

// 开局对齐：把球馆平移到第 i 张球台位于原点，并把这张静态球台藏掉（活动球台顶替它）
void hallAlignToTable(int i);

// 复原：球馆回原点、8 张静态球台全部显示、悬停光圈收掉
void hallReset();

// 悬停高亮：-1 = 不高亮；否则在该球台四周点亮金色光圈
void hallSetHover(int i);
int  hallHover();

// 射线拾取：给定世界空间射线，返回命中的球台编号（0..7），没命中返回 -1
int hallPickTable(const glm::vec3& rayOrigin, const glm::vec3& rayDir);

// 每帧更新：灯晕朝相机转（billboard）、悬停光圈呼吸
void hallUpdate(float dt, const glm::vec3& camPos, float camYawDeg);

// 把吊灯光晕 + 悬停光圈用加色混合叠到主画面上（主场景画完、HUD 之前调）
void hallDrawOverlay();

// 吊灯发光点位置（球馆自身坐标系）—— 也用作点光源
extern glm::vec3 hallLampPos[HALL_LAMP_COUNT];

// 当前球馆原点在世界里的平移量（hallRoot->position）
glm::vec3 hallOrigin();