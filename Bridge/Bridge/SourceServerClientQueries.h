// Copyright (c) 2026 Error7E35 Studio (Blue Engine contributions).
// See the repository LICENSE.txt for Blue Engine licensing terms.

#pragma once

#include "SourceGameHostBinding.h"
#include "SourceEdictStore.h"
#include "cdll_int.h"
#include "steam/steamclientpublic.h"
#include <cstring>
#include <memory>
#include <string>
#include <unordered_map>

namespace BlueSource
{
    // 只保留 SDK 返回指针需要的 ABI 外壳；资料、用户变量和视角状态由 Engine 持有。
    // SDK pointer-lifetime shadows only. Engine owns client data and policies.
    class ServerClientQueries final
    {
        struct Shadow
        {
            BlueGameHost host = 0;
            BlueHostClient client = 0;
            CSteamID id;
            std::string network;
            std::unordered_map<std::string, std::string> values;
        };
        template<size_t N> static void Copy(char (&out)[N], const char* text)
        {
            size_t count = std::strlen(text);
            if (count >= N)
            {
                count = N - 1;
                // 缓冲缩小时不把 UTF-8 字符截成半个。
                // Keep UTF-8 byte boundaries when adapting to a smaller SDK field.
                while (count && (static_cast<unsigned char>(text[count]) & 0xc0) == 0x80) --count;
            }
            std::memset(out, 0, N); std::memcpy(out, text, count);
        }
        bool Read(EdictStore& edicts, int index, BlueHostClientInfo& output)
        {
            const auto host = BlueBridge_GetGameHost();
            if (!host || index < 1 || index > edicts.MaxClients()) return false;
            output = BlueHostClientInfo{}; output.size = sizeof(output);
            const auto status = BlueGameHostBinding::Get().ReadClient(host, static_cast<uint32_t>(index - 1), &output);
            if (status == BlueEntityResult::NotReady) return false;
            BlueWorldServiceBinding::Require(status, "Read Engine client record");
            return true;
        }
        Shadow& Cache(int index, const BlueHostClientInfo& info)
        {
            auto& shadow = m_clients[index];
            const auto host = BlueBridge_GetGameHost();
            if (!shadow || shadow->host != host || shadow->client != info.client)
            {
                auto pending = std::make_unique<Shadow>(); pending->host = host; pending->client = info.client;
                shadow = std::move(pending);
            }
            return *shadow;
        }
    public:
        int UserId(EdictStore& edicts, const edict_t* player)
        { BlueHostClientInfo info{}; return Read(edicts, edicts.IndexOf(player), info) ? info.userId : -1; }
        const char* NetworkId(EdictStore& edicts, const edict_t* player)
        {
            const int index = edicts.IndexOf(player); BlueHostClientInfo info{};
            if (!Read(edicts, index, info)) return "UNKNOWN";
            if (info.flags & BLUE_HOST_CLIENT_FAKE) return "BOT";
            if (!info.authenticated) return "STEAM_ID_PENDING";
            auto& shadow = Cache(index, info); shadow.network = info.networkIdentity; return shadow.network.c_str();
        }
        bool PlayerInfo(EdictStore& edicts, int index, player_info_t* output)
        {
            if (!output) return false;
            std::memset(output, 0, sizeof(*output));
            BlueHostClientInfo info{}; if (!Read(edicts, index, info)) return false;
            Copy(output->name, info.name); output->userID = info.userId;
            const char* network = (info.flags & BLUE_HOST_CLIENT_FAKE) ? "BOT" :
                info.authenticated ? info.networkIdentity : "STEAM_ID_PENDING";
            Copy(output->guid, network); Copy(output->friendsName, info.profileName);
            output->friendsID = info.profileAccountId;
            output->fakeplayer = (info.flags & BLUE_HOST_CLIENT_FAKE) != 0;
            output->ishltv = (info.flags & BLUE_HOST_CLIENT_RELAY) != 0;
#if defined(REPLAY_ENABLED)
            output->isreplay = (info.flags & BLUE_HOST_CLIENT_REPLAY) != 0;
#endif
            // Custom-file downloads are not available in the current host; zero CRC/count are truthful.
            return true;
        }
        const char* UserValue(EdictStore& edicts, int index, const char* name)
        {
            if (!name || !*name) return "";
            BlueHostClientInfo info{}; if (!Read(edicts, index, info)) return "";
            char value[1025]{}; uint32_t count = 0;
            const auto status = BlueGameHostBinding::Get().ReadUserValue(BlueBridge_GetGameHost(), info.client,
                name, value, sizeof(value), &count);
            if (status == BlueEntityResult::NotReady || status == BlueEntityResult::InvalidArgument) return "";
            BlueWorldServiceBinding::Require(status, "Read Engine client user value");
            auto& cached = Cache(index, info).values[name]; cached = value; return cached.c_str();
        }
        void FakeValue(EdictStore& edicts, edict_t* player, const char* key, const char* value)
        {
            BlueHostClientInfo info{};
            if (!Read(edicts, edicts.IndexOf(player), info) || !(info.flags & BLUE_HOST_CLIENT_FAKE))
            {
                BlueTier0Binding::Get().WriteText(BlueTier0LogLevel::Warning, "EngineServer",
                    "SetFakeClientConVarValue requires a registered fake client."); return;
            }
            const auto status = BlueGameHostBinding::Get().WriteUserValue(BlueBridge_GetGameHost(), info.client, key, value);
            if (status == BlueEntityResult::NotReady || status == BlueEntityResult::InvalidArgument)
            {
                BlueTier0Binding::Get().WriteText(BlueTier0LogLevel::Warning, "EngineServer", "Client user value was rejected."); return;
            }
            BlueWorldServiceBinding::Require(status, "Write Engine fake-client user value");
        }
        bool Authenticated(EdictStore& edicts, edict_t* player)
        {
            BlueHostClientInfo info{};
            return Read(edicts, edicts.IndexOf(player), info) && info.authenticated &&
                info.platformId && !(info.flags & BLUE_HOST_CLIENT_FAKE);
        }
        const CSteamID* SteamId(EdictStore& edicts, int index)
        {
            BlueHostClientInfo info{};
            if (!Read(edicts, index, info) || !info.authenticated || !info.platformId || (info.flags & BLUE_HOST_CLIENT_FAKE)) return nullptr;
            auto& shadow = Cache(index, info); shadow.id.SetFromUint64(static_cast<uint64>(info.platformId)); return &shadow.id;
        }
        const CSteamID* ServerId()
        {
            BlueGameHostInfo info{}; info.size = sizeof(info);
            const auto host = BlueBridge_GetGameHost(); if (!host) return nullptr;
            BlueWorldServiceBinding::Require(BlueGameHostBinding::Get().ReadHost(host, &info), "Read Engine host identity");
            // A zero identity is an unassigned SDK object, not a fabricated authenticated server.
            m_server.SetFromUint64(static_cast<uint64>(info.serverPlatformId)); return &m_server;
        }
        bool NameLocked(EdictStore& edicts, const edict_t* player)
        {
            BlueHostClientInfo info{};
            return Read(edicts, edicts.IndexOf(player), info) && (info.flags & BLUE_HOST_CLIENT_NAME_LOCKED);
        }
        bool CanChangeName(EdictStore& edicts, const edict_t* player)
        {
            BlueHostClientInfo info{};
            return Read(edicts, edicts.IndexOf(player), info) && !(info.flags & BLUE_HOST_CLIENT_NAME_LOCKED);
        }
        void View(EdictStore& edicts, const edict_t* player, const edict_t* target)
        {
            BlueHostClientInfo info{}; if (!Read(edicts, edicts.IndexOf(player), info)) return;
            const auto handle = edicts.BlueHandleOf(target ? target : player);
            if (!handle) BlueTier0Binding::Fail("SetView received a foreign or inactive view entity.");
            BlueWorldServiceBinding::Require(BlueGameHostBinding::Get().SetView(BlueBridge_GetGameHost(), info.client, handle),
                "Set Engine client view target");
        }
        void Crosshair(EdictStore& edicts, const edict_t* player, float pitch, float yaw)
        {
            BlueHostClientInfo info{}; if (!Read(edicts, edicts.IndexOf(player), info)) return;
            BlueWorldServiceBinding::Require(BlueGameHostBinding::Get().SetCrosshair(BlueBridge_GetGameHost(), info.client, pitch, -yaw),
                "Set Engine crosshair angles");
        }
        const char* SaveName(bool lastLoaded)
        {
            const auto host = BlueBridge_GetGameHost(); if (!host) return "";
            BlueGameHostInfo info{}; info.size = sizeof(info);
            BlueWorldServiceBinding::Require(BlueGameHostBinding::Get().ReadHost(host, &info), "Read Engine save metadata");
            auto& output = lastLoaded ? m_lastLoaded : m_currentSave;
            output = lastLoaded ? info.lastLoadedSave : info.currentSave; return output.c_str();
        }
    private:
        std::unordered_map<int, std::unique_ptr<Shadow>> m_clients;
        CSteamID m_server;
        std::string m_currentSave, m_lastLoaded;
    };
}
