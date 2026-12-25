// ===========================================================================
// net/NetGame.cpp —— 联机上层：会话生命周期与共享状态（方案 A：主机权威 + 本地球物理模拟 + 事件校验）
//
// 原 net/NetGame.cpp（约 2500 行）已按职责拆到同目录：
//   net/NetGameRoom.cpp  远程服务器房间与大厅桥接（建房/进房、成员表与轮换、大厅包、开局入口）
//   net/NetGameSync.cpp  对局同步（输入上送/解码、快照发送与应用、客机本地球模拟、重赛、bot、netStep）
//   net/NetGameScan.cpp  网络发现与诊断（本机 IPv4、局域网找房扫描、远程房间列表）
//   net/NetGameInternal.h 共享状态 extern 声明与跨文件内部函数原型
// 本文件保留：全部共享状态的定义、netSupport、建/关会话、局域网直连、基础查询、每帧 netPoll、netIPHint。
// 对外接口仍由 net/NetGame.h 声明。
//
// 职责划分：
//   主机（host，0 号位）：跑比分/规则/发球击球判定，固定 120Hz 推进 matchUpdate；
//                         每帧把世界快照、最近一次击球事件和球状态哈希发给客机。
//   客机（client，1+ 号位）：自己的操作照常发给主机；球用主机下发的击球事件与
//                         初速度在本机跑同一套 ballStep（120Hz），不每帧抄球坐标；
//                         自己的走位本地预测，快照只在大偏差/重置时拉回。
//   纠偏：快照里的球状态哈希与客机本地不一致时，才用主机球状态覆盖一次。
// ===========================================================================
#include "NetGame.h"
#include "NetNull.h"

#ifndef NET_DISABLED
// 先上 Windows 网络栈：换适配器信息要 GetAdaptersAddresses，它要求 winsock2.h 在 windows.h 之前
#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
#include <iphlpapi.h>
#include <cstdlib>
#endif

#include "NetGameInternal.h"

#ifndef NET_DISABLED
#include "NetUdp.h"
#include "NetTcp.h"		// 服务器联机（中继 + 房间号）：ngrok 转发 TCP 用得上
#endif

#include "Angel.h"
#include "../core/Globals.h"
#include "../game/Match.h"
#include "../game/Ball.h"
#include "../game/Appearance.h"
#include "../world/Person.h"
#include "../world/Scoreboard.h"
#include "../audio/Audio.h"

#include <deque>
#include <vector>
#include <cstdio>
#include <cstring>
#include <cmath>
#include <iostream>

#ifndef NET_DISABLED
#include <winsock2.h>
#include <ws2tcpip.h>
#include <iphlpapi.h>			// GetAdaptersAddresses：枚举网卡取本机 IPv4（比解析主机名可靠）
#include <cstdlib>
#endif

// ---------------------------------------------------------------------------
// 会话与角色
// ---------------------------------------------------------------------------
NetNull gNull;
INetSession* gNet = &gNull;
int  gLocalSide = 0;
bool gIsHost = false;
bool gInMatch = false;

// ---------------------------------------------------------------------------
// 多人房间：座位、角色、排队
//
// 座位号（slot）是「谁」：0 固定是房主，1~3 是后来的人，人走了座位空出来。
// 球台侧（side）是「在哪」：0 近端 / 1 远端。
// 这两个不是一回事 —— 2 号位可能坐近端，也可能坐远端，全看谁赢了谁下场。
// 只有主机能裁决「谁上谁下」，客机收到成员表照抄。
// ---------------------------------------------------------------------------
int  gMySlot = -1;						// 我坐几号位
int  gPlaySide[2] = { 0, 1 };			// 场上两个座位号（近端、远端）
int  gMyPlaySide = -1;					// 我在球台哪一侧；-1 = 在椅子上看
bool gAmPlaying = false;					// 我是不是在场上
uint8_t gBo = 2;							// 赛制：1 一局 / 2 三局两胜 / 3 五局三胜
uint8_t gPhase = NET_ROOM_WAIT;			// 房间阶段
int  gBench[NET_MAX_MEMBERS];			// 排队上场的座位号（队首在 [0]）
int  gBenchCount = 0;
NetMemberInfo gRoomMem[NET_MAX_MEMBERS];	// 成员表（主机自己生成，客机从 ROOM 包抄）
int  gRoomCount = 0;
uint8_t gMemberLook[NET_MAX_MEMBERS][8];	// 每个人的外观，主机收集后广播
bool gMemberLookOk[NET_MAX_MEMBERS] = { false, false, false, false, false, false };
float gRotateT = 0.0f;					// 一场打完后的轮换倒计时
bool gOverHandled = false;				// 这个「整场结束」是否已经处理过轮换

// ---------------------------------------------------------------------------
// 赛末「再来一局」的商量状态
//
// 为什么要这么麻烦：两边各跑各的世界，一方自己 matchStart() 只会让本方重开，
// 对面还停在结算画面 —— 于是这个人在打新局、那个人在看旧比分，永远对不上。
// 所以改成「一问一答」：
//   NR_NONE ──按 Enter──▶ NR_WAIT（发了 ASK，等对面点头）
//   NR_NONE ──收到 ASK──▶ NR_ASK （对面想打，等我回答）
//   NR_WAIT ──收到 ASK──▶ 两边都想打，直接当同意（省一次握手）
//   NR_ASK  ──按 Y────▶ 发 YES + 两边同时 netBeginMatchNow()
//   NR_ASK  ──按 N────▶ 发 NO，回到 NR_NONE（谁都不重开）
//   对方在 NR_WAIT 期间退出 → BYE → NR_GONE，直接回主菜单，不留死画面
// ---------------------------------------------------------------------------
int   gRematch = NR_NONE;
float gRematchT = 0.0f;		// 提示条已经显示了多久（秒）
bool  gPeerGone = false;		// 对方中途/赛末离开，等主循环处理

// 自检用（--rematch）：跑到一半假装比赛结束，再把「提议 → 同意」走一遍，
// 验证两边都真的重开。平时是 false，一点逻辑都不走。
bool  gRematchBot = false;
float gRematchBotT = 0.0f;
int   gStartCount = 0;		// 这是本次会话第几次开局（日志里看得清）

// ---------------------------------------------------------------------------
// 客机：待发送的按键队列 + 帧号
// ---------------------------------------------------------------------------
std::deque<uint8_t> gServeQ;			// 1..3
std::deque<uint8_t> gSwingQ;			// 1..9
uint32_t gClientFrame = 0;			// 客机自己的帧号（每个包都带）
// 主机已经执行到「每个座位」的第几帧：多人房里得一个座位记一个，不然会互相踩
uint32_t gSlotTick[NET_MAX_MEMBERS] = { 0, 0, 0, 0, 0, 0 };
// 球馆模式（进入球馆大厅后才开打）：不跑旧的「输家下场、排队轮换」，打完由玩家选择回球馆
bool gLobbyMode = false;
// 本场对局的物理主机座位号（远程大厅里任意两人开打，物理主机不一定是房主 0 号位）
bool gMatchHost = false;
uint32_t gMatchId = 0;				// 本场对局编号（丢弃上一场残留快照）
int gMatchOpponentSlot = -1;			// 远程大厅：对手坐几号位
// 局域网大厅从球台设置里带过来的本场配置
bool gLanCfgItem = false;
int  gLanCfgBo = 3;
uint32_t gLanCfgMatchId = 0;

// ---------------------------------------------------------------------------
// 主机：固定步长累加器 + 快照事件
// ---------------------------------------------------------------------------
double gAccum = 0.0;					// 攒下来的时间（秒）
float  gPrevHitter = -1.0f;			// 上一帧的击球者（用来判「刚击球」）
// 对面最近一次报上来的外观（8 字节包），开局时清成全 0xFF 表示「还没收到」
uint8_t gRemoteLook[8] = { 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF };
bool   gPrevBounce[2] = { false, false };
int    gPrevScoreP = 0, gPrevScoreAI = 0;
int    gPrevItemSfx = 0;				// 上一帧的道具音效计数（每局开局同步一次，别把上一局的带进来）
uint32_t gSnapTick = 0;

// ---------------------------------------------------------------------------
// 方案 A：主机固定物理 tick + 击球事件；客机本地球模拟 + 自己走位预测
// ---------------------------------------------------------------------------
uint32_t gHostTick = 0;				// 主机固定 120Hz 物理 tick（快照 tick 就是它）
BallLaunchRecord gPendingLaunch;		// 最近一次击球/发球事件（随每份快照重复携带）
uint32_t gPendingLaunchTick = 0;		// 那一拍发生在主机的第几个 tick

uint32_t gClientLaunchSeq = 0;		// 客机已收到的最新击球事件序号
uint32_t gClientBallTick = 0;		// 客机本地模拟推进到主机的第几个 tick
uint32_t gClientLastSnapTick = 0;	// 已应用的最新快照 tick（丢弃乱序旧包）
bool     gClientBallSimOn = false;	// 客机当前是否在本地跑 ballStep
uint32_t gClientBallCorrections = 0;	// 哈希对不上 / 追不上而纠偏的次数
uint32_t gClientBallSteps = 0;		// 客机本地推进的 tick 数（自检日志）
uint32_t gClientOwnSnaps = 0;		// 客机自己走位被主机硬拉回次数（自检日志）
float    gClientMoveAccum = 0.0f;	// 客机本地走位预测的固定步长累加器
int      gClientLastMx = 0;			// 这一帧客机自己的方向键（用于本地预测）
int      gClientLastMz = 0;
bool     gClientPrevHeld = false;	// 上一份快照里球是否在手里（检测下一球重置）

// 自检
bool gBot = false;
bool gQuit = false;
int  gAutoExitFrames = 0;
int  gSnapCount = 0;

// ---------------------------------------------------------------------------
// 局域网大厅（NetUdp）专用的输入队列
// 为什么单独一队：客机每显示帧发一份按键（60 份/秒），主机每 1/120 秒跑一个物理 tick；
// 把按键先排进队列，每个 tick 取一份（队列空就沿用上一份方向），
// 这样两边帧率不一样（一台 60 帧、一台 144 帧）时人物速度也一致。
// ---------------------------------------------------------------------------
bool gLanSession = false;			// 当前会话是不是大厅开的
int  gLanTable = -1;					// 主机侧：约好的桌号
std::deque<NetInput> gUdpInQ;		// 客机发来、还没被 tick 消费的按键
NetInput gUdpLastIn;					// 最近一份按键（队列空了沿用它的方向）
bool gUdpHasLastIn = false;

// ---------------------------------------------------------------------------
// 编译期是否带联机
// ---------------------------------------------------------------------------
bool netSupport()
{
#ifdef NET_DISABLED
	return false;
#else
	return true;
#endif
}

// ---------------------------------------------------------------------------
// 建 / 关 会话
// ---------------------------------------------------------------------------
bool netBeginHost()
{
#ifndef NET_DISABLED
	netShutdown();
	NetUdp* s = new NetUdp();
	if (!s->startHost()) {
		std::cout << "[联机] 建房间失败：" << s->lastError() << std::endl;
		delete s;
		return false;
	}
	gNet = s;
	gIsHost = true;
	netHostAuthority = true;			// 局域网直连：本机也跑规则
	gLocalSide = 0;
	scanEarOpen();						// 顺手挂上「局域网发现」的耳朵，别人一扫就能看见我
	std::cout << "[联机] 房间已开，等待对手加入（端口 " << (int)NET_PORT << "）" << std::endl;
	printLocalIPs();
	return true;
#else
	return false;
#endif
}

bool netBeginJoin(const char* ip)
{
#ifndef NET_DISABLED
	netShutdown();
	NetUdp* s = new NetUdp();
	if (!s->startJoin(ip)) {
		std::cout << "[联机] 加入失败：" << s->lastError() << std::endl;
		delete s;
		return false;
	}
	gNet = s;
	gIsHost = false;
	netHostAuthority = true;			// 局域网直连锁步：两边各自跑同一份规则
	gLocalSide = 1;
	std::cout << "[联机] 正在连接 " << ip << ":" << (int)NET_PORT << " …" << std::endl;
	return true;
#else
	return false;
#endif
}

void netShutdown()
{
	scanSocketsClose();				// 扫描/应答用的 socket 一并收掉
	gLanSession = false;
	gLanTable = -1;
	gUdpInQ.clear();
	gUdpHasLastIn = false;
	if (gInMatch) {
		matchSetNetMode(false, 0, false);
		gInMatch = false;
	}
	if (gNet != &gNull) {
		gNet->close();
		delete gNet;
		gNet = &gNull;
	}
	gServeQ.clear();
	gSwingQ.clear();
	gIsHost = false;
	gLobbyMode = false;
	gMatchHost = false;
	gMatchId = 0;
	gMatchOpponentSlot = -1;
	netHostAuthority = false;
	gRematch = NR_NONE;
	gRematchT = 0.0f;
	gPeerGone = false;
}

// ---------------------------------------------------------------------------
// 局域网大厅：主机 / 客机会话（NetUdp，走 45678 端口）
// ---------------------------------------------------------------------------
bool netLanHost(int table)
{
#ifndef NET_DISABLED
	netShutdown();
	if (table < 0 || table > 7) table = 0;
	NetUdp* s = new NetUdp();
	if (!s->startHost(table)) {
		std::cout << "[联机] 大厅开局（主机）失败：" << s->lastError() << std::endl;
		delete s;
		return false;
	}
	gNet = s;
	gIsHost = true;
	netHostAuthority = true;
	gLocalSide = 0;
	gMySlot = 0;
	gPlaySide[0] = 0;
	gPlaySide[1] = 1;
	gMyPlaySide = 0;
	gAmPlaying = true;
	gBo = (uint8_t)((gLanCfgBo == 1 || gLanCfgBo == 3 || gLanCfgBo == 5 || gLanCfgBo == 7) ? gLanCfgBo : 3);
	itemMode = gLanCfgItem;
	matchBestOf = (int)gBo;
	gMatchHost = true;
	gMatchId = gLanCfgMatchId;
	gMatchOpponentSlot = -1;
	gLobbyMode = true;
	gLanSession = true;
	gLanTable = table;
	std::cout << "[联机] 大厅主机已在 " << table << " 号台就位，等对方连进来（端口 " << (int)NET_PORT << "）" << std::endl;
	return true;
#else
	(void)table;
	return false;
#endif
}

bool netLanJoin(const char* ip)
{
#ifndef NET_DISABLED
	netShutdown();
	NetUdp* s = new NetUdp();
	if (!s->startJoin(ip)) {
		std::cout << "[联机] 大厅开局（客机）失败：" << s->lastError() << std::endl;
		delete s;
		return false;
	}
	gNet = s;
	gIsHost = false;
	netHostAuthority = true;
	gLocalSide = 1;
	gMySlot = 1;
	gPlaySide[0] = 0;
	gPlaySide[1] = 1;
	gMyPlaySide = 1;
	gAmPlaying = true;
	gBo = (uint8_t)((gLanCfgBo == 1 || gLanCfgBo == 3 || gLanCfgBo == 5 || gLanCfgBo == 7) ? gLanCfgBo : 3);
	itemMode = gLanCfgItem;
	matchBestOf = (int)gBo;
	gMatchHost = false;
	gMatchId = gLanCfgMatchId;
	gMatchOpponentSlot = -1;
	gLobbyMode = true;
	gLanSession = true;
	gLanTable = -1;
	std::cout << "[联机] 大厅客机正在连接主机 " << ip << ":" << (int)NET_PORT << " …" << std::endl;
	return true;
#else
	(void)ip;
	return false;
#endif
}

bool netLanMode()
{
	return gLanSession;
}

int netLanReadyTable()
{
#ifdef NET_DISABLED
	return -1;
#else
	if (!gLanSession || gInMatch) return -1;
	NetUdp* u = dynamic_cast<NetUdp*>(gNet);
	if (u == NULL || !u->ready()) return -1;
	int t = gIsHost ? u->hostTable() : u->peerTable();
	return (t >= 0 && t <= 7) ? t : -1;
#endif
}


bool netInMatch() { return gInMatch; }

// ---------------------------------------------------------------------------
// 每帧轮询（菜单里也要调，握手靠它）
// 参数：dt —— float，本帧经过的秒数（只用来给「等对方回应」的提示条计时）
// ---------------------------------------------------------------------------
void netPoll(float dt)
{
	if (dt < 0.0f) dt = 0.0f;
	if (dt > 0.25f) dt = 0.25f;		// 掉帧/暂停的极端情况下别一下跳过去
	gNet->update();

	// 局域网发现：建房的一侧回「我这有房」，找房的一侧把答复收进列表
	scanEarPump();
	netScanPump();

#ifndef NET_DISABLED
	// ---- 多人房间：成员表、座位、谁上谁下 ----
	{
		NetTcp* t = dynamic_cast<NetTcp*>(gNet);
		if (t != NULL) {
			// 客机：服务器 S_JOINED 告诉我们坐几号位
			if (gMySlot < 0 && t->mySlotId() >= 0)
				gMySlot = t->mySlotId();

			// 球馆大厅模式：谁在哪张台、怎么配对由 LanLobby 的球台邀请决定；
			// 旧的「主机排座 / 输家下场 / 排队轮换」一律停用，房间人数直接看连接层。
			if (gLobbyMode) {
				NetRoomPkt rp;
				while (t->pollRoom(rp)) {}
			}
			else {
			// 收到主机广播的成员表（客机/观战者）
			NetRoomPkt rp;
			while (t->pollRoom(rp)) {
				gBo = (rp.bo == 1 || rp.bo == 3 || rp.bo == 5 || rp.bo == 7) ? rp.bo : gBo;
				gPhase = rp.phase;
				// 模式跟房主走：客机进来就把自己的模式对齐，菜单/对局/HUD 都读这个值
				if (!gIsHost) itemMode = (rp.itemMode != 0);
				gPlaySide[0] = (rp.playing[0] < NET_MAX_MEMBERS) ? rp.playing[0] : -1;
				gPlaySide[1] = (rp.playing[1] < NET_MAX_MEMBERS) ? rp.playing[1] : -1;
				gRoomCount = rp.count;
				if (gRoomCount > NET_MAX_MEMBERS) gRoomCount = NET_MAX_MEMBERS;
				memcpy(gRoomMem, rp.m, sizeof(gRoomMem));
				syncLocalRole();
				if (gInMatch) {
					// 场上换人了：相机得跟着换边（观战则交给观战相机）
					matchSetNetMode(true, gMyPlaySide, gMatchHost);
				}
			}

			// 房主：谁进来/谁走了 → 重排座位、重新广播
			// （成员的「在座」由服务器告诉我们，角色由我们裁决）
			if (gIsHost) {
				static bool lastPresent[NET_MAX_MEMBERS] = { false, false, false, false, false, false };
				bool changed = false;
				for (int s = 0; s < NET_MAX_MEMBERS; s++) {
					bool now = t->memberPresent(s);
					if (now != lastPresent[s]) { lastPresent[s] = now; changed = true; }
				}
				if (changed) {
					hostRebuildSeats();
					hostBroadcastRoom();
					std::cout << "[联机] 房间人数变化，现在 " << t->memberCount() << " 人"
						<< "（场上 " << gPlaySide[0] << " vs " << gPlaySide[1] << "）" << std::endl;
				}
			}
			}
		}
	}
#endif

	// ---- 对方走了：别让剩下的人对着一个不再更新的画面 ----
	// 两条路都会走到这里：
	//   1) 对方正常退出（按 Esc / 关窗），会发一个 BYE，statusCode 从 2 掉回 0
	//   2) 对方 Alt+F4 / 进程被杀 / 网线掉了，一个包都发不出来 → 靠心跳超时（peerAlive）
	// 这里只举手，真正「关会话 + 回主菜单 + 弹提示」由主循环做（它才知道菜单怎么开）。
	if (gInMatch && (gNet->statusCode() != 2 || !gNet->peerAlive())) {
		gInMatch = false;
		gRematch = NR_NONE;
		gPeerGone = true;
		std::cout << "[联机] 对方已离开房间" << std::endl;
		return;
	}
	// 远程多人大厅：对手那一位已经不在房间里了（中继只发 PEER_LEFT，不断开总连接）
	if (gInMatch && gLobbyMode && gMatchOpponentSlot >= 0) {
		NetTcp* t = dynamic_cast<NetTcp*>(gNet);
		if (t != NULL && t->statusCode() == 2 && !t->slotPresent(gMatchOpponentSlot)) {
			gInMatch = false;
			gRematch = NR_NONE;
			gPeerGone = true;
			std::cout << "[联机] 对局对手已离开房间" << std::endl;
			return;
		}
	}

	if (!gLobbyMode && !gInMatch && gNet->polledBegin()) {
		netBeginMatchNow();
	}

	// ---- 赛末重赛的商量（球馆模式回球台重新设模式，不走旧的整房重赛）----
	uint8_t code = 0;
	while (!gLobbyMode && gNet->pollRematch(code)) {
		switch (code) {
		case NET_REMATCH_ASK:
			if (gRematch == NR_WAIT) {
				// 两个人几乎同时按了 Enter：不用再问一遍，直接开
				gNet->sendRematch(NET_REMATCH_YES);
				gRematch = NR_NONE;
				gRematchT = 0.0f;
				netBeginMatchNow();
				audioPlay("round", 0.8f);
				std::cout << "[联机] 对方也想再来一局，直接重开" << std::endl;
			}
			else if (gRematch == NR_NONE || gRematch == NR_DECLINED) {
				gRematch = NR_ASK;
				gRematchT = 0.0f;
				audioPlay("bounce", 0.6f);
				std::cout << "[联机] 对方请求再来一局（Y 同意 / N 拒绝）" << std::endl;
			}
			break;

		case NET_REMATCH_YES:
			if (gRematch == NR_WAIT) {
				gRematch = NR_NONE;
				gRematchT = 0.0f;
				netBeginMatchNow();			// 两边在同一处重开，世界才一致
				audioPlay("round", 0.8f);
				std::cout << "[联机] 对方同意了，重开一局" << std::endl;
			}
			break;

		case NET_REMATCH_NO:
			if (gRematch == NR_WAIT || gRematch == NR_ASK) {
				gRematch = NR_DECLINED;
				gRematchT = 0.0f;
				std::cout << "[联机] 对方不打算继续比赛" << std::endl;
			}
			break;

		default:
			break;
		}
	}

	// 拒绝提示只挂 3 秒，之后恢复成「按 Enter 再来一局」
	if (gRematch == NR_DECLINED) {
		gRematchT += dt;
		if (gRematchT > 3.0f) { gRematch = NR_NONE; gRematchT = 0.0f; }
	}

	// 我发了请求、对面一直没回：20 秒后自动取消，别把人卡在这个画面
	if (gRematch == NR_WAIT) {
		gRematchT += dt;
		if (gRematchT > 20.0f) {
			gRematch = NR_NONE;
			gRematchT = 0.0f;
			std::cout << "[联机] 对方一直没有回应，请求已自动取消" << std::endl;
		}
	}
}
