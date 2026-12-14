// Copyright (c) 2026 Error7E35 Studio
// See the repository LICENSE.txt for Blue Engine licensing terms.

#pragma once

// bgfx renderer backend / bgfx 渲染后端
//
// 中文：该类属于 MaterialSystem_bgfx。图形设备由 shaderapi 后端创建；本类负责
// 管理调试几何与 BSP 网格的 GPU 资源，并在每帧末绘制开发版水印。上层只依赖
// IRenderer，因此不会把 bgfx 类型泄漏到窗口、内容桥接或启动器边界。
// English: This renderer belongs to MaterialSystem_bgfx; Engine only uses Blue APIs.
// Device modules own native device calls; this class manages debug geometry and BSP
// meshes, and draws the developer watermark at the end of each frame. Higher
// layers depend on IRenderer so bgfx types never cross the window, bridge, or
// launcher boundaries.

#include <stdint.h>
#include <bgfx/bgfx.h>

#include "IRenderer.h"

struct BspMeshVertex;
struct BspMeshData;  // 前置声明，避免引入网格实现。/ Forward declaration keeps mesh implementation private.

class BgfxRenderer : public IRenderer
{
public:
    bool Init(
        RenderAPI api,
        void* nativeWindow,
        uint32_t width,
        uint32_t height
    ) override;

    void Resize(uint32_t width, uint32_t height) override;
    uint32_t VideoSampleMask() const override;
    bool ApplyVideoSettings(uint32_t width, uint32_t height, uint32_t vsync, uint32_t samples) override;

    void BeginFrame() override;

    void SetCameraMatrices(
        const float* view,
        const float* proj
    ) override;

    void DrawDebugWorld() override;

    void DrawBspMesh(const BspMeshData& mesh) override;

    void DrawMesh(const BspMeshVertex*, uint32_t, const uint32_t*, uint32_t);

    void EndFrame() override;

    void Shutdown() override;

private:
    // 把稳定的 Engine 枚举转换为可变的 bgfx 后端枚举。
    // Translate the stable Engine enum into bgfx's backend enum.
    bgfx::RendererType::Enum ConvertRendererType(RenderAPI api);

    bool InitDebugWorld();
    void ShutdownDebugWorld();
    void DrawWatermark();

    // Shader 文件由运行时内容布局提供；失败时返回无效句柄。
    // Runtime layout supplies shaders; failures return invalid handles.
    bgfx::ShaderHandle LoadShader(const char* name);
    bgfx::ProgramHandle LoadProgram(const char* vsName, const char* fsName);

private:
    uint32_t m_width = 0;
    uint32_t m_height = 0;

    uint32_t m_resetFlags = BGFX_RESET_VSYNC;

    bool m_initialized = false;

    bgfx::VertexLayout m_posColorLayout{};

    bgfx::ProgramHandle m_debugProgram = BGFX_INVALID_HANDLE;
    bgfx::ProgramHandle m_worldProgram = BGFX_INVALID_HANDLE;
    bgfx::ProgramHandle m_worldLitProgram = BGFX_INVALID_HANDLE;
    bgfx::ProgramHandle m_waterProgram = BGFX_INVALID_HANDLE;

    float m_view[16]{};
    float m_proj[16]{};
};
