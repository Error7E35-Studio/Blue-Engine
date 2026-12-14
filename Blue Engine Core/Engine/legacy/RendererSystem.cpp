// Copyright (c) 2026 Error7E35 Studio
// See the repository LICENSE.txt for Blue Engine licensing terms.

#include "RendererSystem.h"
#include "BgfxRenderer.h"

// Second legacy renderer facade / 第二版旧渲染外观
// 中文：此版本增加空指针保护和相机转发，但仍忽略 api 参数、初始化失败、
// Resize 和世界网格提交。它仅用于回归对照，父目录实现才是 Engine.dll 路径。
// English: This revision adds null guards and camera forwarding but still lacks
// API selection, failure handling, resize, and world submission. It is reference only.

IRenderer* RendererSystem::s_renderer = nullptr;

void RendererSystem::Init(RenderAPI api, void* window, uint32_t w, uint32_t h)
{
    // 先写死，后面再做 api 选择
    s_renderer = new BgfxRenderer();
    s_renderer->Init(window, w, h);
}

void RendererSystem::BeginFrame()
{
    if (s_renderer)
        s_renderer->BeginFrame();
}

void RendererSystem::SetCameraMatrices(const float* view, const float* proj)
{
    if (s_renderer)
        s_renderer->SetCameraMatrices(view, proj);
}

void RendererSystem::EndFrame()
{
    if (s_renderer)
        s_renderer->EndFrame();
}

void RendererSystem::Shutdown()
{
    if (s_renderer)
    {
        s_renderer->Shutdown();
        delete s_renderer;
        s_renderer = nullptr;
    }
}
