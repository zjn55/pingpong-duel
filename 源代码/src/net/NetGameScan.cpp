// ===========================================================================
// net/NetGameScan.cpp —— 联机上层：网络发现与诊断
//
// 负责：枚举本机 IPv4（含虚拟网卡识别）、打印本机地址、局域网 UDP 找房扫描
// （NetGame 房主应答 / 客户端发现）、以及同步向中继服务器拉取房间列表。
// 共享状态声明见 net/NetGameInternal.h；对外接口由 net/NetGame.h 声明。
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

#include "NetGameInternal.h"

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
bool adapterIsVirtual(const PIP_ADAPTER_ADDRESSES p)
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
void printLocalIPs()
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
void scanWsaUp()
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
void scanSocketsClose()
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
void scanEarOpen()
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
void scanEarPump()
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
bool scanSameSubnet(const char* x, const char* y)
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

bool relayRecvAll(SOCKET s, char* buf, int need)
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
