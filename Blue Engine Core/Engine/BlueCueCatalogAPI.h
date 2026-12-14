// Copyright (c) 2026 Error7E35 Studio
// See the repository LICENSE.txt for Blue Engine licensing terms.

#pragma once
#include "BlueEntityAPI.h"

// 通用命名条目目录；Engine 不解析 Source 语音脚本或 SDK 类型。
// Generic named cues; Engine never interprets Source script syntax.
using BlueCueCatalog = uint64_t;
struct BlueCueDefinition
{
    uint32_t size;
    const char* name;       // printable ASCII, 1..255 bytes
    const char* group;      // empty means no group
    uint32_t order;         // caller-defined ordering within the group
    const char* payload;    // opaque UTF-8 or source bytes, at most 8192 bytes
};
struct BlueCueSelection
{
    uint32_t size;
    uint32_t recordIndex;
    uint32_t ordinal;
    uint32_t nextOrdinal;
    char name[256];
};
struct BlueCueCatalogAPI
{
    uint32_t size;
    uint32_t version;
    BlueEntityResult(__cdecl* Create)(uint64_t seed, BlueCueCatalog*);
    BlueEntityResult(__cdecl* Destroy)(BlueCueCatalog);
    // Whole batch commits atomically; existing source key is idempotent.
    // Source handles are one-based; record/group indices are zero-based.
    BlueEntityResult(__cdecl* Import)(BlueCueCatalog, const char* source,
        const BlueCueDefinition*, uint32_t count, uint32_t* sourceIndex);
    BlueEntityResult(__cdecl* FindRecord)(BlueCueCatalog, const char*, uint32_t*);
    BlueEntityResult(__cdecl* FindGroup)(BlueCueCatalog, const char*, uint32_t*);
    BlueEntityResult(__cdecl* ReadRecordName)(BlueCueCatalog, uint32_t, char*, uint32_t, uint32_t*);
    BlueEntityResult(__cdecl* ReadGroupName)(BlueCueCatalog, uint32_t, char*, uint32_t, uint32_t*);
    BlueEntityResult(__cdecl* ReadPayload)(BlueCueCatalog, uint32_t, char*, uint32_t, uint32_t*);
    // mode 0: shuffled non-repeating bag; mode 1: caller-managed sequential cursor.
    // A sequential cursor beyond the end wraps when reset=1, otherwise repeats the final entry.
    // nameCapacity includes NUL. Failure changes neither selection nor random/bag state.
    BlueEntityResult(__cdecl* Select)(BlueCueCatalog, uint32_t group, uint32_t mode,
        uint32_t cursor, uint32_t reset, uint32_t nameCapacity, BlueCueSelection*);
};
using BlueCueCatalogGetAPIFn = const BlueCueCatalogAPI* (__cdecl*)(uint32_t, uint32_t);
