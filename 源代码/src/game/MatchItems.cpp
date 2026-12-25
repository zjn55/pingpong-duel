// ===========================================================================
// game/MatchItems.cpp —— 比赛·道具赛与开局猜球
//
//   道具赛（每局大比分结束后的局间流程）：
//     · itemName / itemPick* / itemEffect*  对外查询接口
//     · startItemPick / itemPickChoose / updateItemPick / finishItemPick  三张卡轮流选
//     · applyPaddleScale / refreshItemEffects / clearItemEffects / tickItemTurns  效果到期管理
//     · sideUseItem / playerUseItem / aiUseItemTick  释放道具
//     · matchApplyNetItemState / matchApplyNetItemTurns  联机客机照抄主机状态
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
	}
	return "";
}
// 有人放出道具就 +1，快照打包时看它变没变，变了就给客机塞一个「道具音效」事件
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
// 按「还剩几个得分回合」重算一方的拍子大小和击球力度，然后同步到模型上
// 参数：side —— int，0 玩家 / 1 AI
// 说明：拍子大小 = 变大倍率 × 变小倍率（两个效果同时挂着也能叠加），
//       力度只看自己的力量效果。减半版在标记里记着，所以随时重算都不会丢。
// ---------------------------------------------------------------------------
void refreshItemEffects(int side)
{
	PlayerState& s = stateOf(side);
	float kb = s.bigHalf ? 0.5f : 1.0f;
	float ks = s.shrinkHalf ? 0.5f : 1.0f;
	float kp = s.powerHalf ? 0.5f : 1.0f;
	s.paddleScale = (s.bigTurns > 0 ? 1.0f + 0.5f * kb : 1.0f)
		* (s.shrinkTurns > 0 ? 1.0f - 0.5f * ks : 1.0f);
	s.powerMul = (s.powerTurns > 0) ? 1.0f + 0.3f * kp : 1.0f;
	applyPaddleScale(side);
}
// 把一方的道具效果全部撤掉（新一局开始 / 重新选道具时用）
void clearItemEffects(int side)
{
	PlayerState& s = stateOf(side);
	s.bigTurns = 0;
	s.shrinkTurns = 0;
	s.powerTurns = 0;
	s.bigHalf = false;
	s.shrinkHalf = false;
	s.powerHalf = false;
	refreshItemEffects(side);
}
// ---------------------------------------------------------------------------
// 每有 1 分诞生的时刻调用：场上所有道具效果各减 1 个得分回合，减到 0 就失效
// 说明：用户定的规则是「释放后经过两个得分回合就结束」，所以谁得分都算，
//       不是只算对手得分。
// ---------------------------------------------------------------------------
void tickItemTurns()
{
	for (int side = 0; side < 2; side++) {
		PlayerState& s = stateOf(side);
		int b0 = s.bigTurns, s0 = s.shrinkTurns, p0 = s.powerTurns;
		if (s.bigTurns > 0) s.bigTurns--;
		if (s.shrinkTurns > 0) s.shrinkTurns--;
		if (s.powerTurns > 0) s.powerTurns--;
		refreshItemEffects(side);

		// 打到 0 就喊一声（自检看日志能确认「管 2 分」真的生效了）
		const char* who = (side == 0) ? "玩家" : "对手";
		if (b0 > 0 && s.bigTurns == 0) std::cout << "[道具] " << who << "的「球拍变大」到期（已吃满 2 分）" << std::endl;
		if (s0 > 0 && s.shrinkTurns == 0) std::cout << "[道具] " << who << "的「球拍变小」到期（已吃满 2 分）" << std::endl;
		if (p0 > 0 && s.powerTurns == 0) std::cout << "[道具] " << who << "的「力量 +30%」到期（已吃满 2 分）" << std::endl;
	}
}
// ---------------------------------------------------------------------------
// 三块道具板的显示开关
// 参数：on —— bool，true = 亮出来（选道具时）/ false = 收起来（对局中）
// ---------------------------------------------------------------------------
void showItemPads(bool on)
{
	for (int i = 0; i < 3; i++)
		if (itemPad[i] != NULL) itemPad[i]->visible = on ? 1 : 0;
}
// ---------------------------------------------------------------------------
// 这张卡现在归谁：-1 = 还在 / 0 = 0 侧选走 / 1 = 1 侧选走
// 参数：zone —— int，0 左卡 / 1 中卡 / 2 右卡
// ---------------------------------------------------------------------------
int itemPickZoneOwner(int zone)
{
	if (zone < 0 || zone > 2) return -1;
	for (int s = 0; s < 2; s++) {
		if (match.pickGot[s] == ITEM_OF_PAD[zone]) return s;
	}
	return -1;
}
// ---------------------------------------------------------------------------
// 进入「卡片选道具」阶段
// 参数：firstSide —— int，这一轮谁先选（0 / 1；单机也轮流：AI 先手时自动选一张）
// 说明：不再发球撞悬浮道具，改为屏幕中央三张卡片；先手选走一张，后手从剩下两张里选。
// ---------------------------------------------------------------------------
void startItemPick(int firstSide)
{
	match.pickPhase = 1;
	match.pickClock = ITEM_PICK_TIME;
	match.pickZone = -1;
	match.pickFirst = (firstSide == 1) ? 1 : 0;
	match.pickTurn = match.pickFirst;
	match.pickBroken = -1;
	match.pickBreakT = 0.0f;
	match.pickGot[0] = -1;
	match.pickGot[1] = -1;
	match.pickShow = false;
	aiPickDelay = ITEM_AI_TURN;

	// 上一局赢的人这次选到的道具效果减半（防止赢家越滚越强）
	match.pickHalfOf[0] = (match.roundWinner == 0);
	match.pickHalfOf[1] = (match.roundWinner == 1);
	match.pickHalfMine = match.pickHalfOf[0];
	match.pickHalfFoe = match.pickHalfOf[1];
	match.pickMine = -1;
	match.pickFoe = -1;

	// 选卡片期间不显示悬浮道具，场上球先收起来，免得挡卡片或被误发出去
	showItemPads(false);
	resetBothForNextRound();
	if (ballNode != NULL) ballNode->visible = 0;
	ball.active = false;
	ball.held = false;
	ball.vel = glm::vec3(0.0f);
	ball.bouncedOn[0] = false;
	ball.bouncedOn[1] = false;
	match.serveClock = 9999.0f;			// 选卡片期间不判发球超时

	std::cout << "[道具] 开始选道具（先选=" << (match.pickFirst == 0 ? "0侧" : "1侧")
		<< "，三张卡轮流选，每手限时=" << ITEM_PICK_TIME << "s 0侧减半=" << (match.pickHalfOf[0] ? 1 : 0)
		<< " 1侧减半=" << (match.pickHalfOf[1] ? 1 : 0) << "）" << std::endl;
}
// ---------------------------------------------------------------------------
// 卡片选道具输入：某一侧选走一张卡
// 参数：side —— int，操作方（0 / 1）；zone —— int，0 左卡 / 1 中卡 / 2 右卡
// 返回：bool，true = 接受；没在选道具 / 没轮到这一侧 / 卡已被选走都返回 false
// 说明：联机客机的选择也走这里（由主机执行），所以双方看到的卡片状态始终一致。
// ---------------------------------------------------------------------------
bool itemPickChoose(int side, int zone)
{
	if (!itemMode || match.pickPhase != 1) return false;
	side = (side == 1) ? 1 : 0;
	if (side != match.pickTurn) return false;
	if (zone < 0 || zone > 2) return false;
	if (match.pickGot[side] >= 0) return false;
	if (itemPickZoneOwner(zone) >= 0) return false;

	match.pickGot[side] = ITEM_OF_PAD[zone];
	match.pickZone = zone;
	audioPlay("bounce", 0.55f);
	std::cout << "[道具] " << (side == 0 ? "0侧" : "1侧") << "选走第 " << (zone + 1)
		<< " 张卡：" << itemName(match.pickGot[side]) << std::endl;

	int other = 1 - side;
	if (match.pickGot[other] < 0) {
		// 对方还没选：换对方接着选，倒计时重置
		match.pickTurn = other;
		match.pickClock = ITEM_PICK_TIME;
		aiPickDelay = ITEM_AI_TURN;
		return true;
	}
	// 双方都选好了 → 展示结果
	match.pickPhase = 2;
	match.pickClock = ITEM_PICK_SHOW;
	match.pickTurn = 0;
	return true;
}
// ---------------------------------------------------------------------------
// 选道具结束：把选到的道具发给双方，清掉上一局的道具效果，开下一局
// ---------------------------------------------------------------------------
void finishItemPick()
{
	playerState.itemHeld = match.pickGot[0];
	playerState.itemHalf = match.pickHalfOf[0];
	aiState.itemHeld = match.pickGot[1];
	aiState.itemHalf = match.pickHalfOf[1];
	// HUD 用的是「我方 / 对手」这两个名字，跟 pickGot 对齐一下
	match.pickMine = match.pickGot[0];
	match.pickFoe = match.pickGot[1];
	match.pickHalfMine = match.pickHalfOf[0];
	match.pickHalfFoe = match.pickHalfOf[1];

	playerState.paddleScale = 1.0f;
	aiState.paddleScale = 1.0f;
	playerState.powerMul = 1.0f;
	aiState.powerMul = 1.0f;
	clearItemEffects(0);			// 上一局的道具效果一律作废（新局从零开始）
	clearItemEffects(1);

	match.pickPhase = 0;
	match.pickClock = 0.0f;
	match.pickShow = false;
	match.pickTurn = 0;
	match.pickZone = -1;
	showItemPads(false);

	match.serveSide = match.firstServer;	// 恢复正式的发球权（上一局负方先发）
	resetBothForNextRound();
	if (ballNode != NULL) ballNode->visible = 1;
	matchResetBall();
}
// ---------------------------------------------------------------------------
// 卡片选道具阶段的每帧推进（由跑规则的一方执行；联机客机只照抄快照）
// 参数：dt —— float，本帧时间（秒）
// 说明：单机 AI 轮到时思考 ITEM_AI_TURN 秒后从剩余卡里随机选一张；
//       当前这一手 10 秒不选就随机替他选一张，不卡流程。
// ---------------------------------------------------------------------------
void updateItemPick(float dt)
{
	if (match.pickPhase == 0) return;

	if (match.pickPhase == 1) {
		if (!netMode && match.pickTurn == 1) {
			aiPickDelay -= dt;
			if (aiPickDelay <= 0.0f) {
				int freeZ[3], n = 0;
				for (int i = 0; i < 3; i++) if (itemPickZoneOwner(i) < 0) freeZ[n++] = i;
				if (n > 0) {
					int z = freeZ[(int)(rand01() * (float)n) % n];
					itemPickChoose(1, z);
				}
			}
		}
		else {
			match.pickClock -= dt;
			if (match.pickClock <= 0.0f) {
				int freeZ[3], n = 0;
				for (int i = 0; i < 3; i++) if (itemPickZoneOwner(i) < 0) freeZ[n++] = i;
				if (n > 0) {
					int z = freeZ[(int)(rand01() * (float)n) % n];
					itemPickChoose(match.pickTurn, z);
				}
			}
		}
	}
	else if (match.pickPhase == 2) {
		match.pickClock -= dt;
		if (match.pickClock <= 0.0f) finishItemPick();
	}

	syncPerson(0, dt);
	syncPerson(1, dt);
}
// ---------------------------------------------------------------------------
// 某一方释放手上的道具（玩家按空格、AI 到点自动放，都走这里）
// 参数：side —— int，0 玩家 / 1 AI
// 返回：bool，true = 真的放出去了
// 说明：效果统一记成「还剩几个得分回合」，不在这里直接改倍率，
//       倍率由 refreshItemEffects 按回合数重算，到期时才能干净地撤回。
// ---------------------------------------------------------------------------
bool sideUseItem(int side)
{
	if (match.pickPhase > 0) return false;
	if (match.over || match.pointPause > 0.0f) return false;

	PlayerState& s = stateOf(side);
	PlayerState& foe = stateOf(1 - side);
	if (s.itemHeld == ITEM_NONE) return false;

	// 上一局胜者拿到的道具只有一半效果：+50% → +25%，-50% → -25%，+30% → +15%
	bool half = s.itemHalf;

	switch (s.itemHeld) {
	case ITEM_BIG_PADDLE:
		s.bigTurns = ITEM_EFFECT_TURNS;			// 自己的拍子 + 判定框放大，管 2 分
		s.bigHalf = half;
		break;
	case ITEM_SHRINK_FOE:
		foe.shrinkTurns = ITEM_EFFECT_TURNS;	// 对手的拍子 + 判定框缩小，管 2 分
		foe.shrinkHalf = half;
		break;
	case ITEM_POWER:
		s.powerTurns = ITEM_EFFECT_TURNS;		// 击球力度 +30%，管 2 分
		s.powerHalf = half;
		break;
	}
	refreshItemEffects(0);
	refreshItemEffects(1);

	s.itemHeld = ITEM_NONE;
	s.itemHalf = false;
	// 音效只由「跑规则的那一方」播：单机 / 联机主机自己播，
	// 联机客机等主机的快照 evt 位再播，否则两边各响一次会变成双响
	if (!netMode || netIsHostLocal) {
		audioPlay("item", 0.72f);
		itemSfxCounter++;						// 主机记一笔，快照里告诉客机「刚有人放道具了」
	}
	return true;
}
// ---------------------------------------------------------------------------
// 按空格：释放玩家手上的道具
// 返回：bool，true = 真的放出去了（没道具 / 不在对局中返回 false）
// ---------------------------------------------------------------------------
bool playerUseItem()
{
	if (gameState != GS_PLAYING) return false;
	if (!itemMode) return false;				// 经典模式没有道具可放
	return sideUseItem(0);
}
// AI 的道具使用：拿到之后缓 1.5 秒就放（AI 不会攒着，节奏上跟玩家差不多）
// 返回：bool，true = 这个 tick 放掉了一个
bool aiUseItemTick(float dt)
{
	if (netMode || !itemMode) return false;
	if (aiState.itemHeld == ITEM_NONE) return false;
	if (match.pickPhase > 0 || match.over || match.pointPause > 0.0f) return false;

	static float delay = 1.5f;
	delay -= dt;
	if (delay > 0.0f) return false;
	delay = 1.5f;
	return sideUseItem(1);
}
bool itemPickActive() { return match.pickPhase > 0; }
int  itemPickPhase()  { return match.pickPhase; }
int  itemPickTurn()   { return match.pickTurn; }
int  itemPickFirst()  { return match.pickFirst; }
int  itemPickBroken() { return match.pickBroken; }
int  itemPickZone()   { return match.pickZone; }
int  coinPhaseNow()   { return match.coinPhase; }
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
			// 后发球的人先选道具（用户定的规则）
			startItemPick(1 - match.coinServFirst);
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
float itemPickClock() { return match.pickClock; }
const char* itemHeldName() { return itemName(playerState.itemHeld); }
// 玩家身上还有没有道具效果、还能吃几个得分回合（HUD 显示剩余回合用）
int itemEffectTurnsLeft()
{
	int t = playerState.bigTurns;
	if (playerState.powerTurns > t) t = playerState.powerTurns;
	if (playerState.shrinkTurns > t) t = playerState.shrinkTurns;
	return (t > 0) ? t : 0;
}
// 某一边某一项道具效果还剩几个得分回合（HUD 显示用）
// 参数：side —— int，0 近端 / 1 远端；kind —— int，0 拍子变大 / 1 对手变小 / 2 力量
// 返回：int，剩几个得分回合（0 = 这一项没挂着）
int itemEffectTurns(int side, int kind)
{
	const PlayerState& s = (side == 1) ? aiState : playerState;
	if (kind == 0) return (s.bigTurns > 0) ? s.bigTurns : 0;
	if (kind == 1) return (s.shrinkTurns > 0) ? s.shrinkTurns : 0;
	return (s.powerTurns > 0) ? s.powerTurns : 0;
}
bool itemEffectHalf(int side, int kind)
{
	const PlayerState& s = (side == 1) ? aiState : playerState;
	if (kind == 0) return s.bigHalf;
	if (kind == 1) return s.shrinkHalf;
	return s.powerHalf;
}
// 自检入口：直接跳进选道具阶段（不开新局、不加分），用于出图核对三块板的位置
void matchDebugPick()
{
	match.coinPhase = 0;			// 自检直接看选道具，跳过猜球
	startItemPick(0);
}
// 自检入口：直接进「猜球」画面（开局那张）
void matchDebugCoin()
{
	startCoinToss();
}
// ---------------------------------------------------------------------------
// 联机客机专用：把主机算好的道具状态抄过来
// 参数：
//   held0/held1 —— int，近端 / 远端手上还没释放的道具编号（ITEM_NONE = 没有）
//   half0/half1 —— bool，这两件道具是不是「减半版」
//   pad0/pad1   —— float，两侧球拍倍率（1.0 原大 / 1.5 变大 / 0.5 变小）
//   pw0/pw1     —— float，两侧击球力度倍率（1.0 / 1.3）
// 说明：客机自己不跑 awardPoint / refreshItemEffects，效果的到期完全由主机算，
//       所以这里只负责「照抄 + 把拍子模型同步过去」，不参与回合计数。
// ---------------------------------------------------------------------------
void matchApplyNetItemState(int held0, int held1, bool half0, bool half1,
	float pad0, float pad1, float pw0, float pw1)
{
	playerState.itemHeld = held0;
	playerState.itemHalf = half0;
	playerState.paddleScale = (pad0 > 0.2f) ? pad0 : 1.0f;
	playerState.powerMul = (pw0 > 0.2f) ? pw0 : 1.0f;

	aiState.itemHeld = held1;
	aiState.itemHalf = half1;
	aiState.paddleScale = (pad1 > 0.2f) ? pad1 : 1.0f;
	aiState.powerMul = (pw1 > 0.2f) ? pw1 : 1.0f;

	applyPaddleScale(0);
	applyPaddleScale(1);
}
// ---------------------------------------------------------------------------
// 联机客机：抄主机算好的「道具效果还剩几个回合」
// 参数：b0/b1 —— int，0 侧 / 1 侧的拍子放大剩余回合（<=0 = 没有）
//       s0/s1 —— int，0 侧 / 1 侧的拍子被缩小剩余回合
//       p0/p1 —— int，0 侧 / 1 侧的击球力量 +30% 剩余回合
// 说明：右边那块状态面板直接读这三对字段，缺了它就只显示「有增益」而看不出还剩几分
// ---------------------------------------------------------------------------
void matchApplyNetItemTurns(int b0, int b1, int s0, int s1, int p0, int p1)
{
	playerState.bigTurns = (b0 > 0) ? b0 : 0;
	aiState.bigTurns = (b1 > 0) ? b1 : 0;
	playerState.shrinkTurns = (s0 > 0) ? s0 : 0;
	aiState.shrinkTurns = (s1 > 0) ? s1 : 0;
	playerState.powerTurns = (p0 > 0) ? p0 : 0;
	aiState.powerTurns = (p1 > 0) ? p1 : 0;
}
// 自检入口：直接发一个道具并立刻用掉（看拍子变大 / 变小的视觉效果）
void matchDebugGiveItem(int kind)
{
	playerState.itemHeld = kind;
	playerUseItem();
	applyPaddleScale(0);
	applyPaddleScale(1);
}
