// Copyright (c) 2026 Error7E35 Studio
// See the repository LICENSE.txt for Blue Engine licensing terms.

#pragma once
#include "BlueEntityAPI.h"

// 通用字节流服务。核心不接触 Source、VPK 或 SDK 对象。
// Generic byte streams; the core sees no Source, VPK or SDK objects.
using BlueStreamHandle = uint64_t;
struct BlueStreamState
{
    uint64_t length, position;
    uint32_t error, eof;
};
struct BlueStreamEntry
{
    char name[1024];
    uint32_t directory, writable;
    uint64_t length;
    int64_t modifiedUnix;
};
enum BluePathOperation : uint32_t
{
    BLUE_PATH_QUERY,
    BLUE_PATH_MKDIR,
    BLUE_PATH_REMOVE,
    BLUE_PATH_RENAME,
    BLUE_PATH_WRITABLE,
    BLUE_PATH_CURRENT // 返回真实进程工作目录到 name。Return the process working directory in name.
};
struct BlueStreamAPI
{
    uint32_t size, version;
    BlueEntityResult(__cdecl *Open)(const char *utf8Path, const char *mode, BlueStreamHandle *);
    BlueEntityResult(__cdecl *Memory)(const void *bytes, uint64_t size, BlueStreamHandle *);
    BlueEntityResult(__cdecl *Close)(BlueStreamHandle);
    BlueEntityResult(__cdecl *Read)(BlueStreamHandle, void *, uint32_t, uint32_t *transferred);
    BlueEntityResult(__cdecl *Write)(BlueStreamHandle, const void *, uint32_t, uint32_t *transferred);
    BlueEntityResult(__cdecl *Seek)(BlueStreamHandle, int64_t offset, uint32_t origin);
    BlueEntityResult(__cdecl *State)(BlueStreamHandle, BlueStreamState *);
    BlueEntityResult(__cdecl *Flush)(BlueStreamHandle);
    BlueEntityResult(__cdecl *Path)(uint32_t operation, const char *path, const char *other, uint32_t value,
                                    BlueStreamEntry *);
    // 输出为一次目录快照；容量不足返回所需数量，不返回半份结果。
    // Enumerate a directory snapshot; report required capacity without partial output.
    BlueEntityResult(__cdecl *List)(const char *directory, BlueStreamEntry *, uint32_t capacity,
                                    uint32_t *count);
};
using BlueStreamGetAPIFn = const BlueStreamAPI *(__cdecl *)(uint32_t, uint32_t);
