# Copyright (c) 2026 Error7E35 Studio
# See the repository LICENSE.txt for Blue Engine licensing terms.
cmake_minimum_required(VERSION 3.21)
# 中文：与 Engine 统一使用 /MD。/ English: Match Engine's dynamic CRT.
set(CMAKE_MSVC_RUNTIME_LIBRARY MultiThreadedDLL CACHE STRING "Runtime" FORCE)
project(BlueBgfxSourceBuild LANGUAGES C CXX)
if(NOT MSVC OR NOT CMAKE_SIZEOF_VOID_P EQUAL 8)
  message(FATAL_ERROR "MSVC x64 is required.")
endif()
add_compile_definitions(_ITERATOR_DEBUG_LEVEL=0)
add_compile_options(/utf-8 /Zc:__cplusplus /Zc:preprocessor)
set(BGFX_AMALGAMATED OFF CACHE BOOL "" FORCE)
set(BX_AMALGAMATED OFF CACHE BOOL "" FORCE)
set(BX_CONFIG_DEBUG ON CACHE BOOL "" FORCE)
set(BGFX_LIBRARY_TYPE STATIC CACHE STRING "" FORCE)
set(BGFX_BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)
set(BGFX_BUILD_TESTS OFF CACHE BOOL "" FORCE)
set(BGFX_BUILD_EXAMPLE_COMMON OFF CACHE BOOL "" FORCE)
set(BGFX_BUILD_TOOLS ON CACHE BOOL "" FORCE)
set(BGFX_BUILD_TOOLS_SHADER ON CACHE BOOL "" FORCE)
set(BGFX_BUILD_TOOLS_TEXTURE OFF CACHE BOOL "" FORCE)
set(BGFX_BUILD_TOOLS_GEOMETRY OFF CACHE BOOL "" FORCE)
set(BGFX_BUILD_TOOLS_BIN2C OFF CACHE BOOL "" FORCE)
set(BGFX_INSTALL ON CACHE BOOL "" FORCE)
add_subdirectory(upstream)
# 中文：内部目标仍叫 bgfx，输出静态库使用引擎指定名称。
# English: Keep the target name and rename the output archive.
set_target_properties(bgfx PROPERTIES OUTPUT_NAME shaderbgfx)
