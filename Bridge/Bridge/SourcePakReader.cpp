// Copyright (c) 2026 Error7E35 Studio (Blue Engine contributions).
// See the repository LICENSE.txt for Blue Engine licensing terms.

#include "SourcePakReader.h"

#include <cstring>
#include <limits>
#include <stdexcept>
#include <utility>

// 只需要 stb 的 zlib/DEFLATE 解码功能。
// static 实现避免与项目中其他 stb_image 实例冲突。
#define STB_IMAGE_STATIC
#define STB_IMAGE_IMPLEMENTATION
#define STBI_NO_STDIO
#define STBI_NO_LINEAR
#define STBI_NO_HDR
#define STBI_ONLY_PNG
#include "../../Blue Engine Core/thirdparty/stb/stb-master/stb_image.h"

namespace
{
    using Byte = std::uint8_t;

    std::uint16_t U16(const Byte* p)
    {
        return static_cast<std::uint16_t>(
            std::uint16_t(p[0]) |
            (std::uint16_t(p[1]) << 8));
    }

    std::uint32_t U32(const Byte* p)
    {
        return std::uint32_t(p[0]) |
            (std::uint32_t(p[1]) << 8) |
            (std::uint32_t(p[2]) << 16) |
            (std::uint32_t(p[3]) << 24);
    }

    void Require(bool valid, const char* message)
    {
        if (!valid)
            throw std::runtime_error(message);
    }

    bool Fits(std::size_t offset, std::size_t count, std::size_t size)
    {
        return offset <= size && count <= size - offset;
    }

    std::uint32_t Crc32(const std::vector<Byte>& bytes)
    {
        std::uint32_t crc = 0xffffffffu;

        for (Byte value : bytes)
        {
            crc ^= value;

            for (unsigned bit = 0; bit < 8; ++bit)
            {
                crc = (crc >> 1) ^
                    ((crc & 1u) ? 0xedb88320u : 0u);
            }
        }

        return ~crc;
    }
}

std::string SourcePakReader::Normalize(std::string path)
{
    for (char& c : path)
    {
        if (c == '\\')
            c = '/';
        else if (c >= 'A' && c <= 'Z')
            c = static_cast<char>(c + ('a' - 'A'));
    }

    while (path.rfind("./", 0) == 0)
        path.erase(0, 2);

    return path;
}

bool SourcePakReader::OpenBsp(
    const void* bytes,
    std::size_t size,
    std::string& error)
{
    try
    {
        Require(bytes && size >= 1036, "truncated BSP header");

        const auto* bsp = static_cast<const Byte*>(bytes);

        Require(
            std::memcmp(bsp, "VBSP", 4) == 0,
            "invalid BSP signature");

        // BSP lump table：8 字节头后，每个 lump 占 16 字节。
        // LUMP_PAKFILE = 40。
        constexpr std::size_t lump = 8 + 40 * 16;

        const std::uint32_t offset = U32(bsp + lump);
        const std::uint32_t length = U32(bsp + lump + 4);

        Require(Fits(offset, length, size), "invalid BSP pak range");
        Require(length <= 512u * 1024u * 1024u, "BSP pak exceeds limit");

        SourcePakReader parsed;

        if (length == 0)
        {
            *this = std::move(parsed);
            error.clear();
            return true;
        }

        parsed.m_zip.assign(bsp + offset, bsp + offset + length);

        const auto& zip = parsed.m_zip;
        Require(zip.size() >= 22, "truncated ZIP");

        // 寻找 ZIP End Of Central Directory。
        // ZIP 注释最多 65535 字节。
        const std::size_t lower =
            zip.size() > 22u + 65535u
            ? zip.size() - 22u - 65535u : 0u;

        std::size_t end = zip.size();
        std::size_t position = zip.size() - 22u;

        for (;;)
        {
            if (U32(zip.data() + position) == 0x06054b50u &&
                Fits(position, 22u, zip.size()) &&
                position + 22u + U16(zip.data() + position + 20) ==
                zip.size())
            {
                end = position;
                break;
            }

            if (position == lower)
                break;

            --position;
        }

        Require(end != zip.size(), "ZIP directory end not found");

        const Byte* eocd = zip.data() + end;

        Require(
            U16(eocd + 4) == 0 && U16(eocd + 6) == 0,
            "multi-disk ZIP is unsupported");

        const std::uint16_t count = U16(eocd + 10);
        const std::uint32_t directorySize = U32(eocd + 12);
        const std::uint32_t directoryOffset = U32(eocd + 16);

        Require(
            U16(eocd + 8) == count,
            "inconsistent ZIP entry count");

        Require(
            count != 0xffffu &&
            directorySize != 0xffffffffu &&
            directoryOffset != 0xffffffffu,
            "ZIP64 is unsupported");

        Require(
            Fits(directoryOffset, directorySize, end),
            "invalid ZIP directory range");

        std::size_t cursor = directoryOffset;
        const std::size_t directoryEnd = cursor + directorySize;

        for (unsigned i = 0; i < count; ++i)
        {
            Require(
                Fits(cursor, 46, directoryEnd),
                "truncated ZIP directory entry");

            const Byte* entry = zip.data() + cursor;

            Require(
                U32(entry) == 0x02014b50u,
                "invalid ZIP directory signature");

            const std::uint16_t nameLength = U16(entry + 28);
            const std::uint16_t extraLength = U16(entry + 30);
            const std::uint16_t commentLength = U16(entry + 32);

            const std::size_t recordSize =
                46u + nameLength + extraLength + commentLength;

            Require(
                Fits(cursor, recordSize, directoryEnd),
                "invalid ZIP directory entry size");

            Require(U16(entry + 34) == 0, "multi-disk ZIP entry");

            std::string name(
                reinterpret_cast<const char*>(entry + 46),
                nameLength);

            Require(
                name.find('\0') == std::string::npos,
                "ZIP filename contains NUL");

            name = Normalize(std::move(name));

            Entry value;
            value.flags = U16(entry + 8);
            value.method = U16(entry + 10);
            value.crc = U32(entry + 16);
            value.compressedSize = U32(entry + 20);
            value.originalSize = U32(entry + 24);
            value.localOffset = U32(entry + 42);

            Require(
                value.compressedSize != 0xffffffffu &&
                value.originalSize != 0xffffffffu &&
                value.localOffset != 0xffffffffu,
                "ZIP64 entry is unsupported");

            if (!name.empty() && name.back() != '/')
            {
                Require(
                    parsed.m_entries.emplace(name, value).second,
                    "duplicate ZIP filename");
            }

            cursor += recordSize;
        }

        Require(cursor == directoryEnd, "unexpected ZIP directory data");

        *this = std::move(parsed);
        error.clear();
        return true;
    }
    catch (const std::exception& e)
    {
        error = std::string("BSP pak: ") + e.what();
        return false;
    }
}

bool SourcePakReader::Contains(const std::string& path) const
{
    return m_entries.find(Normalize(path)) != m_entries.end();
}

bool SourcePakReader::ReadFile(
    const std::string& path,
    std::vector<std::uint8_t>& output,
    std::string& error) const
{
    try
    {
        const auto found = m_entries.find(Normalize(path));

        Require(found != m_entries.end(), "file not found");

        const Entry& entry = found->second;

        Require(
            (entry.flags & (1u | 0x40u)) == 0,
            "encrypted ZIP entry is unsupported");

        Require(
            entry.method == 0 || entry.method == 8,
            "unsupported ZIP compression method");

        Require(
            entry.originalSize <= 256u * 1024u * 1024u,
            "ZIP entry exceeds the 256 MiB limit");

        Require(
            entry.compressedSize <=
            static_cast<std::uint32_t>(
                (std::numeric_limits<int>::max)()),
            "compressed ZIP entry is too large");

        const std::size_t local = entry.localOffset;

        Require(Fits(local, 30, m_zip.size()), "truncated local header");

        const Byte* header = m_zip.data() + local;

        Require(U32(header) == 0x04034b50u, "invalid local ZIP header");
        Require(U16(header + 8) == entry.method, "ZIP method mismatch");
        Require(U16(header + 6) == entry.flags, "ZIP flags mismatch");

        const std::size_t nameLength = U16(header + 26);
        const std::size_t extraLength = U16(header + 28);

        Require(
            Fits(local, 30u + nameLength + extraLength, m_zip.size()),
            "invalid local ZIP header size");

        const std::string localName(
            reinterpret_cast<const char*>(header + 30),
            nameLength);

        Require(
            Normalize(localName) == found->first,
            "ZIP filename mismatch");

        const std::size_t payload =
            local + 30u + nameLength + extraLength;

        Require(
            Fits(payload, entry.compressedSize, m_zip.size()),
            "truncated ZIP payload");

        // 多分配一个字节，保证空文件也有可传给解码器的缓冲区。
        std::vector<Byte> decoded(
            static_cast<std::size_t>(entry.originalSize) + 1u);

        if (entry.method == 0)
        {
            Require(
                entry.compressedSize == entry.originalSize,
                "stored ZIP entry size mismatch");

            if (entry.originalSize != 0)
            {
                std::memcpy(
                    decoded.data(),
                    m_zip.data() + payload,
                    entry.originalSize);
            }
        }
        else
        {
            const int result = stbi_zlib_decode_noheader_buffer(
                reinterpret_cast<char*>(decoded.data()),
                static_cast<int>(decoded.size()),
                reinterpret_cast<const char*>(m_zip.data() + payload),
                static_cast<int>(entry.compressedSize));

            Require(
                result >= 0 &&
                static_cast<std::uint32_t>(result) == entry.originalSize,
                "DEFLATE decode failed");
        }

        decoded.resize(entry.originalSize);

        Require(Crc32(decoded) == entry.crc, "ZIP CRC mismatch");

        output = std::move(decoded);
        error.clear();
        return true;
    }
    catch (const std::exception& e)
    {
        error = "BSP pak [" + path + "]: " + e.what();
        return false;
    }
}