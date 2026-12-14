// Copyright (c) 2026 Error7E35 Studio
// See the repository LICENSE.txt for Blue Engine licensing terms.

#pragma once
#include "BlueUIAPI.h"
struct BlueUIGlyphQuad
{
    uint32_t size,texture;
    BlueUIFontMetrics metrics;
    float left,top,right,bottom,u0,v0,u1,v1;
};
struct BlueUIGlyphAPI
{
    uint32_t version,size;
    BlueUIResult(__cdecl *Read)(void *,uint32_t font,uint32_t character,BlueUIGlyphQuad *);
};
