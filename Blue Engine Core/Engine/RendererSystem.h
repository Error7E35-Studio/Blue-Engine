// Copyright (c) 2026 Error7E35 Studio
// See the repository LICENSE.txt for Blue Engine licensing terms.

#pragma once

// Renderer facade / 渲染器外观层
//
// 中文：RendererSystem 维护单个 IRenderer 实例，给运行时提供稳定的静态
// 调用点。Init 可重入且会先释放旧后端；Shutdown 必须允许多次调用，
// 以便正常退出与崩溃处理共用。
// English: RendererSystem owns exactly one IRenderer and provides stable static
// entry points. Init releases an old backend first; Shutdown is idempotent so
// normal exit and crash handling can share it.

#include <stdint.h>
#include "RenderAPI.h"
#include "IRenderer.h"   // DrawBspMesh inline 函数体需要 IRenderer 完整定义

struct BspMeshData;  // 仅借用，所有权仍在运行时。/ Borrowed; runtime retains ownership.

class RendererSystem
{
public:
    static bool Init(
        RenderAPI api,
        void* nativeWindow,
        uint32_t width,
        uint32_t height
    );

    static void Resize(uint32_t width, uint32_t height);
    static uint32_t VideoSampleMask();
    static bool ApplyVideoSettings(uint32_t width, uint32_t height, uint32_t vsync, uint32_t samples);

    static void BeginFrame();

    static void SetCameraMatrices(
        const float* view,
        const float* proj
    );

    static void DrawDebugWorld();

    // header-inline 实现,避免 MSVC header unit (ANON OBJECT obj) 吞掉
    // class static 成员符号导致 unresolved external
    inline static void DrawBspMesh(const BspMeshData& mesh)
    {
        if (s_renderer) {
            s_renderer->DrawBspMesh(mesh);
        }
    }

    static void EndFrame();

    static void Shutdown();

    static bool IsInitialized();

private:
    static IRenderer* s_renderer;
};
