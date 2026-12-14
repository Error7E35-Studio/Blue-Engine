// Copyright (c) 2026 Error7E35 Studio (Blue Engine contributions).
// See the repository LICENSE.txt for Blue Engine licensing terms.

#ifdef UNICODE
#undef UNICODE
#endif
#ifdef _UNICODE
#undef _UNICODE
#endif
#define COMPILER_MSVC 1
#define COMPILER_MSVC64 1
#define PLATFORM_64BITS 1
#include "SourceGraphicsPreferences.h"
#include "BlueGraphicsDeviceAPI.h"
#include "BlueGraphicsPreferenceAPI.h"
#include "BlueWorldServiceBinding.h"
#include "BlueTier0Binding.h"
#include "tier1/convar.h"
#include <cstring>
namespace {
std::filesystem::path file;
uint32_t selection = 0, saved = 0, active = 0;
bool dirty = false;
const BlueGraphicsPreferenceAPI& Preferences()
{
    return BlueWorldServiceBinding::Acquire<BlueGraphicsPreferenceAPI>("BlueEngine_GetGraphicsPreferenceAPI", 1);
}
}
void BlueBridge_ConfigureGraphicsPreferences(const std::filesystem::path& gameDirectory)
{
    file = gameDirectory / L"cfg" / L"graphics_api.cfg";
    BlueGraphicsDeviceInfo info{sizeof(info)};
    const auto& device = BlueWorldServiceBinding::Acquire<BlueGraphicsDeviceAPI>("BlueEngine_GetGraphicsDeviceAPI", 1);
    if (device.Read(&info) != BlueEntityResult::Ok) return;
    active = info.backend;
    saved = active;
    Preferences().Read(file.c_str(), &saved);
    selection = saved;
    dirty = false;
}
uint32_t BlueBridge_CurrentGraphicsPreference() { return selection; }
bool BlueBridge_SelectGraphicsPreference(uint32_t backend)
{
    if (backend != 11 && backend != 12 && backend != 20 && backend != 30) return false;
    BlueGraphicsDeviceInfo info{sizeof(info)};
    const auto& api = BlueWorldServiceBinding::Acquire<BlueGraphicsDeviceAPI>("BlueEngine_GetGraphicsDeviceAPI", 1);
    if (api.Read(&info) != BlueEntityResult::Ok) return false;
    // 当前 Engine 的 DX12 创建设备最低要求为 FL12_1；不能给不支持的设备保存这个选择。
    // This Engine requires FL12_1 for DX12; do not persist an unsupported choice.
    if (backend == 12 && info.backend != 12 && info.adapterFeatureLevel && info.adapterFeatureLevel < 0xc100) return false;
    selection = backend;
    dirty = selection != saved;
    return true;
}
bool BlueBridge_CommitGraphicsPreference(bool showNotice)
{
    if (!dirty) return true;
    if (file.empty() || Preferences().Write(file.c_str(), selection) != BlueEntityResult::Ok) return false;
    saved = selection;
    dirty = false;
    // 只有真实保存成功且与运行中的 API 不同，才提示重启；不强制退出游戏。
    // Notify only after a successful save that differs from the active API; never force quit.
    if (saved != active)
    {
        BlueTier0Binding::Get().WriteText(BlueTier0LogLevel::Info, "Graphics", "Graphics API saved; restart required.");
        if (showNotice)
            BlueBridge_ShowGraphicsRestartNotice();
    }
    return true;
}
void BlueBridge_CancelGraphicsPreference() { selection = saved; dirty = false; }
uint32_t BlueBridge_GraphicsPreferenceCommand(const CCommand& command, bool trusted)
{
    if (!command.ArgC() || (_stricmp(command[0], "graphics_api") && _stricmp(command[0], "Graphics_API"))) return 0;
    if (!trusted || command.ArgC() != 2) return 2;
    const uint32_t backend = !_stricmp(command[1], "DX11") ? 11u : !_stricmp(command[1], "DX12") ? 12u : !_stricmp(command[1], "OpenGL") ? 20u : !_stricmp(command[1], "Vulkan") ? 30u : 0u;
    return BlueBridge_SelectGraphicsPreference(backend) && BlueBridge_CommitGraphicsPreference() ? 1u : 2u;
}
