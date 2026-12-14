// Copyright (c) 2026 Error7E35 Studio (Blue Engine contributions).
// See the repository LICENSE.txt for Blue Engine licensing terms.

#pragma once

// Blue Engine VPK reader / Blue Engine VPK 读取器
//
// 中文：本类型只实现 Source 1 的只读 VPK v1/v2 目录格式。它负责解析
// *_dir.vpk 的目录树，并按需从目录包或 _000.vpk 等分卷中读取文件。
// English: This type implements the read-only Source 1 VPK v1/v2 directory
// format. It parses *_dir.vpk and lazily reads payloads from the directory
// package or numbered archive chunks.

#include <cstdint>
#include <filesystem>
#include <string>
#include <unordered_map>
#include <vector>

class VpkReader
{
public:
    bool Open(const std::filesystem::path& directoryVpk, std::string& error);
    bool Contains(const std::string& logicalPath) const;
    // 只转换包成员到物理承载路径，不在格式读取器中实现 OS I/O 元数据策略。
    // Expose the backing archive path for Native metadata queries.
    bool BackingFile(const std::string& logicalPath, std::filesystem::path& output) const;
    bool ReadFile(const std::string& logicalPath, std::vector<std::uint8_t>& output,
                  std::string& error) const;
    void ListFiles(const std::string& directory, const std::string& extension,
                   std::vector<std::string>& output) const;
    const std::filesystem::path& Path() const noexcept { return m_directoryVpk; }

private:
    struct Entry
    {
        std::uint32_t crc = 0;
        std::uint16_t archiveIndex = 0;
        std::uint32_t offset = 0;
        std::uint32_t length = 0;
        std::vector<std::uint8_t> preload;
    };

    static std::string Normalize(std::string path);
    std::filesystem::path ArchivePath(std::uint16_t archiveIndex) const;

    std::filesystem::path m_directoryVpk;
    std::uint64_t m_embeddedDataOffset = 0;
    std::unordered_map<std::string, Entry> m_entries;
};
