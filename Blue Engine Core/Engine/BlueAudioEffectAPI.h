// Copyright (c) 2026 Error7E35 Studio
// See the repository LICENSE.txt for Blue Engine licensing terms.

#pragma once
#include "BlueAudioAPI.h"

// Generic listener processing; adapters translate their own preset formats.
struct BlueAudioListenerEffect
{
    uint32_t size, exponentialFade;
    float gain, highFrequencyGain, toneHz, toneGain, duration, fadeSeconds;
};
struct BlueAudioEffectState
{
    uint32_t size, active;
    BlueHostClient client;
    float elapsed, amount;
};
struct BlueAudioEffectAPI
{
    uint32_t size, version;
    BlueEntityResult(__cdecl *Set)(BlueAudioContext,BlueHostClient,const BlueAudioListenerEffect *);
    BlueEntityResult(__cdecl *Read)(BlueAudioContext,BlueAudioEffectState *);
};
using BlueAudioEffectGetAPIFn=const BlueAudioEffectAPI *(__cdecl *)(uint32_t,uint32_t);
