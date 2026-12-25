// ===========================================================================
// net/NetGameNetInfo.cpp —— 联机上层：本机网络信息与远程房间列表
//
// 负责：枚举本机 IPv4（含虚拟网卡识别，供球馆大厅入口页显示本机地址）、
// 以及同步向中继服务器拉取远程房间列表（LIST）。
// 原文件里的旧版局域网「UDP 45680 广播找房扫描」已随旧局域网直连页一起删除：
// 现在找队友/找房统一走局域网球馆大厅（LanLobby）与远程大厅。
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
#ifndef NET_DISABLED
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
#endif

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

#ifndef NET_DISABLED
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
#endif

// 参数：addr —— const char*，"主机:端口"（省略端口按 NET_RELAY_PORT）
//       timeoutSec —— float，整轮预算秒数
// 返回：int，拿到几个房间（同时写进 gRelayCode 等，最多 20）
// 确保 Winsock 已初始化：中继 LIST 只建裸 socket，不一定会先走 NetTcp / NetUdp 的 start
static void netInfoWsaUp()
{
#ifndef NET_DISABLED
	static bool ready = false;
	if (ready) return;
	WSADATA wsa;
	if (WSAStartup(MAKEWORD(2, 2), &wsa) == 0) ready = true;
#endif
}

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

	netInfoWsaUp();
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
