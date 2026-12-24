// ===========================================================================
// net/LanLobby.cpp —— 局域网联机大厅（见 LanLobby.h 顶部说明）
// ===========================================================================
#include "LanLobby.h"

#ifndef NET_DISABLED
#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
#include <iphlpapi.h>
#endif

#include "NetGame.h"
#include "ServerHost.h"
#include "../game/Appearance.h"
#include "../game/HallWalk.h"
#include "../ui/Menu.h"
#include "../core/Globals.h"
#include "../audio/Audio.h"
#include "../world/Hall.h"

#include <cstdio>
#include <cstring>
#include <cmath>
#include <iostream>

#ifndef NET_DISABLED

// 大厅广播端口（和旧「扫描房间」的 45680、打球的 45678 错开）
#define LAN_HALL_PORT    45682
#define LAN_HALL_MAGIC   0x50414C50u		// "PLAP"（大厅存在包）
#define LAN_HALL_VER     2		// 2：广播包带上身体颜色（bodyRGB）

// 广播标志位
enum
{
	LAN_FL_INVITE = 1,		// 我在 inviteTable 发着对战邀请
	LAN_FL_ACCEPT = 2,		// 我确认了 acceptTable（echo acceptSeq），正在握手
	LAN_FL_LEAVE  = 4		// 我离开大厅了（拜拜包）
};

// 大厅广播包（一条广播 = 我现在的全部状态，不握手、不重传，靠每 60ms 一包续命）
struct LanPresencePkt
{
	uint32_t magic;
	uint16_t ver;
	uint16_t flags;
	uint32_t playerId;
	int32_t  inviteTable;		// -1 = 没发邀请
	uint32_t inviteSeq;
	int32_t  acceptTable;		// -1 = 没在确认
	uint32_t acceptSeq;
	float    x, z;				// 球馆里的脚底位置
	float    yaw;				// 朝向（度）
	uint8_t  bodyR, bodyG, bodyB, pad;	// 外观页选的身体颜色（0~255），联机大厅里用来区分队友
};

// 大厅阶段
enum LanPhase
{
	LP_OFF = 0,
	LP_HALL,			// 在大厅里逛 / 等队友 / 发邀请
	LP_CONNECTING,		// 双方已约定桌号，正在做 NetUdp 握手
	LP_STARTING,		// 握手完成，等主循环把比赛开起来
	LP_MATCH			// 联机对局进行中
};

// ---- 本机状态 ----
static bool     active = false;
static bool     remoteBackend = false;	// true = 走远程中继 TCP 房间；false = 局域网 UDP 广播
static LanPhase phase = LP_OFF;
static SOCKET   sock = INVALID_SOCKET;
static uint32_t myId = 0;
static float    sendTimer = 0.0f;

static int      myInvTable = -1;		// 我发出的邀请在哪张台
static uint32_t myInvSeq = 0;
static float    myInvAge = 0.0f;
static bool     myAccepting = false;	// 我在广播「我确认了」
static int      myAccTable = -1;
static uint32_t myAccSeq = 0;

static int      confirmTable = -1;		// 双方约定的桌号
static int      pendingStart = -1;		// 等主循环取走的开局桌号
static float    connectWait = 0.0f;

// ---- 队友（1v1 只记一个）----
struct PeerState
{
	bool     present;
	uint32_t id;
	char     ip[32];
	glm::vec3 rawPos;
	glm::vec3 pos;
	float    yaw;
	float    shownYaw;
	float    lastSeen;
	glm::vec3 body;				// 队友的身体颜色（0~1）
	int      invTable;
	uint32_t invSeq;
	int      accTable;
	uint32_t accSeq;

	PeerState() : present(false), id(0), rawPos(0.0f), pos(0.0f), yaw(0.0f), shownYaw(0.0f),
		lastSeen(0.0f), body(BODY_SWATCH[0]), invTable(-1), invSeq(0), accTable(-1), accSeq(0)
	{
		ip[0] = '\0';
	}
};
static PeerState peer;

// 第一次开大厅前把 Winsock 拉起来（NetUdp 要等开局才 WSAStartup，大厅比它早）
static void lanWsaUp()
{
	static bool ready = false;
	if (ready) return;
	WSADATA wsa;
	if (WSAStartup(MAKEWORD(2, 2), &wsa) == 0) ready = true;
}

// 已算好的本机广播目标地址（进入大厅时算一次）
#define LAN_MAX_TARGETS 8
static sockaddr_in bcastTarget[LAN_MAX_TARGETS];
static int          bcastCount = 0;

// IP 直连目标 / 自动回复目标（网络字节序，0 = 没有）
static uint32_t directPeerAddr = 0;		// 进入大厅时用户填的对方 IP
static uint32_t replyPeerAddr = 0;		// 收到过对方广播后记住的来源 IP，用来单播回包
static char     directPeerText[32] = "";	// 直连目标的文字形式（日志用）

// 去重后追加一个广播目标
static void addBcastTarget(const sockaddr_in& to)
{
	for (int i = 0; i < bcastCount; i++) {
		if (bcastTarget[i].sin_addr.s_addr == to.sin_addr.s_addr) return;
	}
	if (bcastCount < LAN_MAX_TARGETS) bcastTarget[bcastCount++] = to;
}

// ---------------------------------------------------------------------------
// 准备广播目标：255.255.255.255 + 每块网卡按真实掩码算出的子网广播 + 127.255.255.255
// 说明：原来按 /24 写死成 x.x.x.255，遇到校园网 /20（172.28.144.0~159.255）会算错，
//       这里改成用 GetAdaptersAddresses 的 OnLinkPrefixLength 算真实广播地址。
// ---------------------------------------------------------------------------
static void buildBroadcastTargets()
{
	bcastCount = 0;
	sockaddr_in to;
	memset(&to, 0, sizeof(to));
	to.sin_family = AF_INET;
	to.sin_port = htons(LAN_HALL_PORT);

	to.sin_addr.s_addr = INADDR_BROADCAST;
	addBcastTarget(to);

	ULONG size = 16 * 1024;
	PIP_ADAPTER_ADDRESSES aa = (PIP_ADAPTER_ADDRESSES)malloc(size);
	if (aa != NULL) {
		const ULONG flags = GAA_FLAG_SKIP_ANYCAST | GAA_FLAG_SKIP_MULTICAST | GAA_FLAG_SKIP_DNS_SERVER;
		ULONG ret = GetAdaptersAddresses(AF_INET, flags, NULL, aa, &size);
		if (ret == ERROR_BUFFER_OVERFLOW) {
			free(aa);
			aa = (PIP_ADAPTER_ADDRESSES)malloc(size);
			if (aa != NULL) ret = GetAdaptersAddresses(AF_INET, flags, NULL, aa, &size);
		}
		if (aa != NULL && ret == NO_ERROR) {
			for (PIP_ADAPTER_ADDRESSES p = aa; p != NULL; p = p->Next) {
				if (p->OperStatus != IfOperStatusUp) continue;
				if (p->IfType == IF_TYPE_SOFTWARE_LOOPBACK) continue;
				for (PIP_ADAPTER_UNICAST_ADDRESS u = p->FirstUnicastAddress; u != NULL; u = u->Next) {
					if (u->Address.lpSockaddr == NULL || u->Address.lpSockaddr->sa_family != AF_INET) continue;
					sockaddr_in* sin = (sockaddr_in*)u->Address.lpSockaddr;
					uint32_t ip = ntohl(sin->sin_addr.s_addr);
					unsigned prefix = u->OnLinkPrefixLength;
					if (prefix == 0 || prefix >= 32) continue;			// /32 没有子网广播
					uint32_t mask = 0xFFFFFFFFu << (32 - prefix);
					uint32_t bc = (ip & mask) | ~mask;
					to.sin_addr.s_addr = htonl(bc);
					addBcastTarget(to);
				}
			}
		}
		if (aa != NULL) free(aa);
	}

	// 回环网段的广播地址：同一台电脑开两个窗口调试时也能互相看见
	to.sin_addr.s_addr = inet_addr("127.255.255.255");
	addBcastTarget(to);
}

// 向指定单播地址发一份包（IP 直连用）
static void sendToUcast(const void* data, int len, uint32_t addr)
{
	if (sock == INVALID_SOCKET || addr == 0) return;
	sockaddr_in to;
	memset(&to, 0, sizeof(to));
	to.sin_family = AF_INET;
	to.sin_port = htons(LAN_HALL_PORT);
	to.sin_addr.s_addr = addr;
	sendto(sock, (const char*)data, len, 0, (sockaddr*)&to, sizeof(to));
}

// ---------------------------------------------------------------------------
// 广播当前状态
// 参数：copies —— int，连发几份（状态刚变化时多发几份抗丢包）
// ---------------------------------------------------------------------------
static void sendPresence(int copies)
{
	if (remoteBackend) {
		if (netStatusCode() != 2) return;
		NetHallPkt hp;
		memset(&hp, 0, sizeof(hp));
		hp.flags = 0;
		if (myInvTable >= 0) hp.flags |= LAN_FL_INVITE;
		if (myAccepting) hp.flags |= LAN_FL_ACCEPT;
		hp.playerId = myId;
		hp.inviteTable = myInvTable;
		hp.inviteSeq = myInvSeq;
		hp.acceptTable = myAccepting ? myAccTable : -1;
		hp.acceptSeq = myAccSeq;
		hp.x = hallWalkPos.x;
		hp.z = hallWalkPos.z;
		hp.yaw = hallWalkCamYawDeg();
		hp.bodyR = (uint8_t)(lookLocal.body.r * 255.0f + 0.5f);
		hp.bodyG = (uint8_t)(lookLocal.body.g * 255.0f + 0.5f);
		hp.bodyB = (uint8_t)(lookLocal.body.b * 255.0f + 0.5f);
		netSendHall(hp);		// TCP 可靠，发一份就够（大厅状态每 60ms 覆盖一次）
		return;
	}
	if (sock == INVALID_SOCKET) return;
	LanPresencePkt p;
	memset(&p, 0, sizeof(p));
	p.magic = LAN_HALL_MAGIC;
	p.ver = (uint16_t)LAN_HALL_VER;
	p.flags = 0;
	if (myInvTable >= 0) p.flags |= LAN_FL_INVITE;
	if (myAccepting) p.flags |= LAN_FL_ACCEPT;
	p.playerId = myId;
	p.inviteTable = myInvTable;
	p.inviteSeq = myInvSeq;
	p.acceptTable = myAccepting ? myAccTable : -1;
	p.acceptSeq = myAccSeq;
	p.x = hallWalkPos.x;
	p.z = hallWalkPos.z;
	p.yaw = hallWalkCamYawDeg();
	p.bodyR = (uint8_t)(lookLocal.body.r * 255.0f + 0.5f);
	p.bodyG = (uint8_t)(lookLocal.body.g * 255.0f + 0.5f);
	p.bodyB = (uint8_t)(lookLocal.body.b * 255.0f + 0.5f);

	for (int c = 0; c < copies; c++) {
		for (int i = 0; i < bcastCount; i++) {
			sendto(sock, (const char*)&p, (int)sizeof(p), 0,
				(sockaddr*)&bcastTarget[i], sizeof(bcastTarget[i]));
		}
		// IP 直连：直接单播给指定的对方；对方回包后也直接回到对方来源地址
		sendToUcast(&p, (int)sizeof(p), directPeerAddr);
		if (replyPeerAddr != 0 && replyPeerAddr != directPeerAddr) {
			sendToUcast(&p, (int)sizeof(p), replyPeerAddr);
		}
	}
}

// 广播一句「我离开大厅了」
static void sendLeave()
{
	if (remoteBackend) {
		if (netStatusCode() == 2) {
			NetHallPkt hp;
			memset(&hp, 0, sizeof(hp));
			hp.flags = (uint16_t)LAN_FL_LEAVE;
			hp.playerId = myId;
			hp.inviteTable = -1;
			hp.acceptTable = -1;
			netSendHall(hp);
		}
		return;
	}
	if (sock == INVALID_SOCKET) return;
	LanPresencePkt p;
	memset(&p, 0, sizeof(p));
	p.magic = LAN_HALL_MAGIC;
	p.ver = (uint16_t)LAN_HALL_VER;
	p.flags = (uint16_t)LAN_FL_LEAVE;
	p.playerId = myId;
	p.inviteTable = -1;
	p.acceptTable = -1;
	for (int c = 0; c < 3; c++) {
		for (int i = 0; i < bcastCount; i++) {
			sendto(sock, (const char*)&p, (int)sizeof(p), 0,
				(sockaddr*)&bcastTarget[i], sizeof(bcastTarget[i]));
		}
		sendToUcast(&p, (int)sizeof(p), directPeerAddr);
		if (replyPeerAddr != 0 && replyPeerAddr != directPeerAddr) {
			sendToUcast(&p, (int)sizeof(p), replyPeerAddr);
		}
	}
}

// 清空队友信息（可选带上日志原因）
static void clearPeer(const char* why)
{
	if (peer.present || peer.id != 0) {
		std::cout << "[联机大厅] 队友离开" << (why ? "：" : "") << (why ? why : "") << std::endl;
	}
	peer = PeerState();
	lookRemote.body = BODY_SWATCH[0];	// 队友走了：对面身体颜色回默认原木色
}

// 清掉邀请 / 确认 / 握手这些临时状态（不动队友信息）
static void clearInvites()
{
	myInvTable = -1;
	myInvAge = 0.0f;
	myAccepting = false;
	myAccTable = -1;
	myAccSeq = 0;
	confirmTable = -1;
	pendingStart = -1;
	connectWait = 0.0f;
	if (peer.present) {
		peer.invTable = -1;
		peer.invSeq = 0;
		peer.accTable = -1;
		peer.accSeq = 0;
	}
}

// 我是不是对局主机：玩家 id 小的当主机（近端，算物理）
static bool isHostRole()
{
	if (!peer.present) return false;
	if (remoteBackend) return netIsHost();	// 远程房间：房主就是物理主机
	return myId < peer.id;
}

// 现在是不是正处在「大厅里逛」的状态（能在馆里走动、能接受邀请）
static bool inLobbyHall()
{
	return active && phase == LP_HALL && gameState == GS_HALL;
}

// 握手失败 / 超时：收干净回到大厅
static void abortConnect(const char* why)
{
	std::cout << "[联机大厅] 连接中止：" << why << std::endl;
	if (remoteBackend) {
		if (netInMatch()) netEndMatchKeepSession();
	}
	else if (netStatusCode() != 0 || netInMatch()) {
		netShutdown();
	}
	myAccepting = false;
	myAccTable = -1;
	myAccSeq = 0;
	confirmTable = -1;
	pendingStart = -1;
	connectWait = 0.0f;
	phase = LP_HALL;
}

// ---------------------------------------------------------------------------
// 双方约定在 table 号球台开打：主机开 NetUdp 主机，客机去连主机
// 参数：table   —— int，桌号 0..7
//       echoSeq —— uint32_t，回显「邀请方的邀请序号」，让对方认出这是确认给它的
// ---------------------------------------------------------------------------
static void confirmMatch(int table, uint32_t echoSeq)
{
	if (phase != LP_HALL || !peer.present) return;
	if (table < 0 || table > 7) return;
	bool host = isHostRole();

	myInvTable = -1;					// 已经约上了，不再需要自己的邀请
	myAccepting = true;
	myAccTable = table;
	myAccSeq = echoSeq;
	confirmTable = table;
	pendingStart = -1;
	connectWait = 0.0f;

	if (remoteBackend) {
		// 远程房间的 TCP 会话已经连好了，不用再开 NetUdp；
		// 双方各自确认到同一张台后，直接交给主循环在同桌开局。
		if (netStatusCode() != 2 || netInMatch()) {
			myAccepting = false;
			myAccTable = -1;
			confirmTable = -1;
			phase = LP_HALL;
			return;
		}
		pendingStart = table;
		phase = LP_STARTING;
		connectWait = 0.0f;
		sendPresence(4);
		std::cout << "[远程联机] 约定在 " << table << " 号球台对战，准备开局" << std::endl;
		return;
	}

	bool ok = host ? netLanHost(table) : netLanJoin(peer.ip);
	if (!ok) {
		myAccepting = false;
		myAccTable = -1;
		confirmTable = -1;
		phase = LP_HALL;
		std::cout << "[联机大厅] 开局失败：网络会话建不起来" << std::endl;
		return;
	}
	phase = LP_CONNECTING;
	sendPresence(4);
	std::cout << "[联机大厅] 约定在 " << table << " 号球台对战，我是"
		<< (host ? "主机（近端）" : "客机（远端）") << "，正在握手…" << std::endl;
}

// ---------------------------------------------------------------------------
// 收到一条大厅广播
// ---------------------------------------------------------------------------
static void onPresence(const LanPresencePkt& p, const sockaddr_in& from)
{
	if (p.magic != LAN_HALL_MAGIC || p.ver != (uint16_t)LAN_HALL_VER) return;
	if (p.playerId == myId) return;						// 自己的广播

	// 离开通知
	if (p.flags & LAN_FL_LEAVE) {
		if (peer.present && peer.id == p.playerId) {
			if (phase == LP_CONNECTING || phase == LP_STARTING) abortConnect("对方离开了");
			clearPeer("对方离开了大厅");
		}
		return;
	}

	// 只要收到对方有效的在场包，就记住来源地址：之后回包直接单播给他。
	// 这样跨网段时只需要一方填对方 IP，另一方自动单播回复，不用两边都填。
	// 只在准备接受这个队友（没队友 / 同一个队友 / 旧队友已超时）时更新，避免被第三人抢走回包地址。
	if (!peer.present || peer.id == p.playerId || peer.lastSeen >= 2.5f) {
		if (!remoteBackend) replyPeerAddr = from.sin_addr.s_addr;
	}

	// 只认一个队友：已经有一个在线的队友时，别的 id 的包忽略（1v1 只打一个）
	if (peer.present && peer.id != p.playerId && peer.lastSeen < 2.5f) return;

	if (!peer.present || peer.id != p.playerId) {
		peer = PeerState();
		peer.id = p.playerId;
		if (remoteBackend) {
			snprintf(peer.ip, sizeof(peer.ip), "远程房间");
		}
		else {
			inet_ntop(AF_INET, (const void*)&from.sin_addr, peer.ip, sizeof(peer.ip));
		}
		peer.rawPos = glm::vec3(p.x, 0.0f, p.z);
		peer.pos = peer.rawPos;
		peer.yaw = p.yaw;
		peer.shownYaw = p.yaw;
		std::cout << "[联机大厅] 队友进入大厅：" << peer.ip << "（id " << peer.id << "）" << std::endl;
	}

	peer.present = true;
	peer.lastSeen = 0.0f;
	peer.rawPos = glm::vec3(p.x, 0.0f, p.z);
	peer.yaw = p.yaw;
	glm::vec3 nb(p.bodyR / 255.0f, p.bodyG / 255.0f, p.bodyB / 255.0f);
	bool bodyChanged = (nb.r != lookRemote.body.r || nb.g != lookRemote.body.g || nb.b != lookRemote.body.b
		|| nb.r != peer.body.r || nb.g != peer.body.g || nb.b != peer.body.b);
	peer.body = nb;
	if (bodyChanged) {
		lookRemote.body = nb;			// 联机对局里对面小人用他的身体颜色
		if (netInMatch()) lookApplyBodies();
	}
	peer.invTable = (p.inviteTable >= 0 && p.inviteTable <= 7) ? p.inviteTable : -1;
	peer.invSeq = p.inviteSeq;
	peer.accTable = (p.acceptTable >= 0 && p.acceptTable <= 7) ? p.acceptTable : -1;
	peer.accSeq = p.acceptSeq;
}

// ---------------------------------------------------------------------------
// 把 socket 里已经到的包全部收掉（非阻塞）
// ---------------------------------------------------------------------------
static void pollRecv()
{
	if (remoteBackend) {
		// 远程大厅：从已经连好的中继 TCP 连接里取大厅包
		NetHallPkt hp;
		int fromSlot = -1;
		while (netPollHall(hp, fromSlot)) {
			LanPresencePkt p;
			memset(&p, 0, sizeof(p));
			p.magic = LAN_HALL_MAGIC;
			p.ver = (uint16_t)LAN_HALL_VER;
			p.flags = hp.flags;
			p.playerId = hp.playerId;
			p.inviteTable = hp.inviteTable;
			p.inviteSeq = hp.inviteSeq;
			p.acceptTable = hp.acceptTable;
			p.acceptSeq = hp.acceptSeq;
			p.x = hp.x; p.z = hp.z; p.yaw = hp.yaw;
			p.bodyR = hp.bodyR; p.bodyG = hp.bodyG; p.bodyB = hp.bodyB;
			sockaddr_in from;
			memset(&from, 0, sizeof(from));
			onPresence(p, from);
		}
		return;
	}
	if (sock == INVALID_SOCKET) return;
	static char buf[512];
	while (true) {
		sockaddr_in from;
		int fromLen = (int)sizeof(from);
		int n = recvfrom(sock, buf, (int)sizeof(buf), 0, (sockaddr*)&from, &fromLen);
		if (n <= 0) return;					// 没包了（WSAEWOULDBLOCK）
		if (n < (int)sizeof(LanPresencePkt)) continue;
		LanPresencePkt p;
		memcpy(&p, buf, sizeof(p));
		onPresence(p, from);
	}
}

// 角度差折到 -180~180
static float angDiff(float a, float b)
{
	float d = a - b;
	while (d > 180.0f) d -= 360.0f;
	while (d < -180.0f) d += 360.0f;
	return d;
}

#else	// NET_DISABLED：没有联机时全部空实现

bool lanLobbyAvailable() { return false; }
bool lanLobbyEnter() { return false; }
bool lanLobbyEnterWithIP(const char*) { return false; }
bool lanLobbyEnterRemote() { return false; }
bool lanLobbyRemote() { return false; }
bool lanLobbyDirectTarget(char* out, int maxLen) { if (out != NULL && maxLen > 0) out[0] = '\0'; return false; }
bool lanLobbyDirectWaiting() { return false; }
void lanLobbyLeave() {}
bool lanLobbyActive() { return false; }
void lanLobbyUpdate(float) {}
bool lanLobbyPeerOnline() { return false; }
bool lanLobbyPeerPose(glm::vec3&, float&) { return false; }
bool lanLobbyPeerBody(glm::vec3&) { return false; }
int  lanLobbyInvite(int) { return 0; }
void lanLobbyCancelInvite() {}
int  lanLobbyMyInviteTable() { return -1; }
int  lanLobbyPeerInviteTable() { return -1; }
bool lanLobbyAccept(int) { return false; }
int  lanLobbyPendingStart() { return -1; }
bool lanLobbyConnecting() { return false; }
void lanLobbyOnMatchStarted(int) {}
void lanLobbyReturnToHall() { hallWalkEnter(); }

#endif

// ===========================================================================
// 对外接口（两种编译开关共用）
// ===========================================================================
#ifndef NET_DISABLED

bool lanLobbyAvailable()
{
	return true;
}

// ---------------------------------------------------------------------------
// 进入联机大厅（内部实现）
// 参数：peerIP —— const char*，对方 IPv4；NULL 或空串 = 纯广播自动发现
// ---------------------------------------------------------------------------
static bool enterLobbyInternal(const char* peerIP)
{
	if (active) lanLobbyLeave();
	remoteBackend = false;
	directPeerAddr = 0;
	replyPeerAddr = 0;
	directPeerText[0] = '\0';
	if (peerIP != NULL && peerIP[0] != '\0') {
		uint32_t addr = inet_addr(peerIP);
		if (addr != INADDR_NONE && addr != INADDR_ANY) {
			directPeerAddr = addr;
			snprintf(directPeerText, sizeof(directPeerText), "%s", peerIP);
		}
	}

	// 摇一个本局唯一的玩家 id：进程号 + 开机毫秒数 + 一点随机
	myId = (uint32_t)GetCurrentProcessId() * 2654435761u
		^ (uint32_t)(GetTickCount64() & 0xFFFFFFFFu)
		^ 0x9E3779B9u;
	if (myId == 0) myId = 1;

	// 开 socket：绑定固定端口 + 允许复用（同一台电脑开两个窗口调试时两个都能收到广播）
	lanWsaUp();
	sock = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
	if (sock == INVALID_SOCKET) {
		std::cout << "[联机大厅] 广播 socket 创建失败，只能单机逛馆" << std::endl;
	}
	else {
		BOOL reuse = TRUE;
		setsockopt(sock, SOL_SOCKET, SO_REUSEADDR, (const char*)&reuse, sizeof(reuse));
		BOOL bc = TRUE;
		setsockopt(sock, SOL_SOCKET, SO_BROADCAST, (const char*)&bc, sizeof(bc));

		sockaddr_in a;
		memset(&a, 0, sizeof(a));
		a.sin_family = AF_INET;
		a.sin_addr.s_addr = INADDR_ANY;
		a.sin_port = htons(LAN_HALL_PORT);
		if (bind(sock, (sockaddr*)&a, sizeof(a)) != 0) {
			std::cout << "[联机大厅] 端口 " << LAN_HALL_PORT << " 绑定失败，只能单机逛馆" << std::endl;
			closesocket(sock);
			sock = INVALID_SOCKET;
		}
		else {
			u_long nb = 1;
			ioctlsocket(sock, FIONBIO, &nb);
		}
	}

	peer = PeerState();
	clearInvites();
	phase = LP_HALL;
	active = true;
	sendTimer = 0.0f;
	buildBroadcastTargets();

	hallWalkEnter();				// 直接进馆：用户马上就能在球馆里走动
	sendPresence(3);

	std::cout << "[联机大厅] 已进入联机大厅（id " << myId << "）。同一局域网里点「联机对战」的人会自动出现在这座球馆里" << std::endl;
	{
		NetLocalIP ips[8];
		int n = netLocalIPv4Info(ips, 8);
		for (int i = 0; i < n; i++) {
			std::cout << "[联机大厅] 本机地址：" << ips[i].ip;
			if (ips[i].virtualAdapter) std::cout << "（虚拟网卡，别人连不到，别用这个）";
			std::cout << std::endl;
		}
	}
	{
		std::cout << "[联机大厅] 广播目标：";
		for (int i = 0; i < bcastCount; i++) {
			char bs[32] = { 0 };
			inet_ntop(AF_INET, (const void*)&bcastTarget[i].sin_addr, bs, sizeof(bs));
			if (i > 0) std::cout << " , ";
			std::cout << bs;
		}
		std::cout << std::endl;
	}
	if (directPeerAddr != 0) {
		std::cout << "[联机大厅] IP 直连目标：" << directPeerText
			<< "（对方进入联机大厅后会自动被找到）" << std::endl;
	}
	return true;
}

bool lanLobbyEnter()
{
	return enterLobbyInternal(NULL);
}

bool lanLobbyEnterWithIP(const char* peerIP)
{
	return enterLobbyInternal(peerIP);
}

// ---------------------------------------------------------------------------
// 远程联机：不再开 UDP 广播 socket，直接复用已经连好的中继 TCP 房间
// ---------------------------------------------------------------------------
bool lanLobbyEnterRemote()
{
	if (netStatusCode() != 2) return false;
	if (active) lanLobbyLeave();
	if (sock != INVALID_SOCKET) { closesocket(sock); sock = INVALID_SOCKET; }

	remoteBackend = true;
	directPeerAddr = 0;
	replyPeerAddr = 0;
	directPeerText[0] = '\0';
	myId = (uint32_t)(netMySlot() + 1);		// 主机 1 / 客机 2
	if (myId == 0) myId = 1;

	peer = PeerState();
	clearInvites();
	phase = LP_HALL;
	active = true;
	sendTimer = 0.0f;

	hallWalkEnter();
	sendPresence(3);
	std::cout << "[远程联机] 两人已到齐，进入球馆大厅（id " << myId
		<< "）。选球台发邀请，对方走过来按空格接受即可开打" << std::endl;
	return true;
}

bool lanLobbyRemote()
{
	return active && remoteBackend;
}

bool lanLobbyDirectTarget(char* out, int maxLen)
{
	if (out != NULL && maxLen > 0) {
		if (directPeerText[0] != '\0') snprintf(out, (size_t)maxLen, "%s", directPeerText);
		else out[0] = '\0';
	}
	return directPeerText[0] != '\0';
}

bool lanLobbyDirectWaiting()
{
	return active && directPeerAddr != 0 && !peer.present;
}

// ---------------------------------------------------------------------------
// 离开大厅
// ---------------------------------------------------------------------------
void lanLobbyLeave()
{
	if (!active && sock == INVALID_SOCKET && !remoteBackend) return;
	if (remoteBackend) {
		bool wasHost = netIsHost();
		sendLeave();
		if (netStatusCode() != 0 || netInMatch()) netLeaveRoom();
		if (wasHost) serverHostShutdown();		// 房主退出 = 关掉游戏内开的中继 / 隧道
		peer = PeerState();
		clearInvites();
		directPeerAddr = 0;
		replyPeerAddr = 0;
		directPeerText[0] = '\0';
		remoteBackend = false;
		phase = LP_OFF;
		active = false;
		std::cout << "[远程联机] 已离开房间与球馆大厅" << std::endl;
		return;
	}
	sendLeave();
	if (netStatusCode() != 0 || netInMatch()) netShutdown();
	if (sock != INVALID_SOCKET) {
		closesocket(sock);
		sock = INVALID_SOCKET;
	}
	peer = PeerState();
	clearInvites();
	directPeerAddr = 0;
	replyPeerAddr = 0;
	directPeerText[0] = '\0';
	phase = LP_OFF;
	active = false;
	std::cout << "[联机大厅] 已离开联机大厅" << std::endl;
}

bool lanLobbyActive() { return active; }

bool lanLobbyPeerOnline() { return active && peer.present; }

bool lanLobbyPeerPose(glm::vec3& pos, float& yawDeg)
{
	if (!active || !peer.present) return false;
	pos = peer.pos;
	yawDeg = peer.shownYaw;
	return true;
}

bool lanLobbyPeerBody(glm::vec3& color)
{
	if (!active || !peer.present) return false;
	color = peer.body;
	return true;
}

int lanLobbyMyInviteTable() { return (active && myInvTable >= 0) ? myInvTable : -1; }
int lanLobbyPeerInviteTable() { return (active && peer.present && peer.invTable >= 0) ? peer.invTable : -1; }
bool lanLobbyConnecting() { return active && (phase == LP_CONNECTING || phase == LP_STARTING); }
int lanLobbyPendingStart() { int t = pendingStart; pendingStart = -1; return t; }

// ---------------------------------------------------------------------------
// 发出邀请
// ---------------------------------------------------------------------------
int lanLobbyInvite(int table)
{
	if (!active || phase != LP_HALL) return 0;
	if (!peer.present) return 0;
	if (table < 0 || table > 7) return 0;
	if (myInvTable == table) return 1;		// 已经在邀请这张台了
	myInvTable = table;
	myInvSeq++;
	if (myInvSeq == 0) myInvSeq = 1;
	myInvAge = 0.0f;
	sendPresence(4);
	std::cout << "[联机大厅] 已在 " << table << " 号球台发出对战邀请（序号 " << myInvSeq << "），等对方过来按空格接受" << std::endl;
	return 1;
}

void lanLobbyCancelInvite()
{
	if (myInvTable < 0) return;
	myInvTable = -1;
	myInvAge = 0.0f;
	if (active) {
		sendPresence(3);
		std::cout << "[联机大厅] 已取消对战邀请" << std::endl;
	}
}

// ---------------------------------------------------------------------------
// 接受对方的邀请（我走到了 table 号球台）
// ---------------------------------------------------------------------------
bool lanLobbyAccept(int table)
{
	if (!active || phase != LP_HALL) return false;
	if (!peer.present) return false;
	if (table < 0 || peer.invTable != table) return false;
	confirmMatch(table, peer.invSeq);
	return phase == LP_CONNECTING || phase == LP_STARTING;
}

// ---------------------------------------------------------------------------
// 联机对局真正开局了
// ---------------------------------------------------------------------------
void lanLobbyOnMatchStarted(int table)
{
	if (!active) return;
	phase = LP_MATCH;
	myInvTable = -1;
	myAccepting = false;
	myAccTable = -1;
	myAccSeq = 0;
	confirmTable = -1;
	pendingStart = -1;
	connectWait = 0.0f;
	if (peer.present) {
		peer.invTable = -1;
		peer.invSeq = 0;
		peer.accTable = -1;
		peer.accSeq = 0;
	}
	sendPresence(3);
	std::cout << "[联机大厅] 联机对局开始（" << table << " 号球台）" << std::endl;
}

// ---------------------------------------------------------------------------
// 从 AI 练球 / 联机对局 / 握手失败 回到大厅球馆
// 参数：notifyPeer —— bool，true = 远程模式下顺手通知对面也回大厅（收到对面通知时传 false，避免来回互发）
// ---------------------------------------------------------------------------
static void returnToHallLocal(bool notifyPeer)
{
	if (remoteBackend) {
		if (notifyPeer && phase == LP_MATCH && netStatusCode() == 2) netSendHallBack();
		if (netInMatch()) netEndMatchKeepSession();	// 收掉对局状态，但保留 TCP 房间连接
		clearInvites();
		if (active) {
			phase = LP_HALL;
			sendTimer = 0.0f;
		}
		hallWalkEnter();
		audioLoop("step", 0.0f);
		if (active) sendPresence(2);
		return;
	}
	if (netStatusCode() != 0 || netInMatch()) netShutdown();
	clearInvites();
	if (active) {
		phase = LP_HALL;
		sendTimer = 0.0f;
	}
	hallWalkEnter();
	audioLoop("step", 0.0f);
}

void lanLobbyReturnToHall()
{
	returnToHallLocal(true);
}

// ---------------------------------------------------------------------------
// 每帧更新
// ---------------------------------------------------------------------------
void lanLobbyUpdate(float dt)
{
	if (!active) return;
	if (dt < 0.0f) dt = 0.0f;
	if (dt > 0.25f) dt = 0.25f;

	pollRecv();

	// ---- 远程大厅：对面从对局返回了大厅，也跟着回大厅（TCP 连接保持不断）----
	if (remoteBackend && netTakeHallBack()) {
		if (phase == LP_MATCH || netInMatch()) {
			std::cout << "[远程联机] 对方已回到球馆大厅" << std::endl;
			returnToHallLocal(false);
		}
	}

	// ---- 队友心跳与位置平滑 ----
	if (peer.present) {
		peer.lastSeen += dt;
		if (peer.lastSeen > 2.5f) {
			if (phase == LP_CONNECTING || phase == LP_STARTING) abortConnect("对方掉线了");
			clearPeer("超时未收到广播");
		}
		else {
			// 位置平滑（12 倍速收敛）；一帧瞬移超过半张台就当作刚传送，直接贴过去
			float d2 = (peer.rawPos.x - peer.pos.x) * (peer.rawPos.x - peer.pos.x)
				+ (peer.rawPos.z - peer.pos.z) * (peer.rawPos.z - peer.pos.z);
			if (d2 > 9.0f) peer.pos = peer.rawPos;
			else {
				float k = dt * 12.0f;
				if (k > 1.0f) k = 1.0f;
				peer.pos.x += (peer.rawPos.x - peer.pos.x) * k;
				peer.pos.z += (peer.rawPos.z - peer.pos.z) * k;
			}
			float ky = dt * 14.0f;
			if (ky > 1.0f) ky = 1.0f;
			peer.shownYaw += angDiff(peer.yaw, peer.shownYaw) * ky;
		}
	}

	// ---- 我发出的邀请：超时 / 走远 自动取消 ----
	if (myInvTable >= 0 && phase == LP_HALL) {
		myInvAge += dt;
		if (myInvAge > 30.0f) {
			lanLobbyCancelInvite();
		}
		else if (inLobbyHall() && !menuPageOpen()) {
			// 面板关着还在馆里走动：离开那张球台就当作不邀了
			if (hallWalkNearTable() != myInvTable) lanLobbyCancelInvite();
		}
	}

	// ---- 状态机 ----
	if (phase == LP_HALL) {
		if (peer.present && inLobbyHall()) {
			if (myInvTable >= 0 && peer.invTable == myInvTable) {
				// 两个人互相邀请同一张台 → 直接开打
				confirmMatch(myInvTable, peer.invSeq);
			}
			else if (isHostRole()) {
				// 我是主机：对方（客机）确认了我的邀请
				if (myInvTable >= 0 && peer.accTable == myInvTable && peer.accSeq == myInvSeq) {
					confirmMatch(myInvTable, peer.accSeq);
				}
			}
			else {
				// 我是客机：我邀请的，对方（主机）确认了
				if (myInvTable >= 0 && peer.accTable == myInvTable && peer.accSeq == myInvSeq) {
					confirmMatch(myInvTable, peer.accSeq);
				}
			}
		}
	}
	else if (phase == LP_CONNECTING) {
		connectWait += dt;
		if (netLanReadyTable() >= 0) {
			pendingStart = (confirmTable >= 0) ? confirmTable : netLanReadyTable();
			phase = LP_STARTING;
			connectWait = 0.0f;
			sendPresence(2);
			std::cout << "[联机大厅] 握手完成，准备在 " << pendingStart << " 号球台开局" << std::endl;
		}
		else if (connectWait > 10.0f) {
			abortConnect("等待握手超时");
		}
	}
	else if (phase == LP_STARTING) {
		connectWait += dt;
		if (connectWait > 15.0f) abortConnect("开局超时");
	}

	// ---- 定时广播（约 16 帧每秒）----
	sendTimer += dt;
	if (sendTimer >= 0.06f) {
		sendTimer = 0.0f;
		sendPresence(1);
	}
}

#endif	// NET_DISABLED