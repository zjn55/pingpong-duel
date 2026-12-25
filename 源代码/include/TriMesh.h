#ifndef _TRI_MESH_H_
#define _TRI_MESH_H_

#include "Angel.h"

#include <fstream>
#include <sstream>
#include <iostream>
#include <vector>
#include <string>
#include <float.h>

// 三角面片中的顶点序列
typedef struct vIndex {
	unsigned int x, y, z;
	vIndex(int ix, int iy, int iz) : x(ix), y(iy), z(iz) {}
} vec3i;

// 放样截面：给「沿轴逐层变化」的自定义曲面网格用。
//   center —— 该层截面中心（沿放样轴的坐标生效）
//   halfA / halfB —— 截面内两个半轴（LoftY: X/Z；LoftZ: X/Y）
//   power —— 超椭圆指数（2 = 椭圆，2.2~2.8 = 略带方圆感，适合衣身/鞋底）
struct LoftSection {
	glm::vec3 center;
	float halfA, halfB, power;
	LoftSection() : center(0.0f), halfA(0.0f), halfB(0.0f), power(2.0f) {}
	LoftSection(const glm::vec3& c, float a, float b, float p = 2.0f)
		: center(c), halfA(a), halfB(b), power(p) {}
};

class TriMesh
{
public:
	TriMesh();
	~TriMesh();

	std::vector<glm::vec3> getVertexPositions();
	std::vector<glm::vec3> getVertexColors();
	std::vector<glm::vec3> getVertexNormals();
	std::vector<glm::vec2> getVertexTextures();

	std::vector<vec3i> getFaces();
	std::vector<glm::vec3> getPoints();
	std::vector<glm::vec3> getColors();
	std::vector<glm::vec3> getNormals();
	std::vector<glm::vec2> getTextures();

	void computeTriangleNormals();
	void computeVertexNormals();

	// 获取和设置物体的旋转平移变化
	glm::vec3 getTranslation();
	glm::vec3 getRotation();
	glm::vec3 getScale();
	glm::mat4 getModelMatrix();


	void setTranslation(glm::vec3 translation);
	void setRotation(glm::vec3 rotation);
	void setScale(glm::vec3 scale);

	void setNormalize(bool do_norm);
	bool getNormalize();
	float getDiagonalLength();

	// 设置物体旋转位移动画的参数
	void setTranslateTheta(float x, float y, float z);
	void setRotateTheta(float x, float y, float z);
	void setScaleTheta(float x, float y, float z);

	// 根据theta变量更新空间变化数值
	void updateScale();
	void updateRotate();
	void updateTranslate();
	void updateTransform();


	// 设置物体材质
	glm::vec4 getAmbient();
	glm::vec4 getDiffuse();
	glm::vec4 getSpecular();
	float getShininess();

	void setAmbient(glm::vec4 _ambient );
	void setDiffuse(glm::vec4 _diffuse);
	void setSpecular(glm::vec4 _specular);
	void setShininess(float _shininess);

	// 这里添加各种形状的、模型的读取顶点的函数
	void generateCube();
	void generateTriangle(glm::vec3 color);
	void generateSquare(glm::vec3 color);

	void generateCylinder(int num_division, float radius, float height);
	void generateDisk(int num_division, float radius);

	// 生成一个平躺在 XY 平面（法线 +Z）上的圆环带：外半径 outer、内半径 inner
	// 用途：新手教程里给停住的球套一圈红色光圈（节点绕 X 转 -90 度就变成水平的光环）
	void generateRing(int num_division, float inner, float outer);
	void generateCone(int num_division, float radius, float height);

	// 生成球体（半径、经线数、纬线数）
	void generateSphere(float radius, int slices, int stacks);

	// 生成自定义放样网格：截面沿 Y 轴 / Z 轴排列，截面形状为可调超椭圆。
	// 用途：人物躯干、四肢、头发、鞋等曲面造型，不再依赖球/椭球拼装。
	void generateLoftY(const std::vector<LoftSection>& sections, int slices, bool capStart, bool capEnd);
	void generateLoftZ(const std::vector<LoftSection>& sections, int slices, bool capStart, bool capEnd);

	// 生成球面贴片：一块贴在半径 R 的球面上、朝 -Z 的小圆片（脸）
	// 顶点就落在球面上（不平面化），所以贴在头上不会翘边；
	// UV 按「内切圆」铺开，正好和 generateDisk 的约定一致。
	void generateFaceCap(float R, float capR, int div);

	void readOff(const std::string& filename);
	void readObj(const std::string& filename);

	// ---- 通用模型加载通道：Wavefront OBJ + MTL ----
	// 读入一个 OBJ（v/vt/vn/f/mtllib/usemtl），按材质拆成若干组，
	// 每组一个独立 TriMesh + Kd 颜色 / Ks 高光 / Ns 指数；材质名以 glow 开头视为自发光。
	struct ObjGroup {
		std::string material;
		glm::vec3   color;
		float       specular;
		float       shininess;
		int         unlit;
		TriMesh*    mesh;			// 归调用方所有（addMeshNode 会登记释放）
	};
	static bool loadObjGroups(const std::string& filename, std::vector<ObjGroup>& out);

	// 将读取的顶点根据三角面片上的顶点下标逐个加入
	// 要传递给GPU的points等容器内
	void storeFacesPoints();

	// 清除数据
	void cleanData();

protected:
	std::vector<glm::vec3> vertex_positions;	// 顶点坐标
	std::vector<glm::vec3> vertex_colors;	// 顶点颜色
	std::vector<glm::vec3> vertex_normals;	// 顶点法向量
	std::vector<glm::vec2> vertex_textures;	// 顶点纹理坐标，注意是vec2

	std::vector<vec3i> faces;	// 三角面片上每个顶点对应的顶点坐标的下标
	std::vector<vec3i> normal_index;	// 每个三角面片的顶点对应的顶点法向量的下标
	std::vector<vec3i> color_index;		// 每个三角面片的顶点对应的顶点颜色的下标
	std::vector<vec3i> texture_index;	// 每个三角面片的顶点对应纹理坐标的下标

	std::vector<glm::vec3> face_normals;	// 每个三角面片的法向量

	std::vector<glm::vec3> points;	// 传入着色器的绘制点
	std::vector<glm::vec3> colors;	// 传入着色器的颜色
	std::vector<glm::vec3> normals;	// 传入着色器的法向量
	std::vector<glm::vec2> textures;	// 传入着色器的纹理坐标，注意是vec2

	bool do_normalize_size;        // 是否将物体大小归一化
	float diagonal_length;      // 物体包围盒对角线长度，作为物体归一化系数
	glm::vec3 up_corner;				// 物体包围盒的上对角顶点
	glm::vec3 down_corner;           // 物体包围盒的下对角顶点
	glm::vec3 center;                // 物体的包围盒中心

	glm::vec3 translation;			// 物体的平移参数
	glm::vec3 rotation;				// 物体的旋转参数
	glm::vec3 scale;					// 物体的缩放参数

	glm::vec4 ambient;				// 环境光
	glm::vec4 diffuse;				// 漫反射
	glm::vec4 specular;				// 镜面反射
	float shininess;			// 高光系数

};


class Light: public TriMesh {
public:
	// 把实验3.2的阴影投影矩阵也加到Light类中
	glm::mat4 getShadowProjectionMatrix();

	// 设置衰减系数的参数
	// https://learnopengl-cn.readthedocs.io/zh/latest/02%20Lighting/05%20Light%20casters/

	void setAttenuation(float _constant, float _linear, float _quadratic);

	float getConstant();
	float getLinear();
	float getQuadratic();

protected:
	// 光源衰减系数的三个参数
    float constant; // 常数项
    float linear;	// 一次项
    float quadratic;// 二次项
};

#endif