// Copyright (c) 2026 Error7E35 Studio
// See the repository LICENSE.txt for Blue Engine licensing terms.

#pragma once
// 原生字符串/二进制数据表，无网络协议和 SDK 回调。/ Native string/blob tables without wire formats or SDK
// callbacks.
#include "BlueEntityAPI.h"
struct BlueStringTableInfo
{
    uint32_t size, slot, capacity, count, entryBits, fixedBytes, networkBits, filenames, clientAdd, revision;
    int32_t tick, changed;
    char name[128];
};
struct BlueStringTableAPI
{
    uint32_t size, version;
    BlueEntityResult(__cdecl *Create)(uint64_t *);
    BlueEntityResult(__cdecl *Destroy)(uint64_t);
    BlueEntityResult(__cdecl *Clear)(uint64_t);
    BlueEntityResult(__cdecl *AddTable)(uint64_t, const BlueStringTableInfo *, uint64_t *);
    BlueEntityResult(__cdecl *Info)(uint64_t, uint64_t, BlueStringTableInfo *);
    BlueEntityResult(__cdecl *Configure)(uint64_t, uint64_t, int32_t, uint32_t);
    BlueEntityResult(__cdecl *Put)(uint64_t, uint64_t, uint32_t, const char *, const void *, int32_t,
                                   int32_t *, uint32_t *);
    BlueEntityResult(__cdecl *Find)(uint64_t, uint64_t, const char *, int32_t *);
    BlueEntityResult(__cdecl *Text)(uint64_t, uint64_t, uint32_t, char *, uint32_t, uint32_t *);
    BlueEntityResult(__cdecl *Data)(uint64_t, uint64_t, uint32_t, void *, uint32_t, uint32_t *);
    BlueEntityResult(__cdecl *SetData)(uint64_t, uint64_t, uint32_t, const void *, uint32_t, uint32_t *);
};
