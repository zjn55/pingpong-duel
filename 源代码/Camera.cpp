// ===========================================================================
// Camera.cpp —— 相机（实验 3.1 框架 + 本人补全的 Task1 / Task2）
//
// 相机参数用球坐标描述，三个量决定视点位置：
//   radius      相机到目标点的距离
//   rotateAngle 绕 y 轴的水平角（度）
//   upAngle     俯仰角（度），±180，正数往上看
// 目标点固定为原点，视点由这三个量换算得到，改一个量就等于绕着物体转。
// 注意：比赛中的跟随相机不走这个类，而是在 game/Match 里按「小人位置 + 固定偏移」算，
// 这里的自由相机用于主菜单和任意角度浏览。
// ===========================================================================
#include "Camera.h"

Camera::Camera() { updateCamera(); };
Camera::~Camera() {}

// 视图矩阵：由视点、目标点、上方向三者做 lookAt
glm::mat4 Camera::getViewMatrix()
{
	return this->lookAt(eye, at, up);
}

// 投影矩阵：isOrtho 为真返回正交投影（画 HUD 与俯视图用），否则返回透视投影
glm::mat4 Camera::getProjectionMatrix(bool isOrtho)
{
	if (isOrtho) {
		return this->ortho(-scale, scale, -scale, scale, this->near, this->far);
	}
	else {
		return this->perspective(fov, aspect, this->near, this->far);
	}
}

// lookAt 的构造过程：先求相机坐标系的三个正交基，再左乘一个平移把视点挪到原点
//   eye, at, up 都是齐次坐标 vec4
//   n = normalize(eye - at)  相机朝向的反方向（视线指向 -n）
//   u = normalize(up × n)    右方向
//   v = normalize(n × u)     上方向
// 这三个基组成旋转矩阵 c，p 是把 eye 平移到原点的平移矩阵，view = p · c
glm::mat4 Camera::lookAt(const glm::vec4& eye, const glm::vec4& at, const glm::vec4& up)
{
	// @TODO: Task1:请按照实验课内容补全相机观察矩阵的计算
	// 获得相机方向。
	glm::vec4 n = glm::normalize(eye - at);
	// 获得右(x)轴方向。
	glm::vec3 up_3 = up;
	glm::vec3 n_3 = n;
	glm::vec4 u = glm::normalize(glm::vec4(glm::cross(up_3, n_3), 0.0));
	// 获得上(y)轴方向。
	glm::vec3 u_3 = u;
	glm::vec4 v = glm::normalize(glm::vec4(glm::cross(n_3, u_3), 0.0));

	glm::vec4 t = glm::vec4(0.0, 0.0, 0.0, 1.0);
	glm::mat4 c = glm::mat4(u, v, n, t);

	// 处理相机位置向量。
	glm::mat4 p = glm::mat4(1.0f);
	p[0].w = -(eye.x);
	p[1].w = -(eye.y);
	p[2].w = -(eye.z);

	glm::mat4 view = p * c;
	return view;					// 计算最后需要沿-eye方向平移
}

// 正交投影：把 [l,r]×[b,t]×[near,far] 的盒子映射到 [-1,1]³，与距离无关，画 HUD 用
// 对角线放缩放，w 分量放平移，最后一行保持 1
glm::mat4 Camera::ortho(const GLfloat left, const GLfloat right,
	const GLfloat bottom, const GLfloat top,
	const GLfloat zNear, const GLfloat zFar)
{
	// @TODO: Task2:请按照实验课内容补全正交投影矩阵的计算
	glm::mat4 c = glm::mat4(1.0f);
	c[0][0] = 2.0 / (right - left);
	c[1][1] = 2.0 / (top - bottom);
	c[2][2] = -2.0 / (zFar - zNear);
	c[3][3] = 1.0;
	c[0][3] = -(right + left) / (right - left);
	c[1][3] = -(top + bottom) / (top - bottom);
	c[2][3] = -(zFar + zNear) / (zFar - zNear);
	return c;
}

// 透视投影：由竖直视场角 fovy 和宽高比 aspect 推出近平面上的高与宽
//   top = tan(fovy/2) · near，right = top · aspect
// 之后所有系数都写成这两个量的比值，第三行产生「近大远小」，第四行把 w 置成 -z
glm::mat4 Camera::perspective(const GLfloat fovy, const GLfloat aspect,
	const GLfloat zNear, const GLfloat zFar)
{
	// @TODO: Task2:请按照实验课内容补全透视投影矩阵的计算
	GLfloat top = tan(fovy * M_PI / 180 / 2) * zNear;
	GLfloat right = top * aspect;

	glm::mat4 c = glm::mat4(1.0f);;
	c[0][0] = zNear / right;
	c[1][1] = zNear / top;
	c[2][2] = -(zFar + zNear) / (zFar - zNear);
	c[2][3] = -(2.0 * zFar * zNear) / (zFar - zNear);
	c[3][2] = -1.0;
	c[3][3] = 0.0;
	return c;
}

// 透视投影的一般形式：左右上下四个边界都可以不对称，透视矩阵是它的特例
glm::mat4 Camera::frustum(const GLfloat left, const GLfloat right,
	const GLfloat bottom, const GLfloat top,
	const GLfloat zNear, const GLfloat zFar)
{
	// 任意视锥体矩阵
	glm::mat4 c = glm::mat4(1.0f);;
	c[0][0] = 2.0 * zNear / (right - left);
	c[0][2] = (right + left) / (right - left);
	c[1][1] = 2.0 * zNear / (top - bottom);
	c[1][2] = (top + bottom) / (top - bottom);
	c[2][2] = -(zFar + zNear) / (zFar - zNear);
	c[2][3] = -2.0 * zFar * zNear / (zFar - zNear);
	c[3][2] = -1.0;
	c[3][3] = 0.0;
	return c;
}


// 由球坐标算出视点：水平角决定在 xz 平面转到哪、俯仰角决定高度
//   eye.x = R · cos(upAngle) · sin(rotateAngle)
//   eye.y = R · sin(upAngle)
//   eye.z = R · cos(upAngle) · cos(rotateAngle)
// 目标点恒为原点，上方向取 +y；这样 upAngle = 0 时相机在 xz 平面上水平看，正数抬到上方
void Camera::updateCamera()
{
	// @TODO: Task1 设置相机位置和方向
	float eyex = radius * cos(upAngle * M_PI / 180.0) * sin(rotateAngle * M_PI / 180.0);
	float eyey = radius * sin(upAngle * M_PI / 180.0);
	float eyez = radius * cos(upAngle * M_PI / 180.0) * cos(rotateAngle * M_PI / 180.0);

	eye = glm::vec4(eyex, eyey, eyez, 1.0);
	at = glm::vec4(0.0, 0.0, 0.0, 1.0);
	up = glm::vec4(0.0, 1.0, 0.0, 0.0);

}


// 键盘事件处理（实验 3.1 的验算入口，正式程序里由鼠标拖动改 rotateAngle / upAngle）
// 通过按键改变相机和投影的参数
void Camera::keyboard(int key, int action, int mode)
{
	// U / I / O 分别绕水平角、俯仰角、距离，按住 Shift 时反向；空格复位到默认机位
	if (key == GLFW_KEY_U && mode == 0x0000) {
		rotateAngle += 5.0;
	}
	else if (key == GLFW_KEY_U && mode == GLFW_MOD_SHIFT) {
		rotateAngle -= 5.0;
	}
	else if (key == GLFW_KEY_I && mode == 0x0000) {
		upAngle += 5.0;
		if (upAngle > 180)
			upAngle = 180;
	}
	else if (key == GLFW_KEY_I && mode == GLFW_MOD_SHIFT) {
		upAngle -= 5.0;
		if (upAngle < -180)
			upAngle = -180;
	}
	else if (key == GLFW_KEY_O && mode == 0x0000) {
		radius += 0.1;
	}
	else if (key == GLFW_KEY_O && mode == GLFW_MOD_SHIFT) {
		radius -= 0.1;
	}
	// 空格键初始化所有参数
	else if (key == GLFW_KEY_SPACE && mode == 0x0000) {
		radius = 2.0;
		rotateAngle = 0.0;
		upAngle = 0.0;
		fov = 45.0;
		aspect = 1.0;
		scale = 1.5;
	}
}
