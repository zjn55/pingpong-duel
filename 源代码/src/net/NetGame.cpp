// ===========================================================================
// net/NetGame.cpp —— 联机上层（A 方案：主机权威 + 快照）
//
// 职责划分：
//   主机（host，0 号位）：唯一跑物理的一方。每帧推进比赛、把世界拍成快照发出去；
//                         客机发来的按键在这里被当作「1 号位的人」直接执行。
//   客机（client，1 号位）：不跑任何玩法。每帧把自己的按键发出去，收到快照就照着摆，
//                         再用 matchVisualTick() 把挥拍动画、走路动作在本地补上。
//
// 为什么不做本地预测：局域网 RTT 通常 1~3 ms，客机看到的球只落后一帧（16 ms），
// 比预测算错再回滚要省事得多，也不会出现「球被拉回去」的观感。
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
static NetNull gNull;
static INetSession* gNet = &gNull;
static int  gLocalSide = 0;
static bool gIsHost = false;
static bool gInMatch = false;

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
enum NetRematchState
{
	NR_NONE = 0,		// 没有正在商量的重赛
	NR_WAIT,			// 我已经发了请求，等对面同意
	NR_ASK,				// 对面发了请求，等我回答
	NR_DECLINED,		// 对面拒绝了（只显示一会儿，之后回到 NONE）
	NR_GONE				// 对面离开了房间（由主循环接手：关会话 + 回主菜单）
};

static int   gRematch = NR_NONE;
static float gRematchT = 0.0f;		// 提示条已经显示了多久（秒）
static bool  gPeerGone = false;		// 对方中途/赛末离开，等主循环处理

// 自检用（--rematch）：跑到一半假装比赛结束，再把「提议 → 同意」走一遍，
// 验证两边都真的重开。平时是 false，一点逻辑都不走。
static bool  gRematchBot = false;
static float gRematchBotT = 0.0f;
static int   gStartCount = 0;		// 这是本次会话第几次开局（日志里看得清）

// ---------------------------------------------------------------------------
// 客机：待发送的按键队列 + 帧号
// ---------------------------------------------------------------------------
static std::deque<uint8_t> gServeQ;			// 1..3
static std::deque<uint8_t> gSwingQ;			// 1..9
static uint32_t gClientFrame = 0;			// 客机自己的帧号（每个包都带）
static uint32_t gHostAppliedTick = 0;		// 主机已经执行到客机的第几帧

// ---------------------------------------------------------------------------
// 主机：固定步长累加器 + 快照事件
// ---------------------------------------------------------------------------
static double gAccum = 0.0;					// 攒下来的时间（秒）
static float  gPrevHitter = -1.0f;			// 上一帧的击球者（用来判「刚击球」）
// 对面最近一次报上来的外观（8 字节包），开局时清成全 0xFF 表示「还没收到」
static uint8_t gRemoteLook[8] = { 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF };
static bool   gPrevBounce[2] = { false, false };
static int    gPrevScoreP = 0, gPrevScoreAI = 0;
static uint32_t gSnapTick = 0;

// 自检
static bool gBot = false;
static bool gQuit = false;
static int  gAutoExitFrames = 0;
static int  gSnapCount = 0;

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
// 取本机所有 IPv4 地址（联机页直接显示，不用去控制台翻）
// 参数：
//   out      —— char[][32]，每行装一个点分十进制地址
//   maxCount —— int，最多装几个
// 返回：int，实际写进去几个（0 = 没取到）
// 说明：插了 ZeroTier / Radmin / VMware 这类虚拟网卡时会返回好几条，
//       房主挑「对方能通的那一条」念出来就行；回环地址会被跳过。
// ---------------------------------------------------------------------------
int netLocalIPv4(char out[][32], int maxCount)
{
#ifndef NET_DISABLED
	if (out == NULL || maxCount <= 0) return 0;

	// 逐张网卡问（GetAdaptersAddresses 比「解析本机主机名」稳，虚拟网卡也能列出来）
	ULONG size = 16 * 1024;
	PIP_ADAPTER_ADDRESSES aa = (PIP_ADAPTER_ADDRESSES)malloc(size);
	if (aa == NULL) return 0;

	const ULONG flags = GAA_FLAG_SKIP_ANYCAST | GAA_FLAG_SKIP_MULTICAST | GAA_FLAG_SKIP_DNS_SERVER;
	ULONG ret = GetAdaptersAddresses(AF_INET, flags, NULL, aa, &size);
	if (ret == ERROR_BUFFER_OVERFLOW) {					// 网卡多，缓冲区不够，按它要的大小再来一次
		free(aa);
		aa = (PIP_ADAPTER_ADDRESSES)malloc(size);
		if (aa == NULL) return 0;
		ret = GetAdaptersAddresses(AF_INET, flags, NULL, aa, &size);
	}

	int n = 0;
	if (ret == NO_ERROR) {
		for (PIP_ADAPTER_ADDRESSES p = aa; p != NULL && n < maxCount; p = p->Next) {
			if (p->OperStatus != IfOperStatusUp) continue;			// 没用上的网卡跳过
			if (p->IfType == IF_TYPE_SOFTWARE_LOOPBACK) continue;	// 回环跳过
			for (PIP_ADAPTER_UNICAST_ADDRESS u = p->FirstUnicastAddress; u != NULL && n < maxCount; u = u->Next) {
				sockaddr_in* sa = (sockaddr_in*)u->Address.lpSockaddr;
				if (sa == NULL || sa->sin_family != AF_INET) continue;
				char ip[32] = { 0 };
				if (inet_ntop(AF_INET, &sa->sin_addr, ip, sizeof(ip)) == NULL) continue;
				if (strcmp(ip, "127.0.0.1") == 0) continue;			// 回环对别人没用
				if (strncmp(ip, "169.254.", 8) == 0) continue;		// 没拿到 DHCP 时的自动地址，基本不通
				strncpy_s(out[n], 32, ip, _TRUNCATE);
				++n;
			}
		}
	}
	free(aa);
	return n;
#else
	(void)out; (void)maxCount;
	return 0;
#endif
}

// ---------------------------------------------------------------------------
// 打印本机 IPv4，方便对方填 IP
// ---------------------------------------------------------------------------
static void printLocalIPs()
{
#ifndef NET_DISABLED
	char ips[4][32] = { {0} };
	int n = netLocalIPv4(ips, 4);
	if (n == 0) {
		std::cout << "[联机] 没取到本机 IPv4，请手动用 ipconfig 查" << std::endl;
		return;
	}
	for (int i = 0; i < n; i++)
		std::cout << "[联机] 本机地址：" << ips[i] << "  端口 " << (int)NET_PORT << std::endl;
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
	gLocalSide = 0;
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
	gLocalSide = 1;
	std::cout << "[联机] 正在连接 " << ip << ":" << (int)NET_PORT << " …" << std::endl;
	return true;
#else
	return false;
#endif
}

void netShutdown()
{
	if (gInMatch) {
		matchSetNetMode(false, 0);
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
	gRematch = NR_NONE;
	gRematchT = 0.0f;
	gPeerGone = false;
}

// ---------------------------------------------------------------------------
// 服务器联机（走中继 + 房间号，ngrok 也能用）
// 为什么单独两条：UDP 那条是「直接连对方 IP」，这条是「先连服务器、再按房间号配对」，
// 传输层换成 NetTcp，上面的锁步/快照/重赛一行都不用改。
// ---------------------------------------------------------------------------
bool netBeginServerHost(const char* serverAddr)
{
#ifndef NET_DISABLED
	netShutdown();
	NetTcp* s = new NetTcp();
	if (!s->startRelayHost(serverAddr)) {
		std::cout << "[联机] 连服务器失败：" << s->lastError() << std::endl;
		delete s;
		return false;
	}
	gNet = s;
	gIsHost = true;
	gLocalSide = 0;
	std::cout << "[联机] 正在连服务器 " << serverAddr << " …" << std::endl;
	return true;
#else
	(void)serverAddr;
	return false;
#endif
}

bool netBeginServerJoin(const char* serverAddr, const char* roomCode)
{
#ifndef NET_DISABLED
	netShutdown();
	NetTcp* s = new NetTcp();
	if (!s->startRelayJoin(serverAddr, roomCode)) {
		std::cout << "[联机] 进房间失败：" << s->lastError() << std::endl;
		delete s;
		return false;
	}
	gNet = s;
	gIsHost = false;
	gLocalSide = 1;
	std::cout << "[联机] 正在连服务器 " << serverAddr << "，房间号 " << roomCode << " …" << std::endl;
	return true;
#else
	(void)serverAddr; (void)roomCode;
	return false;
#endif
}

// 服务器分配的房间号（UDP 局域网模式下返回空串）
const char* netRoomCode()
{
#ifdef NET_DISABLED
	return "";
#else
	NetTcp* t = dynamic_cast<NetTcp*>(gNet);
	return (t != NULL) ? t->roomCode() : "";
#endif
}

// 服务器联机失败时，错在「网络/隧道」还是「房间号」：菜单据此换提示语
// 返回 int：0 = 网络/服务器问题，1 = 房间号不存在或已满，2 = 不是服务器联机模式
int netServerErrorKind()
{
#ifdef NET_DISABLED
	return 2;
#else
	NetTcp* t = dynamic_cast<NetTcp*>(gNet);
	if (t == NULL) return 2;
	return t->errorKind();
#endif
}

int netStatusCode() { return gNet->statusCode(); }
bool netReady() { return gNet->ready(); }
int netLocalSide() { return gLocalSide; }
bool netIsHost() { return gIsHost; }
const char* netIPHint() { return ""; }

// ---------------------------------------------------------------------------
// 开局
// ---------------------------------------------------------------------------
void netBeginMatchNow()
{
	if (!gNet->ready()) return;

	matchSetNetMode(true, gLocalSide);	// 两人都是人：1 号位不跑 AI
	matchStart();

	// 传输层里还压着上一局的第 1、2、3… 个 tick，先清掉再让 tick 从 1 重数。
	// 不清的话第二局主机先吃到上一局的旧输入：客机小人按老节奏自己乱走、操作变卡。
	gNet->resetStream();

	gAccum = 0.0;
	gSnapTick = 0;
	gClientFrame = 0;
	gHostAppliedTick = 0;
	gPrevHitter = -1.0f;
	gPrevBounce[0] = gPrevBounce[1] = false;
	gPrevScoreP = 0;
	gPrevScoreAI = 0;
	gSnapCount = 0;
	gServeQ.clear();
	gSwingQ.clear();
	memset(gRemoteLook, 0xFF, 8);		// 新一局：对面外观重新收一遍（收不到就先用手上这套默认）
	gInMatch = true;
	gRematch = NR_NONE;					// 重赛的商量已经兑现，状态清干净
	gRematchT = 0.0f;
	gStartCount++;

	std::cout << "[联机] 开局（第 " << gStartCount << " 次）："
		<< (gIsHost ? "我是主机（0 号位，跑物理）" : "我是客机（1 号位，跟随主机）")
		<< "，端口 " << (int)NET_PORT << std::endl;
}

void netRequestStart()
{
	if (!gNet->ready()) return;
	gNet->sendBegin();					// 通知对面一起开
	netBeginMatchNow();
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

	if (!gInMatch && gNet->polledBegin()) {
		netBeginMatchNow();
	}

	// ---- 赛末重赛的商量 ----
	uint8_t code = 0;
	while (gNet->pollRematch(code)) {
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

int netRematchState() { return gRematch; }
float netRematchTimer() { return gRematchT; }

bool netTakePeerGone()
{
	if (!gPeerGone) return false;
	gPeerGone = false;
	return true;
}

// 自检开关（--rematch）：打开后按脚本走一遍「提议 → 同意 → 重开」
// 参数：on —— bool，true = 打开
void netSetRematchBot(bool on)
{
	gRematchBot = on;
	gRematchBotT = 0.0f;
}

// 出图用（--rm N）：把重赛浮层强行按在某个状态，好在单机自检里截图看它长什么样
// 参数：st —— int，0~4（同 netRematchState 的取值）；t —— float，等待条已走过的秒数
void netDebugRematch(int st, float t)
{
	gRematch = st;
	gRematchT = t;
}

// ---------------------------------------------------------------------------
// 结果画面上按 Enter：不是直接重开，而是先问对面
// 返回：bool，true = 这次按键被重赛流程吃掉了（主循环不要再当普通 Enter 处理）
// ---------------------------------------------------------------------------
bool netRematchEnter()
{
	if (!gInMatch || !match.over) return false;
	// 对面正在问我：这时候按 Enter 就是「同意」，比让人去找 Y 更顺手
	if (gRematch == NR_ASK) {
		netRematchAnswer(true);
		return true;
	}
	if (gRematch == NR_NONE || gRematch == NR_DECLINED) {
		gNet->sendRematch(NET_REMATCH_ASK);
		gRematch = NR_WAIT;
		gRematchT = 0.0f;
		audioPlay("bounce", 0.6f);
		std::cout << "[联机] 已发出「再来一局」请求，等对方同意（Esc 取消）" << std::endl;
	}
	return true;
}

// 回答对面的请求：yes = true 同意重开，false 拒绝（两边都不重开）
void netRematchAnswer(bool yes)
{
	if (gRematch != NR_ASK) return;
	gNet->sendRematch(yes ? NET_REMATCH_YES : NET_REMATCH_NO);
	gRematch = NR_NONE;
	gRematchT = 0.0f;
	if (yes) {
		netBeginMatchNow();
		audioPlay("round", 0.8f);
		std::cout << "[联机] 我同意了，重开一局" << std::endl;
	}
	else {
		std::cout << "[联机] 我拒绝了继续比赛" << std::endl;
	}
}

// 收回自己发出的请求（Esc）：告诉对面一声，别再挂着
void netRematchCancel()
{
	if (gRematch != NR_WAIT) return;
	gNet->sendRematch(NET_REMATCH_NO);
	gRematch = NR_NONE;
	gRematchT = 0.0f;
	std::cout << "[联机] 已取消「再来一局」的请求" << std::endl;
}

// ---------------------------------------------------------------------------
// 按键入队（客机用：按键不当场生效，先发给主机）
// ---------------------------------------------------------------------------
void netPushServe(int zone)
{
	if (zone < 0) zone = 0;
	if (zone > 2) zone = 2;
	gServeQ.push_back((uint8_t)(zone + 1));
}

void netPushSwing(int idx)
{
	if (idx < 1) idx = 1;
	if (idx > 9) idx = 9;
	gSwingQ.push_back((uint8_t)idx);
}

// ---------------------------------------------------------------------------
// 客机：把这一帧的按键采样成一个 NetInput
// ---------------------------------------------------------------------------
static NetInput captureLocal()
{
	NetInput in;
	in.mx = 0; in.mz = 0; in.serve = 0; in.swing = 0;
	lookPack(lookLocal, in.look);		// 我的外观每个 tick 捎一份给主机

	if (keyDown[GLFW_KEY_A]) in.mx -= 1;
	if (keyDown[GLFW_KEY_D]) in.mx += 1;
	if (keyDown[GLFW_KEY_W]) in.mz -= 1;
	if (keyDown[GLFW_KEY_S]) in.mz += 1;

	if (!gServeQ.empty()) {
		in.serve = gServeQ.front();
		gServeQ.pop_front();
	}
	else if (!gSwingQ.empty()) {
		in.swing = gSwingQ.front();
		gSwingQ.pop_front();
	}
	return in;
}

// ---------------------------------------------------------------------------
// 收到对面的外观（头像 / 球色 / 拖尾色）
// 参数：look —— const uint8_t[8]，来自 NetInput::look 或 NetSnapshotPkt::look
// 说明：跟本地记的一份比，变了才刷 —— 换脸要重新绑一张 GL 贴图，
//       没必要每帧都重贴；球色那边是匹配循环里每帧刷的。
// ---------------------------------------------------------------------------
static void adoptRemoteLook(const uint8_t look[8])
{
	if (memcmp(gRemoteLook, look, 8) == 0) return;
	memcpy(gRemoteLook, look, 8);
	lookUnpack(look, lookRemote);
	lookApplyFaces();				// 对面小人的脸换成他的头像
}

// ---------------------------------------------------------------------------
// 主机：执行客机发来的按键（按帧号顺序，一次一帧，不重复执行）
// ---------------------------------------------------------------------------
static void applyRemoteInputs()
{
	NetInput in;
	uint32_t h = 0;

	for (int guard = 0; guard < 16; guard++) {
		if (!gNet->remoteInput(gHostAppliedTick + 1, in, h)) break;
		gHostAppliedTick++;

		adoptRemoteLook(in.look);					// 客机换了外观，这边跟着贴

		matchSetTickInput(1, in.mx, in.mz);			// 1 号位的移动
		if (in.serve) sideServe(1, in.serve - 1);
		if (in.swing) sideSwing(1, (in.swing - 1) / 3, (in.swing - 1) % 3);
	}
}

// ---------------------------------------------------------------------------
// 主机：把当前世界拍成一张快照
// ---------------------------------------------------------------------------
static void sendSnapshot(float dt)
{
	NetSnapshotPkt p;
	memset(&p, 0, sizeof(p));
	p.tick = ++gSnapTick;

	p.ball.x = ball.pos.x;
	p.ball.y = ball.pos.y;
	p.ball.z = ball.pos.z;
	p.ball.active = ball.active ? 1 : 0;
	p.ball.held = ball.held ? 1 : 0;
	p.ball.lastHitter = (uint8_t)ball.lastHitter;

	p.side[0].x = playerState.pos.x;
	p.side[0].z = playerState.pos.z;
	p.side[0].swing = playerState.swing;
	p.side[0].swingType = (uint8_t)playerState.swingType;

	p.side[1].x = aiState.pos.x;
	p.side[1].z = aiState.pos.z;
	p.side[1].swing = aiState.swing;
	p.side[1].swingType = (uint8_t)aiState.swingType;

	p.scoreP = (int16_t)match.scorePlayer;
	p.scoreAI = (int16_t)match.scoreAI;
	p.serveSide = (int8_t)match.serveSide;
	p.over = match.over ? 1 : 0;
	p.lastPointWinner = (int8_t)match.lastPointWinner;
	p.pointPause = match.pointPause;

	// 大比分：局分只有主机算得出来，客机照抄
	p.roundP = (int8_t)match.roundsPlayer;
	p.roundAI = (int8_t)match.roundsAI;
	p.roundNo = (int8_t)match.roundNo;
	p.roundEnded = match.roundEnded ? 1 : 0;
	p.roundWinner = (int8_t)match.roundWinner;

	// 相持回合数 / 发球得分：同样是主机数、客机照抄
	p.rally = (uint8_t)(match.rally > 255 ? 255 : match.rally);
	p.servePoint = match.servePoint ? 1 : 0;

	// 发球时限：客机也要画同一条进度条，所以剩余秒数一起发过去
	p.serveClock = match.serveClock;
	p.serveTimeout = match.serveTimeout ? 1 : 0;

	lookPack(lookLocal, p.look);		// 我的外观也一起发，客机拿去贴「对面」的脸

	// 音效事件：这一帧新发生的「击球 / 落台 / 得分」，让客机也能听见
	uint8_t evt = 0;
	if ((float)ball.lastHitter != gPrevHitter) {
		if (gPrevHitter >= 0.0f) evt |= 1;		// 换人了 = 刚有人击球
		gPrevHitter = (float)ball.lastHitter;
	}
	for (int i = 0; i < 2; i++) {
		if (ball.bouncedOn[i] && !gPrevBounce[i]) evt |= 2;
		gPrevBounce[i] = ball.bouncedOn[i];
	}
	if (match.scorePlayer != gPrevScoreP || match.scoreAI != gPrevScoreAI) {
		evt |= 4;
		gPrevScoreP = match.scorePlayer;
		gPrevScoreAI = match.scoreAI;
	}
	p.evt = evt;

	(void)dt;
	gNet->submitSnapshot(p);
}

// ---------------------------------------------------------------------------
// 客机：把快照照着摆到场景上（不做任何物理解算）
// ---------------------------------------------------------------------------
static void applySnapshot(const NetSnapshotPkt& p)
{
	ball.pos = glm::vec3(p.ball.x, p.ball.y, p.ball.z);
	ball.active = (p.ball.active != 0);
	ball.held = (p.ball.held != 0);
	ball.lastHitter = p.ball.lastHitter;

	playerState.pos.x = p.side[0].x;
	playerState.pos.z = p.side[0].z;
	playerState.swing = p.side[0].swing;
	playerState.swingType = p.side[0].swingType;

	aiState.pos.x = p.side[1].x;
	aiState.pos.z = p.side[1].z;
	// 挥拍进度：swing 是「剩余时间」，越小表示挥得越靠后。
	// 客机本地已经先演了一点，主机快照是权威值但可能比本地旧一帧，
	// 直接照抄会让手臂往回缩一下，所以取两者里更靠后的那个。
	float sw = p.side[1].swing;
	if (aiState.swing > 0.0f && sw > 0.0f && sw > aiState.swing) sw = aiState.swing;
	aiState.swing = sw;
	aiState.swingType = p.side[1].swingType;

	bool scoreChanged = (p.scoreP != match.scorePlayer || p.scoreAI != match.scoreAI);
	match.scorePlayer = p.scoreP;
	match.scoreAI = p.scoreAI;
	match.serveSide = p.serveSide;
	match.over = (p.over != 0);
	// 客机不跑 matchUpdate，gameState 不会自己变成 GS_OVER；
	// 但主机判定整场结束之后，客机也得进结算画面（否则「再来一局」的提示根本没地方显示）
	if (match.over && gameState == GS_PLAYING) gameState = GS_OVER;
	match.lastPointWinner = p.lastPointWinner;
	match.pointPause = p.pointPause;
	if (scoreChanged) setScoreDisplay(match.scorePlayer, match.scoreAI);

	// 大比分：主机说是几比几就是几比几
	bool roundChanged = (p.roundP != match.roundsPlayer || p.roundAI != match.roundsAI);
	match.roundsPlayer = p.roundP;
	match.roundsAI = p.roundAI;
	match.roundNo = p.roundNo;
	match.roundEnded = (p.roundEnded != 0);
	match.roundWinner = p.roundWinner;
	if (roundChanged) setRoundDisplay(match.roundsPlayer, match.roundsAI);

	// 相持回合数：客机不跑物理，数不出来，只能抄主机的；变了就重放弹跳动画
	if (p.rally != match.rally) {
		match.rally = p.rally;
		match.rallyPopT = 0.36f;
	}
	match.servePoint = (p.servePoint != 0);

	// 发球时限：剩余秒数照抄主机，客机画出来的进度条和主机一模一样
	match.serveClock = p.serveClock;
	match.serveTimeout = (p.serveTimeout != 0);

	// 主机的外观：换头像就重贴对面小人的脸，球色每帧跟着 lastHitter 刷
	adoptRemoteLook(p.look);
	lookApplyBall(ball.lastHitter < 0 ? 0 : ball.lastHitter);

	if (p.evt & 1) audioPlay("hit", 0.75f);
	if (p.evt & 2) audioPlay("bounce", 0.5f);
	if (p.evt & 4) audioPlay("round", 0.5f);

	gSnapCount++;
	if (gSnapCount % 300 == 0) {
		std::cout << "[联机] 客机已收 " << gSnapCount << " 份快照，比分 "
			<< match.scorePlayer << ":" << match.scoreAI
			<< "（本机 side=" << gLocalSide << " inMatch=" << (gInMatch ? 1 : 0) << "）" << std::endl;
	}
}

// ---------------------------------------------------------------------------
// 自检机器人：主机侧直接按键盘状态（走的是同一条 updatePlayerMove 通路），
// 客机侧生成 NetInput 发给主机。
// ---------------------------------------------------------------------------
static void botDriveHost(float dt)
{
	static float t = 0.0f;
	t += dt;
	int ph = (int)(t / 0.5f) % 6;
	keyDown[GLFW_KEY_A] = (ph == 1);
	keyDown[GLFW_KEY_D] = (ph == 4);
	keyDown[GLFW_KEY_W] = false;
	keyDown[GLFW_KEY_S] = false;

	// 循环：每 2 秒一次发球、每 2 秒一次击球
	static float serveT = 0.0f;
	serveT += dt;
	if (serveT > 2.0f) {
		serveT = 0.0f;
		playerServe(1);
		playerSwing(1, 1);
	}
}

static NetInput botInputClient()
{
	NetInput in;
	in.mx = 0; in.mz = 0; in.serve = 0; in.swing = 0;
	lookPack(lookLocal, in.look);
	uint32_t f = gClientFrame;
	int ph = (int)((f / 30) % 6);
	if (ph == 1) in.mx = 1;
	if (ph == 4) in.mx = -1;
	if (f % 120 == 60) in.serve = 2;
	if (f % 120 == 100) in.swing = 5;
	return in;
}

// ---------------------------------------------------------------------------
// 自检用（--rematch）：模拟「比赛打完 → 我方提议 → 对面同意 → 两边重开」这一条路
// 不这么做的话，要验证重赛得先真打满三局（一万多帧），每次改点东西都要等很久。
// 只在 --rematch 时被调用，正常游戏里一行都不走。
// ---------------------------------------------------------------------------
static void rematchBotStep(float dt)
{
	if (gStartCount >= 2) return;			// 已经验过一遍了，别无限重开
	gRematchBotT += dt;

	// 1) 开局 1 秒后假装比赛结束（主机说了算：客机会从快照里收到 over=1）
	if (!match.over && gRematchBotT > 1.0f) {
		match.over = true;
		std::cout << "[联机] 自检：假装比赛结束（over=1）" << std::endl;
	}

	// 2) 主机再过 0.5 秒按「提议再来一局」（等于玩家在结算画面按 Enter）
	if (gIsHost && match.over && gRematch == NR_NONE && gRematchBotT > 1.5f) {
		netRematchEnter();
	}

	// 3) 客机收到请求就点同意（等于玩家按 Y）
	if (!gIsHost && gRematch == NR_ASK) {
		netRematchAnswer(true);
	}
}

// ---------------------------------------------------------------------------
// 主循环每帧调
// 参数：dt —— float，本帧真实时长（秒）；只用于主机攒固定步长和客机补动画
// ---------------------------------------------------------------------------
void netStep(float dt)
{
	if (!gInMatch || !gNet->ready()) return;
	if (gBot && gIsHost) botDriveHost(dt);
	if (gRematchBot) rematchBotStep(dt);

	if (gIsHost) {
		// ---- 主机：吃客机输入 → 固定步长推进 → 发快照 ----
		applyRemoteInputs();

		if (dt > 0.1f) dt = 0.1f;				// 窗口被拖动过就别一次补太多
		gAccum += dt;
		int steps = 0;
		while (gAccum >= NET_TICK_DT && steps < 6) {
			matchUpdate(NET_TICK_DT);
			gAccum -= NET_TICK_DT;
			steps++;
		}
		sendSnapshot(dt);
	}
	else {
		// ---- 客机：发按键 → 收快照 → 本地补动画 ----
		NetInput in = gBot ? botInputClient() : captureLocal();
		gClientFrame++;
		gNet->submit(gClientFrame, in, 0, 0);

		NetSnapshotPkt snap;
		while (gNet->pollSnapshot(snap)) {
			applySnapshot(snap);				// 只留最新一份，连收多份就直接覆盖
		}

		matchVisualTick(dt);					// 挥拍/走路动画在本地推进，位置以快照为准

		// 客机不跑 matchUpdate，相持数字的弹跳倒计时要自己减，否则会一直停在放大状态
		if (match.rallyPopT > 0.0f) {
			match.rallyPopT -= dt;
			if (match.rallyPopT < 0.0f) match.rallyPopT = 0.0f;
		}

		gSnapTick++;							// 客机没有「发送帧」，用同一个计数退出自检
	}

	if (gAutoExitFrames > 0 && gSnapTick >= (uint32_t)gAutoExitFrames) {
		std::cout << "[联机] 自检结束：已发 " << gSnapTick << " 帧快照，比分 "
			<< match.scorePlayer << ":" << match.scoreAI << std::endl;
		gQuit = true;
		gAutoExitFrames = 0;
	}
}

void netSetBot(bool on) { gBot = on; }
void netSetAutoExitFrames(int n) { gAutoExitFrames = n; }
bool netShouldQuit() { return gQuit; }
void netSetPeerIP(const char*) {}