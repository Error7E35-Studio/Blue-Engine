// Copyright (c) 2026 Error7E35 Studio (Blue Engine contributions).
// See the repository LICENSE.txt for Blue Engine licensing terms.

#pragma once

#include "SourceAssetTypes.h"
#include "SourceVmtLoader.h"

#include <array>
#include <memory>
#include <string>
#include <unordered_map>

class ContentSystem;

namespace BlueSource
{
    struct LoadedMaterial
    {
        MaterialAsset material;

        std::shared_ptr<const TextureAsset> baseTexture;
        std::shared_ptr<const TextureAsset> bumpMap;
        std::shared_ptr<const TextureAsset> detailTexture;
    };

    struct SkyboxAsset
    {
        enum Face
        {
            Right = 0,
            Left,
            Back,
            Front,
            Up,
            Down,
            FaceCount
        };

        std::string name;

        // rt、lf、bk、ft、up、dn。
        // 这只是资源索引，GPU 绘制时还需分别设置面方向和 UV。
        std::array<LoadedMaterial, FaceCount> faces;
    };

    class SourceAssetLoader
    {
    public:
        // content 必须比加载器活得更久。
        explicit SourceAssetLoader(const ContentSystem& content);

        // 切图、修改挂载路径或重新加载资源后调用。
        void Clear();

        bool LoadTexture(
            const std::string& textureName,
            std::shared_ptr<const TextureAsset>& output,
            std::string& error);

        bool LoadMaterial(
            const std::string& materialName,
            LoadedMaterial& output,
            std::string& error);

        // 当前实现 LDR 六面天空资源加载。
        // 不等同于 3D skybox，也不处理 HDR 压缩天空解码。
        bool LoadSkybox(
            const std::string& skyName,
            SkyboxAsset& output,
            std::string& error);

    private:
        const ContentSystem& m_content;

        std::unordered_map<
            std::string,
            std::shared_ptr<const TextureAsset>> m_textures;
    };
}