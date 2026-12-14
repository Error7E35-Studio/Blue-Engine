// Copyright (c) 2026 Error7E35 Studio
// See the repository LICENSE.txt for Blue Engine licensing terms.

#pragma once

// Legacy in-Engine BSP loader / 引擎内部的旧 BSP 加载器
//
// 中文：该接口仅保留给旧调试路径。新的独立 Engine 流程应由 Bridge
// 解析 BSP/VPK，然后通过 BlueWorldMeshData 交付通用网格，不应让 Engine.dll
// 了解 Source 文件系统。
// English: This interface remains for legacy debug paths only. New standalone
// flow parses BSP/VPK in Bridge and submits generic BlueWorldMeshData, keeping
// Engine.dll unaware of the Source filesystem.

#include "BspTypes.h"

#include <string>

namespace BspLoader
{
    // 加载 .bsp 到 BspLevelData；false 表示 magic/version/IO 错误。
    // Load .bsp into BspLevelData; false means magic, version, or I/O failure.
    bool LoadFromFile(const char* filePath, BspLevelData& outData);

    // 从 entityData 解析第一个 info_player_start。/ Parse the first info_player_start.
    // 失败时用 models[0].origin 与零角度。/ Falls back to model origin and zero angles.
    BspPlayerStart ParsePlayerStart(const BspLevelData& data);

    // 取第 i 个 texdata 的材质名字(string table lookup)
    std::string GetTextureName(const BspLevelData& data, int texdataIndex);
}
