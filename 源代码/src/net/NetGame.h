#pragma once
// ===========================================================================
// net/NetGame.h —— 联机的「上层」：会话管理 + 输入锁步 + 固定步长推进
//
// 这一层是游戏与传输层之间唯一的桥：
//   · 菜单只调 netBeginHost / netBeginJoin / netRequestStart / netStatusCode
//   · 主循环每帧调 netPoll() + netStep()
//   · 比赛逻辑（game/Match）完全不知道有网络，它只收到「这一 tick 两个方向怎么走、
//     有没有人按了发球/击球」，以及一个 matchSetNetMode(true, 本侧) 的开关
//
// 锁步规则（一句话）：第 T 个 tick 必须等「我 T 的输入」和「对方 T 的输入」都在手上
// 才能算；两边算的是同一份物理，所以 T 一过，两边的世界完全一样。
// ===========================================================================

#include "NetProtocol.h"

// 联机是否被编译进来（CMake 里 ENABLE_NET=OFF 时为 false，菜单不显示联机页）
bool netSupport();

// ---- 建会话（菜单用）----
bool netBeginHost();					// 开房间（绑 NET_PORT，等对手）
bool netBeginJoin(const char* ip);		// 加入（对方 IP）
void netShutdown();						// 断开、释放会话

// ---- 局域网大厅（球馆里自动配对 → 同一张球台开打）----
// 参数：table —— int，双方约好的球台号 0..7（主机记下并写进 WELCOME，客机据此对齐球馆）
// 返回：bool，true = 会话建好了（握手完成看 netLanReadyTable）
bool netLanHost(int table);				// 当主机：NetUdp 绑 NET_PORT 等对方来连
bool netLanJoin(const char* ip);		// 当客机：去连主机 ip:NET_PORT
// 握手完成、可以开局时返回约好的桌号 0..7；否则 -1（只查询，不改状态）
int  netLanReadyTable();
bool netLanMode();						// 当前会话是不是局域网大厅开的（NetUdp）

// ---- 服务器联机（中继 + 房间号；ngrok 只转 TCP，所以走 NetTcp）----
// 参数 serverAddr —— const char*，形如 "x.tcp.cp<br>:34567" 或 "127.0.0.1:45679"，缺端口按 45679
//       bo         —— int，几局几胜：1 / 2 / 3（房主建房时定的，客机以房主为准）
// 返回 bool：true = 已经在连（还没握完手，状态看 netStatusCode）
bool netBeginServerHost(const char* serverAddr, int bo = 2);
bool netBeginServerJoin(const char* serverAddr, const char* roomCode);	// 进房：连服务器 → 报房间号
const char* netRoomCode();				// 服务器给本机的 6 位房间号；局域网 UDP 模式返回 ""
int  netServerErrorKind();				// 0 网络/隧道问题 · 1 房间号不存在或已满 · 2 不是服务器模式

// ---- 多人房间（重写后的服务器联机）----
int  netMySlot();						// 我坐几号位（0..3）；还没分到座位是 -1
int  netLocalPlaySide();				// 我在球台哪一侧：0 近端 / 1 远端 / -1 观战（坐椅子）
bool netAmPlaying();					// 我现在是不是在场上打球
int  netRoomBo();						// 房间赛制（1 一局制 / 2 三局两胜 / 3 五局三胜）
int  netRoomMemberCount();				// 厅里现在几个人
// 取第 idx 个在座成员的信息（按座位号升序）
// 参数：idx —— int，0 .. netRoomMemberCount()-1；out —— NetMemberInfo&，取到就写进去
// 返回：bool，true = 这个位置有人
bool netRoomMemberAt(int idx, NetMemberInfo& out);
int  netRttMs();						// 到中继的往返毫秒数，-1 = 还没测出来（信号格用）
int  netRoomPhase();					// NetRoomPhase：0 等待 / 1 比赛 / 2 轮换
// 离开房间：客机/观战者调用 = 退出，房间继续；房主调用 = 解散整个房间
void netLeaveRoom();

// ---- 远程联机车馆大厅（走中继 TCP，和局域网大厅共用同一套邀请/选台逻辑）----
bool netServerMode();					// 当前会话是不是中继服务器模式（NetTcp）
void netSendHall(const NetHallPkt& p);	// 发一条大厅状态包给同房间的人
// 参数：out —— NetHallPkt&，收到的最新大厅包；fromSlot —— int&，发送者座位号
// 返回：bool，true = 收到新包
bool netPollHall(NetHallPkt& out, int& fromSlot);
void netSendHallBack();					// 通知对面：我回球馆大厅了
bool netTakeHallBack();					// 取一次「对面回大厅了」的通知并清掉
// 联机对局结束/中途回球馆：只收掉比赛状态，不关 TCP 房间连接（远程大厅继续用）
void netEndMatchKeepSession();
// 远程房间是否已经可以进馆（房主房间码已拿到 / 客机已进房）
bool netRelayRoomOpen();
// 切到「球馆大厅」模式：停用旧的 4 人排座轮换，房间人数与座位直接看连接层
void netSetLobbyMode(bool on);
bool netLobbyMode();
// 远程球馆：任意两人在球台开打，authoritySlot 物理主机 / opponentSlot 对手，matchId 本场编号
void netBeginLobbyMatch(int item, int bo, int authoritySlot, int opponentSlot, uint32_t matchId);
// 局域网球台：把球台上选的模式/赛制/编号带进本场开局
void netSetLanMatchConfig(bool item, int bo, uint32_t matchId);
// 这一场的物理主机是不是本机（远程大厅可能不是 0 号房主算）
bool netIsMatchHost();
// 远程房间某个座位现在有没有人（大厅即时清理掉线）
bool netSlotPresent(int slot);
// 当前对局编号
uint32_t netMatchId();

// ---- 状态（菜单用）----
int  netStatusCode();					// 0 未连接 / 1 连接中 / 2 已连接 / 3 出错
bool netReady();						// 双端握手完成
int  netLocalSide();					// 本机是 0 近端 / 1 远端
const char* netIPHint();				// 主机建好房间后本机可能的地址提示（给菜单显示）

// 取本机所有 IPv4（联机页直接显示「本机地址」，房主念给对方，不用去控制台翻）
//   out      —— char[][32]，每行一个点分十进制地址
//   maxCount —— int，最多装几个
// 返回 int：实际写入条数（0 = 没取到）
int  netLocalIPv4(char out[][32], int maxCount);

// 带网卡名的本机 IPv4 信息：用来把 VMware/Hyper-V/WSL 这类虚拟网卡和真实联网网卡区分开
// 说明：虚拟网卡的 .1 地址（如 192.168.65.1、192.168.28.1）只在本机有效，别的电脑连不到，
//       界面不能把它们和真实局域网地址混在一起显示，否则用户会填错。
struct NetLocalIP {
	char ip[32];			// 点分十进制 IPv4
	char name[64];			// 网卡友好名（UTF-8，例如 WLAN / 以太网 3 / VMware Network Adapter VMnet1）
	bool virtualAdapter;	// true = 虚拟网卡 / 隧道 / 非物理网卡；false = 真实 WLAN / 以太网
};

// 取本机 IPv4 详细信息；返回条数。排序：真实网卡在前，虚拟网卡在后
// 参数：out —— NetLocalIP*，输出数组；maxCount —— int，out 能装几个
int  netLocalIPv4Info(NetLocalIP* out, int maxCount);

// ---- 局域网自动发现（UDP 广播）----
// 建房的人会自动应答；找房的人开一轮扫描，2 秒内把同网段开着的房收进来（最多 10 个）
void netScanStart(float seconds);		// 开始一轮扫描（清空上一轮结果）
void netScanPump();						// 每帧调：收答复、到期自动收尾
bool netScanRunning();					// 还在扫？
int  netScanCount();					// 这一轮找到几个（≤10）
const char* netScanIP(int i);			// 第 i 个房主的 IP
int  netScanMode(int i);				// 第 i 个房间的模式（0 经典 / 1 道具）
int  netScanBo(int i);					// 第 i 个房间的赛制（1 / 3 / 5 / 7）
int  netScanPlayers(int i);				// 第 i 个房间现在几个人

// ---- 远程联机的房间列表（中继 LIST）----
// 同步向中继要一份「现在开着哪些房」，最多 20 个；只在点「刷新」时调一次
// 参数：addr —— const char*，"主机:端口"（省略端口按 45679）
//       timeoutSec —— float，整轮预算秒数（建议 0.8）
// 返回 int：拿到几个房（0 = 没连上 / 服务器上没房）
int  netRelayListRooms(const char* addr, float timeoutSec);
int  netRelayListCount();				// 上次列表拿到几个
const char* netRelayListCode(int i);	// 第 i 个房间的房间号（6 位）
int  netRelayListBo(int i);				// 第 i 个房间的赛制（1 / 3 / 5 / 7）
int  netRelayListPlayers(int i);		// 第 i 个房间现在几个人
int  netRelayListMode(int i);			// 第 i 个房间的模式（0 经典 / 1 道具）

// ---- 开局 ----
void netRequestStart();					// 按 Enter：本机开始，同时通知对方一起开始
void netBeginMatchNow();				// 内部：真正 matchStart + 打开联机模式

// ---- 主循环 ----
// 参数：dt —— float，本帧经过的秒数（只给「等对方回应」的提示条计时，不影响锁步）
void netPoll(float dt);					// 每帧都调（菜单里也要，握手要靠它）
bool netInMatch();						// 是否正在打联机比赛
void netStep(float dt);					// 联机比赛时每帧调（主机推进物理并发快照，客机发按键收快照）
bool netIsHost();						// 本机是不是房间房主（0 号位；菜单解散房间用）

// ---- 赛末「再来一局」：必须两边都点头 ----
// 状态：0 没在商量 / 1 我发了请求等对方 / 2 对方在问我 / 3 对方拒绝了 / 4 对方离开了
int  netRematchState();
// 这个状态已经持续了几秒（HUD 的等待条用）
float netRematchTimer();
// 结果画面上按 Enter：发请求（返回 true 表示这次 Enter 归重赛流程处理，别当普通开局）
bool netRematchEnter();
// 回答对方的请求：yes = true 同意（两边同时重开）/ false 拒绝
void netRematchAnswer(bool yes);
// 收回自己发出的请求（Esc）
void netRematchCancel();
// 对方离开了：取一次就清掉，主循环据此关会话并回主菜单
bool netTakePeerGone();

// ---- 输入 ----
// 单机时由 key_callback 直接调 playerServe / playerSwing；
// 联机时按键先进这两个队列，再由锁步器按 tick 派发（保证两边一致）。
void netPushServe(int zone, int tier = 1);	// zone 0..2；tier 0 轻 / 1 中 / 2 重
// 击球：tier 0..2；timingCode 0 甜 / 1 正常偏早 / 2 正常偏晚 / 3 勉强偏早 / 4 勉强偏晚
void netPushSwing(int tier, int zone, int action, int timingCode);

// ---- 自检用（命令行 --host/--join 时自动跑机器人）----
void netSetBot(bool on);				// 打开机器人：按固定节奏跑，用来验连通与同步
// 自检用：打开后按脚本走一遍「主机提议 → 客机同意 → 两边重开」，验证重赛流程
void netSetRematchBot(bool on);
// 出图用：强行把重赛浮层设在某个状态（st 0~4，t = 等待条秒数），单机也能截图
void netDebugRematch(int st, float t);
void netSetAutoExitFrames(int n);		// 跑够 n 帧打印报告并退出
void netSetPeerIP(const char* ip);		// 预留：主机侧提示用的对方 IP
bool netShouldQuit();					// 自检跑完了（主循环据此关窗）