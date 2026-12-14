// Copyright (c) 2026 Error7E35 Studio (Blue Engine contributions).
// See the repository LICENSE.txt for Blue Engine licensing terms.

// 原版平台模块的路径与 SDK 句柄适配；真实加载由原生 BlueModuleAPI 执行。
// Adapt platform-module paths/SDK handles; native BlueModuleAPI performs actual loading.
#include "SourceModuleLoader.h"
#include "BlueModuleAPI.h"
#include "BlueTier0Binding.h"
#include "ContentSystem.h"
#include <filesystem>
#include <map>
#include <set>
#include <string>
#include <vector>

const ContentSystem* BlueBridge_GetConfiguredServerContent();

namespace
{
struct Module
{
    uint32_t clients = 0;
    std::filesystem::path path;
};
// 这些入口与 SDK/VGUI 一样在宿主线程串行调用。
// These entry points run serially on the SDK/VGUI host thread.
std::map<void*, Module> modules;
const BlueModuleAPI& Native()
{
    static const BlueModuleAPI* api = []()
    {
        HMODULE tier0 = nullptr;
        if (!GetModuleHandleExW(0, L"tier0.dll", &tier0))
            BlueTier0Binding::Fail("Module loader: native tier0.dll is not loaded.");
        const auto query = reinterpret_cast<BlueModuleGetAPIFn>(GetProcAddress(tier0, "BlueModule_GetAPI"));
        const auto* value = query ? query(1, sizeof(BlueModuleAPI)) : nullptr;
        if (!value || value->version != 1 || value->size != sizeof(*value) ||
            !value->Load || !value->Release || !value->Symbol)
            BlueTier0Binding::Fail("Module loader: deploy tier0.dll with BlueModule_GetAPI.");
        return value;
    }();
    return *api;
}
std::string UTF8(const std::filesystem::path& path)
{
    const auto bytes = path.u8string();
    return {reinterpret_cast<const char*>(bytes.data()), bytes.size()};
}
void Log(BlueTier0LogLevel level, const std::string& text)
{
    BlueTier0Binding::Get().WriteText(level, "PlatformModules", text.c_str());
}
std::filesystem::path HostBin()
{
    HMODULE self = nullptr;
    if (!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS |
                               GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                           reinterpret_cast<LPCWSTR>(&HostBin), &self))
        return {};
    wchar_t buffer[32768]{};
    const DWORD n = GetModuleFileNameW(self, buffer, DWORD(std::size(buffer)));
    return !n || n >= std::size(buffer) ? std::filesystem::path{} :
        std::filesystem::path(std::wstring(buffer, n)).parent_path();
}
bool Inside(const std::filesystem::path& child, const std::filesystem::path& root)
{
    auto ci = child.begin();
    for (auto ri = root.begin(); ri != root.end(); ++ri, ++ci)
        if (ci == child.end() || _wcsicmp(ci->c_str(), ri->c_str())) return false;
    return true;
}
}

CSysModule* BlueBridge_LoadFileSystemModule(const char* filename, const char* pathID, bool validated)
{
    if (!filename || !*filename) return nullptr;
    try
    {
        const std::string bytes(filename);
        const std::filesystem::path name(std::u8string(
            reinterpret_cast<const char8_t*>(bytes.data()), bytes.size()));
        if (_wcsicmp(name.extension().c_str(), L".dll"))
        {
            Log(BlueTier0LogLevel::Error, "Module name must end in .dll: " + bytes);
            return nullptr;
        }
        for (const auto& part : name)
            if (part == L"..") return nullptr;

        std::vector<std::filesystem::path> roots;
        if (const auto bin = HostBin(); !bin.empty()) roots.push_back(bin);
        if (const auto* content = BlueBridge_GetConfiguredServerContent())
        {
            auto gameBin = content->GetDiscovery().gameDirectory / L"bin";
#if defined(_WIN64)
            gameBin /= L"x64";
#endif
            roots.push_back(gameBin);
            const auto view = content->SelectPaths(pathID, false, true);
            for (const auto& mount : view.SearchMounts())
                if (mount.kind == ContentSystem::Mount::Kind::Directory)
                {
                    roots.push_back(mount.path / L"bin");
                    roots.push_back(mount.path);
                }
        }
        // 验证模式：已登记目录内的实际 PE DLL、进程位数及 CreateInterface。
        // Validated mode checks registered paths, a matching PE DLL and CreateInterface.
        // 这是 Blue 的本地模块策略，不声称进行了 Valve/Steam 的签名认证。
        // This is Blue local-module validation, not Valve/Steam signature certification.
        std::set<std::wstring> tried;
        for (const auto& root : roots)
        {
            std::error_code error;
            const auto canonicalRoot = std::filesystem::weakly_canonical(root, error);
            if (error) continue;
            const auto candidate = std::filesystem::weakly_canonical(
                name.is_absolute() ? name : canonicalRoot / name, error);
            if (error || (validated && !Inside(candidate, canonicalRoot)) ||
                !std::filesystem::is_regular_file(candidate, error) || error ||
                !tried.insert(candidate.wstring()).second)
                continue;

            void* module = nullptr;
            const uint32_t status = Native().Load(candidate.c_str(), &module);
            if (status)
            {
                Log(BlueTier0LogLevel::Error, "Load failed: " + UTF8(candidate) +
                    "; Windows error=" + std::to_string(status));
                return nullptr;
            }
            if (validated && !Native().Symbol(module, "CreateInterface"))
            {
                Native().Release(module);
                Log(BlueTier0LogLevel::Error, "CreateInterface is missing: " + UTF8(candidate));
                return nullptr;
            }
            auto it = modules.find(module);
            if (it == modules.end())
            {
                // 额外保留代码引用；SDK 请求卸载后仍可能有延迟面板回调。
                // Pin the code across SDK unload requests and deferred panel callbacks.
                void* retained = nullptr;
                const auto retainedStatus = Native().Load(candidate.c_str(), &retained);
                if (retainedStatus || retained != module)
                {
                    if (retained) Native().Release(retained);
                    Native().Release(module);
                    return nullptr;
                }
                try { it = modules.emplace(module, Module{0, candidate}).first; }
                catch (...) { Native().Release(retained); Native().Release(module); throw; }
            }
            ++it->second.clients;
            Log(BlueTier0LogLevel::Info, "Loaded actual module: " + UTF8(candidate));
            return reinterpret_cast<CSysModule*>(module);
        }
        Log(BlueTier0LogLevel::Error, "Module not found in registered paths: " + bytes);
    }
    catch (const std::exception& error) { Log(BlueTier0LogLevel::Error, error.what()); }
    return nullptr;
}

void BlueBridge_UnloadFileSystemModule(CSysModule* module)
{
    if (!module) return;
    auto it = modules.find(reinterpret_cast<void*>(module));
    if (it == modules.end() || !it->second.clients)
    {
        Log(BlueTier0LogLevel::Error, "Unload requested for an unowned module reference.");
        return;
    }
    --it->second.clients;
    Native().Release(reinterpret_cast<void*>(module));
}

void BlueBridge_ReleaseFileSystemModuleCode()
{
    // 必须在 GameUI 已关闭、VGUI 已销毁且 GameUI 物理卸载之后调用。
    // Call after GameUI shutdown, VGUI destruction and physical GameUI unload.
    auto retained = std::move(modules);
    modules.clear();
    for (const auto& entry : retained)
    {
        for (uint32_t n = 0; n <= entry.second.clients; ++n)
            Native().Release(entry.first);
        Log(BlueTier0LogLevel::Info, "Released module code: " + UTF8(entry.second.path));
    }
}
