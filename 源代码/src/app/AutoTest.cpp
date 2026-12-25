// ===========================================================================
// app/AutoTest.cpp —— 自动化自检（无键鼠注入，只给自检 / 出图 / 联机测试用）
//
// 从 main.cpp 拆出来的两大块：
//   1) autotestLobbyScript()      环境变量 LT_* 驱动的大厅联机脚本（host / guest / watch）
//   2) autotestAutoGameUpdate()   --auto-game 的自动发球 / 自动接球 / 自动走位 / 卡键复现
//
// 正常游玩时两段都不生效（LT_ROLE 未设置、autoGame == false），不进主循环逻辑。
// ===========================================================================
#include "AutoTest.h"
#include "Angel.h"
#include "../core/Globals.h"
#include "../core/Renderer.h"
#include "../game/Match.h"
#include "../game/Ball.h"
#include "../game/Appearance.h"
#include "../ui/Menu.h"
#include "../ui/Tutorial.h"
#include "../net/NetGame.h"
#include "../net/LanLobby.h"

#include <glm/glm.hpp>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <iostream>
// ---------------------------------------------------------------------------
// 自动联机大厅自检（LT_* 环境变量驱动；无键鼠注入，仅用真实大厅 API 驱动流程）
// 环境变量：LT_ROLE=host|guest|watch  LT_TARGET_NO=N  LT_RETURN_ROUND=N  LT_EXIT=秒  LT_TABLE=N
// ---------------------------------------------------------------------------
void autotestLobbyScript()
{
		// ---- 自动联机大厅自检（无键鼠注入，仅用真实大厅 API 驱动流程；由环境变量打开）----
		// LT_ROLE=host|guest|watch  LT_TARGET_NO=N  LT_RETURN_ROUND=N  LT_EXIT=秒  LT_TABLE=N
		if (getenv("LT_ROLE") != NULL) {
			static double ltStart = glfwGetTime();
			static bool ltWasMatch = false;
			static int ltMatches = 0;
			static double ltNextTry = 0.0;
			static double ltAcceptAt = -1.0;
			static double ltReturnAt = -1.0;
			static double ltWatchLog = 0.0;
			static bool ltInited = false;
			double ltInviteAt = 0.0;
			if (const char* ia = getenv("LT_INVITE_AT")) ltInviteAt = atof(ia);
			if (!ltInited) {
				ltInited = true;
				if (const char* nn = getenv("LT_NICK")) lanLobbySetNickname(nn);
				if (const char* av = getenv("LT_AVATAR")) {
					int a = atoi(av);
					if (a >= 0 && a < 8) lookLocal.avatar = a;
				}
			}
			double ltNow = glfwGetTime() - ltStart;
			static bool ltOpenedPanel = false;
			if (getenv("LT_OPEN_PANEL") && !ltOpenedPanel && gameState == GS_HALL && lanLobbyActive()
				&& !menuPageOpen() && ltNow > 1.5) {
				ltOpenedPanel = true;
				int pt = 2;
				if (const char* tb = getenv("LT_TABLE")) pt = atoi(tb);
				menuOpenForTable(pt);
			}
			const char* ltRole = getenv("LT_ROLE");
			static bool ltShotDone = false;
			if (const char* sp = getenv("LT_SHOT")) {
				double shotAt = 3.0;
				if (const char* sa = getenv("LT_SHOT_AT")) shotAt = atof(sa);
				if (!ltShotDone && ltNow >= shotAt) {
					ltShotDone = true;
					saveScreenshotBMP(sp, WIDTH, HEIGHT);
					std::cout << "[LT] shot saved: " << sp << std::endl;
				}
			}
			// 自检：道具卡片选道具阶段替本机点一张卡（LT_PICK=0/1/2）
			if (const char* lp = getenv("LT_PICK")) {
				static bool ltPickDone = false;
				if (!ltPickDone && match.pickPhase == 1 && ltNow > 0.5 && match.pickTurn == 0) {
					ltPickDone = true;
					int z = atoi(lp);
					itemPickChoose(0, z);
				}
			}

			if (const char* ex = getenv("LT_EXIT")) {
				double lim = atof(ex);
				if (lim > 0.0 && ltNow >= lim) glfwSetWindowShouldClose(gWindow, 1);
			}

			if (netInMatch()) {
				if (!ltWasMatch) {
					ltWasMatch = true;
					ltMatches++;
					ltNextTry = 0.0;
					std::cout << "[LT] match start #" << ltMatches
						<< " matchId=" << netMatchId() << " host=" << (netIsMatchHost() ? 1 : 0)
						<< " room=" << lanLobbyRoomCount() << std::endl;
				}
				else if (ltReturnAt < 0.0 && ltRole != NULL && strcmp(ltRole, "watch") != 0) {
					const char* rr = getenv("LT_RETURN_ROUND");
					int wantRound = (rr != NULL) ? atoi(rr) : 0;
					if (wantRound == ltMatches) ltReturnAt = ltNow + 4.5;
				}
				if (ltReturnAt > 0.0 && ltNow >= ltReturnAt) {
					ltReturnAt = -1.0;
					std::cout << "[LT] call lanLobbyReturnToHall at t=" << ltNow << std::endl;
					lanLobbyReturnToHall();
					ltNextTry = ltNow + 3.0;
				}
			}
			else if (ltWasMatch) {
				ltWasMatch = false;
				ltReturnAt = -1.0;
				std::cout << "[LT] back to hall state=" << (int)gameState << " netInMatch=" << (netInMatch() ? 1 : 0)
					<< " lobbyActive=" << (lanLobbyActive() ? 1 : 0) << " room=" << lanLobbyRoomCount()
					<< " peers=" << lanLobbyPeerCount() << std::endl;
			}

			if (ltRole != NULL && strcmp(ltRole, "host") == 0) {
				if (gameState == GS_HALL && lanLobbyActive() && !netInMatch() && !lanLobbyConnecting()
					&& lanLobbyMyInviteTable() < 0 && ltMatches < 2 && ltNow >= ltNextTry && ltNow >= ltInviteAt) {
					int targetNo = 2;
					if (const char* tn = getenv("LT_TARGET_NO")) targetNo = atoi(tn);
					bool pub = (getenv("LT_PUBLIC") != NULL);
					uint32_t targetId = 0;
					bool anyIdle = false;
					for (int i = 0; i < 5; i++) {
						uint32_t pid = 0;
						glm::vec3 pos(0.0f), body(0.0f);
						float yaw = 0.0f;
						bool busy = false, ai = false;
						int bt = -1;
						if (!lanLobbyPeerAt(i, pid, pos, yaw, body, busy, bt, ai)) break;
						if (busy) continue;
						anyIdle = true;
						if (!pub && (targetNo <= 0 || lanLobbyPlayerNo(pid) == targetNo)) { targetId = pid; break; }
					}
					if (pub) targetId = 0;		// 公开邀请：不指定任何人，谁先接受谁打
					if (pub ? anyIdle : (targetId != 0)) {
						int table = 2;
						if (const char* tb = getenv("LT_TABLE")) table = atoi(tb);
						bool item = (ltMatches >= 1);
						int bo = (ltMatches >= 1) ? 5 : 3;
						if (lanLobbyInvite(table, targetId, item, bo)) {
							std::cout << "[LT] host invited " << (pub ? "ANY(public)" : "target")
								<< (pub ? "" : (" p" + std::to_string(targetNo)).c_str())
								<< " table=" << table
								<< " item=" << (item ? 1 : 0) << " bo=" << bo << " t=" << ltNow << std::endl;
							ltNextTry = ltNow + 2.0;
						}
						else {
							ltNextTry = ltNow + 0.5;
						}
					}
				}
			}
			else if (ltRole != NULL && strcmp(ltRole, "guest") == 0) {
				uint32_t incFrom = 0;
				int incTable = -1;
				bool incItem = false;
				int incBo = 3;
				if (gameState == GS_HALL && lanLobbyActive() && !netInMatch()
					&& lanLobbyIncomingInvite(&incFrom, &incTable, &incItem, &incBo)) {
					if (ltAcceptAt < 0.0) {
						ltAcceptAt = ltNow + 0.6;
						std::cout << "[LT] guest sees invite from p" << lanLobbyPlayerNo(incFrom)
							<< " nick=" << lanLobbyPeerNickname(incFrom)
							<< " avatar=" << lanLobbyPeerAvatar(incFrom)
							<< " table=" << incTable << " item=" << (incItem ? 1 : 0) << " bo=" << incBo << std::endl;
					}
					else if (ltNow >= ltAcceptAt) {
						ltAcceptAt = -1.0;
						bool ok = (getenv("LT_ACCEPT_FROM") != NULL)
							? lanLobbyAcceptFrom(incFrom, -1) : lanLobbyAccept(-1);
						std::cout << "[LT] guest accept=" << (ok ? 1 : 0) << " publicWait=" << (lanLobbyPublicWait() ? 1 : 0)
							<< " t=" << ltNow << std::endl;
					}
				}
				else {
					ltAcceptAt = -1.0;
				}
			}
			else if (ltRole != NULL && strcmp(ltRole, "watch") == 0) {
				if (ltNow >= ltWatchLog) {
					ltWatchLog = ltNow + 2.0;
					uint32_t a = 0, b = 0;
					int tb = -1;
					bool am = lanLobbyActiveMatch(a, b, tb);
					uint32_t inf = 0, tgt = 0;
					int itb = -1;
					bool ai2 = lanLobbyActiveInvite(inf, itb, tgt);
					std::cout << "[LT] watch t=" << ltNow << " state=" << (int)gameState
						<< " room=" << lanLobbyRoomCount() << " peers=" << lanLobbyPeerCount()
						<< " activeMatch=" << (am ? 1 : 0) << (am ? (" table=" + std::to_string(tb)).c_str() : "")
						<< " activeInv=" << (ai2 ? 1 : 0) << std::endl;
				}
			}
		}
}

// ---------------------------------------------------------------------------
// 自检：自动发球 + 自动接球 + 自动走位 + 卡键复现（--auto-game 时每帧调用）
// 参数：dt —— float，本帧时间（秒）；testMove —— bool，true = 跑「Shift 卡键 → 清键 → 能走」自检
// ---------------------------------------------------------------------------
static int autoPlayerHits = 0;		// 自检统计：玩家成功挥拍次数（autotestPlayerHits() 读）

void autotestAutoGameUpdate(float dt, bool testMove)
{
	static float autoServeDelay = 0.6f;

		// ---- 自检：自动发球 + 自动接球（走的是同一套 tryHitAt 接口）----
		if (autoGame && gameState == GS_PLAYING && !pauseActive()) {
			// 自检：道具赛轮到玩家侧选卡时自动拿第一张还空着的卡（AI 侧由 MatchItems 自己延迟后选），
			// 不然 --auto-game --item-mode 会停在选卡界面等真人点
			if (itemPickPhase() == 1 && itemPickTurn() == 0) {
				for (int z = 0; z < 3; z++) {
					if (itemPickZoneOwner(z) < 0) { itemPickChoose(0, z); break; }
				}
			}
			// 自检：手上有道具就立刻放掉，用来验证「效果管 2 个得分回合」
			if (itemPickPhase() == 0 && itemHeldName()[0] != '\0') playerUseItem();
			if (match.serveSide == 0 && !ball.active && match.pointPause <= 0.0f && !noAutoServe) {
				autoServeDelay -= dt;
				if (autoServeDelay <= 0.0f) {
					// 教程第 2 步要求三个落点各发一球：自检把落点依次切到左 / 中 / 右（等同按 J / K / L），
					// 走真实按键同一条路（tutorialServeZone + sideServe），教程才能记下这一球是哪个落点
					static int autoServeZone = 0;
					int az = autoServeZone % 3;
					tutorialServeZone(az);
					sideServe(0, az);
					autoServeZone++;
					autoServeDelay = 0.6f;
				}
			}
			// 自检专用：教程里球被冻住（第 4 步接球练习 / 第 6 步实战），
			// 下面那段走位会把人带到球边；这里等「站到位、球在判定框里」再按 J / K / L。
			// 第 4 步要求 J（左）/ K（中）/ L（右）各打一次，就轮着按
			//（用独立计数器，靠帧号取模会和冻结周期锁相，永远只按到同一个）
			if (tutorialActive() && tutorialFreezeBall) {
				static int tutKeySeq = 0;
				static const int tutZones[3] = { 0, 1, 2 };	// J 打左 / K 打中 / L 打右
				bool nearBall = ballInReach(0, ball.pos, 0, 1.0f)
					|| ballInReach(0, ball.pos, 1, 1.0f)
					|| ballInReach(0, ball.pos, 2, 1.0f);
				if (playerState.swing <= 0.0f && frameCount > 0 && (frameCount % 10) == 0 && nearBall) {
					int z = tutZones[tutKeySeq % 3];
					if (!tutorialHitZone(z)) {			// false = 到位记账了，接着真挥拍
						sideSwingAuto(0, z);
						tutKeySeq++;
					}
				}
			}

			// 自检专用：按球的高度挑动作，球进盒就按（走的是同一套 tryHitAt 接口）
			// 球被教程冻住的时候不许走这条路：否则会绕开 tutorialKey，球也飞不出去
			// 自检专用：按球的高度挑动作，球进盒就按（走的是同一套 tryHitAt 接口）
			// 第 4 步是「球停着等玩家按键」，那一拍必须交给 tutorialKey 那条路，
			// 这里插一脚会把球在 freeze 之前就抽回去；第 6 步实战已经不停球了，照常要打
			if (!tutorialAwaitingHit() && ball.active && ball.lastHitter == 1 && ball.bouncedOn[0]
				&& playerState.swing <= 0.0f) {
				int act = (ball.pos.y > 1.30f) ? 2 : ((ball.pos.y < 0.90f) ? 0 : 1);
				if (ballInReach(0, ball.pos, act)) {

					sideSwingAuto(0, 1);			// 等同按 K 打中间：动作由比赛按球高自动选
					autoPlayerHits++;
				}
			}

			// 自检专用：让玩家按正常速度横向走到球的位置附近，模拟真人站位
			// （自动模式下没人按键，不这样跑就没法验证「拍面附近才接得住」）
			// 教程实战里只在球被冻住之后才走：不然会在球还在飞的时候提前贴上去，
			// 冻结判定就被带到球网附近，出图看着像「球停在桌子中间够不着」
			if (!testMove && !tutorialLockMove() && (!tutorialActive() || tutorialFreezeBall)
				&& ball.active && ball.lastHitter == 1) {
				float step = PLAYER_SPEED * dt;
				float dx = ball.pos.x - playerState.pos.x;
				if (dx > step) dx = step;
				if (dx < -step) dx = -step;
				playerState.pos.x += dx;

				// 前后也跟一下：让拍面大致停在球的 z 上（拍面在身前约 0.42 米）
				float dz = (ball.pos.z + 0.42f) - playerState.pos.z;
				if (dz > step) dz = step;
				if (dz < -step) dz = -step;
				playerState.pos.z += dz;
				if (playerState.pos.z < 0.95f) playerState.pos.z = 0.95f;	// 与 Match.cpp 的 PLAYER_Z_MIN 一致
				if (playerState.pos.z > 6.00f) playerState.pos.z = 6.00f;	// 与 Match.cpp 的 PLAYER_Z_MAX 一致
				// ★自检模式直接改坐标，必须自己补一次球桌碰撞，
				//   否则球一靠近球网，这里就把人挪到球台里面去了
				playerState.pos = resolveTableCollision(playerState.pos);
			}

			// 自检：复现并验证「联机中途退出 → 回菜单 → 进人机，人走不动」
			// 第 1 段：把 Shift 人为按死（模拟窗口失焦收不到 RELEASE），按住 D 不该能动
			// 第 2 段：清一次按键（就是回菜单时做的清理），再按住 D，人应该能走
			if (testMove) {
				static int tmPhase = 0, tmFrame = 0;
				static float tmX = 0.0f;
				if (tmPhase == 0) {
					keyDown[GLFW_KEY_LEFT_SHIFT] = true;
					keyDown[GLFW_KEY_D] = true;
					tmX = playerState.pos.x;
					std::cout << "[自检] Shift 卡住，按住 D 走 40 帧，起始 x=" << tmX << std::endl;
					tmPhase = 1; tmFrame = 0;
				}
				else if (tmPhase == 1) {
					if (++tmFrame >= 40) {
						std::cout << "[自检] 卡键状态 40 帧后 x=" << playerState.pos.x
							<< "（没变 = 被 Shift 锁死，这就是那个 bug）" << std::endl;
						for (int i = 0; i < 512; ++i) keyDown[i] = false;			// 回到菜单时做的那一步清理
						keyDown[GLFW_KEY_D] = true;
						tmX = playerState.pos.x;
						tmPhase = 2; tmFrame = 0;
					}
				}
				else if (tmPhase == 2) {
					if (++tmFrame >= 40) {
						std::cout << "[自检] 清键后再走 40 帧 x=" << playerState.pos.x
							<< "（比 " << tmX << " 大 = 人能动，修好了）" << std::endl;
						tmPhase = 3;
					}
				}
			}
		}
}

int autotestPlayerHits()
{
	return autoPlayerHits;
}
