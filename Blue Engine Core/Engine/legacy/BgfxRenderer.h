// Copyright (c) 2026 Error7E35 Studio
// See the repository LICENSE.txt for Blue Engine licensing terms.

#pragma once
#include <cstdio>
// Legacy bgfx renderer declaration / 旧版 bgfx 渲染器声明
// 中文：这是早期渲染接口的历史快照，仅供迁移与行为对照，不属于当前
// Engine.dll 活动路径。对象拥有 bgfx 句柄但不拥有平台窗口；Shutdown 必须
// 释放全部 GPU 资源。新代码使用上级目录的 BgfxRenderer。
// English: Historical renderer contract for migration/reference only. It owns
// bgfx handles but not the platform window. Active code uses ../BgfxRenderer.h.
#include <cstdint>
#include "IRenderer.h"
#include <bgfx/bgfx.h>


class BgfxRenderer : public IRenderer
{
public:
    void Init(void* window, uint32_t w, uint32_t h) override;
    void BeginFrame() override;
    void SetCameraMatrices(const float* view, const float* proj) override;
    void EndFrame() override;
    void Shutdown() override;

private:
    uint32_t m_width = 0;
    uint32_t m_height = 0;

    bgfx::VertexLayout m_layout;

    bgfx::VertexBufferHandle m_vbh = BGFX_INVALID_HANDLE;
    bgfx::IndexBufferHandle m_ibh = BGFX_INVALID_HANDLE;
    bgfx::ProgramHandle m_program = BGFX_INVALID_HANDLE;
};
