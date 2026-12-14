// Copyright (c) 2026 Error7E35 Studio
// See the repository LICENSE.txt for Blue Engine licensing terms.

#pragma once
// 原生字体度量扩展；不改变已有 Surface v1 ABI，也不包含 SDK 类型。
// Native font metrics extension; preserves Surface v1 ABI and contains no SDK types.
#include "BlueUIAPI.h"

struct BlueUIFontAPI
{
    uint32_t version, size;
    // 字偶调整计入左侧字符的前进量，避免同一字偶被重复计算。
    // Charge pair adjustment to the left character so each pair is counted once.
    BlueUIResult(__cdecl *Advance)(void* surface, uint32_t font, uint32_t character,
                                   uint32_t before, uint32_t after, float* advance, float* bearing);
};
