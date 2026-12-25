// ===========================================================================
// net/NetGame.cpp —— 联机上层（方案 A：主机权威 + 本地球物理模拟 + 事件校验）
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
// 多人房间：座位、角色、排队
//
// 座位号（slot）是「谁」：0 固定是房主，1~3 是后来的人，人走了座位空出来。
// 球台侧（side）是「在哪」：0 近端 / 1 远端。
// 这两个不是一回事 —— 2 号位可能坐近端，也可能坐远端，全看谁赢了谁下场。
// 只有主机能裁决「谁上谁下」，客机收到成员表照抄。
// ---------------------------------------------------------------------------
static int  gMySlot = -1;						// 我坐几号位
static int  gPlaySide[2] = { 0, 1 };			// 场上两个座位号（近端、远端）
static int  gMyPlaySide = -1;					// 我在球台哪一侧；-1 = 在椅子上看
static bool gAmPlaying = false;					// 我是不是在场上
static uint8_t gBo = 2;							// 赛制：1 一局 / 2 三局两胜 / 3 五局三胜
static uint8_t gPhase = NET_ROOM_WAIT;			// 房间阶段
static int  gBench[NET_MAX_MEMBERS];			// 排队上场的座位号（队首在 [0]）
static int  gBenchCount = 0;
static NetMemberInfo gRoomMem[NET_MAX_MEMBERS];	// 成员表（主机自己生成，客机从 ROOM 包抄）
static int  gRoomCount = 0;
static uint8_t gMemberLook[NET_MAX_MEMBERS][8];	// 每个人的外观，主机收集后广播
static bool gMemberLookOk[NET_MAX_MEMBERS] = { false, false, false, false, false, false };
static float gRotateT = 0.0f;					// 一场打完后的轮换倒计时
static bool gOverHandled = false;				// 这个「整场结束」是否已经处理过轮换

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
// 主机已经执行到「每个座位」的第几帧：多人房里得一个座位记一个，不然会互相踩
static uint32_t gSlotTick[NET_MAX_MEMBERS] = { 0, 0, 0, 0, 0, 0 };
// 球馆模式（进入球馆大厅后才开打）：不跑旧的「输家下场、排队轮换」，打完由玩家选择回球馆
static bool gLobbyMode = false;
// 本场对局的物理主机座位号（远程大厅里任意两人开打，物理主机不一定是房主 0 号位）
static bool gMatchHost = false;
static uint32_t gMatchId = 0;				// 本场对局编号（丢弃上一场残留快照）
static int gMatchOpponentSlot = -1;			// 远程大厅：对手坐几号位
// 局域网大厅从球台设置里带过来的本场配置
static bool gLanCfgItem = false;
static int  gLanCfgBo = 3;
static uint32_t gLanCfgMatchId = 0;

// ---------------------------------------------------------------------------
// 主机：固定步长累加器 + 快照事件
// ---------------------------------------------------------------------------
static double gAccum = 0.0;					// 攒下来的时间（秒）
static float  gPrevHitter = -1.0f;			// 上一帧的击球者（用来判「刚击球」）
// 对面最近一次报上来的外观（8 字节包），开局时清成全 0xFF 表示「还没收到」
static uint8_t gRemoteLook[8] = { 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF };
static bool   gPrevBounce[2] = { false, false };
static int    gPrevScoreP = 0, gPrevScoreAI = 0;
static int    gPrevItemSfx = 0;				// 上一帧的道具音效计数（每局开局同步一次，别把上一局的带进来）
static uint32_t gSnapTick = 0;

// ---------------------------------------------------------------------------
// 方案 A：主机固定物理 tick + 击球事件；客机本地球模拟 + 自己走位预测
// ---------------------------------------------------------------------------
static uint32_t gHostTick = 0;				// 主机固定 120Hz 物理 tick（快照 tick 就是它）
static BallLaunchRecord gPendingLaunch;		// 最近一次击球/发球事件（随每份快照重复携带）
static uint32_t gPendingLaunchTick = 0;		// 那一拍发生在主机的第几个 tick

static uint32_t gClientLaunchSeq = 0;		// 客机已收到的最新击球事件序号
static uint32_t gClientBallTick = 0;		// 客机本地模拟推进到主机的第几个 tick
static uint32_t gClientLastSnapTick = 0;	// 已应用的最新快照 tick（丢弃乱序旧包）
static bool     gClientBallSimOn = false;	// 客机当前是否在本地跑 ballStep
static uint32_t gClientBallCorrections = 0;	// 哈希对不上 / 追不上而纠偏的次数
static uint32_t gClientBallSteps = 0;		// 客机本地推进的 tick 数（自检日志）
static uint32_t gClientOwnSnaps = 0;		// 客机自己走位被主机硬拉回次数（自检日志）
static float    gClientMoveAccum = 0.0f;	// 客机本地走位预测的固定步长累加器
static int      gClientLastMx = 0;			// 这一帧客机自己的方向键（用于本地预测）
static int      gClientLastMz = 0;
static bool     gClientPrevHeld = false;	// 上一份快照里球是否在手里（检测下一球重置）

// 自检
static bool gBot = false;
static bool gQuit = false;
static int  gAutoExitFrames = 0;
static int  gSnapCount = 0;

// ---------------------------------------------------------------------------
// 局域网大厅（NetUdp）专用的输入队列
// 为什么单独一队：客机每显示帧发一份按键（60 份/秒），主机每 1/120 秒跑一个物理 tick；
// 把按键先排进队列，每个 tick 取一份（队列空就沿用上一份方向），
// 这样两边帧率不一样（一台 60 帧、一台 144 帧）时人物速度也一致。
// ---------------------------------------------------------------------------
static bool gLanSession = false;			// 当前会话是不是大厅开的
static int  gLanTable = -1;					// 主机侧：约好的桌号
static std::deque<NetInput> gUdpInQ;		// 客机发来、还没被 tick 消费的按键
static NetInput gUdpLastIn;					// 最近一份按键（队列空了沿用它的方向）
static bool gUdpHasLastIn = false;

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
// ---------------------------------------------------------------------------
// 判断一张网卡是不是虚拟网卡（VMware / VirtualBox / Hyper-V / WSL / 隧道等）
// 参数：p —— PIP_ADAPTER_ADDRESSES，GetAdaptersAddresses 返回的网卡节点
// 返回：bool，true = 虚拟网卡（它的 .1 地址通常不能给别的电脑连）
// ---------------------------------------------------------------------------
static bool adapterIsVirtual(const PIP_ADAPTER_ADDRESSES p)
{
	// 物理网卡只认「以太网」和「Wi-Fi」；PPP / 隧道 / 其它类型一律按虚拟处理
	if (p->IfType != IF_TYPE_ETHERNET_CSMACD && p->IfType != IF_TYPE_IEEE80211) return true;

	char name[128] = { 0 };
	if (p->FriendlyName != NULL) {
		WideCharToMultiByte(CP_UTF8, 0, p->FriendlyName, -1, name, (int)sizeof(name) - 1, NULL, NULL);
	}
	char desc[192] = { 0 };
	if (p->Description != NULL) {
		WideCharToMultiByte(CP_UTF8, 0, p->Description, -1, desc, (int)sizeof(desc) - 1, NULL, NULL);
	}
	// 友好名和硬件描述都转小写后一起匹配（中文系统的友好名可能只是「本地连接* 2」，
	// 真正能认出来的是描述里的 Microsoft Wi-Fi Direct Virtual Adapter）
	char low[384] = { 0 };
	snprintf(low, sizeof(low), "%s | %s", name, desc);
	for (int i = 0; low[i] != '\0'; i++) {
		if (low[i] >= 'A' && low[i] <= 'Z') low[i] = (char)(low[i] - 'A' + 'a');
	}
	static const char* kVirtualKeys[] = {
		"vmware", "vmnet", "virtualbox", "vbox", "hyper-v", "vethernet", "wsl",
		"docker", "loopback", "tap-windows", "tap adapter", "zerotier", "tailscale",
		"radmin", "wireguard", "openvpn", "wintun", "bluetooth", "蓝牙",
		"wi-fi direct", "kernel debug", "npcap", "virtual", "internet connection sharing"
	};
	for (int k = 0; k < (int)(sizeof(kVirtualKeys) / sizeof(kVirtualKeys[0])); k++) {
		if (strstr(low, kVirtualKeys[k]) != NULL) return true;
	}
	return false;
}

// ---------------------------------------------------------------------------
// 取本机所有 IPv4 的详细信息（带网卡名和虚拟网卡标记）
// 参数：
//   out      —— NetLocalIP*，输出数组
//   maxCount —— int，最多装几个
// 返回：int，实际写入条数
// 说明：真实 WLAN/以太网排在前面，虚拟网卡排在后面；回环和 169.254 自动地址跳过。
// ---------------------------------------------------------------------------
int netLocalIPv4Info(NetLocalIP* out, int maxCount)
{
#ifndef NET_DISABLED
	if (out == NULL || maxCount <= 0) return 0;

	ULONG size = 16 * 1024;
	PIP_ADAPTER_ADDRESSES aa = (PIP_ADAPTER_ADDRESSES)malloc(size);
	if (aa == NULL) return 0;

	const ULONG flags = GAA_FLAG_SKIP_ANYCAST | GAA_FLAG_SKIP_MULTICAST | GAA_FLAG_SKIP_DNS_SERVER;
	ULONG ret = GetAdaptersAddresses(AF_INET, flags, NULL, aa, &size);
	if (ret == ERROR_BUFFER_OVERFLOW) {
		free(aa);
		aa = (PIP_ADAPTER_ADDRESSES)malloc(size);
		if (aa == NULL) return 0;
		ret = GetAdaptersAddresses(AF_INET, flags, NULL, aa, &size);
	}

	// 先全部收下来（真实 / 虚拟分两堆），最后真实网卡排前面
	NetLocalIP realList[8];
	NetLocalIP virtList[8];
	int realN = 0;
	int virtN = 0;
	if (ret == NO_ERROR) {
		for (PIP_ADAPTER_ADDRESSES p = aa; p != NULL; p = p->Next) {
			if (p->OperStatus != IfOperStatusUp) continue;
			if (p->IfType == IF_TYPE_SOFTWARE_LOOPBACK) continue;
			bool isVirt = adapterIsVirtual(p);
			char friendly[64] = { 0 };
			if (p->FriendlyName != NULL) {
				WideCharToMultiByte(CP_UTF8, 0, p->FriendlyName, -1, friendly, (int)sizeof(friendly) - 1, NULL, NULL);
			}
			for (PIP_ADAPTER_UNICAST_ADDRESS u = p->FirstUnicastAddress; u != NULL; u = u->Next) {
				sockaddr_in* sa = (sockaddr_in*)u->Address.lpSockaddr;
				if (sa == NULL || sa->sin_family != AF_INET) continue;
				char ip[32] = { 0 };
				if (inet_ntop(AF_INET, &sa->sin_addr, ip, sizeof(ip)) == NULL) continue;
				if (strcmp(ip, "127.0.0.1") == 0) continue;
				if (strncmp(ip, "169.254.", 8) == 0) continue;
				NetLocalIP item;
				memset(&item, 0, sizeof(item));
				strncpy_s(item.ip, sizeof(item.ip), ip, _TRUNCATE);
				strncpy_s(item.name, sizeof(item.name), friendly, _TRUNCATE);
				item.virtualAdapter = isVirt;
				if (isVirt) {
					if (virtN < 8) virtList[virtN++] = item;
				}
				else {
					if (realN < 8) realList[realN++] = item;
				}
			}
		}
	}
	free(aa);

	int n = 0;
	for (int i = 0; i < realN && n < maxCount; i++) out[n++] = realList[i];
	for (int i = 0; i < virtN && n < maxCount; i++) out[n++] = virtList[i];
	return n;
#else
	(void)out; (void)maxCount;
	return 0;
#endif
}

int netLocalIPv4(char out[][32], int maxCount)
{
	if (out == NULL || maxCount <= 0) return 0;
	NetLocalIP info[12];
	int n = netLocalIPv4Info(info, 12);
	int w = 0;
	for (int i = 0; i < n && w < maxCount; i++) {
		strncpy_s(out[w], 32, info[i].ip, _TRUNCATE);
		++w;
	}
	return w;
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
// 局域网自动发现（UDP 广播）
//
// 问题：局域网直连要对方手抄 IP，抄错一个数字就连不上。
// 做法：建房的人在 45680 上挂一只「耳朵」听广播；找房的人广播一句「这网段里谁开着房」，
//       收到耳朵回话就把 IP 记下来，最多记 10 个，点一下直接连。
//
// 为什么另开一个端口：45678 是真正打球的通道，被 NetUdp 独占着；
// 发现包只在建房/找房时用，用一个独立端口就不会和比赛流量互相干扰。
// ---------------------------------------------------------------------------
#define NET_SCAN_PORT   45680
#define NET_SCAN_MAGIC  0x50444651u		// "PDFQ"
#define NET_SCAN_ASK    1				// 找房的人 → 广播
#define NET_SCAN_ANSWER 2				// 建房的人 → 回话

struct NetScanHit
{
	char ip[24];		// 房主地址
	int  mode;			// 0 经典 / 1 道具
	int  bo;			// 几局几胜：1 / 3 / 5 / 7
	int  players;		// 房里现在几个人
	uint32_t hostId;	// 房主的随机标识（同一台机器的多个网卡只算一个房）
};

static SOCKET gScanSock = INVALID_SOCKET;		// 找房的人：广播 + 收答复
static SOCKET gScanEar = INVALID_SOCKET;		// 建房的人：听广播 + 回话
static bool   gScanRunning = false;
static double gScanDeadline = 0.0;				// 这一轮扫到什么时候
static NetScanHit gHits[10];					// 最多显示 10 个
static int    gHitCount = 0;
static uint32_t gScanMyId = 0;					// 建房时摇一个，用来让别人认出「同一个房」

// 扫描用的包：很小，就是一个头 + 两个字段
#pragma pack(push, 1)
struct NetScanPkt
{
	uint32_t magic;
	uint8_t  kind;			// NET_SCAN_ASK / NET_SCAN_ANSWER
	uint8_t  mode;			// 应答时才有意义：0 经典 / 1 道具
	uint8_t  bo;			// 应答时才有意义：1 / 3 / 5 / 7
	uint8_t  players;		// 应答时才有意义：房里几个人
	uint32_t hostId;		// 房主的随机标识：一台机器有多个网卡时，靠它认出「同一个房」

	// 房主的全部 IPv4（网络序）+ 个数。
	// 为什么要带：房主装了 VMware / Hyper-V 的话，UDP 回包的源地址常常是那张虚拟网卡
	// （192.168.x），对面拿去连是连不通的。把真实网卡地址一起带过去，
	// 找房方就能挑「和我同一网段」的那个 IP 去连。
	uint32_t addrs[4];
	uint8_t  addrCount;
	uint8_t  pad[3];
};
#pragma pack(pop)

// ---------------------------------------------------------------------------
// 扫描前先把 Winsock 拉起来
// 为什么单独来一手：NetUdp / NetTcp 都是在自己 start 里做 WSAStartup 的，
// 而「只扫描、没建房、没连人」这一路根本不会走到它们，socket() 会直接失败。
// ---------------------------------------------------------------------------
static void scanWsaUp()
{
#ifndef NET_DISABLED
	static bool ready = false;
	if (ready) return;
	WSADATA wsa;
	if (WSAStartup(MAKEWORD(2, 2), &wsa) == 0) ready = true;
#endif
}

// ---------------------------------------------------------------------------
// 关掉扫描用的两只 socket（扫描结束、切页、关机都走这里）
// ---------------------------------------------------------------------------
static void scanSocketsClose()
{
#ifndef NET_DISABLED
	if (gScanSock != INVALID_SOCKET) { closesocket(gScanSock); gScanSock = INVALID_SOCKET; }
	if (gScanEar != INVALID_SOCKET) { closesocket(gScanEar); gScanEar = INVALID_SOCKET; }
#endif
	gScanRunning = false;
}

// ---------------------------------------------------------------------------
// 建房的人：挂一只耳朵听「谁在找房」
// ---------------------------------------------------------------------------
static void scanEarOpen()
{
#ifndef NET_DISABLED
	if (gScanEar != INVALID_SOCKET) return;
	scanWsaUp();
	// 摇一个房号标识：别人靠它分辨「这台机器的几块网卡其实是同一个房」
	if (gScanMyId == 0) gScanMyId = (uint32_t)rand() * 2654435761u + (uint32_t)GetTickCount64();
	SOCKET s = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
	if (s == INVALID_SOCKET) return;

	sockaddr_in a;
	memset(&a, 0, sizeof(a));
	a.sin_family = AF_INET;
	a.sin_addr.s_addr = INADDR_ANY;
	a.sin_port = htons(NET_SCAN_PORT);
	if (bind(s, (sockaddr*)&a, sizeof(a)) != 0) {
		closesocket(s);			// 端口被别的程序占了（比如另一个窗口也建了房）就算了
		return;
	}
	u_long nb = 1;
	ioctlsocket(s, FIONBIO, &nb);
	gScanEar = s;
	std::cout << "[联机] 已开启局域网发现（UDP " << NET_SCAN_PORT << "），同网段的人点「扫描房间」就能看见你" << std::endl;
#endif
}

// ---------------------------------------------------------------------------
// 建房的人：把收到的广播挨个回一句「我这有房」
// ---------------------------------------------------------------------------
static void scanEarPump()
{
#ifndef NET_DISABLED
	if (gScanEar == INVALID_SOCKET) return;
	while (true) {
		char buf[128];
		sockaddr_in from;
		int fromLen = (int)sizeof(from);
		int n = recvfrom(gScanEar, buf, (int)sizeof(buf), 0, (sockaddr*)&from, &fromLen);
		if (n <= 0) return;
		if (n < (int)sizeof(NetScanPkt)) continue;
		NetScanPkt* p = (NetScanPkt*)buf;
		if (p->magic != NET_SCAN_MAGIC || p->kind != NET_SCAN_ASK) continue;

		// 同一个广播会被重复收到几次，日志按秒限流，别刷屏
		static DWORD lastLog = 0;
		DWORD nowMs = (DWORD)GetTickCount64();
		if (nowMs - lastLog > 1000) {
			lastLog = nowMs;
			std::cout << "[联机] 有人在扫描，回话：" << inet_ntoa(from.sin_addr) << std::endl;
		}

		NetScanPkt r;
		memset(&r, 0, sizeof(r));
		r.magic = NET_SCAN_MAGIC;
		r.kind = NET_SCAN_ANSWER;
		r.mode = itemMode ? 1 : 0;
		r.bo = (uint8_t)((matchBestOf == 1 || matchBestOf == 5 || matchBestOf == 7) ? matchBestOf : 3);
		r.players = (uint8_t)(gRoomCount > 0 ? gRoomCount : 1);
		r.hostId = gScanMyId;

		// 把所有网卡地址都塞进去（最多 4 个），对面按同网段挑一个
		{
			char mine[4][32] = { {0} };
			int mn = netLocalIPv4(mine, 4);
			if (mn > 4) mn = 4;
			for (int k = 0; k < mn; k++) {
				unsigned long a = inet_addr(mine[k]);
				if (a == INADDR_NONE) continue;
				r.addrs[r.addrCount++] = a;
			}
		}
		sendto(gScanEar, (const char*)&r, sizeof(r), 0, (sockaddr*)&from, fromLen);
	}
#endif
}

// ---------------------------------------------------------------------------
// 找房的人：开一轮扫描（2 秒），同时把这一轮之前的结果清掉
// 参数：seconds —— float，扫多久；默认 2 秒足够局域网来回
// ---------------------------------------------------------------------------
void netScanStart(float seconds)
{
#ifndef NET_DISABLED
	scanSocketsClose();
	gHitCount = 0;

	scanWsaUp();
	SOCKET s = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
	if (s == INVALID_SOCKET) {
		std::cout << "[联机] 扫描开不起来（socket 创建失败）" << std::endl;
		return;
	}
	BOOL bc = TRUE;
	setsockopt(s, SOL_SOCKET, SO_BROADCAST, (const char*)&bc, sizeof(bc));

	sockaddr_in a;
	memset(&a, 0, sizeof(a));
	a.sin_family = AF_INET;
	a.sin_addr.s_addr = INADDR_ANY;
	a.sin_port = 0;						// 随便找个本地端口收答复
	if (bind(s, (sockaddr*)&a, sizeof(a)) != 0) { closesocket(s); return; }
	u_long nb = 1;
	ioctlsocket(s, FIONBIO, &nb);
	gScanSock = s;

	gScanRunning = true;
	gScanDeadline = (double)GetTickCount64() + (double)(seconds * 1000.0f);

	// 广播：先把「谁能看见」这条退路走通（255.255.255.255）
	NetScanPkt q;
	q.magic = NET_SCAN_MAGIC;
	q.kind = NET_SCAN_ASK;
	q.mode = 0;
	q.bo = 0;
	q.players = 0;
	q.hostId = 0;

	sockaddr_in to;
	memset(&to, 0, sizeof(to));
	to.sin_family = AF_INET;
	to.sin_port = htons(NET_SCAN_PORT);
	to.sin_addr.s_addr = INADDR_BROADCAST;
	sendto(s, (const char*)&q, sizeof(q), 0, (sockaddr*)&to, sizeof(to));

	// 再按每块网卡的子网广播地址各发一份（有些路由器会拦 255.255.255.255）
	char ips[4][32] = { {0} };
	int n = netLocalIPv4(ips, 4);
	for (int i = 0; i < n; i++) {
		unsigned a1 = 0, b1 = 0, c1 = 0;
		if (sscanf_s(ips[i], "%u.%u.%u", &a1, &b1, &c1) != 3) continue;
		char bcast[32];
		sprintf_s(bcast, "%u.%u.%u.255", a1, b1, c1);
		to.sin_addr.s_addr = inet_addr(bcast);
		if (to.sin_addr.s_addr == INADDR_NONE) continue;
		sendto(s, (const char*)&q, sizeof(q), 0, (sockaddr*)&to, sizeof(to));
	}

	// 本机自己也可能开着房（同一台机器开两个窗口调试），单播问一下回环
	to.sin_addr.s_addr = inet_addr("127.0.0.1");
	sendto(s, (const char*)&q, sizeof(q), 0, (sockaddr*)&to, sizeof(to));
#endif
}

// ---------------------------------------------------------------------------
// 两个点分地址是不是同一 /24 网段（同一台机器上常有好几块网卡，得挑能通的那块）
// ---------------------------------------------------------------------------
static bool scanSameSubnet(const char* x, const char* y)
{
	unsigned a1 = 0, b1 = 0, c1 = 0, a2 = 0, b2 = 0, c2 = 0;
	if (sscanf_s(x, "%u.%u.%u", &a1, &b1, &c1) != 3) return false;
	if (sscanf_s(y, "%u.%u.%u", &a2, &b2, &c2) != 3) return false;
	return (a1 == a2 && b1 == b2 && c1 == c2);
}

// ---------------------------------------------------------------------------
// 找房的人：每帧收答复、记进列表（同一个 IP 只记一次，满了就不再加）
// ---------------------------------------------------------------------------
void netScanPump()
{
#ifndef NET_DISABLED
	if (!gScanRunning || gScanSock == INVALID_SOCKET) return;

	while (true) {
		char buf[256];
		sockaddr_in from;
		int fromLen = (int)sizeof(from);
		int n = recvfrom(gScanSock, buf, (int)sizeof(buf), 0, (sockaddr*)&from, &fromLen);
		if (n <= 0) break;
		if (n < (int)sizeof(NetScanPkt)) continue;
		NetScanPkt* p = (NetScanPkt*)buf;
		if (p->magic != NET_SCAN_MAGIC || p->kind != NET_SCAN_ANSWER) continue;

		// 先在「房主报上来的所有地址」里挑一个：优先和我同一 /24 段的，
		// 都不在同一段就用第一个（单网卡 / 同机自测就是它）
		char cand[24];
		strncpy_s(cand, sizeof(cand), inet_ntoa(from.sin_addr), _TRUNCATE);
		{
			char mine[4][32] = { {0} };
			int mn = netLocalIPv4(mine, 4);
			bool got = false;					// 是否已经有一个「兜底」候选
			for (int k = 0; k < (int)p->addrCount && k < 4; k++) {
				in_addr a;
				a.s_addr = p->addrs[k];
				const char* s = inet_ntoa(a);
				if (s == NULL || s[0] == '\0') continue;

				bool same = false;
				for (int m = 0; m < mn; m++) {
					if (scanSameSubnet(mine[m], s)) { same = true; break; }
				}
				if (same) {						// 同网段：直接用它，最可能连得通
					strncpy_s(cand, sizeof(cand), s, _TRUNCATE);
					got = false;
					break;
				}
				if (!got) {						// 先记下第一个不同网段的当兜底
					strncpy_s(cand, sizeof(cand), s, _TRUNCATE);
					got = true;
				}
			}
		}

		// 去重：同一台机器有几块网卡就会回好几份，用 hostId 认出来是同一个房
		bool sameSubnet = false;
		{
			char mine[4][32] = { {0} };
			int mn = netLocalIPv4(mine, 4);
			for (int k = 0; k < mn; k++) {
				if (scanSameSubnet(mine[k], cand)) { sameSubnet = true; break; }
			}
		}

		int exist = -1;
		for (int i = 0; i < gHitCount; i++) {
			if (gHits[i].hostId == p->hostId) { exist = i; break; }
			if (strcmp(gHits[i].ip, cand) == 0) { exist = i; break; }
		}
		if (exist >= 0) {
			if (sameSubnet) {
				strncpy_s(gHits[exist].ip, sizeof(gHits[exist].ip), cand, _TRUNCATE);
				gHits[exist].hostId = p->hostId;
			}
			continue;
		}
		if (gHitCount >= 10) continue;

		NetScanHit& h = gHits[gHitCount++];
		strncpy_s(h.ip, sizeof(h.ip), cand, _TRUNCATE);
		h.mode = p->mode;
		h.bo = p->bo;
		h.players = p->players;
		h.hostId = p->hostId;
	}

	if ((double)GetTickCount64() > gScanDeadline) {
		gScanRunning = false;
		if (gScanSock != INVALID_SOCKET) { closesocket(gScanSock); gScanSock = INVALID_SOCKET; }
		std::cout << "[联机] 扫描结束，找到 " << gHitCount << " 个房间" << std::endl;
	}
#endif
}

bool netScanRunning() { return gScanRunning; }
int  netScanCount()   { return gHitCount; }
const char* netScanIP(int i)   { return (i >= 0 && i < gHitCount) ? gHits[i].ip : ""; }
int  netScanMode(int i) { return (i >= 0 && i < gHitCount) ? gHits[i].mode : 0; }
int  netScanBo(int i)   { return (i >= 0 && i < gHitCount) ? gHits[i].bo : 0; }
int  netScanPlayers(int i) { return (i >= 0 && i < gHitCount) ? gHits[i].players : 0; }

// ---------------------------------------------------------------------------
// 远程联机：向中继要一份「现在开着哪些房」的清单
//
// 为什么是同步的：这一步只在用户点「刷新房间」时跑一次，跑完就关连接，
// 不像对局那样每帧都要收发。给它 0.8 秒的总预算，超时就当没找到，
// 卡顿上限也就这么长；换来的是「不用为它维护一整套异步状态机」。
// ---------------------------------------------------------------------------
static char gRelayCode[20][8];
static int  gRelayBo[20];
static int  gRelayPlayers[20];
static int  gRelayMode[20];
static int  gRelayListCount = 0;

static bool relayRecvAll(SOCKET s, char* buf, int need)
{
	int got = 0;
	while (got < need) {
		int n = recv(s, buf + got, need - got, 0);
		if (n <= 0) return false;
		got += n;
	}
	return true;
}

// 参数：addr —— const char*，"主机:端口"（省略端口按 NET_RELAY_PORT）
//       timeoutSec —— float，整轮预算秒数
// 返回：int，拿到几个房间（同时写进 gRelayCode 等，最多 20）
int netRelayListRooms(const char* addr, float timeoutSec)
{
	gRelayListCount = 0;
#ifndef NET_DISABLED
	if (addr == NULL || addr[0] == '\0') return 0;

	char host[192];
	uint16_t port = NET_RELAY_PORT;
	const char* colon = strrchr(addr, ':');
	if (colon != NULL) {
		size_t hl = (size_t)(colon - addr);
		if (hl >= sizeof(host)) return 0;
		memcpy(host, addr, hl);
		host[hl] = '\0';
		int p = atoi(colon + 1);
		if (p > 0 && p < 65536) port = (uint16_t)p;
	}
	else {
		strncpy_s(host, sizeof(host), addr, _TRUNCATE);
	}

	scanWsaUp();
	addrinfo hints;
	memset(&hints, 0, sizeof(hints));
	hints.ai_family = AF_INET;
	hints.ai_socktype = SOCK_STREAM;
	addrinfo* res = NULL;
	if (getaddrinfo(host, NULL, &hints, &res) != 0 || res == NULL) return 0;

	sockaddr_in sa;
	memset(&sa, 0, sizeof(sa));
	sa.sin_family = AF_INET;
	sa.sin_addr = ((sockaddr_in*)res->ai_addr)->sin_addr;
	sa.sin_port = htons(port);
	freeaddrinfo(res);

	SOCKET s = socket(AF_INET, SOCK_STREAM, 0);
	if (s == INVALID_SOCKET) return 0;

	u_long nb = 1;
	ioctlsocket(s, FIONBIO, &nb);
	bool ok = false;
	if (connect(s, (sockaddr*)&sa, sizeof(sa)) == 0) {
		ok = true;									// 本机/局域网：直接就通了
	}
	else if (WSAGetLastError() == WSAEWOULDBLOCK) {
		// 这里手写 fd_set 而不用 FD_ZERO/FD_SET 宏：那套宏在 winsock2.h 里靠 FAR 展开，
		// 本工程 include 顺序（Angel.h 在前面）会让 FAR 变成未定义标识符，编译直接报错
		fd_set wf;
		memset(&wf, 0, sizeof(wf));
		wf.fd_count = 1;
		wf.fd_array[0] = s;
		timeval tv;
		tv.tv_sec = (long)timeoutSec;
		tv.tv_usec = 0;
		if (select(0, NULL, &wf, NULL, &tv) > 0) {
			int err = 0;
			int len = (int)sizeof(err);
			getsockopt(s, SOL_SOCKET, SO_ERROR, (char*)&err, &len);
			ok = (err == 0);
		}
	}
	if (!ok) { closesocket(s); return 0; }

	nb = 0;
	ioctlsocket(s, FIONBIO, &nb);
	DWORD tmo = (DWORD)(timeoutSec * 1000.0f);
	setsockopt(s, SOL_SOCKET, SO_RCVTIMEO, (const char*)&tmo, sizeof(tmo));
	setsockopt(s, SOL_SOCKET, SO_SNDTIMEO, (const char*)&tmo, sizeof(tmo));

	// 发 [4 字节小端长度=1][类型 5 LIST]
	char frame[5];
	frame[0] = 1; frame[1] = 0; frame[2] = 0; frame[3] = 0;
	frame[4] = 5;
	if (send(s, frame, 5, 0) != 5) { closesocket(s); return 0; }

	char head[4];
	if (!relayRecvAll(s, head, 4)) { closesocket(s); return 0; }
	int len = (int)(unsigned char)head[0] | ((int)(unsigned char)head[1] << 8)
		| ((int)(unsigned char)head[2] << 16) | ((int)(unsigned char)head[3] << 24);
	if (len < 1 || len > 512) { closesocket(s); return 0; }

	char body[512];
	if (!relayRecvAll(s, body, len)) { closesocket(s); return 0; }
	closesocket(s);

	if (body[0] != 21) return 0;					// S_LIST
	int cnt = (unsigned char)body[1];
	if (cnt > 20) cnt = 20;
	for (int i = 0; i < cnt; i++) {
		const char* p = body + 2 + i * 9;
		if (p + 9 > body + len) break;
		memcpy(gRelayCode[gRelayListCount], p, 6);
		gRelayCode[gRelayListCount][6] = '\0';
		gRelayBo[gRelayListCount] = (unsigned char)p[6];
		gRelayPlayers[gRelayListCount] = (unsigned char)p[7];
		gRelayMode[gRelayListCount] = (unsigned char)p[8];
		gRelayListCount++;
	}
	std::cout << "[联机] 服务器上有 " << gRelayListCount << " 个房间" << std::endl;
#endif
	return gRelayListCount;
}

int  netRelayListCount() { return gRelayListCount; }
const char* netRelayListCode(int i) { return (i >= 0 && i < gRelayListCount) ? gRelayCode[i] : ""; }
int  netRelayListBo(int i) { return (i >= 0 && i < gRelayListCount) ? gRelayBo[i] : 0; }
int  netRelayListPlayers(int i) { return (i >= 0 && i < gRelayListCount) ? gRelayPlayers[i] : 0; }
int  netRelayListMode(int i) { return (i >= 0 && i < gRelayListCount) ? gRelayMode[i] : 0; }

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

// ---------------------------------------------------------------------------
// 服务器联机（走中继 + 房间号，ngrok 也能用）
// 为什么单独两条：UDP 那条是「直接连对方 IP」，这条是「先连服务器、再按房间号配对」，
// 传输层换成 NetTcp，上面的锁步/快照/重赛一行都不用改。
// ---------------------------------------------------------------------------
// 参数：serverAddr —— const char*，中继地址
//       bo         —— int，赛制「整场打几局」：1（单局）/ 3 / 5 / 7，建房时定，之后广播给所有人
bool netBeginServerHost(const char* serverAddr, int bo)
{
#ifndef NET_DISABLED
	netShutdown();
	if (bo != 1 && bo != 3 && bo != 5 && bo != 7) bo = 3;
	gBo = (uint8_t)bo;
	NetTcp* s = new NetTcp();
	if (!s->startRelayHost(serverAddr, bo)) {
		std::cout << "[联机] 连服务器失败：" << s->lastError() << std::endl;
		delete s;
		return false;
	}
	gNet = s;
	gIsHost = true;
	netHostAuthority = true;			// 中继主机：道具赛的流程由我推进
	gLocalSide = 0;
	gMySlot = 0;
	gPlaySide[0] = 0;
	gPlaySide[1] = -1;
	gMyPlaySide = 0;
	gAmPlaying = true;
	gPhase = NET_ROOM_WAIT;
	gRoomCount = 0;
	gBenchCount = 0;
	std::cout << "[联机] 正在连服务器 " << serverAddr << " （建房，BO" << bo << "）…" << std::endl;
	return true;
#else
	(void)serverAddr; (void)bo;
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
	netHostAuthority = false;			// 中继客机：道具赛只照抄主机快照
	gLocalSide = 1;
	gMySlot = -1;					// 等服务器 S_JOINED 告诉我们坐几号
	gMyPlaySide = -1;
	gAmPlaying = false;
	gPhase = NET_ROOM_WAIT;
	gRoomCount = 0;
	gBenchCount = 0;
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

// ---------------------------------------------------------------------------
// 本地角色：我在不在场上、在球台哪一侧
// 座位号（谁）和球台侧（在哪）是两回事，换算就在这一处做
// ---------------------------------------------------------------------------
static void syncLocalRole()
{
	gMyPlaySide = -1;
	if (gMySlot >= 0) {
		if (gMySlot == gPlaySide[0])      gMyPlaySide = 0;
		else if (gMySlot == gPlaySide[1]) gMyPlaySide = 1;
	}
	gAmPlaying = (gMyPlaySide >= 0);
	gLocalSide = gMyPlaySide;			// 观战就是 -1，日志/相机都照这个判断
}

// ---------------------------------------------------------------------------
// 主机：重新排座位
// 规则：场上两个人只要还在房里，就保持原位（赢家守擂靠的就是这个）；
//       少一个就从在座的人里按座位号顺序补；剩下的按座位号排队。
// ---------------------------------------------------------------------------
static void hostRebuildSeats()
{
#ifndef NET_DISABLED
	NetTcp* t = dynamic_cast<NetTcp*>(gNet);
	if (t == NULL) return;
	int keep[2] = { -1, -1 };
	for (int i = 0; i < 2; i++) {
		int s = gPlaySide[i];
		if (s >= 0 && s < NET_MAX_MEMBERS && t->memberPresent(s)) keep[i] = s;
	}
	if (keep[0] >= 0 && keep[0] == keep[1]) keep[1] = -1;

	bool used[NET_MAX_MEMBERS] = { false, false, false, false, false, false };
	for (int i = 0; i < 2; i++) if (keep[i] >= 0) used[keep[i]] = true;

	for (int i = 0; i < 2; i++) {
		if (keep[i] >= 0) { gPlaySide[i] = keep[i]; continue; }
		int pick = -1;
		for (int s = 0; s < NET_MAX_MEMBERS && pick < 0; s++)
			if (t->memberPresent(s) && !used[s]) pick = s;
		gPlaySide[i] = pick;
		if (pick >= 0) used[pick] = true;
	}

	gBenchCount = 0;
	for (int s = 0; s < NET_MAX_MEMBERS; s++) {
		if (!t->memberPresent(s)) continue;
		if (s == gPlaySide[0] || s == gPlaySide[1]) continue;
		gBench[gBenchCount++] = s;
	}
#endif
}

// ---------------------------------------------------------------------------
// 主机：把成员表广播出去（本地也留一份，菜单直接读）
// ---------------------------------------------------------------------------
static void hostBroadcastRoom()
{
#ifndef NET_DISABLED
	NetTcp* t = dynamic_cast<NetTcp*>(gNet);
	if (t == NULL) return;

	NetRoomPkt p;
	memset(&p, 0, sizeof(p));
	p.bo = gBo;
	p.phase = gPhase;
	// 模式是房主建房时定的，全房统一：这里把本机当前模式顺带广播下去
	p.itemMode = itemMode ? 1 : 0;
	p.playing[0] = (uint8_t)(gPlaySide[0] < 0 ? 0 : gPlaySide[0]);
	p.playing[1] = (uint8_t)(gPlaySide[1] < 0 ? 1 : gPlaySide[1]);

	int n = 0;
	for (int s = 0; s < NET_MAX_MEMBERS; s++) {
		if (!t->memberPresent(s)) continue;
		NetMemberInfo& m = p.m[n++];
		m.slot = (uint8_t)s;
		m.flags = NET_MB_PRESENT;
		if (s == gPlaySide[0] || s == gPlaySide[1]) m.flags |= NET_MB_PLAYING;
		if (s == 0) m.flags |= NET_MB_HOST;
		if (gMemberLookOk[s]) memcpy(m.look, gMemberLook[s], 8);
		m.roundWins = (int16_t)((s == gPlaySide[0]) ? match.roundsPlayer
							: ((s == gPlaySide[1]) ? match.roundsAI : 0));
	}
	p.count = (uint8_t)n;
	t->submitRoom(p);

	gRoomCount = n;
	memcpy(gRoomMem, p.m, sizeof(p.m));		// p.m 固定 4 个，本地缓存也固定 4 个
	syncLocalRole();
#endif
}

// ---------------------------------------------------------------------------
// 主机：一场打完（BO 分出胜负）→ 赢家守擂、输家坐椅子、队首顶上
// 只有在「排在椅子上还有人」时才换人；没人排队就是这两个人接着打。
// ---------------------------------------------------------------------------
static void hostRotateAfterMatch()
{
#ifndef NET_DISABLED
	if (gPlaySide[0] < 0 || gPlaySide[1] < 0) return;

	int winnerSide = (match.roundsPlayer > match.roundsAI) ? 0 : 1;
	int winnerSlot = gPlaySide[winnerSide];
	int loserSlot  = gPlaySide[1 - winnerSide];

	if (loserSlot >= 0 && gBenchCount < NET_MAX_MEMBERS)
		gBench[gBenchCount++] = loserSlot;			// 输家排到队尾

	if (gBenchCount > 0) {
		gPlaySide[1 - winnerSide] = gBench[0];		// 队首坐到输家腾出来的那一侧
		for (int i = 1; i < gBenchCount; i++) gBench[i - 1] = gBench[i];
		gBenchCount--;
	}
	else {
		gPlaySide[1 - winnerSide] = loserSlot;		// 没人排队，原班人马再来一场
	}
	gPlaySide[winnerSide] = winnerSlot;				// 赢家留场，位置不变

	gPhase = NET_ROOM_PLAY;
	gOverHandled = true;
	syncLocalRole();
	std::cout << "[联机] 一场结束：赢家 " << winnerSlot << " 号位守擂，"
		<< "下一场 " << gPlaySide[0] << " vs " << gPlaySide[1] << std::endl;
	hostBroadcastRoom();
	netBeginMatchNow();
#endif
}

// ---- 多人房间的对外查询（菜单 / HUD 用）----
int netMySlot() { return gMySlot; }
int netLocalPlaySide() { return gMyPlaySide; }
bool netAmPlaying() { return gAmPlaying; }
int netRoomBo() { return (int)gBo; }
int netRoomPhase() { return (int)gPhase; }

int netRoomMemberCount()
{
#ifndef NET_DISABLED
	NetTcp* t = dynamic_cast<NetTcp*>(gNet);
	if (t != NULL) return t->memberCount();
#endif
	return gRoomCount;
}

bool netRoomMemberAt(int idx, NetMemberInfo& out)
{
	if (idx < 0 || idx >= NET_MAX_MEMBERS) return false;

	// 客机：主机发来的成员表是权威，照它显示
	if (gRoomCount > 0 && idx < gRoomCount) {
		out = gRoomMem[idx];
		return true;
	}
	// 主机 / 还没收到成员表：直接按「谁连着线」现场拼
#ifndef NET_DISABLED
	if (gNet == NULL) return false;
	NetTcp* t = dynamic_cast<NetTcp*>(gNet);
	if (t == NULL) return false;
	int n = 0;
	for (int s = 0; s < NET_MAX_MEMBERS; s++) {
		if (!t->memberPresent(s)) continue;
		if (n != idx) { n++; continue; }
		memset(&out, 0, sizeof(out));
		out.slot = (uint8_t)s;
		out.flags = NET_MB_PRESENT;
		if (s == gPlaySide[0] || s == gPlaySide[1]) out.flags |= NET_MB_PLAYING;
		if (s == 0) out.flags |= NET_MB_HOST;
		if (gMemberLookOk[s]) memcpy(out.look, gMemberLook[s], 8);
		return true;
	}
#endif
	return false;
}

int netRttMs()
{
#ifndef NET_DISABLED
	NetTcp* t = dynamic_cast<NetTcp*>(gNet);
	if (t != NULL) return t->rttMs();
	NetUdp* u = dynamic_cast<NetUdp*>(gNet);
	if (u != NULL) return u->rttMs();
#endif
	return -1;
}

// 离开房间：客机/观战者 = 退出，房间还在；房主 = 解散整个房间
void netLeaveRoom()
{
	if (gInMatch) {
		matchSetNetMode(false, 0, false);
		gInMatch = false;
	}
	netShutdown();
	gMySlot = -1;
	gMyPlaySide = -1;
	gAmPlaying = false;
	gRoomCount = 0;
	gBenchCount = 0;
	gPhase = NET_ROOM_WAIT;
	gOverHandled = false;
}

bool netServerMode()
{
#ifdef NET_DISABLED
	return false;
#else
	return dynamic_cast<NetTcp*>(gNet) != NULL;
#endif
}

void netSendHall(const NetHallPkt& p)
{
#ifndef NET_DISABLED
	NetTcp* t = dynamic_cast<NetTcp*>(gNet);
	if (t != NULL) t->sendHall(p);
#else
	(void)p;
#endif
}

bool netPollHall(NetHallPkt& out, int& fromSlot)
{
#ifndef NET_DISABLED
	NetTcp* t = dynamic_cast<NetTcp*>(gNet);
	if (t != NULL) return t->pollHall(out, fromSlot);
#else
	(void)out; (void)fromSlot;
#endif
	return false;
}

void netSendHallBack()
{
#ifndef NET_DISABLED
	NetTcp* t = dynamic_cast<NetTcp*>(gNet);
	if (t != NULL) t->sendHallBack();
#endif
}

bool netTakeHallBack()
{
#ifndef NET_DISABLED
	NetTcp* t = dynamic_cast<NetTcp*>(gNet);
	if (t != NULL) return t->polledHallBack();
#endif
	return false;
}

void netEndMatchKeepSession()
{
#ifndef NET_DISABLED
	if (gInMatch) {
		matchSetNetMode(false, 0, false);
		gInMatch = false;
	}
	gRematch = NR_NONE;
	gRematchT = 0.0f;
	gOverHandled = false;
	gRotateT = 0.0f;
	gPeerGone = false;
	gPhase = NET_ROOM_WAIT;
	gMatchHost = false;
	gMatchOpponentSlot = -1;
	gMatchId = 0;
	NetTcp* t = dynamic_cast<NetTcp*>(gNet);
	if (t != NULL) {
		t->setMatchPair(-1, -1);
		t->setMatchId(0);
		t->clearMatchBuffers();
	}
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
static void startMatchCore(bool keepTcpStream)
{
	matchSetNetMode(true, gMyPlaySide, gMatchHost);		// 在场上：0/1 是我这一侧；-1 表示观战（两侧都听网络）
	// 局域网球台：模式 / 赛制 / 对局编号从球台设置带进来，两边一致
	if (gLanSession) {
		itemMode = gLanCfgItem;
		gBo = (uint8_t)((gLanCfgBo == 1 || gLanCfgBo == 3 || gLanCfgBo == 5 || gLanCfgBo == 7) ? gLanCfgBo : 3);
		gMatchId = gLanCfgMatchId;
	}
	// 赛制用球台/房间定的 BO（整场打几局），盖掉设置页里的单机偏好
	if (gBo == 1 || gBo == 3 || gBo == 5 || gBo == 7) matchBestOf = (int)gBo;
	{
		NetTcp* tc = dynamic_cast<NetTcp*>(gNet);
		if (tc != NULL) tc->setMatchId(gLobbyMode ? gMatchId : (uint32_t)0);
	}
	matchStart();

	// 传输层里还压着上一局的 tick、旧快照、旧「再来一局」消息，先清掉再让 tick 从 1 重数。
	// 远程球馆模式保留 TCP 接收缓冲（里面还有大厅包和其他人的帧），只清对局缓冲。
	if (keepTcpStream) {
#ifndef NET_DISABLED
		NetTcp* t = dynamic_cast<NetTcp*>(gNet);
		if (t != NULL) t->clearMatchBuffers();
#endif
	}
	else {
		gNet->resetStream();
		gUdpInQ.clear();
		memset(&gUdpLastIn, 0, sizeof(gUdpLastIn));
		gUdpHasLastIn = false;
	}

	gAccum = 0.0;
	gSnapTick = 0;
	gClientFrame = 0;
	for (int i = 0; i < NET_MAX_MEMBERS; i++) gSlotTick[i] = 0;
	gHostTick = 0;
	gPendingLaunch = BallLaunchRecord();
	gPendingLaunchTick = 0;
	gClientLaunchSeq = 0;
	gClientBallTick = 0;
	gClientLastSnapTick = 0;
	gClientBallSimOn = false;
	gClientBallCorrections = 0;
	gClientBallSteps = 0;
	gClientOwnSnaps = 0;
	gClientMoveAccum = 0.0f;
	gClientLastMx = 0;
	gClientLastMz = 0;
	gClientPrevHeld = false;
	gPrevHitter = -1.0f;
	gPrevBounce[0] = gPrevBounce[1] = false;
	gPrevScoreP = 0;
	gPrevScoreAI = 0;
	gPrevItemSfx = itemUseSfxCount();
	gSnapCount = 0;
	gServeQ.clear();
	gSwingQ.clear();
	memset(gRemoteLook, 0xFF, 8);
	gInMatch = true;
	gRematch = NR_NONE;
	gRematchT = 0.0f;
	gOverHandled = false;
	gRotateT = 0.0f;
	gPhase = NET_ROOM_PLAY;
	gStartCount++;

	std::cout << "[联机] 开局（第 " << gStartCount << " 次）："
		<< (gMatchHost ? "我是本场物理主机" : "我是本场客机")
		<< "，座位 " << gMySlot
		<< (gAmPlaying ? "（在场上，球台侧 " : "（在椅子上观战，球台侧 ")
		<< gMyPlaySide << "），赛制 BO" << (int)gBo
		<< (itemMode ? "，道具赛" : "，经典模式") << "，对局号 " << gMatchId << std::endl;
	if (!gLobbyMode && gIsHost) hostBroadcastRoom();
}

void netBeginMatchNow()
{
	if (!gNet->ready()) return;

	// 旧 1v1 兜底：万一会话已连接但成员表还没到，按「房主 0 号位 / 客机 1 号位」补一次角色
	if (!gLobbyMode && gMyPlaySide < 0 && gMySlot >= 0) {
		gPlaySide[0] = 0;
		gPlaySide[1] = 1;
		syncLocalRole();
	}
	gMatchHost = gIsHost;
	startMatchCore(false);
}

void netSetLobbyMode(bool on)
{
	gLobbyMode = on;
#ifndef NET_DISABLED
	NetTcp* t = dynamic_cast<NetTcp*>(gNet);
	if (t != NULL) t->setMatchPair(on ? -1 : 0, on ? -1 : -1);
#else
	(void)on;
#endif
}

bool netLobbyMode() { return gLobbyMode; }

bool netRelayRoomOpen()
{
#ifndef NET_DISABLED
	NetTcp* t = dynamic_cast<NetTcp*>(gNet);
	if (t == NULL) return false;
	if (t->statusCode() == 2) return true;
	return gIsHost && t->statusCode() == 1 && t->roomCode() != NULL && t->roomCode()[0] != '\0';
#else
	return false;
#endif
}

void netBeginLobbyMatch(int item, int bo, int authoritySlot, int opponentSlot, uint32_t matchId)
{
#ifndef NET_DISABLED
	NetTcp* t = dynamic_cast<NetTcp*>(gNet);
	if (t == NULL || !t->ready()) return;
	if (authoritySlot < 0 || authoritySlot >= NET_MAX_MEMBERS) return;
	if (opponentSlot < 0 || opponentSlot >= NET_MAX_MEMBERS) return;

	gLobbyMode = true;
	if (gMySlot < 0) gMySlot = t->mySlotId();
	gBo = (uint8_t)((bo == 1 || bo == 3 || bo == 5 || bo == 7) ? bo : 3);
	itemMode = (item != 0);
	matchBestOf = (int)gBo;
	gPlaySide[0] = authoritySlot;
	gPlaySide[1] = opponentSlot;
	gMatchHost = (gMySlot == authoritySlot);
	gMyPlaySide = (gMySlot == authoritySlot) ? 0 : ((gMySlot == opponentSlot) ? 1 : -1);
	gAmPlaying = (gMyPlaySide >= 0);
	gLocalSide = gMyPlaySide;
	gMatchOpponentSlot = opponentSlot;
	gMatchId = (matchId == 0) ? 1u : matchId;
	t->setMatchPair(authoritySlot, opponentSlot);
	t->setMatchId(gMatchId);
	startMatchCore(true);
#else
	(void)item; (void)bo; (void)authoritySlot; (void)opponentSlot; (void)matchId;
#endif
}

void netSetLanMatchConfig(bool item, int bo, uint32_t matchId)
{
	gLanCfgItem = item;
	gLanCfgBo = (bo == 1 || bo == 3 || bo == 5 || bo == 7) ? bo : 3;
	gLanCfgMatchId = (matchId == 0) ? 1u : matchId;
}

bool netIsMatchHost() { return gMatchHost; }
uint32_t netMatchId() { return gMatchId; }

bool netSlotPresent(int slot)
{
#ifndef NET_DISABLED
	NetTcp* t = dynamic_cast<NetTcp*>(gNet);
	if (t != NULL) return t->slotPresent(slot);
#endif
	(void)slot;
	return false;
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
	if (gLobbyMode) return false;			// 球馆模式：回大厅重新设模式，不整房重赛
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
void netPushServe(int zone, int tier)
{
	if (zone < 0) zone = 0;
	if (zone > 2) zone = 2;
	if (tier < 0) tier = 0;
	if (tier > 2) tier = 2;
	// 沿用原来的 1 字节字段：1 + zone + 3*tier（1..9）
	gServeQ.push_back((uint8_t)(1 + zone + tier * 3));
}

void netPushSwing(int tier, int zone, int action, int timingCode)
{
	if (tier < 0) tier = 0;
	if (tier > 2) tier = 2;
	if (zone < 0) zone = 0;
	if (zone > 2) zone = 2;
	if (action < 0) action = 0;
	if (action > 2) action = 2;
	if (timingCode < 0) timingCode = 0;
	if (timingCode > 4) timingCode = 4;
	// 沿用原来的 1 字节字段：1 + zone + 3*action + 9*tier + 27*timingCode（1..135）
	gSwingQ.push_back((uint8_t)(1 + zone + action * 3 + tier * 9 + timingCode * 27));
}

// 联机输入解码：把打包在 1 字节里的发球 / 击球参数拆开
static void decodeServeInput(int code, int& zone, int& tier)
{
	int v = code - 1;
	if (v < 0) v = 0;
	zone = v % 3;
	tier = (v / 3) % 3;
}

static void decodeSwingInput(int code, int& action, int& zone, int& tier, int& timingCode)
{
	int v = code - 1;
	if (v < 0) v = 0;
	zone = v % 3;
	action = (v / 3) % 3;
	tier = (v / 9) % 3;
	timingCode = (v / 27) % 5;		// 0 甜 / 1 正常早 / 2 正常晚 / 3 勉强早 / 4 勉强晚
}

// 客机只同步「时机档位」，主机按代表性偏差还原连续力度与偏短/偏长
static float timingOffsetFromCode(int timingCode)
{
	switch (timingCode) {
	case 0: return 0.0f;		// 最佳时机：力度 1.10
	case 1: return 0.08f;		// 正常偏早：新曲线力度约 1.04
	case 2: return -0.08f;		// 正常偏晚：新曲线力度约 1.08
	case 3: return 0.20f;		// 勉强偏早：新曲线力度约 0.90
	default: return -0.20f;		// 勉强偏晚：新曲线力度约 0.99
	}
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
	lookApplyBodies();				// 对面小人的身体换成他选的颜色
}

// ---------------------------------------------------------------------------
// 主机：执行各客机发来的按键
// 多人房里可能有两个客机（一个在近端、一个在远端），也可能一个都没有；
// 每个座位一个独立的 tick 游标，按帧号顺序执行，不重复、不串台。
// ---------------------------------------------------------------------------
static void applyRemoteInputs()
{
#ifndef NET_DISABLED
	NetTcp* t = dynamic_cast<NetTcp*>(gNet);
	if (t == NULL) return;

	for (int side = 0; side < 2; side++) {
		int slot = gPlaySide[side];
		if (slot < 0 || slot == gMySlot) continue;		// 自己那一侧由键盘直接控制

		for (int guard = 0; guard < 16; guard++) {
			NetInput in;
			uint32_t h = 0;
			uint32_t next = gSlotTick[slot] + 1;
			if (!t->remoteInputFrom(slot, next, in, h)) break;
			gSlotTick[slot] = next;

			// 收集这个人的外观：成员表 / 给他贴脸 / 染他打过来的球
			memcpy(gMemberLook[slot], in.look, 8);
			gMemberLookOk[slot] = true;
			if (side == 1) adoptRemoteLook(in.look);	// 1v1 兼容：远端就是「对面」

			matchSetTickInput(side, in.mx, in.mz);
			if (in.serve) {
				int z = 0, t = 1;
				decodeServeInput(in.serve, z, t);
				if (match.pickPhase == 1)
					itemPickChoose(side, z);
				else if (match.coinPhase == 1 || match.coinPhase == 2)
					coinAction(side, z == 0 ? 0 : (z == 2 ? 1 : -1));
				else
					sideServe(side, z, t);
			}
			if (in.swing) {
				int act = 1, z = 1, tier = 1, tc = 0;
				decodeSwingInput(in.swing, act, z, tier, tc);
				sideSwingTiered(side, act, z, tier, timingOffsetFromCode(tc));
			}
		}
	}
#endif
}

// ---------------------------------------------------------------------------
// 局域网（NetUdp）：把客机发来的按键从传输层搬进队列
// 说明：NetUdp 的包每次带最近 4 个 tick，这里按 tick 顺序（1,2,3…）全部取出排队，
//       丢一个包下一包会补齐；队列只留最近 16 份，防止卡顿时越积越多。
// ---------------------------------------------------------------------------
static void pumpUdpInputs()
{
#ifndef NET_DISABLED
	NetUdp* u = dynamic_cast<NetUdp*>(gNet);
	if (u == NULL) return;
	for (int guard = 0; guard < 32; guard++) {
		NetInput in;
		uint32_t h = 0;
		uint32_t next = gSlotTick[1] + 1;
		if (!u->remoteInput(next, in, h)) break;
		gSlotTick[1] = next;
		gUdpInQ.push_back(in);
		while (gUdpInQ.size() > 16) gUdpInQ.pop_front();
	}
#endif
}

// 主机：物理 tick 开始前把「客机这一 tick 的输入」摆进比赛层
// 说明：方向键每个 tick 都用当前这份（队列空就沿用上一份，按住不松不会掉速）；
//       发球 / 击球只在拿到新按键的那一个 tick 触发一次。
static void applyUdpTickInput()
{
	if (!gLanSession) return;
	if (!gUdpInQ.empty()) {
		gUdpLastIn = gUdpInQ.front();
		gUdpInQ.pop_front();
		gUdpHasLastIn = true;
		adoptRemoteLook(gUdpLastIn.look);		// 客机的头像 / 球色跟着他的按键过来
	}
	if (!gUdpHasLastIn) {
		matchSetTickInput(1, 0, 0);
		return;
	}
	matchSetTickInput(1, gUdpLastIn.mx, gUdpLastIn.mz);
	if (gUdpLastIn.serve) {
		int z = 0, t = 1;
		decodeServeInput(gUdpLastIn.serve, z, t);
		if (match.pickPhase == 1)
			itemPickChoose(1, z);
		else if (match.coinPhase == 1 || match.coinPhase == 2)
			coinAction(1, z == 0 ? 0 : (z == 2 ? 1 : -1));
		else
			sideServe(1, z, t);
		gUdpLastIn.serve = 0;
	}
	if (gUdpLastIn.swing) {
		int act = 1, z = 1, tier = 1, tc = 0;
		decodeSwingInput(gUdpLastIn.swing, act, z, tier, tc);
		sideSwingTiered(1, act, z, tier, timingOffsetFromCode(tc));
		gUdpLastIn.swing = 0;
	}
}

// ---------------------------------------------------------------------------
// 主机：把当前世界拍成一张快照
// ---------------------------------------------------------------------------
static void sendSnapshot(float dt)
{
	NetSnapshotPkt p;
	memset(&p, 0, sizeof(p));
	gSnapTick++;
	p.tick = gHostTick;
	p.matchId = gMatchId;

	p.ball.x = ball.pos.x;
	p.ball.y = ball.pos.y;
	p.ball.z = ball.pos.z;
	p.ball.vx = ball.vel.x;
	p.ball.vy = ball.vel.y;
	p.ball.vz = ball.vel.z;
	p.ball.lifeTime = ball.lifeTime;
	p.ball.active = ball.active ? 1 : 0;
	p.ball.held = ball.held ? 1 : 0;
	p.ball.lastHitter = (uint8_t)ball.lastHitter;
	p.ball.bounced0 = ball.bouncedOn[0] ? 1 : 0;
	p.ball.bounced1 = ball.bouncedOn[1] ? 1 : 0;
	p.ball.lastBounceSide = (int8_t)ball.lastBounceSide;
	p.ballHash = ballStateHash();

	// 最近一次击球事件：客机看到新序号就在这里本地起飞，不用每帧抄球坐标
	p.launchSeq = gPendingLaunch.seq;
	p.launchTick = gPendingLaunchTick;
	p.launchX = gPendingLaunch.from.x;
	p.launchY = gPendingLaunch.from.y;
	p.launchZ = gPendingLaunch.from.z;
	p.launchVX = gPendingLaunch.vel.x;
	p.launchVY = gPendingLaunch.vel.y;
	p.launchVZ = gPendingLaunch.vel.z;
	p.launchPower = gPendingLaunch.power;
	p.launchHitter = (uint8_t)gPendingLaunch.hitter;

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

	// ---- 道具赛：整条流程（猜球 → 选道具 → 效果到期）都由主机推进 ----
	// 客机不跑 update，所以这里把「进行到哪一步、轮到谁、球拍多大」全打包发过去
	p.coinPhase = (uint8_t)match.coinPhase;
	p.coinServFirst = (uint8_t)match.coinServFirst;
	p.coinClock = match.coinClock;
	p.coinGuesser = (int8_t)match.coinGuesser;
	p.coinHider = (int8_t)match.coinHider;
	p.coinSide = (int8_t)match.coinSide;
	p.coinGuess = (int8_t)match.coinGuess;
	p.pickPhase = (uint8_t)match.pickPhase;
	p.pickTurn = (uint8_t)match.pickTurn;
	p.pickFirst = (uint8_t)match.pickFirst;
	p.pickBroken = (int8_t)match.pickBroken;
	p.pickZone = (int8_t)itemPickZone();
	p.pickGot0 = (int8_t)match.pickGot[0];
	p.pickGot1 = (int8_t)match.pickGot[1];
	p.pickHalf0 = match.pickHalfOf[0] ? 1 : 0;
	p.pickHalf1 = match.pickHalfOf[1] ? 1 : 0;
	p.pickClock = match.pickClock;
	p.itemHeld0 = (int8_t)playerState.itemHeld;
	p.itemHeld1 = (int8_t)aiState.itemHeld;
	p.itemHalf0 = playerState.itemHalf ? 1 : 0;
	p.itemHalf1 = aiState.itemHalf ? 1 : 0;
	p.paddleK0 = playerState.paddleScale;
	p.paddleK1 = aiState.paddleScale;
	p.powerK0 = playerState.powerMul;
	p.powerK1 = aiState.powerMul;

	// 道具效果的剩余回合：客机右边那块状态面板要显示「剩几回合」，倍率本身看不出来
	p.bigTurns0 = (int8_t)playerState.bigTurns;
	p.bigTurns1 = (int8_t)aiState.bigTurns;
	p.shrinkTurns0 = (int8_t)playerState.shrinkTurns;
	p.shrinkTurns1 = (int8_t)aiState.shrinkTurns;
	p.powerTurns0 = (int8_t)playerState.powerTurns;
	p.powerTurns1 = (int8_t)aiState.powerTurns;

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
	// 有人放出道具：客机也响一声，别让对面「凭空」被缩小 / 被加速
	{
		int nowSfx = itemUseSfxCount();
		if (nowSfx != gPrevItemSfx) {
			evt |= 8;
			gPrevItemSfx = nowSfx;
		}
	}
	p.evt = evt;

	(void)dt;
	gNet->submitSnapshot(p);
}

// ---------------------------------------------------------------------------
// 方案 A：客机球同步
//   · 正常对局：本地 ballStep 按主机 tick 推进；主机快照只带「最近击球事件」
//     和「状态哈希」，哈希对不上或落后太多才用主机球状态纠偏；
//   · 持球 / 死球 / 猜球 / 选道具：直接照抄主机球状态，避免客机自己算错流程。
// ---------------------------------------------------------------------------
static void copySnapshotBall(const NetBallSnap& b)
{
	ballApplyState(glm::vec3(b.x, b.y, b.z), glm::vec3(b.vx, b.vy, b.vz),
		b.active != 0, b.held != 0, (int)b.lastHitter,
		b.bounced0 != 0, b.bounced1 != 0, (int)b.lastBounceSide, b.lifeTime);
}

static void stepClientBallTicks(uint32_t count)
{
	for (uint32_t i = 0; i < count && i < 40; i++) {
		if (ball.active) ballStep(NET_TICK_DT);
		gClientBallTick++;
		gClientBallSteps++;
	}
}

static void simulateClientBall(const NetSnapshotPkt& p)
{
	bool localPhase = (p.coinPhase == 0 && p.pickPhase == 0);
	if (!localPhase) {
		// 猜球 / 选道具阶段：流程由主机推进，球位直接照抄
		if (p.launchSeq != 0) gClientLaunchSeq = p.launchSeq;
		copySnapshotBall(p.ball);
		gClientBallTick = p.tick;
		gClientBallSimOn = false;
		return;
	}

	bool newLaunch = (p.launchSeq != 0 && p.launchSeq != gClientLaunchSeq);
	if (newLaunch) {
		// 新的一拍：用主机发来的出球点 + 初速度在本地重新起飞，再追平到当前 tick
		gClientLaunchSeq = p.launchSeq;
		ballLaunch(glm::vec3(p.launchX, p.launchY, p.launchZ),
			glm::vec3(p.launchVX, p.launchVY, p.launchVZ),
			(int)p.launchHitter, p.launchPower);

		uint32_t extra = (p.tick >= p.launchTick) ? (p.tick - p.launchTick) : 0;
		gClientBallTick = p.launchTick;
		if (extra + 1 <= 40) {
			// 主机在击球发生的那个 tick 末尾已经跑过一次 ballStep，所以 +1
			stepClientBallTicks(extra + 1);
			gClientBallTick = p.tick;		// 追平后本地状态对应的就是当前快照 tick
			gClientBallSimOn = true;
		}
		else {
			// 落后太久（比如断网一会儿）：直接用权威状态起飞
			copySnapshotBall(p.ball);
			gClientBallTick = p.tick;
			gClientBallSimOn = (p.ball.active != 0 && p.ball.held == 0);
			gClientBallCorrections++;
			std::cout << "[联机] 客机击球追帧过远，已用主机球状态校正（落后 " << (extra + 1) << " tick）" << std::endl;
		}
	}
	else if (gClientBallSimOn && p.ball.active != 0 && p.ball.held == 0) {
		if (p.tick > gClientBallTick) {
			uint32_t d = p.tick - gClientBallTick;
			if (d <= 40) {
				stepClientBallTicks(d);		// 正常每帧 1~2 tick
			}
			else {
				copySnapshotBall(p.ball);
				gClientBallTick = p.tick;
				gClientBallCorrections++;
				std::cout << "[联机] 客机球模拟落后 " << d << " tick，已用主机球状态校正" << std::endl;
			}
		}
	}
	else {
		// 球在手里 / 死球 / 还没发球：直接照抄；下一拍击球事件来了再本地起飞
		copySnapshotBall(p.ball);
		gClientBallTick = p.tick;
		gClientBallSimOn = (p.ball.active != 0 && p.ball.held == 0);
	}

	// 同一 tick 的确定性指纹核对：对不上才纠偏，平时不打断本地球模拟
	if (gClientBallSimOn && p.tick == gClientBallTick && ballStateHash() != p.ballHash) {
		gClientBallCorrections++;
		if (gClientBallCorrections <= 3 || gClientBallCorrections % 120 == 0) {
			std::cout << "[联机] 客机球状态哈希不一致，已用主机状态纠偏（累计 "
				<< gClientBallCorrections << " 次，tick " << p.tick << "）"
				<< " 本地 位置=(" << ball.pos.x << "," << ball.pos.y << "," << ball.pos.z
				<< ") 速度=(" << ball.vel.x << "," << ball.vel.y << "," << ball.vel.z
				<< ") 活=" << (ball.active ? 1 : 0) << " 飞时=" << ball.lifeTime
				<< " | 主机 位置=(" << p.ball.x << "," << p.ball.y << "," << p.ball.z
				<< ") 速度=(" << p.ball.vx << "," << p.ball.vy << "," << p.ball.vz
				<< ") 活=" << (int)p.ball.active << " 飞时=" << p.ball.lifeTime
				<< std::endl;
		}
		copySnapshotBall(p.ball);
		gClientBallTick = p.tick;
	}
}

// ---------------------------------------------------------------------------
// 客机：把快照照着摆到场景上（方案 A：球本地模拟，自己走位本地预测）
// ---------------------------------------------------------------------------
static void applySnapshot(const NetSnapshotPkt& p)
{
	// 球馆模式换了一对人开打：上一场残留的快照即使还在路上，也靠对局编号认出来丢掉
	if (p.matchId != gMatchId) return;
	// UDP 可能乱序：旧 tick 的快照直接丢掉，别把新状态盖回去
	if (p.tick < gClientLastSnapTick) return;
	gClientLastSnapTick = p.tick;

	// 方案 A：球由本地球物理模拟推进（新击球事件 / 纠偏在这里处理）
	simulateClientBall(p);

	// 玩家位置：自己这一侧本地预测优先，只在挥拍/得分停顿/偏差太大/新一球重置时拉回；
	// 对面位置仍以主机快照为准。
	bool heldStarted = (p.ball.held != 0) && !gClientPrevHeld;
	gClientPrevHeld = (p.ball.held != 0);

	bool own0 = gAmPlaying && gMyPlaySide == 0;
	bool own1 = gAmPlaying && gMyPlaySide == 1;
	{
		glm::vec3 target(p.side[0].x, playerState.pos.y, p.side[0].z);
		float d = glm::length(target - playerState.pos);
		bool force = (p.side[0].swing > 0.0f) || p.pointPause > 0.0f || p.coinPhase > 0
			|| heldStarted || d > 0.9f;
		if (!own0 || force) {
			if (own0) gClientOwnSnaps++;
			playerState.pos.x = p.side[0].x;
			playerState.pos.z = p.side[0].z;
		}
		playerState.swing = p.side[0].swing;
		playerState.swingType = p.side[0].swingType;
	}
	{
		glm::vec3 target(p.side[1].x, aiState.pos.y, p.side[1].z);
		float d = glm::length(target - aiState.pos);
		bool force = (p.side[1].swing > 0.0f) || p.pointPause > 0.0f || p.coinPhase > 0
			|| heldStarted || d > 0.9f;
		if (!own1 || force) {
			if (own1) gClientOwnSnaps++;
			aiState.pos.x = p.side[1].x;
			aiState.pos.z = p.side[1].z;
		}
		// 挥拍进度：swing 是「剩余时间」，越小表示挥得越靠后。
		// 客机本地已经先演了一点，主机快照是权威值但可能比本地旧一帧，
		// 直接照抄会让手臂往回缩一下，所以取两者里更靠后的那个。
		float sw = p.side[1].swing;
		if (aiState.swing > 0.0f && sw > 0.0f && sw > aiState.swing) sw = aiState.swing;
		aiState.swing = sw;
		aiState.swingType = p.side[1].swingType;
	}

	bool scoreChanged = (p.scoreP != match.scorePlayer || p.scoreAI != match.scoreAI);
	match.scorePlayer = p.scoreP;
	match.scoreAI = p.scoreAI;
	match.serveSide = p.serveSide;
	match.over = (p.over != 0);
	// 客机不跑 matchUpdate，gameState 不会自己变成 GS_OVER；
	// 但主机判定整场结束之后，客机也得进结算画面（否则「再来一局」的提示根本没地方显示）
	if (match.over && gameState == GS_PLAYING) gameSetState(GS_OVER);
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

	// ---- 道具赛：流程状态整块照抄主机的 ----
	// 这里的值决定客机画哪一屏（猜球 / 选道具 / 正常对局），以及 HUD 上
	// 「轮到你选」「已选走」「还剩几个回合」这些字，所以必须逐帧跟着主机走。
	match.coinPhase = p.coinPhase;
	match.coinServFirst = p.coinServFirst;
	match.coinClock = p.coinClock;
	match.coinGuesser = p.coinGuesser;
	match.coinHider = p.coinHider;
	match.coinSide = p.coinSide;
	match.coinGuess = p.coinGuess;
	match.pickPhase = p.pickPhase;
	match.pickTurn = p.pickTurn;
	match.pickFirst = p.pickFirst;
	match.pickBroken = p.pickBroken;
	match.pickZone = p.pickZone;
	match.pickGot[0] = p.pickGot0;
	match.pickGot[1] = p.pickGot1;
	match.pickHalfOf[0] = (p.pickHalf0 != 0);
	match.pickHalfOf[1] = (p.pickHalf1 != 0);
	match.pickClock = p.pickClock;

	// 球拍大小、力度倍率、手上道具：客机只显示，不参与判定
	matchApplyNetItemState(p.itemHeld0, p.itemHeld1,
		p.itemHalf0 != 0, p.itemHalf1 != 0,
		p.paddleK0, p.paddleK1, p.powerK0, p.powerK1);

	// 剩余回合一起抄过来，客机右边那块状态面板才显示得出「剩几分」
	matchApplyNetItemTurns(p.bigTurns0, p.bigTurns1,
		p.shrinkTurns0, p.shrinkTurns1,
		p.powerTurns0, p.powerTurns1);

	// 击球 / 落台音效已由客机本地 ballLaunch / ballStep 播放，这里不再重复播；
	// 得分和道具释放仍由主机事件触发。
	if (p.evt & 4) audioPlay("round", 0.5f);
	if (p.evt & 8) audioPlay("item", 0.72f);		// 对面放道具了，这边也听得见

	gSnapCount++;
	if (gSnapCount % 300 == 0) {
		std::cout << "[联机] 客机已收 " << gSnapCount << " 份快照，比分 "
			<< match.scorePlayer << ":" << match.scoreAI
			<< "（本机 side=" << gLocalSide << " inMatch=" << (gInMatch ? 1 : 0)
			<< " 本地球步=" << gClientBallSteps << " 纠偏=" << gClientBallCorrections
			<< " 走位拉回=" << gClientOwnSnaps << "）" << std::endl;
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
	// 方案 A 的职责划分：
	//   主机跑比分、发球/击球判定和固定 120Hz 物理，每帧发快照；
	//   客机本地跑同一套 ballStep（按主机击球事件起飞，状态哈希纠偏），
	//   自己的走位本地预测。两边都不再靠每帧硬抄球坐标。
	netHostAuthority = !(dynamic_cast<NetTcp*>(gNet) != NULL && gNet->ready() && !gMatchHost);

	if (!gInMatch || !gNet->ready()) return;
	// 把「场下坐长椅的人数」推给比赛层：Match 不再直接查成员表（保持 game 不依赖 net）
	{
		int total = netRoomMemberCount();
		int sitters = 0;
		for (int k = 0; k < total; k++) {
			NetMemberInfo mi;
			if (!netRoomMemberAt(k, mi)) continue;
			if ((mi.flags & NET_MB_PLAYING) == 0) sitters++;
		}
		matchSetBenchCount(sitters);
	}
	if (gBot && gMatchHost) botDriveHost(dt);
	if (gRematchBot) rematchBotStep(dt);

	if (gMatchHost) {
		// ---- 主机：吃客机输入 → 固定步长推进 → 发快照 ----
		if (gLanSession) pumpUdpInputs();		// 局域网：客机按键先进队列，下面每个 tick 取一份
		applyRemoteInputs();					// 中继（NetTcp）多人房：按座位执行客机按键

		if (dt > 0.1f) dt = 0.1f;				// 窗口被拖动过就别一次补太多
		gAccum += dt;
		int steps = 0;
		while (gAccum >= NET_TICK_DT && steps < 6) {
			if (gLanSession) applyUdpTickInput();
			gHostTick++;
			uint32_t seqBefore = ballLaunchCount();
			matchUpdate(NET_TICK_DT);
			// 这一 tick 里有人击球 / 发球：记下事件，随下一份快照发给客机本地起飞
			if (ballLaunchCount() != seqBefore) {
				gPendingLaunch = ballLastLaunch();
				gPendingLaunchTick = gHostTick;
			}
			gAccum -= NET_TICK_DT;
			steps++;
		}
		sendSnapshot(dt);

		// ---- 整场打完（BO 分出胜负）→ 停 5 秒看结算，然后轮换 ----
		// 赢家留在场上守擂，输家去椅子上坐，排队第一位顶上；没人排队就原班人马再来。
		if (match.over && !gOverHandled) {
			gOverHandled = true;
			if (gLobbyMode) {
				// 球馆模式：停在结算画面，按 Esc/Tab 回球馆重新选台设模式；不自动排座轮换
				gPhase = NET_ROOM_PLAY;
				std::cout << "[联机] 本场结束（球馆模式，按 Esc/Tab 回球馆）" << std::endl;
			}
			else {
				gPhase = NET_ROOM_ROTATE;
				gRotateT = 0.0f;
				hostBroadcastRoom();
				std::cout << "[联机] 本场结束，5 秒后轮换" << std::endl;
			}
		}
		if (!gLobbyMode && gPhase == NET_ROOM_ROTATE) {
			gRotateT += dt;
			if (gRotateT >= 5.0f) {
				gRotateT = 0.0f;
				hostRotateAfterMatch();
			}
		}
	}
	else {
		// ---- 客机：在场上的才发按键；坐椅子的只收快照 ----
		if (gAmPlaying) {
			NetInput in = gBot ? botInputClient() : captureLocal();
			gClientLastMx = in.mx;
			gClientLastMz = in.mz;
			gClientFrame++;
			gNet->submit(gClientFrame, in, 0, 0);

			// 方案 A：自己这一侧本地先按固定 120Hz 预测走位，不等主机回包
			float mdt = dt;
			if (mdt > 0.05f) mdt = 0.05f;
			gClientMoveAccum += mdt;
			int moveSteps = 0;
			while (gClientMoveAccum >= NET_TICK_DT && moveSteps < 6) {
				matchNetLocalMove(gMyPlaySide, gClientLastMx, gClientLastMz, NET_TICK_DT);
				gClientMoveAccum -= NET_TICK_DT;
				moveSteps++;
			}
		}
		else {
			gClientLastMx = 0;
			gClientLastMz = 0;
		}

		NetSnapshotPkt snap;
		while (gNet->pollSnapshot(snap)) {
			applySnapshot(snap);				// 球本地模拟，自己走位本地预测
		}

		matchVisualTick(dt);					// 本地推挥拍/走路动画，并把本地球位置同步到场景

		// 客机不跑 matchUpdate，相持数字的弹跳倒计时要自己减，否则会一直停在放大状态
		if (match.rallyPopT > 0.0f) {
			match.rallyPopT -= dt;
			if (match.rallyPopT < 0.0f) match.rallyPopT = 0.0f;
		}

		gSnapTick++;							// 客机没有「发送帧」，用同一个计数退出自检
	}

	if (gAutoExitFrames > 0 && gSnapTick >= (uint32_t)gAutoExitFrames) {
		std::cout << "[联机] 自检结束：已跑 " << gSnapTick << " 帧，比分 "
			<< match.scorePlayer << ":" << match.scoreAI;
		if (!gIsHost) {
			std::cout << "，本地球步=" << gClientBallSteps
				<< "，纠偏=" << gClientBallCorrections
				<< "，走位拉回=" << gClientOwnSnaps;
		}
		std::cout << std::endl;
		gQuit = true;
		gAutoExitFrames = 0;
	}
}

void netSetBot(bool on) { gBot = on; }
void netSetAutoExitFrames(int n) { gAutoExitFrames = n; }
bool netShouldQuit() { return gQuit; }
void netSetPeerIP(const char*) {}
