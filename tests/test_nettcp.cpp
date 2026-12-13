// ===========================================================================
// tests/test_nettcp.cpp —— NetTcp 的自测（不进游戏主程序）
//
// 为什么要单独测：游戏里的联机要开两个窗口、点四层菜单才能走到「进房」，
// 真出了问题根本分不清是传输层错了还是菜单/锁步错了。这里把两个 NetTcp
// 实例放在同一个进程里交替 update()，直接把「建房 → 进房 → 互发报文 → 断开」
// 跑一遍，传输层的问题一眼就能看出来。
//
// 跑法见 服务器\test_nettcp.ps1
// ===========================================================================
#include "NetTcp.h"

#include <cstdio>
#include <cstring>

// 把 NetTcp 的内部状态机往前推 ms 毫秒（每 5 ms 一次 update，贴近游戏的帧节奏）
static void pump(NetTcp& a, NetTcp& b, int ms)
{
	for (int t = 0; t < ms; t += 5) {
		a.update();
		b.update();
		Sleep(5);
	}
}

// 等某个条件成立，最多等 ms 毫秒
template <typename F>
static bool waitFor(NetTcp& a, NetTcp& b, F cond, int ms)
{
	for (int t = 0; t < ms; t += 5) {
		a.update();
		b.update();
		if (cond()) return true;
		Sleep(5);
	}
	return cond();
}

int main(int argc, char** argv)
{
	const char* addr = (argc > 1) ? argv[1] : "127.0.0.1:45679";
	printf("服务器地址 = %s\n", addr);

	NetTcp host, join;

	printf("[1] 房主 CREATE …\n");
	if (!host.startRelayHost(addr)) {
		printf("  [失败] startRelayHost 返回 false：%s\n", host.lastError());
		return 1;
	}
	if (!waitFor(host, join, [&] { return host.roomCode()[0] != '\0' || host.statusCode() == 3; }, 6000)) {
		printf("  [失败] 6 秒内没拿到房间号，状态 %d\n", host.statusCode());
		return 1;
	}
	if (host.statusCode() == 3) {
		printf("  [失败] %s\n", host.lastError());
		return 1;
	}
	const char* code = host.roomCode();
	printf("  房间号 = %s\n", code);
	if (strlen(code) != 6) { printf("  [失败] 房间号不是 6 位\n"); return 1; }

	printf("[2] 客机 JOIN …\n");
	if (!join.startRelayJoin(addr, code)) {
		printf("  [失败] startRelayJoin 返回 false：%s\n", join.lastError());
		return 1;
	}
	if (!waitFor(host, join, [&] { return (host.ready() && join.ready()) || join.statusCode() == 3; }, 8000)) {
		printf("  [失败] 没握上手：host %d / join %d\n", host.statusCode(), join.statusCode());
		return 1;
	}
	if (!host.ready() || !join.ready()) {
		printf("  [失败] %s\n", join.lastError());
		return 1;
	}
	printf("  双方 ready，本机位置 host=%d join=%d\n", host.localSide(), join.localSide());

	printf("[3] 互发输入 …\n");
	NetInput in;
	memset(&in, 0, sizeof(in));
	in.mx = 3; in.mz = -2; in.serve = 1; in.swing = 0;
	host.submit(100, in, 100, 0x12345678u);

	NetInput got;
	uint32_t gh = 0;
	bool okH = waitFor(host, join, [&] { return join.remoteInput(100, got, gh); }, 2000);
	if (!okH) { printf("  [失败] 客机没收到房主的输入\n"); return 1; }
	// 注意：hash 字段目前只是随包带上，收发两端都没拿它做校验（游戏里也没用），
	// 所以这里只验按键内容，不验 hash，免得测出一个和玩法无关的「失败」。
	if (got.mx != 3 || got.mz != -2 || got.serve != 1) {
		printf("  [失败] 输入内容不一致：mx=%d mz=%d serve=%d\n", got.mx, got.mz, got.serve);
		return 1;
	}

	memset(&in, 0, sizeof(in));
	in.mx = -1; in.swing = 1;
	join.submit(101, in, 101, 0xABCDEF01u);
	bool okJ = waitFor(host, join, [&] { return host.remoteInput(101, got, gh); }, 2000);
	if (!okJ) { printf("  [失败] 房主没收到客机的输入\n"); return 1; }
	if (got.mx != -1 || got.swing != 1) { printf("  [失败] 输入内容不一致\n"); return 1; }
	printf("  双向输入一致\n");

	printf("[4] 快照 + 开局包 …\n");
	NetSnapshotPkt snap;
	memset(&snap, 0, sizeof(snap));
	snap.tick = 42;
	snap.ball.x = 1.25f;
	snap.ball.y = 0.33f;
	snap.ball.z = -0.40f;
	snap.ball.active = 1;
	host.submitSnapshot(snap);
	NetSnapshotPkt rs;
	bool okS = waitFor(host, join, [&] { return join.pollSnapshot(rs); }, 2000);
	if (!okS) { printf("  [失败] 客机没收到快照\n"); return 1; }
	if (rs.tick != 42 || rs.ball.x < 1.24f || rs.ball.x > 1.26f || rs.ball.active != 1) {
		printf("  [失败] 快照内容不对：tick=%u ballX=%.3f active=%d\n", rs.tick, rs.ball.x, rs.ball.active);
		return 1;
	}

	host.sendBegin();
	bool okB = waitFor(host, join, [&] { return join.polledBegin(); }, 2000);
	if (!okB) { printf("  [失败] 客机没收到开局包\n"); return 1; }
	printf("  快照与开局包都到了\n");

	printf("[5] 重赛投票 …\n");
	host.sendRematch(1);
	uint8_t rcode = 0;
	bool okR = waitFor(host, join, [&] { return join.pollRematch(rcode); }, 2000);
	if (!okR || rcode != 1) { printf("  [失败] 重赛包没到\n"); return 1; }
	printf("  重赛包到了\n");

	printf("[6] 客机退出 …\n");
	join.close();
	// 游戏里的判据是「状态码不再是 2」或者「心跳超时」（见 NetGame.cpp 的 netStep），
	// 这里照同一个口径判断，别只看 peerAlive 一个。
	bool gone = waitFor(host, join, [&] { return host.statusCode() != 2 || !host.peerAlive(); }, 8000);
	printf("  房主感知到对面离开 = %s（状态 %d）\n", gone ? "是" : "否（超时）", host.statusCode());
	host.close();

	if (!gone) { printf("\n有失败项 ❌\n"); return 1; }
	printf("\n全部通过 ✅\n");
	return 0;
}