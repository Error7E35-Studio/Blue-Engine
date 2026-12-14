// Copyright (c) 2026 Error7E35 Studio (Blue Engine contributions).
// See the repository LICENSE.txt for Blue Engine licensing terms.

// Bridge 的 SDK 窄字符 ABI；不向 Engine 核心引入 SDK 类型。
// SDK console objects remain inside Bridge.
#ifdef _UNICODE
#undef _UNICODE
#endif
#ifdef UNICODE
#undef UNICODE
#endif
#ifndef COMPILER_MSVC
#define COMPILER_MSVC 1
#endif
#if defined(_M_X64)
#ifndef COMPILER_MSVC64
#define COMPILER_MSVC64 1
#endif
#ifndef PLATFORM_64BITS
#define PLATFORM_64BITS 1
#endif
#endif
#include "BlueTier0Binding.h"
#include "BlueWorldServiceBinding.h"
#include "BlueAudioAPI.h"
#include <algorithm>
#include <cmath>
#include <cstring>
#include <cstdlib>
#include <cassert>
#include <memory>
#include <exception>
#include <vector>
#include "tier1/tier1.h"
#include "icvar.h"

ICvar* BlueBridge_GetCvarInterface();
void BlueBridge_RequestMapCommand(const char* name);

namespace
{
    std::vector<std::unique_ptr<ConVar>> g_variables;
    std::unique_ptr<ConCommand> g_impulse;
    std::unique_ptr<ConCommand> g_map;
    bool g_ready = false;
    bool g_attempted = false;

    struct Default
    {
        const char* name;
        const char* value;
        int flags;
        const char* help;
    };
    // 这些是当前单机、主线程宿主的真实配置，不代表已实现录像或多线程游戏逻辑。
    // Real defaults for the current single-process, host-thread runtime.
    const Default kDefaults[] = {
        {"volume", "1", FCVAR_ARCHIVE, "Master playback volume, from zero to one."},
        {"snd_musicvolume", "1", FCVAR_ARCHIVE, "Music playback volume, relative to master volume."},
        // 本地玩家与 soundscape 会读取并重置这个宿主拥有的配置对象。
        // The local player and soundscape read/reset this host-owned configuration object.
        {"snd_soundmixer", "Default_Mix", 0, "Soundscape-selected sound mixer."},
        // Source 的声音系统在初始化时缓存此指针，首次实体激活之前必须存在。
        // Source caches this pointer during sound initialization, before level activation.
        {"closecaption", "0", FCVAR_ARCHIVE | FCVAR_USERINFO, "Enable Source closed captions for this client."},
        {"mat_vsync", "1", FCVAR_ARCHIVE, "Synchronize presentation with the display."},
        {"mat_antialias", "0", FCVAR_ARCHIVE, "MSAA sample count; zero disables MSAA."},
        {"mat_aaquality", "0", FCVAR_ARCHIVE, "MSAA quality index; this backend currently supports zero."},
        {"con_enable", "1", FCVAR_ARCHIVE, "Enable the in-game developer console."},
        {"developer", "0", 0, "Developer message level."},
        {"hostname", "Blue Engine", FCVAR_NOTIFY,
            "Public name of the local game host."},
        {"sv_password", "", FCVAR_PROTECTED,
            "Server password; empty disables password authentication."},
        {"sv_cheats", "0", FCVAR_REPLICATED | FCVAR_NOTIFY,
            "Allow cheat commands on this server."},
        {"host_thread_mode", "0", 0,
            "Source host scheduling mode; this host currently uses mode 0."},
        {"host_timescale", "1", FCVAR_CHEAT | FCVAR_REPLICATED,
            "Simulation speed; this build currently supports normal speed only."},
        {"hide_server", "1", 0,
            "Hide this local server from public listing."},
        {"sv_maxreplay", "0", 0,
            "Replay duration; replay recording is disabled in this host."},
        // Source 的 impulse 命令写入该变量，由下一次 CreateMove 消费。
        // Source's impulse command stores the pending value here; CreateMove consumes it.
        {"in_impulse", "0", 0,
            "Pending Source impulse consumed by the next user command."}
    };
}

bool BlueBridge_InitializeHostCvars(CreateInterfaceFn factory)
{
    if (g_ready) return true;
    if (g_attempted || !factory) return false;
    ICvar* registry = BlueBridge_GetCvarInterface();
    if (!registry) return false;
    g_attempted = true;
    // 这里只连接 Bridge 自己那份 tier1 全局，不触碰 Client/Server 的副本。
    // Connect this module's tier1 globals, not the copies in the game DLLs.
    ConnectTier1Libraries(&factory, 1);
    if (g_pCVar != registry)
        BlueTier0Binding::Fail("Bridge tier1 Cvar binding does not match the host registry.");
    try
    {
        g_variables.reserve(sizeof(kDefaults) / sizeof(kDefaults[0]));
        for (const Default& value : kDefaults)
        {
            // 保留已经存在的宿主变量，禁止覆盖用户当前值。
            // Preserve an existing host variable and its current value.
            if (registry->FindVar(value.name)) continue;
            if (registry->FindCommandBase(value.name))
                BlueTier0Binding::Fail("An engine Cvar name is already occupied by a command.");
            const bool boundedVolume = !std::strcmp(value.name, "volume") ||
                !std::strcmp(value.name, "snd_musicvolume");
            const bool normalTimescale = !std::strcmp(value.name, "host_timescale");
            g_variables.push_back(std::make_unique<ConVar>(
                value.name, value.value, value.flags, value.help,
                boundedVolume || normalTimescale, normalTimescale ? 1.f : 0.f,
                boundedVolume || normalTimescale, 1.f));
        }
        ConVar_Register();
        for (const Default& value : kDefaults)
            if (!registry->FindVar(value.name))
                BlueTier0Binding::Fail("A required engine Cvar failed registration.");

        // Source 的 `impulse` 命令：写入 in_impulse，由客户端 CreateMove 消费。
        // Source's `impulse` command: store the value for the next client CreateMove.
        if (!registry->FindCommandBase("impulse"))
        {
            g_impulse = std::make_unique<ConCommand>(
                "impulse",
                [](const CCommand &args)
                {
                    ICvar *vars = BlueBridge_GetCvarInterface();
                    if (!vars)
                        return;

                    ConVar *pending = vars->FindVar("in_impulse");
                    if (!pending)
                        return;

                    pending->SetValue(args.ArgC() > 1 ? std::atoi(args[1]) : 0);
                },
                "Queues a Source impulse for the next user command.", 0);
        }

        if (!registry->FindCommandBase("map"))
        {
            g_map = std::make_unique<ConCommand>("map", [](const CCommand& args)
            {
                ICvar* vars = BlueBridge_GetCvarInterface();
                if (!vars) return;
                if (args.ArgC() != 2 || !*args[1])
                {
                    vars->ConsolePrintf("Usage: map <mapname>\n");
                    return;
                }
                try { BlueBridge_RequestMapCommand(args[1]); }
                catch (const std::exception& error)
                {
                    vars->ConsolePrintf("map: %s\n", error.what());
                }
            }, "Loads a map on the local server. Usage: map <mapname>", 0);
        }
        if (!registry->FindCommand("map"))
            BlueTier0Binding::Fail("The engine map command failed registration or conflicts with a ConVar.");

        g_ready = true;
        BlueTier0Binding::Get().WriteText(BlueTier0LogLevel::Info, "SourceHostCvars",
            "Engine host Cvars registered, including sv_cheats; existing values preserved.");
        return true;
    }
    catch (...)
    {
        // ConVar 构造会修改 SDK 静态链表，异常后不能猜测回滚并继续。
        // SDK constructor side effects make speculative rollback unsafe.
        BlueTier0Binding::Fail("Unable to construct the engine host Cvars.");
    }
}

void BlueBridge_ShutdownHostCvars()
{
    if (!g_ready) return;
    // 游戏 DLL 完成 Shutdown 和 FreeLibrary 后，才注销宿主变量。
    // Keep host Cvars alive through game DLL shutdown and static destruction.
    ConVar_Unregister();
    g_variables.clear();
    g_impulse.reset();
    g_map.reset();
    DisconnectTier1Libraries();
    g_ready = false;
    // 保留 attempted；当前 Source 诊断生命周期要求重新启动进程。
    // Keep attempted set: the diagnostic lifecycle requires a new process.
}

// 由宿主帧泵调用；Bridge 只把 SDK 变量转换成普通 Blue 混音参数。
// Called by the host frame pump; Bridge translates SDK variables into plain Blue mix settings.
void BlueBridge_PumpAudioSettings()
{
    auto* registry = BlueBridge_GetCvarInterface();
    auto* volume = registry ? registry->FindVar("volume") : nullptr;
    auto* music = registry ? registry->FindVar("snd_musicvolume") : nullptr;
    if (!volume || !music) return;
    const auto& api = BlueWorldServiceBinding::Acquire<BlueAudioMixAPI>("BlueEngine_GetAudioMixAPI", 1);
    BlueAudioMixSettings current{sizeof(current)};
    if (api.Read(&current) != BlueEntityResult::Ok)
        BlueTier0Binding::Fail("Unable to read native audio mix settings.");
    const float rawVolume = volume->GetFloat(), rawMusic = music->GetFloat();
    const float desiredVolume = std::isfinite(rawVolume) ? (std::clamp)(rawVolume, 0.f, 1.f) : 0.f;
    const float desiredMusic = std::isfinite(rawMusic) ? (std::clamp)(rawMusic, 0.f, 1.f) : 0.f;
    if (current.master == desiredVolume && current.music == desiredMusic) return;
    const BlueAudioMixSettings desired{sizeof(desired), desiredVolume, desiredMusic};
    if (api.Set(&desired) != BlueEntityResult::Ok)
        BlueTier0Binding::Fail("Unable to apply native audio mix settings.");
}
