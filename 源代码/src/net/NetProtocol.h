#pragma once
// ===========================================================================
// net/NetProtocol.h —— 联机协议：输入 + 击球事件 + 状态快照
//
// 同步模型（方案 A）：
//   · 主机权威：比分、局分、道具流程、发球/击球判定由主机算；
//   · 球由两端各自按固定 1/120 秒本地模拟：主机在击球瞬间把「击球事件」
//     （起点 + 初速度 + 力度 + 所属 tick）随快照发给客机，客机用同一个 ballStep()
//     从该 tick 起追平到主机当前 tick；之后只靠快照里的校验哈希定期核对，
//     不一致才用主机球状态纠偏；
//   · 玩家操作仍然双向发送：客机把自己的 WASD/发球/击球按键发给主机，
//     同时本地预测自己的走位，避免操作慢半拍。
// 物理步长固定 1/120 秒（NET_TICK_DT），两边都用同一套确定性物理。
//
// 本文件只放纯数据结构，不认识 socket，也不认识游戏。
// ===========================================================================

#include <stdint.h>

// ---- 网络常量（端口号是全项目唯一的自定义标识，改这里就全改）----
static const uint16_t NET_PORT = 45678;			// UDP 端口（双方必须一致）
static const uint32_t NET_MAGIC = 0x504F4E47u;	// "PONG"，用来丢弃不是本程序的包

// 本地输入提前几个 tick 排进队列：等于给网络抖动留的缓冲，
// 4 个 tick = 1/30 秒，局域网同交换机下足够。
static const int NET_INPUT_DELAY = 4;

// 一个包里重复带最近几个 tick：UDP 丢一个包不要紧，下一个包会把它补齐
static const int NET_MAX_ENTRIES = 4;

// 每个 tick 固定推进多少秒（两边必须完全一致，不能改）
static const float NET_TICK_DT = 1.0f / 120.0f;

// 一个房间最多几个座位（和 服务器/relay_server.py 的 MAX_MEMBERS 必须一致）
// 座位 0 固定是房主；2 个人在场上打，其余坐椅子
static const int NET_MAX_MEMBERS = 6;

// ---------------------------------------------------------------------------
// 一 tick 的输入（4 字节）
// 说明：4 个 int8/uint8 拼起来，正好 4 字节，不需要考虑字节序对齐问题。
// ---------------------------------------------------------------------------
struct NetInput
{
	int8_t  mx;			// 左右：-1 左 / 0 不动 / +1 右（对应 A / D）
	int8_t  mz;			// 前后：-1 前 / 0 不动 / +1 后（对应 W / S）
	uint8_t serve;		// 发球：0 没有，1 + 落点 + 3*力度档（1~9，兼容旧 1~3）
	uint8_t swing;		// 击球：0 没有，1 + 落点 + 3*动作 + 9*力度档 + 27*时机档（1~135）
						//   1~3 高球左中右，4~6 正常左中右，7~9 扣杀左中右
	// 外观（头像 / 球色 / 拖尾色）：反正每个 tick 都要发这一包，顺手捎上 8 字节，
	// 不用为了「换了个表情」再开一种新包。编解码见 game/Appearance.h 的 lookPack/lookUnpack
	uint8_t look[8];
};

// ---------------------------------------------------------------------------
// 包类型
// ---------------------------------------------------------------------------
enum NetPktType
{
	NETPKT_HELLO   = 1,		// 客机 → 主机：我要进来
	NETPKT_WELCOME = 2,		// 主机 → 客机：进来吧，你是 1 号位
	NETPKT_INPUTS  = 3,		// 客户端 → 主机：最近几帧的按键
	NETPKT_BEGIN   = 4,		// 双向：开局（谁按 Enter 谁发，双方同时 matchStart）
	NETPKT_BYE     = 5,		// 双向：我走了
	NETPKT_SNAP    = 6,		// 主机 → 全员：一份世界快照（球位、两人、比分）
	NETPKT_REMATCH = 7,		// 双向：赛末「再来一局」的商量（请求 / 同意 / 拒绝）
	NETPKT_ROOM    = 8,		// 主机 → 全员：房间成员表（谁在座、谁在场上、BO、局分）
	NETPKT_HALL    = 9,		// 双向：远程联机球馆大厅的在场/位置/邀请状态（走中继 TCP 转发）
	NETPKT_HALL_BACK = 10,	// 双向：一方从对局返回球馆大厅，通知对面也回大厅
	NETPKT_PING    = 12,	// 局域网 UDP：测往返延迟（信号格用）
	NETPKT_PONG    = 13
};

// ---------------------------------------------------------------------------
// 「再来一局」的三种意思
// 为什么不让按 Enter 的那一方直接重开：两边各自跑各自的世界，
// 单边重开就是一边在打新局、一边还停在结算画面，比分和球的位置全对不上。
// 所以这里做成一问一答：请求方只发 ASK，收到对方 YES 两边才同时 matchStart。
// ---------------------------------------------------------------------------
enum NetRematchCode
{
	NET_REMATCH_ASK = 1,	// 我想再来一局，你同意吗
	NET_REMATCH_YES = 2,	// 同意（收到这个就一起重开）
	NET_REMATCH_NO  = 3		// 拒绝 / 收回请求
};

// 协商包：只有 1 个有效字节，故意做得极小（这种包靠重复发几份来抗丢包）
// 定义在文件末尾（它要用 NetPktHeader）

struct NetPktHeader
{
	uint32_t magic;			// 必须是 NET_MAGIC
	uint16_t type;			// NetPktType
	uint16_t side;			// 发送方的位置编号（0 玩家侧 / 1 对面）
};

// 一个 tick 的「输入 + 状态指纹」
// hash 是发送方跑完这个 tick 之后的状态指纹，用来发现两边算歪了
struct NetEntry
{
	uint32_t tick;
	NetInput in;
	uint32_t hash;
};

// 输入包：从 baseTick 开始的一串（最近的几个 tick 都带上，天然抗丢包）
struct NetInputPkt
{
	NetPktHeader h;
	uint32_t baseTick;
	uint8_t  count;			// 有效条数（≤ NET_MAX_ENTRIES）
	uint8_t  pad[3];
	uint32_t matchId;		// 对局编号：远程换对手/回球馆重开时丢弃上一场的残留按键
	uint32_t hashTick;		// 发送方最近算完的 tick
	uint32_t hashValue;		// 那个 tick 跑完后的状态指纹
	NetEntry e[NET_MAX_ENTRIES];
};

// ---------------------------------------------------------------------------
// 世界快照（主机 → 客机）
// 方案 A：快照里的球状态主要用于「重置/持球同步/哈希不一致时纠偏」；
// 正常飞行中客机用本地 ballStep 推球，不会每帧把球坐标硬抄过去。
// 同时携带最近一次击球事件，让客机从同一初速度本地起飞。
// ---------------------------------------------------------------------------
struct NetBallSnap
{
	float x, y, z;			// 球心世界坐标
	float vx, vy, vz;		// 球速度（纠偏时要用）
	float lifeTime;			// 本拍已飞时长
	uint8_t active;			// 1 = 球在飞
	uint8_t held;			// 1 = 球在发球方手里
	uint8_t lastHitter;		// 最后一个击球的人（0 / 1）
	uint8_t bounced0;		// 0 侧台面是否已弹过
	uint8_t bounced1;		// 1 侧台面是否已弹过
	int8_t  lastBounceSide;	// 最近弹台半场（-1 没弹过）
	uint8_t pad[2];
};

struct NetSideSnap
{
	float x, z;				// 脚底位置（x 左右 / z 前后）
	float swing;			// 挥拍剩余时间（>0 表示在挥）
	uint8_t swingType;		// 挥拍动作 0 高球 / 1 扣杀 / 2 普通
	uint8_t pad[3];
};

struct NetSnapshotPkt
{
	NetPktHeader h;			// type = NETPKT_SNAP, side = 本次对局的主机座位号
	uint32_t tick;			// 这个快照对应的主机固定物理 tick
	uint32_t matchId;		// 对局编号：球馆里换一对人开打时用来丢弃上一场残留快照
	NetBallSnap ball;
	uint32_t ballHash;		// 主机这个 tick 算完后的球状态指纹（客机本地算完对比）

	// ---- 最近一次击球/发球事件（方案 A：客机据此本地起飞并追到当前 tick）----
	uint32_t launchSeq;		// 击球事件序号（0 = 还没发生过）
	uint32_t launchTick;	// 这一拍发生在主机的第几个 tick
	float    launchX, launchY, launchZ;		// 出球点
	float    launchVX, launchVY, launchVZ;	// 初速度
	float    launchPower;	// 连续力度倍率（决定音效）
	uint8_t  launchHitter;	// 击球方
	uint8_t  launchPad[3];

	NetSideSnap side[2];	// 0 近端 / 1 远端
	int16_t  scoreP, scoreAI;
	int8_t   serveSide;
	int8_t   over;
	int8_t   lastPointWinner;
	float    pointPause;
	uint8_t  evt;			// 音效事件位：1 击球 / 2 落台 / 4 得分

	// ---- 大比分（局分）----
	// 主机是唯一跑规则的一方，局分也只能由它算，客机照抄
	int8_t   roundP;		// 玩家赢了几局
	int8_t   roundAI;		// AI 赢了几局
	int8_t   roundNo;		// 现在是第几局
	uint8_t  roundEnded;	// 1 = 本局刚结束，正在局间停顿
	int8_t   roundWinner;	// 刚结束这局谁赢的

	// ---- 相持回合数 / 发球得分（同样只有主机数得准）----
	uint8_t  rally;			// 本分里球过网的次数（发球那次不算）
	uint8_t  servePoint;	// 1 = 这一分是发球方拿下的
	float    serveClock;	// 发球时限还剩几秒（客机照着画进度条）
	uint8_t  serveTimeout;	// 1 = 这一分是发球超时判的
	uint8_t  pad[3];

	// 主机自己的外观（客机要拿它贴「对面」小人的脸、染对面打过来的球）
	uint8_t  look[8];		// 同 NetInput::look，见 game/Appearance.h

	// ---- 多人房：场上这两侧分别坐的是几号位 ----
	// side[0] / side[1] 只是「球台近端 / 远端」，跟座位号是两回事：
	// 2 号位可能坐在近端，也可能坐在远端，得由主机说了算。
	// 观战者靠这两个字节知道该给谁贴谁的脸、谁的名字。
	uint8_t  playing[2];	// playing[0] = 近端座位号, playing[1] = 远端座位号
	uint8_t  pad2[2];		// 对齐，别让 sizeof 变奇数

	// ---- 道具赛（联机）：主机跑规则，客机照抄着画 ----
	// 猜球、选道具、道具效果全都由主机算，客机只负责显示和自己的按键
	uint8_t  coinPhase;		// 0 没有 / 1 等藏球 / 2 等猜 / 3 展示结果
	uint8_t  coinServFirst;	// 猜球结果：谁先发球（0 / 1）
	float    coinClock;		// 猜球倒计时
	int8_t   coinGuesser;	// 随机决定的猜球方
	int8_t   coinHider;		// 藏球方 = 1 - coinGuesser
	int8_t   coinSide;		// 球藏在哪边 (-1 还没藏 / 0 左 / 1 右)
	int8_t   coinGuess;		// 猜球方猜的边 (-1 还没猜 / 0 左 / 1 右)
	uint8_t  pickPhase;		// 0 / 1 等发球 / 2 展示
	uint8_t  pickTurn;		// 轮到哪一侧
	uint8_t  pickFirst;		// 谁先选
	int8_t   pickBroken;	// 已经碎掉的那一格（-1 无）
	int8_t   pickZone;		// 这一球穿到哪格
	int8_t   pickGot0;		// 0 侧选到的道具
	int8_t   pickGot1;
	uint8_t  pickHalf0;		// 0 侧这次是否减半
	uint8_t  pickHalf1;
	float    pickClock;		// 选道具倒计时
	int8_t   itemHeld0;		// 0 侧手上还没用的道具
	int8_t   itemHeld1;
	uint8_t  itemHalf0;
	uint8_t  itemHalf1;
	float    paddleK0;		// 0 侧球拍倍率（1.0 / 1.5 / 0.5）
	float    paddleK1;
	float    powerK0;		// 0 侧击球力度倍率
	float    powerK1;

	// 道具效果还剩几个得分回合（客机右侧那块「我方 / 对方」状态要从这儿读，
	// 光有倍率看不出来还剩几分）
	int8_t   bigTurns0;
	int8_t   bigTurns1;
	int8_t   shrinkTurns0;
	int8_t   shrinkTurns1;
	int8_t   powerTurns0;
	int8_t   powerTurns1;
	uint8_t  effPad[2];		// 对齐
};

// ---------------------------------------------------------------------------
// 房间成员表（主机 → 全员）
// 为什么由主机发而不是服务器发：谁在场上打球、谁坐椅子、各自赢了几局，
// 这些是「玩法」层面的判断，只有跑规则的主机知道；服务器只管谁连着线。
// ---------------------------------------------------------------------------
struct NetMemberInfo
{
	uint8_t  slot;			// 座位号 0..3
	uint8_t  flags;			// bit0 = 在座 · bit1 = 场上 · bit2 = 房主
	uint8_t  look[8];		// 头像 / 球色 / 拖尾色
	int16_t  roundWins;		// 本场 BO 已经赢了几局
	uint8_t  pad[3];
};

// 成员标志位
enum NetMemberFlag
{
	NET_MB_PRESENT = 1,		// 这个座位有人
	NET_MB_PLAYING = 2,		// 这个人现在在场上打球
	NET_MB_HOST    = 4		// 这个人是房主（座位 0）
};

// 房间阶段
enum NetRoomPhase
{
	NET_ROOM_WAIT   = 0,	// 人还没凑齐 / 还没开局
	NET_ROOM_PLAY   = 1,	// 正在打
	NET_ROOM_ROTATE = 2		// 一场打完，正在轮换（输家下场、队首顶上）
};

struct NetRoomPkt
{
	NetPktHeader h;			// type = NETPKT_ROOM, side = 主机座位号（0）
	uint8_t  count;			// 房间里一共几个人
	uint8_t  bo;			// 几局几胜：1 = 一局定胜负 / 2 = 三局两胜 / 3 = 五局三胜
	uint8_t  phase;			// NetRoomPhase
	uint8_t  itemMode;		// 房主建房时选的模式：0 = 经典 / 1 = 道具赛（全房跟着房主）
	uint8_t  playing[2];	// 场上两个座位号（和快照里的含义一致）
	NetMemberInfo m[NET_MAX_MEMBERS];
};

// ---------------------------------------------------------------------------
// 局域网直连（UDP）的握手包：HELLO 和 WELCOME 共用这一份小结构
// 目的：把「建房时选的模式」和「整场打几局」捎过去。
// 之前这两个值只有各自菜单知道，两边设置不一样就会一边道具一边经典。
// ---------------------------------------------------------------------------
struct NetHelloPkt
{
	NetPktHeader h;			// magic / type（HELLO 或 WELCOME）/ side
	uint8_t itemMode;		// 0 = 经典 / 1 = 道具赛（以房主为准）
	uint8_t bo;				// 整场打几局：1 / 3 / 5 / 7
	uint8_t pad[2];			// 对齐
};

// ---------------------------------------------------------------------------
// 「再来一局」的协商包（赛末用，见上面 NetRematchCode）
// 放在文件最后：它要用 NetPktHeader，而 NetPktHeader 在前面才声明
// ---------------------------------------------------------------------------
struct NetRematchPkt
{
	NetPktHeader h;			// type = NETPKT_REMATCH
	uint8_t code;			// NetRematchCode
	uint8_t pad[3];			// 对齐，别让 sizeof 变成 11
};

// ---------------------------------------------------------------------------
// 远程联机球馆大厅状态包（走中继 TCP 转发，和局域网的 UDP 广播包字段对应）
// 一条包 = 发送者在大厅里的全部状态：位置 / 朝向 / 身体颜色 / 邀请与确认序号。
// 中继不认识这种包，只按 DATA 原样加 1 字节发送者座位号广播给同房间的人。
// ---------------------------------------------------------------------------
struct NetHallPkt
{
	NetPktHeader h;			// type = NETPKT_HALL, side = 发送者座位号
	uint16_t flags;			// 1 发着邀请 / 2 已确认 / 4 离开大厅
	uint16_t pad;
	uint32_t playerId;		// 发送者座位号 + 1（和 LanLobby 的 myId/peer.id 对应）
	int32_t  inviteTable;	// -1 = 没发邀请
	uint32_t inviteSeq;
	int32_t  acceptTable;	// -1 = 没在确认
	uint32_t acceptSeq;
	float    x, z;			// 球馆里的脚底位置
	float    yaw;			// 朝向（度）
	uint8_t  bodyR, bodyG, bodyB, pad2;	// 身体颜色（0~255）
	uint32_t inviteTarget;	// 邀请发给谁的 playerId（0 = 不指定）
	uint32_t acceptTarget;	// 接受了谁的邀请（对方 playerId）
	uint8_t  inviteItem;	// 邀请里定的模式：0 经典 / 1 道具
	uint8_t  inviteBo;		// 邀请里定的赛制：1 / 3 / 5 / 7
	uint8_t  myPlaying;		// 1 = 正在球台上对局
	uint8_t  myPlayingTable;	// 对局球台号 0..7（255 = 无）
	uint32_t matchId;		// 本次对局的唯一编号
	uint8_t  avatar;		// 表情头像编号 0..7（球馆里贴到脸上）
	uint8_t  padAvatar[3];
	char     nick[16];		// 玩家昵称（ASCII 字母/数字/'-'，最多 12 个，空串 = 默认「玩家 N」）
};

// 局域网 UDP 测延迟
struct NetPingPkt
{
	NetPktHeader h;
	uint32_t stamp;
};