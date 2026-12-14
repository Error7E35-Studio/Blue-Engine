// Copyright (c) 2026 Error7E35 Studio (Blue Engine contributions).
// See the repository LICENSE.txt for Blue Engine licensing terms.

#pragma once
#include "BridgeExport.h"
#include <stdint.h>

// Source-facing borrowed values only. Bridge converts coordinates/materials
// into the generic BlueModelRenderAPI; no SDK object enters the core.
struct BlueSourceSpritePacket
{
    uint32_t size;
    float origin[3], right[3], up[3], width, height;
    uint8_t color[4];
};
extern "C" BLUE_BRIDGE_API uint32_t __cdecl BlueBridge_SubmitSpritePacket(
    const BlueSourceSpritePacket *packet);
