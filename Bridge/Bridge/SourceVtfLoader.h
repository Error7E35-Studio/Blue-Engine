// Copyright (c) 2026 Error7E35 Studio (Blue Engine contributions).
// See the repository LICENSE.txt for Blue Engine licensing terms.

#pragma once

#include "SourceAssetTypes.h"

#include <cstddef>
#include <string>

namespace BlueSource
{
    bool LoadVtf(
        const void* bytes,
        std::size_t byteCount,
        const std::string& sourceName,
        TextureAsset& output,
        std::string& error,
        bool allowCubemap = false);
}