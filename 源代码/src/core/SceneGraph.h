#pragma once
// ===========================================================================
// core/SceneGraph.h —— 场景图（层级建模的核心）
//
// 职责：只关心「节点树 + 变换 + 递归绘制」这三件事，不认识球桌、小人、比分牌
// 对外接口：
//   addNode()        造一个空节点（可带位置/旋转/缩放）
//   addMeshNode()    造一个带网格（可带贴图）的节点
//   localMatrix()    节点的局部矩阵 T·Rz·Ry·Rx·S
//   worldMatrix()    沿父链累乘得到世界矩阵
//   drawNode()       递归绘制（含阴影通道）
//   drawShadowNode() 递归绘制投影（压扁到地面的那一次）
// ===========================================================================

#include "Angel.h"
#include <string>
#include <vector>
#include <glm/glm.hpp>

class TriMesh;

// ---------------------------------------------------------------------------
// 一个网格在 GPU 上的资源
// ---------------------------------------------------------------------------
struct GpuMesh
{
	GLuint vao = 0;
	GLuint vbo = 0;				// 位置 + 法向 + 纹理坐标共用一个 VBO
	GLuint texture = 0;			// 0 表示这个网格没有贴图
	int vertexCount = 0;
	// 网格在「本地坐标」里的包围球（上传时按顶点算一次）
	// 视锥剔除用：每帧把球心乘上节点的世界矩阵，和相机视锥的 6 个面比较
	glm::vec3 boundCenter = glm::vec3(0.0f);
	float boundRadius = 0.0f;
};

// ---------------------------------------------------------------------------
// 场景图节点
// ---------------------------------------------------------------------------
struct SceneNode
{
	std::string name;

	glm::vec3 position = glm::vec3(0.0f);
	glm::vec3 rotation = glm::vec3(0.0f);		// 单位：度（x 绕 X，y 绕 Y，z 绕 Z）
	glm::vec3 scale = glm::vec3(1.0f);

	TriMesh* mesh = NULL;		// CPU 侧网格（可以为空：纯变换节点）
	GpuMesh* gpu = NULL;		// GPU 侧资源

	glm::vec3 baseColor = glm::vec3(0.8f);		// 物体本色（没有贴图时就是最终颜色）
	float specularStrength = 0.2f;				// Phong 高光强度
	float shininess = 16.0f;					// Phong 高光指数
	int unlit = 0;								// 1 = 自发光，不参与光照（灯泡、数码管）
	float alpha = 1.0f;							// 不透明度：1 = 不透明，<1 用于半透明辅助体
	int castShadow = 1;							// 1 = 参与阴影贴图（投影）
	int reflective = 0;							// 1 = 采样倒影贴图（紫色地胶这类亮面地板）
	int visible = 1;							// 0 = 整棵子树不画（场下观战的小人平时藏起来）
	// 1 = 这个网格是封闭实心体（球、椭球、木偶人的身体部件）：
	//     打开背面剔除，背对相机的那一半三角形直接不画；单面薄片（地胶、旗帜、脸贴片）必须留 0
	int cullBack = 0;

	SceneNode* parent = NULL;
	std::vector<SceneNode*> children;
};

// 全场节点 / 网格登记表（用于统一释放）
extern std::vector<SceneNode*> allNodes;
extern std::vector<TriMesh*> allMeshes;

SceneNode* addNode(const std::string& name, SceneNode* parent,
	const glm::vec3& position, const glm::vec3& rotation, const glm::vec3& scale);

SceneNode* addMeshNode(const std::string& name, SceneNode* parent,
	const glm::vec3& position, const glm::vec3& rotation, const glm::vec3& scale,
	TriMesh* mesh, const std::string& texturePath,
	const glm::vec3& baseColor, float specularStrength, float shininess, int unlit);

glm::mat4 localMatrix(const SceneNode* node);

// 沿 parent 链累乘出世界矩阵（不给 parentWorld 时从单位矩阵开始）
glm::mat4 worldMatrix(SceneNode* node);

void drawNode(const SceneNode* node, const glm::mat4& parentWorld);

// 地面投影通道：把节点按 shadowMatrix 压到 y = 0 的平面上再画一遍
void drawShadowNode(const SceneNode* node, const glm::mat4& parentWorld);

void deleteScene(SceneNode* node);