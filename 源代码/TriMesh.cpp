#include "TriMesh.h"
#include <map>
#include <cstdlib>

// 一些基础颜色
const glm::vec3 basic_colors[8] = {
	glm::vec3(1.0, 1.0, 1.0), // White
	glm::vec3(1.0, 1.0, 0.0), // Yellow
	glm::vec3(0.0, 1.0, 0.0), // Green
	glm::vec3(0.0, 1.0, 1.0), // Cyan
	glm::vec3(1.0, 0.0, 1.0), // Magenta
	glm::vec3(1.0, 0.0, 0.0), // Red
	glm::vec3(0.0, 0.0, 0.0), // Black
	glm::vec3(0.0, 0.0, 1.0)	 // Blue
};

// 立方体的各个点
const glm::vec3 cube_vertices[8] = {
	glm::vec3(-0.5, -0.5, -0.5),
	glm::vec3(0.5, -0.5, -0.5),
	glm::vec3(-0.5, 0.5, -0.5),
	glm::vec3(0.5, 0.5, -0.5),
	glm::vec3(-0.5, -0.5, 0.5),
	glm::vec3(0.5, -0.5, 0.5),
	glm::vec3(-0.5, 0.5, 0.5),
	glm::vec3(0.5, 0.5, 0.5)};

// 三角形的点
const glm::vec3 triangle_vertices[3] = {
	glm::vec3(-0.5, -0.5, 0.0),
	glm::vec3(0.5, -0.5, 0.0),
	glm::vec3(0.0, 0.5, 0.0)};

// 正方形平面
const glm::vec3 square_vertices[4] = {
	glm::vec3(-0.5, -0.5, 0.0),
	glm::vec3(0.5, -0.5, 0.0),
	glm::vec3(0.5, 0.5, 0.0),
	glm::vec3(-0.5, 0.5, 0.0),
};

TriMesh::TriMesh()
{
	do_normalize_size = false;	// 默认不归一化，保持程序里给出的真实尺寸
	diagonal_length = 1.0;
	// 这三个成员必须显式初始化，否则是随机值，会把模型放大/缩小到不可预期的大小
	translation = glm::vec3(0.0f);
	rotation = glm::vec3(0.0f);
	scale = glm::vec3(1.0f);
}

TriMesh::~TriMesh()
{
}

std::vector<glm::vec3> TriMesh::getVertexPositions()
{
	return vertex_positions;
}

std::vector<glm::vec3> TriMesh::getVertexColors()
{
	return vertex_colors;
}

std::vector<glm::vec3> TriMesh::getVertexNormals()
{
	return vertex_normals;
}

std::vector<glm::vec2> TriMesh::getVertexTextures()
{
	return vertex_textures;
}

std::vector<vec3i> TriMesh::getFaces()
{
	return faces;
}

std::vector<glm::vec3> TriMesh::getPoints()
{
	return points;
}

std::vector<glm::vec3> TriMesh::getColors()
{
	return colors;
}

std::vector<glm::vec3> TriMesh::getNormals()
{
	return normals;
}

std::vector<glm::vec2> TriMesh::getTextures()
{
	return textures;
}

void TriMesh::computeTriangleNormals()
{
	face_normals.resize(faces.size());
	for (size_t i = 0; i < faces.size(); i++)
	{
		auto &face = faces[i];
		glm::vec3 v01 = vertex_positions[face.y] - vertex_positions[face.x];
		glm::vec3 v02 = vertex_positions[face.z] - vertex_positions[face.x];
		face_normals[i] = normalize(cross(v01, v02));
	}
}

void TriMesh::computeVertexNormals()
{
	// 计算面片的法向量
	if (face_normals.size() == 0 && faces.size() > 0)
	{
		computeTriangleNormals();
	}
	// 初始化法向量为0
	vertex_normals.resize(vertex_positions.size(), glm::vec3(0, 0, 0));
	for (size_t i = 0; i < faces.size(); i++)
	{
		auto &face = faces[i];
		vertex_normals[face.x] += face_normals[i];
		vertex_normals[face.y] += face_normals[i];
		vertex_normals[face.z] += face_normals[i];
	}
	for (size_t i = 0; i < vertex_normals.size(); i++)
	{
		vertex_normals[i] = normalize(vertex_normals[i]);
	}
	// 球心在原点的球法向量为坐标
	// for (int i = 0; i < vertex_positions.size(); i++)
	// 	vertex_normals.push_back(vertex_positions[i] - vec3(0.0, 0.0, 0.0));
}

void TriMesh::setNormalize(bool do_norm) { do_normalize_size = do_norm; }
bool TriMesh::getNormalize() { return do_normalize_size; }
float TriMesh::getDiagonalLength() { return diagonal_length; }

glm::vec3 TriMesh::getTranslation()
{
	return translation;
}

glm::vec3 TriMesh::getRotation()
{
	return rotation;
}

glm::vec3 TriMesh::getScale()
{
	return scale;
}

glm::mat4 TriMesh::getModelMatrix()
{
	glm::mat4 model = glm::mat4(1.0f);
	glm::vec3 trans = getTranslation();
	model = glm::translate(model, getTranslation());
	model = glm::rotate(model, glm::radians(getRotation()[2]), glm::vec3(0.0, 0.0, 1.0));
	model = glm::rotate(model, glm::radians(getRotation()[1]), glm::vec3(0.0, 1.0, 0.0));
	model = glm::rotate(model, glm::radians(getRotation()[0]), glm::vec3(1.0, 0.0, 0.0));
	model = glm::scale(model, getScale());
	return model;
}

void TriMesh::setTranslation(glm::vec3 translation)
{
	this->translation = translation;
}

void TriMesh::setRotation(glm::vec3 rotation)
{
	this->rotation = rotation;
}

void TriMesh::setScale(glm::vec3 scale)
{
	this->scale = scale;
}

glm::vec4 TriMesh::getAmbient() { return ambient; };
glm::vec4 TriMesh::getDiffuse() { return diffuse; };
glm::vec4 TriMesh::getSpecular() { return specular; };
float TriMesh::getShininess() { return shininess; };

void TriMesh::setAmbient(glm::vec4 _ambient) { ambient = _ambient; };
void TriMesh::setDiffuse(glm::vec4 _diffuse) { diffuse = _diffuse; };
void TriMesh::setSpecular(glm::vec4 _specular) { specular = _specular; };
void TriMesh::setShininess(float _shininess) { shininess = _shininess; };

void TriMesh::cleanData()
{
	vertex_positions.clear();
	vertex_colors.clear();
	vertex_normals.clear();
	vertex_textures.clear();

	faces.clear();
	normal_index.clear();
	color_index.clear();
	texture_index.clear();

	face_normals.clear();


	points.clear();
	colors.clear();
	normals.clear();
	textures.clear();
}

void TriMesh::storeFacesPoints()
{
	// 将读取的顶点根据三角面片上的顶点下标逐个加入
	// 要传递给GPU的points等容器内

	// 看是否归一化物体大小，是的话，这里将物体顶点缩放到对角线长度为1的包围盒内
	if (do_normalize_size) {
		// 记录物体包围盒大小，可以用于大小的归一化
		// 先获得包围盒的对角顶点
		float max_x = -FLT_MAX;
		float max_y = -FLT_MAX;
		float max_z = -FLT_MAX;
		float min_x = FLT_MAX;
		float min_y = FLT_MAX;
		float min_z = FLT_MAX;
		for (int i = 0; i < vertex_positions.size(); i++) {
			auto &position = vertex_positions[i];
			if (position.x > max_x ) max_x = position.x;
			if (position.y > max_y ) max_y = position.y;
			if (position.z > max_z ) max_z = position.z;
			if (position.x < min_x ) min_x = position.x;
			if (position.y < min_y ) min_y = position.y;
			if (position.z < min_z ) min_z = position.z;
		}
		up_corner = glm::vec3(max_x, max_y, max_z);
		down_corner = glm::vec3(min_x, min_y, min_z);
		center = glm::vec3((min_x+max_x)/2.0, (min_y+max_y)/2.0, (min_z+max_z)/2.0);

		diagonal_length = length( up_corner - down_corner );

		for (int i = 0; i < vertex_positions.size(); i++) {
			vertex_positions[i] = (vertex_positions[i] - center) / diagonal_length;
		}
	}

	// 计算法向量
	if (vertex_normals.size() == 0)
		computeVertexNormals();

	// 根据每个三角面片的顶点下标存储要传入 GPU 的数据
	for (size_t i = 0; i < faces.size(); i++)
	{
		// 取出当前三角面片在各类数据上的下标
		const vec3i& f  = faces[i];          // 顶点坐标下标
		const vec3i& ci = color_index[i];     // 顶点颜色下标
		const vec3i& ni = normal_index[i];   // 顶点法向量下标
		const vec3i& ti = texture_index[i];  // 顶点纹理坐标下标

		// 坐标：按面顶点下标依次取出三个顶点坐标
		points.push_back(vertex_positions[f.x]);
		points.push_back(vertex_positions[f.y]);
		points.push_back(vertex_positions[f.z]);

		// 颜色：按颜色下标依次取出三个顶点颜色
		colors.push_back(vertex_colors[ci.x]);
		colors.push_back(vertex_colors[ci.y]);
		colors.push_back(vertex_colors[ci.z]);

		// 法向量：按法线下标依次取出三个顶点法向量
		normals.push_back(vertex_normals[ni.x]);
		normals.push_back(vertex_normals[ni.y]);
		normals.push_back(vertex_normals[ni.z]);

		// 纹理：按纹理坐标下标依次取出三个顶点的 UV
		textures.push_back(vertex_textures[ti.x]);
		textures.push_back(vertex_textures[ti.y]);
		textures.push_back(vertex_textures[ti.z]);
	}
}

// 立方体生成12个三角形的顶点索引
void TriMesh::generateCube()
{
	// 创建顶点前要先把那些vector清空
	cleanData();

	for (int i = 0; i < 8; i++)
	{
		vertex_positions.push_back(cube_vertices[i]);
		vertex_colors.push_back(basic_colors[i]);
	}

	// 每个三角面片的顶点下标
	faces.push_back(vec3i(0, 1, 3));
	faces.push_back(vec3i(0, 3, 2));
	faces.push_back(vec3i(1, 4, 5));
	faces.push_back(vec3i(1, 0, 4));
	faces.push_back(vec3i(4, 0, 2));
	faces.push_back(vec3i(4, 2, 6));
	faces.push_back(vec3i(5, 6, 4));
	faces.push_back(vec3i(5, 7, 6));
	faces.push_back(vec3i(2, 6, 7));
	faces.push_back(vec3i(2, 7, 3));
	faces.push_back(vec3i(1, 5, 7));
	faces.push_back(vec3i(1, 7, 3));

	// 顶点纹理坐标，这里是每个面都用一个正方形图片的情况
	vertex_textures.push_back(glm::vec2(0, 0));
	vertex_textures.push_back(glm::vec2(1, 0));
	vertex_textures.push_back(glm::vec2(0, 1));
	vertex_textures.push_back(glm::vec2(1, 1));
	vertex_textures.push_back(glm::vec2(0, 0));
	vertex_textures.push_back(glm::vec2(1, 0));
	vertex_textures.push_back(glm::vec2(0, 1));
	vertex_textures.push_back(glm::vec2(1, 1));

	normal_index = faces;
	color_index = faces;
	texture_index = faces;

	storeFacesPoints();
}

void TriMesh::generateTriangle(glm::vec3 color)
{
	// 创建顶点前要先把那些vector清空
	cleanData();

	for (int i = 0; i < 3; i++)
	{
		vertex_positions.push_back(triangle_vertices[i]);
		vertex_colors.push_back(color);
	}

	// 每个三角面片的顶点下标
	faces.push_back(vec3i(0, 1, 2));

	// 顶点纹理坐标
	vertex_textures.push_back(glm::vec2(0, 0));
	vertex_textures.push_back(glm::vec2(1, 0));
	vertex_textures.push_back(glm::vec2(0.5, 1));

	normal_index = faces;
	color_index = faces;
	texture_index = faces;

	storeFacesPoints();
}

void TriMesh::generateSquare(glm::vec3 color)
{
	// 创建顶点前要先把那些vector清空
	cleanData();

	for (int i = 0; i < 4; i++)
	{
		vertex_positions.push_back(square_vertices[i]);
		vertex_colors.push_back(color);
	}

	// 每个三角面片的顶点下标
	faces.push_back(vec3i(0, 1, 2));
	faces.push_back(vec3i(0, 2, 3));

	// 顶点纹理坐标
	vertex_textures.push_back(glm::vec2(0, 0));
	vertex_textures.push_back(glm::vec2(1, 0));
	vertex_textures.push_back(glm::vec2(1, 1));
	vertex_textures.push_back(glm::vec2(0, 1));

	normal_index = faces;
	color_index = faces;
	texture_index = faces;

	storeFacesPoints();
}

void TriMesh::generateCylinder(int num_division, float radius, float height)
{

	cleanData();

	int num_samples = num_division;
	float step = 2 * M_PI / num_samples; // 每个切片的弧度

	// 按cos和sin生成x，y坐标，z为负，即得到下表面顶点坐标
	// 顶点， 纹理
	float z = -height;
	for (int i = 0; i < num_samples; i++)
	{
		float r_r_r = i * step;
		float x = radius * cos(r_r_r);
		float y = radius * sin(r_r_r);
		// 添加顶点坐标
		vertex_positions.push_back(glm::vec3(x, y, z));
		vertex_normals.push_back( normalize(glm::vec3(x, y, 0)));
		// 这里颜色和法向量一样
		vertex_colors.push_back( normalize(glm::vec3(x, y, 0)));
	}

	// 按cos和sin生成x，y坐标，z为正，即得到上表面顶点坐标
	z = height;
	for (int i = 0; i < num_samples; i++)
	{
		float r_r_r = i * step;
		float x = radius * cos(r_r_r);
		float y = radius * sin(r_r_r);
		vertex_positions.push_back(glm::vec3(x, y, z));
		vertex_normals.push_back( normalize(glm::vec3(x, y, 0)));
		vertex_colors.push_back( normalize(glm::vec3(x, y, 0)));
	}

	// 面片生成三角面片，每个矩形由两个三角形面片构成
	for (int i = 0; i < num_samples; i++)
	{
		// 面片1
		faces.push_back(vec3i(i, (i + 1) % num_samples, (i) + num_samples));
		// 面片2
		faces.push_back(vec3i((i) + num_samples, (i + 1) % num_samples, (i + num_samples + 1) % (num_samples) + num_samples));

		// 面片1对应的顶点的纹理坐标
		vertex_textures.push_back(glm::vec2(1.0 * i / num_samples, 0.0));
		vertex_textures.push_back(glm::vec2(1.0 * (i+1) / num_samples, 0.0));
		vertex_textures.push_back(glm::vec2(1.0 * i / num_samples, 1.0));
		// 对应的三角面片的纹理坐标的下标
		texture_index.push_back( vec3i( 6*i, 6*i+1, 6*i+2 ) );

		// 面片2对应的顶点的纹理坐标
		vertex_textures.push_back(glm::vec2(1.0 * i / num_samples, 1.0));
		vertex_textures.push_back(glm::vec2(1.0 * (i+1) / num_samples, 0.0));
		vertex_textures.push_back(glm::vec2(1.0 * (i+1) / num_samples, 1.0));
		// 对应的三角面片的纹理坐标的下标
		texture_index.push_back( vec3i( 6*i+3, 6*i+4, 6*i+5 ) );
	}

	// 三角面片的每个顶点的法向量的下标，这里和顶点坐标的下标 faces是一致的，所以我们用faces就行
	normal_index = faces;
	// 三角面片的每个顶点的颜色的下标
	color_index = faces;

	storeFacesPoints();
}

void TriMesh::generateDisk(int num_division, float radius)
{
	cleanData();
	
	int num_samples = num_division;
	float step = 2 * M_PI / num_samples; // 每个切片的弧度

	// 按cos和sin生成x，y坐标，z为负，即得到下表面顶点坐标
	float z = 0;
	for (int i = 0; i < num_samples; i++)
	{
		float r_r_r = i * step;
		float x = radius * cos(r_r_r);
		float y = radius * sin(r_r_r);
		vertex_positions.push_back(glm::vec3(x, y, z));
		vertex_normals.push_back(glm::vec3(0, 0, 1));
		// 这里采用法线来生成颜色，可以自定义自己的颜色生成方式
		vertex_colors.push_back(glm::vec3(0, 0, 1));
	}
	// 中心点
	vertex_positions.push_back(glm::vec3(0, 0, 0));
	vertex_normals.push_back(glm::vec3(0, 0, 1));
	vertex_colors.push_back(glm::vec3(0, 0, 1));

	// 生成三角面片，每个矩形由两个三角形面片构成
	for (int i = 0; i < num_samples; i++)
	{
		// 面片1
		faces.push_back(vec3i(i, (i + 1) % num_samples, num_samples));

		// 将0-360度映射到UV坐标的0-1
		for (int j = 0; j < 2; j++)
		{
			float r_r_r = (i + j) * step;
			float x = cos(r_r_r) / 2.0 + 0.5;
			float y = sin(r_r_r) / 2.0 + 0.5;
			// 纹理坐标
			vertex_textures.push_back(glm::vec2(x, y));
		}
		// 纹理坐标 中心
		vertex_textures.push_back(glm::vec2(0.5, 0.5));

		// 对应的三角面片的每个顶点的纹理坐标的下标
		texture_index.push_back(vec3i(3 * i, 3 * i + 1, 3 * i + 2));
	}

	// 三角面片的每个顶点的法向量的下标，这里和顶点坐标的下标 faces是一致的，所以我们用faces就行
	normal_index = faces;
	// 三角面片的每个顶点的颜色的下标
	color_index = faces;

	
	storeFacesPoints();
}

// ---------------------------------------------------------------------------
// 圆环带：外半径 outer、内半径 inner，平躺在 XY 平面，法线朝 +Z
// 每段环带拆成两个三角形（四个顶点：内起、外起、外终、内终），
// 不用索引导向的公共顶点——环带用得少，展开写最不容易出错。
// 参数：num_division 一圈切几段（越大越圆），inner 内半径，outer 外半径
// ---------------------------------------------------------------------------
void TriMesh::generateRing(int num_division, float inner, float outer)
{
	cleanData();

	int n = (num_division < 8) ? 8 : num_division;
	float step = 2.0f * (float)M_PI / (float)n;

	for (int i = 0; i < n; ++i)
	{
		float a0 = i * step;
		float a1 = (i + 1) * step;

		float ang[4] = { a0, a0, a1, a1 };
		float rad[4] = { inner, outer, outer, inner };

		int base = (int)vertex_positions.size();
		for (int k = 0; k < 4; ++k)
		{
			float x = rad[k] * cosf(ang[k]);
			float y = rad[k] * sinf(ang[k]);
			vertex_positions.push_back(glm::vec3(x, y, 0.0f));
			vertex_normals.push_back(glm::vec3(0.0f, 0.0f, 1.0f));
			vertex_colors.push_back(glm::vec3(1.0f, 1.0f, 1.0f));
			// UV 按外接正方形铺开，贴图（如果有）正好是一整圈
			vertex_textures.push_back(glm::vec2(0.5f + 0.5f * x / outer, 0.5f + 0.5f * y / outer));
		}

		faces.push_back(vec3i(base, base + 1, base + 2));
		faces.push_back(vec3i(base, base + 2, base + 3));
	}

	normal_index = faces;
	color_index = faces;
	texture_index = faces;

	storeFacesPoints();
}

void TriMesh::generateCone(int num_division, float radius, float height)
{
	cleanData();

	int num_samples = num_division;

	float step = 2 * M_PI / num_samples;

	float z = 0;
	for (int i = 0; i < num_samples; i++)
	{
		float r_r_r = i * step;
		float x = radius * cos(r_r_r);
		float y = radius * sin(r_r_r);

		vertex_positions.push_back(glm::vec3(x, y, z));
		// 圆锥侧面的真实法向：沿母线向外上方，z 分量为 radius / height
		float nx = x / radius;
		float ny = y / radius;
		vertex_normals.push_back(glm::normalize(glm::vec3(nx, ny, radius / height)));
		vertex_colors.push_back(glm::vec3(1.0f));
	}

	vertex_positions.push_back(glm::vec3(0, 0, height));
	vertex_normals.push_back(glm::vec3(0, 0, 1));
	vertex_colors.push_back(glm::vec3(0, 0, 1));

	for (int i = 0; i < (num_samples); i++)
	{
		// 三角面片
		faces.push_back( vec3i( num_samples, (i) % (num_samples), (i + 1) % (num_samples) ) );
		// 该面片每个顶点的纹理坐标
		vertex_textures.push_back(glm::vec2(0.5, 1-0));
		vertex_textures.push_back(glm::vec2( 1.0 * (i) / num_samples , 1-1));
		vertex_textures.push_back(glm::vec2( 1.0 * (i + 1) / num_samples , 1-1));
		// 该三角面片的每个顶点的纹理坐标的下标
		texture_index.push_back(vec3i( 3*i, 3*i+1, 3*i+2 ));
	}


	// 三角面片的每个顶点的法向量的下标，这里和顶点坐标的下标 faces是一致的，所以我们用faces就行
	normal_index = faces;
	// 三角面片的每个顶点的颜色的下标
	color_index = faces;

	storeFacesPoints();
}

void TriMesh::generateSphere(float radius, int slices, int stacks)
{
	cleanData();

	if (slices < 3) slices = 3;
	if (stacks < 2) stacks = 2;

	// 顶点：第 i 层（i = 0..stacks，phi 从北极 0 到南极 PI），第 j 列（j = 0..slices）
	for (int i = 0; i <= stacks; i++) {
		float phi = (float)M_PI * (float)i / (float)stacks;
		float y = radius * cos(phi);
		float ringRadius = radius * sin(phi);
		for (int j = 0; j <= slices; j++) {
			float theta = 2.0f * (float)M_PI * (float)j / (float)slices;
			glm::vec3 p(ringRadius * cos(theta), y, ringRadius * sin(theta));
			vertex_positions.push_back(p);
			// 球心在原点，归一化后的位置向量就是法向
			vertex_normals.push_back(glm::normalize(p));
			vertex_colors.push_back(glm::vec3(1.0f));
			// 纹理坐标：经度方向 u，纬度方向 v
			vertex_textures.push_back(glm::vec2((float)j / (float)slices, 1.0f - (float)i / (float)stacks));
		}
	}

	// 面片：每一格由两个三角形组成
	for (int i = 0; i < stacks; i++) {
		for (int j = 0; j < slices; j++) {
			int i0 = i * (slices + 1) + j;
			int i1 = i0 + slices + 1;
			int i2 = i1 + 1;
			int i3 = i0 + 1;

			// 跳过南北极处的退化三角形
			if (i != 0) {
				faces.push_back(vec3i(i0, i3, i1));
			}
			if (i != stacks - 1) {
				faces.push_back(vec3i(i1, i3, i2));
			}
		}
	}

	// 颜色、法向、纹理坐标与顶点坐标共用同一套下标
	normal_index = faces;
	color_index = faces;
	texture_index = faces;

	storeFacesPoints();
}

// ---------------------------------------------------------------------------
// 超椭圆截面坐标：power=2 时是普通椭圆；>2 略方（衣身 / 鞋底），<2 略尖。
// ---------------------------------------------------------------------------
static float superEllipseCoord(float v, float power)
{
	float e = 2.0f / power;
	if (v >= 0.0f) return powf(v, e);
	return -powf(-v, e);
}

// ---------------------------------------------------------------------------
// 放样曲面（截面沿 Y 轴由下到上排列）：每层截面是一个带圆角/方圆感的超椭圆。
// 参数：
//   sections —— const std::vector<LoftSection>&，从下到上至少 2 层截面
//   slices   —— int，每层截面分成多少段（建议 12~28）
//   capStart / capEnd —— bool，底 / 顶端是否封口（封口是一圈三角扇）
// 说明：只生成平滑曲面，法向量用 TriMesh::computeVertexNormals() 自动算。
// ---------------------------------------------------------------------------
void TriMesh::generateLoftY(const std::vector<LoftSection>& sections, int slices, bool capStart, bool capEnd)
{
	cleanData();
	const int n = (int)sections.size();
	if (n < 2) return;
	if (slices < 6) slices = 6;

	for (int i = 0; i < n; i++) {
		const LoftSection& s = sections[i];
		float power = s.power < 1.0f ? 1.0f : s.power;
		for (int j = 0; j < slices; j++) {
			float a = 2.0f * (float)M_PI * (float)j / (float)slices;
			float x = s.halfA * superEllipseCoord(cosf(a), power);
			float z = s.halfB * superEllipseCoord(sinf(a), power);
			vertex_positions.push_back(glm::vec3(s.center.x + x, s.center.y, s.center.z + z));
			vertex_colors.push_back(glm::vec3(1.0f));
			vertex_textures.push_back(glm::vec2((float)j / (float)slices, (float)i / (float)(n - 1)));
		}
	}
	for (int i = 0; i + 1 < n; i++) {
		for (int j = 0; j < slices; j++) {
			int a = i * slices + j;
			int b = i * slices + (j + 1) % slices;
			int c = (i + 1) * slices + j;
			int d = (i + 1) * slices + (j + 1) % slices;
			// 截面按 +Y 递增时，这个绕序让法向朝外
			faces.push_back(vec3i(a, c, b));
			faces.push_back(vec3i(b, c, d));
		}
	}
	if (capStart) {
		int centerIdx = (int)vertex_positions.size();
		vertex_positions.push_back(sections[0].center);
		vertex_colors.push_back(glm::vec3(1.0f));
		vertex_textures.push_back(glm::vec2(0.5f, 0.5f));
		for (int j = 0; j < slices; j++) {
			faces.push_back(vec3i(centerIdx, j, (j + 1) % slices));
		}
	}
	if (capEnd) {
		int centerIdx = (int)vertex_positions.size();
		vertex_positions.push_back(sections[n - 1].center);
		vertex_colors.push_back(glm::vec3(1.0f));
		vertex_textures.push_back(glm::vec2(0.5f, 0.5f));
		int base = (n - 1) * slices;
		for (int j = 0; j < slices; j++) {
			faces.push_back(vec3i(centerIdx, base + (j + 1) % slices, base + j));
		}
	}

	computeVertexNormals();
	normal_index = faces;
	color_index = faces;
	texture_index = faces;
	storeFacesPoints();
}

// ---------------------------------------------------------------------------
// 放样曲面（截面沿 Z 轴从前往后排列）：每层截面是 XY 平面内的超椭圆。
// 用在运动鞋（鞋头→鞋跟）、球拍面板这类沿前后方向延伸的造型。
// 参数含义同 generateLoftY。
// ---------------------------------------------------------------------------
void TriMesh::generateLoftZ(const std::vector<LoftSection>& sections, int slices, bool capStart, bool capEnd)
{
	cleanData();
	const int n = (int)sections.size();
	if (n < 2) return;
	if (slices < 6) slices = 6;

	for (int i = 0; i < n; i++) {
		const LoftSection& s = sections[i];
		float power = s.power < 1.0f ? 1.0f : s.power;
		for (int j = 0; j < slices; j++) {
			float a = 2.0f * (float)M_PI * (float)j / (float)slices;
			float x = s.halfA * superEllipseCoord(cosf(a), power);
			float y = s.halfB * superEllipseCoord(sinf(a), power);
			vertex_positions.push_back(glm::vec3(s.center.x + x, s.center.y + y, s.center.z));
			vertex_colors.push_back(glm::vec3(1.0f));
			vertex_textures.push_back(glm::vec2((float)j / (float)slices, (float)i / (float)(n - 1)));
		}
	}
	for (int i = 0; i + 1 < n; i++) {
		for (int j = 0; j < slices; j++) {
			int a = i * slices + j;
			int b = i * slices + (j + 1) % slices;
			int c = (i + 1) * slices + j;
			int d = (i + 1) * slices + (j + 1) % slices;
			// 截面按 +Z 递增时，这个绕序让法向朝外
			faces.push_back(vec3i(a, b, c));
			faces.push_back(vec3i(b, d, c));
		}
	}
	if (capStart) {
		int centerIdx = (int)vertex_positions.size();
		vertex_positions.push_back(sections[0].center);
		vertex_colors.push_back(glm::vec3(1.0f));
		vertex_textures.push_back(glm::vec2(0.5f, 0.5f));
		for (int j = 0; j < slices; j++) {
			faces.push_back(vec3i(centerIdx, (j + 1) % slices, j));
		}
	}
	if (capEnd) {
		int centerIdx = (int)vertex_positions.size();
		vertex_positions.push_back(sections[n - 1].center);
		vertex_colors.push_back(glm::vec3(1.0f));
		vertex_textures.push_back(glm::vec2(0.5f, 0.5f));
		int base = (n - 1) * slices;
		for (int j = 0; j < slices; j++) {
			faces.push_back(vec3i(centerIdx, base + j, base + (j + 1) % slices));
		}
	}

	computeVertexNormals();
	normal_index = faces;
	color_index = faces;
	texture_index = faces;
	storeFacesPoints();
}

// ---------------------------------------------------------------------------
// 球面贴片（给小人贴脸用）
// 平面圆片贴在球头上会翘边、侧面能看到缝，所以顶点直接落在球面上：
//   z = -sqrt(R² - r²)
// 这样它和头（半径 R-0.0015 的球）严丝合缝，只剩一点点间隙避免 z-fighting。
// UV 铺满「内切圆」：u,v = 0.5 + xy/(2*capR)，和 generateDisk 的约定一致。
// ---------------------------------------------------------------------------
void TriMesh::generateFaceCap(float R, float capR, int div)
{
	cleanData();
	if (div < 8) div = 8;
	const int rings = 4;			// 从圆心到边缘分几圈，4 圈在 0.08 米的尺度上已经看不出棱

	struct CapVert { glm::vec3 p, n; glm::vec2 uv; };
	std::vector<CapVert> verts;

	// 把一个点在球面上的位置 / 法向 / UV 算出来
	auto pointAt = [&](float rr, float ang) {
		CapVert v;
		float x = rr * cosf(ang);
		float y = rr * sinf(ang);
		float z = -sqrtf(R * R - rr * rr);
		v.p = glm::vec3(x, y, z);
		v.n = glm::normalize(v.p);
		// 加载贴图时开了 flip_vertically，v=1 对应图片顶边，所以 +y 方向给 v=1
		v.uv = glm::vec2(0.5f + x / (2.0f * capR), 0.5f + y / (2.0f * capR));
		return v;
	};

	auto tri = [&](const CapVert& a, const CapVert& b, const CapVert& c) {
		verts.push_back(a); verts.push_back(b); verts.push_back(c);
	};

	CapVert center = pointAt(0.0f, 0.0f);
	for (int i = 0; i < div; i++) {
		float a0 = 2.0f * float(M_PI) * i / div;
		float a1 = 2.0f * float(M_PI) * (i + 1) / div;
		tri(center, pointAt(capR / rings, a0), pointAt(capR / rings, a1));
	}
	for (int j = 1; j < rings; j++) {
		float r0 = capR * j / rings;
		float r1 = capR * (j + 1) / rings;
		for (int i = 0; i < div; i++) {
			float a0 = 2.0f * float(M_PI) * i / div;
			float a1 = 2.0f * float(M_PI) * (i + 1) / div;
			CapVert a = pointAt(r0, a0), b = pointAt(r0, a1);
			CapVert c = pointAt(r1, a0), d = pointAt(r1, a1);
			tri(a, b, d);
			tri(a, d, c);
		}
	}

	for (size_t i = 0; i < verts.size(); i++) {
		vertex_positions.push_back(verts[i].p);
		vertex_normals.push_back(verts[i].n);
		vertex_colors.push_back(glm::vec3(1.0f));
		vertex_textures.push_back(verts[i].uv);
	}
	for (size_t i = 0; i + 2 < verts.size(); i += 3) {
		unsigned int b = (unsigned int)i;
		faces.push_back(vec3i(b, b + 1, b + 2));
	}
	normal_index = faces;
	color_index = faces;
	texture_index = faces;

	storeFacesPoints();
}

void TriMesh::readOff(const std::string &filename)
{
	// fin打开文件读取文件信息
	if (filename.empty())
	{
		return;
	}
	std::ifstream fin;
	fin.open(filename);
	if (!fin)
	{
		printf("File on error\n");
		return;
	}
	else
	{
		printf("File open success\n");

		cleanData();

		int nVertices, nFaces, nEdges;

		// 读取OFF字符串
		std::string str;
		fin >> str;
		// 读取文件中顶点数、面片数、边数
		fin >> nVertices >> nFaces >> nEdges;
		// 根据顶点数，循环读取每个顶点坐标
		for (int i = 0; i < nVertices; i++)
		{
			glm::vec3 tmp_node;
			fin >> tmp_node.x >> tmp_node.y >> tmp_node.z;
			vertex_positions.push_back(tmp_node);
			vertex_colors.push_back(tmp_node);
		}
		// 根据面片数，循环读取每个面片信息，并用构建的vec3i结构体保存
		for (int i = 0; i < nFaces; i++)
		{
			int num, a, b, c;
			// num记录此面片由几个顶点构成，a、b、c为构成该面片顶点序号
			fin >> num >> a >> b >> c;
			faces.push_back(vec3i(a, b, c));
		}
	}
	fin.close();

	normal_index = faces;
	color_index = faces;
	texture_index = faces;

	storeFacesPoints();
};


void TriMesh::readObj(const std::string& filename)
{
	std::ifstream fin(filename);
	std::string line;

	if (!fin)
	{
		std::cout << "ERROR: cannot open the file: " << filename << std::endl;
		exit(0);	// 退出程序
	}

	cleanData();
		
	while (std::getline(fin, line))
	{
		std::istringstream sin(line);
		std::string type;
		sin >> type;

		// 注释、材质引用等无关行直接跳过
		if (type == "#" || type == "mtllib" || type == "usemtl" || type.empty())
		{
			continue;
		}

		if (type == "v")
		{
			// 顶点几何坐标：v x y z
			glm::vec3 position;
			sin >> position.x >> position.y >> position.z;
			vertex_positions.push_back(position);
		}
		else if (type == "vt")
		{
			// 顶点纹理坐标（UV）：vt u v
			glm::vec2 texCoord;
			sin >> texCoord.x >> texCoord.y;
			vertex_textures.push_back(texCoord);
		}
		else if (type == "vn")
		{
			// 顶点法向量：vn nx ny nz
			glm::vec3 normal;
			sin >> normal.x >> normal.y >> normal.z;
			vertex_normals.push_back(normal);
			// OBJ 不存储颜色数据，这里直接把法线分量当作顶点颜色数值
			vertex_colors.push_back(normal);
		}
		else if (type == "f")
		{
			// 面片：f 顶点坐标索引/纹理索引/法线索引 （索引为 1-based）
			std::vector<int> idxV, idxT, idxN;
			std::string token;
			while (sin >> token)
			{
				// 按 '/' 拆分三段，允许某一段缺失（如 v//vn 或 v/vt）
				std::istringstream ts(token);
				std::string seg;
				int vi = -1, ti = -1, ni = -1;
				if (std::getline(ts, seg, '/') && !seg.empty()) vi = std::stoi(seg);
				if (std::getline(ts, seg, '/') && !seg.empty()) ti = std::stoi(seg);
				if (std::getline(ts, seg, '/') && !seg.empty()) ni = std::stoi(seg);
				idxV.push_back(vi);
				idxT.push_back(ti);
				idxN.push_back(ni);
			}

			// 三角形直接记录；四边形拆成 (0,1,2) 与 (0,2,3) 两个三角形
			for (size_t k = 1; k + 1 < idxV.size(); k++)
			{
				int a = 0, b = (int)k, c = (int)(k + 1);
				// 坐标下标，转成 0-based
				faces.push_back(vec3i(idxV[a] - 1, idxV[b] - 1, idxV[c] - 1));
				// 纹理坐标下标；缺失时回退到第 0 个 UV
				texture_index.push_back(vec3i(
					idxT[a] > 0 ? idxT[a] - 1 : 0,
					idxT[b] > 0 ? idxT[b] - 1 : 0,
					idxT[c] > 0 ? idxT[c] - 1 : 0));
				// 法向量下标；缺失时回退到第 0 个法线
				normal_index.push_back(vec3i(
					idxN[a] > 0 ? idxN[a] - 1 : 0,
					idxN[b] > 0 ? idxN[b] - 1 : 0,
					idxN[c] > 0 ? idxN[c] - 1 : 0));
			}
		}
	}

	// 颜色与法线共用同一套下标（颜色即法线数值）
	color_index = normal_index;

	storeFacesPoints();
}



// Light
glm::mat4 Light::getShadowProjectionMatrix()
{
	// 这里只实现了Y=0平面上的阴影投影矩阵，其他情况自己补充
	float lx, ly, lz;

	glm::mat4 modelMatrix = this->getModelMatrix();
	glm::vec4 light_position = modelMatrix * glm::vec4(this->translation, 1.0);

	lx = light_position[0];
	ly = light_position[1];
	lz = light_position[2];

	return glm::mat4(
		-ly, 0.0, 0.0, 0.0,
		lx, 0.0, lz, 1.0,
		0.0, 0.0, -ly, 0.0,
		0.0, 0.0, 0.0, -ly);
}

// 设置衰减系数的参数
void Light::setAttenuation(float _constant, float _linear, float _quadratic)
{
	constant = _constant;
	linear = _linear;
	quadratic = _quadratic;
}

float Light::getConstant() { return constant; };
float Light::getLinear() { return linear; };
float Light::getQuadratic() { return quadratic; };

// ===========================================================================
// OBJ + MTL 分组加载（机甲角色分件模型用）
//   filename —— .obj 路径，同目录通过 mtllib 引用 .mtl
//   out      —— 按材质拆好的网格组，调用方负责把每组挂成场景节点
// 支持 v/vt/vn/f（任意多边形扇形三角化、负索引、v//vn）、usemtl 分组、Kd/Ks/Ns。
// ===========================================================================
bool TriMesh::loadObjGroups(const std::string& filename, std::vector<ObjGroup>& out)
{
	out.clear();
	std::ifstream fin(filename.c_str());
	if (!fin) {
		std::cout << "MODEL LOAD ERROR: cannot open " << filename << std::endl;
		return false;
	}

	std::string dir;
	size_t slash = filename.find_last_of("/\\");
	if (slash != std::string::npos) dir = filename.substr(0, slash + 1);

	struct MatDef { glm::vec3 color; float specular; float shininess; };
	std::map<std::string, MatDef> mats;
	auto loadMtl = [&](const std::string& path) {
		std::ifstream mf(path.c_str());
		if (!mf) return;
		std::string ln, nm;
		while (std::getline(mf, ln)) {
			std::istringstream ss(ln);
			std::string k; ss >> k;
			if (k == "newmtl") {
				ss >> nm;
				MatDef md; md.color = glm::vec3(0.8f); md.specular = 0.2f; md.shininess = 16.0f;
				mats[nm] = md;
			}
			else if (k == "Kd") {
				float r, g, b; ss >> r >> g >> b;
				if (!nm.empty()) mats[nm].color = glm::vec3(r, g, b);
			}
			else if (k == "Ks") {
				float r, g, b; ss >> r >> g >> b;
				if (!nm.empty()) mats[nm].specular = (r + g + b) / 3.0f;
			}
			else if (k == "Ns") {
				float s; ss >> s;
				if (!nm.empty()) mats[nm].shininess = s;
			}
		}
	};

	std::vector<glm::vec3> P, N;
	std::vector<glm::vec2> T;
	struct Corner { glm::vec3 p, n; glm::vec2 t; };
	struct Tri { Corner c[3]; };
	std::map<std::string, std::vector<Tri>> groups;
	std::vector<std::string> order;
	std::string cur = "_default";
	order.push_back(cur);

	std::string line;
	while (std::getline(fin, line)) {
		if (!line.empty() && line.back() == '\r') line.pop_back();
		std::istringstream ss(line);
		std::string key; ss >> key;
		if (key == "v") {
			float x, y, z; ss >> x >> y >> z;
			P.push_back(glm::vec3(x, y, z));
		}
		else if (key == "vt") {
			float u, v; ss >> u >> v;
			T.push_back(glm::vec2(u, v));
		}
		else if (key == "vn") {
			float x, y, z; ss >> x >> y >> z;
			glm::vec3 n(x, y, z);
			float len = glm::length(n);
			N.push_back(len > 1e-8f ? n / len : glm::vec3(0.0f, 0.0f, 1.0f));
		}
		else if (key == "mtllib") {
			std::string rest; std::getline(ss, rest);
			while (!rest.empty() && (rest[0] == ' ' || rest[0] == '\t')) rest.erase(rest.begin());
			if (!rest.empty()) loadMtl(dir + rest);
		}
		else if (key == "usemtl") {
			std::string m; ss >> m;
			if (!m.empty()) {
				cur = m;
				bool seen = false;
				for (size_t i = 0; i < order.size(); i++) if (order[i] == cur) { seen = true; break; }
				if (!seen) order.push_back(cur);
			}
		}
		else if (key == "f") {
			std::vector<Corner> cs;
			std::string tok;
			while (ss >> tok) {
				int vi = 0, ti = 0, ni = 0;
				std::string parts[3];
				size_t start = 0;
				for (int s = 0; s < 3; s++) {
					size_t p = tok.find('/', start);
					parts[s] = tok.substr(start, p == std::string::npos ? std::string::npos : p - start);
					if (p == std::string::npos) break;
					start = p + 1;
				}
				if (!parts[0].empty()) vi = std::atoi(parts[0].c_str());
				if (!parts[1].empty()) ti = std::atoi(parts[1].c_str());
				if (!parts[2].empty()) ni = std::atoi(parts[2].c_str());
				int pi = vi < 0 ? (int)P.size() + vi : vi - 1;
				if (pi < 0 || pi >= (int)P.size()) continue;
				Corner c;
				c.p = P[pi];
				c.n = glm::vec3(0.0f);
				if (ni != 0) {
					int nIdx = ni < 0 ? (int)N.size() + ni : ni - 1;
					if (nIdx >= 0 && nIdx < (int)N.size()) c.n = N[nIdx];
				}
				c.t = glm::vec2(0.0f);
				if (ti != 0) {
					int tIdx = ti < 0 ? (int)T.size() + ti : ti - 1;
					if (tIdx >= 0 && tIdx < (int)T.size()) c.t = T[tIdx];
				}
				cs.push_back(c);
			}
			for (size_t k = 1; k + 1 < cs.size(); k++) {
				Tri t; t.c[0] = cs[0]; t.c[1] = cs[k]; t.c[2] = cs[k + 1];
				groups[cur].push_back(t);
			}
		}
	}

	for (size_t gi = 0; gi < order.size(); gi++) {
		const std::string& name = order[gi];
		std::map<std::string, std::vector<Tri>>::iterator it = groups.find(name);
		if (it == groups.end() || it->second.empty()) continue;

		TriMesh* mesh = new TriMesh();
		const std::vector<Tri>& tris = it->second;
		mesh->points.reserve(tris.size() * 3);
		mesh->normals.reserve(tris.size() * 3);
		mesh->textures.reserve(tris.size() * 3);
		for (size_t k = 0; k < tris.size(); k++) {
			const Tri& tr = tris[k];
			glm::vec3 fn = glm::cross(tr.c[1].p - tr.c[0].p, tr.c[2].p - tr.c[0].p);
			float fl = glm::length(fn);
			fn = fl > 1e-10f ? fn / fl : glm::vec3(0.0f, 1.0f, 0.0f);
			for (int c = 0; c < 3; c++) {
				mesh->points.push_back(tr.c[c].p);
				mesh->normals.push_back(glm::length(tr.c[c].n) > 1e-6f ? tr.c[c].n : fn);
				mesh->textures.push_back(tr.c[c].t);
			}
		}

		ObjGroup g;
		g.material = name;
		g.color = glm::vec3(0.8f);
		g.specular = 0.2f;
		g.shininess = 16.0f;
		std::map<std::string, MatDef>::iterator mi = mats.find(name);
		if (mi != mats.end()) {
			g.color = mi->second.color;
			g.specular = mi->second.specular;
			g.shininess = mi->second.shininess;
		}
		g.unlit = (name.size() >= 4 && name.compare(0, 4, "glow") == 0) ? 1 : 0;
		g.mesh = mesh;
		out.push_back(g);
	}
	if (out.empty()) {
		std::cout << "MODEL LOAD ERROR: no usable faces in " << filename << std::endl;
		return false;
	}
	return true;
}

