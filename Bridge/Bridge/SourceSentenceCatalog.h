// Copyright (c) 2026 Error7E35 Studio (Blue Engine contributions).
// See the repository LICENSE.txt for Blue Engine licensing terms.

#pragma once

#include "../../Blue Engine Core/Engine/BlueCueCatalogAPI.h"
#include "BlueWorldServiceBinding.h"
#include "ContentSystem.h"
#include <cstring>
#include <limits>
#include <map>
#include <memory>
#include <stdexcept>
#include <string>
#include <vector>

namespace BlueSource
{
// 仅解析 Source 文件并转换 ABI；目录、索引、随机状态由 Engine 持有。
// Parse Source files and adapt the ABI; Engine owns indices and selection state.
class SentenceCatalog final
{
  public:
    struct ImportedRow
    {
        std::string name, group, payload;
        uint32_t order = 0;
    };
    explicit SentenceCatalog(const ContentSystem &content) : m_content(content)
    {
        m_ownerThread = BlueTier0Binding::Get().ThreadId();
        Check(API().Create(0, &m_catalog), "Create cue catalog");
    }
    SentenceCatalog(const SentenceCatalog &) = delete;
    SentenceCatalog &operator=(const SentenceCatalog &) = delete;
    ~SentenceCatalog()
    {
        const auto status = API().Destroy(m_catalog);
        if (status != BlueEntityResult::Ok && status != BlueEntityResult::InvalidHandle)
            BlueTier0Binding::Fail("Cannot release Engine cue catalog.");
    }

    // 公开解码入口便于检查格式转换；不保存运行时目录副本。
    // Decoding creates only temporary import records, not a second runtime catalog.
    static std::vector<ImportedRow> Decode(const std::vector<uint8_t> &bytes)
    {
        if (bytes.size() > 16u * 1024 * 1024)
            throw std::runtime_error("Sentence file exceeds 16 MiB.");
        for (auto byte : bytes)
            if (!byte)
                throw std::runtime_error("Embedded NUL in sentence file.");
        std::string text(bytes.begin(), bytes.end());
        size_t begin = text.compare(0, 3, "\xEF\xBB\xBF") == 0 ? 3 : 0;
        std::vector<ImportedRow> rows;
        while (begin < text.size())
        {
            const auto end = text.find_first_of("\r\n", begin);
            std::string line =
                text.substr(begin, end == std::string::npos ? text.size() - begin : end - begin);
            begin = end == std::string::npos ? text.size() : end + 1;
            bool quoted = false;
            for (size_t i = 0; i < line.size(); ++i)
            {
                if (line[i] == '"')
                    quoted = !quoted;
                if (!quoted && line[i] == '/' && i + 1 < line.size() && line[i + 1] == '/')
                {
                    line.resize(i);
                    break;
                }
            }
            const auto first = line.find_first_not_of(" \t");
            if (first == std::string::npos)
                continue;
            const auto split = line.find_first_of(" \t", first);
            if (split == std::string::npos)
                throw std::runtime_error("Sentence is missing its definition.");
            ImportedRow row;
            row.name = line.substr(first, split - first);
            const auto data = line.find_first_not_of(" \t", split);
            if (data == std::string::npos)
                throw std::runtime_error("Sentence has an empty definition.");
            const auto last = line.find_last_not_of(" \t");
            row.payload = line.substr(data, last - data + 1);
            if (row.name.size() > 255 || row.payload.size() > 8192)
                throw std::runtime_error("Sentence name or definition is too long.");
            for (const unsigned char c : row.name)
                if (c < 33 || c > 126 || c == '"' || c == '!')
                    throw std::runtime_error("Invalid Source sentence name.");
            // 末尾数字是组内序号：FOO10 属于 FOO，按数字排序而非字典序。
            // A trailing decimal suffix supplies the group ordering.
            size_t suffix = row.name.size();
            while (suffix && row.name[suffix - 1] >= '0' && row.name[suffix - 1] <= '9')
                --suffix;
            if (suffix && suffix < row.name.size())
            {
                uint64_t order = 0;
                for (size_t i = suffix; i < row.name.size(); ++i)
                {
                    order = order * 10 + static_cast<unsigned>(row.name[i] - '0');
                    if (order > UINT32_MAX)
                        throw std::runtime_error("Sentence group order overflows uint32.");
                }
                row.group = row.name.substr(0, suffix);
                row.order = static_cast<uint32_t>(order);
            }
            rows.push_back(std::move(row));
            if (rows.size() > 65536)
                throw std::runtime_error("Too many sentence entries.");
        }
        if (rows.empty())
            throw std::runtime_error("Sentence file contains no entries.");
        return rows;
    }

    int Precache(const char *path)
    {
        return Protect("PrecacheSentenceFile", 0, [&]() -> int {
            const auto normalized = Path(path);
            std::vector<uint8_t> bytes;
            std::string source, error;
            if (!m_content.ReadFile(normalized, bytes, source, error))
                throw std::runtime_error(error);
            auto rows = Decode(bytes);
            std::vector<BlueCueDefinition> records;
            records.reserve(rows.size());
            for (const auto &row : rows)
                records.push_back({sizeof(BlueCueDefinition), row.name.c_str(), row.group.c_str(), row.order,
                                   row.payload.c_str()});
            uint32_t index = 0;
            Check(API().Import(m_catalog, normalized.c_str(), records.data(),
                               static_cast<uint32_t>(records.size()), &index),
                  "Import sentence file");
            return static_cast<int>(index);
        });
    }
    int FindSentence(const char *name)
    {
        return Find(name, false);
    }
    int FindGroup(const char *name)
    {
        return Find(name, true);
    }
    const char *SentenceName(int index)
    {
        return Name(index, false);
    }
    const char *GroupName(int index)
    {
        return Name(index, true);
    }
    int Pick(int group, char *output, int capacity, int cursor = -1, bool reset = false)
    {
        if (output && capacity > 0)
            output[0] = '\0';
        if (group < 0 || !output || capacity < 2 || cursor < -1)
            return -1;
        return Protect("SentenceGroupPick", -1, [&]() -> int {
            BlueCueSelection selection{};
            selection.size = sizeof(selection);
            const auto status = API().Select(m_catalog, static_cast<uint32_t>(group), cursor < 0 ? 0u : 1u,
                                             cursor < 0 ? 0u : static_cast<uint32_t>(cursor), reset ? 1u : 0u,
                                             static_cast<uint32_t>(capacity - 1), &selection);
            if (status == BlueEntityResult::BufferTooSmall || status == BlueEntityResult::InvalidArgument)
                return -1;
            Check(status, "Select sentence");
            output[0] = '!';
            std::memcpy(output + 1, selection.name, std::strlen(selection.name) + 1);
            return static_cast<int>(cursor < 0 ? selection.ordinal : selection.nextOrdinal);
        });
    }

    // 顺序读取不会消耗随机选句袋；返回临时索引，不复制权威目录。
    // Sequential reads leave the random bag untouched; indices are temporary.
    std::vector<int> GroupMembers(const char *name)
    {
        if (BlueTier0Binding::Get().ThreadId() != m_ownerThread)
            throw std::runtime_error("Sentence group access requires the Source host thread.");
        std::vector<int> members;
        if(!name || !*name)return members;
        // PrecacheSentenceGroup("HEV") 是前缀预热，HEV_A0 属于 HEV_A 而非 HEV。
        // Group precaching uses a prefix: HEV_A0 belongs to HEV_A, not an exact HEV group.
        const size_t prefix=std::strlen(name);
        for (uint32_t cursor = 0; cursor <= 65536; ++cursor)
        {
            char record[256]{};uint32_t length=0;
            const auto status=API().ReadRecordName(m_catalog,cursor,record,sizeof(record),&length);
            if(status==BlueEntityResult::InvalidArgument)return members;
            Check(status,"Read sentence precache prefix");
            if(!_strnicmp(record,name,prefix))members.push_back(int(cursor));
        }
        throw std::runtime_error("Sentence group exceeds its record limit.");
    }

    std::string Payload(int index)
    {
        if (index < 0)
            throw std::runtime_error("Invalid sentence index.");
        char text[8193]{};
        uint32_t count = 0;
        Check(API().ReadPayload(m_catalog, uint32_t(index), text, sizeof(text), &count),
              "Read sentence definition");
        return text;
    }

  private:
    static const BlueCueCatalogAPI &API()
    {
        const auto &api =
            BlueWorldServiceBinding::Acquire<BlueCueCatalogAPI>("BlueEngine_GetCueCatalogAPI", 1);
        if (!api.Create || !api.Destroy || !api.Import || !api.FindRecord || !api.FindGroup ||
            !api.ReadRecordName || !api.ReadGroupName || !api.ReadPayload || !api.Select)
            BlueTier0Binding::Fail("Incomplete Engine cue catalog API.");
        return api;
    }
    static void Check(BlueEntityResult status, const char *operation)
    {
        if (status != BlueEntityResult::Ok)
            throw std::runtime_error(std::string(operation) +
                                     " Core status=" + std::to_string(static_cast<uint32_t>(status)));
    }
    template <class T, class F> T Protect(const char *operation, T failure, F &&function)
    {
        try
        {
            if (BlueTier0Binding::Get().ThreadId() != m_ownerThread)
                throw std::runtime_error("Sentence ABI access requires the Source host thread.");
            return function();
        }
        catch (const std::exception &e)
        {
            BlueTier0Binding::Get().WriteText(BlueTier0LogLevel::Error, operation, e.what());
        }
        catch (...)
        {
            BlueTier0Binding::Get().WriteText(BlueTier0LogLevel::Error, operation,
                                              "Unexpected sentence adapter error.");
        }
        return failure;
    }
    static std::string Path(const char *path)
    {
        if (!path)
            throw std::runtime_error("Missing sentence path.");
        size_t n = 0;
        while (n <= 1023 && path[n])
            ++n;
        if (!n || n > 1023)
            throw std::runtime_error("Invalid sentence path length.");
        std::string p(path, n);
        for (auto &c : p)
        {
            if (c == '\\')
                c = '/';
            if (c >= 'A' && c <= 'Z')
                c = static_cast<char>(c - 'A' + 'a');
            const auto u = static_cast<unsigned char>(c);
            if (u < 33 || u > 126 || c == ':' || c == '*' || c == '?' || c == '"' || c == '<' || c == '>' ||
                c == '|')
                throw std::runtime_error("Invalid sentence path character.");
        }
        size_t start = 0;
        while (start <= p.size())
        {
            const auto slash = p.find('/', start);
            const auto component =
                p.substr(start, slash == std::string::npos ? p.size() - start : slash - start);
            if (component.empty() || component == "." || component == "..")
                throw std::runtime_error("Invalid sentence path component.");
            if (slash == std::string::npos)
                break;
            start = slash + 1;
        }
        return p;
    }
    int Find(const char *name, bool group)
    {
        if (!name || !*name)
            return -1;
        if (!group && *name == '!')
            ++name;
        return Protect("SentenceLookup", -1, [&]() -> int {
            uint32_t result = UINT32_MAX;
            const auto status = (group ? API().FindGroup : API().FindRecord)(m_catalog, name, &result);
            if (status == BlueEntityResult::NotReady)
                return -1;
            Check(status, "Find sentence/group");
            return static_cast<int>(result);
        });
    }
    const char *Name(int index, bool group)
    {
        if (index < 0)
            return "";
        return Protect("SentenceName", static_cast<const char *>(""), [&]() -> const char * {
            auto &cache = group ? m_groupNames : m_sentenceNames;
            auto i = cache.find(index);
            if (i != cache.end())
                return i->second->c_str();
            char text[256]{};
            uint32_t count = 0;
            const auto status = (group ? API().ReadGroupName : API().ReadRecordName)(
                m_catalog, static_cast<uint32_t>(index), text, sizeof(text), &count);
            if (status == BlueEntityResult::InvalidArgument)
                return "";
            Check(status, "Read sentence/group name");
            // SDK 借用指针需要稳定存储；这里只缓存 ABI 字符串，不参与选句。
            // Cache only stable borrowed ABI strings, never authoritative catalog state.
            auto value = std::make_unique<std::string>(text);
            const char *pointer = value->c_str();
            cache.emplace(index, std::move(value));
            return pointer;
        });
    }
    const ContentSystem &m_content;
    BlueCueCatalog m_catalog = 0;
    uint32_t m_ownerThread = 0;
    std::map<int, std::unique_ptr<std::string>> m_sentenceNames, m_groupNames;
};
} // namespace BlueSource
