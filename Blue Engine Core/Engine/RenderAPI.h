// Copyright (c) 2026 Error7E35 Studio
// See the repository LICENSE.txt for Blue Engine licensing terms.

#pragma once

// Graphics backend selection / 图形后端选择
//
// 中文：这是 Engine 内部枚举，不直接作为 DLL ABI 传递。Auto 表示由
// bgfx 根据当前操作系统与可用驱动选择后端。
// English: This internal enum is not passed directly across the DLL ABI. Auto
// delegates backend choice to bgfx based on the OS and available driver.
enum class RenderAPI
{
    // 中文：该枚举供 Engine 内部使用；公共 DLL ABI 使用 BlueRenderAPI 的显式
    // 整数值。Auto 允许 bgfx 按平台选择，其余值是强制请求，失败必须返回错误。
    // English: Internal enum; the DLL ABI uses explicit BlueRenderAPI integers.
    // Auto permits platform selection, while forced backends must report failure.
    Auto,
    D3D11,
    D3D12,
    Vulkan,
    OpenGL,
    Metal
};
