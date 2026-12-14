// Copyright (c) 2026 Error7E35 Studio
// See the repository LICENSE.txt for Blue Engine licensing terms.

#pragma once
#include "BlueEntityAPI.h"
struct BlueScreenNotice
{
    uint32_t size,line,flags; // flags bit 0 requests fixed-width text
    float seconds; // -1: next visible frame only; 0: clear; >0: monotonic lifetime
    float color[3]; // RGB 0..1
    const char* text; // at most 2047 bytes, copied during Post
};
struct BlueScreenNoticeAPI
{
    uint32_t size,version;
    BlueEntityResult(__cdecl* Post)(const BlueScreenNotice*);
    BlueEntityResult(__cdecl* Clear)(uint32_t line);
};
using BlueScreenNoticeGetAPIFn=const BlueScreenNoticeAPI*(__cdecl*)(uint32_t,uint32_t);
