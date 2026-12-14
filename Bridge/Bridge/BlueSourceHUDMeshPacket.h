// Copyright (c) 2026 Error7E35 Studio (Blue Engine contributions).
// See the repository LICENSE.txt for Blue Engine licensing terms.

#pragma once
#include "BridgeExport.h"
#include <stdint.h>
struct BlueSourceHUDVertex
{
    float position[3],uv[2];
    uint8_t color[4];
};
struct BlueSourceHUDMeshPacket
{
    uint32_t size,vertexCount;
    const BlueSourceHUDVertex *vertices;
    const char *material;
    uint32_t additive;
};
extern "C" BLUE_BRIDGE_API uint32_t __cdecl BlueBridge_SubmitHUDMeshPacket(const BlueSourceHUDMeshPacket *);
