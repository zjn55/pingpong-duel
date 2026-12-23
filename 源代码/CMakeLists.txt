# ===========================================================================
# 乒乓对决 —— CMake 构建脚本
# 开发环境：Windows + Visual Studio 2026 + vcpkg（glad / glfw3 / glm）
#
# 命令行构建（本机已验证）：
#   cmake -S <本目录> -B ..\build -G "Visual Studio 18 2026" -A x64
#   cmake --build ..\build --config Release
# 生成的可执行文件：build\Release\PingPongDuel.exe
#
# 用 VS 打开：直接“打开文件夹”选本目录，或打开 build\PingPongDuel.sln
# ===========================================================================

# cmake 版本要求
cmake_minimum_required(VERSION 3.20)

# 使用 C++11 标准
set(CMAKE_CXX_STANDARD 11)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

# vcpkg 工具链：若已设置环境变量 VCPKG_ROOT，则自动使用
if(DEFINED ENV{VCPKG_ROOT} AND NOT DEFINED CMAKE_TOOLCHAIN_FILE)
  set(CMAKE_TOOLCHAIN_FILE "$ENV{VCPKG_ROOT}/scripts/buildsystems/vcpkg.cmake"
      CACHE STRING "")
endif()
if(DEFINED ENV{VCPKG_DEFAULT_TRIPLET} AND NOT DEFINED VCPKG_TARGET_TRIPLET)
  set(VCPKG_TARGET_TRIPLET "$ENV{VCPKG_DEFAULT_TRIPLET}" CACHE STRING "")
endif()

# 工程名：乒乓对决（PingPongDuel），可执行文件 PingPongDuel.exe
project(PingPongDuel)

# 收集源码：根目录 + src 下的四个模块子目录（core / world / game / ui）
# 注意：aux_source_directory 不会递归，所以这里用 GLOB_RECURSE
file(GLOB_RECURSE PROJECT_SOURCES CONFIGURE_DEPENDS
	"${CMAKE_CURRENT_SOURCE_DIR}/*.cpp"
	"${CMAKE_CURRENT_SOURCE_DIR}/*.c"
)

# 联机开关：默认打开。设 OFF 后 net/NetUdp.cpp 不参与编译，
# 代码里 NET_DISABLED 生效 → 菜单不显示联机页、主循环不跑锁步，
# 其余玩法代码一行都不用改（这是「联机可整块摘掉」的兑现方式）。
option(ENABLE_NET "启用局域网联机（Winsock2 UDP 输入锁步）" ON)
if(NOT ENABLE_NET)
	list(REMOVE_ITEM PROJECT_SOURCES "${CMAKE_CURRENT_SOURCE_DIR}/src/net/NetUdp.cpp")
	list(REMOVE_ITEM PROJECT_SOURCES "${CMAKE_CURRENT_SOURCE_DIR}/src/net/NetTcp.cpp")
endif()

add_executable(PingPongDuel ${PROJECT_SOURCES})
target_include_directories(PingPongDuel PRIVATE include src)
if(NOT ENABLE_NET)
	target_compile_definitions(PingPongDuel PRIVATE NET_DISABLED)
endif()

if(APPLE)
	# macOS：使用系统 OpenGL / GLUT
	include_directories(/System/Library/Frameworks)
	find_library(OpenGL_LIBRARY OpenGL)
	find_library(GLUT_LIBRARY GLUT)
	set(LIBS ${OpenGL_LIBRARY} ${GLUT_LIBRARY})
	target_link_libraries(PingPongDuel ${LIBS})
else()
	# Windows：vcpkg 提供 glad / glfw3 / glm
	find_package(glad CONFIG REQUIRED)
	find_package(glfw3 CONFIG REQUIRED)
	find_package(glm CONFIG REQUIRED)
	target_link_libraries(PingPongDuel PRIVATE glad::glad)
	target_link_libraries(PingPongDuel PRIVATE glfw)
	target_link_libraries(PingPongDuel PRIVATE glm::glm)
	# winmm：src/audio/Audio.cpp 用 waveOut 系列接口做软件混音
	target_link_libraries(PingPongDuel PRIVATE winmm)
	# ws2_32：src/net/NetUdp.cpp 用 Winsock2 做 UDP 联机（ENABLE_NET=OFF 时也不影响）
	target_link_libraries(PingPongDuel PRIVATE ws2_32)
	# iphlpapi：NetGame.cpp 用 GetAdaptersAddresses 枚举网卡，联机页直接显示本机 IP
	target_link_libraries(PingPongDuel PRIVATE iphlpapi)
endif(APPLE)

# 源码中含中文字符串（窗口标题），MSVC 需按 UTF-8 解析源文件，否则标题乱码
if(MSVC)
	target_compile_options(PingPongDuel PRIVATE /utf-8)
	# 用 Windows 图形子系统：双击或一键开房脚本启动时不再额外弹一个黑色控制台窗口，
	# 只保留一键开房脚本自己那一个终端窗口（stdout 在重定向 / 自检时仍然有效）。
	set_target_properties(PingPongDuel PROPERTIES WIN32_EXECUTABLE TRUE)
	target_link_options(PingPongDuel PRIVATE "/ENTRY:mainCRTStartup")
endif()

# 生成后把着色器与资源复制到可执行文件目录，
# 这样无论从 Visual Studio 还是直接双击 exe 运行都能找到资源
add_custom_command(TARGET PingPongDuel POST_BUILD
	COMMAND ${CMAKE_COMMAND} -E copy_directory
		"${CMAKE_CURRENT_SOURCE_DIR}/shaders" "$<TARGET_FILE_DIR:PingPongDuel>/shaders"
	COMMAND ${CMAKE_COMMAND} -E copy_directory
		"${CMAKE_CURRENT_SOURCE_DIR}/assets" "$<TARGET_FILE_DIR:PingPongDuel>/assets"
)

# 在 Visual Studio 里按 F5 调试时，默认工作目录是 build\（vcxproj 所在目录），
# 而资源在 build\Debug 或 build\Release，会找不到 assets / shaders。
# 这里把调试工作目录指定成 exe 所在目录。
set_target_properties(PingPongDuel PROPERTIES
	VS_DEBUGGER_WORKING_DIRECTORY "$<TARGET_FILE_DIR:PingPongDuel>"
)