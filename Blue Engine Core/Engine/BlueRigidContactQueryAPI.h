// Copyright (c) 2026 Error7E35 Studio
// See the repository LICENSE.txt for Blue Engine licensing terms.

#pragma once
#include "BlueRigidBodyAPI.h"

// Separate extension: the existing rigid-body ABI remains unchanged.
// Contacts retain their published ordering, tokens and numeric values.
// BufferTooSmall reports the full count; the buffer may contain a prefix.
struct BlueRigidContactQueryAPI
{
    uint32_t size, version;
    BlueEntityResult(__cdecl *ReadForBody)(BlueRigidEnvironment, uint64_t body,
                                          BlueRigidContact *, uint32_t capacity, uint32_t *count);
};
using BlueRigidContactQueryGetAPIFn = const BlueRigidContactQueryAPI *(__cdecl *)(uint32_t, uint32_t);
