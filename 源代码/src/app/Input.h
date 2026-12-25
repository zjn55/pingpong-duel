#pragma once
// ===========================================================================
// app/Input.h —— 窗口输入回调（键盘 / 鼠标 / 光标 / 滚轮 / 尺寸 / 焦点）
//
// 只做「事件 → 玩法调用」的翻译：不存业务状态，状态切换统一走 app/GameFlow。
//   key_callback / mouse_button_callback / cursor_pos_callback /
//   scroll_callback / framebuffer_size_callback / focus_callback
//   getMouseFramebuffer(mx, my) —— 当前鼠标位置换成帧缓冲像素坐标
//   cursorToFramebuffer(window, x, y) —— 把窗口坐标原地换算成帧缓冲坐标
// ===========================================================================
#include "Angel.h"

void key_callback(GLFWwindow* window, int key, int scancode, int action, int mode);
void mouse_button_callback(GLFWwindow* window, int button, int action, int mods);
void cursor_pos_callback(GLFWwindow* window, double x, double y);
void scroll_callback(GLFWwindow* window, double xoffset, double yoffset);
void framebuffer_size_callback(GLFWwindow* window, int width, int height);
void focus_callback(GLFWwindow* window, int focused);
void getMouseFramebuffer(double& mx, double& my);
void cursorToFramebuffer(GLFWwindow* window, double& x, double& y);
