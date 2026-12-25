// ===========================================================================
// game/HallWalk.cpp —— 球馆内第三人称走动 + 选台
// ===========================================================================
#include "Angel.h"
#include "HallWalk.h"
#include "../world/Hall.h"
#include "../world/Scene.h"
#include "../world/Person.h"
#include "Appearance.h"
#include "../core/Globals.h"
#include <cmath>
#include <cstdio>
#include <iostream>

// ---- 状态 ----
glm::vec3 hallWalkPos(0.0f, 0.0f, 9.6f);	// 角色脚底（世界坐标，球馆在原点）
static float camYaw = 0.0f;					// 相机水平角（度；0 = 相机在角色 +Z 身后）。角色永远背对相机、面朝 camYaw 正前方，不跟着 WASD 转
static float camPitch = 15.0f;				// 相机俯仰角（度）
static float camDist = 3.7f;
static glm::vec3 lastPos(0.0f);				// 上一帧位置（算步态用）

// 赛前在球馆里的站位与视角：hallWalkBeginMatch() 记下来，从对局退出回球馆时（hallWalkEnter(true)）恢复，
// 不再把人重置到入口初始位置；默认值 = 第一次进馆的初始站位 / 视角。
static glm::vec3 savedHallPos(0.0f, 0.0f, 7.4f);
static float savedCamYaw = 0.0f;
static float savedCamPitch = 15.0f;
static float savedCamDist = 3.7f;

static PersonRig avatar;
static bool avatarBuilt = false;

// 联机大厅里的其他玩家角色（最多 5 个，懒创建；只有联机大厅有人时才建）
static const int HALL_PEER_MAX = 5;
struct HallPeerRig {
	PersonRig rig;
	bool built;
	bool visible;
	glm::vec3 lastPos;
	glm::vec3 bodyShown;
	int avatarShown;
};
static HallPeerRig peerRigs[HALL_PEER_MAX] = {};
static void hideAllPeerRigs()
{
	for (int i = 0; i < HALL_PEER_MAX; i++) {
		if (peerRigs[i].built) peerRigs[i].rig.root->visible = 0;
		peerRigs[i].visible = false;
	}
}

static double mouseX = 0.0, mouseY = 0.0;	// 鼠标（帧缓冲坐标）
static bool mouseValid = false;
static int hoverNow = -1;
static float hoverCheckTimer = 0.0f;

static int forceHover = -1;					// 自检：强制高亮某张球台（>=0 时覆盖鼠标拾取）
static bool debugCamLocked = false;			// 自检：锁住相机（不让每帧钳制改掉）

static const float WALK_SPEED = 3.4f;		// 角色走动速度（米/秒）
static const float WALK_RADIUS = 0.32f;		// 角色碰撞半径（米）

// ---------------------------------------------------------------------------
// 可行走区域（球馆自身坐标 x,z）—— 只能在馆内走动（至柔馆外立面没有对外的正门，
// 馆外只能从主菜单的高空全景机位俯瞰，不能走出来）
//   |x| <= HX-0.55，z ∈ [-HZ+0.55, HZ-0.55]
// 参数：x / z —— float，角色脚底位置（球馆自身坐标）
// 返回：bool，true = 这个位置能站人
// ---------------------------------------------------------------------------
static bool inWalkRegion(float x, float z)
{
	return fabsf(x) <= HALL_HX - 0.55f && z >= -HALL_HZ + 0.55f && z <= HALL_HZ - 0.55f;
}

// ---------------------------------------------------------------------------
// 馆内障碍：把角色推离方柱和球台（圆角矩形近似）
//   p —— glm::vec3&，角色脚底位置（原地修改）
// ---------------------------------------------------------------------------
static void resolveInnerObstacles(glm::vec3& p)
{
	// 白色方柱（半宽 0.31）
	const float pillarX[4] = { -15.0f, -7.6f, 7.6f, 15.0f };
	for (int i = 0; i < 4; i++) {
		float hx = 0.31f + WALK_RADIUS;
		float dx = p.x - pillarX[i];
		float dz = p.z - 0.0f;
		if (fabsf(dx) < hx && fabsf(dz) < hx) {
			float ox = hx - fabsf(dx);
			float oz = hx - fabsf(dz);
			if (ox < oz) p.x = pillarX[i] + (dx >= 0.0f ? hx : -hx);
			else p.z = 0.0f + (dz >= 0.0f ? hx : -hx);
		}
	}

	// 8 张球台（半宽 0.7625 + 半径，半长 1.37 + 半径）
	for (int i = 0; i < HALL_TABLE_COUNT; i++) {
		glm::vec3 c = hallTableCenter(i);
		float hx = 0.7625f + WALK_RADIUS;
		float hz = 1.37f + WALK_RADIUS;
		float dx = p.x - c.x;
		float dz = p.z - c.z;
		if (fabsf(dx) < hx && fabsf(dz) < hz) {
			float ox = hx - fabsf(dx);
			float oz = hz - fabsf(dz);
			if (ox < oz) p.x = c.x + (dx >= 0.0f ? hx : -hx);
			else p.z = c.z + (dz >= 0.0f ? hz : -hz);
		}
	}

	// 每张球台左右两块蓝色挡板（沿 Z 方向的长条薄板，AABB 推离）
	// X 方向多留 0.06 米：肩膀比碰撞半径略宽，贴住挡板时别让手臂插进板子里
	for (int i = 0; i < HALL_TABLE_COUNT; i++) {
		glm::vec3 c = hallTableCenter(i);
		float hx = HALL_BARRIER_HALF_THICK + WALK_RADIUS + 0.06f;
		float hz = HALL_BARRIER_HALF_LEN + WALK_RADIUS;
		for (int s = -1; s <= 1; s += 2) {
			float bx = c.x + s * HALL_BARRIER_OFFSET;
			float bz = c.z;
			float dx = p.x - bx;
			float dz = p.z - bz;
			if (fabsf(dx) < hx && fabsf(dz) < hz) {
				float ox = hx - fabsf(dx);
				float oz = hz - fabsf(dz);
				if (ox < oz) p.x = bx + (dx >= 0.0f ? hx : -hx);
				else p.z = bz + (dz >= 0.0f ? hz : -hz);
			}
		}
	}
}

// ---------------------------------------------------------------------------
// 带碰撞的位移：先试整步，被挡住就分别试只走 X / 只走 Z（贴墙滑步），都不行就原地不动
//   p     —— glm::vec3&，角色脚底位置（原地修改）
//   delta —— const glm::vec3&，本帧想走的位移（y 分量忽略）
// ---------------------------------------------------------------------------
static void moveWithCollision(glm::vec3& p, const glm::vec3& delta)
{
	glm::vec3 old = p;
	glm::vec3 np = old + delta;
	if (!inWalkRegion(np.x, np.z)) {
		glm::vec3 pa(np.x, 0.0f, old.z);
		glm::vec3 pb(old.x, 0.0f, np.z);
		if (inWalkRegion(pa.x, pa.z)) np = pa;
		else if (inWalkRegion(pb.x, pb.z)) np = pb;
		else np = old;
	}
	resolveInnerObstacles(np);
	p = np;
}

// ---------------------------------------------------------------------------
// 相机能不能待在这个点
//   p —— const glm::vec3&，世界坐标（球馆在原点时就是球馆自身坐标）
// 返回：bool，true = 允许
// 说明：机位只允许在馆内（离墙留 0.35 米、离天花板留 0.25 米），拖到墙外就会被挡住
// ---------------------------------------------------------------------------
static bool cameraAllowed(const glm::vec3& p)
{
	const float HX = HALL_HX, HZ = HALL_HZ, H = HALL_H;
	if (p.y < 0.28f) return false;
	return fabsf(p.x) < HX - 0.35f && p.z > -HZ + 0.35f && p.z < HZ - 0.35f && p.y < H - 0.25f;
}

// ---------------------------------------------------------------------------
// 第三人称相机：目标 = 角色胸口上方 1.50 米；
// 相机在目标身后 camDist 米，按 camYaw/camPitch 球坐标摆放；
// 从目标朝期望机位「逐步试探」，只走到最后一个合法位置 —— 这样在馆内不穿墙、不钻天花板
//   eye / at —— glm::vec3&，输出：相机位置 / 注视点
// ---------------------------------------------------------------------------
void hallWalkCamera(glm::vec3& eye, glm::vec3& at)
{
	float cy = glm::radians(camYaw);
	float cp = glm::radians(camPitch);
	at = hallWalkPos + glm::vec3(0.0f, 1.50f, 0.0f);
	glm::vec3 desired = at + glm::vec3(sinf(cy) * cosf(cp), sinf(cp), cosf(cy) * cosf(cp)) * camDist;

	if (debugCamLocked) {			// 自检锁机位：不钳
		eye = desired;
		return;
	}
	const int STEPS = 24;
	float t = 0.0f;
	for (int i = 1; i <= STEPS; i++) {
		float k = (float)i / (float)STEPS;
		glm::vec3 p = at + (desired - at) * k;
		if (!cameraAllowed(p)) break;
		t = k;
	}
	eye = at + (desired - at) * t;
	if (eye.y < 0.30f) eye.y = 0.30f;
}

float hallWalkCamYawDeg()
{
	return camYaw;
}

// ---------------------------------------------------------------------------
// 鼠标像素 → 世界射线（主相机）
//   outO/outD —— 输出：射线起点、方向（已归一化）
// 返回 bool：鼠标位置有效才返回 true
// ---------------------------------------------------------------------------
static bool mouseRay(glm::vec3& outO, glm::vec3& outD)
{
	if (!mouseValid || WIDTH <= 0 || HEIGHT <= 0) return false;
	glm::vec3 eye, at;
	hallWalkCamera(eye, at);
	glm::mat4 view = glm::lookAt(eye, at, glm::vec3(0.0f, 1.0f, 0.0f));
	glm::mat4 proj = glm::perspective(glm::radians(camera->fov),
		(float)WIDTH / (float)HEIGHT, camera->near, camera->far);
	float ndcx = 2.0f * (float)mouseX / (float)WIDTH - 1.0f;
	float ndcy = 1.0f - 2.0f * (float)mouseY / (float)HEIGHT;
	glm::mat4 inv = glm::inverse(proj * view);
	glm::vec4 p0 = inv * glm::vec4(ndcx, ndcy, -1.0f, 1.0f);
	glm::vec4 p1 = inv * glm::vec4(ndcx, ndcy, 1.0f, 1.0f);
	if (fabsf(p0.w) < 1e-6f || fabsf(p1.w) < 1e-6f) return false;
	p0 /= p0.w;
	p1 /= p1.w;
	outO = glm::vec3(p0);
	outD = glm::normalize(glm::vec3(p1 - p0));
	return true;
}

int hallWalkPickAtMouse()
{
	glm::vec3 o, d;
	if (!mouseRay(o, d)) return -1;
	return hallPickTable(o, d);
}

int hallWalkHover()
{
	return hoverNow;
}

// ---------------------------------------------------------------------------
// 角色此刻挨着的球台（按脚下位置到每张球台的俯视距离判定，和鼠标指哪张无关）
// 参数：无（读角色 root 的位置，没建角色时读 hallWalkPos）
// 返回：int，0..7 = 在「靠近」范围内的最近一张球台编号；-1 = 附近没有球台
// 说明：球台半尺寸约 长 1.37 / 宽 0.76，判定范围在此基础上各向外放宽 1.05 米，
//       站在台边一圈都能按空格开局；同时挨着两张时取更近的那张。
// ---------------------------------------------------------------------------
int hallWalkNearTable()
{
	const float hx = 0.76f + 1.05f;
	const float hz = 1.37f + 1.05f;
	glm::vec3 p = avatarBuilt ? avatar.root->position : hallWalkPos;
	int best = -1;
	float bestD = 1e9f;
	for (int i = 0; i < 8; i++) {
		glm::vec3 c = hallTableCenter(i);
		float dx = fabsf(p.x - c.x);
		float dz = fabsf(p.z - c.z);
		if (dx > hx || dz > hz) continue;			// 不在放宽后的球台矩形里 = 不靠近
		float d = dx * dx + dz * dz;
		if (d < bestD) { bestD = d; best = i; }
	}
	return best;
}

void hallWalkSetMouse(double mx, double my)
{
	mouseX = mx;
	mouseY = my;
	mouseValid = true;
}

// ---------------------------------------------------------------------------
// 进入球馆
// ---------------------------------------------------------------------------
static bool inputLocked = false;		// 菜单面板盖在馆内时锁住移动（由流程层每帧同步，不再直接查 ui/Menu）

void hallWalkSetInputLocked(bool locked)
{
	inputLocked = locked;
}

void hallWalkEnter(bool restorePos)
{
	if (!avatarBuilt) {
		// 馆内操控的角色：同样是可以动骨架的小人，身体颜色 = 外观页选的颜色
		avatar = buildPerson("馆内角色", rootNode, glm::vec3(0.0f), glm::vec3(0.20f, 0.42f, 0.78f), 0.0f);
		avatarBuilt = true;
	}
	setBodyColor(avatar, lookLocal.body);
	setFaceAvatar(avatar, lookLocal.avatar);		// 馆内自己的脸也贴外观页选的头像

	if (restorePos) {
		// 从对局退出回球馆：恢复赛前站着的位置与视角，不刷新到入口
		hallWalkPos = savedHallPos;
		camYaw = savedCamYaw;
		camPitch = savedCamPitch;
		camDist = savedCamDist;
		std::cout << "[球馆] 恢复赛前站位 (" << hallWalkPos.x << ", " << hallWalkPos.z
			<< ")，视角 " << camYaw << "°" << std::endl;
	}
	else {
		hallWalkPos = glm::vec3(0.0f, 0.0f, 7.4f);	// 站在馆内靠前（离前墙约 4 米，留出相机在身后的空间），面朝馆内
		camYaw = 0.0f;
		camPitch = 15.0f;
		camDist = 3.7f;
	}
	lastPos = hallWalkPos;
	hoverNow = -1;
	forceHover = -1;
	debugCamLocked = false;

	avatar.root->visible = 1;
	avatar.root->position = hallWalkPos;
	avatar.root->rotation.y = camYaw;	// 角色背对相机、面朝镜头前方（0 = 看向 -Z 馆内）

	// 其他玩家角色先藏起来，等大厅每帧按在线状态再摆出来
	hideAllPeerRigs();

	// 说明：切到 GS_HALL 与收起菜单面板由流程层（app/GameFlow）负责，本模块只管球馆自己
	// （角色、球馆复位、比赛场地显隐）

	sceneSetArenaVisible(0);			// 藏起比赛场地，让 8 张静态球台都露出来
	hallReset();						// 球馆回原点、8 张静态球台全显示
	hallSetHover(-1);
}

void hallWalkLeave()
{
	if (avatarBuilt) avatar.root->visible = 0;
	hideAllPeerRigs();
	hoverNow = -1;
	forceHover = -1;
	debugCamLocked = false;
	hallSetHover(-1);
	sceneSetArenaVisible(0);
	hallReset();
}

void hallWalkBeginMatch(int table)
{
	// 进对局前记住当前在球馆里的站位 / 视角（只有人正站在馆里时才记；直接命令开局则用默认初始值）
	if (avatarBuilt && avatar.root->visible) {
		savedHallPos = hallWalkPos;
		savedCamYaw = camYaw;
		savedCamPitch = camPitch;
		savedCamDist = camDist;
		std::cout << "[球馆] 记住赛前站位 (" << savedHallPos.x << ", " << savedHallPos.z
			<< ")，视角 " << savedCamYaw << "°" << std::endl;
	}
	if (avatarBuilt) avatar.root->visible = 0;
	hideAllPeerRigs();
	hoverNow = -1;
	forceHover = -1;
	hallSetHover(-1);
	sceneSetArenaVisible(1);
	hallAlignToTable(table);
}

// ---------------------------------------------------------------------------
// 鼠标拖动：水平角改 camYaw、俯仰角改 camPitch
// ---------------------------------------------------------------------------
void hallWalkMouse(double dx, double dy)
{
	camYaw -= (float)dx * 0.28f * camSens;
	if (camYaw > 180.0f) camYaw -= 360.0f;
	if (camYaw < -180.0f) camYaw += 360.0f;
	camPitch += (float)dy * 0.18f * camSens;
	if (camPitch < 2.0f) camPitch = 2.0f;
	if (camPitch > 48.0f) camPitch = 48.0f;
}

// ---------------------------------------------------------------------------
// 每帧更新：走动 + 朝向 + 步态 + 悬停高亮
// ---------------------------------------------------------------------------
void hallWalkUpdate(float dt)
{
	if (avatarBuilt) {
		// 面板开着（比如点球台弹出对战设置）时，人站着不动
		bool locked = inputLocked || debugCamLocked;
		glm::vec3 move(0.0f);

		if (!locked) {
			int mx = 0, mz = 0;
			if (keyDown[GLFW_KEY_W]) mz += 1;		// 向前（远离相机）
			if (keyDown[GLFW_KEY_S]) mz -= 1;
			if (keyDown[GLFW_KEY_A]) mx -= 1;
			if (keyDown[GLFW_KEY_D]) mx += 1;

			if (mx != 0 || mz != 0) {
				// 相机在角色身后 (sin(camYaw), cos(camYaw)) 方向，所以「前」是它的反方向
				float cy = glm::radians(camYaw);
				glm::vec3 fwd(-sinf(cy), 0.0f, -cosf(cy));
				glm::vec3 right(cosf(cy), 0.0f, -sinf(cy));
				move = fwd * (float)mz + right * (float)mx;
				float len = sqrtf(move.x * move.x + move.z * move.z);
				if (len > 1e-4f) {
					move /= len;
					moveWithCollision(hallWalkPos, move * (WALK_SPEED * dt));
				}
			}
		}

		// 应用到骨架：角色朝向永远 = 相机水平角（相机始终在背后），
		// 按 A/D 横移或按 S 后退时人是侧移/倒退，不会自己掉头把背对镜头变成正脸
		avatar.root->position = hallWalkPos;
		avatar.root->rotation.y = camYaw;
		// 步态要的是「相对小人自己」的位移：往前为正 dz、往右为正 dx，
		// 这样前进是正常迈步，横移是螃蟹碎步，倒退是倒着走
		float dxw = hallWalkPos.x - lastPos.x;
		float dzw = hallWalkPos.z - lastPos.z;
		float cy = glm::radians(camYaw);
		float fwdX = -sinf(cy), fwdZ = -cosf(cy);		// 小人的正前方
		float rgtX = cosf(cy), rgtZ = -sinf(cy);		// 小人的右手方向
		float dxLocal = dxw * rgtX + dzw * rgtZ;
		float dzLocal = dxw * fwdX + dzw * fwdZ;
		updateWalk(avatar, dxLocal, dzLocal, 0.09f, dt);
		// 身体律动：球馆里是「日常走路」模式——左右手和各自的同侧腿反相、自然摆臂，身体直立；
// 进对局后 syncPerson 会换成乒乓球准备姿势（playMode = true），两边互不干扰
		float bodyY = poseBody(avatar, -1, 0.0f, dt, false);
		avatar.root->position.y += bodyY;
		lastPos = hallWalkPos;

		// 悬停高亮：每 0.05 秒拾取一次（别每帧做矩阵求逆）
		if (forceHover >= 0) {
			if (hoverNow != forceHover) {
				hoverNow = forceHover;
				hallSetHover(hoverNow);
			}
		}
		else if (locked) {
			if (hoverNow != -1) {
				hoverNow = -1;
				hallSetHover(-1);
			}
		}
		else {
			hoverCheckTimer -= dt;
			if (hoverCheckTimer <= 0.0f) {
				hoverCheckTimer = 0.05f;
				int h = hallWalkPickAtMouse();
				if (h < 0) h = hallWalkNearTable();	// 鼠标没指着时，走近了的球台也亮起来
				if (h != hoverNow) {
					hoverNow = h;
					hallSetHover(h);
				}
			}
		}
	}
}

// ---------------------------------------------------------------------------
// 外观页改了身体颜色：立刻刷到球馆里操控的角色身上（还没进过馆时什么都不做）
// ---------------------------------------------------------------------------
void hallWalkApplyLook()
{
	if (avatarBuilt) {
		setBodyColor(avatar, lookLocal.body);
		setFaceAvatar(avatar, lookLocal.avatar);	// 外观页换头像立刻生效
	}
}

// ---------------------------------------------------------------------------
// 联机大厅：同大厅队友的角色（身体颜色 = 对方在外观页选的颜色）
// 做法和自己完全一样：按「相对自己朝向」的位移驱动 updateWalk + poseBody(日常走路)，
// 所以队友走起来也是自然摆臂迈腿；位置平滑交给 LanLobby 做（这里收到的是平滑后的点）
// 参数：
//   on        —— bool，队友是否在线 / 是否该显示；false 时藏起来直接返回
//   pos       —— const glm::vec3&，队友脚底位置（已平滑的球馆坐标）
//   yawDeg    —— float，队友朝向（度）
//   bodyColor —— const glm::vec3&，队友的身体颜色（大厅广播里带过来的）
//   dt        —— float，本帧时间（秒），用来推进走路摆臂
// ---------------------------------------------------------------------------
// ---------------------------------------------------------------------------
// 联机大厅：同步最多 5 个其他玩家的角色
//   count —— int，在线人数（0 ~ 5）
//   pos/yaw/body —— 每个玩家的脚底位置 / 朝向 / 身体颜色（和网络层 peer 列表一一对应）
// ---------------------------------------------------------------------------
void hallWalkPeersSync(int count, const glm::vec3* pos, const float* yawDeg, const glm::vec3* bodyColor,
	const int* avatarIdx, float dt)
{
	if (count < 0) count = 0;
	if (count > HALL_PEER_MAX) count = HALL_PEER_MAX;
	for (int i = 0; i < HALL_PEER_MAX; i++) {
		HallPeerRig& pr = peerRigs[i];
		if (i >= count) {
			if (pr.built && pr.visible) {
				pr.rig.root->visible = 0;
				pr.visible = false;
			}
			continue;
		}
		const glm::vec3& p = pos[i];
		const glm::vec3& bc = bodyColor[i];
		int av = (avatarIdx != NULL) ? avatarIdx[i] : 0;
		av = ((av % 8) + 8) % 8;
		if (!pr.built) {
			char name[32];
			snprintf(name, sizeof(name), "联机玩家%d", i + 1);
			pr.rig = buildPerson(name, rootNode, p, glm::vec3(0.80f, 0.28f, 0.24f), yawDeg[i]);
			setBodyColor(pr.rig, bc);
			setFaceAvatar(pr.rig, av);				// 联机玩家也贴对方选的表情头像
			pr.bodyShown = bc;
			pr.avatarShown = av;
			pr.built = true;
			pr.visible = true;
			pr.lastPos = p;
		}
		if (pr.bodyShown.r != bc.r || pr.bodyShown.g != bc.g || pr.bodyShown.b != bc.b) {
			setBodyColor(pr.rig, bc);
			pr.bodyShown = bc;
		}
		if (pr.avatarShown != av) {
			setFaceAvatar(pr.rig, av);
			pr.avatarShown = av;
		}
		if (!pr.visible) {
			pr.visible = true;
			pr.lastPos = p;
			pr.rig.root->visible = 1;
		}
		float dxw = p.x - pr.lastPos.x;
		float dzw = p.z - pr.lastPos.z;
		float step2 = dxw * dxw + dzw * dzw;
		float dxLocal = 0.0f, dzLocal = 0.0f;
		if (step2 < 9.0f) {
			float cy = glm::radians(yawDeg[i]);
			float fwdX = -sinf(cy), fwdZ = -cosf(cy);
			float rgtX = cosf(cy), rgtZ = -sinf(cy);
			dxLocal = dxw * rgtX + dzw * rgtZ;
			dzLocal = dxw * fwdX + dzw * fwdZ;
		}
		pr.rig.root->position = p;
		pr.rig.root->rotation.y = yawDeg[i];
		updateWalk(pr.rig, dxLocal, dzLocal, 0.09f, dt);
		float bodyY = poseBody(pr.rig, -1, 0.0f, dt, false);
		pr.rig.root->position.y = p.y + bodyY;
		pr.lastPos = p;
	}
}

// ---------------------------------------------------------------------------
// 自检（截图用）：摆角色位置 + 锁定机位 + 强制高亮
// ---------------------------------------------------------------------------
void hallWalkDebug(float x, float z, float yaw, float pitch, int hover)
{
	hallWalkPos = glm::vec3(x, 0.0f, z);
	lastPos = hallWalkPos;
	camYaw = yaw;
	camPitch = pitch;
	camDist = 3.3f;
	forceHover = hover;
	debugCamLocked = true;
	if (avatarBuilt) {
		avatar.root->position = hallWalkPos;
		avatar.root->rotation.y = camYaw;		// 角色背对相机，面朝镜头前方
	}
}