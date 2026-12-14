// Copyright (c) 2026 Error7E35 Studio
// See the repository LICENSE.txt for Blue Engine licensing terms.

#pragma once
#include "BlueModelAssetAPI.h"
// Lightweight validated model-kind query; preserves all existing model API layouts.
struct BlueModelKindAPI {
 uint32_t size,version;
 BlueEntityResult(__cdecl *Read)(uint32_t resource,uint32_t* kind);
};
using BlueModelKindGetAPIFn=const BlueModelKindAPI*(__cdecl *)(uint32_t,uint32_t);
