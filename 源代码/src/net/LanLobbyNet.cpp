// ===========================================================================
// net/LanLobbyNet.cpp —— 联机球馆大厅：网络层
//
// 负责：UDP 套接字初始化、广播目标列表、在线状态包（LanPresencePkt）的构造与收发、
// 收到在线包后的解析（onPresence）、取出远端外观变化（setOppLook）、每帧收包轮询（pollRecv）、
// 以及角度差工具 angDiff。
// 大厅状态变量定义在 net/LanLobby.cpp，共享声明见 net/LanLobbyInternal.h。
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

void setOppLook(const glm::vec3& body, int avatar)
{
	if (avatar < 0) avatar = 0;
	avatar %= 8;
	if (remoteLookDirty && remoteBody == body && remoteAvatar == avatar) return;
	remoteBody = body;
	remoteAvatar = avatar;
	remoteLookDirty = true;
	wantLookApply = true;
}
void lanWsaUp()
{
	static bool ready = false;
	if (ready) return;
	WSADATA wsa;
	if (WSAStartup(MAKEWORD(2, 2), &wsa) == 0) ready = true;
}

#define LAN_MAX_TARGETS 8
sockaddr_in bcastTarget[LAN_MAX_TARGETS];
int          bcastCount = 0;
uint32_t directPeerAddr = 0;
uint32_t replyPeerAddr = 0;
char     directPeerText[32] = "";

void addBcastTarget(const sockaddr_in& to)
{
	for (int i = 0; i < bcastCount; i++) {
		if (bcastTarget[i].sin_addr.s_addr == to.sin_addr.s_addr) return;
	}
	if (bcastCount < LAN_MAX_TARGETS) bcastTarget[bcastCount++] = to;
}

void buildBroadcastTargets()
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
					if (prefix == 0 || prefix >= 32) continue;
					uint32_t mask = 0xFFFFFFFFu << (32 - prefix);
					uint32_t bc = (ip & mask) | ~mask;
					to.sin_addr.s_addr = htonl(bc);
					addBcastTarget(to);
				}
			}
		}
		if (aa != NULL) free(aa);
	}
	to.sin_addr.s_addr = inet_addr("127.255.255.255");
	addBcastTarget(to);
}

void sendToUcast(const void* data, int len, uint32_t addr)
{
	if (sock == INVALID_SOCKET || addr == 0) return;
	sockaddr_in to;
	memset(&to, 0, sizeof(to));
	to.sin_family = AF_INET;
	to.sin_port = htons(LAN_HALL_PORT);
	to.sin_addr.s_addr = addr;
	sendto(sock, (const char*)data, len, 0, (sockaddr*)&to, sizeof(to));
}

uint32_t randPlayerId()
{
	uint32_t v = (uint32_t)GetCurrentProcessId() * 2654435761u
		^ (uint32_t)(GetTickCount64() & 0xFFFFFFFFu)
		^ 0x9E3779B9u;
	if (v == 0) v = 0x13579BDFu;
	return v;
}

int peerCountActive()
{
	int n = 0;
	for (int i = 0; i < PEER_MAX; i++) if (peers[i].present) n++;
	return n;
}

int findPeerById(uint32_t id)
{
	for (int i = 0; i < PEER_MAX; i++) {
		if (peers[i].present && peers[i].id == id) return i;
	}
	return -1;
}

int findPeerBySlot(int slot)
{
	for (int i = 0; i < PEER_MAX; i++) {
		if (peers[i].present && peers[i].remoteSlot == slot) return i;
	}
	return -1;
}

bool peerBusy(const PeerState& p)
{
	return p.playing || p.aiPractice;
}

bool localBusy()
{
	return myPlaying || myAiPractice;
}

// 广播当前状态
void sendPresence(int copies)
{
	if (!active) return;
	if (remoteBackend) {
		if (netStatusCode() != 2) return;		// 房主一个人在房间里时 TCP 还没连上别人
		NetHallPkt hp;
		memset(&hp, 0, sizeof(hp));
		hp.flags = 0;
		if (myInvTable >= 0) hp.flags |= LAN_FL_INVITE;
		if (myAccepting) hp.flags |= LAN_FL_ACCEPT;
		if (myPlaying) hp.flags |= LAN_FL_PLAYING;
		if (myAiPractice) hp.flags |= LAN_FL_AI;
		hp.playerId = myId;
		hp.inviteTable = myInvTable;
		hp.inviteSeq = myInvSeq;
		hp.acceptTable = myAccepting ? myAccTable : -1;
		hp.acceptSeq = myAccSeq;
		hp.x = locX;
		hp.z = locZ;
		hp.yaw = locYaw;
		hp.bodyR = (uint8_t)(locBody.r * 255.0f + 0.5f);
		hp.bodyG = (uint8_t)(locBody.g * 255.0f + 0.5f);
		hp.bodyB = (uint8_t)(locBody.b * 255.0f + 0.5f);
		hp.inviteTarget = (myInvTable >= 0) ? myInvTargetId : 0;
		hp.acceptTarget = myAccepting ? myAccTargetId : 0;
		hp.inviteItem = myInvItem ? 1 : 0;
		hp.inviteBo = (uint8_t)myInvBo;
		hp.myPlaying = myPlaying ? 1 : 0;
		hp.myPlayingTable = (uint8_t)((myPlaying && myPlayingTable >= 0) ? myPlayingTable : 255);
		// 邀请里带了本场对局编号：邀请期间广播邀请编号，对局/空闲时广播当前对局号
		hp.matchId = (myInvTable >= 0) ? myInvMatchId : myMatchId;
		hp.avatar = (uint8_t)(((locAvatar % 8) + 8) % 8);
		memcpy(hp.nick, myNick, sizeof(hp.nick));
		netSendHall(hp);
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
	if (myPlaying) p.flags |= LAN_FL_PLAYING;
	if (myAiPractice) p.flags |= LAN_FL_AI;
	p.playerId = myId;
	p.inviteTable = myInvTable;
	p.inviteSeq = myInvSeq;
	p.acceptTable = myAccepting ? myAccTable : -1;
	p.acceptSeq = myAccSeq;
	p.x = locX;
	p.z = locZ;
	p.yaw = locYaw;
	p.bodyR = (uint8_t)(locBody.r * 255.0f + 0.5f);
	p.bodyG = (uint8_t)(locBody.g * 255.0f + 0.5f);
	p.bodyB = (uint8_t)(locBody.b * 255.0f + 0.5f);
	p.inviteTarget = (myInvTable >= 0) ? myInvTargetId : 0;
	p.acceptTarget = myAccepting ? myAccTargetId : 0;
	p.inviteItem = myInvItem ? 1 : 0;
	p.inviteBo = (uint8_t)myInvBo;
	p.myPlaying = myPlaying ? 1 : 0;
	p.myPlayingTable = (uint8_t)((myPlaying && myPlayingTable >= 0) ? myPlayingTable : 255);
	p.matchId = (myInvTable >= 0) ? myInvMatchId : myMatchId;
	p.avatar = (uint8_t)(((locAvatar % 8) + 8) % 8);
	memcpy(p.nick, myNick, sizeof(p.nick));

	for (int c = 0; c < copies; c++) {
		for (int i = 0; i < bcastCount; i++) {
			sendto(sock, (const char*)&p, (int)sizeof(p), 0,
				(sockaddr*)&bcastTarget[i], sizeof(bcastTarget[i]));
		}
		sendToUcast(&p, (int)sizeof(p), directPeerAddr);
		if (replyPeerAddr != 0 && replyPeerAddr != directPeerAddr) {
			sendToUcast(&p, (int)sizeof(p), replyPeerAddr);
		}
		// 跨网段时单播给每个已经认识的玩家
		for (int i = 0; i < PEER_MAX; i++) {
			if (!peers[i].present || peers[i].ipAddr == 0) continue;
			if (peers[i].ipAddr == directPeerAddr) continue;
			sendToUcast(&p, (int)sizeof(p), peers[i].ipAddr);
		}
	}
}

void sendLeave()
{
	if (remoteBackend) {
		if (netStatusCode() == 2) {
			NetHallPkt hp;
			memset(&hp, 0, sizeof(hp));
			hp.flags = LAN_FL_LEAVE;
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
	p.flags = LAN_FL_LEAVE;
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
		for (int i = 0; i < PEER_MAX; i++) {
			if (peers[i].present && peers[i].ipAddr != 0)
				sendToUcast(&p, (int)sizeof(p), peers[i].ipAddr);
		}
	}
}
void onPresence(const LanPresencePkt& p, uint32_t fromAddr, int fromSlot)
{
	if (p.magic != LAN_HALL_MAGIC || p.ver != (uint16_t)LAN_HALL_VER) return;
	if (p.playerId == myId) return;

	// 离开通知
	if (p.flags & LAN_FL_LEAVE) {
		removePeerById(p.playerId, "对方离开了大厅", true);
		return;
	}

	int idx = findPeerById(p.playerId);
	if (idx < 0) {
		// 远程：同一个座位换了新人，先把旧人清掉
		if (remoteBackend && fromSlot >= 0) {
			int old = findPeerBySlot(fromSlot);
			if (old >= 0) removePeerAt(old, "座位被新玩家接替", true);
		}
		if (peerCountActive() >= PEER_MAX) return;	// 房间最多 6 人，满了忽略
		for (int i = 0; i < PEER_MAX; i++) {
			if (!peers[i].present) { idx = i; break; }
		}
		if (idx < 0) return;
		peers[idx] = PeerState();
		peers[idx].present = true;
		peers[idx].id = p.playerId;
		peers[idx].remoteSlot = remoteBackend ? fromSlot : -1;
		peers[idx].ipAddr = fromAddr;
		if (remoteBackend) snprintf(peers[idx].ip, sizeof(peers[idx].ip), "远程房间");
		else if (fromAddr != 0) inet_ntop(AF_INET, (const void*)&fromAddr, peers[idx].ip, sizeof(peers[idx].ip));
		else snprintf(peers[idx].ip, sizeof(peers[idx].ip), "远程房间");
		peers[idx].rawPos = glm::vec3(p.x, 0.0f, p.z);
		peers[idx].pos = peers[idx].rawPos;
		peers[idx].yaw = p.yaw;
		peers[idx].shownYaw = p.yaw;
		std::cout << "[联机大厅] 玩家进入大厅：" << peers[idx].ip << "（id " << p.playerId
			<< "，现在 " << (peerCountActive() + 1) << " 人）" << std::endl;
	}
	PeerState& pr = peers[idx];
	if (!remoteBackend && fromAddr != 0) {
		pr.ipAddr = fromAddr;
		inet_ntop(AF_INET, (const void*)&fromAddr, pr.ip, sizeof(pr.ip));
		replyPeerAddr = fromAddr;		// 跨网段只填一端时，单播回到来源地址
	}
	pr.present = true;
	pr.lastSeen = 0.0f;
	pr.rawPos = glm::vec3(p.x, 0.0f, p.z);
	pr.yaw = p.yaw;
	pr.body = glm::vec3(p.bodyR / 255.0f, p.bodyG / 255.0f, p.bodyB / 255.0f);
	int av = (int)(p.avatar % 8);
	if (av < 0) av = 0;
	pr.avatar = av;
	{
		char rawNick[16];
		memcpy(rawNick, p.nick, 16);
		rawNick[15] = '\0';
		sanitizeNick(rawNick, pr.nick);
	}
	if (myMatchOpponentId == 0 || pr.id == myMatchOpponentId) {
		setOppLook(pr.body, pr.avatar);		// 对局里对手小人用他的颜色和头像（流程层取走后刷新）
	}
	pr.invTable = (p.inviteTable >= 0 && p.inviteTable <= 7) ? p.inviteTable : -1;
	pr.invSeq = p.inviteSeq;
	pr.invTarget = p.inviteTarget;
	pr.invMatchId = p.matchId;
	pr.invItem = p.inviteItem != 0;
	pr.invBo = (p.inviteBo == 1 || p.inviteBo == 3 || p.inviteBo == 5 || p.inviteBo == 7) ? p.inviteBo : 3;
	pr.accTable = (p.acceptTable >= 0 && p.acceptTable <= 7) ? p.acceptTable : -1;
	pr.accSeq = p.acceptSeq;
	pr.accTarget = p.acceptTarget;
	pr.acceptPending = (p.flags & LAN_FL_ACCEPT) != 0;
	pr.playing = (p.flags & LAN_FL_PLAYING) != 0;
	pr.playingTable = (pr.playing && p.myPlayingTable < 8) ? p.myPlayingTable : -1;
	pr.aiPractice = (p.flags & LAN_FL_AI) != 0;
}

void pollRecv()
{
	if (remoteBackend) {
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
			p.inviteTarget = hp.inviteTarget;
			p.acceptTarget = hp.acceptTarget;
			p.inviteItem = hp.inviteItem;
			p.inviteBo = hp.inviteBo;
			p.myPlaying = hp.myPlaying;
			p.myPlayingTable = hp.myPlayingTable;
			p.matchId = hp.matchId;
			p.avatar = hp.avatar;
			memcpy(p.nick, hp.nick, sizeof(p.nick));
			onPresence(p, 0, fromSlot);
		}
		return;
	}
	if (sock == INVALID_SOCKET) return;
	char buf[512];
	while (true) {
		sockaddr_in from;
		int fromLen = (int)sizeof(from);
		int n = recvfrom(sock, buf, (int)sizeof(buf), 0, (sockaddr*)&from, &fromLen);
		if (n <= 0) return;
		if (n < (int)sizeof(LanPresencePkt)) continue;
		LanPresencePkt p;
		memcpy(&p, buf, sizeof(p));
		onPresence(p, from.sin_addr.s_addr, -1);
	}
}

float angDiff(float a, float b)
{
	float d = a - b;
	while (d > 180.0f) d -= 360.0f;
	while (d < -180.0f) d += 360.0f;
	return d;
}

#endif
