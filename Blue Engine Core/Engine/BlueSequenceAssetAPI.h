// Copyright (c) 2026 Error7E35 Studio
// See the repository LICENSE.txt for Blue Engine licensing terms.

#pragma once
#include "BlueEntityAPI.h"

// 通用带时间和字符串依赖的二进制资源；Core 不解释 VCD、CRC 路径或压缩格式。
// Generic timed binary records; Core never interprets VCD, paths or compression.
using BlueSequenceCatalog=uint64_t;
struct BlueSequenceRecord
{
    uint32_t size;
    uint64_t key;
    uint32_t milliseconds,userTag,decodedBytes;
    const uint8_t* payload;uint32_t payloadBytes;
    const uint32_t* strings;uint32_t stringCount;
};
struct BlueSequenceDefinition
{
    uint32_t size;
    const char* const* strings;uint32_t stringCount;
    const BlueSequenceRecord* records;uint32_t recordCount;
};
struct BlueSequenceInfo
{
    uint32_t size,index;
    uint64_t key;
    uint32_t milliseconds,userTag,decodedBytes,payloadBytes,stringCount;
};
struct BlueSequenceAssetAPI
{
    uint32_t size,version;
    // Copies/validates a complete catalog before publishing its handle.
    BlueEntityResult(__cdecl* Create)(const BlueSequenceDefinition*,BlueSequenceCatalog*);
    BlueEntityResult(__cdecl* Destroy)(BlueSequenceCatalog);
    BlueEntityResult(__cdecl* Find)(BlueSequenceCatalog,uint64_t key,BlueSequenceInfo*);
    BlueEntityResult(__cdecl* GetInfo)(BlueSequenceCatalog,uint32_t,BlueSequenceInfo*);
    BlueEntityResult(__cdecl* ReadPayload)(BlueSequenceCatalog,uint32_t,uint8_t*,uint32_t,uint32_t*);
    BlueEntityResult(__cdecl* ReadDependencies)(BlueSequenceCatalog,uint32_t,uint32_t*,uint32_t,uint32_t*);
    BlueEntityResult(__cdecl* ReadString)(BlueSequenceCatalog,uint32_t,char*,uint32_t,uint32_t*);
    // Idempotent by key, existing records never change index or content.
    BlueEntityResult(__cdecl* Add)(BlueSequenceCatalog,const BlueSequenceRecord*,BlueSequenceInfo*);
};
using BlueSequenceAssetGetAPIFn=const BlueSequenceAssetAPI*(__cdecl*)(uint32_t,uint32_t);
