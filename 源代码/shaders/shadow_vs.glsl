#version 330 core

// ---------------------------------------------------------------------------
// 阴影贴图 pass 的顶点着色器
// 只做一件事：把顶点变换到光源（正交）裁剪空间，深度写进 FBO
// ---------------------------------------------------------------------------
in vec3 vPosition;

uniform mat4 model;
uniform mat4 lightSpaceMatrix;

void main()
{
	gl_Position = lightSpaceMatrix * model * vec4(vPosition, 1.0);
}