// ===========================================================================
// ui/MenuPages.cpp —— 菜单·整套页面绘制（menuDraw）
//
// 一个函数按 menuPage 分支画出全部菜单页面：
//   主菜单 / 对战设置 / 设置 / 联机中心 / 服务器联机页 / 外观 / 联机大厅入口 / 联机方式选择
// 以及球馆内的联机邀请浮层、底部提示条、「?」操作说明面板、左上角头像徽标。
// 按钮矩形来自 layout()（Menu.cpp），点击判定用同一份矩形（menuClick 在 MenuInput.cpp）
// ===========================================================================
#include "MenuInternal.h"
#include "Hud.h"
#include "../core/Globals.h"
#include "../game/Appearance.h"
#include "../game/Match.h"
#include "../net/NetGame.h"
#include "../net/LanLobby.h"
#include "../net/ServerHost.h"
#include "../audio/Audio.h"
#include "../ui/Tutorial.h"

#include <string>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <cstdlib>

// ---------------------------------------------------------------------------
// 画整套菜单
// ---------------------------------------------------------------------------
void menuDraw()
{
	if (menuPage == MP_NONE) return;

	layout();

	float W = menuVW();
	float H = MENU_VH;

	// 用虚拟画布投影：菜单按 640 高画，真实窗口多大就整体放大到多大
	hudBegin2DVirtual(W, H);
	hudSetAdditive(false);

	// 全屏暗罩（让 3D 场景退到后面）
	// 主菜单现在是馆外全景夜景：暗罩轻一点（0.26），别把整栋建筑压黑
	float veilA = 0.42f;
	hudDrawRect(0.0f, 0.0f, W, H, 0.02f, 0.03f, 0.05f, veilA);

	// 面板：联机已经连上时整块收起来，屏幕上只留一句提示（见下面 MP_NET 分支）
	bool netReadyPage = (menuPage == MP_NET && netReady());
	if (!netReadyPage) {
		hudDrawRect(panelRect.x, panelRect.y, panelRect.w, panelRect.h, 0.05f, 0.07f, 0.10f, 0.44f);
		float b = 2.0f;
		hudDrawRect(panelRect.x, panelRect.y, panelRect.w, b, 0.20f, 0.55f, 0.60f, 0.80f);
		hudDrawRect(panelRect.x, panelRect.y + panelRect.h - b, panelRect.w, b, 0.20f, 0.55f, 0.60f, 0.80f);
	}

	if (menuPage == MP_MAIN) {
		drawTitle("m_title", "m_sub");

		drawButton(mainBtn[0], "m_hall", 30.0f, false);		// 进入球馆（单机）
		drawButton(mainBtn[1], "m_online", 28.0f, false);	// 联机对战（里面再选 局域网 / 远程）
		drawButton(mainBtn[2], "m_settings", 27.0f, false);
		drawButton(mainBtn[3], "m_looks", 27.0f, false);

		// 底部提示挪到面板外面：面板矮了，塞在里面会压住「外观」按钮
		hudSetAdditive(true);
		float hintH = 18.0f;
		float hw = hudWidth("m_hint", hintH);
		drawHudImage("m_hint", (W - hw) * 0.5f, panelRect.y + panelRect.h + 16.0f, hintH);
	}
	else if (menuPage == MP_NET_CHOOSE) {
		drawTitle("m_online", NULL);
		drawButton(netChooseBtn[0], "m_tab_lan", 28.0f, false);
		drawButton(netChooseBtn[1], "m_tab_wan", 28.0f, false);
		drawButton(netChooseBackBtn, "m_back", 21.0f, false);
	}
	else if (menuPage == MP_DIFFICULTY) {
		drawTitle("m_setup", NULL);

		// 从球馆选台弹出来的：面板顶上写清楚当前是第几号球台，别再让玩家自己猜
		if (fromHall && pendingTable >= 0) {
			hudSetAdditive(true);
			float pkh = 26.0f;
			float w0 = hudWidth("m_table_cur_pre", pkh);
			float wn = hudNumberWidth(pendingTable + 1, pkh);
			float w1 = hudWidth("m_myinv_end", pkh);
			float total = w0 + 8.0f + wn + 8.0f + w1;
			float px = (W - total) * 0.5f;
			float py = panelRect.y - 44.0f;
			drawHudImage("m_table_cur_pre", px, py, pkh);
			px += w0 + 8.0f;
			drawHudNumber(pendingTable + 1, px, py, pkh);
			px += wn + 8.0f;
			drawHudImage("m_myinv_end", px, py, pkh);
		}

		// 第一行：模式（经典 / 道具），当前选中的那个变绿
		drawButton(modeBtn[0], "m_mode_classic", 24.0f, !itemMode);
		drawButton(modeBtn[1], "m_mode_item", 24.0f, itemMode);

		// 第二行：联机大厅里是「邀请对象」，单机 / AI 练球时是「AI 强度」
		bool lobbyPanel = (lanLobbyAvailable() && lanLobbyActive() && fromHall);
		float lh = 24.0f;
		hudSetAdditive(true);
		if (lobbyPanel) {
			float lw = hudWidth("m_target_label", lh);
			drawHudImage("m_target_label", (W - lw) * 0.5f, panelRect.y + 158.0f, lh);
			uint32_t cands[5];
			int cn = inviteCandidates(cands);
			uint32_t sel = selectedInviteTarget();
			// 第一枚「任意玩家」= 公开邀请，任何空闲玩家都能接受
			drawButton(targetBtn[0], "m_target_any", 16.0f, sel == 0);
			for (int i = 0; i < cn; i++) {
				drawPlayerButton(targetBtn[1 + i], cands[i], cands[i] == sel);
			}
		}
		else {
			float lw = hudWidth("m_lv_label", lh);
			drawHudImage("m_lv_label", (W - lw) * 0.5f, panelRect.y + 158.0f, lh);
			const char* names[5] = { "m_lv0", "m_lv1", "m_lv2", "m_lv3", "m_lv4" };
			for (int i = 0; i < 5; i++) {
				drawButton(diffBtn[i], names[i], 22.0f, aiLevel == i);
			}
		}

		// 第三行：赛制（单局 / 3 局 2 胜 / 5 局 3 胜 / 7 局 4 胜）
		float bh = 24.0f;
		float bwid = hudWidth("m_bo_label", bh);
		drawHudImage("m_bo_label", (W - bwid) * 0.5f, panelRect.y + 246.0f, bh);

		static const int boVals[4] = { 1, 3, 5, 7 };
		const char* boNames[4] = { "m_bo1", "m_bo3", "m_bo5", "m_bo7" };
		for (int i = 0; i < 4; i++) {
			drawButton(boBtn[i], boNames[i], 19.0f, matchBestOf == boVals[i]);
		}
		// 选项都选完之后，必须专门点这个主按钮才开局（单机 = 开始比赛；球馆联机 = 和 AI 对练）
		drawButton(startBtn, lobbyPanel ? "m_hall_ai_play" : "m_start_game", lobbyPanel ? 32.0f : 34.0f, true);
		drawButton(diffBtn[5], "m_back", 20.0f, false);

		// 球馆联机：和「和 AI 对练」同一行，显示接受邀请 / 取消邀请 / 邀请任意玩家 / 邀请指定玩家
		if (lobbyPanel) {
			uint32_t incFrom = 0;
			int incTable = -1;
			bool incItem = false;
			int incBo = 3;
			bool incoming = lanLobbyIncomingInvite(&incFrom, &incTable, &incItem, &incBo);
			uint32_t cands[5];
			int cn = inviteCandidates(cands);
			uint32_t sel = selectedInviteTarget();
			if (incoming) {
				drawButton(lanVsBtn, "m_hall_accept", 30.0f, true);
			}
			else if (lanLobbyMyInviteTable() >= 0) {
				drawButton(lanVsBtn, "m_hall_cancel_inv", 24.0f, false);
			}
			else if (lanLobbyPublicWait()) {
				drawButtonDim(lanVsBtn, "m_hall_wait_confirm", 24.0f);
			}
			else if (sel == 0 && cn > 0) {
				drawButton(lanVsBtn, "m_hall_invite_any_btn", 26.0f, true);
			}
			else if (sel != 0) {
				drawButton(lanVsBtn, "m_hall_invite_btn", 24.0f, true);
			}
			else {
				drawButtonDim(lanVsBtn, "m_hall_invite_wait", 22.0f);
			}
		}
	}
	else if (menuPage == MP_SETTINGS) {
		drawTitle("m_settings", NULL);

		layout();

		// ---- 第 1 行：音量 ----
		float labelH = 26.0f;
		float leftX = panelRect.x + 40.0f;
		float rowY0 = setBtn[0].y + (setBtn[0].h - labelH) * 0.5f;
		hudSetAdditive(true);
		drawHudImage("m_volume", leftX, rowY0, labelH);

		drawButton(setBtn[0], "m_minus", 26.0f, false);
		drawButton(setBtn[1], "m_plus", 26.0f, false);

		// 数值（0~100）居中放在两个按钮之间
		int vol = (int)(volumeMaster * 100.0f + 0.5f);
		float digitH = 32.0f;
		float dw = hudNumberWidth(vol, digitH);
		float dx = (setBtn[0].x + setBtn[0].w + setBtn[1].x) * 0.5f - dw * 0.5f;
		drawHudNumber(vol, dx, setBtn[0].y + (setBtn[0].h - digitH) * 0.5f, digitH);

		// ---- 第 2 行：相机灵敏度（显示成百分比 50~200）----
		float rowY1 = setBtn[2].y + (setBtn[2].h - labelH) * 0.5f;
		drawHudImage("m_sens", leftX, rowY1, labelH);
		drawButton(setBtn[2], "m_minus", 26.0f, false);
		drawButton(setBtn[3], "m_plus", 26.0f, false);

		int sens = (int)(camSens * 100.0f + 0.5f);
		float sw2 = hudNumberWidth(sens, digitH);
		float sx = (setBtn[2].x + setBtn[2].w + setBtn[3].x) * 0.5f - sw2 * 0.5f;
		drawHudNumber(sens, sx, setBtn[2].y + (setBtn[2].h - digitH) * 0.5f, digitH);

		// ---- 第 3 行：显示（窗口 / 全屏）----
		float rowY2 = setBtn[4].y + (setBtn[4].h - labelH) * 0.5f;
		drawHudImage("m_display", leftX, rowY2, labelH);
		drawButton(setBtn[4], fullscreenOn ? "m_full" : "m_window", 26.0f, fullscreenOn);

		// ---- 第 4 行：分辨率 ----
		float rowY3 = setBtn[5].y + (setBtn[5].h - labelH) * 0.5f;
		drawHudImage("m_res", leftX, rowY3, labelH);
		const char* resNames[3] = { "m_res0", "m_res1", "m_res2" };
		drawButton(setBtn[5], resNames[resolutionIndex], 24.0f, false);

		// ---- 第 5 行：帧率上限（跟随显示器 / 60 / 120 / 144 / 不限）----
		float rowY4 = setBtn[6].y + (setBtn[6].h - labelH) * 0.5f;
		drawHudImage("m_fps", leftX, rowY4, labelH);
		drawButton(setBtn[6], "m_minus", 26.0f, false);
		drawButton(setBtn[7], "m_plus", 26.0f, false);

		// 数值：数字档位用数字贴图，另外两档用文字贴图，都居中塞在 － 和 ＋ 之间
		float gapL = setBtn[6].x + setBtn[6].w;
		float gapR = setBtn[7].x;
		float gapC = (gapL + gapR) * 0.5f;
		if (fpsMode == 0) {
			float h = 24.0f;
			float w = hudWidth("m_fps_vsync", h);
			drawHudImage("m_fps_vsync", gapC - w * 0.5f, setBtn[6].y + (setBtn[6].h - h) * 0.5f, h);
		}
		else if (fpsMode == 4) {
			float h = 24.0f;
			float w = hudWidth("m_fps_inf", h);
			drawHudImage("m_fps_inf", gapC - w * 0.5f, setBtn[6].y + (setBtn[6].h - h) * 0.5f, h);
		}
		else {
			int val = (fpsMode == 1) ? 60 : ((fpsMode == 2) ? 120 : 144);
			float h = 30.0f;
			float w = hudNumberWidth(val, h);
			drawHudNumber(val, gapC - w * 0.5f, setBtn[6].y + (setBtn[6].h - h) * 0.5f, h);
		}

		// ---- 第 6 行：赛制（3 局 2 胜 / 5 局 3 胜 / 7 局 4 胜）----
		float rowY5 = setBtn[10].y + (setBtn[10].h - labelH) * 0.5f;
		drawHudImage("m_rounds", leftX, rowY5, labelH);
		{
			const char* boNames[3] = { "m_bo3", "m_bo5", "m_bo7" };
			int idx = (matchBestOf == 3) ? 0 : ((matchBestOf == 7) ? 2 : 1);
			drawButton(setBtn[10], boNames[idx], 24.0f, false);
		}

		// ---- 第 7 行：重看新手教程 ----
		float rowY6 = setBtn[11].y + (setBtn[11].h - labelH) * 0.5f;
		drawHudImage("m_tut_title", leftX, rowY6, labelH);
		drawButton(setBtn[11], "m_tut_replay", 24.0f, false);

		drawButton(setBtn[8], "m_back", 24.0f, false);
	}
	else if (menuPage == MP_LAN_JOIN) {
		// ================= 联机大厅入口：自动发现 / 输入对方 IP 直连 =================
		drawTitle("m_lan_title", NULL);

		float px = panelRect.x;
		float py = panelRect.y;

		// 本机可用地址：只显示真实 WLAN / 以太网（虚拟网卡的 .1 地址别人连不到，不列出来误导人）
		hudSetAdditive(true);
		drawHudImage("m_lan_myip", px + 50.0f, py + 98.0f, 19.0f);
		{
			int shown = 0;
			for (int i = 0; i < netMyIPCount && shown < 4; i++) {
				if (netMyIP[i].virtualAdapter) continue;
				drawGlyphText(netMyIP[i].ip, px + 50.0f, py + 130.0f + shown * 25.0f, 22.0f);
				++shown;
			}
			// 极端情况（只开了一张虚拟网卡）：才退回显示虚拟地址，并注明“虚拟”
			if (shown == 0) {
				for (int i = 0; i < netMyIPCount && i < 4; i++) {
					char line[48];
					snprintf(line, sizeof(line), "%s  (虚拟)", netMyIP[i].ip);
					drawGlyphText(line, px + 50.0f, py + 130.0f + i * 25.0f, 22.0f);
				}
			}
		}

		// 对方 IP 输入框
		hudSetAdditive(true);
		drawHudImage("m_ip", lanJoinIpBox.x, lanJoinIpBox.y - 26.0f, 22.0f);
		drawInputBox(lanJoinIpBox, netIPFocus, netIP, netIPFresh, true);

		// 说明与错误提示
		{
			float th = 17.0f;
			float tw = hudWidth("m_lan_direct_tip", th);
			float maxW = panelRect.w - 100.0f;
			if (tw > maxW && tw > 0.0f) {
				th *= maxW / tw;
				tw = maxW;
			}
			hudSetAdditive(true);
			drawHudImage("m_lan_direct_tip", px + 50.0f, py + 322.0f, th);
		}
		if (netIPBad) {
			hudSetAdditive(true);
			drawHudImage("m_ip_bad", px + 50.0f, py + 348.0f, 19.0f);
		}

		// 两个入口按钮：直接连接（主按钮）/ 自动发现（同网段广播）/ 返回
		drawButton(lanJoinDirectBtn, "m_lan_direct", 24.0f, true);
		drawButton(lanJoinAutoBtn, "m_lan_auto", 24.0f, false);
		drawButton(lanJoinBackBtn, "m_back", 20.0f, false);
	}
	else if (menuPage == MP_NET) {
		// ================= 联机中心 =================
		// 结构：标题 → 模式/赛制 → 两个 tab → 展开的面板（局域网 / 远程）
		drawTitle(netTab == 1 ? "m_remote_title" : "m_net_title", NULL);

		float px = panelRect.x, py = panelRect.y;
		float pwd = panelRect.w;

		// 这里不再预先选模式 / 赛制：进房间后直接进入球馆，在球台面板里设置
		{
			float th = 19.0f;
			float tw = hudWidth("m_net_hall_tip", th);
			float maxW = pwd - 60.0f;
			if (tw > maxW && tw > 0.0f) { th *= maxW / tw; tw = maxW; }
			hudSetAdditive(true);
			drawHudImage("m_net_hall_tip", (W - tw) * 0.5f, py + 102.0f, th);
		}

		// ---- 旧版局域网 tab：入口已挪到联机对战选择页（MP_LAN_JOIN），这里不再显示 ----
		if (netTab == 0) {
			const char* tex[2] = { "m_tab_lan", "m_tab_wan" };
			for (int i = 0; i < 2; i++) {
				bool sel = (netTab == i);
				Rect& r = netTabBtn[i];
				bool hov = r.has(hoverX, hoverY);
				hudSetAdditive(false);
				if (sel)      hudDrawRect(r.x, r.y, r.w, r.h, 0.15f, 0.36f, 0.48f, 0.92f);
				else if (hov) hudDrawRect(r.x, r.y, r.w, r.h, 0.18f, 0.26f, 0.32f, 0.90f);
				else          hudDrawRect(r.x, r.y, r.w, r.h, 0.08f, 0.10f, 0.14f, 0.72f);
				float b = 2.0f;
				float br = sel ? 0.45f : 0.26f, bg = sel ? 0.92f : 0.34f, bb = sel ? 1.00f : 0.42f;
				hudDrawRect(r.x, r.y, r.w, b, br, bg, bb, 0.95f);
				hudDrawRect(r.x, r.y + r.h - b, r.w, b, br, bg, bb, 0.95f);
				hudDrawRect(r.x, r.y, b, r.h, br, bg, bb, 0.95f);
				hudDrawRect(r.x + r.w - b, r.y, b, r.h, br, bg, bb, 0.95f);
				hudSetAdditive(true);
				float th = sel ? 21.0f : 19.0f;
				float tw = hudWidth(tex[i], th);
				drawHudImage(tex[i], r.x + (r.w - tw) * 0.5f, r.y + (r.h - th) * 0.5f, th);
			}
		}

		// ---- 局域网面板 ----
		if (netTab == 0) {
			// 扫描按钮 + 右上角本机地址（房主照着念就行）
			drawButton(netScanBtn, netScanRunning() ? "m_scanning" : "m_scan", 21.0f, false);

			if (netMyIPCount > 0) {
				float ih = 20.0f;
				hudSetAdditive(true);
				float lw = hudWidth("m_myip", ih);
				float ix0 = px + pwd - 40.0f - lw - 160.0f;
				drawHudImage("m_myip", ix0, netScanBtn.y + 9.0f, ih);
				float ix = ix0 + lw + 12.0f;
				drawGlyphText(netMyIP[0].ip, ix, netScanBtn.y + 9.0f, ih, true);
			}

			// 房间列表（最多 4 个）
			int cnt = netScanCount();
			if (cnt > 4) cnt = 4;
			for (int i = 0; i < cnt; i++) {
				Rect& r = netRoomBtn[i];
				bool hov = r.has(hoverX, hoverY);
				hudSetAdditive(false);
				if (hov) hudDrawRect(r.x, r.y, r.w, r.h, 0.18f, 0.30f, 0.40f, 0.90f);
				else     hudDrawRect(r.x, r.y, r.w, r.h, 0.10f, 0.13f, 0.17f, 0.82f);
				hudSetAdditive(true);

				drawGlyphText(netScanIP(i), r.x + 14.0f, r.y + 4.0f, 19.0f);

				// 右边：模式小标 + 几个人
				const char* mt = netScanMode(i) ? "m_mode_item" : "m_mode_classic";
				float mh = 14.0f;
				float mw = hudWidth(mt, mh);
				float mxr = r.x + r.w - mw - 12.0f;
				drawHudImage(mt, mxr, r.y + 7.0f, mh);

				char nb[8];
				snprintf(nb, sizeof(nb), "%d", netScanPlayers(i));
				drawHudImage("m_pl_icon", mxr - 56.0f, r.y + 7.0f, 15.0f);
				drawGlyphText(nb, mxr - 38.0f, r.y + 4.0f, 16.0f);
			}

			// 扫描中 / 没找到（铺在列表区中间，别让这块显得空）
			if (netScanRunning()) {
				float nh = 22.0f;
				float nw = hudWidth("m_scan_ing", nh);
				hudSetAdditive(true);
				drawHudImage("m_scan_ing", (W - nw) * 0.5f, py + 296.0f, nh);
			}
			else if (cnt == 0) {
				float nh = 22.0f;
				float nw = hudWidth("m_scan_none", nh);
				hudSetAdditive(true);
				drawHudImage("m_scan_none", (W - nw) * 0.5f, py + 296.0f, nh);
			}

			// 手填 IP 加入（扫不到时兜底）
			float labH = 18.0f;
			hudSetAdditive(true);
			drawHudImage("m_ip", netLanIpBox.x, netLanIpBox.y - labH - 4.0f, labH);
			drawInputBox(netLanIpBox, netIPFocus, netIP, netIPFresh, true);
			drawButton(netLanJoinBtn, netReady() ? "m_net_start" : "m_join", 20.0f, netReady());

			// 建立房间：正在等对手时变成「取消房间」
			bool netWaiting = (netStatusCode() == 1);
			drawButton(netLanHostBtn, netWaiting ? "m_cancel" : "m_host", 22.0f, false);

			// 状态行：和「返回」并排，靠左，不额外占高度
			const char* st = NULL;
			int code = netStatusCode();
			if (netIPBad) st = "m_ip_bad";
			else if (code == 1) st = netIsHost() ? "m_net_host_wait" : "m_net_wait";
			else if (code == 2) st = "m_net_ok";
			else if (code == 3) st = "m_net_fail";
			if (st != NULL) {
				float sh = 18.0f;
				hudSetAdditive(true);
				drawHudImage(st, px + 40.0f, netBtn[3].y + (netBtn[3].h - sh) * 0.5f, sh);
			}
		}
		// ---- 远程面板 ----
		else {
			float labH = 18.0f;
			hudSetAdditive(true);

			drawHudImage("m_srv_addr", netWanAddrBox.x, netWanAddrBox.y - labH - 4.0f, labH);
			{
				float autoH = 14.0f;
				float autoW = hudWidth("m_srv_tip", autoH);
				drawHudImage("m_srv_tip", netWanAddrBox.x + netWanAddrBox.w - autoW,
					netWanAddrBox.y - labH - 2.0f, autoH);
			}

			// 服务器地址：可点击手动输入 / Ctrl+V 粘贴；空着时也会自动读 server_addr.txt / 剪贴板
			drawInputBox(netWanAddrBox, srvFocus == 0, srvAddr, srvFresh[0], true, "m_srv_need_addr");
			hudSetAdditive(true);

			drawHudImage("m_srv_code", netWanCodeBox.x, netWanCodeBox.y - labH - 4.0f, labH);
			drawInputBox(netWanCodeBox, srvFocus == 1, srvCode, srvFresh[1]);
			drawButton(netWanRefreshBtn, "m_refresh", 17.0f, false);

			// 房间列表（最多 3 个）：左边房间号，右边赛制 / 人数 / 模式
			int cnt = netRelayListCount();
			if (cnt > 3) cnt = 3;
			for (int i = 0; i < cnt; i++) {
				Rect& r = netRoomBtn[i];
				bool hov = r.has(hoverX, hoverY);
				hudSetAdditive(false);
				if (hov) hudDrawRect(r.x, r.y, r.w, r.h, 0.18f, 0.30f, 0.40f, 0.90f);
				else     hudDrawRect(r.x, r.y, r.w, r.h, 0.10f, 0.13f, 0.17f, 0.82f);
				hudSetAdditive(true);

				drawGlyphText(netRelayListCode(i), r.x + 14.0f, r.y + 4.0f, 19.0f);

				// 右边从右往左排：人数 → 模式小标 → 赛制，互相留 20px
				float rx = r.x + r.w - 14.0f;

				char nb[8];
				snprintf(nb, sizeof(nb), "%d", netRelayListPlayers(i));
				rx -= 11.0f;
				drawGlyphText(nb, rx, r.y + 4.0f, 16.0f);
				rx -= 22.0f;
				drawHudImage("m_pl_icon", rx, r.y + 7.0f, 15.0f);
				rx -= 20.0f;

				{
					const char* mt = netRelayListMode(i) ? "m_mode_item" : "m_mode_classic";
					float mh2 = 14.0f;
					float mw2 = hudWidth(mt, mh2);
					rx -= mw2;
					drawHudImage(mt, rx, r.y + 7.0f, mh2);
					rx -= 20.0f;
				}

				{
					int bo = netRelayListBo(i);
					const char* btx = (bo == 1) ? "m_bo1" : (bo == 7) ? "m_bo7" : (bo == 5) ? "m_bo5" : "m_bo3";
					float bh = 13.0f;
					float bw = hudWidth(btx, bh);
					rx -= bw;
					drawHudImage(btx, rx, r.y + 8.0f, bh);
				}
			}

			if (cnt == 0) {
				float nh = 22.0f;
				float nw = hudWidth("m_scan_none2", nh);
				hudSetAdditive(true);
				drawHudImage("m_scan_none2", (W - nw) * 0.5f, py + 308.0f, nh);
			}

			// 创建 / 进入
			bool srvStarting = (serverHostState() == 1 || serverHostState() == 2 || srvHostPending);
			bool srvWaiting = (netStatusCode() == 1 && netIsHost());
			if (srvWaiting) {
				drawButton(netWanHostBtn, "m_cancel", 21.0f, false);
			}
			else if (srvStarting) {
				drawButtonDim(netWanHostBtn, "m_srv_host", 21.0f);	// 正在启动服务器，不能重复点
			}
			else if (!srvCfgOk) {
				drawButtonDim(netWanHostBtn, "m_srv_host", 21.0f);	// 本机没配好开房环境：禁用「创建房间」
			}
			else {
				drawButton(netWanHostBtn, "m_srv_host", 21.0f, false);
			}
			drawButton(netWanJoinBtn, "m_srv_join", 21.0f, false);
			// 一句话说明：房主把地址 + 6 位房间号一起发给客机，客机填好后点「进入房间」
			{
				float tipH = 15.0f;
				float tipW = hudWidth("m_srv_tip2", tipH);
				float maxW = pwd - 80.0f;
				if (tipW > maxW && tipW > 0.0f) { tipH *= maxW / tipW; tipW = maxW; }
				hudSetAdditive(true);
				drawHudImage("m_srv_tip2", (W - tipW) * 0.5f, py + 513.0f, tipH);
			}

			// 状态行：和「返回」并排，靠左
			const char* st = NULL;
			int code = netStatusCode();
			if (srvCodeBad) st = "m_srv_code_bad";
			else if (srvStarting) st = "m_srv_starting";
			else if (serverHostState() == 4) st = "m_srv_start_fail";
			else if (code == 2) st = "m_srv_peer";
			else if (code == 3) st = (netServerErrorKind() == 1) ? "m_srv_noroom" : "m_srv_fail";
			else if (code == 1) st = "m_srv_wait";
			else if (!srvCfgOk) st = "m_srv_noconfig";
			if (st != NULL) {
				bool longSt = (strcmp(st, "m_srv_noconfig") == 0 ||
					strcmp(st, "m_srv_starting") == 0 ||
					strcmp(st, "m_srv_start_fail") == 0);
				if (longSt) {
					// 长状态放在列表与创建按钮之间的空档，居中显示，避免压到「返回」
					float sh = 19.0f;
					float sw = hudWidth(st, sh);
					float maxW = pwd - 80.0f;
					if (sw > maxW && sw > 0.0f) { sh *= maxW / sw; sw = maxW; }
					hudSetAdditive(true);
					drawHudImage(st, (W - sw) * 0.5f, py + 414.0f, sh);
				}
				else {
					float sh = 18.0f;
					hudSetAdditive(true);
					drawHudImage(st, px + 40.0f, netBtn[3].y + (netBtn[3].h - sh) * 0.5f, sh);
				}
			}
		}

		drawButton(netBtn[3], "m_back", 22.0f, false);
	}
	else if (menuPage == MP_SERVER) {
		const char* rc = netRoomCode();
		bool inLobby = (rc != NULL && rc[0] != '\0') || netReady();

		if (inLobby) {
			// ================= 房间大厅 =================
			float px = panelRect.x, py = panelRect.y;
			float pwd = panelRect.w, phh = panelRect.h;

			// 标题缩到左上角：右上角要留给「解散 / 离开」
			hudSetAdditive(true);
			drawHudImage("m_lobby_title", px + 24.0f, py + 24.0f, 26.0f);

			// 标题右边跟一个模式标签：进房后模式跟着房主定，这里只是「看得见」
			float tw3 = hudWidth("m_lobby_title", 26.0f);
			drawHudImage(itemMode ? "m_mode_item" : "m_mode_classic",
				px + 24.0f + tw3 + 12.0f, py + 27.0f, 18.0f);

			// 房间号：房主这边有号，客机没号就空着
			if (rc != NULL && rc[0] != '\0') {
				float rh = 30.0f;
				float codeW = 0.0f;
				for (const char* p = rc; *p != '\0'; ++p) codeW += rh * 0.62f + rh * 0.06f;
				hudSetAdditive(true);
				drawGlyphText(rc, px + (pwd - codeW) * 0.5f, py + 64.0f, rh);
			}
			// 远程联机：把当前公网地址显示在房间号下方，方便房主直接念/复制给客机
			if (srvAddr[0] != '\0') {
				float ah = 16.0f;
				float aw = measureGlyphText(srvAddr, ah);
				float maxAw = pwd - 80.0f;
				if (aw > maxAw && aw > 1.0f) ah *= maxAw / aw;
				hudSetAdditive(true);
				drawGlyphText(srvAddr, px + (pwd - measureGlyphText(srvAddr, ah)) * 0.5f, py + 96.0f, ah, true);
			}

			// 信号格：三根竖条，rtt 越小亮得越多（<90ms 满 / <180ms 两格 / 更差一格）
			int rtt = netRttMs();
			int bars = (rtt < 0) ? 0 : (rtt < 90 ? 3 : (rtt < 180 ? 2 : 1));
			float bx = srvLeaveBtn.x - 60.0f;
			float byy = srvLeaveBtn.y + 8.0f;
			hudSetAdditive(false);
			for (int i = 0; i < 3; i++) {
				float bh2 = 8.0f + i * 5.0f;
				if (i < bars) hudDrawRect(bx + i * 10.0f, byy + (20.0f - bh2), 6.0f, bh2, 0.35f, 0.95f, 0.55f, 0.95f);
				else         hudDrawRect(bx + i * 10.0f, byy + (20.0f - bh2), 6.0f, bh2, 0.28f, 0.30f, 0.34f, 0.85f);
			}
			hudSetAdditive(true);
			drawHudImage("m_lobby_sig", bx - hudWidth("m_lobby_sig", 16.0f) - 6.0f, byy + 3.0f, 16.0f);

			// 右上角：房主 = 解散房间，其他人 = 离开房间
			drawButton(srvLeaveBtn, netIsHost() ? "m_lobby_dismiss" : "m_lobby_leave", 18.0f, false);

			// 座位表：固定 4 行，空位也画出来（一眼看出还能进几个人）
			NetMemberInfo slotInfo[NET_MAX_MEMBERS];
			bool slotHas[NET_MAX_MEMBERS] = { false, false, false, false };
			int cnt = netRoomMemberCount();
			for (int i = 0; i < cnt && i < NET_MAX_MEMBERS; i++) {
				NetMemberInfo mi;
				if (netRoomMemberAt(i, mi) && mi.slot < NET_MAX_MEMBERS) {
					slotInfo[mi.slot] = mi;
					slotHas[mi.slot] = true;
				}
			}

			// 远程联机改成 1v1 球馆大厅流程：等待页只显示 2 个座位，两人到齐自动进馆
			const int SLOTS_SHOWN = 2;
			for (int s = 0; s < SLOTS_SHOWN; s++) {
				float ry = py + 122.0f + s * 54.0f;
				float rx = px + 40.0f;
				float rw = pwd - 80.0f;
				bool me = (s == netMySlot());

				hudSetAdditive(false);
				if (slotHas[s]) {
					if (me) hudDrawRect(rx, ry, rw, 46.0f, 0.16f, 0.24f, 0.32f, 0.85f);
					else    hudDrawRect(rx, ry, rw, 46.0f, 0.10f, 0.12f, 0.16f, 0.80f);
				}
				else {
					hudDrawRect(rx, ry, rw, 46.0f, 0.10f, 0.10f, 0.12f, 0.45f);
				}

				// 座位号（1..4）
				char nb[2] = { (char)('1' + s), 0 };
				hudSetAdditive(true);
				drawGlyphText(nb, rx + 14.0f, ry + 11.0f, 22.0f);

				float tx = rx + 42.0f;
				if (!slotHas[s]) {
					drawHudImage("m_lobby_empty", tx, ry + 14.0f, 17.0f);
				}
				else {
					bool playing = (slotInfo[s].flags & NET_MB_PLAYING) != 0;
					const char* stt = playing ? "m_lobby_playing" : "m_lobby_bench";
					drawHudImage(stt, tx, ry + 14.0f, 17.0f);
					tx += hudWidth(stt, 17.0f) + 12.0f;
					if (slotInfo[s].flags & NET_MB_HOST) {
						drawHudImage("m_lobby_host", tx, ry + 14.0f, 17.0f);
						tx += hudWidth("m_lobby_host", 17.0f) + 10.0f;
					}
					if (me) {
						drawHudImage("m_lobby_you", tx, ry + 14.0f, 17.0f);
					}

					// 这个人的胜场
					int wins = slotInfo[s].roundWins;
					if (wins < 0) wins = 0;
					char wb[8];
					sprintf(wb, "%d", wins);
					float ww = hudWidth("m_lobby_win", 15.0f);
					drawHudImage("m_lobby_win", rx + rw - ww - 30.0f, ry + 15.0f, 15.0f);
					drawGlyphText(wb, rx + rw - 24.0f, ry + 12.0f, 19.0f);
				}
			}

			// 底部：两人到齐后自动进入球馆选球台，这里不再需要点「开始比赛」
			hudSetAdditive(true);
			{
				float nh = 19.0f;
				float nw = hudWidth("m_srv_hall_auto", nh);
				float maxNw = pwd - 60.0f;
				if (nw > maxNw && nw > 1.0f) { nh *= maxNw / nw; nw = maxNw; }
				drawHudImage("m_srv_hall_auto", (W - nw) * 0.5f, srvStartBtn.y + 10.0f, nh);
			}

			// 底部小字：把地址和房间号发给朋友
			float th2 = 16.0f;
			const char* tip = "m_lobby_remote_tip";
			float tw2 = hudWidth(tip, th2);
			drawHudImage(tip, (W - tw2) * 0.5f, py + phh - 26.0f, th2);
		}
		else {
			// 兜底：正常流程不会走到这里（输入都搬去联机中心的「远程」tab 了，
			// 有房间号才切到本页）。万一手滑进来了，给一个「返回」能回去。
			drawTitle("m_srv_title", NULL);
			drawButton(netBtn[3], "m_back", 24.0f, false);
		}
	}
	else if (menuPage == MP_LOOKS) {
		// ---- 外观：头像 / 球色 / 拖尾色 / 身体颜色 ----
		drawTitle("m_looks", NULL);

		float labelH = 20.0f;

		// 头像 4×2
		hudSetAdditive(true);
		drawHudImage("m_lab_av", lookBtn[0].x, lookBtn[0].y - labelH - 10.0f, labelH);
		for (int i = 0; i < 8; i++) {
			const Rect& r = lookBtn[i];
			bool sel = (lookLocal.avatar == i);
			bool hov = r.has(hoverX, hoverY);

			hudSetAdditive(false);
			hudDrawRect(r.x, r.y, r.w, r.h, 0.10f, 0.12f, 0.16f, sel ? 0.90f : 0.55f);

			float b = sel ? 3.0f : 2.0f;
			float cr = sel ? 0.35f : (hov ? 0.62f : 0.26f);
			float cg = sel ? 0.95f : (hov ? 0.80f : 0.34f);
			float cb = sel ? 1.00f : (hov ? 0.92f : 0.42f);
			hudDrawRect(r.x, r.y, r.w, b, cr, cg, cb, 0.95f);
			hudDrawRect(r.x, r.y + r.h - b, r.w, b, cr, cg, cb, 0.95f);
			hudDrawRect(r.x, r.y, b, r.h, cr, cg, cb, 0.95f);
			hudDrawRect(r.x + r.w - b, r.y, b, r.h, cr, cg, cb, 0.95f);

			drawHudImage(avatarTexName(i), r.x + 5.0f, r.y + 5.0f, r.w - 10.0f);
		}

		// 三排色块：球色 / 拖尾色 / 身体颜色
		const glm::vec3* pal[3] = { BALL_SWATCH, TRAIL_SWATCH, BODY_SWATCH };
		const Rect*      row[3] = { ballSw, trailSw, bodySw };
		const char*      lab[3] = { "m_lab_ball", "m_lab_trail", "m_lab_body" };
		int              cur[3] = { swatchIndexOf(BALL_SWATCH, LOOK_SWATCH_COUNT, lookLocal.ball),
		                            swatchIndexOf(TRAIL_SWATCH, LOOK_SWATCH_COUNT, lookLocal.trail),
		                            swatchIndexOf(BODY_SWATCH, LOOK_SWATCH_COUNT, lookLocal.body) };

		for (int k = 0; k < 3; k++) {
			hudSetAdditive(true);
			drawHudImage(lab[k], row[k][0].x, row[k][0].y - labelH - 8.0f, labelH);

			for (int i = 0; i < 6; i++) {
				const Rect& r = row[k][i];
				bool sel = (cur[k] == i);
				bool hov = r.has(hoverX, hoverY);

				hudSetAdditive(false);
				hudDrawRect(r.x, r.y, r.w, r.h, pal[k][i].r, pal[k][i].g, pal[k][i].b, 0.95f);
				hudDrawRect(r.x, r.y, r.w, 2.0f, 0.03f, 0.04f, 0.06f, 0.8f);
				hudDrawRect(r.x, r.y + r.h - 2.0f, r.w, 2.0f, 0.03f, 0.04f, 0.06f, 0.8f);
				hudDrawRect(r.x, r.y, 2.0f, r.h, 0.03f, 0.04f, 0.06f, 0.8f);
				hudDrawRect(r.x + r.w - 2.0f, r.y, 2.0f, r.h, 0.03f, 0.04f, 0.06f, 0.8f);

				if (sel || hov) {
					float b = sel ? 4.0f : 2.0f;
					float a = sel ? 1.0f : 0.55f;
					hudDrawRect(r.x - b, r.y - b, r.w + 2 * b, b, 1.0f, 1.0f, 1.0f, a);
					hudDrawRect(r.x - b, r.y + r.h, r.w + 2 * b, b, 1.0f, 1.0f, 1.0f, a);
					hudDrawRect(r.x - b, r.y - b, b, r.h + 2 * b, 1.0f, 1.0f, 1.0f, a);
					hudDrawRect(r.x + r.w, r.y - b, b, r.h + 2 * b, 1.0f, 1.0f, 1.0f, a);
				}
			}
		}

		// 联机昵称输入框：三排色块下面、返回上面，居中
		{
			hudSetAdditive(true);
			float nh = 18.0f;
			float nw = hudWidth("m_nick_label", nh);
			drawHudImage("m_nick_label", (W - nw) * 0.5f, nickBox.y - nh - 6.0f, nh);
			drawInputBox(nickBox, nickFocus, lanLobbyMyNickname(), false, true, "m_nick_ph");
		}

		drawButton(lookBack, "m_back", 24.0f, false);
	}

	// 左上角：我的头像 + 一颗球绕着头像转圈（球色 / 拖尾色就是玩家选的）
	drawPlayerBadge();

	// 提示条（联机点了会说「暂未开放」；联机里对方跑了会说「对方离开了」）
	if (toastTimer > 0.0f) {
		float th = 28.0f;
		float tw = hudWidth(toastTex, th);
		float tx = (W - tw) * 0.5f;
		float ty = panelRect.y + panelRect.h + 14.0f;
		hudSetAdditive(false);
		hudDrawRect(tx - 16.0f, ty - 8.0f, tw + 32.0f, th + 16.0f, 0.45f, 0.14f, 0.14f, 0.92f);
		hudSetAdditive(true);
		drawHudImage(toastTex, tx, ty, th);
	}

	// 右上角「?」：所有菜单页都挂一个，点开就是操作说明
	drawButton(helpBtn, "m_qmark", 30.0f, false);

	if (helpOpen) drawHelpPanel();

	hudEnd2D();
}
