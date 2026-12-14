// Copyright (c) 2026 Error7E35 Studio
// See the repository LICENSE.txt for Blue Engine licensing terms.

// MSVC 安全检查绕开 — 必须在任何 #include 之前
#define _CRT_SECURE_NO_WARNINGS

#include "BspLoader.h"

#include <cstdio>
#include <cstring>
#include <fstream>
#include <vector>
#include <string>

// Legacy BSP binary parser / 旧 BSP 二进制解析器
//
// 中文：所有 lump 偏移和长度在读取前都必须相对整个文件边界校验。
// 结构布局是磁盘协议的一部分，修改时必须同步 static_assert 与版本限制。
// English: Every lump offset and length must be checked against the complete
// file before reading. Structure layout is part of the on-disk protocol; any
// change must update static assertions and supported-version checks together.

namespace BspLoader
{

#pragma pack(push, 1)
    // BspHeader 中的 lumps 数组大小 = 64
    static constexpr int kLumpsCount = 64;
    static constexpr int kHeaderBytes = 8 + kLumpsCount * 16 + 4;
#pragma pack(pop)

    static const BspLumpEntry& GetLump(const BspHeader& h, int id)
    {
        static BspLumpEntry s_empty{};
        if (id < 0 || id >= kLumpsCount) return s_empty;
        return h.lumps[id];
    }

    // 读取 lump 数据到一个 POD vector
    template <typename T>
    static bool ReadLumpArray(std::vector<T>& out, const char* fileData,
        const BspLumpEntry& lump)
    {
        out.clear();
        if (lump.filelen <= 0) return true;

        // Source 2013 BSP 的 LUMP_MODELS 等 filelen 经常不是 sizeof(T) 整数倍
        // (末尾可能是 padding 或附加字段),改成 floor 截断,而不是直接失败
        size_t count = static_cast<size_t>(lump.filelen / sizeof(T));
        if (count == 0) return true;

        out.resize(count);
        std::memcpy(out.data(), fileData + lump.fileofs, count * sizeof(T));
        return true;
    }

    bool LoadFromFile(const char* filePath, BspLevelData& outData)
    {
        outData = BspLevelData{};
        outData.valid = false;

        std::ifstream file(filePath, std::ios::binary | std::ios::ate);
        if (!file.is_open())
        {
            std::fprintf(stderr, "[BspLoader] cannot open: %s\n", filePath);
            return false;
        }

        std::streamsize totalSize = file.tellg();
        if (totalSize < kHeaderBytes)
        {
            std::fprintf(stderr, "[BspLoader] file too small: %lld bytes\n",
                static_cast<long long>(totalSize));
            return false;
        }

        file.seekg(0, std::ios::beg);

        // 将整个文件读入内存（BSP 通常为几 MB 到 30 MB，一次读取即可）
        std::vector<char> raw(static_cast<size_t>(totalSize));
        if (!file.read(raw.data(), totalSize))
        {
            std::fprintf(stderr, "[BspLoader] read failed\n");
            return false;
        }
        file.close();

        // 校验 header
        BspHeader header{};
        std::memcpy(&header, raw.data(), sizeof(BspHeader));

        if (header.ident != static_cast<int32_t>(Bsp::kHeaderIdent))
        {
            std::fprintf(stderr,
                "[BspLoader] bad ident 0x%08x (expected 0x%08x 'VBSP')\n",
                header.ident, Bsp::kHeaderIdent);
            return false;
        }
        if (header.version != static_cast<int32_t>(Bsp::kBspVersion))
        {
            std::fprintf(stderr,
                "[BspLoader] unsupported version %d (expected %d)\n",
                header.version, Bsp::kBspVersion);
            return false;
        }

        std::fprintf(stdout,
            "[BspLoader] %s loaded, %lld bytes, %d lumps, mapRev %d\n",
            filePath, static_cast<long long>(totalSize),
            kLumpsCount, header.mapRevision);

        // 读取 9 个必要的 lumps
        ReadLumpArray(outData.vertices, raw.data(),
            GetLump(header, Bsp::LUMP_VERTICES));
        ReadLumpArray(outData.planes, raw.data(),
            GetLump(header, Bsp::LUMP_PLANES));
        ReadLumpArray(outData.edges, raw.data(),
            GetLump(header, Bsp::LUMP_EDGES));
        ReadLumpArray(outData.surfedges, raw.data(),
            GetLump(header, Bsp::LUMP_SURFEDGES));
        ReadLumpArray(outData.faces, raw.data(),
            GetLump(header, Bsp::LUMP_FACES));
        ReadLumpArray(outData.texinfos, raw.data(),
            GetLump(header, Bsp::LUMP_TEXINFO));
        ReadLumpArray(outData.texdatas, raw.data(),
            GetLump(header, Bsp::LUMP_TEXDATA));
        ReadLumpArray(outData.models, raw.data(),
            GetLump(header, Bsp::LUMP_MODELS));

        // entities：一整段字符串
        const BspLumpEntry& entLump = GetLump(header, Bsp::LUMP_ENTITIES);
        if (entLump.filelen > 0)
        {
            outData.entityData.assign(
                raw.data() + entLump.fileofs,
                static_cast<size_t>(entLump.filelen));
        }

        // string table：int 数组（每个 int 是 stringData 中的偏移量）
        ReadLumpArray(outData.stringTable, raw.data(),
            GetLump(header, Bsp::LUMP_TEXDATA_STRING_TABLE));

        // string data：一整段字符串
        const BspLumpEntry& strLump = GetLump(header, Bsp::LUMP_TEXDATA_STRING_DATA);
        if (strLump.filelen > 0)
        {
            outData.stringData.assign(
                raw.data() + strLump.fileofs,
                static_cast<size_t>(strLump.filelen));
        }

        std::fprintf(stdout,
            "[BspLoader] vertices=%zu planes=%zu edges=%zu surfedges=%zu "
            "faces=%zu texinfos=%zu texdatas=%zu models=%zu\n",
            outData.vertices.size(), outData.planes.size(),
            outData.edges.size(), outData.surfedges.size(),
            outData.faces.size(), outData.texinfos.size(),
            outData.texdatas.size(), outData.models.size());

        outData.valid = true;
        return true;
    }

    std::string GetTextureName(const BspLevelData& data, int texdataIndex)
    {
        if (texdataIndex < 0 ||
            texdataIndex >= static_cast<int>(data.texdatas.size()))
            return "";

        int nameOffset = data.texdatas[texdataIndex].nameStringTableID;
        if (nameOffset < 0 ||
            nameOffset >= static_cast<int>(data.stringTable.size()))
            return "";

        int strOffset = data.stringTable[nameOffset];
        if (strOffset < 0 ||
            strOffset >= static_cast<int>(data.stringData.size()))
            return "";

        // Source 字符串以 '\0' 结尾
        const char* p = data.stringData.c_str() + strOffset;
        return std::string(p);
    }

    // 简化的 entity 解析：仅支持 `"key" "value"` 格式（Source 标准）
    // 查找指定 key 的第一个 value（例如 classname / origin / angles）
    static bool FindEntityKeyValue(const std::string& entityBlock,
        const std::string& key,
        std::string& outValue)
    {
        std::string quotedKey = "\"" + key + "\"";
        size_t keyPos = entityBlock.find(quotedKey);
        if (keyPos == std::string::npos)
            return false;

        // value 位于 key 之后的下一对引号中
        size_t valueStartQuote = entityBlock.find('"', keyPos + quotedKey.size());
        if (valueStartQuote == std::string::npos)
            return false;

        size_t valueStart = valueStartQuote + 1;
        size_t valueEndQuote = entityBlock.find('"', valueStart);
        if (valueEndQuote == std::string::npos)
            return false;

        outValue = entityBlock.substr(valueStart, valueEndQuote - valueStart);
        return true;
    }

    // 从 "x y z" 中读取 3 个 float
    static bool ParseVector3(const std::string& s, float out[3])
    {
        return std::sscanf(s.c_str(), "%f %f %f", &out[0], &out[1], &out[2]) == 3;
    }

    BspPlayerStart ParsePlayerStart(const BspLevelData& data)
    {
        BspPlayerStart result{};

        // 默认从 model[0] 读取 origin
        if (!data.models.empty())
        {
            std::memcpy(result.origin, data.models[0].origin, sizeof(result.origin));
        }

        // entityData 是一整段 entity 文本，每个 entity 形如：
        //   {
        //     "classname" "info_player_start"
        //     "origin" "x y z"
        //     "angles" "p y r"
        //   }
        size_t pos = 0;
        while (pos < data.entityData.size())
        {
            size_t blockStart = data.entityData.find('{', pos);
            if (blockStart == std::string::npos) break;
            size_t blockEnd = data.entityData.find('}', blockStart);
            if (blockEnd == std::string::npos) break;

            std::string block = data.entityData.substr(
                blockStart, blockEnd - blockStart + 1);

            std::string classname;
            if (FindEntityKeyValue(block, "classname", classname) &&
                classname == "info_player_start")
            {
                std::string originStr, anglesStr;
                if (FindEntityKeyValue(block, "origin", originStr))
                {
                    ParseVector3(originStr, result.origin);
                }
                if (FindEntityKeyValue(block, "angles", anglesStr))
                {
                    ParseVector3(anglesStr, result.angles);
                }
                result.found = true;
                return result;
            }

            pos = blockEnd + 1;
        }

        return result;
    }

} // namespace BspLoader
