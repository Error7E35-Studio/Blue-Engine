// Copyright (c) 2026 Error7E35 Studio (Blue Engine contributions).
// See the repository LICENSE.txt for Blue Engine licensing terms.

#pragma once

#include "SourceKeyValues.h"

#include <string>
#include <string_view>
#include <vector>

class ContentSystem;

namespace BlueSource
{
    struct MaterialAsset
    {
        // 规范化后的逻辑路径，例如 materials/brick/wall.vmt。
        std::string sourceName;

        // 实际读取来源，由 ContentSystem 提供。
        std::string sourceLocation;

        // 保留 VMT 原始 shader 名称。
        std::string shaderName;

        // 完整的 materials/... .vtf 逻辑路径。
        std::string baseTexture;
        std::string bumpMap;
        std::string detailTexture;

        // 暂时保留原始参数，后续生成纹理变换矩阵。
        std::string baseTextureTransform;

        int baseTextureFrame = 0;

        float alpha = 1.0f;

        // -1 表示 VMT 没有显式指定，交给 shader 决定。
        float alphaTestReference = -1.0f;

        bool alphaTest = false;
        bool translucent = false;
        bool additive = false;
        bool noCull = false;
        bool selfIllum = false;
        bool vertexColor = false;
        bool vertexAlpha = false;

        // 保留完整材质树，便于后续支持其他参数和 Proxies。
        KeyValuesNode definition;

        // 成功读取但尚未完全支持的内容。
        std::vector<std::string> warnings;
    };

    // 将材质/贴图名称规范化为 ContentSystem 的逻辑路径。
    //
    // 示例：
    //   brick/wall + ".vmt"
    //   -> materials/brick/wall.vmt
    //
    // 拒绝绝对路径和 ".." 路径跳转。
    bool NormalizeMaterialPath(
        std::string_view name,
        std::string_view extension,
        std::string& output,
        std::string& error);

    // 读取并解析普通 VMT。
    //
    // 支持基础参数、常见平台条件和 VMT Patch/include。
    // Patch 支持标量 insert/replace，以及嵌套 include。
    // 暂不支持嵌套块 Patch 合并、KeyValues #include/#base。
    // 成功替换 output；失败保留原 output。
    bool LoadVmt(
        const ContentSystem& content,
        const std::string& materialName,
        MaterialAsset& output,
        std::string& error);
}