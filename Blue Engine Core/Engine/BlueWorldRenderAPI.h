// Copyright (c) 2026 Error7E35 Studio
// See the repository LICENSE.txt for Blue Engine licensing terms.

#pragma once
#include <stdint.h>

// 通用材质场景包：只有数值与借用数组，不携带 BSP/VMT/VTF 或 SDK 对象。
// Generic material scene packet: values and borrowed arrays, never source-format objects.
enum BlueWorldTextureFormat : uint32_t
{
    BlueWorldRGBA8,
    BlueWorldBC1,
    BlueWorldBC2,
    BlueWorldBC3
};
enum BlueWorldTextureFlags : uint32_t
{
    // 六个面按 +X/-X/+Y/-Y/+Z/-Z 排列，每个面内部为完整 mip 链。
    // Six faces in +X/-X/+Y/-Y/+Z/-Z order, each containing its full mip chain.
    BlueWorldCubeTexture = 0x80000000u
};
enum BlueWorldMaterialFlags : uint32_t
{
    BlueWorldAlphaTest = 1,
    BlueWorldTranslucent = 2,
    BlueWorldAdditive = 4,
    BlueWorldNoCull = 8,
    BlueWorldSky = 16,
    BlueWorldUnlit = 32,
    BlueWorldWater = 64,
    BlueWorldHalfLambert = 128,
    BlueWorldSelfIllum = 256,
    BlueWorldModulate = 512
};
struct BlueWorldRenderVertex
{
    float position[3], uv[2], lightUV[2];
};
struct BlueWorldRenderTexture
{
    uint32_t width, height, format, mips, flags;
    const uint8_t *data;
    uint32_t bytes;
};
struct BlueWorldRenderMaterial
{
    uint32_t texture, flags;
    float alpha, alphaReference;
};
struct BlueWorldRenderDraw
{
    uint32_t firstIndex, indexCount, material, lightmap;
};
struct BlueWorldRenderPacket
{
    uint32_t size;
    const BlueWorldRenderVertex *vertices;
    uint32_t vertexCount;
    const uint32_t *indices;
    uint32_t indexCount;
    const BlueWorldRenderTexture *textures;
    uint32_t textureCount;
    const BlueWorldRenderMaterial *materials;
    uint32_t materialCount;
    const BlueWorldRenderDraw *draws;
    uint32_t drawCount;
};
struct BlueWorldRenderStatus
{
    uint32_t size, ready, textures, materials, draws;
    uint64_t presentedFrames;
};
struct BlueWorldRenderAPI
{
    uint32_t size, version;
    // Replace 在渲染宿主线程同步复制/上传；成功前旧场景保持可用。
    // Replace copies/uploads on the render owner thread; preserve the old scene until success.
    uint32_t(__cdecl *Replace)(const BlueWorldRenderPacket *);
    void(__cdecl *Clear)();
    uint32_t(__cdecl *Read)(BlueWorldRenderStatus *);
    // Asynchronous readback of the engine's own framebuffer (TGA output).
    // 异步读回引擎自身的帧缓冲，输出为 TGA。
    uint32_t(__cdecl *Capture)(const char *outputPath);
};
using BlueWorldRenderGetAPIFn = const BlueWorldRenderAPI *(__cdecl *)(uint32_t, uint32_t);
