// Copyright (c) 2026 Error7E35 Studio
// See the repository LICENSE.txt for Blue Engine licensing terms.

#pragma once
// 菜单音频不需要虚构的游戏玩家；复用原生 PCM/OpenAL 服务。
// Menu audio needs no fabricated game player; reuse native PCM/OpenAL services.
#include "BlueAudioAPI.h"
struct BlueUIAudioAPI
{
    uint32_t size, version;
    BlueEntityResult(__cdecl *Create)(BlueAudioContext*);
};
