// Copyright (c) 2026 Error7E35 Studio (Blue Engine contributions).
// See the repository LICENSE.txt for Blue Engine licensing terms.

#pragma once

#include "BlueTier0Binding.h"
#include "../../Blue Engine Core/tier0/BlueThreadCompatAPI.h"

namespace BlueThreadCompatBinding
{
    inline const BlueThreadCompatAPI& Get()
    {
        // 保留 tier0 模块引用，保证函数表在使用期间有效。
        // Retain tier0 while the API table is in use.
        static const BlueThreadCompatAPI* api = []()
            -> const BlueThreadCompatAPI*
            {
                HMODULE module = nullptr;

                if (!GetModuleHandleExW(0, L"tier0.dll", &module))
                    BlueTier0Binding::Fail("Blue tier0.dll is not loaded.");

                using QueryFn =
                    const BlueThreadCompatAPI* (__cdecl*)(
                        uint32_t, uint32_t);

                const auto query = reinterpret_cast<QueryFn>(
                    GetProcAddress(module, "BlueThreadCompat_GetAPI"));

                if (!query)
                {
                    FreeLibrary(module);
                    BlueTier0Binding::Fail(
                        "BlueThreadCompat_GetAPI is missing.");
                }

                const BlueThreadCompatAPI* result = query(
                    1u,
                    static_cast<uint32_t>(sizeof(BlueThreadCompatAPI)));

                if (!result ||
                    result->version != 1u ||
                    result->size != sizeof(BlueThreadCompatAPI) ||
                    !result->Is64BitOS ||
                    !result->CurrentThreadHandle ||
                    !result->GetPriority ||
                    !result->SetPriority ||
                    !result->SetAffinity ||
                    !result->TryEnterCritical ||
                    !result->RunGuarded)
                {
                    FreeLibrary(module);
                    BlueTier0Binding::Fail(
                        "Incompatible Blue thread compatibility API.");
                }

                // 成功后持有引用至进程退出。
                // Keep the successful binding alive until process exit.
                return result;
            }();

        return *api;
    }
}