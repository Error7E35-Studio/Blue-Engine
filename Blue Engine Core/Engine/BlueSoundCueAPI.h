// Copyright (c) 2026 Error7E35 Studio
// See the repository LICENSE.txt for Blue Engine licensing terms.

#pragma once
#include "BlueEntityAPI.h"
// 核心只管理普通声音事件及随机选择，不解析 Source 脚本。
// Core owns generic audio events and selection; script parsing stays in Bridge.
using BlueSoundCueContext = uint64_t;
// Adapters translate their own replacement-channel semantics to this sentinel.
inline constexpr int32_t BLUE_CUE_REPLACE_CHANNEL = -1;
enum : uint32_t
{
    BLUE_CUE_OWNER_ONLY = 1,
    BLUE_CUE_PRELOAD = 2,
    BLUE_CUE_GENDER = 4,
    BLUE_CUE_MISSING = 8
};
struct BlueSoundCueDefinition
{
    uint32_t size, flags;
    const char *name;
    float volumeMin, volumeMax;
    int32_t pitchMin, pitchMax, levelMin, levelMax, channel, delayMilliseconds;
    uint32_t firstVariant, variantCount;
};
struct BlueSoundCueVariant
{
    char wave[1024];
    uint32_t gender, present;
};
struct BlueSoundCueInfo
{
    uint32_t size, index, script, flags, variantCount;
    float volumeMin, volumeMax;
    int32_t pitchMin, pitchMax, levelMin, levelMax, channel, delayMilliseconds;
    char name[256], source[1024];
};
struct BlueSoundCueScript
{
    uint32_t size, index, dirty, overlay, active, preload;
    char file[1024];
};
struct BlueSoundCueSelection
{
    uint32_t size, variant, variantCount;
    float volume;
    int32_t pitch, level;
    char wave[1024];
};
struct BlueSoundCueAPI
{
    uint32_t size, version;
    BlueEntityResult(__cdecl *Create)(uint64_t seed, BlueSoundCueContext *);
    BlueEntityResult(__cdecl *Destroy)(BlueSoundCueContext);
    // 原子替换单个脚本；已存在的事件编号不变。overlay 不破坏基础层。
    // Replace one script atomically; event IDs remain stable and overlays retain base layers.
    BlueEntityResult(__cdecl *Import)(BlueSoundCueContext, const char *source, uint32_t overlay,
                                      uint32_t preload, const BlueSoundCueDefinition *, uint32_t,
                                      const BlueSoundCueVariant *, uint32_t);
    BlueEntityResult(__cdecl *Find)(BlueSoundCueContext, const char *, uint32_t *);
    BlueEntityResult(__cdecl *Next)(BlueSoundCueContext, uint32_t previous, uint32_t *);
    BlueEntityResult(__cdecl *Read)(BlueSoundCueContext, uint32_t, BlueSoundCueInfo *);
    BlueEntityResult(__cdecl *Variant)(BlueSoundCueContext, uint32_t, uint32_t, BlueSoundCueVariant *);
    BlueEntityResult(__cdecl *Select)(BlueSoundCueContext, uint32_t, uint32_t gender, uint32_t advance,
                                      BlueSoundCueSelection *);
    BlueEntityResult(__cdecl *Edit)(BlueSoundCueContext, uint32_t, const BlueSoundCueDefinition *,
                                    const BlueSoundCueVariant *, uint32_t);
    BlueEntityResult(__cdecl *Remove)(BlueSoundCueContext, uint32_t);
    BlueEntityResult(__cdecl *Rename)(BlueSoundCueContext, uint32_t, const char *);
    BlueEntityResult(__cdecl *Move)(BlueSoundCueContext, uint32_t, const char *);
    BlueEntityResult(__cdecl *NextScript)(BlueSoundCueContext, uint32_t previous, BlueSoundCueScript *);
    BlueEntityResult(__cdecl *Script)(BlueSoundCueContext, uint32_t, BlueSoundCueScript *);
    BlueEntityResult(__cdecl *CleanScript)(BlueSoundCueContext, uint32_t);
    BlueEntityResult(__cdecl *ClearOverrides)(BlueSoundCueContext);
    BlueEntityResult(__cdecl *Present)(BlueSoundCueContext, uint32_t, uint32_t, uint32_t);
};
using BlueSoundCueGetAPIFn = const BlueSoundCueAPI *(__cdecl *)(uint32_t, uint32_t);
