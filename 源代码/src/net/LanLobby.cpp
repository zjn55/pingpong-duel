// ===========================================================================
// net/LanLobby.cpp —— 联机球馆大厅：对外接口与共享状态（最多 6 人；局域网 UDP / 远程 TCP 共用一套逻辑）
//
// 原 net/LanLobby.cpp 已按职责拆到同目录：
//   net/LanLobbyNet.cpp    网络层（套接字 / 广播 / 在线包收发 / onPresence / pollRecv）
//   net/LanLobbyMatch.cpp  对局衔接（邀请接受 / 开局握手 / 掉线宽限 / lanLobbyUpdate / 流程钩子）
//   net/LanLobbyInternal.h 共享状态 extern 声明、协议包结构与内部函数原型
// 本文件保留：大厅全部私有状态的「定义」、进入/离开大厅、房间成员与外观查询、邀请接受等对外接口，
// 以及 NET_DISABLED 时的空实现。对外接口由 net/LanLobby.h 声明。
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
#include "../core/Globals.h"

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <cmath>
#include <iostream>

#ifndef NET_DISABLED
#include "LanLobbyInternal.h"
#endif

// ---------------------------------------------------------------------------
// 大厅与流程层（app/GameFlow）、外观（Appearance）、球馆（HallWalk）的边界
//
// 方向：流程层 → 大厅（喂数据 / 取事件）。大厅不再 #include HallWalk / Appearance / Menu：
//   · 本机在馆里的位置/朝向/球衣色/头像 → 流程层每帧用 lanLobbySetLocalPresence 喂进来
//   · 「回大厅」「对手外观变了，刷新人物」→ 大厅只置标志，流程层取走后再去调球馆/外观
// ---------------------------------------------------------------------------
float       locX = 0.0f;			// 本机在球馆里的位置 / 朝向（广播用）
float       locZ = 0.0f;
float       locYaw = 0.0f;
glm::vec3   locBody(0.75f, 0.75f, 0.78f);	// 本机球衣色
int         locAvatar = 0;		// 本机头像 0..7
bool        wantHallEnter = false;	// 大厅请流程层「切回球馆（保留房间）」
bool        wantLookApply = false;	// 对手外观变了：流程层在对局里刷新人物
bool        remoteLookDirty = false;	// 对手外观有新值待流程层取走
glm::vec3   remoteBody(0.75f, 0.75f, 0.78f);
int         remoteAvatar = 0;

// 流程层每帧喂入本机在场数据（位置/朝向/球衣色/头像）
void lanLobbySetLocalPresence(float x, float z, float yawDeg, const glm::vec3& body, int avatar)
{
	locX = x;
	locZ = z;
	locYaw = yawDeg;
	locBody = body;
	locAvatar = avatar;
}

// 取走一次「回大厅」请求（取完清掉）
bool lanLobbyTakeHallEnter()
{
	bool v = wantHallEnter;
	wantHallEnter = false;
	return v;
}

// 取走一次「对手外观变了，需要刷新人物」（取完清掉）
bool lanLobbyTakeLookApply()
{
	bool v = wantLookApply;
	wantLookApply = false;
	return v;
}

// 取走一次对手外观（球衣色 + 头像）；没变过返回 false
bool lanLobbyTakeRemoteLook(glm::vec3& body, int& avatar)
{
	if (!remoteLookDirty) return false;
	body = remoteBody;
	avatar = remoteAvatar;
	remoteLookDirty = false;
	return true;
}

#ifndef NET_DISABLED
// 记下对手外观（球衣色 + 头像）：标脏给流程层取走，并提示刷新
#endif

#ifndef NET_DISABLED

// 大厅广播端口（和扫描房间的 45680、打球的 45678 错开）
#define LAN_HALL_PORT    45682
#define LAN_HALL_MAGIC   0x50414C50u		// "PLAP"
#define LAN_HALL_VER     4			// 4：6 人房 + 公开邀请 + 昵称/头像同步
#define NICK_MAX         12


// ---- 本机状态 ----
bool     active = false;
bool     remoteBackend = false;
LanPhase phase = LP_OFF;
SOCKET   sock = INVALID_SOCKET;
uint32_t myId = 0;
int      myRemoteSlot = -1;
float    sendTimer = 0.0f;
char     myNick[16] = "";	// 玩家自己起的昵称（空 = 界面显示「玩家 N」）

// 昵称过滤：只留字母 / 数字 / '-'，最多 12 个字符；其他字符直接丢掉，避免画出方块
void sanitizeNick(const char* src, char out[16])
{
	int n = 0;
	if (src != NULL) {
		for (const char* p = src; *p != '\0' && n < NICK_MAX; ++p) {
			char c = *p;
			bool ok = (c >= '0' && c <= '9') || (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || c == '-';
			if (ok) out[n++] = c;
		}
	}
	out[n] = '\0';
}

// 我发出的邀请
uint32_t matchSeqCounter = 0;	// 每场对局唯一编号（不能重复：否则上一场残留快照会混进下一场）
int      myInvTable = -1;
uint32_t myInvSeq = 0;
uint32_t myInvTargetId = 0;
bool     myInvItem = false;
int      myInvBo = 3;
uint32_t myInvMatchId = 0;
float    myInvAge = 0.0f;

// 我接受了某人的邀请（对局期间继续广播，保证邀请方一定能收到）
bool     myAccepting = false;
int      myAccTable = -1;
uint32_t myAccSeq = 0;
uint32_t myAccTargetId = 0;
bool     myAccItem = false;		// 接受时记住邀请里的模式/赛制/对局号（公开邀请等发起人确认时还要用）
int      myAccBo = 3;
uint32_t myAccMatchId = 0;
bool     myAccPublicWait = false;	// 公开邀请：已接受，等发起人确认选中我
float    myAccWaitAge = 0.0f;

// 我在打球 / 和 AI 练球
bool     myPlaying = false;
int      myPlayingTable = -1;
bool     myAiPractice = false;
uint32_t myMatchOpponentId = 0;
uint32_t myMatchId = 0;
int      myMatchTable = -1;

// 约定开打的信息
int      confirmTable = -1;
uint32_t confirmOppId = 0;
bool     confirmItem = false;
int      confirmBo = 3;
uint32_t confirmMatchId = 0;
bool     pendingValid = false;
LobbyStartInfo pendingInfo;
float    connectWait = 0.0f;

// ---- 房间里的其他玩家（最多 5 个）----
PeerState peers[PEER_MAX];

// ---- 网络辅助 ----


// 收到一条大厅状态

#else	// NET_DISABLED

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
int  lanLobbyPeerCount() { return 0; }
bool lanLobbyPeerAt(int, uint32_t&, glm::vec3&, float&, glm::vec3&, bool&, int&, bool&) { return false; }
bool lanLobbyPeerOnline() { return false; }
bool lanLobbyPeerPose(glm::vec3&, float&) { return false; }
bool lanLobbyPeerBody(glm::vec3&) { return false; }
int  lanLobbyRoomCount() { return 1; }
int  lanLobbyRoomMax() { return 6; }
int  lanLobbyPlayerNo(uint32_t) { return 1; }
uint32_t lanLobbyMyId() { return 0; }
bool lanLobbyPeerBusy(uint32_t) { return false; }
void lanLobbySetNickname(const char*) {}
const char* lanLobbyMyNickname() { return ""; }
const char* lanLobbyPeerNickname(uint32_t) { return ""; }
int  lanLobbyPeerAvatar(uint32_t) { return 0; }
int  lanLobbyInvite(int, uint32_t, bool, int) { return 0; }
int  lanLobbyInvite(int) { return 0; }
void lanLobbyCancelInvite() {}
int  lanLobbyMyInviteTable() { return -1; }
uint32_t lanLobbyMyInviteTarget() { return 0; }
int  lanLobbyMyInviteItem() { return 0; }
int  lanLobbyMyInviteBo() { return 3; }
bool lanLobbyIncomingInvite(uint32_t*, int*, bool*, int*) { return false; }
int  lanLobbyIncomingInviteCount() { return 0; }
bool lanLobbyIncomingInviteAt(int, uint32_t*, int*, bool*, int*, uint32_t*) { return false; }
int  lanLobbyPeerInviteTable() { return -1; }
bool lanLobbyAccept(int) { return false; }
bool lanLobbyAcceptFrom(uint32_t, int) { return false; }
bool lanLobbyPublicWait() { return false; }
bool lanLobbyActiveInvite(uint32_t&, int&, uint32_t&) { return false; }
bool lanLobbyActiveMatch(uint32_t&, uint32_t&, int&) { return false; }
bool lanLobbyConnecting() { return false; }
bool lanLobbyTakeStart(LobbyStartInfo&) { return false; }
int  lanLobbyPendingStart() { return -1; }
void lanLobbyOnMatchStarted(int) {}
void lanLobbyOnAiPracticeStarted() {}
void lanLobbyReturnToHall() { wantHallEnter = true; }

#endif

// ===========================================================================
// 对外接口（两种编译开关共用）
// ===========================================================================
#ifndef NET_DISABLED

bool lanLobbyAvailable() { return true; }

static bool enterLobbyInternal(const char* peerIP)
{
	if (active) lanLobbyLeave();
	remoteBackend = false;
	myRemoteSlot = -1;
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

	myId = randPlayerId();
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

	for (int i = 0; i < PEER_MAX; i++) peers[i] = PeerState();
	clearLocalInvites();
	myPlaying = false;
	myPlayingTable = -1;
	myAiPractice = false;
	myMatchOpponentId = 0;
	myMatchId = 0;
	myMatchTable = -1;
	phase = LP_HALL;
	active = true;
	sendTimer = 0.0f;
	buildBroadcastTargets();

	// 进馆（切 GS_HALL + hallWalkEnter）由流程层在 lanLobbyEnter 成功后完成
	sendPresence(3);

	std::cout << "[联机大厅] 已进入局域网大厅（id " << myId
		<< "，房间最多 6 人）。同一局域网里点「局域网联机」的人会出现在这座球馆" << std::endl;
	if (directPeerAddr != 0) {
		std::cout << "[联机大厅] IP 直连目标：" << directPeerText << std::endl;
	}
	return true;
}

bool lanLobbyEnter() { return enterLobbyInternal(NULL); }
bool lanLobbyEnterWithIP(const char* peerIP) { return enterLobbyInternal(peerIP); }

bool lanLobbyEnterRemote()
{
	if (!netRelayRoomOpen()) return false;
	if (active) lanLobbyLeave();
	if (sock != INVALID_SOCKET) { closesocket(sock); sock = INVALID_SOCKET; }

	remoteBackend = true;
	myRemoteSlot = netMySlot();
	directPeerAddr = 0;
	replyPeerAddr = 0;
	directPeerText[0] = '\0';
	myId = randPlayerId();

	for (int i = 0; i < PEER_MAX; i++) peers[i] = PeerState();
	clearLocalInvites();
	myPlaying = false;
	myPlayingTable = -1;
	myAiPractice = false;
	myMatchOpponentId = 0;
	myMatchId = 0;
	myMatchTable = -1;
	phase = LP_HALL;
	active = true;
	sendTimer = 0.0f;
	netSetLobbyMode(true);

	// 进馆由流程层在 lanLobbyEnterRemote 返回 true 后完成
	sendPresence(3);
	std::cout << "[远程联机] 已进入远程球馆大厅（座位 " << myRemoteSlot
		<< "，id " << myId << "，房间最多 6 人）。可等人加入，或直接选球台设模式开打" << std::endl;
	return true;
}

bool lanLobbyRemote() { return active && remoteBackend; }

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
	return active && !remoteBackend && directPeerAddr != 0 && peerCountActive() == 0;
}

void lanLobbyLeave()
{
	// 离开大厅：清掉还没被流程层取走的事件，避免下次进馆误用旧状态
	wantHallEnter = false;
	wantLookApply = false;
	remoteLookDirty = false;
	if (!active && sock == INVALID_SOCKET && !remoteBackend) return;
	if (remoteBackend) {
		bool wasHost = netIsHost();
		sendLeave();
		if (netInMatch()) netEndMatchKeepSession();
		if (netStatusCode() != 0 || netInMatch()) netLeaveRoom();
		if (wasHost) serverHostShutdown();
		for (int i = 0; i < PEER_MAX; i++) peers[i] = PeerState();
		clearLocalInvites();
		myPlaying = false;
		myPlayingTable = -1;
		myAiPractice = false;
		myMatchOpponentId = 0;
		myMatchId = 0;
		directPeerAddr = 0;
		replyPeerAddr = 0;
		directPeerText[0] = '\0';
		remoteBackend = false;
		myRemoteSlot = -1;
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
	for (int i = 0; i < PEER_MAX; i++) peers[i] = PeerState();
	clearLocalInvites();
	myPlaying = false;
	myPlayingTable = -1;
	myAiPractice = false;
	myMatchOpponentId = 0;
	myMatchId = 0;
	directPeerAddr = 0;
	replyPeerAddr = 0;
	directPeerText[0] = '\0';
	phase = LP_OFF;
	active = false;
	std::cout << "[联机大厅] 已离开局域网大厅" << std::endl;
}

bool lanLobbyActive() { return active; }

// ---------------------------------------------------------------------------
// 房间人数 / 玩家编号
// ---------------------------------------------------------------------------
int lanLobbyRoomMax() { return ROOM_MAX; }

int lanLobbyRoomCount()
{
	if (!active) return 0;
	if (remoteBackend) {
		int n = netRoomMemberCount();
		if (n < 1) n = 1;
		if (n > ROOM_MAX) n = ROOM_MAX;
		return n;
	}
	int n = 1 + peerCountActive();
	if (n > ROOM_MAX) n = ROOM_MAX;
	return n;
}

int lanLobbyPeerCount() { return active ? peerCountActive() : 0; }

int lanLobbyPlayerNo(uint32_t id)
{
	if (!active) return 1;
	if (remoteBackend) {
		if (id == myId) return (myRemoteSlot >= 0) ? (myRemoteSlot + 1) : 1;
		int idx = findPeerById(id);
		if (idx >= 0 && peers[idx].remoteSlot >= 0) return peers[idx].remoteSlot + 1;
		return 1;
	}
	uint32_t ids[ROOM_MAX];
	int n = 0;
	ids[n++] = myId;
	for (int i = 0; i < PEER_MAX && n < ROOM_MAX; i++) {
		if (peers[i].present) ids[n++] = peers[i].id;
	}
	std::sort(ids, ids + n);
	for (int i = 0; i < n; i++) if (ids[i] == id) return i + 1;
	return 1;
}

uint32_t lanLobbyMyId() { return myId; }

bool lanLobbyPeerBusy(uint32_t id)
{
	int idx = findPeerById(id);
	return idx >= 0 && peerBusy(peers[idx]);
}

void lanLobbySetNickname(const char* name)
{
	char out[16];
	sanitizeNick(name, out);
	if (strcmp(out, myNick) == 0) return;
	memcpy(myNick, out, sizeof(myNick));
	if (active) sendPresence(2);
}

const char* lanLobbyMyNickname() { return myNick; }

const char* lanLobbyPeerNickname(uint32_t id)
{
	int idx = findPeerById(id);
	return (idx >= 0) ? peers[idx].nick : "";
}

int lanLobbyPeerAvatar(uint32_t id)
{
	int idx = findPeerById(id);
	return (idx >= 0) ? peers[idx].avatar : 0;
}

bool lanLobbyPeerAt(int idx, uint32_t& id, glm::vec3& pos, float& yawDeg, glm::vec3& body,
                    bool& busy, int& busyTable, bool& aiPractice)
{
	if (!active) return false;
	int k = 0;
	for (int i = 0; i < PEER_MAX; i++) {
		if (!peers[i].present) continue;
		if (k != idx) { k++; continue; }
		id = peers[i].id;
		pos = peers[i].pos;
		yawDeg = peers[i].shownYaw;
		body = peers[i].body;
		busy = peerBusy(peers[i]);
		busyTable = peers[i].playing ? peers[i].playingTable : -1;
		aiPractice = peers[i].aiPractice;
		return true;
	}
	return false;
}

bool lanLobbyPeerOnline() { return active && peerCountActive() > 0; }

bool lanLobbyPeerPose(glm::vec3& pos, float& yawDeg)
{
	if (!active) return false;
	for (int i = 0; i < PEER_MAX; i++) {
		if (!peers[i].present) continue;
		pos = peers[i].pos;
		yawDeg = peers[i].shownYaw;
		return true;
	}
	return false;
}

bool lanLobbyPeerBody(glm::vec3& color)
{
	if (!active) return false;
	for (int i = 0; i < PEER_MAX; i++) {
		if (!peers[i].present) continue;
		color = peers[i].body;
		return true;
	}
	return false;
}

// ---------------------------------------------------------------------------
// 邀请 / 接受
// ---------------------------------------------------------------------------
int lanLobbyInvite(int table, uint32_t targetId, bool itemMode, int bo)
{
	if (!active || phase != LP_HALL || localBusy() || myAccPublicWait) return 0;
	if (table < 0 || table > 7) return 0;
	if (bo != 1 && bo != 3 && bo != 5 && bo != 7) bo = 3;
	if (targetId == 0) {
		// 公开邀请：房间里至少有一个空闲的其他玩家才发得出去
		bool anyIdle = false;
		for (int i = 0; i < PEER_MAX; i++) {
			if (peers[i].present && !peerBusy(peers[i])) { anyIdle = true; break; }
		}
		if (!anyIdle) return 0;
	}
	else {
		int idx = findPeerById(targetId);
		if (idx < 0 || peerBusy(peers[idx])) return 0;
	}
	if (myInvTable == table && myInvTargetId == targetId && myInvItem == itemMode && myInvBo == bo) return 1;

	clearMyAccept();
	myInvTable = table;
	myInvSeq++;
	if (myInvSeq == 0) myInvSeq = 1;
	myInvTargetId = targetId;
	myInvItem = itemMode;
	myInvBo = bo;
	myInvMatchId = (myId ^ (++matchSeqCounter * 2654435761u) ^ 0x9E3779B9u) | 1u;
	if (myInvMatchId == 0) myInvMatchId = 1u;
	myInvAge = 0.0f;
	pendingValid = false;
	confirmTable = -1;
	confirmOppId = 0;
	phase = LP_HALL;
	sendPresence(4);
	if (targetId == 0) {
		std::cout << "[联机大厅] 在 " << table << " 号球台公开邀请任意空闲玩家（"
			<< (itemMode ? "道具赛" : "经典模式") << "，BO" << bo << "）" << std::endl;
	}
	else {
		std::cout << "[联机大厅] 在 " << table << " 号球台向玩家 " << lanLobbyPlayerNo(targetId)
			<< " 发出邀请（" << (itemMode ? "道具赛" : "经典模式") << "，BO" << bo << "）" << std::endl;
	}
	return 1;
}

int lanLobbyInvite(int table)
{
	for (int i = 0; i < PEER_MAX; i++) {
		if (peers[i].present && !peerBusy(peers[i])) {
			return lanLobbyInvite(table, peers[i].id, itemMode != 0, (matchBestOf == 1 || matchBestOf == 3 || matchBestOf == 5 || matchBestOf == 7) ? matchBestOf : 3);
		}
	}
	return 0;
}

void lanLobbyCancelInvite()
{
	if (!active) return;
	if (myInvTable >= 0) {
		myInvTable = -1;
		myInvSeq = 0;
		myInvTargetId = 0;
		myInvAge = 0.0f;
		sendPresence(3);
	}
}

int lanLobbyMyInviteTable() { return (active && myInvTable >= 0) ? myInvTable : -1; }
uint32_t lanLobbyMyInviteTarget() { return (active && myInvTable >= 0) ? myInvTargetId : 0; }
int lanLobbyMyInviteItem() { return myInvItem ? 1 : 0; }
int lanLobbyMyInviteBo() { return myInvBo; }

static int collectIncomingInvites(int idxs[PEER_MAX])
{
	if (!active || phase != LP_HALL || localBusy() || myAccPublicWait) return 0;
	int n = 0;
	// 先列点名邀请我的，再列公开邀请（列表顺序更符合直觉）
	for (int pass = 0; pass < 2; pass++) {
		for (int i = 0; i < PEER_MAX; i++) {
			const PeerState& pr = peers[i];
			if (!pr.present) continue;
			if (pr.invTable < 0 || pr.invTable > 7) continue;
			bool targeted = (pr.invTarget == myId);
			bool pub = (pr.invTarget == 0);
			if (!targeted && !pub) continue;
			if ((pass == 0) != targeted) continue;
			if (peerBusy(pr)) continue;
			idxs[n++] = i;
		}
	}
	return n;
}

int lanLobbyIncomingInviteCount()
{
	int idxs[PEER_MAX];
	return collectIncomingInvites(idxs);
}

bool lanLobbyIncomingInviteAt(int idx, uint32_t* fromId, int* table, bool* itemMode, int* bo,
                              uint32_t* targetId)
{
	int idxs[PEER_MAX];
	int n = collectIncomingInvites(idxs);
	if (idx < 0 || idx >= n) return false;
	const PeerState& pr = peers[idxs[idx]];
	if (fromId) *fromId = pr.id;
	if (table) *table = pr.invTable;
	if (itemMode) *itemMode = pr.invItem;
	if (bo) *bo = pr.invBo;
	if (targetId) *targetId = pr.invTarget;
	return true;
}

bool lanLobbyIncomingInvite(uint32_t* fromId, int* table, bool* itemMode, int* bo)
{
	return lanLobbyIncomingInviteAt(0, fromId, table, itemMode, bo, NULL);
}

int lanLobbyPeerInviteTable()
{
	int t = -1;
	if (lanLobbyIncomingInvite(NULL, &t, NULL, NULL)) return t;
	return -1;
}

bool lanLobbyAccept(int table)
{
	uint32_t fromId = 0;
	int invTable = -1;
	bool item = false;
	int bo = 3;
	if (!lanLobbyIncomingInvite(&fromId, &invTable, &item, &bo)) return false;
	if (table >= 0 && table != invTable) return false;
	return lanLobbyAcceptFrom(fromId, table);
}

bool lanLobbyAcceptFrom(uint32_t fromId, int table)
{
	int idx = findPeerById(fromId);
	if (idx < 0) return false;
	if (table >= 0 && table != peers[idx].invTable) return false;
	return doAcceptPeer(peers[idx]);
}

bool lanLobbyPublicWait() { return active && myAccPublicWait; }

bool lanLobbyActiveInvite(uint32_t& fromId, int& table, uint32_t& targetId)
{
	if (!active) return false;
	if (myInvTable >= 0 && !localBusy()) {
		fromId = myId;
		table = myInvTable;
		targetId = myInvTargetId;
		return true;
	}
	for (int i = 0; i < PEER_MAX; i++) {
		PeerState& pr = peers[i];
		if (!pr.present || pr.invTable < 0 || pr.invTable > 7) continue;
		if (peerBusy(pr)) continue;
		fromId = pr.id;
		table = pr.invTable;
		targetId = pr.invTarget;
		return true;
	}
	return false;
}

bool lanLobbyActiveMatch(uint32_t& aId, uint32_t& bId, int& table)
{
	if (!active) return false;
	// 自己正在对局：找出同一个球台上的另一个人
	if (myPlaying && myPlayingTable >= 0) {
		for (int i = 0; i < PEER_MAX; i++) {
			if (peers[i].present && peers[i].playing && peers[i].playingTable == myPlayingTable) {
				aId = myId; bId = peers[i].id; table = myPlayingTable;
				return true;
			}
		}
	}
	for (int i = 0; i < PEER_MAX; i++) {
		if (!peers[i].present || !peers[i].playing || peers[i].playingTable < 0) continue;
		for (int j = i + 1; j < PEER_MAX; j++) {
			if (peers[j].present && peers[j].playing && peers[j].playingTable == peers[i].playingTable) {
				aId = peers[i].id; bId = peers[j].id; table = peers[i].playingTable;
				return true;
			}
		}
	}
	return false;
}

bool lanLobbyConnecting() { return active && (phase == LP_CONNECTING || phase == LP_STARTING); }

bool lanLobbyTakeStart(LobbyStartInfo& out)
{
	if (!pendingValid) return false;
	out = pendingInfo;
	pendingValid = false;
	myMatchId = pendingInfo.matchId;		// 之后大厅广播里带本场对局号
	return true;
}

int lanLobbyPendingStart()
{
	if (!pendingValid) return -1;
	int t = pendingInfo.table;
	pendingValid = false;
	return t;
}


#endif	// NET_DISABLED