#version 330 core

// ---------------------------------------------------------------------------
// 顶点着色器（升级版）
// 输入：顶点坐标 / 法向 / 纹理坐标
// 输出：世界坐标位置 / 世界坐标法向 / 纹理坐标 / 光源空间坐标（阴影贴图采样用）
// ---------------------------------------------------------------------------
in vec3 vPosition;
in vec3 vNormal;
in vec2 vTexture;

out vec3 worldPos;
out vec3 normalDir;
out vec2 texCoord;
out vec4 lightSpacePos;		// 光源（阴影贴图）裁剪空间坐标

uniform mat4 model;			// 模型矩阵（已含父节点的累积变换）
uniform mat4 view;			// 观察矩阵
uniform mat4 projection;	// 投影矩阵
uniform mat3 normalMatrix;	// 法向矩阵（由 CPU 端算好传入）
uniform mat4 lightSpaceMatrix;	// 光空间矩阵：光正交投影 × 光观察

void main()
{
	vec4 wp = model * vec4(vPosition, 1.0);
	gl_Position = projection * view * wp;

	worldPos = wp.xyz;
	normalDir = normalize(normalMatrix * vNormal);
	texCoord = vTexture;
	lightSpacePos = lightSpaceMatrix * wp;
}