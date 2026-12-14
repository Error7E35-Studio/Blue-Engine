// Copyright (c) 2026 Error7E35 Studio
// See the repository LICENSE.txt for Blue Engine licensing terms.

#pragma once
#include "BlueAudioChannelAPI.h"
// Two authored mono layers in an interleaved stereo asset. The native mixer
// crossfades them using listener distance, facing, or radial motion.
enum class BlueAudioLayerMode : uint32_t { Distance=1, Facing=2, RadialMotion=3 };
struct BlueAudioLayerEmission
{
    uint32_t size;
    const BlueAudioChannelEmission *sound;
    BlueAudioLayerMode mode;
    float direction[3], nearDistance, farDistance;
};
struct BlueAudioLayerAPI
{
    uint32_t size,version;
    BlueEntityResult(__cdecl *Emit)(BlueAudioContext,const BlueAudioLayerEmission *,uint64_t *voice);
};
using BlueAudioLayerGetAPIFn=const BlueAudioLayerAPI *(__cdecl *)(uint32_t,uint32_t);
