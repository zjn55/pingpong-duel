#pragma once
// ===========================================================================
// app/AppRender.h —— 渲染与运行环境：init()/display()、环境自检、清理
//
// AppRender.cpp 只负责把场景画出来，不做玩法与输入判定：
//   init()                 → 着色器、uniform、外观/站位、建场景、音效
//   display()              → 相机、阴影通道、主画面、球影子/拖影/范围盒、HUD、菜单/暂停浮层
//   printEnvironmentInfo() → 启动自检打印 OpenGL 与资源文件
//   cleanData()            → 退出时释放场景节点与网格
// ===========================================================================
void init();
void display();
void printEnvironmentInfo();
void switchToExeDirectory();
void cleanData();
