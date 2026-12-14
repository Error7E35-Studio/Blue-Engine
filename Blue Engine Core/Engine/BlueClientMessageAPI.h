// Copyright (c) 2026 Error7E35 Studio
// See the repository LICENSE.txt for Blue Engine licensing terms.

#pragma once
#include "BlueGameHostAPI.h"

// Generic in-process delivery. No SDK objects, file formats, or socket protocol.
using BlueMessageBus = uint64_t;
using BlueMessageEndpoint = uint64_t;
enum : uint32_t { BLUE_MESSAGE_RELIABLE = 1u, BLUE_MESSAGE_INITIAL = 2u };
struct BlueClientMessage
{
    uint32_t size, channel, flags, bitCount;
    int32_t code;
    uint32_t byteCount;
    uint64_t sequence, object;
    char schema[128];
    float delaySeconds=0;
};
struct BlueMessageStats
{
    uint32_t size, endpoints, pending, initial;
    uint64_t bytes, submitted, completed, failed;
};
struct BlueClientMessageAPI
{
    uint32_t size, version;
    BlueEntityResult(__cdecl* Create)(BlueGameHost, BlueMessageBus*);
    BlueEntityResult(__cdecl* Destroy)(BlueMessageBus);
    // Attach a registered LOCAL non-bot client; this never creates a player.
    BlueEntityResult(__cdecl* Attach)(BlueMessageBus, BlueHostClient, BlueMessageEndpoint*);
    BlueEntityResult(__cdecl* Detach)(BlueMessageBus, BlueMessageEndpoint);
    // Validate all recipients, copy data, then commit the entire fanout atomically.
    BlueEntityResult(__cdecl* Submit)(BlueMessageBus, const BlueClientMessage*, const void*,
        const BlueHostClient*, uint32_t recipients);
    // Read leaves the first ready packet pending. Delayed packets do not block immediate events.
    // BufferTooSmall supplies required bytes.
    BlueEntityResult(__cdecl* Read)(BlueMessageBus, BlueMessageEndpoint, BlueClientMessage*,
        void*, uint32_t capacity, uint32_t* required);
    BlueEntityResult(__cdecl* Complete)(BlueMessageBus, BlueMessageEndpoint, uint64_t sequence, uint32_t delivered);
    BlueEntityResult(__cdecl* ReadStats)(BlueMessageBus, BlueMessageStats*);
    // Reset level packets and signon history, preserving connections and counters.
    BlueEntityResult(__cdecl* ResetLevel)(BlueMessageBus);
    BlueEntityResult(__cdecl* NextRequest)(BlueMessageBus, int32_t*);
};
using BlueClientMessageGetAPIFn = const BlueClientMessageAPI*(__cdecl*)(uint32_t, uint32_t);
