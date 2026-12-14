// Copyright (c) 2026 Error7E35 Studio
// See the repository LICENSE.txt for Blue Engine licensing terms.

#include "RendererSystem.h"
#include "BgfxRenderer.h"

#include <bgfx/bgfx.h>

// First renderer facade prototype / 第一版渲染外观原型
// 中文：该历史实现不检查 Init 失败，重复初始化会泄漏，各帧调用也不检查
// 空指针。它不参与当前构建；活动 RendererSystem 已提供可重入初始化与幂等退出。
// English: This historical facade ignores startup failure, leaks on repeated
// initialization, and lacks null guards. The active facade fixes these lifecycle issues.

bgfx::RendererType::Enum ToBgfx(RenderAPI api)
{
    // Count 是未知/自动选择哨兵，不是可创建的图形后端。
    // Count is a sentinel for unknown/automatic selection, not a backend.
    switch (api)
    {
    case RenderAPI::DX11:   return bgfx::RendererType::Direct3D11;
    case RenderAPI::DX12:   return bgfx::RendererType::Direct3D12;
    case RenderAPI::Vulkan: return bgfx::RendererType::Vulkan;
    case RenderAPI::OpenGL: return bgfx::RendererType::OpenGL;
    case RenderAPI::Metal:  return bgfx::RendererType::Metal;
    default:                return bgfx::RendererType::Count;
    }
}

IRenderer* RendererSystem::s_renderer = nullptr;

void RendererSystem::Init(RenderAPI api, void* window, uint32_t w, uint32_t h)
{
    // 现在只有 bgfx
    s_renderer = new BgfxRenderer();

    s_renderer->Init(window, w, h);
}

void RendererSystem::BeginFrame()
{
    s_renderer->BeginFrame();
}

void RendererSystem::EndFrame()
{
    s_renderer->EndFrame();
}

void RendererSystem::Shutdown()
{
    s_renderer->Shutdown();
    delete s_renderer;
}
