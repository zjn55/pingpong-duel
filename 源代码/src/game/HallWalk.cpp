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
#include "../core/Renderer.h"
#include "../ui/Menu.h"
#include <cmath>
#include <cstdio>

// ---- 状态 ----
glm::vec3 hallWalkPos(0.0f, 0.0f, 9.6f);	// 角色脚底（世界坐标，球馆在原点）
static float camYaw = 0.0f;					// 相机水平角（度；0 = 相机在角色 +Z 身后）。角色永远背对相机、面朝 camYaw 正前方，不跟着 WASD 转
static float camPitch = 15.0f;				// 相机俯仰角（度）
static float camDist = 3.7f;
static glm::vec3 lastPos(0.0f);				// 上一帧位置（算步态用）

static PersonRig avatar;
static bool avatarBuilt = false;

static double mouseX = 0.0, mouseY = 0.0;	// 鼠标（帧缓冲坐标）
static bool mouseValid = false;
static int hoverNow = -1;
static float hoverCheckTimer = 0.0f;

static int forceHover = -1;					// 自检：强制高亮某张球台（>=0 时覆盖鼠标拾取）
static bool debugCamLocked = false;			// 自检：锁住相机（不让每帧钳制改掉）

static const float WALK_SPEED = 3.4f;		// 角色走动速度（米/秒）
static const float WALK_RADIUS = 0.32f;		// 角色碰撞半径（米）

// ---------------------------------------------------------------------------
// 可行走区域（球馆自身坐标 x,z）—— 馆内、门洞通道、馆外广场三块连通
//   A 馆内：    |x| <= HX-0.55，z ∈ [-HZ+0.55, HZ-0.55]
//   B 门洞通道：大门正中 |x| <= 1.02，z 从馆内门槛一直通到门外 Z1+0.35
//   C 馆外广场：|x| <= 32，z ∈ [-20, 44]，但整栋建筑外轮廓（外墙皮外留 0.25 米）里进不去
// 参数：x / z —— float，角色脚底位置（球馆自身坐标）
// 返回：bool，true = 这个位置能站人
// ---------------------------------------------------------------------------
static bool inWalkRegion(float x, float z)
{
	if (fabsf(x) <= HALL_HX - 0.55f && z >= -HALL_HZ + 0.55f && z <= HALL_HZ - 0.55f) return true;
	if (fabsf(x) <= 1.02f && z >= HALL_HZ - 0.55f && z <= HALL_HZ + 0.70f) return true;
	if (fabsf(x) <= 32.0f && z >= -20.0f && z <= 44.0f) {
		if (fabsf(x) <= HALL_HX + 0.60f && z <= HALL_HZ + 0.60f) return false;	// 建筑外轮廓（含 0.25 余量）
		return true;
	}
	return false;
}

// 馆外广场上的小障碍（圆近似）：雨棚立柱、广场灯杆、花坛
struct WalkObstacle { float x, z, r; };
static const WalkObstacle OUT_OBSTACLES[] = {
	{ -4.2f, 14.55f, 0.56f }, { 4.2f, 14.55f, 0.56f },		// 雨棚两根立柱
	{ -21.0f, 24.0f, 0.44f }, { 21.0f, 24.0f, 0.44f },		// 广场灯杆
	{ -30.0f, 42.0f, 0.44f }, { 30.0f, 42.0f, 0.44f },
	{ -6.5f, 18.2f, 0.85f }, { -5.1f, 18.2f, 0.85f },		// 左花坛（两个圆拼出长方体）
	{ 5.1f, 18.2f, 0.85f }, { 6.5f, 18.2f, 0.85f },			// 右花坛
};

// 判断 (x,z) 是否撞上馆外小障碍
//   x / z —— float，球馆自身坐标
// 返回：bool，true = 撞到了
static bool hitOutObstacle(float x, float z)
{
	for (size_t i = 0; i < sizeof(OUT_OBSTACLES) / sizeof(OUT_OBSTACLES[0]); i++) {
		float dx = x - OUT_OBSTACLES[i].x;
		float dz = z - OUT_OBSTACLES[i].z;
		if (dx * dx + dz * dz < OUT_OBSTACLES[i].r * OUT_OBSTACLES[i].r) return true;
	}
	return false;
}

// ---------------------------------------------------------------------------
// 馆内障碍：把角色推离方柱和球台（圆角矩形近似）
//   p —— glm::vec3&，角色脚底位置（原地修改）；馆外时这些障碍离得远，不会生效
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
	if (!inWalkRegion(np.x, np.z) || hitOutObstacle(np.x, np.z)) {
		glm::vec3 pa(np.x, 0.0f, old.z);
		glm::vec3 pb(old.x, 0.0f, np.z);
		if (inWalkRegion(pa.x, pa.z) && !hitOutObstacle(pa.x, pa.z)) np = pa;
		else if (inWalkRegion(pb.x, pb.z) && !hitOutObstacle(pb.x, pb.z)) np = pb;
		else np = old;
	}
	resolveInnerObstacles(np);
	p = np;
}

// ---------------------------------------------------------------------------
// 相机能不能待在这个点
//   p —— const glm::vec3&，世界坐标（球馆在原点时就是球馆自身坐标）
// 返回：bool，true = 允许
// 说明：机位只允许在三种空间里——馆内（离墙 0.35 米）、门洞通道（宽 1.28 米、高 2.48 米）、
//       馆外（建筑外壳之外，整个广场上空）。站在馆外时相机可以 360° 绕着人转，
//       想穿过墙体 / 屋顶时就会被沿途挡住，自然贴到人身后。
// ---------------------------------------------------------------------------
static bool cameraAllowed(const glm::vec3& p)
{
	const float HX = HALL_HX, HZ = HALL_HZ, H = HALL_H;
	if (p.y < 0.28f) return false;
	// 馆内
	if (fabsf(p.x) < HX - 0.35f && p.z > -HZ + 0.35f && p.z < HZ - 0.35f && p.y < H - 0.25f) return true;
	// 入口门洞通道（门洞半宽 1.42，机位再收一点；门洞高 2.70，机位压到 2.48 以下才让穿）
	if (fabsf(p.x) < 1.28f && p.z >= HZ - 0.35f && p.z <= HZ + 0.44f && p.y < 2.48f) return true;
	// 馆外：建筑外壳（外墙皮外 0.42 米、含屋顶）之外都行，别飞出广场太远
	bool inBuilding = fabsf(p.x) < HX + 0.42f && fabsf(p.z) < HZ + 0.42f && p.y < H + 1.05f;
	if (!inBuilding && fabsf(p.x) < 40.0f && p.z > -30.0f && p.z < 55.0f && p.y < 30.0f) return true;
	return false;
}

// ---------------------------------------------------------------------------
// 第三人称相机：目标 = 角色胸口上方 1.50 米；
// 相机在目标身后 camDist 米，按 camYaw/camPitch 球坐标摆放；
// 从目标朝期望机位「逐步试探」，只走到最后一个合法位置 —— 这样在馆内不穿墙，
// 走到门口能跟着穿门洞，退到馆外后整片广场和无遮挡的 360° 环绕都放得开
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

void hallWalkSetMouse(double mx, double my)
{
	mouseX = mx;
	mouseY = my;
	mouseValid = true;
}

// ---------------------------------------------------------------------------
// 进入球馆
// ---------------------------------------------------------------------------
void hallWalkEnter()
{
	if (!avatarBuilt) {
		// 馆内操控的角色：同样是可以动骨架的小人（蓝衣，和玩家同色）
		avatar = buildPerson("馆内角色", rootNode, glm::vec3(0.0f), glm::vec3(0.20f, 0.42f, 0.78f), 0.0f);
		avatarBuilt = true;
	}

	hallWalkPos = glm::vec3(0.0f, 0.0f, 9.4f);		// 站在入口大门前，面朝馆内
	lastPos = hallWalkPos;
	camYaw = 0.0f;
	camPitch = 15.0f;
	camDist = 3.7f;
	hoverNow = -1;
	forceHover = -1;
	debugCamLocked = false;

	avatar.root->visible = 1;
	avatar.root->position = hallWalkPos;
	avatar.root->rotation.y = camYaw;	// 角色背对相机、面朝镜头前方（0 = 看向 -Z 馆内）

	// 切到馆内走动状态（菜单收起）
	gameState = GS_HALL;
	menuPage = MP_NONE;

	sceneSetArenaVisible(0);			// 藏起比赛场地，让 8 张静态球台都露出来
	hallReset();						// 球馆回原点、8 张静态球台全显示
	hallSetHover(-1);
}

void hallWalkLeave()
{
	if (avatarBuilt) avatar.root->visible = 0;
	hoverNow = -1;
	forceHover = -1;
	debugCamLocked = false;
	hallSetHover(-1);
	sceneSetArenaVisible(0);
	hallReset();
}

void hallWalkBeginMatch(int table)
{
	if (avatarBuilt) avatar.root->visible = 0;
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
		bool locked = menuPageOpen() || debugCamLocked;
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
				if (h != hoverNow) {
					hoverNow = h;
					hallSetHover(h);
				}
			}
		}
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