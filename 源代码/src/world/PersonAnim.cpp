// ===========================================================================
// world/PersonAnim.cpp —— 角色姿势与动画（手臂 / 腿 / 挥拍 / 走位 / 身体律动）
//   对外见 Person.h：poseArm / poseLegs / animateSwing / updateWalk / poseBody 等
//   只改关节节点角度，不重建网格
// ===========================================================================
#include "Angel.h"
#include "Person.h"
#include "../core/SceneGraph.h"
#include "../core/Renderer.h"
#include "TriMesh.h"
#include "../core/Meshes.h"
#include <cstdio>
#include <cmath>

// ---------------------------------------------------------------------------
// 摆一个手臂姿势（肩的抬头角 / 肩的侧摆角 / 肘 / 腕，单位：度）
// 参数：
//   rig        —— PersonRig&，要摆姿势的小人骨架
//   shoulderDeg—— float，上臂绕 X 轴的角度（0 = 垂直向下，正数往前抬，90 = 水平前伸，180 = 举过头）
//   elbowDeg   —— float，前臂相对上臂的角度（正数往前弯）
//   wristDeg   —— float，手腕相对前臂的角度（正数往上勾）
//   shoulderZ  —— float，上臂绕 Z 轴的侧摆角（把手臂甩到身体两侧用；
//                 手臂朝下时正数往小人自己的右边摆，举过头时正数往左边摆，
//                 所以「右下 → 左上」这一条斜向弧线可以用同一个正角度连续转出来）
// ---------------------------------------------------------------------------
void poseArm(PersonRig& rig, float shoulderDeg, float elbowDeg, float wristDeg, float shoulderZ)
{
	if (rig.shoulder != NULL) {
		rig.shoulder->rotation.x = shoulderDeg;
		rig.shoulder->rotation.z = shoulderZ;
	}
	if (rig.elbow != NULL) rig.elbow->rotation.x = elbowDeg;
	if (rig.wrist != NULL) rig.wrist->rotation.x = wristDeg;

	// 球拍单独补偿角度：手臂往前抬多少、往侧面摆多少，球拍就反着转回多少，
	// 这样拍面始终大致竖着朝前（不然手臂一平举，拍面会变成一块横着的板子）
	if (rig.paddle != NULL) {
		rig.paddle->rotation.x = -(shoulderDeg + elbowDeg + wristDeg) - 20.0f;
		rig.paddle->rotation.z = -shoulderZ;
	}
}

// ---------------------------------------------------------------------------
// 挥拍姿势关键帧：每个球种三组角度（准备/引拍 → 击球瞬间 → 随挥）
// 字段顺序：{ 肩抬头角, 肩侧摆角, 肘, 腕 }
//   0 放高球：屈肘把拍收在身前低位，击球时肘仍弯着、手腕往上一抖把球挑起来，随挥顺势抬臂
//   1 扣杀　：高引拍（拍在脑后、肘弯着蓄力）→ 击球时屈肘下压 + 手腕猛甩，随挥收到身前
//   2 普通球：右前方屈肘引拍 → 转肩送肘、肘保持弯曲，靠前臂和手腕把球抽出去，随挥抹到左前
// 说明：1) 三组动作的「击球瞬间」拍面高度差和原来对齐（~0.98 / ~1.28 / ~1.02 米），
//          判定盒是按拍面实时算的，所以框的大小和高度手感不变；
//       2) 肘角全程保持 58°~105° 的弯曲，不再有「直着胳膊硬抡」的木棍感
// ---------------------------------------------------------------------------
const ArmPose SWING_KEYS[3][3] = {
	{ { 55.0f,  10.0f, 105.0f,  10.0f }, { 48.0f,   6.0f, 88.0f,  32.0f }, { 95.0f,  10.0f, 72.0f,   8.0f } },
	{ { 188.0f,  8.0f,  92.0f, -18.0f }, { 130.0f,  6.0f, 66.0f, -38.0f }, { 62.0f,  12.0f, 58.0f, -22.0f } },
	{ { 24.0f,  30.0f,  88.0f,   4.0f }, { 64.0f,  18.0f, 66.0f, -14.0f }, { 110.0f, 32.0f, 58.0f,  -4.0f } }
};

// ---------------------------------------------------------------------------
// 摆走路姿势：两条腿交替迈步，膝盖在抬腿时弯曲
// 参数：
//   rig     —— PersonRig&，小人骨架
//   amount  —— float，0 = 站着不动，1 = 全速走路
//   lateral —— float，-1~+1，这一步有多少是「横着挪」（0 = 纯前后走，±1 = 纯侧移），
//              正数往小人自己的右边挪，负数往左边挪
// 说明：1) 前后走时大腿绕 X 前后摆；侧移时大腿绕 Z 左右张开，
//          两条腿交替朝同一个方向跨出去，看起来就是螃蟹那样的横挪碎步；
//       2) walkPhase 由走过的距离累加而来（见 updateWalk），所以脚步跟着地面速度走，
//          不会出现「脚在原地打滑」的观感
// ---------------------------------------------------------------------------
void poseLegs(PersonRig& rig, float amount, float lateral)
{
	float s = sinf(rig.walkPhase);

	// 前后分量：侧移越多，前后摆幅越小
	float latAbs = fabsf(lateral);
	float fw = 1.0f - latAbs;
	if (fw < 0.0f) fw = 0.0f;
	float swing = 32.0f * amount * fw;		// 步幅加大一点，走起来更有劲

	// 侧向分量：前半个周期右腿朝移动方向跨出去，后半个周期左腿跟上
	float dir = (lateral >= 0.0f) ? 1.0f : -1.0f;
	float side = 28.0f * amount * latAbs;
	float stepR = side * fmaxf(0.0f, s);
	float stepL = side * fmaxf(0.0f, -s);

	if (rig.thighL != NULL) {
		rig.thighL->rotation.x = swing * s;
		rig.thighL->rotation.z = dir * stepL;
	}
	if (rig.thighR != NULL) {
		rig.thighR->rotation.x = -swing * s;
		rig.thighR->rotation.z = dir * stepR;
	}

	// 摆动腿抬膝：一条腿往前摆的时候膝盖弯起来（抬得比原来高，跨步更利落）
	if (rig.shinL != NULL) rig.shinL->rotation.x = -amount * (14.0f + 38.0f * fmaxf(0.0f, -s));
	if (rig.shinR != NULL) rig.shinR->rotation.x = -amount * (14.0f + 38.0f * fmaxf(0.0f, s));

	// 脚踝反向补偿，让脚掌尽量贴着地面（前后 + 侧向都要补）
	if (rig.footL != NULL) {
		rig.footL->rotation.x = -amount * 12.0f * fmaxf(0.0f, s);
		rig.footL->rotation.z = -dir * stepL * 0.7f;
	}
	if (rig.footR != NULL) {
		rig.footR->rotation.x = -amount * 12.0f * fmaxf(0.0f, -s);
		rig.footR->rotation.z = -dir * stepR * 0.7f;
	}
}
// ---------------------------------------------------------------------------
// 挥拍动作：在三个关键帧（引拍 → 击球瞬间 → 随挥）之间插值
// 参数：
//   rig   —— PersonRig&，要动的小人骨架
//   timer —— float&，挥拍剩余时间（就是 playerSwing / aiSwing），本函数会往里减 dt
//   type  —— int，球种：0 放高球、1 扣杀、2 普通击球（决定用哪一组关键帧）
//   dt    —— float，这一帧的时间间隔（秒）
// 说明：0.45 秒里前 42% 引拍到击球点、中间 20% 甩到随挥最大幅度、后面 38% 收回准备姿势
// ---------------------------------------------------------------------------
void animateSwing(PersonRig& rig, float& timer, int type, float dt)
{
	if (type < 0 || type > 2) type = 2;

	if (timer > 0.0f) {
		timer -= dt;

		float t = 1.0f - timer / SWING_TIME;
		if (t < 0.0f) t = 0.0f;
		if (t > 1.0f) t = 1.0f;

		ArmPose p = swingKeyframePose(type, t);
		poseArm(rig, p.shoulder, p.elbow, p.wrist, p.shoulderZ);
	}
	else {
		poseArm(rig, SHOULDER_BASE, ELBOW_BASE, WRIST_BASE);
	}
}

// ---------------------------------------------------------------------------
// 由挥拍类型 + 进度算出关键帧角度（不含 IK 修正）
// 参数：
//   type —— int，0 放高球 / 1 扣杀 / 2 普通击球
//   t    —— float，0~1 的挥拍进度
// 返回值：ArmPose，四个关节角（度）
// ---------------------------------------------------------------------------
ArmPose swingKeyframePose(int type, float t)
{
	if (type < 0 || type > 2) type = 2;
	if (t < 0.0f) t = 0.0f;
	if (t > 1.0f) t = 1.0f;

	const ArmPose& a = SWING_KEYS[type][0];
	const ArmPose& b = SWING_KEYS[type][1];
	const ArmPose& c = SWING_KEYS[type][2];

	ArmPose p;
	const ArmPose* from = &a;
	const ArmPose* to = &b;
	float u;

	if (t < SWING_IMPACT_T) {			// 引拍 → 击球点：越来越快，击球那一下有个「甩」的加速感
		u = t / SWING_IMPACT_T;
		u = u * u * (2.0f - u);			// 平滑加速（起步缓、到击球点速度最快）
		from = &a; to = &b;
	}
	else if (t < SWING_FOLLOW_T) {		// 击球后甩到最大幅度：先猛后缓（爆发式随挥）
		u = (t - SWING_IMPACT_T) / (SWING_FOLLOW_T - SWING_IMPACT_T);
		float k = 1.0f - u;
		u = 1.0f - k * k;				// 二次方缓出
		from = &b; to = &c;
	}
	else {								// 随挥 → 回到准备姿势：平滑收住
		u = (t - SWING_FOLLOW_T) / (1.0f - SWING_FOLLOW_T);
		u = u * u * (3.0f - 2.0f * u);
		from = &c; to = &a;
	}

	p.shoulder = from->shoulder + (to->shoulder - from->shoulder) * u;
	p.shoulderZ = from->shoulderZ + (to->shoulderZ - from->shoulderZ) * u;
	p.elbow = from->elbow + (to->elbow - from->elbow) * u;
	p.wrist = from->wrist + (to->wrist - from->wrist) * u;
	return p;
}

// ---------------------------------------------------------------------------
// 走路动画：根据「这一帧实际走了多远」推进步态相位，再摆腿
// 参数：
//   rig        —— PersonRig&，小人骨架
//   dx         —— float，这一帧沿小人「自己的左右方向」走了多少米（正 = 往右）
//   dz         —— float，这一帧沿小人「自己的前后方向」走了多少米
//   maxPerFrame—— float，这一帧最多能走的距离（速度 × dt），用来换算「走得多满」
//   dt         —— float，帧间隔（秒）
// 说明：相位按走过的距离累加（不是按时间），所以走快走慢脚步都跟得上，
//       停下来时相位不再增加，脚就停在原地，不会出现原地踏步或滑步；
//       dx / dz 决定这一步是「往前走」还是「横着挪」，横着挪就换成螃蟹碎步
// ---------------------------------------------------------------------------
void updateWalk(PersonRig& rig, float dx, float dz, float maxPerFrame, float dt)
{
	float moved = sqrtf(dx * dx + dz * dz);

	float amount = 0.0f;
	if (maxPerFrame > 1e-5f) {
		amount = moved / maxPerFrame;
	}
	if (amount > 1.0f) amount = 1.0f;

	// 这一步里「横向 / 前后」各占多少：横向 0 = 纯前后、±1 = 纯侧移；前后 + 往前、- 倒退
	float lateral = 0.0f;
	float forward = 0.0f;
	float sum = fabsf(dx) + fabsf(dz);
	if (sum > 1e-6f) {
		lateral = dx / sum;
		forward = dz / sum;
	}

	// 平滑一下，避免按键刚按下时腿突然一抖
	float k = dt * 10.0f;
	if (k > 1.0f) k = 1.0f;
	rig.walkAmount += (amount - rig.walkAmount) * k;
	rig.walkLateral += (lateral - rig.walkLateral) * k;
	rig.walkFwd += (forward - rig.walkFwd) * k;

	// 每走 0.85 米转一整圈（左右各迈一步）
	rig.walkPhase += moved / 0.85f * 6.2831853f;

	poseLegs(rig, rig.walkAmount, rig.walkLateral);
}

// ---------------------------------------------------------------------------
// 身体律动（走位倾斜 / 起伏 + 挥拍发力 + 左臂配平 + 站姿呼吸）
// 参数与返回值见 Person.h 的 poseBody 声明
// 说明：状态全部做指数平滑，从走到停、从挥拍到收拍都是连续过渡，不跳帧
// ---------------------------------------------------------------------------
static float uposeApproach(float cur, float target, float k)
{
	return cur + (target - cur) * k;
}

float poseBody(PersonRig& rig, int swingType, float swingT, float dt, bool playMode)
{
	if (dt < 0.0f) dt = 0.0f;
	if (dt > 0.05f) dt = 0.05f;
	rig.idlePhase += dt;

	float wa = rig.walkAmount;
	if (wa < 0.0f) wa = 0.0f;
	float lat = rig.walkLateral;
	float fwd = rig.walkFwd;
	float fw = 1.0f - fabsf(lat);
	if (fw < 0.0f) fw = 0.0f;

	float tFwd = 0.0f;			// 前倾（度，正 = 往前压）
	float tSide = 0.0f;			// 侧倾（度，正 = 往自己右边压）
	float tDrop = 0.0f;			// 重心下沉（米，正 = 往下）
	float tShX = 16.0f, tShZ = -6.0f, tElX = 78.0f;	// 左臂（不持拍那只手）
	// 右手（持拍手）只在「日常走路」模式里由这里摆；对局里的持拍臂交给准备姿势 / 挥拍关键帧 / IK
	float rSh = 8.0f, rEl = 20.0f, rZ = 0.0f;
	bool poseRightNow = false;

	if (!playMode) {
		// ======== 日常走路：人怎么走就怎么摆——身体基本直立，两条手臂一前一后自然甩 ========
		// 左手与左腿反相（左腿迈前时左手甩后），右手与右腿反相（右腿在后时右手甩前）
		// 也就是两条手臂互相反相、各自与同侧腿反相；肘随前摆弯一点，脚步沉一点，整体松弛自然
		tShX = 2.0f; tShZ = -4.0f; tElX = 14.0f;		// 站定：两臂自然下垂微屈
		rSh = 8.0f; rEl = 20.0f; rZ = 0.0f;
		poseRightNow = true;

		if (wa > 0.003f) {
			float fw2 = 1.0f - fabsf(lat) * 0.85f;		// 横移时前后摆臂幅度小一点
			if (fw2 < 0.0f) fw2 = 0.0f;
			float s = sinf(rig.walkPhase);
			// 左臂与左腿反相：左腿在前（s>0）→ 左臂往后
			tShX += 34.0f * wa * fw2 * (-s);
			tShZ += -4.0f * wa * lat;
			tElX += 26.0f * wa * fw2 * fmaxf(0.0f, -s) + 8.0f * wa;
			// 右臂与右腿反相：与左腿同相（s>0 时右臂往前甩）
			rSh += 30.0f * wa * fw2 * s;
			rEl += 18.0f * wa * fw2 * fmaxf(0.0f, s) + 6.0f * wa;
			rZ = 4.0f * wa * lat;
			// 身体直立，只有一点点前倾 / 侧倾；每步稍稍一沉
			tFwd += 3.5f * wa * fwd;
			tSide += 6.0f * wa * lat;
			tDrop += 0.028f * wa * (0.5f - 0.5f * cosf(2.0f * rig.walkPhase));
		}
		else {
			// 站定：轻微呼吸起伏
			float br = sinf(rig.idlePhase * 2.4f);
			tDrop += 0.005f * (0.5f + 0.5f * br);
			tShX += 1.5f * br;
			tElX += 2.0f * br;
			rSh += 1.0f * br;
			rEl += 1.5f * br;
		}
		swingType = -1;			// 日常走路不做挥拍发力这套
	}
	else {
		// ======== 对局中：乒乓球准备姿势（屈膝压重心、两臂都弯在身前），走位带运动感 ========
		if (wa > 0.003f) {
			// 往前跑身体往前压，倒退时略微后仰（幅度收着点，别像鞠躬）
			tFwd += 8.0f * wa * fwd;
			// 横移时往移动方向压重心
			tSide += 10.0f * wa * lat;
			// 每迈一步沉一下（半个周期一步 → 用 2*phase 算）
			tDrop += 0.024f * wa * (0.5f - 0.5f * cosf(2.0f * rig.walkPhase));
			// 左臂与左腿反相小幅摆动（只是肘弯着前后带一点，不甩开），横移时略微张开配平
			float s = sinf(rig.walkPhase);
			tShX += 14.0f * wa * fw * (-s);
			tShZ += -4.0f * wa * lat;
			tElX += 8.0f * wa + 10.0f * wa * fabsf(s);
		}
		else {
			// 站定：轻微呼吸起伏
			float br = sinf(rig.idlePhase * 2.4f);
			tDrop += 0.006f * (0.5f + 0.5f * br);
			tFwd += 1.2f * (0.5f + 0.5f * br);
			tShX += 1.5f * br;
			tElX += 2.5f * br;
		}
	}

	// ---- 目标姿态：挥拍发力 ----
	if (swingType >= 0) {
		float t = swingT;
		if (t < 0.0f) t = 0.0f;
		if (t > 1.0f) t = 1.0f;

		// drive：0 = 准备，击球瞬间（SWING_IMPACT_T）= 1，随挥后平滑收回
		float drive;
		if (t < SWING_IMPACT_T) {
			float u = t / SWING_IMPACT_T;
			drive = u * u;						// 越接近击球越用力
		}
		else {
			float u = (t - SWING_IMPACT_T) / (1.0f - SWING_IMPACT_T);
			float k = 1.0f - u;
			drive = k * k * (3.0f - 2.0f * k);
		}
		if (swingType == 0) {					// 放高球：沉下去往上一挑；左手压住不乱动
			tDrop += 0.085f * drive;
			tFwd += 7.0f * drive;
			tShX += -6.0f * drive;
			tShZ += 4.0f * drive;
			tElX += 6.0f * drive;
		}
		else if (swingType == 2) {				// 扣杀：引拍挺身，击球往前压并把重心砸下去；
			// 左手只抬到胸前偏左、肘仍然弯着（像排球/网球扣杀时另一只手找球保持平衡），不举过头
			float rise = (t < SWING_IMPACT_T)
				? sinf(t / SWING_IMPACT_T * 3.14159265f) : 0.0f;
			tDrop += -0.05f * rise + 0.06f * drive;
			tFwd += 18.0f * drive;
			tShX += 26.0f * drive;
			tShZ += -6.0f * drive;
			tElX += -22.0f * drive;
		}
		else {									// 正常击球：往前送肩；左手收在身前顺势一带
			tDrop += 0.035f * drive;
			tFwd += 10.0f * drive;
			tShX += 4.0f * drive;
			tShZ += 6.0f * drive;
			tElX += 8.0f * drive;
		}
		// 挥拍时横移的侧倾让位给发力前倾
		tSide *= 1.0f - 0.5f * drive;
	}

	// ---- 指数平滑（帧率无关）----
	float k = 1.0f - expf(-dt * 16.0f);
	float kd = 1.0f - expf(-dt * 22.0f);
	rig.bodyLeanFwd = uposeApproach(rig.bodyLeanFwd, tFwd, k);
	rig.bodyLeanSide = uposeApproach(rig.bodyLeanSide, tSide, k);
	rig.bodyDrop = uposeApproach(rig.bodyDrop, tDrop, kd);
	rig.lShX = uposeApproach(rig.lShX, tShX, k);
	rig.lShZ = uposeApproach(rig.lShZ, tShZ, k);
	rig.lElX = uposeApproach(rig.lElX, tElX, k);

	// ---- 写回骨架：根节点绕脚底小角度倾斜（rotation.x 正 = 后仰，所以前倾取负）----
	if (rig.root != NULL) {
		rig.root->rotation.x = -rig.bodyLeanFwd * 0.01745329f;
		// 场景图里 rotation.z 是绕世界 Z 轴（在朝向 yaw 之后才转）：
		// 朝 -Z（yaw 0）时往右压 = 负角；朝 +Z（yaw 180，对面 AI）时方向反着来，
		// 所以乘 cos(yaw) 把符号对回去；朝 ±X 的极少数情况（球馆里侧对镜头）侧倾自动收敛为 0
		float yawCos = cosf(rig.root->rotation.y * 0.01745329f);
		rig.root->rotation.z = -rig.bodyLeanSide * 0.01745329f * yawCos;
	}
	if (rig.lShoulder != NULL) {
		rig.lShoulder->rotation.x = rig.lShX;
		rig.lShoulder->rotation.z = rig.lShZ;
	}
	if (rig.lElbow != NULL) rig.lElbow->rotation.x = rig.lElX;
	// 日常走路模式：持拍那只手也按走路节奏前后自然摆（对局里不碰，交给 poseArm / IK）
	if (poseRightNow && rig.shoulder != NULL) {
		poseArm(rig, rSh, rEl, WRIST_BASE, rZ);
	}

	return -rig.bodyDrop;		// 负值 = 往下沉
}
// ---------------------------------------------------------------------------
// 球拍中心的世界坐标：直接取「球拍」节点的世界矩阵平移部分
// 参数：rig —— PersonRig&，小人骨架
// 返回值：glm::vec3，拍面中心的世界坐标
// 说明：和渲染用的是同一套矩阵，所以「看到拍子在哪，判定就在哪」，
//       不会再出现「拍子还没碰到球，球就飞出去」的错觉
// ---------------------------------------------------------------------------
