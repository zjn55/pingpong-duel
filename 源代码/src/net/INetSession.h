#pragma once
// ===========================================================================
// net/INetSession.h —— 网络会话的抽象接口
//
// 游戏只认这个接口，不认识 socket、不认识 Winsock2、更不知道对面是谁。
// 于是「联机」可以整块摘掉：
//   · 离线编译（NET_DISABLED）：用 NetNull，所有函数空实现，一行玩法代码都不改
//   · 想换传输层（ENet / asio）：照着这个接口再写一个实现即可
//
// 接口只做两件事：
//   1) 把「某一 tick 的本地输入」发出去，并把同时算出的状态指纹捎带出去
//   2) 把「对面某一 tick 的输入」收进来
// 推进节奏（什么时候算下一个 tick）由 net/NetGame.cpp 的锁步器决定，不在这里。
// ===========================================================================

#include "NetProtocol.h"

class INetSession
{
public:
	virtual ~INetSession() {}

	// 每帧调用一次：收包、握手重发、超时判断。不阻塞。
	virtual void update() = 0;

	// 双端是否已经连上（握手完成）
	virtual bool ready() const = 0;

	// 本机是几号位：0 = 主机（近端，玩家侧） / 1 = 客机（远端）
	virtual int localSide() const = 0;

	// 把本地第 tick 个 tick 的输入排进发送缓冲；同时带上「已算完的最后一个 tick」的指纹
	// 参数：tick     —— uint32_t，这个输入属于第几个 tick
	//       in       —— const NetInput&，本 tick 的按键
	//       hashTick —— uint32_t，指纹对应的 tick（一般是 tick-1）
	//       hash     —— uint32_t，那个 tick 跑完后的状态指纹
	virtual void submit(uint32_t tick, const NetInput& in, uint32_t hashTick, uint32_t hash) = 0;

	// 取对面第 tick 个 tick 的输入
	// 参数：tick —— uint32_t，想要的 tick
	//       out  —— NetInput&，取到就写进去
	//       hash —— uint32_t&，顺带取出对面那个 tick 的指纹（没带就写 0）
	// 返回：bool，true = 这个 tick 的输入已经到了
	virtual bool remoteInput(uint32_t tick, NetInput& out, uint32_t& hash) = 0;

	// 通知对面「开局」（谁按 Enter 谁发；收到的一方也一起 matchStart）
	virtual void sendBegin() = 0;
	// 本帧是否收到了对面的「开局」
	virtual bool polledBegin() = 0;

	// ---- 主机权威用：快照 ----
	// 主机每帧把世界拍一张发给客机；客机只收不发（默认空实现，NetNull 不用改）
	virtual void submitSnapshot(const NetSnapshotPkt&) {}
	virtual bool pollSnapshot(NetSnapshotPkt&) { return false; }

	// ---- 赛末「再来一局」的商量（默认空实现，不认识这个的传输层可以不管）----
	// 参数：code —— uint8_t，见 NetRematchCode（1 请求 / 2 同意 / 3 拒绝）
	// 说明：UDP 会丢包，所以实现里要重复发几份，收到任意一份就算数
	virtual void sendRematch(uint8_t code) { (void)code; }
	// 取一条对面发来的商量消息
	// 参数：code —— uint8_t&，取到就写进去
	// 返回：bool，true = 还有一条待处理（队列空就返回 false，可以一回儿取完）
	virtual bool pollRematch(uint8_t& code) { (void)code; return false; }

	// 关掉会话（发 BYE、关 socket）
	virtual void close() = 0;

	// 清掉收发缓冲里残留的旧 tick（重开一局前必须调用）
	// 为什么需要：tick 号是「从 1 开始重新数」的，但传输层的缓冲里还压着上一局的
	// 第 1、2、3…… 个 tick。不清的话，主机一开局就会先吃到上一局的旧输入，
	// 客机的小人按着老节奏自己乱走，而这一局真正的操作反而被当成「过期」丢掉。
	// 默认空实现，单机/空传输层不用管。
	virtual void resetStream() {}

	// 对面还活着吗？
	// 为什么需要：UDP 没有「连接断开」这回事，对面按 Alt+F4 / 进程被杀时一个 BYE 都发不出来，
	// 只看 statusCode 会一直显示「已连接」。实现方按「多久没收到任何包」来判断。
	// 参数：无
	// 返回：bool，true = 还连着（默认实现：不做心跳检查，永远算活着）
	virtual bool peerAlive() const { return true; }

	// 状态码，给菜单显示用：0 未连接 / 1 连接中 / 2 已连接 / 3 出错
	virtual int statusCode() const = 0;
};