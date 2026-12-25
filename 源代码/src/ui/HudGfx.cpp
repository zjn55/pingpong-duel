// ===========================================================================
// ui/HudGfx.cpp —— HUD·2D 绘制原语（贴图缓存、正交投影、矩形 / 贴图 / 数字 / 文字）
//
//   · 贴图缓存 hudCache 与 2D 四边形 hudVao / hudVbo（定义在本文件，经 HudInternal.h 共享）
//   · hudBegin2D / hudBegin2DVirtual / hudEnd2D / hudSetAdditive   2D 投影与混合开关
//   · hudDrawRect                纯色矩形
//   · drawHudImage / Colored / Tinted / Alpha / Center  贴图绘制（加色 / 着色 / 透明）
//   · drawHudNumber / Colored / Solid、hudNumberWidth   数字贴图绘制
//   · drawGlowText / drawHudTextSolid                   描边 / 光晕文字
//   · hudDrawCircle              实心圆
// 不读比赛状态，只给 HudMatch.cpp / HudRematch.cpp / 菜单 / 球馆 HUD 提供画法
// ===========================================================================
#include "HudInternal.h"
#include "Hud.h"
#include "../core/Renderer.h"
#include "stb_image.h"
#include <map>
#include <string>
#include <cstdio>
#include <cmath>

std::map<std::string, HudTex> hudCache;		// 已经加载过的 HUD 贴图
GLuint hudVao = 0;							// HUD 专用四边形（单位正方形，自己建 VBO，纹理方向完全可控）
GLuint hudVbo = 0;
int hudVertexCount = 0;
// ---------------------------------------------------------------------------
// 取一张 HUD 贴图（第一次用到时加载，之后从缓存拿）
// 参数：name —— std::string，贴图名（不含扩展名），对应 assets/ui/<name>.png
// 返回值：HudTex&，贴图信息（句柄 + 原始宽高）
// ---------------------------------------------------------------------------
HudTex& hudTex(const std::string& name)
{
	std::map<std::string, HudTex>::iterator it = hudCache.find(name);
	if (it != hudCache.end()) {
		return it->second;
	}

	HudTex t;
	std::string path = "assets/ui/" + name + ".png";
	// 名字以 '@' 开头表示「assets 下的另一个子目录」：
	//   @avatars/av3 → assets/avatars/av3.png（头像既要贴在小人脸上，也要画在菜单左上角，
	//   同一张 PNG 两处共用，不复制一份到 assets/ui 里免得资源重复）
	if (!name.empty() && name[0] == '@') {
		path = "assets/" + name.substr(1) + ".png";
	}

	int w = 0, h = 0, channels = 0;
	// HUD 贴图不做垂直翻转：让图片第 0 行（最上面一行）对应 v = 0，
	// 这样和下面自己建的 HUD 四边形配合，文字方向才是正的
	stbi_set_flip_vertically_on_load(false);
	unsigned char* pixels = stbi_load(path.c_str(), &w, &h, &channels, 0);
	if (pixels == NULL) {
		std::cout << "[警告] HUD 贴图读取失败：" << path << std::endl;
	}
	else {
		GLenum format = (channels == 4) ? GL_RGBA : GL_RGB;
		glGenTextures(1, &t.tex);
		glBindTexture(GL_TEXTURE_2D, t.tex);
		glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
		glTexImage2D(GL_TEXTURE_2D, 0, format, w, h, 0, format, GL_UNSIGNED_BYTE, pixels);
		glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
		glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
		glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
		glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
		glPixelStorei(GL_UNPACK_ALIGNMENT, 4);
		stbi_image_free(pixels);

		t.w = w;
		t.h = h;
	}

	hudCache[name] = t;
	return hudCache[name];
}
// ---------------------------------------------------------------------------
// 准备 HUD 用的单位四边形（只建一次）
// 这里单独建 VBO，顶点是 (0,0)-(1,1)、纹理坐标也是 (0,0)-(1,1) 一一对应，
// 所以「屏幕左上角」就对应「图片左上角」，文字不会镜像或颠倒
// ---------------------------------------------------------------------------
void ensureHudQuad()
{
	if (hudVao != 0) {
		return;
	}

	// 每个顶点 8 个 float：位置(3) + 法向(3) + 纹理坐标(2)
	float verts[] = {
		0.0f, 0.0f, 0.0f,   0.0f, 0.0f, 1.0f,   0.0f, 0.0f,
		1.0f, 0.0f, 0.0f,   0.0f, 0.0f, 1.0f,   1.0f, 0.0f,
		1.0f, 1.0f, 0.0f,   0.0f, 0.0f, 1.0f,   1.0f, 1.0f,
		0.0f, 0.0f, 0.0f,   0.0f, 0.0f, 1.0f,   0.0f, 0.0f,
		1.0f, 1.0f, 0.0f,   0.0f, 0.0f, 1.0f,   1.0f, 1.0f,
		0.0f, 1.0f, 0.0f,   0.0f, 0.0f, 1.0f,   0.0f, 1.0f
	};
	hudVertexCount = 6;

	glGenVertexArrays(1, &hudVao);
	glBindVertexArray(hudVao);
	glGenBuffers(1, &hudVbo);
	glBindBuffer(GL_ARRAY_BUFFER, hudVbo);
	glBufferData(GL_ARRAY_BUFFER, (GLsizeiptr)sizeof(verts), verts, GL_STATIC_DRAW);

	int stride = 8 * (int)sizeof(float);

	GLuint pLoc = (GLuint)glGetAttribLocation(program, "vPosition");
	GLuint nLoc = (GLuint)glGetAttribLocation(program, "vNormal");
	GLuint tLoc = (GLuint)glGetAttribLocation(program, "vTexture");

	glEnableVertexAttribArray(pLoc);
	glVertexAttribPointer(pLoc, 3, GL_FLOAT, GL_FALSE, stride, (const void*)0);
	glEnableVertexAttribArray(nLoc);
	glVertexAttribPointer(nLoc, 3, GL_FLOAT, GL_FALSE, stride, (const void*)(3 * sizeof(float)));
	glEnableVertexAttribArray(tLoc);
	glVertexAttribPointer(tLoc, 2, GL_FLOAT, GL_FALSE, stride, (const void*)(6 * sizeof(float)));

	glBindVertexArray(0);
}
// ---------------------------------------------------------------------------
// 进入 2D 绘制状态：像素正交投影（左上角为原点）+ 开混合 + 关深度测试
// 说明：菜单模块也调这个，所以 2D 状态统一从这里进出，避免各模块各设一套
// ---------------------------------------------------------------------------
void hudBegin2D()
{
	glUseProgram(program);

	glm::mat4 ortho = glm::ortho(0.0f, (float)WIDTH, (float)HEIGHT, 0.0f, -1.0f, 1.0f);
	glm::mat4 viewId(1.0f);
	glUniformMatrix4fv(uni.projection, 1, GL_FALSE, &ortho[0][0]);
	glUniformMatrix4fv(uni.view, 1, GL_FALSE, &viewId[0][0]);
	glm::vec3 eyeZero(0.0f, 0.0f, 0.0f);
	glUniform3fv(uni.eyePosition, 1, &eyeZero[0]);

	ensureHudQuad();

	glDisable(GL_DEPTH_TEST);
	glEnable(GL_BLEND);
	glBlendFunc(GL_ONE, GL_ONE);			// 默认加色：黑底不显示，白字叠加上去
}
void hudEnd2D()
{
	glDisable(GL_BLEND);
	glEnable(GL_DEPTH_TEST);
}
// ---------------------------------------------------------------------------
// 用一个「虚拟画布」当 2D 坐标系：菜单按 640 高设计，投影一缩放到真实窗口，
// 里面所有像素尺寸（按钮、字号、键帽）就跟着屏幕一起变大变小。
// 参数：
//   vw —— float，虚拟画布宽（像素，菜单自己的坐标）
//   vh —— float，虚拟画布高
// 说明：只换 projection，混合/深度/四边形都沿用 hudBegin2D 的设置。
// ---------------------------------------------------------------------------
void hudBegin2DVirtual(float vw, float vh)
{
	glUseProgram(program);

	glm::mat4 ortho = glm::ortho(0.0f, vw, vh, 0.0f, -1.0f, 1.0f);
	glm::mat4 viewId(1.0f);
	glUniformMatrix4fv(uni.projection, 1, GL_FALSE, &ortho[0][0]);
	glUniformMatrix4fv(uni.view, 1, GL_FALSE, &viewId[0][0]);
	glm::vec3 eyeZero(0.0f, 0.0f, 0.0f);
	glUniform3fv(uni.eyePosition, 1, &eyeZero[0]);

	ensureHudQuad();

	glDisable(GL_DEPTH_TEST);
	glEnable(GL_BLEND);
	glBlendFunc(GL_ONE, GL_ONE);
}
// ---------------------------------------------------------------------------
// 切换混合模式
// 参数：on —— bool，true = 加色（文字/贴图用），false = 普通半透明（面板用）
// ---------------------------------------------------------------------------
void hudSetAdditive(bool on)
{
	if (on) glBlendFunc(GL_ONE, GL_ONE);
	else    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
}
// ---------------------------------------------------------------------------
// 画一个纯色矩形（面板底、按钮底）
// 参数：
//   left/top —— float，左上角像素坐标
//   w/h      —— float，宽高（像素）
//   r/g/b    —— float，颜色（0~1）
//   a        —— float，不透明度（0~1；要配合 hudSetAdditive(false)）
// ---------------------------------------------------------------------------
void hudDrawRect(float left, float top, float w, float h,
	float r, float g, float b, float a)
{
	ensureHudQuad();
	if (hudVao == 0) return;

	glm::mat4 model = glm::translate(glm::mat4(1.0f), glm::vec3(left, top, 0.0f));
	model = glm::scale(model, glm::vec3(w, h, 1.0f));

	glm::mat3 normalMatrix(1.0f);
	glm::vec3 color(r, g, b);

	glUniformMatrix4fv(uni.model, 1, GL_FALSE, &model[0][0]);
	glUniformMatrix3fv(uni.normalMatrix, 1, GL_FALSE, &normalMatrix[0][0]);
	glUniform3fv(uni.baseColor, 1, &color[0]);
	glUniform1f(uni.specularStrength, 0.0f);
	glUniform1f(uni.shininess, 1.0f);
	glUniform1i(uni.unlit, 1);			// 纯色，不过光照
	glUniform1i(uni.isShadow, 0);
	glUniform1f(uni.alpha, a);
	glUniform1i(uni.useTexture, 0);		// 不用纹理，直接输出 baseColor

	glBindVertexArray(hudVao);
	glDrawArrays(GL_TRIANGLES, 0, hudVertexCount);
	glBindVertexArray(0);
}
// ---------------------------------------------------------------------------
// 一张 HUD 图片按指定高度显示时的宽度（保持原始宽高比）
// 参数：name —— std::string，贴图名；height —— float，想显示的高度（像素）
// ---------------------------------------------------------------------------
float hudWidth(const std::string& name, float height)
{
	HudTex& t = hudTex(name);
	if (t.h <= 0) {
		return 0.0f;
	}
	return height * (float)t.w / (float)t.h;
}
// ---------------------------------------------------------------------------
// 数字 → 贴图名（0 → "d0"）
// ---------------------------------------------------------------------------
std::string hudDigitName(int d)
{
	if (d < 0) d = 0;
	if (d > 9) d = 9;
	char buf[8];
	sprintf(buf, "d%d", d);
	return std::string(buf);
}
// ---------------------------------------------------------------------------
// 在屏幕上画一张 HUD 图片
// 参数：
//   name   —— std::string，贴图名
//   left   —— float，左上角 X（像素，原点在左上角）
//   top    —— float，左上角 Y（像素，向下为正）
//   height —— float，显示高度（像素），宽度按原图比例自动算
// ---------------------------------------------------------------------------
void drawHudImage(const std::string& name, float left, float top, float height)
{
	HudTex& t = hudTex(name);
	if (t.tex == 0) {
		return;
	}

	ensureHudQuad();
	if (hudVao == 0) {
		return;
	}

	float w = height * (float)t.w / (float)t.h;

	glm::mat4 model = glm::translate(glm::mat4(1.0f), glm::vec3(left, top, 0.0f));
	model = glm::scale(model, glm::vec3(w, height, 1.0f));

	glm::mat3 normalMatrix(1.0f);
	glm::vec3 white(1.0f, 1.0f, 1.0f);

	glUniformMatrix4fv(uni.model, 1, GL_FALSE, &model[0][0]);
	glUniformMatrix3fv(uni.normalMatrix, 1, GL_FALSE, &normalMatrix[0][0]);
	glUniform3fv(uni.baseColor, 1, &white[0]);
	glUniform1f(uni.specularStrength, 0.0f);
	glUniform1f(uni.shininess, 1.0f);
	glUniform1i(uni.unlit, 1);			// 直接输出贴图颜色，不参与光照
	glUniform1i(uni.isShadow, 0);
	glUniform1f(uni.alpha, 1.0f);		// HUD 永远不透明（别继承范围球的半透明）
	glUniform1i(uni.useTexture, 1);
	glUniform1i(uni.texture0, 0);
	// 让贴图自带的 alpha 生效（头像的圆外是透明的）；文字贴图 alpha 全是 255，
	// 加色混合又根本不看 alpha，所以对别的 HUD 图没有任何影响
	glUniform1i(uni.useTexAlpha, 1);

	glActiveTexture(GL_TEXTURE0);
	glBindTexture(GL_TEXTURE_2D, t.tex);

	glBindVertexArray(hudVao);
	glDrawArrays(GL_TRIANGLES, 0, hudVertexCount);
	glBindVertexArray(0);

	glUniform1i(uni.useTexAlpha, 0);
}
// ---------------------------------------------------------------------------
// 和 drawHudImage 一样，但可以给白字贴图染上任意颜色。
// 贴图本身是「白字黑底」，加色混合下 baseColor 就是乘上去的颜色，
// 所以传 (0.25,0.95,1.0) 就得到青色字。相持数字用它染成青蓝，
// 跟橙黄的火焰拉开对比；得分提示也用它分色（我方青绿 / 对方橙红 / 发球金）。
// 参数：
//   name   —— const std::string&，UI 贴图名
//   left/top/height —— float，左上角像素坐标与显示高度
//   r/g/b  —— float，颜色（0~1）
// ---------------------------------------------------------------------------
void drawHudImageColored(const std::string& name, float left, float top, float height,
	float r, float g, float b)
{
	HudTex& t = hudTex(name);
	if (t.tex == 0) return;
	ensureHudQuad();
	if (hudVao == 0) return;

	float w = height * (float)t.w / (float)t.h;

	glm::mat4 model = glm::translate(glm::mat4(1.0f), glm::vec3(left, top, 0.0f));
	model = glm::scale(model, glm::vec3(w, height, 1.0f));

	glm::mat3 normalMatrix(1.0f);
	glm::vec3 col(r, g, b);

	glUniformMatrix4fv(uni.model, 1, GL_FALSE, &model[0][0]);
	glUniformMatrix3fv(uni.normalMatrix, 1, GL_FALSE, &normalMatrix[0][0]);
	glUniform3fv(uni.baseColor, 1, &col[0]);
	glUniform1f(uni.specularStrength, 0.0f);
	glUniform1f(uni.shininess, 1.0f);
	glUniform1i(uni.unlit, 1);
	glUniform1i(uni.isShadow, 0);
	glUniform1f(uni.alpha, 1.0f);
	glUniform1i(uni.useTexture, 1);
	glUniform1i(uni.texture0, 0);

	glActiveTexture(GL_TEXTURE0);
	glBindTexture(GL_TEXTURE_2D, t.tex);

	glBindVertexArray(hudVao);
	glDrawArrays(GL_TRIANGLES, 0, hudVertexCount);
	glBindVertexArray(0);
}
// ---------------------------------------------------------------------------
// 和 drawHudImage 一样，但可以整体压亮度（tint < 1）。
// 用于火焰：前后两层火叠在一起时，中心很容易过曝成一片死白，
// 压一下每层的亮度，火才保留橙红层次。
// 参数：
//   name   —— const std::string&，UI 贴图名
//   left/top/height —— float，左上角像素坐标与显示高度
//   tint   —— float，亮度系数（0~1，1 等于原亮度）
// ---------------------------------------------------------------------------
void drawHudImageTinted(const std::string& name, float left, float top, float height, float tint)
{
	HudTex& t = hudTex(name);
	if (t.tex == 0) return;
	ensureHudQuad();
	if (hudVao == 0) return;

	float w = height * (float)t.w / (float)t.h;

	glm::mat4 model = glm::translate(glm::mat4(1.0f), glm::vec3(left, top, 0.0f));
	model = glm::scale(model, glm::vec3(w, height, 1.0f));

	glm::mat3 normalMatrix(1.0f);
	glm::vec3 col(tint, tint, tint);

	glUniformMatrix4fv(uni.model, 1, GL_FALSE, &model[0][0]);
	glUniformMatrix3fv(uni.normalMatrix, 1, GL_FALSE, &normalMatrix[0][0]);
	glUniform3fv(uni.baseColor, 1, &col[0]);
	glUniform1f(uni.specularStrength, 0.0f);
	glUniform1f(uni.shininess, 1.0f);
	glUniform1i(uni.unlit, 1);
	glUniform1i(uni.isShadow, 0);
	glUniform1f(uni.alpha, 1.0f);
	glUniform1i(uni.useTexture, 1);
	glUniform1i(uni.texture0, 0);

	glActiveTexture(GL_TEXTURE0);
	glBindTexture(GL_TEXTURE_2D, t.tex);

	glBindVertexArray(hudVao);
	glDrawArrays(GL_TRIANGLES, 0, hudVertexCount);
	glBindVertexArray(0);
}
// ---------------------------------------------------------------------------
// 水平居中画一张 HUD 图片
// 参数：cx —— float，屏幕水平中心 X（像素）；其余同 drawHudImage
// ---------------------------------------------------------------------------
void drawHudCenter(const std::string& name, float cx, float top, float height)
{
	float w = hudWidth(name, height);
	drawHudImage(name, cx - w * 0.5f, top, height);
}
// ---------------------------------------------------------------------------
// 一串数字按指定高度显示时的总宽度
// ---------------------------------------------------------------------------
float hudNumberWidth(int value, float height)
{
	char buf[16];
	sprintf(buf, "%d", value);

	int n = (int)strlen(buf);
	float gap = height * 0.06f;
	float w = 0.0f;
	for (int i = 0; i < n; i++) {
		w += hudWidth(hudDigitName(buf[i] - '0'), height);
	}
	return w + gap * (float)(n > 0 ? n - 1 : 0);
}
// ---------------------------------------------------------------------------
// 从左到右画一串数字，返回占用的总宽度
// ---------------------------------------------------------------------------
float drawHudNumber(int value, float left, float top, float height)
{
	char buf[16];
	sprintf(buf, "%d", value);

	float gap = height * 0.06f;
	float x = left;
	int n = (int)strlen(buf);
	for (int i = 0; i < n; i++) {
		std::string nm = hudDigitName(buf[i] - '0');
		float w = hudWidth(nm, height);
		drawHudImage(nm, x, top, height);
		x += w + gap;
	}
	return x - left;
}
// ---------------------------------------------------------------------------
// 带颜色的数字串（相持数字用青蓝，跟火焰拉开对比）
// 参数：value —— int，要画的整数；left/top/height —— float，位置与字高；
//       r/g/b —— float，颜色 0~1
// 返回：float，整串占用的宽度
// ---------------------------------------------------------------------------
float drawHudNumberColored(int value, float left, float top, float height,
	float r, float g, float b)
{
	char buf[16];
	sprintf(buf, "%d", value);

	float gap = height * 0.06f;
	float x = left;
	int n = (int)strlen(buf);
	for (int i = 0; i < n; i++) {
		std::string nm = hudDigitName(buf[i] - '0');
		float w = hudWidth(nm, height);
		drawHudImageColored(nm, x, top, height, r, g, b);
		x += w + gap;
	}
	return x - left;
}
// ---------------------------------------------------------------------------
// 不透明彩色数字（压在火焰上用）
//
// 为什么需要它：HUD 平时走加色混合（GL_ONE, GL_ONE），白字贴在亮背景上会
// 一路加到过曝变白。相持数字背后就是亮橙色的火，用加色画怎么调都是白字。
// 所以这里改用普通 alpha 混合：
//   · 数字贴图 d0..d9 由 gen_ui.ps1 -Alpha 生成，黑底被写成 alpha=0，
//     笔画写成 alpha=255，边缘按灰度渐变；
//   · 着色器开 useTexAlpha，让纹理 alpha 参与混合；
//   · 数字就变成一层「实心」的彩色笔画，火只在笔画缝隙里透出来。
//
// 参数：
//   value  —— int，要画的整数
//   left   —— float，左上角 X（像素，原点左上）
//   top    —— float，左上角 Y（像素，向下为正）
//   height —— float，单个数字的字高（像素）
//   r/g/b  —— float，笔画颜色 0~1
//   a      —— float，笔画不透明度 0~1
// 返回：float，整串数字占用的宽度
// ---------------------------------------------------------------------------
float drawHudNumberSolid(int value, float left, float top, float height,
	float r, float g, float b, float a)
{
	char buf[16];
	sprintf(buf, "%d", value);

	// 统一开关：开纹理 alpha + 切普通 alpha 混合
	glUniform1i(uni.useTexAlpha, 1);
	hudSetAdditive(false);

	float gap = height * 0.06f;
	float x = left;
	int n = (int)strlen(buf);
	for (int i = 0; i < n; i++) {
		std::string nm = hudDigitName(buf[i] - '0');
		float w = hudWidth(nm, height);
		HudTex& t = hudTex(nm);
		if (t.tex != 0) {
			ensureHudQuad();
			glm::mat4 model = glm::translate(glm::mat4(1.0f), glm::vec3(x, top, 0.0f));
			model = glm::scale(model, glm::vec3(w, height, 1.0f));
			glm::mat3 normalMatrix(1.0f);
			glm::vec3 col(r, g, b);

			glUniformMatrix4fv(uni.model, 1, GL_FALSE, &model[0][0]);
			glUniformMatrix3fv(uni.normalMatrix, 1, GL_FALSE, &normalMatrix[0][0]);
			glUniform3fv(uni.baseColor, 1, &col[0]);
			glUniform1f(uni.specularStrength, 0.0f);
			glUniform1f(uni.shininess, 1.0f);
			glUniform1i(uni.unlit, 1);
			glUniform1i(uni.isShadow, 0);
			glUniform1f(uni.alpha, a);
			glUniform1i(uni.useTexture, 1);
			glUniform1i(uni.texture0, 0);

			glActiveTexture(GL_TEXTURE0);
			glBindTexture(GL_TEXTURE_2D, t.tex);

			glBindVertexArray(hudVao);
			glDrawArrays(GL_TRIANGLES, 0, hudVertexCount);
			glBindVertexArray(0);
		}
		x += w + gap;
	}

	// 还原，别把 alpha 混合 / 纹理 alpha 漏给后面所有 HUD
	glUniform1i(uni.useTexAlpha, 0);
	hudSetAdditive(true);
	return x - left;
}
// ---------------------------------------------------------------------------
// 带外发光的居中大字（得分、发球得分这种必须一眼看到的提示）
//
// 加色混合下黑色等于透明，所以「描边」做不出来，做的是相反的东西：
// 先用同一个字、同样的形状在周围偏移着叠几层暗色，堆出一圈光晕，
// 再把本体用亮色画上去。亮色叠在光晕上会更亮，看起来就是字在发光。
//
// 参数：
//   name    —— const char*，贴图名
//   cx/cy   —— float，中心点（像素）
//   h       —— float，字高（像素）
//   r/g/b   —— float，本体颜色
//   glow    —— float，光晕强度（0 = 无光晕，1 = 很亮）
// ---------------------------------------------------------------------------
void drawGlowText(const char* name, float cx, float cy, float h, float r, float g, float b, float glow)
{
	float w = hudWidth(name, h);
	float x = cx - w * 0.5f;
	float y = cy - h * 0.5f;

	hudSetAdditive(true);
	if (glow > 0.0f) {
		// 两圈光晕：内圈紧贴字边把边缘「点亮」，外圈很淡只做扩散。
		// 偏移别超过字高的 5%，否则八层叠起来字就糊成一团毛边了。
		float o = h * 0.042f;
		for (int ring = 0; ring < 2; ring++) {
			float oo = o * (ring == 0 ? 1.0f : 2.1f);
			float k = (ring == 0 ? 0.60f : 0.26f) * glow;
			for (int i = 0; i < 8; i++) {
				float ang = (float)i * 0.7853982f;
				drawHudImageColored(name, x + cosf(ang) * oo, y + sinf(ang) * oo, h,
					r * k, g * k, b * k);
			}
		}
	}
	// 字芯接近白（只带一点点色相），这样不管背后是球台、地板还是人，都读得出来
	drawHudImageColored(name, x, y, h,
		0.55f + 0.45f * r, 0.55f + 0.45f * g, 0.55f + 0.45f * b);
}
// ---------------------------------------------------------------------------
// 带 alpha 的彩色 UI 贴图（和 drawHudImageColored 一样，但颜色和透明度都能给）
// 前提：贴图必须是用 gen_ui.ps1 的 -Alpha 开关生成的（黑底 alpha=0、笔画 alpha=255），
//       否则 alpha 是全程 255，会画成一块不透明的方块。
// 参数：
//   name   —— const char*，UI 贴图名
//   left/top/height —— float，左上角像素坐标与显示高度
//   r/g/b  —— float，笔画颜色 0~1
//   a      —— float，整体不透明度 0~1
// ---------------------------------------------------------------------------
void drawHudImageAlpha(const char* name, float left, float top, float height,
	float r, float g, float b, float a)
{
	HudTex& t = hudTex(std::string(name));
	if (t.tex == 0) return;
	ensureHudQuad();
	if (hudVao == 0) return;

	float w = height * (float)t.w / (float)t.h;

	glm::mat4 model = glm::translate(glm::mat4(1.0f), glm::vec3(left, top, 0.0f));
	model = glm::scale(model, glm::vec3(w, height, 1.0f));

	glm::mat3 normalMatrix(1.0f);
	glm::vec3 col(r, g, b);

	glUniformMatrix4fv(uni.model, 1, GL_FALSE, &model[0][0]);
	glUniformMatrix3fv(uni.normalMatrix, 1, GL_FALSE, &normalMatrix[0][0]);
	glUniform3fv(uni.baseColor, 1, &col[0]);
	glUniform1f(uni.specularStrength, 0.0f);
	glUniform1f(uni.shininess, 1.0f);
	glUniform1i(uni.unlit, 1);
	glUniform1i(uni.isShadow, 0);
	glUniform1f(uni.alpha, a);
	glUniform1i(uni.useTexture, 1);
	glUniform1i(uni.texture0, 0);

	glActiveTexture(GL_TEXTURE0);
	glBindTexture(GL_TEXTURE_2D, t.tex);

	glBindVertexArray(hudVao);
	glDrawArrays(GL_TRIANGLES, 0, hudVertexCount);
	glBindVertexArray(0);
}
// ---------------------------------------------------------------------------
// 实心描边字（得分提示专用）
//
// drawGlowText 走的是加色混合，笔画本身接近白色，压到亮球台/白边线上就整片发白，
// 「看不清是什么字体」就是这么来的。这里换一条路：
//   1) 用同一张字贴图在周围偏移 12 次、涂深色 → 得到一圈干净的深色描边；
//   2) 再用实心彩色把本体画在正中。
// 描边把字从背景里「切」出来，笔画边缘是硬的，所以字非常清楚。
//
// 参数：
//   name    —— const char*，UI 贴图名（必须是 -Alpha 生成的贴图）
//   cx/cy   —— float，文字中心（像素）
//   h       —— float，字高（像素）
//   r/g/b   —— float，本体颜色 0~1
// ---------------------------------------------------------------------------
void drawHudTextSolid(const char* name, float cx, float cy, float h, float r, float g, float b)
{
	float w = hudWidth(name, h);
	float x = cx - w * 0.5f;
	float y = cy - h * 0.5f;

	glUniform1i(uni.useTexAlpha, 1);
	hudSetAdditive(false);

	// 两层深色描边：外圈 o、内圈 o*0.55，叠起来是约 0.155 字高的厚度
	float o = h * 0.062f;
	for (int ring = 0; ring < 2; ring++) {
		float oo = (ring == 0) ? o : o * 0.55f;
		float a = (ring == 0) ? 0.92f : 0.98f;
		for (int i = 0; i < 8; i++) {
			float ang = (float)i * 0.7853982f;
			drawHudImageAlpha(name, x + cosf(ang) * oo, y + sinf(ang) * oo, h,
				0.02f, 0.03f, 0.05f, a);
		}
	}
	// 本体：实心彩色，不透明
	drawHudImageAlpha(name, x, y, h, r, g, b, 1.0f);

	glUniform1i(uni.useTexAlpha, 0);
	hudSetAdditive(true);
}
// ---------------------------------------------------------------------------
// 画一个实心圆（HUD 只有矩形，这里用一条条水平细矩形拼出圆，用来画「球」）
// 参数：cx/cy —— 圆心；r —— 半径；r/g/b/a —— 颜色
// ---------------------------------------------------------------------------
void hudDrawCircle(float cx, float cy, float r, float cr, float cg, float cb, float ca)
{
	const int N = 18;
	for (int i = 0; i < N; i++) {
		float t0 = (float)i / (float)N * 2.0f - 1.0f;
		float t1 = (float)(i + 1) / (float)N * 2.0f - 1.0f;
		float tm = (t0 + t1) * 0.5f;
		float hw = sqrtf(1.0f - tm * tm) * r;
		if (hw < 0.5f) hw = 0.5f;
		float y0 = cy + t0 * r - 0.5f;
		float y1 = cy + t1 * r + 0.5f;
		hudDrawRect(cx - hw, y0, hw * 2.0f, y1 - y0, cr, cg, cb, ca);
	}
}
