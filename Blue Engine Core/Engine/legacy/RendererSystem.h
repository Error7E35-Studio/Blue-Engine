// Copyright (c) 2026 Error7E35 Studio
// See the repository LICENSE.txt for Blue Engine licensing terms.

#pragma once
#include "IRenderer.h"
#include <cstdint>

// Legacy static renderer facade / 旧版静态渲染外观
// 中文：生命周期要求 Init 后才能执行帧调用，最终必须 Shutdown。由于 Init
// 返回 void，调用方无法处理 GPU 初始化失败，所以新代码不得使用此契约。
// English: Frame calls require a preceding Init and a final Shutdown. Void Init
// cannot report GPU startup failure, so this contract is not used by new code.

enum class RenderAPI
{
    Auto,
    DX11,
    DX12,
    Vulkan,
    OpenGL,
    Metal
};

//  渲染系统接口，提供给外部使用

class RendererSystem
{
public:
    static void Init(RenderAPI api, void* window, uint32_t w, uint32_t h);
    static void BeginFrame();
    static void SetCameraMatrices(const float* view, const float* proj);
	static void EndFrame();
    static void Shutdown();

private:
    static IRenderer* s_renderer;
};
