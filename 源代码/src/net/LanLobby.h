#pragma once
// ===========================================================================
// net/LanLobby.h —— 联机球馆大厅（房间最多 6 人：局域网 UDP / 远程中继 TCP 共用一套逻辑）
//
// 流程：
//   1) 选择局域网或远程后，只要房间建立就立刻进馆（不再预先选模式 / 赛制 / 等第二个人）
//   2) 房间最多 6 人，后来的人可以随时加入（即使里面已经有人在打球）；
//      在馆里走动、左上角显示房间人数、看到其他玩家
//   3) 走到球台按空格：球台面板里选经典/道具 与 赛制，再点「和 AI 对练」或「邀请对方」
//      邀请要先选对象；被邀请的人会看到明显的邀请信号，球台面板按钮会变成「接受邀请」
//   4) 接受后这一对玩家开局，其余人继续留在球馆（可继续走动、加入、邀请其他空闲玩家）
//   5) 对局结束 / 按 Esc(Tab) 回到球馆，仍然在同一个房间里，可换球台重新设模式再打
//   6) 远程模式里任意两人开打时，座位号较小的一方当该场物理主机（不一定是房主 0 号位）
//
// 说明：局域网大厅同步走 UDP 广播（端口 45682）；打球走 NetUdp（45678）。
//       远程大厅同步走中继 TCP 的房间广播；打球也走同一条 TCP。
// ===========================================================================
#include <glm/glm.hpp>
#include <stdint.h>

// 编译期是否带联机（ENABLE_NET=OFF 时返回 false）
bool lanLobbyAvailable();

// 点局域网联机：进入大厅（进馆 + 开广播）
bool lanLobbyEnter();
// 直连模式：除了同网段广播，还会向对方 IP 单播（可跨网段）
bool lanLobbyEnterWithIP(const char* peerIP);
// 远程联机：复用已经建好的中继 TCP 房间立刻进馆（房主刚拿到房间号就能进，不必等人齐）
bool lanLobbyEnterRemote();
bool lanLobbyRemote();

// 局域网直连信息
bool lanLobbyDirectTarget(char* out, int maxLen);
bool lanLobbyDirectWaiting();

// 离开大厅（回主菜单 / 退出程序）：广播离开、关会话、清状态
void lanLobbyLeave();
bool lanLobbyActive();
// 每帧调用：广播自己的位置/状态，收其他人的状态，推进邀请与开局
void lanLobbyUpdate(float dt);

// ---- 房间里的其他玩家（最多 5 个）----
int  lanLobbyPeerCount();                  // 其他在线玩家数量（不含自己）
bool lanLobbyPeerAt(int idx, uint32_t& id, glm::vec3& pos, float& yawDeg, glm::vec3& body,
                    bool& busy, int& busyTable, bool& aiPractice);
bool lanLobbyPeerOnline();                 // 至少有一个其他玩家
bool lanLobbyPeerPose(glm::vec3& pos, float& yawDeg);	// 兼容旧接口：第一个玩家
bool lanLobbyPeerBody(glm::vec3& color);
// 房间总人数（含自己，1..6）与上限
int  lanLobbyRoomCount();
int  lanLobbyRoomMax();
// 玩家在界面上的编号（1..6，同一个房间的人算法一致）；id 传自己的 myId 也可
int  lanLobbyPlayerNo(uint32_t id);
uint32_t lanLobbyMyId();
// 某个玩家是否还在房间里 / 是否在打球
bool lanLobbyPeerBusy(uint32_t id);

// ---- 玩家昵称 / 头像（大厅广播同步，空昵称时界面回退显示「玩家 N」）----
// 昵称只保留字母 / 数字 / '-'，最长 12 个字符；传空串 = 改回默认显示
void lanLobbySetNickname(const char* name);
const char* lanLobbyMyNickname();
const char* lanLobbyPeerNickname(uint32_t id);
int  lanLobbyPeerAvatar(uint32_t id);		// 0..7（外观页选的表情头像）

// ---- 邀请 / 接受 ----
// 参数：table —— 球台 0..7；targetId —— 邀请哪个玩家（0 = 公开邀请，任意空闲玩家都可接受）；
//       itemMode —— 经典/道具；bo —— 1/3/5/7
// 返回 int：1 = 已发出，0 = 失败
int  lanLobbyInvite(int table, uint32_t targetId, bool itemMode, int bo);
int  lanLobbyInvite(int table);            // 兼容旧接口：自动挑第一个空闲玩家
void lanLobbyCancelInvite();               // 取消自己发出的邀请
int  lanLobbyMyInviteTable();              // 我发出的邀请在哪张台；-1 = 没有
uint32_t lanLobbyMyInviteTarget();         // 我邀请的玩家 id（0 = 公开邀请）
int  lanLobbyMyInviteItem();               // 邀请里定的模式
int  lanLobbyMyInviteBo();                 // 邀请里定的赛制
// 发给我的邀请（还没被我接受/拒绝；公开邀请 targetId=0 也会命中）
bool lanLobbyIncomingInvite(uint32_t* fromId, int* table, bool* itemMode, int* bo);
// 枚举所有发给我的邀请（按玩家顺序；公开邀请和指定邀请都算，供左上角邀请列表点击）
int  lanLobbyIncomingInviteCount();
bool lanLobbyIncomingInviteAt(int idx, uint32_t* fromId, int* table, bool* itemMode, int* bo,
                              uint32_t* targetId);
// 兼容旧接口：发给我的邀请在哪张台；-1 = 没有（不是发给我的邀请不算）
int  lanLobbyPeerInviteTable();
// 接受邀请：table = 当前站的球台；传 -1 表示不要求当前站位（面板按钮 / 邀请列表直接接受）
bool lanLobbyAccept(int table);
// 接受指定玩家发来的邀请（左上角邀请列表点「接受」用）
bool lanLobbyAcceptFrom(uint32_t fromId, int table);
// 公开邀请已经点了接受、正在等发起人确认（多个玩家同时接受时只会有一个人成功开局）
bool lanLobbyPublicWait();
// 房间里所有可见的邀请信号（用于 HUD 提示「谁在几号台邀请谁」）：
// 返回 true 时写出发起人 / 球台 / 被邀请人（可能是自己发出的）
bool lanLobbyActiveInvite(uint32_t& fromId, int& table, uint32_t& targetId);
// 正在进行的对局（任意两人），用于给刚加入的人提示：返回 true 写出双方 id 与球台
bool lanLobbyActiveMatch(uint32_t& aId, uint32_t& bId, int& table);
bool lanLobbyConnecting();                 // 正在握手 / 等待开局

// ---- 开局信息 ----
struct LobbyStartInfo
{
	int table;              // 球台 0..7
	bool remote;            // true = 远程 TCP 对局；false = 局域网 NetUdp 对局
	bool itemMode;          // 道具赛？
	int bo;                 // 赛制 1 / 3 / 5 / 7
	int authoritySlot;      // 远程：本场物理主机座位号
	int opponentSlot;       // 远程：对手座位号
	uint32_t matchId;       // 本场对局编号（两边一致）
	uint32_t opponentId;    // 对手 playerId
};
// 握手完成 / 双方接受完成，取走一次开局信息；没有返回 false
bool lanLobbyTakeStart(LobbyStartInfo& out);
// 兼容旧接口：只取球台号（只返回一次）
int  lanLobbyPendingStart();

// ---- 状态变化通知（流程层切状态时调用）----
void lanLobbyOnMatchStarted(int table);   // 正式开局：清邀请、标记正在对局
void lanLobbyOnAiPracticeStarted();       // 和 AI 练球：大厅里标成忙碌，别人不会邀请我
void lanLobbyReturnToHall();              // 从 AI 练球 / 联机对局回球馆：收拾对局状态、保留房间

// ---- 与流程层（app/GameFlow）的边界：数据喂入 + 事件取走 ----
// 说明：大厅模块不再直接认识球馆（HallWalk）/ 外观（Appearance）/ 菜单（Menu）：
//   · 本机在馆里的位置、朝向、球衣色、头像，由流程层每帧用 lanLobbySetLocalPresence 喂进来；
//   · 「要回大厅」「对手外观变了」「对手外观新值」由大厅置标志，流程层每帧取走后再去调对应模块。
// 喂入本机在场数据（位置 x/z、朝向角 yawDeg、球衣色 body、头像 avatar 0..7）
void lanLobbySetLocalPresence(float x, float z, float yawDeg, const glm::vec3& body, int avatar);
// 取走一次「请切回球馆（保留房间）」事件；没有返回 false
bool lanLobbyTakeHallEnter();
// 取走一次「对手外观变了，对局中需要刷新人物」事件；没有返回 false
bool lanLobbyTakeLookApply();
// 取走一次对手外观（球衣色 + 头像）；没有新值返回 false
bool lanLobbyTakeRemoteLook(glm::vec3& body, int& avatar);