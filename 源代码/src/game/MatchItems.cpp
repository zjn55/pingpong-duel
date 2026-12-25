// ===========================================================================
// game/MatchItems.cpp —— 比赛·道具赛与开局猜球
//
//   道具赛（球台随机刷新道具）：
//     · itemName / itemTableKind / itemTableSide / itemTableLife / itemTablePos  对外查询
//     · initTableItems / itemOnRallyExchange / spawnTableItem / updateTableItems / updateTableItemVisual
//       每一分固定数 5 个对打回合（每分重置、不跨分累计），台面半场优先刷新在上一分胜者侧，
//       同一分内再刷新则左右轮流；球击中即对最后一拍击球者生效
//     · applyPaddleScale / refreshItemEffects / clearItemEffects / tickItemTurns  效果到期管理
//     · matchApplyNetItemState / matchApplyNetItemTable / matchApplyNetItemTurns  联机客机照抄主机状态
//   开局猜球（决定谁先发球）：
//     · startCoinToss / coinAction / updateCoinToss / coinBallPos / submitCoinGuess
//   自检入口：matchDebugPick / matchDebugCoin / matchDebugGiveItem
// 规则状态都在 MatchState（game/Match.h）里，本文件只负责推进这些字段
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

const char* itemName(int kind)
{
	switch (kind) {
	case ITEM_BIG_PADDLE: return "球拍变大";
	case ITEM_SHRINK_FOE: return "对手变小";
	case ITEM_POWER:      return "力量 +30%";
	case ITEM_WEAKEN_FOE: return "对手力量 -30%";
	}
	return "";
}
// 有人用球击中台面道具就 +1，快照打包时看它变没变，变了就给客机塞一个「道具音效」事件
int itemSfxCounter = 0;
int itemUseSfxCount() { return itemSfxCounter; }

// ---------------------------------------------------------------------------
// 把道具效果套到球拍的视觉上：拍面等比放大 / 缩小
// 参数：side —— int，0 玩家 / 1 AI
// 说明：只缩 X / Y，厚度（Z）不变，所以拍子看着像换了一块大胶皮，不会变成一坨
// ---------------------------------------------------------------------------
void applyPaddleScale(int side)
{
	PersonRig& rig = rigOf(side);
	if (rig.paddle == NULL) return;
	float k = stateOf(side).paddleScale;
	// 乘在拍子初始缩放上：机甲拍子节点自带 0.9176 缩放，道具效果结束后能回到原大小
	float bx = (rig.paddleBaseScale > 1e-5f) ? rig.paddleBaseScale : 1.0f;
	rig.paddle->scale = glm::vec3(bx * k, bx * k, bx);
}
// ---------------------------------------------------------------------------
// 按「还剩几个对打回合」重算一方的拍子大小和击球力度，然后同步到模型上
// 参数：side —— int，0 玩家 / 1 AI
// 说明：拍子大小 = 变大倍率 × 变小倍率（两个效果同时挂着也能叠加），
//       力度 = 自己的力量 +30% 倍率 × 自己的力量 -30% 倍率（同时挂着则 1.3 × 0.7 = 0.91）。
// ---------------------------------------------------------------------------
void refreshItemEffects(int side)
{
	PlayerState& s = stateOf(side);
	s.paddleScale = (s.bigTurns > 0 ? 1.5f : 1.0f)
		* (s.shrinkTurns > 0 ? 0.5f : 1.0f);
	s.powerMul = (s.powerTurns > 0 ? 1.3f : 1.0f)
		* (s.weakenTurns > 0 ? 0.7f : 1.0f);
	applyPaddleScale(side);
}
// 把一方的道具效果全部撤掉（整场开局重置用）
void clearItemEffects(int side)
{
	PlayerState& s = stateOf(side);
	s.bigTurns = 0;
	s.shrinkTurns = 0;
	s.powerTurns = 0;
	s.weakenTurns = 0;
	refreshItemEffects(side);
}
// ---------------------------------------------------------------------------
// 每完成 1 个对打回合（球过网一来一回算 1 个对打回合）调用：
// 场上所有道具效果各减 1 个对打回合，减到 0 就失效。
// 只跟着对打回合推进，不看得分，也不等一分结束；跨分只要打出完整对打回合就会消耗。
// ---------------------------------------------------------------------------
void tickItemTurns()
{
	for (int side = 0; side < 2; side++) {
		PlayerState& s = stateOf(side);
		int b0 = s.bigTurns, s0 = s.shrinkTurns, p0 = s.powerTurns, w0 = s.weakenTurns;
		if (s.bigTurns > 0) s.bigTurns--;
		if (s.shrinkTurns > 0) s.shrinkTurns--;
		if (s.powerTurns > 0) s.powerTurns--;
		if (s.weakenTurns > 0) s.weakenTurns--;
		refreshItemEffects(side);

		// 打到 0 就喊一声（自检看日志能确认「持续 2 个对打回合」真的生效了）
		const char* who = (side == 0) ? "玩家" : "对手";
		if (b0 > 0 && s.bigTurns == 0) std::cout << "[道具] " << who << "的「球拍变大」到期（已打满 2 个对打回合）" << std::endl;
		if (s0 > 0 && s.shrinkTurns == 0) std::cout << "[道具] " << who << "的「球拍变小」到期（已打满 2 个对打回合）" << std::endl;
		if (p0 > 0 && s.powerTurns == 0) std::cout << "[道具] " << who << "的「力量 +30%」到期（已打满 2 个对打回合）" << std::endl;
		if (w0 > 0 && s.weakenTurns == 0) std::cout << "[道具] " << who << "的「力量 -30%」到期（已打满 2 个对打回合）" << std::endl;
	}
}

// ---------------------------------------------------------------------------
// 道具赛：台面道具随机刷新与击打生效
// ---------------------------------------------------------------------------
static int randomRallyInterval()
{
	return ITEM_RALLY_MIN;		// 固定 5 个对打回合刷新一次
}
// 把当前台面道具画出来（只改场景节点，不改玩法）
// 说明：同一时间只显示一个道具光团（光晕球 + 图案球）；带轻微悬浮与呼吸缩放，
//       剩余时间 <= ITEM_TABLE_BLINK 时按 0.16 秒一亮一灭闪烁。
void updateTableItemVisual()
{
	int kind = match.itemKind;
	bool show = itemMode && !match.over
		&& kind >= 0 && kind < ITEM_KIND_COUNT && match.itemLife > 0.0f;
	bool blinkOff = false;
	if (show && match.itemLife <= ITEM_TABLE_BLINK) {
		blinkOff = (fmodf(match.itemLife, 0.32f) < 0.16f);
	}
	for (int i = 0; i < ITEM_KIND_COUNT; i++) {
		SceneNode* n = itemPad[i];
		if (n == NULL) continue;
		if (show && i == kind && !blinkOff) {
			float age = ITEM_TABLE_LIFE - match.itemLife;		// 已停留秒数（驱动悬浮 / 呼吸动画）
			float bob = 0.022f * sinf(age * 4.2f);
			float pulse = 1.0f + 0.045f * sinf(age * 5.4f);
			n->visible = 1;
			n->position = match.itemPos + glm::vec3(0.0f, 0.050f + bob, 0.0f);
			n->scale = glm::vec3(pulse, pulse, pulse);
			n->rotation = glm::vec3(0.0f);
		}
		else {
			n->visible = 0;
		}
	}
}
// 整场开局：清空台面道具，随机决定首次出现在哪半边，以及第一次刷新要等 5 个对打回合
// （本场第一分还没有「上一分」结果，所以首次半场随机；之后每分开始由 matchResetBall 按上一分结果定）
void initTableItems()
{
	match.itemKind = ITEM_NONE;
	match.itemSide = -1;
	match.itemPos = glm::vec3(0.0f);
	match.itemLife = 0.0f;
	match.itemNextSide = (rand01() < 0.5f) ? 0 : 1;
	match.itemRallyLeft = randomRallyInterval();
	updateTableItemVisual();
}
// 在 itemNextSide 那半边台面随机位置生成一个道具；同一分内下一次自动换到另一半场
// （跨分后 matchResetBall 会把下一次刷新重新优先设为「上一分胜者」所在半场）
void spawnTableItem()
{
	int side = (match.itemNextSide == 0 || match.itemNextSide == 1) ? match.itemNextSide : 0;
	int kind = (int)(rand01() * (float)ITEM_KIND_COUNT);
	if (kind < 0) kind = 0;
	if (kind >= ITEM_KIND_COUNT) kind = ITEM_KIND_COUNT - 1;

	float hx = TABLE_WIDTH * 0.5f - 0.16f;
	float zMax = TABLE_LENGTH * 0.5f - 0.20f;
	float zMin = 0.24f;
	float x = 0.0f, z = 0.0f;
	for (int tries = 0; tries < 8; tries++) {
		x = (rand01() * 2.0f - 1.0f) * hx;
		float za = zMin + rand01() * (zMax - zMin);
		z = (side == 0) ? za : -za;
		// 尽量别正好刷在球当前所在的位置上（避免一出生就贴脸触发）
		if (!ball.active || ball.held) break;
		float dx = ball.pos.x - x, dz = ball.pos.z - z;
		if (dx * dx + dz * dz > 0.35f * 0.35f) break;
	}
	match.itemKind = kind;
	match.itemSide = side;
	match.itemPos = glm::vec3(x, TABLE_HEIGHT + ITEM_TABLE_Y_OFFSET, z);
	match.itemLife = ITEM_TABLE_LIFE;
	match.itemNextSide = 1 - side;
	match.itemRallyLeft = randomRallyInterval();
	updateTableItemVisual();
	std::cout << "[道具] 球台刷新：" << itemName(kind) << " 在" << (side == 0 ? "近端" : "远端")
		<< "半场 (" << x << ", " << z << ")，停留 " << ITEM_TABLE_LIFE << " 秒" << std::endl;
}
// 每多 1 个对打回合调用：台面没道具时才倒计时，到 0 就刷新
// 计数每分由 matchResetBall 重置为固定 5，不跨分累计（上一分没刷出就丢掉，下一分重新数 5）
void itemOnRallyExchange()
{
	if (!itemMode || match.over) return;
	if (netMode && !netHostAuthority) return;
	if (match.itemKind != ITEM_NONE) return;
	if (match.itemRallyLeft > 0) match.itemRallyLeft--;
	if (match.itemRallyLeft <= 0) spawnTableItem();
}
// 球击中道具：对最后一拍击球者生效（球拍变大 / 对手变小 / 力量 +30% / 对手力量 -30%），持续 2 个对打回合
void applyTableItemEffect(int side, int kind)
{
	side = (side == 1) ? 1 : 0;
	PlayerState& s = stateOf(side);
	PlayerState& foe = stateOf(1 - side);
	switch (kind) {
	case ITEM_BIG_PADDLE:
		s.bigTurns = ITEM_EFFECT_TURNS;
		break;
	case ITEM_SHRINK_FOE:
		foe.shrinkTurns = ITEM_EFFECT_TURNS;
		break;
	case ITEM_POWER:
		s.powerTurns = ITEM_EFFECT_TURNS;
		break;
	case ITEM_WEAKEN_FOE:
		foe.weakenTurns = ITEM_EFFECT_TURNS;
		break;
	default:
		return;
	}
	refreshItemEffects(0);
	refreshItemEffects(1);
	if (!netMode || netHostAuthority) {
		audioPlay("item", 0.72f);
		itemSfxCounter++;
	}
	std::cout << "[道具] " << (side == 0 ? "近端(玩家)" : "远端(AI/对手)")
		<< " 用球击中「" << itemName(kind) << "」，效果生效（持续 " << ITEM_EFFECT_TURNS << " 个对打回合）" << std::endl;
}
// 台面道具每帧推进（只由跑规则的一侧执行：单机或联机主机）
// 参数：dt —— float，本帧时间（秒）
// 说明：先判球是否击中道具（球心水平距离 <= ITEM_TABLE_HIT_R 且高度贴近台面），
//       未击中再扣剩余时间；到 0 消失，最后 2 秒由 updateTableItemVisual 做闪烁。
void updateTableItems(float dt)
{
	if (!itemMode) return;
	if (netMode && !netHostAuthority) return;
	if (match.over) {
		if (match.itemKind != ITEM_NONE) {
			match.itemKind = ITEM_NONE;
			match.itemSide = -1;
			match.itemLife = 0.0f;
		}
		updateTableItemVisual();
		return;
	}
	if (match.itemKind != ITEM_NONE) {
		if (ball.active && !ball.held && ball.lastHitter >= 0 && ball.lastHitter < 2) {
			float dx = ball.pos.x - match.itemPos.x;
			float dz = ball.pos.z - match.itemPos.z;
			bool nearXZ = (dx * dx + dz * dz <= ITEM_TABLE_HIT_R * ITEM_TABLE_HIT_R);
			bool nearY = (ball.pos.y >= TABLE_HEIGHT - 0.05f && ball.pos.y <= TABLE_HEIGHT + 0.42f);
			if (nearXZ && nearY) {
				int kind = match.itemKind;
				int hitter = ball.lastHitter;
				match.itemKind = ITEM_NONE;
				match.itemSide = -1;
				match.itemLife = 0.0f;
				applyTableItemEffect(hitter, kind);
				updateTableItemVisual();
				return;
			}
		}
		match.itemLife -= dt;
		if (match.itemLife <= 0.0f) {
			std::cout << "[道具] 台面道具超时消失：" << itemName(match.itemKind) << std::endl;
			match.itemKind = ITEM_NONE;
			match.itemSide = -1;
			match.itemLife = 0.0f;
		}
	}
	updateTableItemVisual();
}
// 对外查询：当前台面道具状态（没有道具时 kind = ITEM_NONE）
int itemTableKind() { return match.itemKind; }
int itemTableSide() { return match.itemSide; }
float itemTableLife() { return match.itemLife; }
glm::vec3 itemTablePos() { return match.itemPos; }

// ---------------------------------------------------------------------------
// 开局猜球：随机决定谁当「猜球方」，另一人把球藏到球台下面左边或右边，
// 藏好后猜球方猜哪边，猜中的人先发球。
//   coinPhase = 1：等藏球方选左/右
//   coinPhase = 2：等猜球方猜左/右
//   coinPhase = 3：展示结果（把球从球台下面亮出来）
// ---------------------------------------------------------------------------
glm::vec3 coinBallPos()
{
	return glm::vec3((match.coinSide == 0) ? -0.48f : 0.48f, TABLE_HEIGHT - 0.16f, 0.35f);
}
void submitCoinGuess(int choice)
{
	match.coinGuess = (choice == 1) ? 1 : 0;
	bool right = (match.coinGuess == match.coinSide);
	match.coinServFirst = right ? match.coinGuesser : (1 - match.coinGuesser);
	match.coinPlayerWon = (match.coinServFirst == 0);
	match.coinPhase = 3;
	match.coinClock = COIN_SHOW;
	audioPlay("round", 0.55f);
	std::cout << "[猜球] " << (match.coinGuesser == 0 ? "近端" : "远端") << "猜"
		<< (match.coinGuess == 0 ? "左" : "右") << "，球在" << (match.coinSide == 0 ? "左" : "右")
		<< " → " << (match.coinServFirst == 0 ? "近端" : "远端") << "先发球" << std::endl;
}
void startCoinToss()
{
	match.coinPhase = 1;
	match.coinClock = COIN_TIME;
	match.coinGuesser = (rand01() < 0.5f) ? 0 : 1;	// 谁猜球随机
	match.coinHider = 1 - match.coinGuesser;
	match.coinSide = -1;
	match.coinGuess = -1;
	match.coinServFirst = 0;
	match.coinPlayerWon = false;
	ball.active = false;
	ball.held = false;
	ball.vel = glm::vec3(0.0f);
	if (ballNode != NULL) ballNode->visible = 0;

	// 单机：AI 藏球时直接随机选好一边，轮到玩家猜
	if (!netMode && match.coinHider == 1) {
		match.coinSide = (rand01() < 0.5f) ? 0 : 1;
		match.coinPhase = 2;
		match.coinClock = COIN_TIME;
	}
	std::cout << "[猜球] 猜球方=" << (match.coinGuesser == 0 ? "近端" : "远端")
		<< "，藏球方=" << (match.coinHider == 0 ? "近端" : "远端") << std::endl;
}
// ---------------------------------------------------------------------------
// 猜球阶段输入：藏球方选左/右，猜球方猜左/右
// 参数：side —— int，操作方（0 近端 / 1 远端）；choice —— int，0 左 / 1 右（-1 忽略）
// 返回：bool，true = 输入被猜球流程接受
// ---------------------------------------------------------------------------
bool coinAction(int side, int choice)
{
	if (match.coinPhase != 1 && match.coinPhase != 2) return false;
	if (choice < 0) return false;
	side = (side == 1) ? 1 : 0;
	choice = (choice == 1) ? 1 : 0;

	if (match.coinPhase == 1) {
		if (side != match.coinHider) return false;
		match.coinSide = choice;
		match.coinClock = COIN_TIME;
		match.coinPhase = 2;
		audioPlay("bounce", 0.45f);
		if (ballNode != NULL) {					// 藏球方自己能看到球放到了哪边
			ballNode->visible = 1;
			ballNode->position = coinBallPos();
		}
		// 单机：猜球方是 AI 时直接随机猜一个
		if (!netMode && match.coinGuesser == 1) {
			submitCoinGuess((rand01() < 0.5f) ? 0 : 1);
		}
		return true;
	}
	if (side != match.coinGuesser) return false;
	submitCoinGuess(choice);
	return true;
}
// ---------------------------------------------------------------------------
// 猜球阶段的每帧推进（放在 matchUpdate 最前面）
// 参数：dt —— float，本帧时间（秒）
// ---------------------------------------------------------------------------
void updateCoinToss(float dt)
{
	int localSide = (netMode && netSide == 1) ? 1 : 0;
	if (match.coinPhase == 1) {
		match.coinClock -= dt;
		if (match.coinClock <= 0.0f) {
			// 藏球方超时没选：随机藏一边，交给猜球方（猜球方是 AI 就顺手猜完）
			match.coinSide = (rand01() < 0.5f) ? 0 : 1;
			match.coinClock = COIN_TIME;
			match.coinPhase = 2;
			if (!netMode && match.coinGuesser == 1)
				submitCoinGuess((rand01() < 0.5f) ? 0 : 1);
		}
	}
	else if (match.coinPhase == 2) {
		match.coinClock -= dt;
		if (match.coinClock <= 0.0f) {
			// 猜球方超时没猜：随机猜一个，别把人卡在这一屏
			submitCoinGuess((rand01() < 0.5f) ? 0 : 1);
		}
	}
	else if (match.coinPhase == 3) {
		match.coinClock -= dt;
		if (match.coinClock <= 0.0f) {
			match.coinPhase = 0;
			match.firstServer = match.coinServFirst;
			match.serveSide = match.coinServFirst;
			if (ballNode != NULL) ballNode->visible = 1;
			matchResetBall();
			return;
		}
	}

	// 球在球台下面：藏球方和结果展示时看得见，猜球方猜之前看不见
	if (ballNode != NULL && match.coinSide >= 0) {
		bool localIsHider = (localSide == match.coinHider);
		bool show = localIsHider || match.coinPhase == 3;
		ballNode->visible = show ? 1 : 0;
		if (show) ballNode->position = coinBallPos();
	}
	syncPerson(0, dt);
	syncPerson(1, dt);
}
// 玩家身上还有没有道具效果、还能持续几个对打回合（HUD 显示剩余对打回合用）
int itemEffectTurnsLeft()
{
	int t = playerState.bigTurns;
	if (playerState.powerTurns > t) t = playerState.powerTurns;
	if (playerState.shrinkTurns > t) t = playerState.shrinkTurns;
	if (playerState.weakenTurns > t) t = playerState.weakenTurns;
	return (t > 0) ? t : 0;
}
// 某一边某一项道具效果还剩几个对打回合（HUD 显示用）
// 参数：side —— int，0 近端 / 1 远端；kind —— int，0 球拍变大 / 1 球拍被缩小 / 2 力量 +30% / 3 力量被削弱
// 返回：int，剩几个对打回合（0 = 这一项没挂着）
int itemEffectTurns(int side, int kind)
{
	const PlayerState& s = (side == 1) ? aiState : playerState;
	switch (kind) {
	case 0: return (s.bigTurns > 0) ? s.bigTurns : 0;
	case 1: return (s.shrinkTurns > 0) ? s.shrinkTurns : 0;
	case 2: return (s.powerTurns > 0) ? s.powerTurns : 0;
	case 3: return (s.weakenTurns > 0) ? s.weakenTurns : 0;
	}
	return 0;
}
// 自检入口：跳过猜球，在玩家半场直接生成一个台面道具（看外观 / 验证显示）
void matchDebugPick()
{
	match.coinPhase = 0;
	match.over = false;
	match.itemKind = ITEM_NONE;
	match.itemLife = 0.0f;
	match.itemNextSide = 0;
	match.itemRallyLeft = ITEM_RALLY_MIN;
	spawnTableItem();
}
// 自检入口：直接进「猜球」画面（开局那张）
void matchDebugCoin()
{
	startCoinToss();
}
// ---------------------------------------------------------------------------
// 联机客机专用：把主机算好的球拍倍率 / 力度倍率 / 台面道具状态抄过来
// ---------------------------------------------------------------------------
void matchApplyNetItemState(float pad0, float pad1, float pw0, float pw1)
{
	playerState.paddleScale = (pad0 > 0.2f) ? pad0 : 1.0f;
	playerState.powerMul = (pw0 > 0.2f) ? pw0 : 1.0f;
	aiState.paddleScale = (pad1 > 0.2f) ? pad1 : 1.0f;
	aiState.powerMul = (pw1 > 0.2f) ? pw1 : 1.0f;
	applyPaddleScale(0);
	applyPaddleScale(1);
}
// 联机客机：照抄主机的台面道具状态（类型 / 半场 / 位置 / 剩余时间）
void matchApplyNetItemTable(int kind, int side, float x, float z, float life)
{
	match.itemKind = (kind >= 0 && kind < ITEM_KIND_COUNT) ? kind : ITEM_NONE;
	match.itemSide = side;
	match.itemPos = glm::vec3(x, TABLE_HEIGHT + ITEM_TABLE_Y_OFFSET, z);
	match.itemLife = (life > 0.0f) ? life : 0.0f;
	updateTableItemVisual();
}
// ---------------------------------------------------------------------------
// 联机客机：抄主机算好的「道具效果还剩几个对打回合」
// 参数：b0/b1 —— int，0 侧 / 1 侧的拍子放大剩余对打回合（<=0 = 没有）
//       s0/s1 —— int，0 侧 / 1 侧的拍子被缩小剩余对打回合
//       p0/p1 —— int，0 侧 / 1 侧的击球力量 +30% 剩余对打回合
//       w0/w1 —— int，0 侧 / 1 侧的击球力量 -30% 剩余对打回合
// 说明：右边那块状态面板直接读这四对字段，缺了它就只显示「有增益」而看不出还剩几个对打回合
// ---------------------------------------------------------------------------
void matchApplyNetItemTurns(int b0, int b1, int s0, int s1, int p0, int p1, int w0, int w1)
{
	playerState.bigTurns = (b0 > 0) ? b0 : 0;
	aiState.bigTurns = (b1 > 0) ? b1 : 0;
	playerState.shrinkTurns = (s0 > 0) ? s0 : 0;
	aiState.shrinkTurns = (s1 > 0) ? s1 : 0;
	playerState.powerTurns = (p0 > 0) ? p0 : 0;
	aiState.powerTurns = (p1 > 0) ? p1 : 0;
	playerState.weakenTurns = (w0 > 0) ? w0 : 0;
	aiState.weakenTurns = (w1 > 0) ? w1 : 0;
}
// 自检入口：直接把第 kind 个道具效果套给玩家（看拍子变大 / 变小 / 力度变化）
void matchDebugGiveItem(int kind)
{
	applyTableItemEffect(0, kind);
	applyPaddleScale(0);
	applyPaddleScale(1);
}