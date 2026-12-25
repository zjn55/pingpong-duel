// ===========================================================================
// core/Renderer.cpp —— 渲染层实现（纹理 / 网格上传 / 阴影矩阵 / 截图）
// ===========================================================================
#include "Angel.h"
#include "Renderer.h"
#include "TriMesh.h"

#define STB_IMAGE_IMPLEMENTATION
#include "stb_image.h"

#include <iostream>
#include <cstdio>
#include <cmath>
#include <fstream>
#include <sstream>

// 全局着色器程序与 uniform 位置表：整份程序只用一个着色器程序，
// 所有物体的差异靠 uniform（模型矩阵、材质、贴图开关）传递，避免频繁切换 program
GLuint program = 0;
Uniforms uni;

// ---------------------------------------------------------------------------
// 球馆升级：点光源列表 / 距离雾 / 阴影贴图 / 平面反射 FBO 的全局状态
// ---------------------------------------------------------------------------
std::vector<PointLight> gPointLights;
glm::vec3 gFogColor(0.08f, 0.07f, 0.11f);	// 紫灰色的雾
float gFogDensity = 0.0f;					// 默认不要雾，球馆场景自己打开

const int SHADOW_SIZE = 2048;
GLuint shadowFBO = 0;
GLuint shadowTex = 0;
GLuint shadowProgram = 0;
GLint shadowUniModel = -1;
GLint shadowUniLightSpace = -1;
glm::mat4 lightSpaceMatrix(1.0f);
bool reflectingPass = false;

GLuint reflFBO = 0;
GLuint reflTex = 0;
GLuint reflDepth = 0;
int reflW = 0;
int reflH = 0;

// ---------------------------------------------------------------------------
// 视锥剔除状态：相机视锥的 6 个平面（法线朝内） + 是否启用
// 平面方程 a*x + b*y + c*z + d = 0；包围球球心代入后 < -r 就说明整个球在外面
// ---------------------------------------------------------------------------
static glm::vec4 gCullPlanes[6];		// 左 / 右 / 下 / 上 / 近 / 远
static bool gCullOn = false;

// ---------------------------------------------------------------------------
// setCullFrustum —— 从「投影 × 观察」矩阵里提取视锥 6 个面（Gribb-Hartmann 方法）
// 参数：viewProj —— const glm::mat4&，相机最终的 投影矩阵 × 观察矩阵
// 返回值：无（写进模块内的 gCullPlanes，供 sphereInFrustum 用）
// 说明：glm 是列主序，m[列][行]；矩阵的第 i 行 = (m[0][i], m[1][i], m[2][i], m[3][i])。
//       裁剪空间里 -w ≤ x ≤ w 这类不等式展开后就是平面：左 = 第4行 + 第1行，右 = 第4行 - 第1行……
// ---------------------------------------------------------------------------
void setCullFrustum(const glm::mat4& viewProj)
{
	const glm::mat4& m = viewProj;
	glm::vec4 row0(m[0][0], m[1][0], m[2][0], m[3][0]);
	glm::vec4 row1(m[0][1], m[1][1], m[2][1], m[3][1]);
	glm::vec4 row2(m[0][2], m[1][2], m[2][2], m[3][2]);
	glm::vec4 row3(m[0][3], m[1][3], m[2][3], m[3][3]);

	gCullPlanes[0] = row3 + row0;		// 左： x ≥ -w
	gCullPlanes[1] = row3 - row0;		// 右： x ≤  w
	gCullPlanes[2] = row3 + row1;		// 下： y ≥ -w
	gCullPlanes[3] = row3 - row1;		// 上： y ≤  w
	gCullPlanes[4] = row3 + row2;		// 近： z ≥ -w（OpenGL 裁剪空间 z 是 -w~w）
	gCullPlanes[5] = row3 - row2;		// 远： z ≤  w

	for (int i = 0; i < 6; i++) {
		float len = glm::length(glm::vec3(gCullPlanes[i]));
		if (len > 1e-8f) gCullPlanes[i] /= len;		// 归一化，球半径才能直接和距离比
	}
}

// setCullEnabled —— 开关视锥剔除
// 参数：on —— bool，true = 按最近一次 setCullFrustum 设的视锥剔除；false = 全画
void setCullEnabled(bool on)
{
	gCullOn = on;
}

// sphereInFrustum —— 判断世界空间里的一个包围球是否可能出现在画面里
// 参数：center —— const glm::vec3&，球心世界坐标
//       radius —— float，球的半径（世界单位，已乘过节点缩放）
// 返回值：true = 至少没被 6 个面全部挡在外面（要画）；false = 整颗球在视锥外（不画）
bool sphereInFrustum(const glm::vec3& center, float radius)
{
	if (!gCullOn) return true;
	for (int i = 0; i < 6; i++) {
		const glm::vec4& p = gCullPlanes[i];
		float dist = p.x * center.x + p.y * center.y + p.z * center.z + p.w;
		if (dist < -radius) return false;			// 整个球都在这个面的外侧
	}
	return true;
}

// ---------------------------------------------------------------------------
// 读一个着色器文件成字符串，编译并挂到程序上（失败打印编译日志）
// ---------------------------------------------------------------------------
static GLuint compileStage(const char* path, GLenum type)
{
	std::ifstream ifs(path);
	if (!ifs.is_open()) {
		std::cout << "[错误] 打不开着色器文件：" << path << std::endl;
		return 0;
	}
	std::stringstream ss;
	ss << ifs.rdbuf();
	std::string src = ss.str();
	const char* csrc = src.c_str();

	GLuint sh = glCreateShader(type);
	glShaderSource(sh, 1, &csrc, NULL);
	glCompileShader(sh);
	GLint ok = 0;
	glGetShaderiv(sh, GL_COMPILE_STATUS, &ok);
	if (!ok) {
		GLint logLen = 0;
		glGetShaderiv(sh, GL_INFO_LOG_LENGTH, &logLen);
		std::string log((size_t)logLen, '\0');
		glGetShaderInfoLog(sh, logLen, NULL, &log[0]);
		std::cout << "[错误] 着色器编译失败 " << path << ":\n" << log << std::endl;
		return 0;
	}
	return sh;
}

// ---------------------------------------------------------------------------
// 编译阴影贴图 pass 用的最小程序（只有顶点坐标一个属性，绑定到 location 0）
// ---------------------------------------------------------------------------
static GLuint buildShadowProgram()
{
	GLuint vs = compileStage("shaders/shadow_vs.glsl", GL_VERTEX_SHADER);
	GLuint fs = compileStage("shaders/shadow_fs.glsl", GL_FRAGMENT_SHADER);
	if (vs == 0 || fs == 0) return 0;

	GLuint p = glCreateProgram();
	glAttachShader(p, vs);
	glAttachShader(p, fs);
	// 主程序里 vPosition 也是 0 号属性（上传网格时按名字查到的就是它），
	// 这里显式钉死成 0，保证深度 pass 复用同一个 VAO 也不会错位
	glBindAttribLocation(p, 0, "vPosition");
	glLinkProgram(p);
	GLint ok = 0;
	glGetProgramiv(p, GL_LINK_STATUS, &ok);
	if (!ok) {
		GLint logLen = 0;
		glGetProgramiv(p, GL_INFO_LOG_LENGTH, &logLen);
		std::string log((size_t)logLen, '\0');
		glGetProgramInfoLog(p, logLen, NULL, &log[0]);
		std::cout << "[错误] 阴影着色器链接失败:\n" << log << std::endl;
		return 0;
	}
	glDeleteShader(vs);
	glDeleteShader(fs);
	return p;
}

// ---------------------------------------------------------------------------
// 初始化阴影贴图
//   center      —— 场景中心，光空间正交投影正对这里
//   halfX/halfZ —— 场景在 X / Z 方向的半边长（米），决定正交盒要多大
// 做的三件事：
//   1) 编译深度着色器 shadowProgram
//   2) 建一张 2048×2048 的深度纹理 + FBO（只写深度，不写颜色）
//   3) 算光空间矩阵：光源方向斜着从上往下照（带一点倾角，阴影更立体）
// ---------------------------------------------------------------------------
void initShadowMap(const glm::vec3& center, float halfX, float halfZ)
{
	if (shadowProgram == 0) {
		shadowProgram = buildShadowProgram();
		shadowUniModel = glGetUniformLocation(shadowProgram, "model");
		shadowUniLightSpace = glGetUniformLocation(shadowProgram, "lightSpaceMatrix");
	}

	// 光空间矩阵：方向光从斜上方照下来（方向向量 = 光线前进方向）
	glm::vec3 lightDir = glm::normalize(glm::vec3(0.28f, -1.0f, 0.36f));
	glm::vec3 lightEye = center - lightDir * 30.0f;		// 相机在光源那一侧
	glm::vec3 up(0.0f, 0.0f, 1.0f);						// 光几乎垂直向下，up 不能取 (0,1,0)
	glm::mat4 lightView = glm::lookAt(lightEye, center, up);
	float half = (halfX > halfZ ? halfX : halfZ) * 1.15f + 1.0f;
	glm::mat4 lightProj = glm::ortho(-half, half, -half, half, 1.0f, 80.0f);
	lightSpaceMatrix = lightProj * lightView;

	if (shadowFBO == 0) {
		glGenFramebuffers(1, &shadowFBO);
		glGenTextures(1, &shadowTex);
		glBindTexture(GL_TEXTURE_2D, shadowTex);
		glTexImage2D(GL_TEXTURE_2D, 0, GL_DEPTH_COMPONENT24, SHADOW_SIZE, SHADOW_SIZE,
			0, GL_DEPTH_COMPONENT, GL_FLOAT, NULL);
		glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
		glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
		glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_BORDER);
		glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_BORDER);
		// 贴图范围外全当「没遮挡」（深度 = 1）
		float border[4] = { 1.0f, 1.0f, 1.0f, 1.0f };
		glTexParameterfv(GL_TEXTURE_2D, GL_TEXTURE_BORDER_COLOR, border);

		glBindFramebuffer(GL_FRAMEBUFFER, shadowFBO);
		glFramebufferTexture2D(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_TEXTURE_2D, shadowTex, 0);
		glDrawBuffer(GL_NONE);		// 只写深度，不写颜色
		glReadBuffer(GL_NONE);
		GLenum st = glCheckFramebufferStatus(GL_FRAMEBUFFER);
		if (st != GL_FRAMEBUFFER_COMPLETE) {
			std::cout << "[警告] 阴影 FBO 不完整：0x" << std::hex << st << std::dec << std::endl;
		}
		glBindFramebuffer(GL_FRAMEBUFFER, 0);
	}
	std::cout << "[渲染] 阴影贴图就绪：" << SHADOW_SIZE << "x" << SHADOW_SIZE
		<< "，覆盖半边长 " << half << " 米" << std::endl;
}

// ---------------------------------------------------------------------------
// 阴影 pass 递归绘制：只画 castShadow == 1 的网格，模型矩阵和主通道一样逐级相乘
// ---------------------------------------------------------------------------
void drawShadowCaster(const SceneNode* node, const glm::mat4& parentWorld)
{
	if (node == NULL || !node->visible) return;
	if (reflectingPass && node->reflective) return;

	glm::mat4 world = parentWorld * localMatrix(node);

	if (node->mesh != NULL && node->castShadow == 1 && node->gpu != NULL) {
		// 封闭实心网格投影时同样只画朝外那半边（背对光的那半边压到地面上也被前面挡住）
		bool cull = (node->cullBack == 1);
		if (cull) { glEnable(GL_CULL_FACE); glCullFace(GL_BACK); }
		glUniformMatrix4fv(shadowUniModel, 1, GL_FALSE, &world[0][0]);
		glBindVertexArray(node->gpu->vao);
		glDrawArrays(GL_TRIANGLES, 0, node->gpu->vertexCount);
		if (cull) glDisable(GL_CULL_FACE);
	}
	for (size_t i = 0; i < node->children.size(); i++) {
		drawShadowCaster(node->children[i], world);
	}
}

// ---------------------------------------------------------------------------
// 平面反射 FBO：窗口多大就建多大（没变就不重建）
// ---------------------------------------------------------------------------
void ensureReflectionFBO(int w, int h)
{
	if (w <= 0 || h <= 0) return;
	if (reflFBO != 0 && reflW == w && reflH == h) return;

	if (reflFBO != 0) {
		glDeleteFramebuffers(1, &reflFBO);
		glDeleteTextures(1, &reflTex);
		glDeleteRenderbuffers(1, &reflDepth);
		reflFBO = 0;
	}

	reflW = w;
	reflH = h;
	glGenFramebuffers(1, &reflFBO);
	glBindFramebuffer(GL_FRAMEBUFFER, reflFBO);

	glGenTextures(1, &reflTex);
	glBindTexture(GL_TEXTURE_2D, reflTex);
	glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, w, h, 0, GL_RGBA, GL_UNSIGNED_BYTE, NULL);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
	glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, reflTex, 0);

	glGenRenderbuffers(1, &reflDepth);
	glBindRenderbuffer(GL_RENDERBUFFER, reflDepth);
	glRenderbufferStorage(GL_RENDERBUFFER, GL_DEPTH_COMPONENT24, w, h);
	glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_RENDERBUFFER, reflDepth);

	GLenum st = glCheckFramebufferStatus(GL_FRAMEBUFFER);
	if (st != GL_FRAMEBUFFER_COMPLETE) {
		std::cout << "[警告] 倒影 FBO 不完整：0x" << std::hex << st << std::dec << std::endl;
	}
	glBindFramebuffer(GL_FRAMEBUFFER, 0);
}
// ---------------------------------------------------------------------------
// 纹理加载（stb_image）
//
// GLuint loadTexture(const std::string& path)
//   path   贴图路径，相对 assets 目录，例如 "floor.png"；传空串直接返回 0
//   返回   OpenGL 纹理对象编号；文件读不到时打印警告并返回 0（调用方按「无贴图」处理）
//
// 为什么要这一步：glTexImage2D 只认裸像素，PNG 是压缩格式，必须先在 CPU 侧解码。
// 六步：翻转行序 → 解码 → 定格式 → 上传 → 生成 mipmap 与采样参数 → 释放内存。
// ---------------------------------------------------------------------------
GLuint loadTexture(const std::string& path)
{
	if (path.empty()) {
		return 0;
	}

	// PNG 从上到下存行，OpenGL 纹理坐标原点在左下，不翻转贴图会上下颠倒
	int width = 0, height = 0, channels = 0;
	stbi_set_flip_vertically_on_load(true);
	unsigned char* pixels = stbi_load(path.c_str(), &width, &height, &channels, 0);
	if (pixels == NULL) {
		std::cout << "[警告] 纹理读取失败：" << path << std::endl;
		return 0;
	}

	// 按原图通道数选内部格式：灰度、三通道、四通道
	GLenum format = GL_RGB;
	if (channels == 1) format = GL_RED;
	else if (channels == 3) format = GL_RGB;
	else if (channels == 4) format = GL_RGBA;

	GLuint tex = 0;
	glGenTextures(1, &tex);
	glBindTexture(GL_TEXTURE_2D, tex);
	// 像素行按字节紧凑排列，避免宽度不是 4 的倍数时错行
	glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
	glTexImage2D(GL_TEXTURE_2D, 0, format, width, height, 0,
		format, GL_UNSIGNED_BYTE, pixels);
	// 生成多级渐远纹理：远处用小层，避免平铺时闪成一片噪点
	glGenerateMipmap(GL_TEXTURE_2D);
	// 环绕用 REPEAT，地板与墙面才能靠 UV 放大反复平铺
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_REPEAT);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_REPEAT);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
	glPixelStorei(GL_UNPACK_ALIGNMENT, 4);
	// 像素已经拷进显存，CPU 这份释放掉，否则每张图都会漏一块内存
	stbi_image_free(pixels);

	return tex;
}

// ---------------------------------------------------------------------------
// 把网格数据上传到 GPU：位置 + 法向 + 纹理坐标
//
// GpuMesh* uploadMesh(TriMesh* mesh, const std::string& texturePath)
//   mesh          CPU 侧的网格（TriMesh），取其顶点、法向、UV 三个数组
//   texturePath   贴图路径，空串表示这个网格不上贴图，只用材质本色
//   返回          新建的 GpuMesh（含 vao、vbo、贴图编号与顶点数），由场景节点持有
//
// 三组数据放在同一个 VBO 里，用偏移量区分：位置在前、法向居中、UV 在最后。
// 这样一个 VAO 只绑一次缓冲，绘制时切换属性指针的开销最小。
// ---------------------------------------------------------------------------
GpuMesh* uploadMesh(TriMesh* mesh, const std::string& texturePath)
{
	std::vector<glm::vec3> points = mesh->getPoints();
	std::vector<glm::vec3> normals = mesh->getNormals();
	std::vector<glm::vec2> textures = mesh->getTextures();

	// 法向缺失时按面法向补算
	if (normals.size() != points.size()) {
		normals.assign(points.size(), glm::vec3(0.0f, 0.0f, 1.0f));
	}
	// 纹理坐标缺失时补 0，保证三个属性缓冲区大小一致
	if (textures.size() != points.size()) {
		textures.assign(points.size(), glm::vec2(0.0f));
	}

	GpuMesh* gpu = new GpuMesh();
	gpu->texture = loadTexture(texturePath);
	gpu->vertexCount = (int)points.size();

	// 算网格的本地包围球（轴对齐包围盒的中心 + 最远顶点到中心的距离），视锥剔除用
	if (!points.empty()) {
		glm::vec3 lo = points[0], hi = points[0];
		for (size_t i = 1; i < points.size(); i++) {
			lo = glm::min(lo, points[i]);
			hi = glm::max(hi, points[i]);
		}
		gpu->boundCenter = (lo + hi) * 0.5f;
		float r2 = 0.0f;
		for (size_t i = 0; i < points.size(); i++) {
			glm::vec3 d = points[i] - gpu->boundCenter;
			float d2 = glm::dot(d, d);
			if (d2 > r2) r2 = d2;
		}
		gpu->boundRadius = sqrtf(r2);
	}

	glGenVertexArrays(1, &gpu->vao);
	glBindVertexArray(gpu->vao);

	glGenBuffers(1, &gpu->vbo);
	glBindBuffer(GL_ARRAY_BUFFER, gpu->vbo);

	// 先一次性开够三段的空间，再用 glBufferSubData 分别填进去
	size_t posBytes = points.size() * sizeof(glm::vec3);
	size_t nrmBytes = normals.size() * sizeof(glm::vec3);
	size_t texBytes = textures.size() * sizeof(glm::vec2);
	glBufferData(GL_ARRAY_BUFFER, posBytes + nrmBytes + texBytes, NULL, GL_STATIC_DRAW);
	glBufferSubData(GL_ARRAY_BUFFER, 0, posBytes, &points[0]);
	glBufferSubData(GL_ARRAY_BUFFER, posBytes, nrmBytes, &normals[0]);
	glBufferSubData(GL_ARRAY_BUFFER, posBytes + nrmBytes, texBytes, &textures[0]);

	// 三个属性按着色器里的变量名取位置，偏移量与上面的分段一一对应
	GLuint pLoc = (GLuint)glGetAttribLocation(program, "vPosition");
	glEnableVertexAttribArray(pLoc);
	glVertexAttribPointer(pLoc, 3, GL_FLOAT, GL_FALSE, 0, BUFFER_OFFSET(0));

	GLuint nLoc = (GLuint)glGetAttribLocation(program, "vNormal");
	glEnableVertexAttribArray(nLoc);
	glVertexAttribPointer(nLoc, 3, GL_FLOAT, GL_FALSE, 0, BUFFER_OFFSET(posBytes));

	GLuint tLoc = (GLuint)glGetAttribLocation(program, "vTexture");
	glEnableVertexAttribArray(tLoc);
	glVertexAttribPointer(tLoc, 2, GL_FLOAT, GL_FALSE, 0, BUFFER_OFFSET(posBytes + nrmBytes));


	glBindVertexArray(0);

	return gpu;
}


// ---------------------------------------------------------------------------
// 截图（BMP）与画面统计
//
// bool saveScreenshotBMP(const char* filename, int width, int height)
//   filename  输出文件名，例如 "shot.bmp"
//   width     当前帧缓冲宽度（像素）
//   height    当前帧缓冲高度（像素）
//   返回      true = 写盘成功；打不开文件返回 false
//
// BMP 头固定 54 字节：14 字节文件头（BM、文件大小、数据偏移）+ 40 字节信息头
// （宽高、平面数、位深、数据大小）。像素按 BGR 存放、每行末尾补齐到 4 字节，
// 而 glReadPixels 给出的是 RGB，所以下面逐像素交换了 R 与 B 两个通道。
// 自检模式靠这个函数出图，F12 也是调它。
// ---------------------------------------------------------------------------
bool saveScreenshotBMP(const char* filename, int width, int height)
{
	// 每行字节数必须是 4 的倍数，不够就补 0
	int rowSize = width * 3;
	int padding = (4 - (rowSize % 4)) % 4;
	int dataSize = (rowSize + padding) * height;

	std::vector<unsigned char> pixels((size_t)rowSize * height);
	glPixelStorei(GL_PACK_ALIGNMENT, 1);
	glReadPixels(0, 0, width, height, GL_RGB, GL_UNSIGNED_BYTE, pixels.data());

	// 逐字段填文件头，比结构体对齐更稳（不同编译器的结构体填充不一样）
	unsigned char header[54];
	memset(header, 0, 54);
	int fileSize = 54 + dataSize;
	int offset = 54;
	int infoSize = 40;
	short planes = 1;
	short bpp = 24;
	header[0] = 'B';
	header[1] = 'M';
	memcpy(&header[2], &fileSize, 4);
	memcpy(&header[10], &offset, 4);
	memcpy(&header[14], &infoSize, 4);
	memcpy(&header[18], &width, 4);
	memcpy(&header[22], &height, 4);
	memcpy(&header[26], &planes, 2);
	memcpy(&header[28], &bpp, 2);
	memcpy(&header[34], &dataSize, 4);

	FILE* fp = fopen(filename, "wb");
	if (fp == NULL) {
		return false;
	}
	fwrite(header, 1, 54, fp);

	// 逐行写入：像素顺序交换 R 与 B，并把不足 4 字节的行尾补 0
	std::vector<unsigned char> row(rowSize + padding, 0);
	for (int y = 0; y < height; y++) {
		const unsigned char* src = &pixels[(size_t)y * rowSize];
		for (int x = 0; x < width; x++) {
			row[x * 3 + 0] = src[x * 3 + 2];
			row[x * 3 + 1] = src[x * 3 + 1];
			row[x * 3 + 2] = src[x * 3 + 0];
		}
		fwrite(row.data(), 1, rowSize + padding, fp);
	}
	fclose(fp);

	std::cout << "[自检] 截图已保存：" << filename << "（" << width << "x" << height << "）" << std::endl;
	return true;
}
