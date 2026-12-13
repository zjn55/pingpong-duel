// ===========================================================================
// core/Meshes.cpp —— 基础几何体工厂实现
//
// 这一层的唯一职责是「按参数造一个网格」，不负责上传 GPU、不负责挂贴图。
// 所有网格都由 TriMesh 的生成函数产出，顶点属性统一为：
//   位置 vec3(x, y, z) —— 单位立方体是 [-0.5, 0.5]，即以原点为中心
//   法向 vec3(x, y, z) —— 逐面朝外，供 Phong 光照计算用
//   纹理 vec2(u, v)    —— 立方体每个面独立 0~1，球体按经纬展开
// 工厂不缓存结果，节点可以各自持有独立缩放，几何本身不需要重复创建。
// ===========================================================================
#include "Meshes.h"

// 单位立方体：8 个顶点、12 个三角形，每面法向朝外
// 场景里的方块小人、球桌、长椅、比分牌底座、七段数码管都是它的缩放实例
TriMesh* newCube()
{
	TriMesh* m = new TriMesh();
	m->generateCube();
	return m;
}

// 单位正方形（1×1，位于 xy 平面）：用作地面、墙面、比分牌面板这类薄片
// 只用一个面、一个法向，比立方体省一半顶点
TriMesh* newSquare()
{
	TriMesh* m = new TriMesh();
	m->generateSquare(glm::vec3(1.0f));
	return m;
}

// 球体：r 半径，slices 经线条数，stacks 纬线条数
// 场景里用它画乒乓球（r = 0.028）、灯罩、以及压扁后当球的投影
// 分段数越大越圆，代价是顶点数按 slices × stacks 增长
TriMesh* newSphere(float r, int slices, int stacks)
{
	TriMesh* m = new TriMesh();
	m->generateSphere(r, slices, stacks);
	return m;
}

// 圆柱：div 侧面分段数，r 半径，h 高度
// 注意轴向是 z：下端在 z = −h、上端在 z = +h，只有侧面没有端盖
// 球网立柱、凳子腿、灯杆都是它转 90 度之后用的
TriMesh* newCylinder(int div, float r, float h)
{
	TriMesh* m = new TriMesh();
	m->generateCylinder(div, r, h);
	return m;
}

// 圆锥：div 侧面分段数，r 底半径，h 高度
// 底面在 z = 0、顶点在 z = +h，同样只有侧面；法向沿母线向外上方
TriMesh* newCone(int div, float r, float h)
{
	TriMesh* m = new TriMesh();
	m->generateCone(div, r, h);
	return m;
}

// 球面贴片：从半径 R 的球面上截一块半径 capR 的圆片，div 是圆周分段
// 用法是把表情头像贴在小人头部，曲面比平面更贴合，转角度时不会露出贴图边缘
TriMesh* newFaceCap(float R, float capR, int div)
{
	TriMesh* m = new TriMesh();
	m->generateFaceCap(R, capR, div);
	return m;
}