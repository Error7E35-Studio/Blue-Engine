// Copyright (c) 2026 Error7E35 Studio (Blue Engine contributions).
// See the repository LICENSE.txt for Blue Engine licensing terms.

#include "VpkReader.h"

// VPK format implementation / VPK 格式实现
//
// 中文：所有整数均是小端序。解析过程对每次读取做边界检查，避免损坏或恶意
// 包文件诱发越界分配。文件名统一转为小写正斜杠，以匹配 Source 在 Windows 上
// 不区分大小写的资源查找语义。
// English: All integer fields are little-endian. Every tree read is bounds
// checked so a corrupt package cannot cause an out-of-range allocation. Names
// are normalized to lowercase forward-slash paths, matching Source's
// case-insensitive Windows lookup behavior.

#include <algorithm>
#include <cctype>
#include <cstring>
#include <fstream>
#include <iomanip>
#include <limits>

// Valve VPK directory reader / Valve VPK 目录读取器
//
// 中文：解析器只实现挂载与按逻辑路径读取所需的 VPK v1/v2 目录树，不执行
// 文件内容、材质脚本或游戏代码。所有长度、游标和 archive offset 在读取前
// 做边界/溢出检查；目录树最大 256 MiB，防止损坏文件诱发超大分配。Entry 的
// preload 字节与外部分卷数据按规范拼接，调用方获得独立 vector，不借用文件
// 映射。路径统一为小写正斜杠，确保 Windows 大小写差异不破坏搜索顺序。
// English: The parser implements only VPK v1/v2 mounting and logical-path reads;
// it executes no content. Lengths, cursors, and archive offsets are bounds/overflow
// checked and tree allocation is capped at 256 MiB. Preload bytes and archive data
// are concatenated into caller-owned vectors. Normalized lowercase slash paths
// provide deterministic lookup on Windows.
#include <sstream>

namespace
{
constexpr std::uint32_t kSignature = 0x55AA1234u;
constexpr std::uint16_t kEmbeddedArchive = 0x7FFFu;
constexpr std::uint16_t kEntryTerminator = 0xFFFFu;
constexpr std::uint64_t kMaximumTreeSize = 256ull * 1024ull * 1024ull;

template <typename T>
bool ReadScalar(std::istream& stream, T& value)
{
    stream.read(reinterpret_cast<char*>(&value), sizeof(value));
    return stream.good();
}

bool ReadTreeString(const std::vector<std::uint8_t>& tree, std::size_t& cursor,
                    std::string& value)
{
    value.clear();
    while (cursor < tree.size())
    {
        const char character = static_cast<char>(tree[cursor++]);
        if (character == '\0')
            return true;
        value.push_back(character);
    }
    return false;
}

template <typename T>
bool ReadTreeScalar(const std::vector<std::uint8_t>& tree, std::size_t& cursor, T& value)
{
    if (cursor > tree.size() || sizeof(T) > tree.size() - cursor)
        return false;
    std::memcpy(&value, tree.data() + cursor, sizeof(T));
    cursor += sizeof(T);
    return true;
}
}

std::string VpkReader::Normalize(std::string path)
{
    std::replace(path.begin(), path.end(), '\\', '/');
    while (path.rfind("./", 0) == 0)
        path.erase(0, 2);
    std::transform(path.begin(), path.end(), path.begin(),
        [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return path;
}

bool VpkReader::Open(const std::filesystem::path& directoryVpk, std::string& error)
{
    // Open 采用先构建临时目录、成功后发布的语义；任何解析失败都清空旧状态，
    // 不允许调用方继续读取半个新包或上一次挂载残留。
    // Open publishes only a fully parsed directory. Failure clears state so callers
    // cannot observe a partial new package or stale entries from an old mount.
    m_entries.clear();
    m_directoryVpk = directoryVpk;
    m_embeddedDataOffset = 0;

    std::ifstream stream(directoryVpk, std::ios::binary);
    if (!stream)
    {
        error = "cannot open VPK directory file";
        return false;
    }

    std::uint32_t signature = 0, version = 0, treeSize = 0;
    if (!ReadScalar(stream, signature) || !ReadScalar(stream, version) ||
        !ReadScalar(stream, treeSize))
    {
        error = "truncated VPK header";
        return false;
    }
    if (signature != kSignature || (version != 1 && version != 2))
    {
        error = "unsupported VPK signature or version";
        return false;
    }
    std::uint64_t headerSize = 12;
    if (version == 2)
    {
        std::uint32_t sections[4]{};
        for (std::uint32_t& section : sections)
            if (!ReadScalar(stream, section))
            {
                error = "truncated VPK v2 header";
                return false;
            }
        headerSize = 28;
    }
    if (treeSize == 0 || treeSize > kMaximumTreeSize)
    {
        error = "invalid VPK tree size";
        return false;
    }

    std::vector<std::uint8_t> tree(treeSize);
    stream.read(reinterpret_cast<char*>(tree.data()), static_cast<std::streamsize>(tree.size()));
    if (stream.gcount() != static_cast<std::streamsize>(tree.size()))
    {
        error = "truncated VPK directory tree";
        return false;
    }
    m_embeddedDataOffset = headerSize + treeSize;

    std::size_t cursor = 0;
    std::string extension, directory, filename;
    for (;;)
    {
        if (!ReadTreeString(tree, cursor, extension)) { error = "bad extension tree"; return false; }
        if (extension.empty()) break;
        for (;;)
        {
            if (!ReadTreeString(tree, cursor, directory)) { error = "bad directory tree"; return false; }
            if (directory.empty()) break;
            for (;;)
            {
                if (!ReadTreeString(tree, cursor, filename)) { error = "bad filename tree"; return false; }
                if (filename.empty()) break;

                Entry entry;
                std::uint16_t preloadBytes = 0, terminator = 0;
                if (!ReadTreeScalar(tree, cursor, entry.crc) ||
                    !ReadTreeScalar(tree, cursor, preloadBytes) ||
                    !ReadTreeScalar(tree, cursor, entry.archiveIndex) ||
                    !ReadTreeScalar(tree, cursor, entry.offset) ||
                    !ReadTreeScalar(tree, cursor, entry.length) ||
                    !ReadTreeScalar(tree, cursor, terminator) || terminator != kEntryTerminator ||
                    preloadBytes > tree.size() - cursor)
                {
                    error = "invalid VPK file entry";
                    return false;
                }
                entry.preload.assign(tree.begin() + cursor, tree.begin() + cursor + preloadBytes);
                cursor += preloadBytes;

                const std::string prefix = directory == " " ? std::string() : directory + "/";
                m_entries[Normalize(prefix + filename + "." + extension)] = std::move(entry);
            }
        }
    }
    error.clear();
    return true;
}

bool VpkReader::Contains(const std::string& logicalPath) const
{
    return m_entries.find(Normalize(logicalPath)) != m_entries.end();
}

std::filesystem::path VpkReader::ArchivePath(std::uint16_t archiveIndex) const
{
    std::wstring stem = m_directoryVpk.stem().wstring();
    if (stem.size() >= 4 && stem.substr(stem.size() - 4) == L"_dir")
        stem.resize(stem.size() - 4);
    std::wostringstream suffix;
    suffix << stem << L'_' << std::setw(3) << std::setfill(L'0') << archiveIndex << L".vpk";
    return m_directoryVpk.parent_path() / suffix.str();
}

bool VpkReader::ReadFile(const std::string& logicalPath,
                         std::vector<std::uint8_t>& output, std::string& error) const
{
    // 读取是 const，但会打开独立 ifstream，因此多个 Reader 实例可并行使用；
    // 同一实例的目录 map 在 Open 后保持只读。
    // Reads open independent streams. The directory map remains immutable after Open.
    output.clear();
    const auto found = m_entries.find(Normalize(logicalPath));
    if (found == m_entries.end())
    {
        error = "file is not present in VPK";
        return false;
    }
    const Entry& entry = found->second;
    if (entry.length > std::numeric_limits<std::size_t>::max() - entry.preload.size())
    {
        error = "VPK entry is too large";
        return false;
    }
    output = entry.preload;
    if (entry.length == 0)
        return true;

    const bool embedded = entry.archiveIndex == kEmbeddedArchive;
    const std::filesystem::path payloadPath = embedded ? m_directoryVpk : ArchivePath(entry.archiveIndex);
    std::ifstream stream(payloadPath, std::ios::binary);
    if (!stream)
    {
        error = "cannot open VPK payload archive";
        output.clear();
        return false;
    }
    const std::uint64_t absoluteOffset = (embedded ? m_embeddedDataOffset : 0) + entry.offset;
    stream.seekg(static_cast<std::streamoff>(absoluteOffset), std::ios::beg);
    if (!stream)
    {
        error = "VPK payload offset is invalid";
        output.clear();
        return false;
    }
    const std::size_t oldSize = output.size();
    output.resize(oldSize + entry.length);
    stream.read(reinterpret_cast<char*>(output.data() + oldSize), entry.length);
    if (stream.gcount() != static_cast<std::streamsize>(entry.length))
    {
        error = "truncated VPK payload";
        output.clear();
        return false;
    }
    error.clear();
    return true;
}

void VpkReader::ListFiles(const std::string& directory, const std::string& extension,
                          std::vector<std::string>& output) const
{
    std::string prefix = Normalize(directory);
    if (!prefix.empty() && prefix.back() != '/') prefix.push_back('/');
    const std::string wantedExtension = Normalize(extension);
    for (const auto& pair : m_entries)
    {
        if (pair.first.rfind(prefix, 0) != 0) continue;
        if (!wantedExtension.empty() &&
            (pair.first.size() < wantedExtension.size() ||
             pair.first.compare(pair.first.size() - wantedExtension.size(), wantedExtension.size(), wantedExtension) != 0))
            continue;
        output.push_back(pair.first);
    }
}

bool VpkReader::BackingFile(const std::string& logicalPath, std::filesystem::path& output) const
{
    const auto entry = m_entries.find(Normalize(logicalPath));
    if (entry == m_entries.end()) return false;
    const auto& value = entry->second;
    output = value.length == 0 || value.archiveIndex == kEmbeddedArchive
        ? m_directoryVpk : ArchivePath(value.archiveIndex);
    return true;
}
