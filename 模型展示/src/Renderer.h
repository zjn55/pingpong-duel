#pragma once
// ===========================================================================
// core/Renderer.h —— 渲染层
//
// 职责：着色器 uniform 句柄、纹理加载、网格上传、阴影贴图、平面反射 FBO、截图
// 不认识任何具体物体；物体只通过 SceneNode 的材质字段与这里打交道
// ===========================================================================

#include "Angel.h"
#include "SceneGraph.h"
#include <string>
#include <vector>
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
	GLint isShadow = -1;			// 旧版平面阴影标志：新版已不用（留成 -1，旧代码调用 glUniform1i 是安全空操作）
	GLuint alpha = 0;				// 整体不透明度（半透明辅助体用）
	GLuint texture0 = 0;
	// ---- 阴影贴图 ----
	GLuint lightSpaceMatrix = 0;
	GLuint shadowMap = 0;
	GLuint shadowOn = 0;
	GLuint shadowTexel = 0;
	// ---- 多光源 ----
	GLuint ptCount = 0;
	GLuint ptPos = 0;
	GLuint ptColor = 0;
	// ---- 地面反射 ----
	GLuint reflective = 0;
	GLuint reflectionTex = 0;
	GLuint screenSize = 0;
	// ---- 距离雾 ----
	GLuint fogColor = 0;
	GLuint fogDensity = 0;
};

// 一盏场内的点光源（球馆吊灯）
struct PointLight
{
	glm::vec3 pos;
	glm::vec3 color;
};

extern GLuint program;
extern Uniforms uni;
extern std::vector<PointLight> gPointLights;	// 主光源之外的点光源列表（最多 16 盏）
extern glm::vec3 gFogColor;						// 场景距离雾颜色
extern float gFogDensity;						// 场景距离雾浓度（0 = 关）

// ---- 阴影贴图（正交深度图）----
extern const int SHADOW_SIZE;
extern GLuint shadowFBO;			// 深度 FBO
extern GLuint shadowTex;			// 深度纹理（主程序在 GL_TEXTURE1 上采样）
extern GLuint shadowProgram;		// 深度 pass 专用着色器
extern GLint shadowUniModel;
extern GLint shadowUniLightSpace;
extern glm::mat4 lightSpaceMatrix;	// 光空间矩阵：光正交投影 × 光观察
extern bool reflectingPass;			// true = 正在画镜像场景（跳过 reflective 物体，防止自己采自己）

// 初始化阴影贴图：编译深度着色器、建 2048² 深度 FBO、按场景范围算光空间矩阵
//   center —— const glm::vec3&，场景中心（一般传 (0, 0, 0)）
//   halfX / halfZ —— float，正交投影在 X / Z 方向要覆盖的半边长（米）
void initShadowMap(const glm::vec3& center, float halfX, float halfZ);

// 用深度着色器递归绘制投影体（只有 castShadow == 1 的节点写进深度图）
void drawShadowCaster(const SceneNode* node, const glm::mat4& parentWorld);

// ---- 平面反射（地面倒影）----
extern GLuint reflFBO;				// 彩色 FBO
extern GLuint reflTex;				// 倒影贴图（主程序在 GL_TEXTURE2 上采样）
extern GLuint reflDepth;			// 深度渲染缓冲
extern int reflW;
extern int reflH;

// 需要时重建倒影 FBO（窗口尺寸变化后调用；尺寸没变直接返回）
void ensureReflectionFBO(int w, int h);

// ---- 视锥剔除：视野外的物体整块跳过不画 ----
// setCullFrustum —— 用「投影 × 观察」矩阵（viewProj）反推出相机视锥的 6 个平面，存起来
//                   倒影通道要传倒影相机的 viewProj，主通道传主相机的
// setCullEnabled —— 开关剔除（阴影通道在光空间里画、不吃主相机视锥，进去前先关掉）
// sphereInFrustum —— 世界空间里的包围球是否和视锥相交（完全在外面就返回 false）
void setCullFrustum(const glm::mat4& viewProj);
void setCullEnabled(bool on);
bool sphereInFrustum(const glm::vec3& center, float radius);

// 加载一张贴图（失败返回 0，并打印警告）
GLuint loadTexture(const std::string& path);

// 把网格（位置 + 法向 + 纹理坐标）上传到 GPU，可选挂一张贴图
GpuMesh* uploadMesh(TriMesh* mesh, const std::string& texturePath);

// 由光源位置算出「压扁到 y = 0」的投影矩阵（旧版平面投影阴影，保留给兼容用）
glm::mat4 buildShadowMatrix(const glm::vec3& light);

// 把当前帧缓冲存成 BMP（自检用）
bool saveScreenshotBMP(const char* filename, int width, int height);