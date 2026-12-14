// Copyright (c) 2026 Error7E35 Studio (Blue Engine contributions).
// See the repository LICENSE.txt for Blue Engine licensing terms.

#pragma once
#include <cstdint>
#include <vector>

namespace BlueSource
{
    // Source 格式转换边界，Core 只保存不透明字节。
    // Decode only at the Source boundary; Core stores opaque bytes.
    uint32_t SceneDecodedSize(const uint8_t* bytes,uint32_t count);
    bool SceneIsCompressed(const uint8_t* bytes,uint32_t count);
    std::vector<uint8_t> DecodeSceneBytes(const std::vector<uint8_t>& input);
}
