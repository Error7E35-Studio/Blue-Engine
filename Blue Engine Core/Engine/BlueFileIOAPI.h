// Copyright (c) 2026 Error7E35 Studio
// See the repository LICENSE.txt for Blue Engine licensing terms.

#pragma once
#include "BlueEntityAPI.h"
struct BlueFileInfo
{
    uint32_t size,reserved;
    uint64_t bytes;
    uint64_t modifiedUtc100ns; // UTC, 100 ns ticks since 1601-01-01
};
struct BlueFileIOAPI
{
    uint32_t size,version;
    // UTF-8 physical path. Failure preserves info; nativeError receives Win32 error.
    BlueEntityResult(__cdecl* QueryFile)(const char*,BlueFileInfo*,uint32_t* nativeError);
    // Writes below an existing root directory. Parent directory must already exist.
    // Commits by replacement only after the full temporary file is flushed.
    BlueEntityResult(__cdecl* WriteAtomic)(const char* root,const char* relative,
        const uint8_t* bytes,uint64_t count,uint32_t* nativeError);
};
using BlueFileIOGetAPIFn=const BlueFileIOAPI*(__cdecl*)(uint32_t,uint32_t);
