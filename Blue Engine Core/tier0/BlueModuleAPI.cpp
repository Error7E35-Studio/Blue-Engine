// Copyright (c) 2026 Error7E35 Studio
// See the repository LICENSE.txt for Blue Engine licensing terms.

// 模块加载和 OS 引用计数归原生 tier0，兼容层只持有不透明句柄。
// Native tier0 owns OS module loading/reference counts; adapters hold opaque handles.
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include "BlueModuleAPI.h"
#include "include/Platform.h"
#include <filesystem>
#include <fstream>
#include <map>
#include <mutex>

#if defined(_M_IX86) && !defined(BLUE_TIER0_STATIC)
#pragma comment(linker, "/EXPORT:BlueModule_GetAPI=_BlueModule_GetAPI")
#endif

namespace
{
std::mutex mutex;
std::map<HMODULE, uint32_t> references;

uint32_t Validate(const std::filesystem::path& path)
{
    if (!path.is_absolute() || _wcsicmp(path.extension().c_str(), L".dll"))
        return ERROR_INVALID_NAME;
    std::ifstream input(path, std::ios::binary);
    if (!input) return ERROR_FILE_NOT_FOUND;
    IMAGE_DOS_HEADER dos{};
    input.read(reinterpret_cast<char*>(&dos), sizeof(dos));
    if (!input || dos.e_magic != IMAGE_DOS_SIGNATURE || dos.e_lfanew < sizeof(dos) ||
        dos.e_lfanew > 16 * 1024 * 1024)
        return ERROR_BAD_EXE_FORMAT;
    input.seekg(dos.e_lfanew);
    DWORD signature = 0;
    IMAGE_FILE_HEADER header{};
    input.read(reinterpret_cast<char*>(&signature), sizeof(signature));
    input.read(reinterpret_cast<char*>(&header), sizeof(header));
    if (!input || signature != IMAGE_NT_SIGNATURE || !(header.Characteristics & IMAGE_FILE_DLL))
        return ERROR_BAD_EXE_FORMAT;
#if defined(_M_X64)
    constexpr WORD machine = IMAGE_FILE_MACHINE_AMD64;
#elif defined(_M_IX86)
    constexpr WORD machine = IMAGE_FILE_MACHINE_I386;
#elif defined(_M_ARM64)
    constexpr WORD machine = IMAGE_FILE_MACHINE_ARM64;
#else
    constexpr WORD machine = IMAGE_FILE_MACHINE_UNKNOWN;
#endif
    return header.Machine == machine ? ERROR_SUCCESS : ERROR_BAD_EXE_FORMAT;
}

uint32_t __cdecl Load(const wchar_t* filename, void** output)
{
    if (!output) return ERROR_INVALID_PARAMETER;
    *output = nullptr;
    if (!filename || !*filename) return ERROR_INVALID_PARAMETER;
    HMODULE module = nullptr;
    try
    {
        const auto path = std::filesystem::path(filename).lexically_normal();
        if (const uint32_t error = Validate(path)) return error;
        // 仅使用绝对模块目录与宿主登记的 DLL 目录解析依赖。
        // Resolve dependencies through the absolute module directory and host DLL roots.
        module = LoadLibraryExW(path.c_str(), nullptr,
            LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR | LOAD_LIBRARY_SEARCH_DEFAULT_DIRS);
        if (!module) return GetLastError();
        {
            std::lock_guard<std::mutex> lock(mutex);
            ++references[module];
        }
        *output = module;
        return ERROR_SUCCESS;
    }
    catch (...)
    {
        if (module) FreeLibrary(module);
        return ERROR_NOT_ENOUGH_MEMORY;
    }
}

uint32_t __cdecl Release(void* value)
{
    const auto module = static_cast<HMODULE>(value);
    {
        std::lock_guard<std::mutex> lock(mutex);
        auto it = references.find(module);
        if (it == references.end()) return ERROR_INVALID_HANDLE;
        if (!--it->second) references.erase(it);
    }
    // DLL 析构可能重入服务，不能持有表锁调用 FreeLibrary。
    // DLL destructors may reenter; never hold the table lock across FreeLibrary.
    return FreeLibrary(module) ? ERROR_SUCCESS : GetLastError();
}

void* __cdecl Symbol(void* value, const char* name)
{
    if (!value || !name || !*name) return nullptr;
    std::lock_guard<std::mutex> lock(mutex);
    const auto module = static_cast<HMODULE>(value);
    return references.find(module) == references.end() ? nullptr :
        reinterpret_cast<void*>(GetProcAddress(module, name));
}
const BlueModuleAPI api{sizeof(BlueModuleAPI), 1, Load, Release, Symbol};
}

extern "C" BLUE_TIER0_API const BlueModuleAPI* __cdecl
BlueModule_GetAPI(uint32_t version, uint32_t size)
{
    return version == api.version && size == api.size ? &api : nullptr;
}
