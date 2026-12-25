#pragma once
// ===========================================================================
// game/HallWalk.h —— 球馆内第三人称走动 + 选台
//
// 操作：WASD 走动（相对相机方向）、按住鼠标左/右键拖动转视角、
//       鼠标对着球台点击（或按 E）= 选中这张球台，弹「对战设置」面板；
//       走到大门跟前玻璃门自动滑开，可以一直走出球馆到广场上绕着整栋建筑看；
//       Esc = 回主菜单（面板开着时先关面板）
//
// 相机：第三人称跟在角色后上方，俯仰 2°~48°、距离 3.7 米；馆内不穿墙，
//       馆外可以在整个广场上空环绕
// ===========================================================================

#include "Angel.h"
#include <glm/glm.hpp>

// 进入球馆：显示馆内角色、隐藏比赛场地、球馆复位
// 参数：restorePos —— bool，false（默认）= 从菜单 / 首次大厅入口进馆，回到入口初始站位和默认视角；
//        true = 从对局退出回球馆，恢复 hallWalkBeginMatch() 记下的赛前站位、相机朝向 / 俯仰 / 距离
void hallWalkEnter(bool restorePos = false);

// 离开球馆（回主菜单 / 去比赛前调用）：藏角色、收光圈
void hallWalkLeave();

// 开始比赛：记住赛前在球馆里的站位与视角、藏角色、显示比赛场地、把球馆对齐到第 table 张球台（0..7）
// 参数：table —— int，球台编号 0..7
void hallWalkBeginMatch(int table);

// 每帧更新（在 main 主循环里调；菜单面板开着时不响应移动）
//   dt —— float，本帧时间（秒）
void hallWalkUpdate(float dt);

// 菜单面板盖在馆内时锁住移动（true = 人不许走）。
// 由流程层每帧同步传入（原先是 HallWalk 直接 include ui/Menu.h 查 menuPageOpen()）。
void hallWalkSetInputLocked(bool locked);

// 鼠标拖动转视角：dx/dy —— double，本帧鼠标位移（像素）
void hallWalkMouse(double dx, double dy);

// 每帧同步鼠标位置（帧缓冲坐标），供悬停高亮 / 点击拾取用
void hallWalkSetMouse(double mx, double my);

// 当前鼠标指着的球台（-1 = 没有）——在 hallWalkUpdate 里更新
int hallWalkHover();

// 鼠标左键点击：点中球台返回编号 0..7，否则 -1（不弹面板，由 main 决定）
int hallWalkPickAtMouse();

// 角色脚下挨着的球台（按站位到球台的距离判定，与鼠标指哪无关）：0..7，附近没有 = -1
// 用于「走近球台按空格开局」：靠近时球台也会高亮，空格直接弹对战面板
int hallWalkNearTable();

// 当前相机状态（display 里算主视图用）
void hallWalkCamera(glm::vec3& eye, glm::vec3& at);

// 相机水平角（给吊灯光晕 billboard 用）
float hallWalkCamYawDeg();

// 当前操控角色的站位（世界坐标）
extern glm::vec3 hallWalkPos;

// 外观页改了身体颜色后调用：把 lookLocal.body 立刻刷到球馆里操控的角色身上
void hallWalkApplyLook();

// ---- 联机大厅：同大厅队友的角色（身体颜色 = 对方在外观页选的颜色）----
// 每帧在馆内状态下调用：on = true 显示队友并更新站位/步态；on = false 藏起来
//   on        —— bool，队友是否在线 / 是否该显示
//   pos       —— const glm::vec3&，队友脚底位置（已经平滑过的球馆坐标）
//   yawDeg    —— float，队友朝向（度，和相机水平角同一定义：0 = 面朝 -Z）
//   bodyColor —— const glm::vec3&，队友的身体颜色（大厅广播里带过来的，变了会自动重刷）
//   dt        —— float，本帧时间（秒），用来推进走路摆臂
// 多人版：count 个在线玩家（最多 5 个），数组一一对应；
// avatarIdx —— 每个人的表情头像编号 0..7（大厅广播里带过来的，传给 NULL 按 0 处理）
void hallWalkPeersSync(int count, const glm::vec3* pos, const float* yawDeg, const glm::vec3* bodyColor,
	const int* avatarIdx, float dt);

// ---- 自检入口（截图用）----
//   x/z —— 角色站位；camYaw/camPitch —— 相机朝向；hover —— 强制高亮的球台（-1 = 按鼠标算）
void hallWalkDebug(float x, float z, float camYaw, float camPitch, int hover);