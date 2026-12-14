// Copyright (c) 2026 Error7E35 Studio
// See the repository LICENSE.txt for Blue Engine licensing terms.

#define WIN32_LEAN_AND_MEAN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include "BlueGraphicsAdapterAPI.h"
#include "BlueBgfxDeviceLifecycle.h"
#include "BlueGraphicsDeviceAPI.h"
#include "BlueMaterialCatalogAPI.h"
#include <cstring>
#include <set>
#include <tuple>
#include <vector>
BlueEntityResult BlueReadRenderDevice(BlueRenderDeviceInfo *);
void *BlueGetInputHostWindow();
namespace
{
using R = BlueEntityResult;
R __cdecl Current(BlueGraphicsAdapterInfo* output){return BlueBgfxReadAdapter(output);}
MONITORINFOEXW Monitor()
{
    MONITORINFOEXW info{};
    info.cbSize = sizeof(info);
    GetMonitorInfoW(MonitorFromWindow(static_cast<HWND>(BlueGetInputHostWindow()), MONITOR_DEFAULTTOPRIMARY),
                    reinterpret_cast<MONITORINFO *>(&info));
    return info;
}
R __cdecl Modes(BlueGraphicsMode *out, uint32_t capacity, uint32_t *count)
{
    if (!count || (!out && capacity))
        return R::InvalidArgument;
    try
    {
        const auto monitor = Monitor();
        if (!*monitor.szDevice)
            return R::NotReady;
        std::vector<BlueGraphicsMode> modes;
        std::set<std::tuple<int, int, int>> unique;
        for (DWORD n = 0;; ++n)
        {
            DEVMODEW mode{};
            mode.dmSize = sizeof(mode);
            if (!EnumDisplaySettingsW(monitor.szDevice, n, &mode))
                break;
            if (mode.dmBitsPerPel != 32)
                continue;
            const auto key =
                std::make_tuple(int(mode.dmPelsWidth), int(mode.dmPelsHeight), int(mode.dmDisplayFrequency));
            if (unique.insert(key).second)
                modes.push_back(
                    {int(mode.dmPelsWidth), int(mode.dmPelsHeight), int(mode.dmDisplayFrequency), 32});
        }
        *count = uint32_t(modes.size());
        if (capacity < *count)
            return R::BufferTooSmall;
        if (*count)
            std::memcpy(out, modes.data(), modes.size() * sizeof(modes[0]));
        return R::Ok;
    }
    catch (...)
    {
        return R::AllocationFailed;
    }
}
R __cdecl Desktop(BlueGraphicsMode *out)
{
    if (!out)
        return R::InvalidArgument;
    const auto monitor = Monitor();
    DEVMODEW mode{};
    mode.dmSize = sizeof(mode);
    if (!*monitor.szDevice || !EnumDisplaySettingsW(monitor.szDevice, ENUM_CURRENT_SETTINGS, &mode))
        return R::NotReady;
    *out = {int(mode.dmPelsWidth), int(mode.dmPelsHeight), int(mode.dmDisplayFrequency),
            int(mode.dmBitsPerPel)};
    return R::Ok;
}
const BlueGraphicsAdapterAPI api{sizeof(api), 1, Current, Modes, Desktop};
} // namespace
extern "C" __declspec(dllexport)
const BlueGraphicsAdapterAPI *__cdecl BlueEngine_GetGraphicsAdapterAPI(uint32_t version, uint32_t size)
{
    return version == 1 && size == sizeof(api) ? &api : nullptr;
}

namespace { BlueEntityResult __cdecl ReadGraphicsDevice(BlueGraphicsDeviceInfo* output){return BlueBgfxReadGraphicsDevice(output);}
const BlueGraphicsDeviceAPI deviceAPI{sizeof(deviceAPI),1,ReadGraphicsDevice}; }
extern "C" __declspec(dllexport) const BlueGraphicsDeviceAPI* __cdecl BlueEngine_GetGraphicsDeviceAPI(uint32_t v,uint32_t n){return v==1&&n==sizeof(deviceAPI)?&deviceAPI:nullptr;}
