// Copyright (c) 2026 Error7E35 Studio (Blue Engine contributions).
// See the repository LICENSE.txt for Blue Engine licensing terms.

// Source 适配实现必须参与编译，避免头文件错误一直被隐藏。
// Compile the implementation header so structural errors cannot stay hidden.
#ifdef UNICODE
#undef UNICODE
#endif
#ifdef _UNICODE
#undef _UNICODE
#endif

#if !defined(_MSC_VER) || !defined(_M_X64)
#error Build this Source adapter with MSVC-compatible Windows x64.
#endif
#ifndef COMPILER_MSVC
#define COMPILER_MSVC 1
#endif
#ifndef COMPILER_MSVC64
#define COMPILER_MSVC64 1
#endif
#ifndef PLATFORM_64BITS
#define PLATFORM_64BITS 1
#endif

#include <cassert>
#include "SourceEngineServerBase.h"
