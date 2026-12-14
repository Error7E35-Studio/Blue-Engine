// Copyright (c) 2026 Error7E35 Studio
// See the repository LICENSE.txt for Blue Engine licensing terms.

#pragma once
#include "BlueUIAPI.h"
// 独立位图格式，不暴露 VTF、ITexture 或其他 Source 类型。
// Independent bitmap formats; no VTF, ITexture or other Source types are exposed.
enum class BlueUIBitmapFormat : uint32_t
{
    RGBA8,
    Block1,
    Block2,
    Block3,
    // 保留原有格式编号；浏览器帧使用四字节 BGRA，转换后保留原始透明度。
    // Preserve existing format IDs; BGRA browser frames retain their alpha.
    BGRA8
};
struct BlueUIBitmapAPI
{
    uint32_t version, size;
    BlueUIResult(__cdecl *Decode)(BlueUIBitmapFormat, uint32_t, uint32_t, const uint8_t *, uint32_t,
                                  uint8_t *, uint32_t, uint32_t *);
};
