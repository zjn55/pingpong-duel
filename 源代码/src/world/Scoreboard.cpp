// ===========================================================================
// world/Scoreboard.cpp —— 七段数码管比分牌
// ===========================================================================
#include "Angel.h"
#include "Scoreboard.h"
#include "../core/SceneGraph.h"
#include "TriMesh.h"
#include "../core/Meshes.h"
#include <cstdio>
// ---------------------------------------------------------------------------
// 七段数码管比分牌：桌旁立式，一根立柱 + 一块面板 + 4 个数字
// 数字用 7 根小方块拼出来，段编号按常规：
//   0=a(上) 1=b(右上) 2=c(右下) 3=d(下) 4=e(左下) 5=f(左上) 6=g(中)
// ---------------------------------------------------------------------------
SceneNode* segNode[6][7];			// 6 个数字：上排小分（玩家十/个、AI 十/个），下排局分（玩家、AI）× 7 段
SceneNode* roundColonSeg[2];		// 下排局分之间的冒号（上下两个小方块）

// 每个数字点亮哪几段（bit0=a … bit6=g）
const int SEG_PATTERN[10] = {
	0x3F,	// 0: a b c d e f
	0x06,	// 1: b c
	0x5B,	// 2: a b d e g
	0x4F,	// 3: a b c d g
	0x66,	// 4: b c f g
	0x6D,	// 5: a c d f g
	0x7D,	// 6: a c d e f g
	0x07,	// 7: a b c
	0x7F,	// 8: 全亮
	0x6F	// 9: a b c d f g
};

const glm::vec3 SEG_ON(1.0f, 0.82f, 0.22f);		// 亮：暖黄色（自发光）
const glm::vec3 SEG_OFF(0.055f, 0.055f, 0.06f);	// 暗：几乎全黑

// ---------------------------------------------------------------------------
// 把分数写到比分牌上
// 参数：
//   sp —— int，玩家得分
//   sa —— int，AI 得分
// 说明：十位数为 0 时那一位整个熄灭，看起来就是常见的「不补零」记分牌
// ---------------------------------------------------------------------------
void setScoreDisplay(int sp, int sa)
{
	int v[4];
	v[0] = (sp / 10) % 10;
	v[1] = sp % 10;
	v[2] = (sa / 10) % 10;
	v[3] = sa % 10;

	for (int d = 0; d < 4; d++) {
		int pattern = SEG_PATTERN[v[d] % 10];
		bool blank = ((d == 0 || d == 2) && v[d] == 0);		// 十位是 0 就暗着

		for (int s = 0; s < 7; s++) {
			if (segNode[d][s] == NULL) {
				continue;
			}
			bool on = ((pattern >> s) & 1) != 0;
			segNode[d][s]->baseColor = (on && !blank) ? SEG_ON : SEG_OFF;
		}
	}
}

// ---------------------------------------------------------------------------
// 把局分（大比分）写到比分牌下排
// 参数：
//   rp —— int，玩家赢了几局
//   ra —— int，AI 赢了几局
// 说明：只有两位，0~9；下排字号比上排小一号，和真实赛场的「小分大、局分小」一致
// ---------------------------------------------------------------------------
void setRoundDisplay(int rp, int ra)
{
	const int v[2] = { rp, ra };
	for (int d = 0; d < 2; d++) {
		int pattern = SEG_PATTERN[((v[d] % 10) + 10) % 10];
		for (int s = 0; s < 7; s++) {
			if (segNode[4 + d][s] == NULL) continue;
			bool on = ((pattern >> s) & 1) != 0;
			segNode[4 + d][s]->baseColor = on ? SEG_ON : SEG_OFF;
		}
	}
}

// ---------------------------------------------------------------------------
// 造一块比分牌
// 参数：
//   parent   —— SceneNode*，挂在哪个节点下（一般直接挂场景根节点）
//   position —— glm::vec3，立柱落地的位置
//   yaw      —— float，整块牌子绕 Y 轴转多少度（0 = 面板朝 +Z；90 = 面板朝 +X，
//               也就是把牌子挪到球桌左边之后，让面板正对着球桌）
// ---------------------------------------------------------------------------
void buildScoreboard(SceneNode* parent, const glm::vec3& position, float yaw)
{
	// ---- 底座 + 立柱 ----
	SceneNode* post = addNode("比分牌立柱", parent, position, glm::vec3(0.0f, yaw, 0.0f), glm::vec3(1.0f));
	addMeshNode("底座", post, glm::vec3(0.0f, 0.02f, 0.0f), glm::vec3(0.0f),
		glm::vec3(0.42f, 0.04f, 0.30f), newCube(), "",
		glm::vec3(0.16f, 0.16f, 0.18f), 0.2f, 24.0f, 0);
	addMeshNode("立柱杆", post, glm::vec3(0.0f, 0.63f, 0.0f), glm::vec3(0.0f),
		glm::vec3(0.07f, 1.26f, 0.07f), newCube(), "",
		glm::vec3(0.22f, 0.22f, 0.24f), 0.3f, 36.0f, 0);

	// ---- 面板（加高一点，下面要留一行局分）----
	SceneNode* panel = addNode("比分牌面板", post, glm::vec3(0.0f, 1.54f, 0.0f),
		glm::vec3(0.0f), glm::vec3(1.0f));
	addMeshNode("面板底板", panel, glm::vec3(0.0f, 0.0f, 0.0f), glm::vec3(0.0f),
		glm::vec3(0.90f, 0.60f, 0.06f), newCube(), "",
		glm::vec3(0.09f, 0.09f, 0.11f), 0.35f, 48.0f, 0);

	// ---- 4 个数字（左两位玩家，右两位 AI）----
	const float digitX[4] = { -0.325f, -0.175f, 0.175f, 0.325f };
	const float W = 0.085f;		// 数字宽度
	const float H = 0.21f;		// 数字高度
	const float T = 0.020f;		// 笔画粗细
	const float D = 0.016f;		// 笔画凸出面板的厚度
	const float topY = 0.075f;	// 上排（小分）中心高度

	for (int d = 0; d < 4; d++) {
		SceneNode* digit = addNode("比分数字", panel, glm::vec3(digitX[d], topY, 0.042f),
			glm::vec3(0.0f), glm::vec3(1.0f));

		for (int s = 0; s < 7; s++) {
			glm::vec3 p(0.0f);
			glm::vec3 sz(0.0f);

			switch (s) {
			case 0: p = glm::vec3(0.0f, H * 0.5f, 0.0f);	sz = glm::vec3(W, T, D); break;			// a 上横
			case 1: p = glm::vec3(W * 0.5f, H * 0.25f, 0.0f);	sz = glm::vec3(T, H * 0.5f, D); break;	// b 右上
			case 2: p = glm::vec3(W * 0.5f, -H * 0.25f, 0.0f);	sz = glm::vec3(T, H * 0.5f, D); break;	// c 右下
			case 3: p = glm::vec3(0.0f, -H * 0.5f, 0.0f);		sz = glm::vec3(W, T, D); break;			// d 下横
			case 4: p = glm::vec3(-W * 0.5f, -H * 0.25f, 0.0f);	sz = glm::vec3(T, H * 0.5f, D); break;	// e 左下
			case 5: p = glm::vec3(-W * 0.5f, H * 0.25f, 0.0f);	sz = glm::vec3(T, H * 0.5f, D); break;	// f 左上
			default: p = glm::vec3(0.0f, 0.0f, 0.0f);			sz = glm::vec3(W, T, D); break;			// g 中横
			}

			// unlit = 1：数码管是自发光的，不参与光照计算
			segNode[d][s] = addMeshNode("数码段", digit, p, glm::vec3(0.0f), sz,
				newCube(), "", SEG_OFF, 0.0f, 1.0f, 1);
			segNode[d][s]->castShadow = 0;
		}
	}

	// ---- 下排：两位局分（大比分）+ 中间冒号，字号小一半 ----
	{
		const float rX[2] = { -0.105f, 0.105f };
		const float rY = -0.175f;
		const float rW = 0.052f;
		const float rH = 0.125f;
		const float rT = 0.013f;

		for (int d = 0; d < 2; d++) {
			SceneNode* digit = addNode("局分数字", panel, glm::vec3(rX[d], rY, 0.042f),
				glm::vec3(0.0f), glm::vec3(1.0f));
			for (int s = 0; s < 7; s++) {
				glm::vec3 p(0.0f);
				glm::vec3 sz(0.0f);
				switch (s) {
				case 0: p = glm::vec3(0.0f, rH * 0.5f, 0.0f);		sz = glm::vec3(rW, rT, D); break;
				case 1: p = glm::vec3(rW * 0.5f, rH * 0.25f, 0.0f);	sz = glm::vec3(rT, rH * 0.5f, D); break;
				case 2: p = glm::vec3(rW * 0.5f, -rH * 0.25f, 0.0f);	sz = glm::vec3(rT, rH * 0.5f, D); break;
				case 3: p = glm::vec3(0.0f, -rH * 0.5f, 0.0f);		sz = glm::vec3(rW, rT, D); break;
				case 4: p = glm::vec3(-rW * 0.5f, -rH * 0.25f, 0.0f);	sz = glm::vec3(rT, rH * 0.5f, D); break;
				case 5: p = glm::vec3(-rW * 0.5f, rH * 0.25f, 0.0f);	sz = glm::vec3(rT, rH * 0.5f, D); break;
				default: p = glm::vec3(0.0f, 0.0f, 0.0f);			sz = glm::vec3(rW, rT, D); break;
				}
				segNode[4 + d][s] = addMeshNode("局分母段", digit, p, glm::vec3(0.0f), sz,
					newCube(), "", SEG_OFF, 0.0f, 1.0f, 1);
				segNode[4 + d][s]->castShadow = 0;
			}
		}

		for (int i = 0; i < 2; i++) {
			roundColonSeg[i] = addMeshNode("局分冒号", panel,
				glm::vec3(0.0f, rY + (i == 0 ? 0.026f : -0.026f), 0.042f), glm::vec3(0.0f),
				glm::vec3(0.014f, 0.014f, D), newCube(), "", SEG_ON, 0.0f, 1.0f, 1);
			roundColonSeg[i]->castShadow = 0;
		}
	}

	setScoreDisplay(0, 0);
	setRoundDisplay(0, 0);
}
