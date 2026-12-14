// Copyright (c) 2026 Error7E35 Studio
// See the repository LICENSE.txt for Blue Engine licensing terms.

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <bx/platform.h> // Define compiler ABI before bgfx's patched DirectX headers.
#include <windows.h>
#include <d3d11.h>
#include <d3d12.h>
#include <initializer_list>
#include "bgfx_p.h"
#include <bgfx/platform.h>
uint32_t BlueNativeSampleMask()
{
    uint32_t mask = 1u << 1;
    const auto* internal = bgfx::getInternalData();
    if (!internal || !internal->context) return mask;
    // 同时检查颜色和深度格式，不能仅凭 UI 的选项假定设备支持某个采样数。
    // Check color and depth formats; a UI option does not prove hardware support.
    for (uint32_t samples : {2u, 4u, 8u, 16u})
    {
        bool supported = true;
        for (auto format : {DXGI_FORMAT_R8G8B8A8_UNORM, DXGI_FORMAT_B8G8R8A8_UNORM, DXGI_FORMAT_D24_UNORM_S8_UINT})
        {
            if (bgfx::getRendererType() == bgfx::RendererType::Direct3D12)
            {
                D3D12_FEATURE_DATA_MULTISAMPLE_QUALITY_LEVELS levels{};
                levels.Format = format;
                levels.SampleCount = samples;
                supported = supported && SUCCEEDED(static_cast<ID3D12Device*>(internal->context)->CheckFeatureSupport(
                    D3D12_FEATURE_MULTISAMPLE_QUALITY_LEVELS, &levels, sizeof(levels))) && levels.NumQualityLevels;
            }
            else if (bgfx::getRendererType() == bgfx::RendererType::Direct3D11)
            {
                UINT levels = 0;
                supported = supported && SUCCEEDED(static_cast<ID3D11Device*>(internal->context)->CheckMultisampleQualityLevels(
                    format, samples, &levels)) && levels;
            }
            else supported = false;
        }
        if (supported) mask |= 1u << samples;
    }
    return mask;
}
