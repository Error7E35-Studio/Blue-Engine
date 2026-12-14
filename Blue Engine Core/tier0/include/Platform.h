// Copyright (c) 2026 Error7E35 Studio
// See the repository LICENSE.txt for Blue Engine licensing terms.

#pragma once

// 本文件只做编译期平台归一化，不包含 OS 头文件，因而可被所有 tier0 用户安全包含。
// This file performs compile-time platform normalization only and includes no OS
// headers, so every tier0 consumer may include it safely.
#if defined(_WIN32)
#define BLUE_PLATFORM_WINDOWS 1
#else
#define BLUE_PLATFORM_WINDOWS 0
#endif

#if defined(__APPLE__) && defined(__MACH__)
#define BLUE_PLATFORM_MACOS 1
#else
#define BLUE_PLATFORM_MACOS 0
#endif

#if defined(_MSC_VER)
#define BLUE_COMPILER_MSVC 1
#define BLUE_FORCE_INLINE __forceinline
#define BLUE_NO_INLINE __declspec(noinline)
#define BLUE_FUNCTION_NAME __FUNCTION__
#else
#define BLUE_COMPILER_MSVC 0
#define BLUE_FORCE_INLINE inline __attribute__((always_inline))
#define BLUE_NO_INLINE __attribute__((noinline))
#define BLUE_FUNCTION_NAME __func__
#endif

// tier0 supports both shared and static linkage. Shared linkage is the default
// on Windows: the tier0 project defines BLUE_TIER0_EXPORTS while consumers use
// dllimport automatically. Static builds define BLUE_TIER0_STATIC for both the
// library and every consumer.
#if BLUE_PLATFORM_WINDOWS
#if defined(BLUE_TIER0_STATIC)
#define BLUE_TIER0_API
#elif defined(BLUE_TIER0_EXPORTS)
#define BLUE_TIER0_API __declspec(dllexport)
#else
#define BLUE_TIER0_API __declspec(dllimport)
#endif
#elif defined(BLUE_TIER0_EXPORTS) && (defined(__GNUC__) || defined(__clang__))
#define BLUE_TIER0_API __attribute__((visibility("default")))
#else
#define BLUE_TIER0_API
#endif

// CPU 宏描述当前编译目标，而非运行机器；运行时能力必须查询 Architecture/HAL。
// CPU macros describe the compilation target, not the host machine. Runtime
// capabilities must be queried through Architecture/HAL.
#if defined(_M_X64) || defined(__x86_64__)
#define BLUE_ARCH_X64 1
#else
#define BLUE_ARCH_X64 0
#endif

#if defined(_M_ARM64) || defined(__aarch64__)
#define BLUE_ARCH_ARM64 1
#else
#define BLUE_ARCH_ARM64 0
#endif

#if defined(NDEBUG)
#define BLUE_DEBUG_BUILD 0
#else
#define BLUE_DEBUG_BUILD 1
#endif

// 显式标记有意未使用的参数，且保证表达式只求值一次。
// Explicitly marks an intentionally unused value and evaluates it exactly once.
#define BLUE_UNUSED(value) (void)(value)
