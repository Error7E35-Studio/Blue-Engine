// Copyright (c) 2026 Error7E35 Studio
// See the repository LICENSE.txt for Blue Engine licensing terms.

#pragma once
#include "BlueEntityAPI.h"

using BlueGameHost = uint64_t;
using BlueHostClient = uint64_t;
enum BlueHostClientFlags : uint32_t
{
    BLUE_HOST_CLIENT_FAKE = 1u << 0,
    BLUE_HOST_CLIENT_LOCAL = 1u << 1,
    BLUE_HOST_CLIENT_NAME_LOCKED = 1u << 2,
    BLUE_HOST_CLIENT_RELAY = 1u << 3,
    BLUE_HOST_CLIENT_REPLAY = 1u << 4
};
struct BlueHostClientRegistration
{
    uint32_t size;
    uint32_t preferredSlot; // UINT32_MAX chooses a free zero-based slot
    uint32_t flags;
    const char* name;       // UTF-8, at most 127 bytes
};
struct BlueHostIdentity
{
    uint32_t size;
    uint32_t authenticated;
    uint64_t platformId;
    uint32_t profileAccountId;
    const char* networkIdentity; // UTF-8 identity supplied by the actual authentication provider
    const char* profileName;
};
struct BlueHostClientInfo
{
    uint32_t size;
    uint32_t slot;
    BlueHostClient client;
    int32_t userId;
    uint32_t flags;
    uint32_t authenticated;
    uint32_t profileAccountId;
    uint64_t platformId;
    BlueEntityHandle viewEntity;
    float crosshairPitch;
    float crosshairYaw;
    char name[128];
    char profileName[128];
    char networkIdentity[128];
};
struct BlueGameHostInfo
{
    uint32_t size;
    uint32_t maxClients;
    uint32_t registeredClients;
    uint32_t reserved;
    uint64_t serverPlatformId;
    char currentSave[1024];
    char lastLoadedSave[1024];
};
struct BlueGameHostAPI
{
    uint32_t size;
    uint32_t version;
    // New hosts have no clients. Register only after the real connection is accepted.
    // Registry operations do not create game DLL entities or implement network transport.
    BlueEntityResult(__cdecl* Create)(uint32_t maxClients, BlueGameHost*);
    BlueEntityResult(__cdecl* Destroy)(BlueGameHost);
    BlueEntityResult(__cdecl* RegisterClient)(BlueGameHost, const BlueHostClientRegistration*, BlueHostClientInfo*);
    BlueEntityResult(__cdecl* UnregisterClient)(BlueGameHost, BlueHostClient);
    BlueEntityResult(__cdecl* ReadClient)(BlueGameHost, uint32_t slot, BlueHostClientInfo*);
    BlueEntityResult(__cdecl* SetIdentity)(BlueGameHost, BlueHostClient, const BlueHostIdentity*);
    BlueEntityResult(__cdecl* SetNameLocked)(BlueGameHost, BlueHostClient, uint32_t locked);
    // Entity is an Engine handle, never a game/SDK pointer. Caller owns its lifetime.
    BlueEntityResult(__cdecl* SetView)(BlueGameHost, BlueHostClient, BlueEntityHandle);
    BlueEntityResult(__cdecl* SetCrosshair)(BlueGameHost, BlueHostClient, float pitch, float yaw);
    // UTF-8 user values are limited to 1024 bytes. Count includes the final NUL.
    BlueEntityResult(__cdecl* ReadUserValue)(BlueGameHost, BlueHostClient, const char* key,
        char* output, uint32_t capacity, uint32_t* count);
    BlueEntityResult(__cdecl* WriteUserValue)(BlueGameHost, BlueHostClient, const char* key, const char* value);
    BlueEntityResult(__cdecl* ReadHost)(BlueGameHost, BlueGameHostInfo*);
    BlueEntityResult(__cdecl* SetServerIdentity)(BlueGameHost, uint64_t authenticatedPlatformId);
    // Metadata notification after the real save/load completes; no save file is created here.
    BlueEntityResult(__cdecl* SetSaveInfo)(BlueGameHost, const char* current, const char* lastLoaded);
};
using BlueGameHostGetAPIFn = const BlueGameHostAPI* (__cdecl*)(uint32_t, uint32_t);
