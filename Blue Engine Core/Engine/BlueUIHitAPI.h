// Copyright (c) 2026 Error7E35 Studio
// See the repository LICENSE.txt for Blue Engine licensing terms.

#pragma once
// 原生输入只传坐标和面板 ID；控件专有命中规则由宿主适配。
// Native input exchanges coordinates/IDs; the host adapts control-specific hit rules.
#include "BlueUIAPI.h"
using BlueUIHitResolver = uint32_t(__cdecl*)(void*,uint32_t,int32_t,int32_t);
struct BlueUIHitAPI
{
    uint32_t version,size;
    BlueUIResult(__cdecl* SetResolver)(void*,BlueUIHitResolver,void*);
};
