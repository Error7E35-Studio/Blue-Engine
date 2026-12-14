// Copyright (c) 2026 Error7E35 Studio (Blue Engine contributions).
// See the repository LICENSE.txt for Blue Engine licensing terms.

#pragma once

#include <cstdint>
#include <string>
#include <vector>

// Bridge 内部资源数据。
// 不直接通过 Engine DLL 的公开 ABI 传递这些 STL 容器。
namespace BlueSource
{
    enum class TextureFormat : std::uint8_t
    {
        RGBA8,
        BC1,    // VTF DXT1 / DXT1_ONEBITALPHA
        BC2,    // VTF DXT3
        BC3     // VTF DXT5
    };

    struct TextureMip
    {
        std::uint32_t width = 0;
        std::uint32_t height = 0;

        // RGBA8：紧密排列的 RGBA 字节。
        // BC1/2/3：原始 GPU 压缩块，不在这里解压。
        std::vector<std::uint8_t> pixels;
    };

    struct TextureFrame
    {
        // mip[0] 是最大尺寸，后续逐级缩小。
        std::vector<TextureMip> mips;
    };

    struct TextureAsset
    {
        std::string sourceName;

        std::uint32_t width = 0;
        std::uint32_t height = 0;
        std::uint32_t sourceFlags = 0;
        std::uint32_t sourceImageFormat = 0;
        std::uint16_t firstFrame = 0;

        // 每个动画帧的面数；普通纹理为 1，立方体可包含旧版球形回退面。
        // Faces per animation frame: one for 2D, optionally including the legacy sphere face.
        std::uint32_t faceCount = 1;
        TextureFormat format = TextureFormat::RGBA8;

        // 每帧各自拥有完整 mip 链。
        std::vector<TextureFrame> frames;
    };

    // 与 Source VTF 中的对应标志保持数值一致。
    // 这里只记录，具体 GPU 采样策略在渲染资源层实现。
    namespace TextureFlags
    {
        constexpr std::uint32_t PointSample = 0x00000001u;
        constexpr std::uint32_t Trilinear = 0x00000002u;
        constexpr std::uint32_t ClampS = 0x00000004u;
        constexpr std::uint32_t ClampT = 0x00000008u;
        constexpr std::uint32_t Anisotropic = 0x00000010u;
        constexpr std::uint32_t SRGB = 0x00000040u;
        constexpr std::uint32_t Normal = 0x00000080u;
        constexpr std::uint32_t NoMip = 0x00000100u;
        constexpr std::uint32_t OneBitAlpha = 0x00001000u;
        constexpr std::uint32_t EightBitAlpha = 0x00002000u;
        constexpr std::uint32_t EnvMap = 0x00004000u;
    }
}