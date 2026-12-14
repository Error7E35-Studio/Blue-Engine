// Copyright (c) 2026 Error7E35 Studio
// See the repository LICENSE.txt for Blue Engine licensing terms.

#pragma once

// Static world mesh cache / 静态世界网格缓存
//
// 中文：输入可来自任意资源导入器，Engine 不关心源文件格式。容器拥有
// CPU 端数据；BgfxRenderer 在提交时仅借用，不得保存 vector 内部指针。
// English: Input may come from any importer and Engine does not know the source
// format. This container owns CPU-side data; BgfxRenderer borrows it during
// submission and must not retain vector storage pointers.

#include <vector>
#include <cstdint>

// 当前提交给 bgfx 的顶点格式：
//   pos    (float[3])       offset 0
//   color  (uint8 RGBA[4])  offset 12
// total = 16 bytes
struct BspMeshVertex
{
    float pos[3];
    uint8_t color[4];
};
static_assert(sizeof(BspMeshVertex) == 16, "BspMeshVertex must be 16 bytes");

// 顶点暂不共享，以简化导入和调试。/ Vertices are currently unshared for simple importing/debugging.
struct BspMeshData
{
    std::vector<BspMeshVertex> vertices;
    std::vector<uint32_t> indices;          // 32-bit indices
    uint32_t faceCountEmitted = 0;
    uint32_t faceCountSkipped = 0;
    uint32_t triCount = 0;
};
