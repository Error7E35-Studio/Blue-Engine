// Copyright (c) 2026 Error7E35 Studio (Blue Engine contributions).
// See the repository LICENSE.txt for Blue Engine licensing terms.

#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <unordered_map>
#include <vector>

class SourcePakReader
{
  public:
    // 读取 BSP 的 LUMP_PAKFILE。
    // 成功后拥有数据副本，不保留调用方指针。
    bool OpenBsp(const void *bytes, std::size_t size, std::string &error);

    bool Contains(const std::string &path) const;

    bool ReadFile(const std::string &path, std::vector<std::uint8_t> &output, std::string &error) const;

    std::size_t FileCount() const noexcept
    {
        return m_entries.size();
    }

    std::vector<std::string> Names() const
    {
        std::vector<std::string> names;
        names.reserve(m_entries.size());
        for (const auto &entry : m_entries)
            names.push_back(entry.first);
        return names;
    }

  private:
    struct Entry
    {
        std::uint32_t localOffset = 0;
        std::uint32_t compressedSize = 0;
        std::uint32_t originalSize = 0;
        std::uint32_t crc = 0;
        std::uint16_t method = 0;
        std::uint16_t flags = 0;
    };

    static std::string Normalize(std::string path);

    std::vector<std::uint8_t> m_zip;
    std::unordered_map<std::string, Entry> m_entries;
};