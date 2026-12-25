// ===========================================================================
// core/SceneGraph.cpp —— 场景图实现（节点 / 变换 / 递归绘制 / 投影通道）
// ===========================================================================
#include "Angel.h"
#include "SceneGraph.h"
#include "Renderer.h"
#include "TriMesh.h"
#include <vector>

std::vector<SceneNode*> allNodes;
std::vector<TriMesh*> allMeshes;
// ---------------------------------------------------------------------------
// 建节点
// ---------------------------------------------------------------------------
SceneNode* addNode(const std::string& name, SceneNode* parent,
	const glm::vec3& position, const glm::vec3& rotation, const glm::vec3& scale)
{
	SceneNode* node = new SceneNode();
	node->name = name;
	node->position = position;
	node->rotation = rotation;
	node->scale = scale;
	node->parent = parent;
	if (parent != NULL) {
		parent->children.push_back(node);
	}
	allNodes.push_back(node);
	return node;
}

// 建一个带网格的节点
SceneNode* addMeshNode(const std::string& name, SceneNode* parent,
	const glm::vec3& position, const glm::vec3& rotation, const glm::vec3& scale,
	TriMesh* mesh, const std::string& texturePath,
	const glm::vec3& baseColor, float specularStrength, float shininess, int unlit)
{
	SceneNode* node = addNode(name, parent, position, rotation, scale);
	node->mesh = mesh;
	node->gpu = uploadMesh(mesh, texturePath);
	node->baseColor = baseColor;
	node->specularStrength = specularStrength;
	node->shininess = shininess;
	node->unlit = unlit;
	allMeshes.push_back(mesh);
	return node;
}

// ---------------------------------------------------------------------------
// 计算节点的局部变换矩阵：T * Rz * Ry * Rx * S
// ---------------------------------------------------------------------------
glm::mat4 localMatrix(const SceneNode* node)
{
	glm::mat4 m(1.0f);
	m = glm::translate(m, node->position);
	m = glm::rotate(m, glm::radians(node->rotation.z), glm::vec3(0.0f, 0.0f, 1.0f));
	m = glm::rotate(m, glm::radians(node->rotation.y), glm::vec3(0.0f, 1.0f, 0.0f));
	m = glm::rotate(m, glm::radians(node->rotation.x), glm::vec3(1.0f, 0.0f, 0.0f));
	m = glm::scale(m, node->scale);
	return m;
}

// ---------------------------------------------------------------------------
// 绘制一个网格
// ---------------------------------------------------------------------------
void drawMesh(const SceneNode* node, const glm::mat4& modelMatrix)
{
	glm::mat3 normalMatrix(1.0f);
	normalMatrix = glm::mat3(glm::transpose(glm::inverse(modelMatrix)));
	glUniformMatrix3fv(uni.normalMatrix, 1, GL_FALSE, &normalMatrix[0][0]);

	glUniformMatrix4fv(uni.model, 1, GL_FALSE, &modelMatrix[0][0]);
	glUniform3fv(uni.baseColor, 1, &node->baseColor[0]);
	glUniform1f(uni.specularStrength, node->specularStrength);
	glUniform1f(uni.shininess, node->shininess);
	glUniform1i(uni.unlit, node->unlit);
	glUniform1f(uni.alpha, node->alpha);
	// 倒影通道里画镜像场景时不能把 reflective 物体自己也算进去（会自己采自己）
	glUniform1i(uni.reflective, (node->reflective == 1 && !reflectingPass) ? 1 : 0);

	int useTexture = (node->gpu->texture != 0) ? 1 : 0;
	glUniform1i(uni.useTexture, useTexture);
	glUniform1i(uni.useTexAlpha, 0);		// 场景物体一律忽略纹理 alpha，保持原来的不透明表现
	if (useTexture == 1) {
		glActiveTexture(GL_TEXTURE0);
		glBindTexture(GL_TEXTURE_2D, node->gpu->texture);
		glUniform1i(uni.texture0, 0);
	}

	// 封闭实心网格（木偶人的头/四肢/关节球…）：打开背面剔除，背对相机的那半边三角形不画
	// 单面薄片（地胶、墙贴、脸贴片、光圈）cullBack = 0，保持两面都画，避免从背面看穿
	bool cull = (node->cullBack == 1);
	if (cull) {
		glEnable(GL_CULL_FACE);
		glCullFace(GL_BACK);
	}

	glBindVertexArray(node->gpu->vao);
	glDrawArrays(GL_TRIANGLES, 0, node->gpu->vertexCount);
	glBindVertexArray(0);

	if (cull) glDisable(GL_CULL_FACE);
}

// ---------------------------------------------------------------------------
// 递归绘制场景图：把父节点的世界矩阵逐级乘下来
// ---------------------------------------------------------------------------
void drawNode(const SceneNode* node, const glm::mat4& parentWorld)
{
	if (!node->visible) return;
	if (reflectingPass && node->reflective == 1) return;	// 倒影通道跳过亮面地板本身

	glm::mat4 world = parentWorld * localMatrix(node);

	if (node->mesh != NULL) {
		// 视锥剔除：把网格的本地包围球乘到世界空间，完全落在相机视野外就跳过这一块
		// （只跳过这个网格本身，子节点照常递归——子节点可能挂在父节点外面）
		bool inView = true;
		if (node->gpu != NULL && node->gpu->boundRadius > 0.0f) {
			glm::vec3 wc = glm::vec3(world * glm::vec4(node->gpu->boundCenter, 1.0f));
			// 缩放取三个轴向缩放里最大的那个，保证非等比缩放的椭球也不会被误剔
			float sx = glm::length(glm::vec3(world[0]));
			float sy = glm::length(glm::vec3(world[1]));
			float sz = glm::length(glm::vec3(world[2]));
			float s = sx;
			if (sy > s) s = sy;
			if (sz > s) s = sz;
			inView = sphereInFrustum(wc, node->gpu->boundRadius * s);
		}
		if (inView) drawMesh(node, world);
	}
	for (size_t i = 0; i < node->children.size(); i++) {
		drawNode(node->children[i], world);
	}
}

// ---------------------------------------------------------------------------
// 阴影：沿光源方向把物体「压」到 y = 0 平面上的投影矩阵
// 推导：平面 y=0，点光源 L=(lx,ly,lz,1)，投影矩阵 P = (L·n)I - L·n^T
// ---------------------------------------------------------------------------
glm::mat4 buildShadowMatrix(const glm::vec3& light)
{
	float lx = light.x, ly = light.y, lz = light.z;
	glm::mat4 s(0.0f);
	// 注意 glm 的下标是 s[列][行]，这里把上面推导出的行主序矩阵按列填进去
	s[0][0] = ly;	s[1][0] = -lx;	// 第 0 行：x' = ly*x - lx*y
	s[1][2] = -lz;	s[2][2] = ly;	// 第 2 行：z' = ly*z - lz*y
	s[1][3] = -1.0f;	s[3][3] = ly;	// 第 3 行：w' = ly - y（到光源的垂直距离）
	// 再抬高 2 毫米，避免阴影和地面发生深度冲突（z-fighting）
	return glm::translate(glm::mat4(1.0f), glm::vec3(0.0f, 0.002f, 0.0f)) * s;
}

// ---------------------------------------------------------------------------
// 递归绘制阴影：只画 castShadow == 1 的节点
// ---------------------------------------------------------------------------
void drawShadowNode(const SceneNode* node, const glm::mat4& parentWorld)
{
	if (!node->visible) return;

	glm::mat4 world = parentWorld * localMatrix(node);

	if (node->mesh != NULL && node->castShadow == 1) {
		drawMesh(node, world);
	}
	for (size_t i = 0; i < node->children.size(); i++) {
		drawShadowNode(node->children[i], world);
	}
}

// ---------------------------------------------------------------------------
// 把某个节点的世界矩阵算出来（沿着 parent 链往上乘）
// 参数：node —— SceneNode*，任意节点
// 返回值：glm::mat4，该节点在世界上所处的完整变换
// 用途：算球拍真实世界坐标时直接复用渲染用的同一套矩阵，保证「看到哪就打到哪」
// ---------------------------------------------------------------------------
glm::mat4 worldMatrix(SceneNode* node)
{
	if (node == NULL) {
		return glm::mat4(1.0f);
	}

	std::vector<SceneNode*> chain;
	SceneNode* p = node;
	while (p != NULL) {
		chain.push_back(p);
		p = p->parent;
	}

	glm::mat4 m(1.0f);
	for (int i = (int)chain.size() - 1; i >= 0; i--) {
		m = m * localMatrix(chain[i]);
	}
	return m;
}
