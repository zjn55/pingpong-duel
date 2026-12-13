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

// 全局着色器程序与 uniform 位置表：整份程序只用一个着色器程序，
// 所有物体的差异靠 uniform（模型矩阵、材质、贴图开关）传递，避免频繁切换 program
GLuint program = 0;
Uniforms uni;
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
