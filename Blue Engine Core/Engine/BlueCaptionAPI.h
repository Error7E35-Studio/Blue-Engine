// Copyright (c) 2026 Error7E35 Studio
// See the repository LICENSE.txt for Blue Engine licensing terms.

#pragma once
#include "BlueEntityAPI.h"
using BlueCaptionCatalog=uint64_t;
enum class BlueCaptionEffect:uint32_t {Fade=0,Flicker=1,Typewriter=2};
struct BlueCaptionStyle
{
    uint32_t size;
    BlueCaptionEffect effect;
    float x,y,fadeIn,fadeOut,hold,highlightDelay;
    uint8_t primary[4],secondary[4],backdrop[4];
    uint32_t roundedBackdrop;
    float backdropScale;
};
struct BlueCaptionDefinition
{
    uint32_t size;
    const char* name;
    const char* text;
    const char* font; // empty uses the renderer's default font
    const char* clearName; // empty means no previous named message is cleared
    BlueCaptionStyle style;
};
enum class BlueCaptionField:uint32_t {Name=0,Text=1,Font=2,ClearName=3};
struct BlueCaptionAPI
{
    uint32_t size,version;
    BlueEntityResult(__cdecl* Create)(const BlueCaptionDefinition*,uint32_t,BlueCaptionCatalog*);
    BlueEntityResult(__cdecl* Destroy)(BlueCaptionCatalog);
    BlueEntityResult(__cdecl* Find)(BlueCaptionCatalog,const char*,uint32_t*);
    BlueEntityResult(__cdecl* GetStyle)(BlueCaptionCatalog,uint32_t,BlueCaptionStyle*);
    BlueEntityResult(__cdecl* ReadString)(BlueCaptionCatalog,uint32_t,BlueCaptionField,char*,uint32_t,uint32_t*);
};
using BlueCaptionGetAPIFn=const BlueCaptionAPI*(__cdecl*)(uint32_t,uint32_t);
