// Copyright (c) 2026 Error7E35 Studio (Blue Engine contributions).
// See the repository LICENSE.txt for Blue Engine licensing terms.

// 为 SDK tier1.lib 的 KeyValuesSystem 导入槽提供动态转接。
// Bind the SDK tier1.lib import slot to the already loaded vstdlib module.
// 此文件不链接原版 tier0.lib，也不增加 Bridge -> vstdlib 的静态 DLL 依赖。
// No original tier0 import library or eager vstdlib dependency is introduced.
#ifdef _UNICODE
#undef _UNICODE
#endif
#ifdef UNICODE
#undef UNICODE
#endif
#ifndef COMPILER_MSVC
#define COMPILER_MSVC 1
#endif
#if defined(_M_X64)
#ifndef COMPILER_MSVC64
#define COMPILER_MSVC64 1
#endif
#ifndef PLATFORM_64BITS
#define PLATFORM_64BITS 1
#endif
#endif
#include "BlueTier0Binding.h"
#include <cassert>
#include "vstdlib/IKeyValuesSystem.h"

#if !defined(_M_X64)
#error SourceKeyValuesBinding.cpp currently targets Windows x64 import-slot naming.
#endif

namespace
{
    using GetSystemFn = IKeyValuesSystem* (__cdecl*)();

    IKeyValuesSystem* __cdecl ForwardKeyValuesSystem()
    {
        static const auto function = []() -> GetSystemFn
        {
            HMODULE module = nullptr;
            // 保留引用，确保 SDK KeyValues 的销毁晚于游戏 DLL 卸载时仍安全。
            // Retain the module through late KeyValues destruction.
            if (!GetModuleHandleExW(0, L"vstdlib.dll", &module))
                BlueTier0Binding::Fail("KeyValues requires the game's loaded vstdlib.dll.");
            const auto query = reinterpret_cast<GetSystemFn>(
                GetProcAddress(module, "KeyValuesSystem"));
            if (!query)
                BlueTier0Binding::Fail("Loaded vstdlib.dll does not export KeyValuesSystem.");
            return query;
        }();
        IKeyValuesSystem* system = function();
        if (!system)
            BlueTier0Binding::Fail("vstdlib KeyValuesSystem returned null.");
        return system;
    }
}

// MSVC x64 中 __declspec(dllimport) 的 C 函数调用使用此指针槽。
// This is a pointer slot, not a fabricated KeyValues object or vtable.
extern "C"
{
    GetSystemFn __imp_KeyValuesSystem = &ForwardKeyValuesSystem;
}
