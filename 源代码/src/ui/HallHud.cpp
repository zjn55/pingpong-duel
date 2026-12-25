// ===========================================================================
// ui/HallHud.cpp —— 球馆模式（GS_HALL）的 2D 提示层：馆名 / 房间人数 / 玩家列表 /
//                   邀请列表 / 邀请信号 / 远程房主面板 / 操作提示
//
// 从 main.cpp 拆出来的「球馆 HUD」：只依赖 ui/Hud（2D 贴图与数字绘制）、
// ui/Menu（动态字形 + 面板是否开着）、game/HallWalk（悬停球台）、net/LanLobby（大厅数据）。
// ===========================================================================
#include "HallHud.h"
#include "Hud.h"
#include "Menu.h"
#include "../core/Globals.h"
#include "../game/HallWalk.h"
#include "../net/LanLobby.h"
#include "../net/NetGame.h"
#include "../net/ServerHost.h"
#include "../audio/Audio.h"

#include <glm/glm.hpp>
#include <stdint.h>
#include <string.h>
// 一行「贴图片段 + 彩色数字」混排居中（联机大厅邀请信号用）
struct HudSeg {
	const char* tex;		// 非空 = 画这张文字贴图
	int number;				// >=0 = 画这个数字
	float r, g, b;
};
static void drawSegLine(float cx, float y, float h, const HudSeg* segs, int n)
{
	float total = 0.0f;
	for (int i = 0; i < n; i++) {
		if (segs[i].tex != NULL) total += hudWidth(segs[i].tex, h) + 2.0f;
		else total += hudNumberWidth(segs[i].number, h) + 4.0f;
	}
	float x = cx - total * 0.5f;
	for (int i = 0; i < n; i++) {
		if (segs[i].tex != NULL) {
			drawHudImage(segs[i].tex, x, y, h);
			x += hudWidth(segs[i].tex, h) + 2.0f;
		}
		else {
			drawHudNumberColored(segs[i].number, x, y, h, segs[i].r, segs[i].g, segs[i].b);
			x += hudNumberWidth(segs[i].number, h) + 4.0f;
		}
	}
}

// 左上角「可接受的邀请」列表项（绘制和点击判定共用同一份矩形）
struct HallInviteRow
{
	float x, y, w, h;
	uint32_t fromId;
	int table;
	bool pub;
};

static int hallInviteRows(HallInviteRow rows[5], float* outTitleY)
{
	int n = lanLobbyActive() ? lanLobbyIncomingInviteCount() : 0;
	if (n > 5) n = 5;
	int pc = lanLobbyRoomCount();
	if (pc < 1) pc = 1;
	if (pc > 6) pc = 6;
	float titleY = 46.0f + (float)pc * 24.0f + 6.0f;
	if (outTitleY != NULL) *outTitleY = titleY;
	float y = titleY + 24.0f;
	for (int i = 0; i < n; i++) {
		uint32_t fromId = 0, targetId = 0;
		int table = -1, bo = 3;
		bool item = false;
		if (!lanLobbyIncomingInviteAt(i, &fromId, &table, &item, &bo, &targetId)) break;
		rows[i].x = 16.0f;
		rows[i].y = y;
		rows[i].w = 368.0f;
		rows[i].h = 40.0f;
		rows[i].fromId = fromId;
		rows[i].table = table;
		rows[i].pub = (targetId == 0);
		y += 46.0f;
	}
	return n;
}

// 鼠标点左上角邀请列表：换算到虚拟画布（高 640），命中就接受该玩家的邀请
bool hallHudClickInvite(double mx, double my)
{
	if (gameState != GS_HALL || menuPageOpen() || !lanLobbyActive()) return false;
	if (HEIGHT <= 0) return false;
	float scale = 640.0f / (float)HEIGHT;
	double vx = mx * scale;
	double vy = my * scale;
	HallInviteRow rows[5];
	int n = hallInviteRows(rows, NULL);
	for (int i = 0; i < n; i++) {
		const HallInviteRow& r = rows[i];
		if (vx >= r.x && vx <= r.x + r.w && vy >= r.y && vy <= r.y + r.h) {
			if (lanLobbyAcceptFrom(r.fromId, -1)) {
				audioPlay("ui", 0.6f);
				return true;
			}
		}
	}
	return false;
}

// ---------------------------------------------------------------------------
// 球馆模式（GS_HALL）的 2D 提示层：馆名 / 房间人数 / 邀请信号 / 操作提示
// ---------------------------------------------------------------------------
void drawHallHud()
{
	static const float VH = 640.0f;
	float VW = 640.0f * (float)WIDTH / ((HEIGHT > 0) ? (float)HEIGHT : 1.0f);
	if (VW < 640.0f) VW = 640.0f;

	hudBegin2DVirtual(VW, VH);
	hudSetAdditive(true);

	// 右上角远程房主面板的显示条件（标题排布和后面画面板共用）
	const char* rc = netRoomCode();
	const char* pubAddr = serverHostAddr();
	bool showRemoteHostPanel = lanLobbyActive() && lanLobbyRemote() && netIsHost()
		&& rc != NULL && rc[0] != '\0' && pubAddr != NULL && pubAddr[0] != '\0';
	// 大厅状态行统一放屏幕底部（操作提示上方）：上方要留给左上玩家列表 /
	// 邀请列表和右上远程房间面板，居中压在顶部会互相遮挡。
	float statusY = VH - 80.0f;

	// 馆名：联机大厅里上移到玩家列表上方，并避开右上房间面板与左上房间人数
	// （窗口较窄时标题会自动左移 / 等比缩小，不会钻到面板底下）
	{
		float titleH = 30.0f;
		float titleCx = VW * 0.5f;
		float titleY = lanLobbyActive() ? 8.0f : 22.0f;
		if (lanLobbyActive()) {
			float leftEdge = 150.0f;
			float rightEdge = showRemoteHostPanel ? (VW - 280.0f - 16.0f - 12.0f) : (VW - 24.0f);
			float avail = rightEdge - leftEdge;
			if (avail < 120.0f) {
				leftEdge = 24.0f;
				avail = rightEdge - leftEdge;
				if (avail < 80.0f) avail = 80.0f;
			}
			float tw = hudWidth("m_hall_title", titleH);
			if (tw > avail && tw > 1.0f) {
				titleH *= avail / tw;
				tw = hudWidth("m_hall_title", titleH);
			}
			if (titleCx + tw * 0.5f > rightEdge) titleCx = rightEdge - tw * 0.5f;
			if (titleCx - tw * 0.5f < leftEdge) titleCx = leftEdge + tw * 0.5f;
		}
		drawHudCenter("m_hall_title", titleCx, titleY, titleH);
	}
	if (lanLobbyActive()) {
		// ---- 左上角：房间人数 / 最多 6 人 ----
		{
			float h = 20.0f;
			float x = 24.0f, y = 22.0f;
			drawHudImage("m_room_pre", x, y, h);
			x += hudWidth("m_room_pre", h) + 8.0f;
			int rc = lanLobbyRoomCount();
			drawHudNumberColored(rc, x, y, h, 0.55f, 0.95f, 1.0f);
			x += hudNumberWidth(rc, h) + 6.0f;
			drawHudImage("m_room_suf", x, y + 1.0f, 17.0f);
		}

		// ---- 左上角：玩家列表（编号 + 昵称；没起昵称显示「玩家 N」；自己那行标「你」）----
		// 排序按玩家编号（1..6），保证同房间所有人看到的列表顺序一致
		{
			uint32_t ids[6];
			int pc = 0;
			uint32_t me = lanLobbyMyId();
			ids[pc++] = me;
			int peerN = lanLobbyPeerCount();
			for (int i = 0; i < peerN && pc < 6; i++) {
				uint32_t pid = 0;
				glm::vec3 ppos(0.0f), pbody(0.0f);
				float pyaw = 0.0f;
				bool busy = false, aiP = false;
				int bt = -1;
				if (lanLobbyPeerAt(i, pid, ppos, pyaw, pbody, busy, bt, aiP)) ids[pc++] = pid;
			}
			for (int i = 1; i < pc; i++) {
				uint32_t key = ids[i];
				int kn = lanLobbyPlayerNo(key);
				int j = i - 1;
				while (j >= 0 && lanLobbyPlayerNo(ids[j]) > kn) {
					ids[j + 1] = ids[j];
					j--;
				}
				ids[j + 1] = key;
			}
			static const char* pnumTex[6] = { "m_pnum1", "m_pnum2", "m_pnum3", "m_pnum4", "m_pnum5", "m_pnum6" };
			float ly = 46.0f;
			for (int k = 0; k < pc; k++) {
				uint32_t pid = ids[k];
				int no = lanLobbyPlayerNo(pid);
				if (no < 1) no = 1;
				if (no > 6) no = 6;
				bool self = (pid == me);
				hudSetAdditive(false);
				if (self) hudDrawRect(18.0f, ly, 250.0f, 22.0f, 0.10f, 0.24f, 0.28f, 0.80f);
				else      hudDrawRect(18.0f, ly, 250.0f, 22.0f, 0.04f, 0.06f, 0.09f, 0.62f);
				hudSetAdditive(true);
				if (self) drawHudNumberColored(no, 26.0f, ly + 2.0f, 18.0f, 0.50f, 0.98f, 0.92f);
				else      drawHudNumberColored(no, 26.0f, ly + 2.0f, 18.0f, 1.00f, 0.84f, 0.40f);
				const char* nick = self ? lanLobbyMyNickname() : lanLobbyPeerNickname(pid);
				float nx = 46.0f;
				float nw = 0.0f;
				if (nick != NULL && nick[0] != '\0') {
					menuDrawGlyph(nick, nx, ly + 2.5f, 17.0f, true);
					nw = menuGlyphWidth(nick, 17.0f);
					hudSetAdditive(true);
				}
				else {
					hudSetAdditive(true);
					drawHudImage(pnumTex[no - 1], nx, ly + 2.0f, 18.0f);
					nw = hudWidth(pnumTex[no - 1], 18.0f);
				}
				if (self) {
					hudSetAdditive(true);
					drawHudImage("m_lobby_you", nx + nw + 8.0f, ly + 2.5f, 16.0f);
				}
				ly += 24.0f;
			}
		}

		// ---- 玩家列表下方：可点击的邀请列表（直接点「接受」就能接，不用跑回球台）----
		{
			HallInviteRow rows[5];
			float titleY = 0.0f;
			int n = hallInviteRows(rows, &titleY);
			if (n > 0) {
				static const char* pnumTex[6] = { "m_pnum1", "m_pnum2", "m_pnum3", "m_pnum4", "m_pnum5", "m_pnum6" };
				hudSetAdditive(true);
				drawHudImage("m_inv_title", 20.0f, titleY, 18.0f);
				for (int i = 0; i < n; i++) {
					const HallInviteRow& r = rows[i];
					hudSetAdditive(false);
					hudDrawRect(r.x, r.y, r.w, r.h, 0.08f, 0.16f, 0.15f, 0.88f);
					hudDrawRect(r.x, r.y, r.w, 2.0f, 0.35f, 0.80f, 0.55f, 0.90f);
					hudDrawRect(r.x, r.y + r.h - 2.0f, r.w, 2.0f, 0.35f, 0.80f, 0.55f, 0.90f);
					hudDrawRect(r.x, r.y, 2.0f, r.h, 0.35f, 0.80f, 0.55f, 0.90f);
					hudDrawRect(r.x + r.w - 2.0f, r.y, 2.0f, r.h, 0.35f, 0.80f, 0.55f, 0.90f);
					hudSetAdditive(true);

					float cx = r.x + 10.0f;
					float ty = r.y + 11.0f;
					int fromNo = lanLobbyPlayerNo(r.fromId);
					if (fromNo < 1) fromNo = 1;
					if (fromNo > 6) fromNo = 6;
					drawHudNumberColored(fromNo, cx, ty, 17.0f, 0.55f, 0.95f, 1.0f);
					cx += hudNumberWidth(fromNo, 17.0f) + 5.0f;
					const char* nick = lanLobbyPeerNickname(r.fromId);
					if (nick != NULL && nick[0] != '\0') {
						menuDrawGlyph(nick, cx, ty, 16.0f, true);
						cx += menuGlyphWidth(nick, 16.0f) + 8.0f;
						hudSetAdditive(true);
					}
					else {
						hudSetAdditive(true);
						drawHudImage(pnumTex[fromNo - 1], cx, r.y + 10.0f, 18.0f);
						cx += hudWidth(pnumTex[fromNo - 1], 18.0f) + 8.0f;
					}
					drawHudImage("m_sig_at", cx, ty, 17.0f);
					cx += hudWidth("m_sig_at", 17.0f) + 2.0f;
					drawHudNumberColored(r.table + 1, cx, ty, 17.0f, 1.0f, 0.84f, 0.40f);
					cx += hudNumberWidth(r.table + 1, 17.0f) + 2.0f;
					drawHudImage("m_myinv_end", cx, ty, 17.0f);
					cx += hudWidth("m_myinv_end", 17.0f) + 5.0f;
					if (r.pub) drawHudImage("m_inv_public", cx, ty + 1.0f, 15.0f);

					// 右侧「接受」小按钮
					float bx = r.x + r.w - 78.0f, by = r.y + 6.0f, bw = 68.0f, bh = 28.0f;
					hudSetAdditive(false);
					hudDrawRect(bx, by, bw, bh, 0.16f, 0.52f, 0.30f, 0.95f);
					hudDrawRect(bx, by, bw, 2.0f, 0.55f, 0.95f, 0.65f, 0.95f);
					hudDrawRect(bx, by + bh - 2.0f, bw, 2.0f, 0.55f, 0.95f, 0.65f, 0.95f);
					hudSetAdditive(true);
					float ah = 16.0f;
					float aw = hudWidth("m_hall_accept", ah);
					drawHudImage("m_hall_accept", bx + (bw - aw) * 0.5f, by + (bh - ah) * 0.5f, ah);
				}
			}
		}

		// 右上角：远程联机房主信息（地址 + 6 位房间号一直显示，方便随时发给朋友）
		{
			if (showRemoteHostPanel) {
				float pw = 280.0f, ph = 80.0f;
				float px = VW - pw - 16.0f, py = 18.0f;
				hudSetAdditive(false);
				hudDrawRect(px, py, pw, ph, 0.04f, 0.08f, 0.11f, 0.82f);
				hudDrawRect(px, py, pw, 2.0f, 0.35f, 0.80f, 0.90f, 0.90f);
				hudDrawRect(px, py + ph - 2.0f, pw, 2.0f, 0.35f, 0.80f, 0.90f, 0.90f);
				hudDrawRect(px, py, 2.0f, ph, 0.35f, 0.80f, 0.90f, 0.90f);
				hudDrawRect(px + pw - 2.0f, py, 2.0f, ph, 0.35f, 0.80f, 0.90f, 0.90f);

				hudSetAdditive(true);
				float lh = 15.0f;
				drawHudImage("m_srv_code", px + 10.0f, py + 9.0f, lh);
				float cw = hudWidth("m_srv_code", lh);
				menuDrawGlyph(rc, px + 10.0f + cw + 8.0f, py + 5.0f, 24.0f, false);

				hudSetAdditive(true);
				float ah = 13.0f;
				float labW = hudWidth("m_srv_addr", ah);
				drawHudImage("m_srv_addr", px + 10.0f, py + 39.0f, ah);
				float avail = pw - 20.0f - labW - 6.0f;
				float addrH = ah;
				float addrW = menuGlyphWidth(pubAddr, addrH);
				if (addrW > avail && addrW > 1.0f) {
					addrH *= avail / addrW;
					addrW = menuGlyphWidth(pubAddr, addrH);
				}
				menuDrawGlyph(pubAddr, px + 10.0f + labW + 6.0f, py + 39.0f, addrH, true);

				hudSetAdditive(true);
				float tipH = 12.0f;
				float tipW = hudWidth("m_lobby_remote_tip", tipH);
				float tipAvail = pw - 20.0f;
				if (tipW > tipAvail && tipW > 1.0f) tipH *= tipAvail / tipW;
				drawHudImage("m_lobby_remote_tip", px + 10.0f, py + 60.0f, tipH);
			}
		}

		// ---- 馆名下面一行：优先显示发给我的邀请 / 等待接受 / 其他邀请信号 / 正在对局 ----
		uint32_t incFrom = 0;
		int incTable = -1;
		bool incItem = false;
		int incBo = 3;
		bool hasIncoming = lanLobbyIncomingInvite(&incFrom, &incTable, &incItem, &incBo);
		uint32_t sigFrom = 0, sigTarget = 0;
		int sigTable = -1;
		uint32_t ma = 0, mb = 0;
		int mTable = -1;
		if (lanLobbyConnecting()) {
			drawHudCenter("m_lan_conn", VW * 0.5f, statusY, 28.0f);
		}
		else if (lanLobbyPublicWait()) {
			// 公开邀请：我已经点了接受，等发起人确认选中我（多人同时点只会成一人）
			drawHudCenter("m_hall_wait_confirm", VW * 0.5f, statusY, 24.0f);
		}
		else if (hasIncoming) {
			float h = 25.0f;
			int fromNo = lanLobbyPlayerNo(incFrom);
			HudSeg segs[5] = {
				{ "m_sig_who", 0, 0, 0, 0 },
				{ NULL, fromNo, 1.0f, 0.84f, 0.40f },
				{ "m_sig_me_mid", 0, 0, 0, 0 },
				{ NULL, incTable + 1, 1.0f, 0.84f, 0.40f },
				{ "m_sig_me_end", 0, 0, 0, 0 }
			};
			drawSegLine(VW * 0.5f, statusY, h, segs, 5);
		}
		else if (lanLobbyActiveInvite(sigFrom, sigTable, sigTarget)) {
			if (sigFrom == lanLobbyMyId()) {
				float h = 24.0f;
				if (sigTarget == 0) {
					// 我发出的公开邀请：不点名，等任意空闲玩家接受
					HudSeg segs[3] = {
						{ "m_myinv_any_pre", 0, 0, 0, 0 },
						{ NULL, sigTable + 1, 1.0f, 0.84f, 0.40f },
						{ "m_myinv_end", 0, 0, 0, 0 }
					};
					drawSegLine(VW * 0.5f, statusY + 2.0f, 23.0f, segs, 3);
				}
				else {
					HudSeg segs[5] = {
						{ "m_myinv_pre", 0, 0, 0, 0 },
						{ NULL, lanLobbyPlayerNo(sigTarget), 0.55f, 0.95f, 1.0f },
						{ "m_myinv_mid", 0, 0, 0, 0 },
						{ NULL, sigTable + 1, 1.0f, 0.84f, 0.40f },
						{ "m_myinv_end", 0, 0, 0, 0 }
					};
					drawSegLine(VW * 0.5f, statusY + 2.0f, h, segs, 5);
				}
			}
			else {
				float h = 24.0f;
				if (sigTarget == 0) {
					HudSeg segs[5] = {
						{ "m_sig_who", 0, 0, 0, 0 },
						{ NULL, lanLobbyPlayerNo(sigFrom), 0.55f, 0.95f, 1.0f },
						{ "m_sig_at", 0, 0, 0, 0 },
						{ NULL, sigTable + 1, 1.0f, 0.84f, 0.40f },
						{ "m_sig_all_inv_end", 0, 0, 0, 0 }
					};
					drawSegLine(VW * 0.5f, statusY + 2.0f, h, segs, 5);
				}
				else {
					HudSeg segs[8] = {
						{ "m_sig_who", 0, 0, 0, 0 },
						{ NULL, lanLobbyPlayerNo(sigFrom), 0.55f, 0.95f, 1.0f },
						{ "m_sig_at", 0, 0, 0, 0 },
						{ NULL, sigTable + 1, 1.0f, 0.84f, 0.40f },
						{ "m_sig_inv_mid", 0, 0, 0, 0 },
						{ "m_sig_who", 0, 0, 0, 0 },
						{ NULL, lanLobbyPlayerNo(sigTarget), 0.55f, 0.95f, 1.0f },
						{ "m_sig_inv_end", 0, 0, 0, 0 }
					};
					drawSegLine(VW * 0.5f, statusY + 2.0f, h, segs, 8);
				}
			}
		}
		else if (lanLobbyActiveMatch(ma, mb, mTable)) {
			float h = 24.0f;
			HudSeg segs[8] = {
				{ "m_sig_who", 0, 0, 0, 0 },
				{ NULL, lanLobbyPlayerNo(ma), 0.55f, 0.95f, 1.0f },
				{ "m_match_and", 0, 0, 0, 0 },
				{ NULL, lanLobbyPlayerNo(mb), 0.80f, 0.70f, 1.0f },
				{ "m_sig_at", 0, 0, 0, 0 },
				{ NULL, mTable + 1, 1.0f, 0.84f, 0.40f },
				{ "m_match_sig_end", 0, 0, 0, 0 },
				{ NULL, -1, 0, 0, 0 }
			};
			drawSegLine(VW * 0.5f, statusY + 2.0f, h, segs, 7);
		}
		else if (lanLobbyPeerOnline()) {
			drawHudCenter("m_lan_peer_ok", VW * 0.5f, statusY, 24.0f);
		}
		else if (lanLobbyDirectWaiting()) {
			drawHudCenter("m_lan_direct_wait", VW * 0.5f, statusY, 19.0f);
		}
		else {
			drawHudCenter("m_lan_wait_peer", VW * 0.5f, statusY, 24.0f);
		}
		drawHudCenter("m_lan_hint", VW * 0.5f, VH - 46.0f, 20.0f);
	}
	else {
		drawHudCenter("m_hall_hint", VW * 0.5f, VH - 46.0f, 22.0f);
	}
	if (hallWalkHover() >= 0) {
		drawHudCenter("m_hall_pick", VW * 0.5f, lanLobbyActive() ? 102.0f : 82.0f, 32.0f);
	}
	hudEnd2D();
}
