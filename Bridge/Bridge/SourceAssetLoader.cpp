// Copyright (c) 2026 Error7E35 Studio (Blue Engine contributions).
// See the repository LICENSE.txt for Blue Engine licensing terms.

#include "SourceAssetLoader.h"

#include "ContentSystem.h"
#include "SourceVtfLoader.h"

#include <exception>
#include <utility>
#include <vector>

namespace BlueSource
{
    SourceAssetLoader::SourceAssetLoader(const ContentSystem& content)
        : m_content(content)
    {
    }

    void SourceAssetLoader::Clear()
    {
        // 已经交给调用者的 shared_ptr 仍然有效。
        m_textures.clear();
    }

    bool SourceAssetLoader::LoadTexture(
        const std::string& textureName,
        std::shared_ptr<const TextureAsset>& output,
        std::string& error)
    {
        try
        {
            std::string path;

            if (!NormalizeMaterialPath(
                textureName, ".vtf", path, error))
            {
                return false;
            }

            const auto cached = m_textures.find(path);

            if (cached != m_textures.end())
            {
                output = cached->second;
                error.clear();
                return true;
            }

            std::vector<std::uint8_t> bytes;
            std::string source;

            if (!m_content.ReadFile(path, bytes, source, error))
            {
                error = path + ": " + error;
                return false;
            }

            auto texture = std::make_shared<TextureAsset>();

            // 按当前 SourceVtfLoader.cpp 的五参数签名调用。
            if (!LoadVtf(
                bytes.data(),
                bytes.size(),
                path,
                *texture,
                error))
            {
                return false;
            }

            if (texture->frames.empty())
            {
                error = path + ": texture contains no frames";
                return false;
            }

            for (const TextureFrame& frame : texture->frames)
            {
                if (frame.mips.empty())
                {
                    error = path + ": texture frame contains no mips";
                    return false;
                }
            }

            std::shared_ptr<const TextureAsset> immutable = texture;
            m_textures.emplace(path, immutable);

            output = std::move(immutable);
            error.clear();
            return true;
        }
        catch (const std::exception& e)
        {
            error = textureName + ": " + e.what();
            return false;
        }
    }

    bool SourceAssetLoader::LoadMaterial(
        const std::string& materialName,
        LoadedMaterial& output,
        std::string& error)
    {
        try
        {
            LoadedMaterial loaded;

            if (!LoadVmt(
                m_content,
                materialName,
                loaded.material,
                error))
            {
                return false;
            }

            const auto readTexture =
                [&](const std::string& path,
                    std::shared_ptr<const TextureAsset>& target,
                    const char* parameter)
                {
                    if (path.empty())
                        return true;

                    if (LoadTexture(path, target, error))
                        return true;

                    error = loaded.material.sourceName + " " +
                        parameter + ": " + error;
                    return false;
                };

            if (!readTexture(
                loaded.material.baseTexture,
                loaded.baseTexture,
                "$basetexture"))
            {
                return false;
            }

            if (!readTexture(
                loaded.material.bumpMap,
                loaded.bumpMap,
                "$bumpmap"))
            {
                return false;
            }

            if (!readTexture(
                loaded.material.detailTexture,
                loaded.detailTexture,
                "$detail"))
            {
                return false;
            }

            if (loaded.baseTexture)
            {
                const int frame = loaded.material.baseTextureFrame;

                if (frame < 0 ||
                    static_cast<std::size_t>(frame) >=
                    loaded.baseTexture->frames.size())
                {
                    error = loaded.material.sourceName +
                        ": $frame exceeds the base texture frame count";
                    return false;
                }
            }

            output = std::move(loaded);
            error.clear();
            return true;
        }
        catch (const std::exception& e)
        {
            error = materialName + ": " + e.what();
            return false;
        }
    }

    // 加载六面的 LDR 天空盒材质及其引用的纹理。
    // 此处只准备 CPU 资源；天空盒几何、方向和 GPU 提交由渲染层负责。
    // Loads the six LDR skybox materials and their referenced textures.
    // Geometry, orientation, and GPU submission belong to the rendering layer.
    bool SourceAssetLoader::LoadSkybox(
        const std::string& skyName,
        SkyboxAsset& output,
        std::string& error)
    {
        try
        {
            if (skyName.empty())
            {
                error = "skybox name is empty";
                return false;
            }

            SkyboxAsset loaded;
            loaded.name = skyName;

            // 顺序必须与 SkyboxAsset::Face 保持一致。
            // The order must match SkyboxAsset::Face.
            static const char* const suffixes[SkyboxAsset::FaceCount] =
            {
                "rt",
                "lf",
                "bk",
                "ft",
                "up",
                "dn"
            };

            for (int face = 0; face < SkyboxAsset::FaceCount; ++face)
            {
                // 输入为 worldspawn 的 skyname，例如 sky_day02_01。
                // LoadMaterial 负责补全 materials/ 前缀与 .vmt 扩展名。
                // Input is the worldspawn skyname, such as sky_day02_01.
                // LoadMaterial supplies the materials/ prefix and .vmt suffix.
                const std::string materialName =
                    std::string("skybox/") + skyName + suffixes[face];

                if (!LoadMaterial(
                    materialName,
                    loaded.faces[face],
                    error))
                {
                    error = "skybox " + skyName + " face " +
                        suffixes[face] + ": " + error;
                    return false;
                }

                // 当前 LDR 路径要求每个面都有基础纹理。
                // HDR 专用材质需要单独实现，不能当作 LDR 加载成功。
                // The current LDR path requires a base texture on every face.
                // HDR-only materials require a separate implementation.
                if (!loaded.faces[face].baseTexture)
                {
                    error = materialName +
                        ": LDR skybox face has no $basetexture";
                    return false;
                }
            }

            // 六面全部成功后再替换输出，避免返回不完整的天空盒。
            // Commit the output only after all six faces load successfully.
            output = std::move(loaded);
            error.clear();
            return true;
        }
        catch (const std::exception& e)
        {
            error = skyName + ": " + e.what();
            return false;
        }
    }

} // namespace BlueSource