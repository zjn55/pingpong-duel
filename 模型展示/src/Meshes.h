#pragma once
// ===========================================================================
// core/Meshes.h —— 基础几何体工厂
//
// 每次调用都 new 一个 TriMesh 并立刻生成对应的基础几何，
// 内存由 allMeshes 统一登记、最后由 cleanData() 统一释放。
// 所有尺度都是「米」，不做归一化（TriMesh 默认 do_normalize_size = false）。
// ===========================================================================

#include "TriMesh.h"

TriMesh* newCube();										// 1×1×1 立方体（中心在原点）
TriMesh* newSquare();									// 1×1 平面（法向 +Z，中心在原点）
TriMesh* newSphere(float r, int slices, int stacks);	// 球
TriMesh* newCylinder(int div, float r, float h);		// 圆柱（h 是半高，轴向 Z）
TriMesh* newCone(int div, float r, float h);			// 圆锥（底面 z=0，顶点 z=h，轴向 +Z）

// 球面贴片：贴在半径 R 的球面上、朝 -Z 的一小块「脸」。
// capR 是这块贴片在 XY 平面上的半径，UV 正好铺满内切圆（配合 generateDisk 的约定）。
TriMesh* newFaceCap(float R, float capR, int div);