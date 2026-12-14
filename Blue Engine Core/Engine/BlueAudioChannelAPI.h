// Copyright (c) 2026 Error7E35 Studio
// See the repository LICENSE.txt for Blue Engine licensing terms.

#pragma once
#include "BlueAudioAPI.h"

// 声道控制使用普通数据，与原环境音 API 共用上下文和 OpenAL 后端。
// Channel control shares the existing audio context and OpenAL backend.
enum BlueAudioChannelFlags : uint32_t
{
    BLUE_AUDIO_INITIAL = 1u << 0,
    BLUE_AUDIO_PAUSABLE = 1u << 1,
    BLUE_AUDIO_KEEP_CHANNEL = 1u << 2,
    BLUE_AUDIO_FOLLOW_OWNER = 1u << 3,
    BLUE_AUDIO_REPLACE_SAMPLE = 1u << 4,
    BLUE_AUDIO_SPATIAL_STEREO = 1u << 5
};
enum BlueAudioControlFlags : uint32_t
{
    BLUE_AUDIO_STOP = 1u << 0,
    BLUE_AUDIO_EXIT_LOOP = 1u << 1,
    BLUE_AUDIO_VOLUME = 1u << 2,
    BLUE_AUDIO_PITCH = 1u << 3
};
struct BlueAudioChannelEmission
{
    uint32_t size;
    BlueEntityHandle owner;
    int32_t channel; // 0 自动分配；正数替换同属主声道。 / 0 auto; positive slots replace.
    uint32_t flags;
    const char *clip;
    const BlueHostClient *recipients;
    uint32_t recipientCount;
    float position[3], ownerPosition[3];
    float volume, pitch, attenuation, delay;
};
struct BlueAudioChannelControl
{
    uint32_t size;
    BlueEntityHandle owner;
    int32_t channel;  // -1 匹配全部声道。 / -1 matches all channels.
    const char *clip; // nullptr 匹配全部样本。 / nullptr matches every sample.
    uint32_t flags;
    float volume, pitch;
};
struct BlueAudioChannelVoice
{
    uint32_t size;
    uint64_t voice;
    BlueEntityHandle owner;
    int32_t channel;
    uint32_t flags, started;
    float position[3], volume, pitch;
    char clip[1024];
};
struct BlueAudioSegment
{
    const char *clip;
    float beginFraction, endFraction, volume, speed;
};
struct BlueAudioChannelAPI
{
    uint32_t size, version;
    // action 0 查询，1 保留预缓存登记；PCM 可回收并在播放前重新解码。
    // Action 0 queries, 1 retains registration; PCM may be reclaimed/redecoded before playback.
    BlueEntityResult(__cdecl *Cache)(BlueAudioContext, const char *clip, uint32_t action, uint32_t *pinned);
    BlueEntityResult(__cdecl *Emit)(BlueAudioContext, const BlueAudioChannelEmission *, uint64_t *voice);
    BlueEntityResult(__cdecl *Control)(BlueAudioContext, const BlueAudioChannelControl *);
    BlueEntityResult(__cdecl *Move)(BlueAudioContext, BlueEntityHandle owner, const float *position);
    BlueEntityResult(__cdecl *Read)(BlueAudioContext, BlueAudioChannelVoice *, uint32_t capacity,
                                    uint32_t *count);
    // 将已解码片段组合为实际 PCM；不在 Bridge 中维护混音器。
    // Build real PCM from decoded segments; mixing remains in Engine.
    BlueEntityResult(__cdecl *Sequence)(BlueAudioContext, const char *name, const BlueAudioSegment *,
                                        uint32_t count, BlueAudioClipInfo *);
    BlueEntityResult(__cdecl *Update)(BlueAudioContext);
};
using BlueAudioChannelGetAPIFn = const BlueAudioChannelAPI *(__cdecl *)(uint32_t, uint32_t);
