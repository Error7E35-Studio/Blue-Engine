// Copyright (c) 2026 Error7E35 Studio (Blue Engine contributions).
// See the repository LICENSE.txt for Blue Engine licensing terms.

#include "SourceVtfLoader.h"
#include "SourceAssetTypes.h"
#include <algorithm>
#include <cstring>
#include <new>
#include <utility>

namespace BlueSource
{
    namespace
    {
        using Byte = std::uint8_t;

        // 单次加载的输出预算，避免损坏文件要求分配巨量内存。
        constexpr std::size_t MaxDecodedBytes =
            256u * 1024u * 1024u;

        constexpr std::uint32_t MaxFrames = 1024u;

        class Reader
        {
        public:
            Reader(const void* bytes, std::size_t size)
                : m_bytes(static_cast<const Byte*>(bytes)),
                m_size(size)
            {
            }

            bool Contains(std::size_t offset, std::size_t count) const
            {
                return offset <= m_size && count <= m_size - offset;
            }

            // 调用方必须先检查对应字段范围。
            Byte U8(std::size_t offset) const
            {
                return m_bytes[offset];
            }

            std::uint16_t U16(std::size_t offset) const
            {
                return static_cast<std::uint16_t>(
                    std::uint16_t(m_bytes[offset]) |
                    (std::uint16_t(m_bytes[offset + 1]) << 8));
            }

            std::uint32_t U32(std::size_t offset) const
            {
                return std::uint32_t(m_bytes[offset]) |
                    (std::uint32_t(m_bytes[offset + 1]) << 8) |
                    (std::uint32_t(m_bytes[offset + 2]) << 16) |
                    (std::uint32_t(m_bytes[offset + 3]) << 24);
            }

            const Byte* At(std::size_t offset) const
            {
                return m_bytes + offset;
            }

        private:
            const Byte* m_bytes;
            std::size_t m_size;
        };

        struct FormatInfo
        {
            TextureFormat output = TextureFormat::RGBA8;

            // 未压缩格式使用 bytesPerPixel。
            std::uint32_t bytesPerPixel = 0;

            // BC 格式使用 bytesPerBlock，每块覆盖 4x4 像素。
            std::uint32_t bytesPerBlock = 0;
        };

        bool FindFormat(std::uint32_t source, FormatInfo& info)
        {
            info = {};

            // 数值来自 SDK public/bitmap/imageformat.h。
            switch (source)
            {
            case 0:     // RGBA8888
            case 1:     // ABGR8888
            case 11:    // ARGB8888
            case 12:    // BGRA8888
            case 16:    // BGRX8888
                info.bytesPerPixel = 4;
                return true;

            case 2:     // RGB888
            case 3:     // BGR888
                info.bytesPerPixel = 3;
                return true;

            case 5:     // I8
            case 8:     // A8
                info.bytesPerPixel = 1;
                return true;

            case 6:     // IA88
                info.bytesPerPixel = 2;
                return true;

            case 13:    // DXT1
            case 20:    // DXT1_ONEBITALPHA
                info.output = TextureFormat::BC1;
                info.bytesPerBlock = 8;
                return true;

            case 14:    // DXT3
                info.output = TextureFormat::BC2;
                info.bytesPerBlock = 16;
                return true;

            case 15:    // DXT5
                info.output = TextureFormat::BC3;
                info.bytesPerBlock = 16;
                return true;

            default:
                return false;
            }
        }

        std::uint64_t ImageBytes(
            std::uint32_t width,
            std::uint32_t height,
            const FormatInfo& format)
        {
            if (format.bytesPerBlock != 0)
            {
                const std::uint64_t blocksX = (width + 3u) / 4u;
                const std::uint64_t blocksY = (height + 3u) / 4u;

                return blocksX * blocksY * format.bytesPerBlock;
            }

            return std::uint64_t(width) *
                height * format.bytesPerPixel;
        }

        void ConvertToRGBA(
            const Byte* source,
            std::size_t pixelCount,
            std::uint32_t sourceFormat,
            std::uint32_t bytesPerPixel,
            std::vector<Byte>& output)
        {
            output.resize(pixelCount * 4u);

            for (std::size_t index = 0; index < pixelCount; ++index)
            {
                const Byte* s = source + index * bytesPerPixel;
                Byte* d = output.data() + index * 4u;

                switch (sourceFormat)
                {
                case 0: // RGBA
                    d[0] = s[0];
                    d[1] = s[1];
                    d[2] = s[2];
                    d[3] = s[3];
                    break;

                case 1: // ABGR
                    d[0] = s[3];
                    d[1] = s[2];
                    d[2] = s[1];
                    d[3] = s[0];
                    break;

                case 2: // RGB
                    d[0] = s[0];
                    d[1] = s[1];
                    d[2] = s[2];
                    d[3] = 255;
                    break;

                case 3: // BGR
                    d[0] = s[2];
                    d[1] = s[1];
                    d[2] = s[0];
                    d[3] = 255;
                    break;

                case 5: // I8
                    d[0] = s[0];
                    d[1] = s[0];
                    d[2] = s[0];
                    d[3] = 255;
                    break;

                case 6: // IA88
                    d[0] = s[0];
                    d[1] = s[0];
                    d[2] = s[0];
                    d[3] = s[1];
                    break;

                case 8: // A8
                    d[0] = 255;
                    d[1] = 255;
                    d[2] = 255;
                    d[3] = s[0];
                    break;

                case 11: // ARGB
                    d[0] = s[1];
                    d[1] = s[2];
                    d[2] = s[3];
                    d[3] = s[0];
                    break;

                case 12: // BGRA
                case 16: // BGRX
                    d[0] = s[2];
                    d[1] = s[1];
                    d[2] = s[0];
                    d[3] = sourceFormat == 16 ? 255 : s[3];
                    break;
                }
            }
        }
    }

    bool LoadVtf(
        const void* bytes,
        std::size_t byteCount,
        const std::string& sourceName,
        TextureAsset& output,
        std::string& error,
        bool allowCubemap)
    {
        const auto fail = [&](const std::string& reason)
            {
                error = "VTF [" + sourceName + "]: " + reason;
                return false;
            };

        if (!bytes || byteCount < 64)
            return fail("file is too small");

        const Reader reader(bytes, byteCount);

        if (std::memcmp(bytes, "VTF\0", 4) != 0)
            return fail("invalid signature");

        const std::uint32_t major = reader.U32(4);
        const std::uint32_t minor = reader.U32(8);
        const std::uint32_t headerSize = reader.U32(12);

        if (major != 7 || minor > 5)
            return fail("unsupported version; expected PC VTF 7.0-7.5");

        const std::size_t minimumHeader = minor >= 2 ? 80u : 64u;

        if (headerSize < minimumHeader ||
            !reader.Contains(0, headerSize))
        {
            return fail("invalid or truncated header");
        }

        const std::uint32_t width = reader.U16(16);
        const std::uint32_t height = reader.U16(18);
        const std::uint32_t flags = reader.U32(20);
        const std::uint32_t frameCount = reader.U16(24);
        const std::uint16_t firstFrame = reader.U16(26);
        const std::uint32_t sourceFormat = reader.U32(52);
        const std::uint32_t mipCount = reader.U8(56);

        const std::uint32_t depth = minor >= 2
            ? reader.U16(63)
            : 1u;

        if (width == 0 || height == 0)
            return fail("zero image dimensions");

        if (frameCount == 0 || frameCount > MaxFrames)
            return fail("invalid or excessive frame count");

        const bool cube = (flags & TextureFlags::EnvMap) != 0;
        const std::uint32_t faceCount = cube ? ((minor < 5 && firstFrame != 0xffffu) ? 7u : 6u) : 1u;
        if (cube && width != height)
            return fail("cubemap faces must be square");
        if (cube && !allowCubemap)
            return fail("cubemap requires an explicit cube texture request");

        if (depth != 1)
            return fail("volume textures are not implemented yet");

        std::uint32_t maxMipCount = 1;
        for (std::uint32_t dimension = std::max(width, height);
            dimension > 1;
            dimension >>= 1)
        {
            ++maxMipCount;
        }

        if (mipCount == 0 || mipCount > maxMipCount)
            return fail("invalid mip count");

        FormatInfo format;
        if (!FindFormat(sourceFormat, format))
        {
            return fail(
                "unsupported image format " +
                std::to_string(sourceFormat));
        }

        // VTF 7.0-7.2：header -> thumbnail -> full image。
        // VTF 7.3+：优先从资源表寻找 full image 的绝对偏移。
        std::size_t imageOffset = headerSize;
        bool foundImageResource = false;

        if (minor >= 3)
        {
            const std::uint32_t resourceCount = reader.U32(68);

            if (resourceCount > 32)
                return fail("resource dictionary exceeds SDK limit");

            const std::size_t resourceEnd =
                80u + std::size_t(resourceCount) * 8u;

            if (resourceEnd > headerSize)
                return fail("resource dictionary exceeds header");

            for (std::uint32_t index = 0; index < resourceCount; ++index)
            {
                const std::size_t entry = 80u + std::size_t(index) * 8u;
                const std::uint32_t type = reader.U32(entry);

                // VTF_LEGACY_RSRC_IMAGE，低 24 位为资源类型。
                if ((type & 0x00ffffffu) != 0x30u)
                    continue;

                if (foundImageResource)
                    return fail("duplicate image resource");

                // RSRCF_HAS_NO_DATA_CHUNK 不能用于图像像素资源。
                if ((type & 0x02000000u) != 0)
                    return fail("image resource has no data chunk");

                imageOffset = reader.U32(entry + 4u);
                foundImageResource = true;
            }

            if (resourceCount != 0 && !foundImageResource)
                return fail("image resource is missing");
        }

        if (!foundImageResource)
        {
            const std::uint32_t thumbnailWidth = reader.U8(61);
            const std::uint32_t thumbnailHeight = reader.U8(62);

            if ((thumbnailWidth == 0) != (thumbnailHeight == 0))
                return fail("invalid thumbnail dimensions");

            if (thumbnailWidth != 0)
            {
                FormatInfo thumbnailFormat;
                if (!FindFormat(reader.U32(57), thumbnailFormat))
                    return fail("unsupported thumbnail format");

                const std::uint64_t thumbnailBytes = ImageBytes(
                    thumbnailWidth, thumbnailHeight, thumbnailFormat);

                if (thumbnailBytes > byteCount - imageOffset)
                    return fail("truncated thumbnail");

                imageOffset += static_cast<std::size_t>(thumbnailBytes);
            }
        }

        if (imageOffset < headerSize || imageOffset > byteCount)
            return fail("invalid image offset");

        // 分配前检查整个图像数据段和输出预算。
        std::uint64_t sourceBytes = 0;
        std::uint64_t decodedBytes = 0;

        for (std::uint32_t mip = 0; mip < mipCount; ++mip)
        {
            const std::uint32_t mipWidth = std::max(1u, width >> mip);
            const std::uint32_t mipHeight = std::max(1u, height >> mip);

            const std::uint64_t levelSourceBytes =
                ImageBytes(mipWidth, mipHeight, format);

            const std::uint64_t levelDecodedBytes =
                format.bytesPerBlock != 0
                ? levelSourceBytes
                : std::uint64_t(mipWidth) * mipHeight * 4u;

            sourceBytes += levelSourceBytes * frameCount * faceCount;
            decodedBytes += levelDecodedBytes * frameCount * faceCount;
        }

        if (sourceBytes > byteCount - imageOffset)
            return fail("truncated image data");

        if (decodedBytes > MaxDecodedBytes)
            return fail("decoded texture exceeds 256 MiB budget");

        try
        {
            TextureAsset asset;
            asset.sourceName = sourceName;
            asset.width = width;
            asset.height = height;
            asset.sourceFlags = flags;
            asset.sourceImageFormat = sourceFormat;
            asset.firstFrame = firstFrame;
            asset.format = format.output;
            asset.faceCount = faceCount;
            asset.frames.resize(frameCount * faceCount);

            for (TextureFrame& frame : asset.frames)
                frame.mips.resize(mipCount);

            std::size_t cursor = imageOffset;

            // SDK 的磁盘顺序：
            // 最小 mip -> 最大 mip；
            // 每个 mip 内依次保存各动画帧。
            for (std::uint32_t level = mipCount; level > 0; --level)
            {
                const std::uint32_t mip = level - 1u;
                const std::uint32_t mipWidth =
                    std::max(1u, width >> mip);
                const std::uint32_t mipHeight =
                    std::max(1u, height >> mip);

                const std::size_t levelBytes =
                    static_cast<std::size_t>(
                        ImageBytes(mipWidth, mipHeight, format));

                for (std::uint32_t frame = 0;
                    frame < frameCount * faceCount;
                    ++frame)
                {
                    TextureMip& destination = asset.frames[frame].mips[mip];
                    destination.width = mipWidth;
                    destination.height = mipHeight;

                    const Byte* source = reader.At(cursor);

                    if (format.bytesPerBlock != 0)
                    {
                        destination.pixels.assign(
                            source, source + levelBytes);
                    }
                    else
                    {
                        ConvertToRGBA(
                            source,
                            std::size_t(mipWidth) * mipHeight,
                            sourceFormat,
                            format.bytesPerPixel,
                            destination.pixels);
                    }

                    cursor += levelBytes;
                }
            }

            output = std::move(asset);
        }
        catch (const std::bad_alloc&)
        {
            return fail("memory allocation failed");
        }

        error.clear();
        return true;
    }
}