// Copyright (c) 2026 Error7E35 Studio
// See the repository LICENSE.txt for Blue Engine licensing terms.

#pragma once

// Renderer abstraction / 渲染器抽象边界
//
// 中文：IRenderer 隔离运行时与具体图形 API。调用顺序为 Init ->
// BeginFrame/Draw/EndFrame -> Shutdown；所有指针参数只在当次调用期间借用。
// English: IRenderer isolates the runtime from a concrete graphics API. The
// lifecycle is Init -> BeginFrame/Draw/EndFrame -> Shutdown, and pointer
// arguments are borrowed only for the duration of each call.

#include <stdint.h>
#include "RenderAPI.h"

struct BspMeshData;  // 不暴露网格容器实现。/ Keep the mesh implementation private.

class IRenderer
{
public:
    virtual ~IRenderer() = default;

    virtual bool Init(
        RenderAPI api,
        void* nativeWindow,
        uint32_t width,
        uint32_t height
    ) = 0;

    virtual void Resize(uint32_t width, uint32_t height) = 0;
    // 返回实际后端支持的采样数位图，设置应用返回是否成功排入设备重置。
    // Report actual backend sample support and whether a device reset was accepted.
    virtual uint32_t VideoSampleMask() const = 0;
    virtual bool ApplyVideoSettings(uint32_t width, uint32_t height, uint32_t vsync, uint32_t samples) = 0;

    virtual void BeginFrame() = 0;

    virtual void SetCameraMatrices(
        const float* view,
        const float* proj
    ) = 0;

    virtual void DrawDebugWorld() = 0;

    virtual void DrawBspMesh(const BspMeshData& mesh) = 0;

    virtual void EndFrame() = 0;

    virtual void Shutdown() = 0;
};
