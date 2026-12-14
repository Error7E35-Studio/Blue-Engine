// Copyright (c) 2026 Error7E35 Studio
// See the repository LICENSE.txt for Blue Engine licensing terms.

#pragma once
#include "BlueUIAPI.h"
struct BlueUISurfaceExtrasAPI
{
    uint32_t version, size;
    // Viewport: 0 read, 1 replace, 2 push+replace, 3 pop.
    BlueUIResult(__cdecl *Viewport)(void *, uint32_t, BlueUIRect *);
    // Clip: 0 read, 1 replace rect, 2 replace disabled state.
    BlueUIResult(__cdecl *Clip)(void *, uint32_t, BlueUIRect *, uint32_t *);
    BlueUIResult(__cdecl *FontFile)(void *, const uint8_t *, uint32_t, uint32_t *);
    BlueUIResult(__cdecl *FontEffects)(void *, uint32_t, int32_t, int32_t);
    BlueUIResult(__cdecl *TextBox)(void *, uint32_t, const wchar_t *, uint32_t, float, float, float, float,
                                   uint32_t, uint32_t, uint32_t, int32_t *);
};
