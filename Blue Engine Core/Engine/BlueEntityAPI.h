// Copyright (c) 2026 Error7E35 Studio
// See the repository LICENSE.txt for Blue Engine licensing terms.

#pragma once

#include <cstdint>

// Blue 自有实体句柄，不暴露 ECS 容器或 Source 类型。
// Blue-owned handles without ECS containers or Source types.
using BlueEntityHandle = uint64_t;

enum class BlueEntityResult : uint32_t
{
    Ok = 0,
    InvalidArgument = 1,
    NotReady = 2,
    WrongThread = 3,
    InvalidHandle = 4,
    AllocationFailed = 5,
    InternalError = 6,
    BufferTooSmall = 7
};
struct BlueEntityAPI
{
    uint32_t size;
    uint32_t version;

    BlueEntityResult(__cdecl* Create)(BlueEntityHandle* output);
    BlueEntityResult(__cdecl* Destroy)(BlueEntityHandle entity);
    BlueEntityResult(__cdecl* IsAlive)(
        BlueEntityHandle entity,
        uint32_t* output);
};

using BlueEntityGetAPIFn =
const BlueEntityAPI* (__cdecl*)(uint32_t version, uint32_t size);