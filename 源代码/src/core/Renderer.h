#pragma once
// ===========================================================================
// core/Renderer.h —— 渲染层
//
// 职责：着色器 uniform 句柄、纹理加载、网格上传、阴影矩阵、截图
// 不认识任何具体物体；物体只通过 SceneNode 的材质字段与这里打交道
// ===========================================================================

#include "Angel.h"
#include "SceneGraph.h"
#include <string>
#include <glm/glm.hpp>

// ---------------------------------------------------------------------------
// 着色器里的 uniform 位置（初始化时一次性查好）
// ---------------------------------------------------------------------------
struct Uniforms
{
	GLuint model = 0;
	GLuint view = 0;
	GLuint projection = 0;
	GLuint normalMatrix = 0;
	GLuint eyePosition = 0;
	GLuint lightPos = 0;
	GLuint lightColor = 0;
	GLuint ambientColor = 0;
	GLuint lightConstant = 0;
	GLuint lightLinear = 0;
	GLuint lightQuadratic = 0;
	GLuint baseColor = 0;
	GLuint specularStrength = 0;
	GLuint shininess = 0;
	GLuint useTexture = 0;
	GLuint useTexAlpha = 0;			// 1 = 用纹理自带 alpha（画不透明彩色字用）
	GLuint unlit = 0;
	GLuint alpha = 0;				// 整体不透明度（半透明辅助体用）
	GLuint isShadow = 0;
	GLuint texture0 = 0;
};

extern GLuint program;
extern Uniforms uni;

// 加载一张贴图（失败返回 0，并打印警告）
GLuint loadTexture(const std::string& path);

// 把网格（位置 + 法向 + 纹理坐标）上传到 GPU，可选挂一张贴图
GpuMesh* uploadMesh(TriMesh* mesh, const std::string& texturePath);

// 由光源位置算出「压扁到 y = 0」的投影矩阵
glm::mat4 buildShadowMatrix(const glm::vec3& light);

// 把当前帧缓冲存成 BMP（自检用）
bool saveScreenshotBMP(const char* filename, int width, int height);