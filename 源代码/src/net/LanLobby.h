#pragma once
// ===========================================================================
// net/LanLobby.h —— 局域网联机大厅（自动进同一个球馆 + 同台对战邀请）
//
// 流程（全程不用填 IP、不用选房间）：
//   1) 主菜单点「联机对战」→ lanLobbyEnter()：直接进馆，并在局域网广播「我在大厅、我站哪」
//   2) 同一个局域网里点过「联机对战」的人都在自己的球馆里互相同步位置：
//      队友的角色会出现在你的球馆里走动，你也会出现在对方的球馆里（1v1，只同步 1 名队友）
//   3) 等队友时可以照常走近球台按空格 → 和 AI 练球（Esc 回大厅，大厅不掉线）
//   4) 人齐了：一人在球台面板点「邀请对方在这张球台对战」，另一人走到同一张球台按空格
//      接受（或面板里点「接受对方对战邀请」）→ 两边自动握手开局
//   5) 玩家 id 小的一方当主机（近端、算物理发快照），另一方当客机（远端、发按键）
//
// 说明：大厅的存在同步走 UDP 广播（端口 45682，只广播不握手，2.5 秒收不到就算离开）；
//       真正打球走 NetUdp（端口 45678，和原来联机通道一致）。
// ===========================================================================
#include <glm/glm.hpp>

// 编译期是否带联机（ENABLE_NET=OFF 时返回 false）
bool lanLobbyAvailable();

// 点「联机对战」：进入联机大厅（进馆 + 开广播）
// 返回 bool：true = 大厅已开；false = 联机没编进来 / 完全不可用
bool lanLobbyEnter();

// 直连模式：进入联机大厅，除了同网段广播，还会向对方 IP 发单播（可跨网段）
// 参数：peerIP —— const char*，对方的 IPv4 地址，例如 "172.28.175.20"
// 返回 bool：true = 大厅已开；false = 联机没编进来 / 完全不可用
// 说明：只填一端的 IP 就行 —— 对方只要也在联机大厅里，收到单播后会记住来源地址并单播回复
bool lanLobbyEnterWithIP(const char* peerIP);

// 取当前直连目标 IP（给界面 / 日志显示用）
// 参数：out —— char*，写回点分十进制地址；maxLen —— int，out 的缓冲区大小
// 返回 bool：true = 当前是 IP 直连模式，false = 纯广播自动发现
bool lanLobbyDirectTarget(char* out, int maxLen);

// 当前是否处于「IP 直连模式，但还没收到对方回包」（大厅里显示更明确的等待提示）
// 返回 bool：true = 已指定直连目标但队友尚未出现；false = 普通等待 / 已连上 / 未进大厅
bool lanLobbyDirectWaiting();

// 远程联机：走已经连好的中继 TCP 房间进入同一个球馆大厅（1v1，和局域网联机流程一致）
// 返回 bool：true = 已进入大厅；false = 当前不是已连接的中继房间
bool lanLobbyEnterRemote();
// 当前大厅是不是远程中继模式（而不是局域网 UDP 广播）
bool lanLobbyRemote();

// 离开大厅（回主菜单 / 退出程序）：广播一句「我走了」、关会话、清状态
void lanLobbyLeave();

// 当前是否在联机大厅里（在大厅里、和 AI 练球、联机对局期间都为 true）
bool lanLobbyActive();

// 每帧调用：广播自己的位置/邀请状态，收同伴广播，推进邀请和握手状态
// 参数：dt —— float，本帧时间（秒）
void lanLobbyUpdate(float dt);

// ---- 同大厅的队友 ----
// 返回 bool：true = 有队友在大厅里（2.5 秒内收到过他的广播）
bool lanLobbyPeerOnline();
// 取队友脚底位置和朝向（已平滑）
// 参数：pos —— glm::vec3&，写回球馆坐标；yawDeg —— float&，写回朝向（度）
// 返回 bool：true = 队友在线
bool lanLobbyPeerPose(glm::vec3& pos, float& yawDeg);
// 取队友在外观页选的身体颜色（0~1）
// 参数：color —— glm::vec3&，写回 RGB；返回 bool：true = 队友在线
bool lanLobbyPeerBody(glm::vec3& color);

// ---- 邀请 / 接受 ----
// 我在 table 号球台（0..7）发出对战邀请
// 参数：table —— int，球台编号；返回 int：1 = 已发出（或已在邀请这张台），0 = 没发出去（队友不在等）
int  lanLobbyInvite(int table);
void lanLobbyCancelInvite();          // 取消自己发出的邀请
int  lanLobbyMyInviteTable();         // 我发出的邀请在哪张台；-1 = 没有
int  lanLobbyPeerInviteTable();       // 对方邀请我去哪张台；-1 = 没有
// 我走到 table 号台按空格接受对方邀请（开始握手）
// 参数：table —— int，我现在站的球台；返回 bool：true = 真的接受了，开始连接
bool lanLobbyAccept(int table);
// 握手已完成、该开始对局了 → 返回桌号 0..7（只返回一次），否则 -1
int  lanLobbyPendingStart();
bool lanLobbyConnecting();            // 正在和对方握手（HUD 显示「正在连接」）

// ---- 状态变化通知（主循环切状态时调用）----
void lanLobbyOnMatchStarted(int table);	// 联机对局真正开局：清邀请、进入对局状态
void lanLobbyReturnToHall();			// 从 AI 练球 / 联机对局回到大厅：收拾会话并 hallWalkEnter()