// Copyright (c) 2026 Error7E35 Studio
// See the repository LICENSE.txt for Blue Engine licensing terms.

#pragma once
#include "BlueGameHostAPI.h"
using BlueAudioContext=uint64_t;
struct BlueAudioClipInfo{uint32_t size,rate,channels,looped;uint64_t frames,bytes;double seconds;};
struct BlueAudioEmission
{
    uint32_t size,changeVolume,changePitch,initial,shouldPause;
    uint64_t emitter;const char* clip;
    float position[3],volume,pitch,attenuation,delay;
};
struct BlueAudioListener
{
    uint32_t size,active;BlueHostClient client;
    float position[3],right[3],forward[3],up[3];
};
struct BlueAudioStatus{uint32_t size,clips,emitters,voices,deviceReady,lastError;float gain;uint64_t pcmBytes;};
struct BlueAudioAPI
{
    uint32_t size,version;
    BlueEntityResult(__cdecl* Create)(BlueGameHost,BlueAudioContext*);
    BlueEntityResult(__cdecl* Destroy)(BlueAudioContext);
    // Decodes standard encoded audio. Loop sample positions are supplied by the loader.
    BlueEntityResult(__cdecl* Load)(BlueAudioContext,const char*,const uint8_t*,uint32_t,uint32_t looped,uint64_t loopBegin,uint64_t loopEnd,BlueAudioClipInfo*);
    BlueEntityResult(__cdecl* Find)(BlueAudioContext,const char*,BlueAudioClipInfo*);
    BlueEntityResult(__cdecl* Emit)(BlueAudioContext,const BlueAudioEmission*);
    BlueEntityResult(__cdecl* Stop)(BlueAudioContext,uint64_t emitter,const char* clip,uint32_t loopsOnly);
    BlueEntityResult(__cdecl* Listener)(BlueAudioContext,const BlueAudioListener*);
    BlueEntityResult(__cdecl* Fade)(BlueAudioContext,BlueHostClient,float percent,float outSeconds,float holdSeconds,float inSeconds);
    BlueEntityResult(__cdecl* Pause)(BlueAudioContext,uint32_t paused);
    BlueEntityResult(__cdecl* ResetLevel)(BlueAudioContext);
    BlueEntityResult(__cdecl* ReadStatus)(BlueAudioContext,BlueAudioStatus*);
};
using BlueAudioGetAPIFn=const BlueAudioAPI*(__cdecl*)(uint32_t,uint32_t);

// 独立混音设置扩展，不改变已有音频 API 的对象布局。
// Independent mix settings extension; preserve the existing audio API layout.
struct BlueAudioMixSettings
{
    uint32_t size;
    float master, music;
};
struct BlueAudioMixAPI
{
    uint32_t size, version;
    BlueEntityResult(__cdecl* Read)(BlueAudioMixSettings*);
    BlueEntityResult(__cdecl* Set)(const BlueAudioMixSettings*);
};
using BlueAudioMixGetAPIFn=const BlueAudioMixAPI*(__cdecl*)(uint32_t,uint32_t);
