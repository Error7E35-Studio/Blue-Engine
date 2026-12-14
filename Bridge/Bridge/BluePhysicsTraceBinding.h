// Copyright (c) 2026 Error7E35 Studio (Blue Engine contributions).
// See the repository LICENSE.txt for Blue Engine licensing terms.

#pragma once

#include "BlueTier0Binding.h"
#include "../../Blue Engine Core/Engine/BluePhysicsTraceAPI.h"

namespace BluePhysicsTraceBinding
{
    inline BlueTraceWorldBoxFn GetBox()
    {
        static const BlueTraceWorldBoxFn function = []()
            -> BlueTraceWorldBoxFn
            {
                HMODULE module = nullptr;

                if (!GetModuleHandleExW(0, L"Engine.dll", &module))
                    BlueTier0Binding::Fail("Engine.dll is not loaded.");

                const auto query =
                    reinterpret_cast<BlueTraceWorldBoxFn>(
                        GetProcAddress(
                            module,
                            "BlueEngine_TraceWorldBox"));

                if (!query)
                {
                    FreeLibrary(module);
                    BlueTier0Binding::Fail(
                        "BlueEngine_TraceWorldBox is missing.");
                }

                return query;
            }();

        return function;
    }

    inline BlueQueryWorldPointFn GetPoint()
    {
        static const BlueQueryWorldPointFn function = []()
            -> BlueQueryWorldPointFn
            {
                HMODULE module = nullptr;

                if (!GetModuleHandleExW(0, L"Engine.dll", &module))
                    BlueTier0Binding::Fail("Engine.dll is not loaded.");

                const auto query =
                    reinterpret_cast<BlueQueryWorldPointFn>(
                        GetProcAddress(
                            module,
                            "BlueEngine_QueryWorldPoint"));

                if (!query)
                {
                    FreeLibrary(module);
                    BlueTier0Binding::Fail(
                        "BlueEngine_QueryWorldPoint is missing.");
                }

                return query;
            }();

        return function;
    }

    inline BlueOverlapWorldBoxFn GetBoxOverlap()
    {
        static const BlueOverlapWorldBoxFn function = []()
            -> BlueOverlapWorldBoxFn
            {
                HMODULE module = nullptr;

                if (!GetModuleHandleExW(0, L"Engine.dll", &module))
                    BlueTier0Binding::Fail("Engine.dll is not loaded.");

                const auto query =
                    reinterpret_cast<BlueOverlapWorldBoxFn>(
                        GetProcAddress(
                            module,
                            "BlueEngine_OverlapWorldBox"));

                if (!query)
                {
                    FreeLibrary(module);
                    BlueTier0Binding::Fail(
                        "BlueEngine_OverlapWorldBox is missing.");
                }

                return query;
            }();

        return function;
    }

    inline BlueTraceWorldRayFn Get()
    {
        static const BlueTraceWorldRayFn function = []()
            -> BlueTraceWorldRayFn
            {
                HMODULE module = nullptr;

                if (!GetModuleHandleExW(0, L"Engine.dll", &module))
                    BlueTier0Binding::Fail("Engine.dll is not loaded.");

                const auto query =
                    reinterpret_cast<BlueTraceWorldRayFn>(
                        GetProcAddress(module, "BlueEngine_TraceWorldRay"));

                if (!query)
                {
                    FreeLibrary(module);
                    BlueTier0Binding::Fail(
                        "BlueEngine_TraceWorldRay is missing.");
                }

                return query;
            }();

        return function;
    }
}