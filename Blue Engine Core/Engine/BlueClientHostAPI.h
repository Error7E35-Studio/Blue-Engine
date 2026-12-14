// Copyright (c) 2026 Error7E35 Studio
// See the repository LICENSE.txt for Blue Engine licensing terms.

#pragma once
// 原生客户端宿主，不包含游戏 SDK、模型格式或 UI ABI。
// Native client host without game SDK types, model formats or UI ABI objects.
#include "BlueGameHostAPI.h"

using BlueClientHost = uint64_t;
enum BlueClientOption : uint32_t
{
    BlueClientConsole = 1,
    BlueClientLoading = 2,
    BlueClientMapFailed = 4,
    BlueClientRestrictServer = 8,
    BlueClientRestrictClient = 16,
    BlueClientPaused = 32,
    BlueClientUIVisible = 64,
    BlueClientGameplayUI = 128
};
enum class BlueClientText : uint32_t
{
    GameDirectory,
    Language,
    Level,
    RecentSave,
    Presence
};
enum class BlueClientCommandKind : uint32_t
{
    LocalRestricted,
    LocalTrusted,
    Server
};
struct BlueClientDescription
{
    uint32_t size;
    BlueGameHost host;
    const char *gameDirectory;
    const char *language;
    uint32_t appId;
};
struct BlueClientStatus
{
    uint32_t size, flags, connected, inGame, localPlayer, maxClients, width, height, active, windowed, appId;
    int32_t desktopWidth, desktopHeight;
    double seconds;
    float angles[3];
};
struct BlueClientMode
{
    int32_t width, height, bits, refresh;
};
using BlueClientCommandFn = uint32_t(__cdecl *)(void *, BlueClientCommandKind, const char *);
struct BlueClientHostAPI
{
    uint32_t size, version;
    BlueEntityResult(__cdecl *Create)(const BlueClientDescription *, BlueClientHost *);
    BlueEntityResult(__cdecl *Destroy)(BlueClientHost);
    BlueEntityResult(__cdecl *Read)(BlueClientHost, BlueClientStatus *);
    BlueEntityResult(__cdecl *Text)(BlueClientHost, BlueClientText, char *, uint32_t, uint32_t *);
    BlueEntityResult(__cdecl *SetText)(BlueClientHost, BlueClientText, const char *);
    BlueEntityResult(__cdecl *Options)(BlueClientHost, uint32_t mask, uint32_t value);
    BlueEntityResult(__cdecl *Angles)(BlueClientHost, const float *);
    // 原生矩阵按列存储；适配器负责 SDK 矩阵与坐标基转换。
    // Native matrices are column-major; adapters convert SDK matrix layout and coordinate bases.
    BlueEntityResult(__cdecl *Matrices)(BlueClientHost, float *view, float *viewProjection);
    BlueEntityResult(__cdecl *Bind)(BlueClientHost, uint32_t nativeKey, const char *command);
    BlueEntityResult(__cdecl *Binding)(BlueClientHost, uint32_t nativeKey, char *, uint32_t, uint32_t *);
    BlueEntityResult(__cdecl *KeyForBinding)(BlueClientHost, const char *, uint32_t *);
    BlueEntityResult(__cdecl *StartKeyTrap)(BlueClientHost);
    BlueEntityResult(__cdecl *CheckKeyTrap)(BlueClientHost, uint32_t *);
    BlueEntityResult(__cdecl *Queue)(BlueClientHost, BlueClientCommandKind, const char *);
    BlueEntityResult(__cdecl *Pump)(BlueClientHost, BlueClientCommandFn, void *, uint32_t *executed);
    BlueEntityResult(__cdecl *Modes)(BlueClientHost, BlueClientMode *, uint32_t, uint32_t *);
    BlueEntityResult(__cdecl *Disconnect)(BlueClientHost);
};
