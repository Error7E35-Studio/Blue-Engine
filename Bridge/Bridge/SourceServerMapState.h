// Copyright (c) 2026 Error7E35 Studio (Blue Engine contributions).
// See the repository LICENSE.txt for Blue Engine licensing terms.

#pragma once

#include <cstdint>
#include <cstring>
#include <string>
#include <vector>

#include "ContentSystem.h"

namespace BlueSource
{
    // 只负责地图文件验证及实体文本的持有。
    // Own map validation and entity text; do not instantiate game entities here.
    class ServerMapState final
    {
    public:
        explicit ServerMapState(const ContentSystem& content)
            : m_content(content)
        {
        }

        static bool NormalizeName(
            const char* input,
            std::string& output)
        {
            output.clear();

            if (!input || !*input)
                return false;

            std::string name(input);

            for (char& ch : name)
            {
                if (ch == '\\')
                    ch = '/';
            }

            if (name.compare(0, 5, "maps/") == 0)
                name.erase(0, 5);

            if (name.size() >= 4 &&
                name.compare(name.size() - 4, 4, ".bsp") == 0)
            {
                name.resize(name.size() - 4);
            }

            if (name.empty() || name.front() == '/')
                return false;

            size_t start = 0;

            while (start < name.size())
            {
                const size_t end = name.find('/', start);
                const size_t length =
                    end == std::string::npos
                    ? name.size() - start
                    : end - start;

                if (length == 0)
                    return false;

                const std::string part = name.substr(start, length);

                if (part == "." || part == "..")
                    return false;

                for (unsigned char ch : part)
                {
                    if (ch < 32 ||
                        ch == ':' ||
                        ch == '"' ||
                        ch == '<' ||
                        ch == '>' ||
                        ch == '|' ||
                        ch == '*' ||
                        ch == '?')
                    {
                        return false;
                    }
                }

                if (end == std::string::npos)
                    break;

                start = end + 1;

                if (start == name.size())
                    return false;
            }

            output = std::move(name);
            return true;
        }

        bool IsValid(const char* name) const
        {
            std::vector<uint8_t> bytes;
            std::string normalized;
            std::string error;

            return Read(name, normalized, bytes, error);
        }

        // 成功后才替换旧地图状态，失败时保留旧状态。
        // Commit new state only after validation succeeds.
        bool LoadEntityText(const char* name, std::string& error)
        {
            std::string normalized;
            std::vector<uint8_t> bytes;

            if (!Read(name, normalized, bytes, error))
                return false;

            const uint32_t offset = Read32(bytes.data() + 8);
            const uint32_t length = Read32(bytes.data() + 12);
            const uint32_t compression = Read32(bytes.data() + 20);

            if (compression != 0)
            {
                error = "Compressed BSP entity lumps are not supported yet.";
                return false;
            }

            if (length == 0)
            {
                error = "BSP entity lump is empty.";
                return false;
            }

            const char* begin = reinterpret_cast<const char*>(
                bytes.data() + offset);

            size_t textLength = length;

            // BSP 通常包含一个结尾 NUL。
            // BSP entity text normally includes a trailing NUL.
            if (begin[textLength - 1] == '\0')
                --textLength;

            if (textLength == 0 ||
                std::memchr(begin, '\0', textLength) != nullptr)
            {
                error = "BSP entity lump contains invalid embedded NUL data.";
                return false;
            }

            std::string text(begin, textLength);
            const int revision =
                static_cast<int>(Read32(bytes.data() + 1032));

            m_name.swap(normalized);
            m_entities.swap(text);
            m_revision = revision;
            m_loaded = true;

            error.clear();
            return true;
        }

        const char* EntityText() const noexcept
        {
            return m_loaded ? m_entities.c_str() : "";
        }

        const std::string& Name() const noexcept
        {
            return m_name;
        }

        int Revision() const noexcept
        {
            return m_revision;
        }

        bool Loaded() const noexcept
        {
            return m_loaded;
        }

        void Clear()
        {
            m_name.clear();
            m_entities.clear();
            m_revision = 0;
            m_loaded = false;
        }

    private:
        static uint32_t Read32(const uint8_t* data) noexcept
        {
            return static_cast<uint32_t>(data[0]) |
                (static_cast<uint32_t>(data[1]) << 8) |
                (static_cast<uint32_t>(data[2]) << 16) |
                (static_cast<uint32_t>(data[3]) << 24);
        }

        bool Read(
            const char* name,
            std::string& normalized,
            std::vector<uint8_t>& bytes,
            std::string& error) const
        {
            if (!NormalizeName(name, normalized))
            {
                error = "Invalid logical map name.";
                return false;
            }

            std::string source;

            if (!m_content.ReadFile(
                "maps/" + normalized + ".bsp",
                bytes,
                source,
                error))
            {
                return false;
            }

            // VBSP + version + 64 个 16 字节 lump + mapRevision。
            // VBSP header with 64 lump records and map revision.
            constexpr size_t headerSize = 1036;

            if (bytes.size() < headerSize)
            {
                error = "BSP header is truncated.";
                return false;
            }

            if (std::memcmp(bytes.data(), "VBSP", 4) != 0)
            {
                error = "Invalid BSP signature.";
                return false;
            }

            // 与当前 BspBridge 支持的版本保持一致。
            // Match the version currently accepted by BspBridge.
            if (Read32(bytes.data() + 4) != 20)
            {
                error = "Unsupported BSP version; expected 20.";
                return false;
            }

            for (size_t index = 0; index < 64; ++index)
            {
                const uint8_t* lump =
                    bytes.data() + 8 + index * 16;

                const uint32_t offset = Read32(lump);
                const uint32_t length = Read32(lump + 4);

                // offset/length 在格式中是有符号 32 位字段。
                // Reject negative signed offsets and lengths.
                if (offset > 0x7FFFFFFFu ||
                    length > 0x7FFFFFFFu)
                {
                    error = "BSP has a negative lump offset or length.";
                    return false;
                }

                if (length == 0)
                    continue;

                if (offset < headerSize ||
                    static_cast<uint64_t>(offset) +
                    static_cast<uint64_t>(length) >
                    static_cast<uint64_t>(bytes.size()))
                {
                    error = "BSP lump lies outside the file.";
                    return false;
                }
            }

            error.clear();
            return true;
        }

        const ContentSystem& m_content;

        std::string m_name;
        std::string m_entities;

        int m_revision = 0;
        bool m_loaded = false;
    };
}