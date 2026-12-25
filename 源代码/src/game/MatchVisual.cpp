// ===========================================================================
// game/MatchVisual.cpp —— 比赛·表现层（把规则状态演出来，不参与胜负判定）
//
//   · syncPerson          把状态写回角色骨架节点并推进动作动画
//   · applyContactIK      挥拍中手臂 IK 到位 + 够不着时身体小幅追球
//   · tickShotFeedback    击球反馈文字 / 甜区光环倒计时
//   · seatPosOf / seatYawOf / smooth01 / updateSeatCinematic  局间走去长椅坐下再回来
//   · benchUpdate         场下观战（坐长椅）的 3、4 号位
//   · matchVisualTick     联机客机：只推进挥拍 / 动画，不算玩法
//   · updatePlayCamera    比赛视角（挂在玩家身后）
// ===========================================================================
#include "MatchInternal.h"
#include "Match.h"
#include "../game/Ball.h"
#include "Appearance.h"
#include "../core/Globals.h"
#include "../core/SceneGraph.h"
#include "../world/Person.h"
#include "../world/Scoreboard.h"
#include "../audio/Audio.h"
#include <cmath>
#include <cstdlib>

// 击球反馈文字 / 甜区光环的剩余时间（主机与客机各自本地递减）
void tickShotFeedback(float dt)
{
	if (playerState.shotFeedbackT > 0.0f) {
		playerState.shotFeedbackT -= dt;
		if (playerState.shotFeedbackT < 0.0f) playerState.shotFeedbackT = 0.0f;
	}
	if (aiState.shotFeedbackT > 0.0f) {
		aiState.shotFeedbackT -= dt;
		if (aiState.shotFeedbackT < 0.0f) aiState.shotFeedbackT = 0.0f;
	}
}
void applyContactIK(int side, float dt)
{
	PlayerState& ps = stateOf(side);
	if (ps.swing <= 0.0f) return;
	if (!ps.hitPending) return;							// 发球/已出球都不做
	if (!ball.active || ball.lastHitter == side) return;

	float elapsed = SWING_TIME - ps.swing;
	float t = elapsed / SWING_TIME;
	if (t < CONTACT_MIN || t > 0.82f) return;			// 判定窗之外不介入

	// 球得在这只拍子的判定框里（玩家 = 画面上那个框，AI 稍微宽松）
	// ★ 这里用放大 1.7 倍的「预备框」：球还在框外一点点的时候手臂就先抬起来，
	//   等球真正进框时拍面已经到位了。放电玩的话这一步就是「提前挥拍」。
	//   命中判定仍然只认画面上那个原尺寸的框，所以看到多大还是打多大。
	float grow = (side == 0) ? 1.70f : 1.80f;
	if (!ballInReach(side, ball.pos, ps.pendingAction, grow)) return;

	PersonRig& rig = rigOf(side);
	const float armSide = (side == 0) ? 1.0f : -1.0f;	// 右手 / 左手
	const float yAnchor = (ps.pendingAction == 0)
		? fminf(0.72f, fmaxf(LOW_BALL_MIN_Y + 0.12f, ball.pos.y))
		: ((ps.pendingAction == 2) ? 1.28f : 0.98f);
	const float fwdAnchor = (side == 0) ? -0.38f : 0.38f;

	// ---- 第 1 步：在剩下的挥拍时间里，找「球最靠近手掌好打的位置」的那一刻 ----
	// 把未来一段时间里的球位逐点预推（含重力与台面反弹），取离锚点最近的一刻，
	// 这一拍就把手摆到那里去等球——所以是「预判 + 等球」，不是追着球屁股跑。
	float horizon = SWING_WINDOW_END * SWING_TIME - elapsed;	// 判定窗还剩多久
	if (horizon < 0.0f) horizon = 0.0f;

	float bestTau = 0.0f;
	float bestD = 1e9f;
	glm::vec3 anchor(ps.pos.x + armSide * 0.22f, yAnchor, ps.pos.z + fwdAnchor);
	for (float tau = 0.0f; tau <= horizon + 1e-4f; tau += 0.015f) {
		glm::vec3 p = predictBallPos(tau);
		float d = glm::length(p - anchor);
		if (d < bestD) { bestD = d; bestTau = tau; }
	}

	// ---- 第 2 步：手臂够不着（球最近点都离锚点 0.26 米开外）才小步挪脚 ----
	// 这一步放在摆手臂之前：先把站位凑近，手臂才够得着，否则永远是空气球。
	// 约束：每帧最多 1.8 m/s（原 2.2，配合玩家走位放慢）、整拍累计不超过 0.50 米，球桌 / 边界照旧拦。
	// ★教程第 4 步球是钉死不动的（tutorialLockMove），这时候绝对不许挪脚：
	//   球不动、人一挪就永远差那么一点，玩家会看到「人自己一直走、怎么按都打不到」。
	// （原教程「站定接球」的锁走 tutorialLockMove()，该接口已恒返回 false，故这里直接放开）
	// 玩家自己正按方向键走位时不抢方向盘：只让手臂 IK 去够球，不再自动挪脚；
	// 起手那一下轻顿期间也一样把脚钉住（只手臂挥拍）
	if (bestD > 0.22f && t >= 0.12f && t <= 0.62f && ps.chaseUsed < 0.50f
		&& !humanWantsMove(side) && !inHitPause(side)) {
		glm::vec3 away = predictBallPos(bestTau) - anchor;
		float horiz = sqrtf(away.x * away.x + away.z * away.z);
		if (horiz > 0.02f) {
			float room = 0.50f - ps.chaseUsed;
			float step = 1.71f * dt;	// 自动挪脚速度，随人物移速同步再降 5%（原 1.8）
			if (step > room) step = room;
			if (step > horiz) step = horiz;
			glm::vec3 np = ps.pos;
			np.x += away.x / horiz * step;
			np.z += away.z / horiz * step;
			np = resolveTableCollision(np);
			if (np.x > X_LIMIT) np.x = X_LIMIT;
			if (np.x < -X_LIMIT) np.x = -X_LIMIT;
			if (side == 0) {
				if (np.z < PLAYER_Z_MIN) np.z = PLAYER_Z_MIN;
				if (np.z > PLAYER_Z_MAX) np.z = PLAYER_Z_MAX;
			}
			else if (netMode) {
				// 联机 1 号位也是人：追球挪步的范围和 0 号位镜像对称
				if (np.z > -PLAYER_Z_MIN) np.z = -PLAYER_Z_MIN;
				if (np.z < -PLAYER_Z_MAX) np.z = -PLAYER_Z_MAX;
			}
			ps.chaseUsed += sqrtf((np.x - ps.pos.x) * (np.x - ps.pos.x)
				+ (np.z - ps.pos.z) * (np.z - ps.pos.z));
			ps.pos.x = np.x;
			ps.pos.z = np.z;

			// 站位变了，锚点跟着变，重算一次「球最靠近哪一刻」
			anchor = glm::vec3(ps.pos.x + armSide * 0.22f, yAnchor, ps.pos.z + fwdAnchor);
			bestTau = 0.0f;
			bestD = 1e9f;
			for (float tau = 0.0f; tau <= horizon + 1e-4f; tau += 0.015f) {
				glm::vec3 p = predictBallPos(tau);
				float d = glm::length(p - anchor);
				if (d < bestD) { bestD = d; bestTau = tau; }
			}
		}
	}

	glm::vec3 aim = predictBallPos(bestTau);
	ps.contactPoint = aim;
	ps.contactValid = true;
	ps.contactT = elapsed + bestTau;			// 这一拍预计第几秒真正碰到球

	// ---- 第 3 步：手臂摆到那儿 ----
	float w = 0.0f;
	if (t < 0.18f)       w = (t - CONTACT_MIN) / (0.18f - CONTACT_MIN);
	else if (t <= 0.72f) w = 1.0f;
	else                 w = 1.0f - (t - 0.72f) / (0.82f - 0.72f);
	if (w <= 0.001f) return;

	ArmPose seed = swingKeyframePose(ps.swingType, t);
	ArmPose sol = seed;

	glm::vec3 target = aim;
	target.z += (side == 0) ? 0.01f : -0.01f;			// 拍面压在球上，不插进去
	target.x -= armSide * 0.02f;

	solvePaddleIK(rig, target, sol, 26);

	ArmPose mix = seed;
	mix.shoulder = seed.shoulder + (sol.shoulder - seed.shoulder) * w;
	mix.shoulderY = seed.shoulderY + (sol.shoulderY - seed.shoulderY) * w;
	mix.shoulderZ = seed.shoulderZ + (sol.shoulderZ - seed.shoulderZ) * w;
	mix.elbow = seed.elbow + (sol.elbow - seed.elbow) * w;
	mix.wrist = seed.wrist + (sol.wrist - seed.wrist) * w;
	// 拍面世界朝向 / 转腰保持该拍的关键帧设定，IK 只修正手臂把拍面带到球附近
	poseStrokeArm(rig, mix);
}
// ---------------------------------------------------------------------------
// 每帧把状态写回场景节点，并推进动作动画
// 参数：side —— int；dt —— float
// ---------------------------------------------------------------------------
void syncPerson(int side, float dt)
{
	PlayerState& ps = stateOf(side);
	PersonRig& rig = rigOf(side);

	// 走位：按这一帧的实际位移推进步态（螃蟹步在 poseLegs 里按 lateral 处理）
	glm::vec3 delta(0.0f);
	if (rig.root != NULL) {
		delta = ps.pos - rig.root->position;
		rig.root->position = ps.pos;
	}
	float maxPerFrame = (side == 0) ? PLAYER_SPEED * dt : aiSpeed() * dt;

	if (ps.sit > 0.01f) {
		// 局间休息：坐姿直接盖掉步态和手臂（不然腿还在迈步，人是「站着劈叉」）；
		// 身体律动也一起归位，别让倾斜的姿势带到椅子上（poseSit 会把 body 转轴清零）
		poseSit(rig, ps.sit);
		rig.walkAmount = 0.0f; rig.walkFwd = 0.0f; rig.walkLateral = 0.0f;
		rig.bodyLeanFwd = 0.0f; rig.bodyLeanSide = 0.0f; rig.bodyDrop = 0.0f;
		rig.bodyYawDeg = 0.0f;
		if (rig.head != NULL) rig.head->rotation = glm::vec3(0.0f);
		if (rig.root != NULL) { rig.root->rotation.x = 0.0f; rig.root->rotation.z = 0.0f; }
	}
	else {
		// 步态要「相对小人自己」的位移：1 号位面朝 +Z，世界 x / z 都要取反
		float lx = (side == 0) ? delta.x : -delta.x;		// 正 = 往自己的右边
		float lz = (side == 0) ? -delta.z : delta.z;		// 正 = 往自己的前边
		updateWalk(rig, lx, lz, maxPerFrame > 0.001f ? maxPerFrame : 0.001f, dt);

		// 身体律动：走位倾斜 / 每步一沉 + 挥拍发力（前压 / 下沉）+ 左臂反向摆动 / 配平
		int swingType = -1;
		float swingT = 0.0f;
		if (ps.swing > 0.0f) {
			swingType = ps.swingType;
			swingT = 1.0f - ps.swing / SWING_TIME;
		}
		float bodyY = poseBody(rig, swingType, swingT, dt);
		if (rig.root != NULL) rig.root->position.y = ps.pos.y + bodyY;
	}

	// 脚步音：只看玩家，走起来了就每隔 0.3 秒轻轻响一下（音量压得很低）
	if (side == 0) {
		static float stepTimer = 0.0f;
		float moved = sqrtf(delta.x * delta.x + delta.z * delta.z);
		bool walking = (moved > 0.004f) && (ps.swing <= 0.0f);
		if (walking) {
			stepTimer += dt;
			if (stepTimer >= 0.30f) {
				stepTimer = 0.0f;
				audioPlay("step", 0.22f);
			}
		}
		else {
			stepTimer = 0.0f;
		}
	}

	// 持拍臂的待机 / 呼吸 / 挥拍统一由 animateSwing 推进（matchVisualTick 每帧都调），
	// 这里不再用旧的三段姿势常量覆盖它，否则会把四关键姿态的待机微动压掉
}
// ---------------------------------------------------------------------------
// 局间休息：一局打完的那 10 秒，两个人走到场边的长椅上坐下，快结束时再走回来
//
// 为什么用「停顿已经过去多少秒」算进度，而不是自己攒计时器：
//   停顿本身就在 match.pointPause 里倒数，用它反推 el 永远和真实停顿同步，
//   帧率怎么抖都不会出现「人还没站起来比赛就开始了」。
//
// 时间轴（el = ROUND_END_PAUSE - pointPause）：
//   0.0 ~ 1.6  走过去（朝向从原朝向转到面朝球桌）
//   1.6 ~ 2.1  坐下（sit 0→1，同时把根节点压到椅面高度）
//   2.1 ~ 8.5  坐着（整场结束时不再起身，就一直坐着）
//   8.5 ~ 10.0 起身走回起始站位（下一回合开始时正好站在该站的地方，不会瞬移）
// ---------------------------------------------------------------------------
glm::vec3 seatPosOf(int side)
{
	return (side == 0) ? glm::vec3(2.72f, -0.02f, 0.60f) : glm::vec3(-2.72f, -0.02f, -0.60f);
}
float seatYawOf(int side)
{
	return (side == 0) ? 90.0f : -90.0f;		// 两侧长椅都在 ±X，坐下后转身面朝球桌
}
float smooth01(float u)
{
	if (u < 0.0f) u = 0.0f;
	if (u > 1.0f) u = 1.0f;
	return u * u * (3.0f - 2.0f * u);
}
void updateSeatCinematic()
{
	const float walkT = 1.6f;
	const float sitT = 0.5f;
	const float backT = 1.5f;
	const float backStart = ROUND_END_PAUSE - backT;

	float el = ROUND_END_PAUSE - match.pointPause;
	bool finalEnd = match.over;					// 整场打完就不起身了

	for (int side = 0; side < 2; side++) {
		PlayerState& ps = (side == 0) ? playerState : aiState;
		PersonRig& rig = (side == 0) ? playerRig : aiRig;
		if (rig.root == NULL) continue;

		if (!ps.seatInit) {
			ps.seatFrom = ps.pos;
			ps.seatYaw0 = rig.root->rotation.y;
			ps.seatInit = true;
		}

		glm::vec3 seat = seatPosOf(side);
		float yawSeat = seatYawOf(side);
		glm::vec3 start = glm::vec3(0.0f, 0.0f, (side == 0) ? 2.10f : AI_Z);

		if (el < walkT) {
			float u = smooth01(el / walkT);
			ps.pos = ps.seatFrom + (seat - ps.seatFrom) * u;
			ps.pos.y = 0.0f;
			rig.root->rotation.y = ps.seatYaw0 + (yawSeat - ps.seatYaw0) * u;
			ps.sit = 0.0f;
		}
		else if (el < walkT + sitT) {
			float u = (el - walkT) / sitT;
			ps.pos = seat;
			ps.pos.y = seat.y * u;
			rig.root->rotation.y = yawSeat;
			ps.sit = u;
		}
		else if (finalEnd || el < backStart) {
			ps.pos = seat;
			rig.root->rotation.y = yawSeat;
			ps.sit = 1.0f;
		}
		else {
			float u = smooth01((el - backStart) / backT);
			ps.pos = seat + (start - seat) * u;
			ps.pos.y = seat.y * (1.0f - u);
			rig.root->rotation.y = yawSeat + (ps.seatYaw0 - yawSeat) * u;
			ps.sit = 1.0f - u;
		}
	}
}
// ---------------------------------------------------------------------------
// 客机专用：只摆姿势、只推进挥拍动画，一点玩法都不算
// 参数：dt —— float，本帧时间
// 说明：位置/球位/比分已经由网络快照写好了，这里只负责「把动作演出来」，
//       否则客机会看到两个僵在原地的小人和一个不动的球拍。
// ---------------------------------------------------------------------------
// 场下观战：把房间成员表里「不在场上」的人摆到两条长椅的空位上
// 说明：场上永远是 2 人，第 3、4 个人坐在椅子上等；单人/双人房里干脆藏起来。
// ---------------------------------------------------------------------------
void benchUpdate()
{
	for (int i = 0; i < 2; i++) {
		if (benchRig[i].root != NULL) benchRig[i].root->visible = 0;
	}

	// 场下观战人数由 net 层每帧推入（matchSetBenchCount），本模块不再直接查网络成员表
	for (int seat = 0; seat < benchSitters && seat < 2; seat++) {
		if (benchRig[seat].root == NULL) continue;
		benchRig[seat].root->visible = 1;
		poseSit(benchRig[seat], 1.0f);
	}
}
// ---------------------------------------------------------------------------
// 击球范围可视化：两侧各显示一个整块线框，包住低球 / 正常 / 高球三段判定高度的并集
// （纵向 0.20~1.55m、横向取三段里最宽的 0.45m），不填充不挡视野；F1 打开才画。
// 参数：无；只写场景节点，不改玩法状态（客机每帧也会调）
// ---------------------------------------------------------------------------
void updateReachBoxVisuals()
{
	const float yMin = LOW_BALL_MIN_Y;
	const float yMax = HIGH_BALL_MAX_Y;
	const float centerY = (yMin + yMax) * 0.5f;
	for (int side = 0; side < 2; side++) {
		SceneNode* box = (side == 0) ? reachBoxNode : reachBoxNode2;
		if (box == NULL) continue;
		const PlayerState& ps = stateOf(side);
		bool usePlayerBox = (side == 0) || netMode;	// 联机两端都是真人，用玩家尺寸
		glm::vec3 half = reachHalfExtents(1, usePlayerBox);		// 三段里最宽的横向 / 纵深
		half.x *= ps.paddleScale;
		half.z *= ps.paddleScale;
		glm::vec3 c = reachBoxCenter(side, 1);
		c.y = centerY;
		box->position = c;
		box->scale = glm::vec3(half.x * 2.0f, yMax - yMin, half.z * 2.0f);
	}
}
// ---------------------------------------------------------------------------
void matchVisualTick(float dt)
{
	tickShotFeedback(dt);
	// 每帧都推进持拍臂：timer > 0 时播挥拍，timer <= 0 时播展示厅的待机准备姿势 + 呼吸微动
	animateSwing(playerRig, playerState.swing, playerState.swingType, dt);
	animateSwing(aiRig, aiState.swing, aiState.swingType, dt);

	syncPerson(0, dt);
	syncPerson(1, dt);

	// 球节点跟着球心走（客机不跑物理，只搬位置）
	if (ballNode != NULL) ballNode->position = ball.pos;

	// 道具赛：客机按主机快照里的剩余时间本地平滑倒数，保证最后 2 秒闪烁流畅
	if (netMode && !netHostAuthority && match.itemKind != ITEM_NONE && match.itemLife > 0.0f) {
		match.itemLife -= dt;
		if (match.itemLife < 0.0f) match.itemLife = 0.0f;
	}
	updateTableItemVisual();

	// 击球范围盒：三段三色线框贴着各自的拍面 x/z，y 固定在世界高度段上（F1 打开才画）
	updateReachBoxVisuals();

	benchUpdate();
	updatePlayCamera(dt);
}
// ---------------------------------------------------------------------------
// 比赛视角：挂在玩家身后（距离由 camOffset 决定，可现场调试）
// 说明：
//   camOffset —— 相机相对玩家脚底的位置（世界坐标，+z 向后退）
//   playYaw / playPitch —— 转头角度，鼠标拖动改
//   Shift + 方向键 / W S 可以边看边挪相机，Backspace 复位
//   镜头跟随做了阻尼平滑：只滤掉走位 / 自动滑步带来的高频微抖，不改变鼠标转头与手动调机位；
//   开新局、换分复位、局间观战镜头结束时直接对齐（matchResetCameraView），不做长距离滑行。
// ---------------------------------------------------------------------------
static glm::vec3 camBaseSmooth(0.0f);	// 平滑后的镜头跟随基准（玩家 / 远端玩家的脚底位置）
static bool camBaseValid = false;		// 下一帧是否直接对齐（false = snap）
static bool watchInit = false;			// 局间观战镜头是否已经记下起点
static glm::vec3 watchFromEye(0.0f);
static glm::vec3 watchFromAt(0.0f, 1.0f, 0.0f);

void matchResetCameraView()
{
	camBaseValid = false;
	watchInit = false;
}

void updatePlayCamera(float dt)
{
	// ---- 观战：坐在椅子上，绕球桌中心环绕（多人房间的第 3、4 人）----
	// 不挂在任何小人身后，而是以球桌中心为圆心转一圈，鼠标拖动就能从任意角度看清对局。
	if (netMode && netSide < 0) {
		float cy = glm::radians(specYaw);
		float cp = glm::radians(specPitch);
		glm::vec3 center(0.0f, 0.85f, 0.0f);
		float d = specDist;
		glm::vec3 eye(center.x + sinf(cy) * cosf(cp) * d,
			center.y + sinf(cp) * d,
			center.z + cosf(cy) * cosf(cp) * d);
		camera->eye = glm::vec4(eye, 1.0f);
		camera->at = glm::vec4(center, 1.0f);
		camera->up = glm::vec4(0.0f, 1.0f, 0.0f, 0.0f);
		return;
	}

	float yaw = glm::radians(playYaw);
	float pitch = glm::radians(playPitch);

	// 联机时本机可能在远端（1 号位）：相机挂到对面那个人身后，视线方向整体镜像
	bool farSide = (netMode && netSide == 1);
	float zs = farSide ? -1.0f : 1.0f;

	// 视线方向：yaw 左右转，pitch 向下看（远端的 -z 变成 +z）
	glm::vec3 dir(sinf(yaw) * cosf(pitch), -sinf(pitch), -cosf(yaw) * cosf(pitch) * zs);

	glm::vec3 base = farSide ? aiState.pos : playerState.pos;

	// ---- 镜头跟随：强阻尼紧贴，人物移动时镜头几乎同步跟过去（稳态滞后约 7cm）----
	// 只滤掉碰撞推挤 / 自动挪脚这类高频小抖动；不再加大死区，避免出现「人走了镜头还没跟上」。
	// 瞬移（开局、换分复位、传送到长椅）直接 snap，避免镜头横穿整个球馆。
	// 鼠标转头（playYaw / playPitch）不经过这里，保持即时响应。
	if (!camBaseValid || glm::length(base - camBaseSmooth) > 1.2f) {
		camBaseSmooth = base;
		camBaseValid = true;
	}
	else if (dt > 0.0f) {
		float stepDt = (dt > 0.05f) ? 0.05f : dt;
		glm::vec3 delta = base - camBaseSmooth;
		if (glm::length(delta) > 1e-5f) {
			float k = 1.0f - expf(-stepDt * 28.0f);
			camBaseSmooth += delta * k;
		}
	}

	glm::vec3 eye = camBaseSmooth + glm::vec3(camOffset.x, camOffset.y, camOffset.z * zs);
	glm::vec3 at = eye + dir;

	// 局间：两个人走去长椅坐着，镜头不能还挂在「坐在椅子上的人」身后（会对着墙），
	// 于是从打分那一刻的机位平滑摇到「场边观战」的位置，把整张球桌和两张长椅框进来。
	if (match.roundEnded && match.pointPause > 0.0f) {
		if (!watchInit) {
			watchInit = true;
			watchFromEye = glm::vec3(camera->eye);
			watchFromAt = glm::vec3(camera->at);
		}
		camBaseValid = false;			// 观战结束后镜头直接对齐人物，不从旧基准滑回来
		float el = ROUND_END_PAUSE - match.pointPause;		// 局间已经过了多少秒
		float up = smooth01(el / 1.4f);						// 0~1.4s 摇到观战机位
		float down = 1.0f - smooth01((el - 8.6f) / 1.3f);	// 8.6~9.9s 摇回比赛视角（人也在往回走）
		float w = up * down;
		if (w < 0.0f) w = 0.0f;
		if (w > 1.0f) w = 1.0f;

		glm::vec3 wEye(0.0f, 2.55f, 4.70f * zs);
		glm::vec3 wAt(0.0f, 0.80f, 0.0f);

		camera->eye = glm::vec4(watchFromEye * (1.0f - w) + wEye * w, 1.0f);
		camera->at = glm::vec4(watchFromAt * (1.0f - w) + wAt * w, 1.0f);
		camera->up = glm::vec4(0.0f, 1.0f, 0.0f, 0.0f);
		return;
	}

	watchInit = false;					// 下一局开始，镜头回到玩家脑后，重新记起点
	camera->eye = glm::vec4(eye, 1.0f);
	camera->at = glm::vec4(at, 1.0f);
	camera->up = glm::vec4(0.0f, 1.0f, 0.0f, 0.0f);
}
