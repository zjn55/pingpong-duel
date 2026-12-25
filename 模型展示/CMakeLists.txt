cmake_minimum_required(VERSION 3.20)
project(ModelGallery LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 11)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

if(DEFINED ENV{VCPKG_ROOT} AND NOT DEFINED CMAKE_TOOLCHAIN_FILE)
  set(CMAKE_TOOLCHAIN_FILE "$ENV{VCPKG_ROOT}/scripts/buildsystems/vcpkg.cmake" CACHE STRING "")
endif()
if(DEFINED ENV{VCPKG_DEFAULT_TRIPLET} AND NOT DEFINED VCPKG_TARGET_TRIPLET)
  set(VCPKG_TARGET_TRIPLET "$ENV{VCPKG_DEFAULT_TRIPLET}" CACHE STRING "")
endif()

set(GALLERY_SOURCES
  src/main.cpp
  src/glad.c
  src/InitShader.cpp
  src/TriMesh.cpp
  src/SceneGraph.cpp
  src/Renderer.cpp
  src/Meshes.cpp
  src/Person.cpp
)

add_executable(ModelGallery ${GALLERY_SOURCES})
target_include_directories(ModelGallery PRIVATE include src)

find_package(glad CONFIG REQUIRED)
find_package(glfw3 CONFIG REQUIRED)
find_package(glm CONFIG REQUIRED)
target_link_libraries(ModelGallery PRIVATE glad::glad glfw glm::glm)

if(MSVC)
  target_compile_options(ModelGallery PRIVATE /utf-8)
endif()

# 着色器与头像贴图复制到可执行文件目录，保证双击 exe 就能跑
add_custom_command(TARGET ModelGallery POST_BUILD
  COMMAND ${CMAKE_COMMAND} -E copy_directory
    "${CMAKE_CURRENT_SOURCE_DIR}/shaders" "$<TARGET_FILE_DIR:ModelGallery>/shaders"
  COMMAND ${CMAKE_COMMAND} -E copy_directory
    "${CMAKE_CURRENT_SOURCE_DIR}/assets" "$<TARGET_FILE_DIR:ModelGallery>/assets"
)

set_target_properties(ModelGallery PROPERTIES
  VS_DEBUGGER_WORKING_DIRECTORY "$<TARGET_FILE_DIR:ModelGallery>"
)