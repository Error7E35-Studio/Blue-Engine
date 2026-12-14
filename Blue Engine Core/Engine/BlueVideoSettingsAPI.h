// Copyright (c) 2026 Error7E35 Studio
// See the repository LICENSE.txt for Blue Engine licensing terms.

#pragma once
#include "BlueEntityAPI.h"

// 独立的视频设置 ABI；Source 类型仅留在 Bridge。
// Independent video settings ABI; Source types stay exclusively in Bridge.
enum class BlueVideoMode : uint32_t { Windowed, Fullscreen, Borderless };
struct BlueVideoSettings
{
    uint32_t size;
    uint32_t width, height;
    BlueVideoMode mode;
    uint32_t vsync, samples, refresh;
};
struct BlueVideoStatus
{
    uint32_t size, ready, pending, generation, sampleMask;
    BlueEntityResult lastResult;
    BlueVideoSettings active, requested;
};
struct BlueVideoSettingsAPI
{
    uint32_t size, version;
    BlueEntityResult(__cdecl* Read)(BlueVideoStatus*);
    // 只排队，实际 GLFW/bgfx 操作在下一次 Engine 帧边界执行。
    // Only queue here; apply GLFW/bgfx changes at the next Engine frame boundary.
    BlueEntityResult(__cdecl* Request)(const BlueVideoSettings*);
    BlueEntityResult(__cdecl* ConfigureFile)(const wchar_t*);
    BlueEntityResult(__cdecl* Save)();
};
