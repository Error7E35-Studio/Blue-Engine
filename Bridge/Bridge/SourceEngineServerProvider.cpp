// Copyright (c) 2026 Error7E35 Studio (Blue Engine contributions).
// See the repository LICENSE.txt for Blue Engine licensing terms.

// Source SDK ABI stays in Bridge; Engine owns persistent server state.
#ifdef UNICODE
#undef UNICODE
#endif
#ifdef _UNICODE
#undef _UNICODE
#endif
#if !defined(_MSC_VER) || !defined(_M_X64)
#error Build this SDK adapter using MSVC Windows x64.
#endif
#ifndef COMPILER_MSVC
#define COMPILER_MSVC 1
#endif
#ifndef COMPILER_MSVC64
#define COMPILER_MSVC64 1
#endif
#ifndef PLATFORM_64BITS
#define PLATFORM_64BITS 1
#endif
#include "../../Blue Engine Core/Engine/BlueServerControlAPI.h"
#include "BspBridge.h"
#include "SourceAudio.h"
#include "SourceEngineServerBase.h"
#include "icvar.h"
#include "iscratchpad3d.h"
#include "iserver.h"
#include "networkstringtabledefs.h"
#include "tier1/KeyValues.h"
#include <algorithm>
#include <array>
#include <cassert>
#include <filesystem>
#include <type_traits>
#pragma comment(lib, "Ws2_32.lib")

extern "C" uint32_t __cdecl BlueBridge_RegisterSourceTestInterface(const char *, void *);
void BlueBridge_UnregisterSourceTestInterface(const char *, void *);
ICvar *BlueBridge_GetCvarInterface();
void BlueBridge_PumpEngineSound();
void BlueBridge_DeliverTempEntity(IRecipientFilter&,float,const void*,const SendTable*,int);

namespace
{
using R = BlueEntityResult;
const BlueServerControlAPI &API()
{
    const auto &a =
        BlueWorldServiceBinding::Acquire<BlueServerControlAPI>("BlueEngine_GetServerControlAPI", 1);
    if (!a.Create || !a.Destroy || !a.Status || !a.Phase || !a.Queue || !a.Take || !a.Style || !a.ReadStyle ||
        !a.RequireFile || !a.ReadRequirement || !a.AddDecal || !a.ReadDecal || !a.ClearTransitionSaves ||
        !a.DeferSaveClear || !a.ResetLevel)
        throw std::runtime_error("Engine server-control API is incomplete.");
    return a;
}
void Need(R result, const char *operation)
{
    if (result != R::Ok)
        throw std::runtime_error(std::string(operation) +
                                 ": Engine status=" + std::to_string(uint32_t(result)));
}
void ProviderLog(const char *message)
{
    BlueTier0Binding::Get().WriteText(BlueTier0LogLevel::Error, "EngineServer", message);
}
std::string UTF8(const wchar_t *input)
{
    const int count =
        WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, input, -1, nullptr, 0, nullptr, nullptr);
    if (count < 2)
        throw std::runtime_error("Invalid UTF-16 game directory.");
    std::string result(size_t(count), 0);
    if (!WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, input, -1, result.data(), count, nullptr,
                             nullptr))
        throw std::runtime_error("Game directory conversion failed.");
    result.pop_back();
    return result;
}
template <size_t N> void Copy(char (&output)[N], const std::string &text)
{
    if (text.size() >= N)
        throw std::runtime_error("Server field is too long.");
    std::memset(output, 0, N);
    std::memcpy(output, text.data(), text.size());
}
uint32_t CRC(const std::vector<uint8_t> &bytes)
{
    uint32_t crc = ~0u;
    for (auto c : bytes)
    {
        crc ^= c;
        for (int n = 0; n < 8; ++n)
            crc = (crc >> 1) ^ (0xedb88320u & uint32_t(-int32_t(crc & 1)));
    }
    return ~crc;
}

class EngineServer;
class ServerView final : public IServer
{
  public:
    explicit ServerView(EngineServer &owner) : m_owner(owner) {}
    bool ProcessConnectionlessPacket(netpacket_t *) override
    {
        return false;
    } // No UDP listener owns this adapter.
    int GetNumClients() const override;
    int GetNumProxies() const override;
    int GetNumFakeClients() const override;
    int GetMaxClients() const override;
    IClient *GetClient(int index) override;
    int GetClientCount() const override
    {
        return GetMaxClients();
    }
    netadr_t GetPublicAddress() const override
    {
        netadr_t address;
        address.SetType(NA_NULL);
        return address;
    }
    bool IsUsingFakeIP() const override
    {
        return false;
    }
    int GetLocalUDPPort() const override
    {
        return 0;
    }
    float GetTime() const override;
    int GetTick() const override;
    float GetTickInterval() const override;
    const char *GetName() const override;
    const char *GetMapName() const override;
    int GetSpawnCount() const override;
    int GetNumClasses() const override;
    int GetClassBits() const override;
    void GetNetStats(float &in, float &out) override
    {
        in = out = 0;
    } // No remote packet transport exists yet.
    int GetNumPlayers() override
    {
        return GetNumClients() - GetNumProxies();
    }
    bool GetPlayerInfo(int index, player_info_t *info) override;
    bool IsActive() const override;
    bool IsLoading() const override;
    bool IsDedicated() const override;
    bool IsPaused() const override;
    bool IsMultiplayer() const override
    {
        return GetMaxClients() > 1;
    }
    bool IsPausable() const override
    {
        return !IsDedicated();
    }
    bool IsHLTV() const override
    {
        return false;
    }
    bool IsReplay() const override
    {
        return false;
    }
    const char *GetPassword() const override;
    void SetPaused(bool paused) override;
    void SetPassword(const char *password) override;
    void BroadcastMessage(INetMessage &, bool, bool) override;
    void BroadcastMessage(INetMessage &, IRecipientFilter &) override;
    void DisconnectClient(IClient *, const char *) override;

  private:
    EngineServer &m_owner;
};

class EngineServer final : public BlueSource::EngineServerBase
{
  public:
    EngineServer() : m_view(*this) {}
    ~EngineServer()
    {
        try
        {
            m_audio.Unbind();
            Entities().Reset();
            if (m_control)
                API().Destroy(m_control);
        }
        catch (...)
        {
            ProviderLog("Server provider teardown failed.");
        }
    }
    bool Initialize(CGlobalVars *globals, const ContentSystem &content, HMODULE module,
                    IServerGameDLL *server)
    {
        if (!globals || !module || !server)
            return false;
        m_content = &content;
        m_server = server;
        m_module = module;
        const auto factory = reinterpret_cast<CreateInterfaceFn>(GetProcAddress(module, "CreateInterface"));
        int code = 1;
        m_clients =
            factory ? static_cast<IServerGameClients *>(factory(INTERFACEVERSION_SERVERGAMECLIENTS, &code))
                    : nullptr;
        if (!m_clients || code != 0)
            throw std::runtime_error("ServerGameClients005 is not available in the actual server DLL.");
        std::vector<uint8_t> bytes;
        std::string source, error;
        int appId = 0;
        if (content.ReadFile("gameinfo.txt", bytes, source, error))
        {
            auto *kv = new KeyValues("GameInfo");
            struct Guard
            {
                KeyValues *value;
                ~Guard()
                {
                    value->deleteThis();
                }
            } guard{kv};
            std::string text(bytes.begin(), bytes.end());
            if (!kv->LoadFromBuffer("gameinfo.txt", text.c_str()))
                throw std::runtime_error("Cannot parse server GameInfo.");
            appId = kv->GetInt("FileSystem/SteamAppId", 0);
        }
        const auto dir = content.GetDiscovery().gameDirectory.u8string();
        m_directory.assign(reinterpret_cast<const char *>(dir.data()), dir.size());
        if (!Configure(globals, m_directory.c_str(), MAX_EDICTS, 1, appId, false) || !BindContent(content) ||
            !BindDefaultCommandExecutor())
            return false;
        Need(API().Create(BlueBridge_GetGameHost(), &m_control), "Create Engine server state");
        if (!m_audio.Bind())
            throw std::runtime_error("Cannot bind native Engine audio context.");
        return true;
    }
    bool Close()
    {
        m_audio.Unbind();
        if (!Entities().Reset())
        {
            ProviderLog("SDK entities are still attached; server provider cannot be destroyed.");
            return false;
        }
        if (m_control)
        {
            Need(API().Destroy(m_control), "Destroy server state");
            m_control = 0;
        }
        return true;
    }
    BlueAudioContext AudioContext() const
    {
        return m_audio.Context();
    }
    BlueServerControl Control() const
    {
        return m_control;
    }
    BlueServerControlStatus Status() const
    {
        BlueServerControlStatus s{};
        s.size = sizeof(s);
        Need(API().Status(m_control, &s), "Read server state");
        return s;
    }
    void Phase(uint32_t phase)
    {
        uint32_t count = 0;
        for (auto *p = m_server->GetAllServerClasses(); p; p = p->m_pNext)
            if (++count > 16384)
                throw std::runtime_error("Invalid cyclic/oversized server-class list.");
        Need(API().Phase(m_control, phase, count), "Set native server phase");
    }
    void ResetLevel()
    {
        Need(API().ResetLevel(m_control), "Reset native server level state");
        m_audio.ResetLevel();
    }
    void Pump()
    {
        m_audio.Update(Transmission(), Entities().MaxClients(), IsPaused());
        if (Status().saveClearPending)
        {
            for (int slot = 0; slot < Entities().MaxClients(); ++slot)
            {
                BlueHostClientInfo peer{};
                Vector ear;
                QAngle angles;
                // A real snapshot ACK is required; registry membership alone is insufficient.
                if (Transmission().ListenerPose(slot, peer, ear, angles))
                {
                    ClearSaveDir();
                    break;
                }
            }
        }
    }
    int CountClients(uint32_t flags = 0) const
    {
        int count = 0;
        for (int slot = 0; slot < EntitiesConstMax(); ++slot)
        {
            BlueHostClientInfo p{};
            p.size = sizeof(p);
            auto r = BlueGameHostBinding::Get().ReadClient(BlueBridge_GetGameHost(), slot, &p);
            if (r == R::NotReady)
                continue;
            Need(r, "Read actual host client");
            if (!flags || (p.flags & flags))
                ++count;
        }
        return count;
    }
    int EntitiesConstMax() const
    {
        return Globals() ? Globals()->maxClients : 0;
    }
    void ChangeLevel(const char *name, const char *landmark) override
    {
        std::string normalized;
        if (!BlueSource::ServerMapState::NormalizeName(name, normalized) || !IsMapValid(normalized.c_str()))
            throw std::runtime_error("ChangeLevel requires an existing supported BSP.");
        if (landmark && *landmark)
            throw std::runtime_error(
                "Landmark transitions require save/restore transport; changelevel was not queued.");
        BlueServerRequest request{};
        request.size = sizeof(request);
        request.kind = BLUE_SERVER_CHANGE_MAP;
        Copy(request.map, normalized);
        Need(API().Queue(m_control, &request), "Queue actual map change");
    }
    void MultiplayerEndGame() override
    {
        BlueServerRequest request{};
        request.size = sizeof(request);
        request.kind = BLUE_SERVER_END_GAME;
        Need(API().Queue(m_control, &request), "Queue server game shutdown");
    }
    INetChannelInfo *GetPlayerNetInfo(int index) override
    {
        if (index < 1 || index > Entities().MaxClients())
            return nullptr;
        BlueHostClientInfo peer{};
        peer.size = sizeof(peer);
        const auto r = BlueGameHostBinding::Get().ReadClient(BlueBridge_GetGameHost(), index - 1, &peer);
        if (r == R::NotReady)
            return nullptr;
        Need(r, "Read net-info player");
        // Bots and an in-process bus do not own UDP netchannels. Do not fabricate ping/loss.
        return nullptr;
    }
    void EmitAmbientSound(int entity, const Vector &pos, const char *sample, float volume, soundlevel_t level,
                          int flags, int pitch, float delay) override
    {
        m_audio.Emit(*m_content, Entities(), entity, pos, sample, volume, level, flags, pitch, delay);
    }
    void FadeClientVolume(const edict_t *player, float percent, float out, float hold, float in) override
    {
        m_audio.Fade(Entities(), player, percent, out, hold, in);
    }
    float SentenceLength(int index) override
    {
        if (index < 0)
            return 0;
        const auto payload = Sentences()->Payload(index);
        return m_audio.SentenceDuration(*m_content, payload.c_str());
    }
    void LightStyle(int style, const char *value) override
    {
        if (style < 0)
            throw std::runtime_error("Negative lightstyle index.");
        Need(API().Style(m_control, uint32_t(style), value), "Update Engine lightstyle");
    }
    void StaticDecal(const Vector &origin, int decal, int entity, int model, bool low) override
    {
        if (!Entities().At(entity) || Entities().At(entity)->IsFree())
            throw std::runtime_error("StaticDecal references no server entity.");
        BlueServerDecal record{};
        record.size = sizeof(record);
        record.lowPriority = low ? 1u : 0u;
        record.decal = decal;
        record.entity = entity;
        record.model = model;
        record.position[0] = origin.x;
        record.position[1] = -origin.y;
        record.position[2] = origin.z;
        Need(API().AddDecal(m_control, &record), "Store static decal baseline");
    }
    edict_t *CreateFakeClient(const char *name) override
    {
        return CreateFakeClientEx(name, true);
    }
    edict_t *CreateFakeClientEx(const char *name, bool report) override
    {
        if (!name || !*name || std::strlen(name) >= 128)
            return nullptr;
        edict_t *edict = nullptr;
        BlueHostClient token = 0;
        bool accepted = false;
        try
        {
            int slot = -1;
            for (int i = 0; i < Entities().MaxClients(); ++i)
            {
                BlueHostClientInfo p{};
                p.size = sizeof(p);
                const auto r = BlueGameHostBinding::Get().ReadClient(BlueBridge_GetGameHost(), i, &p);
                if (r == R::NotReady && Entities().At(i + 1)->IsFree())
                {
                    slot = i;
                    break;
                }
            }
            if (slot < 0)
                return nullptr;
            edict = Entities().Create(slot + 1, Globals()->curtime);
            if (!edict)
                return nullptr;
            char rejected[256]{};
            if (!m_clients->ClientConnect(edict, name, "loopback", rejected, sizeof(rejected)))
                throw std::runtime_error(rejected[0] ? rejected : "Game DLL rejected fake client.");
            accepted = true;
            BlueHostClientRegistration registration{sizeof(registration), uint32_t(slot),
                                                    BLUE_HOST_CLIENT_FAKE, name};
            BlueHostClientInfo info{};
            info.size = sizeof(info);
            Need(BlueGameHostBinding::Get().RegisterClient(BlueBridge_GetGameHost(), &registration, &info),
                 "Register accepted bot");
            token = info.client;
            m_clients->ClientPutInServer(edict, name);
            if (!edict->GetUnknown())
                throw std::runtime_error("ClientPutInServer did not create the SDK player object.");
            m_clients->ClientActive(edict, false);
            if (report)
                BlueTier0Binding::Get().WriteText(BlueTier0LogLevel::Info, "EngineServer",
                                                  "Actual SDK fake client accepted and activated.");
            return edict;
        }
        catch (const std::exception &e)
        {
            ProviderLog(e.what());
            RollbackFakeClient(edict, token, accepted);
            return nullptr;
        }
        catch (...)
        {
            ProviderLog("Unexpected C++ exception while creating fake client.");
            RollbackFakeClient(edict, token, accepted);
            return nullptr;
        }
    }
    void PlaybackTempEntity(IRecipientFilter &filter, float delay, const void *sender, const SendTable *table, int classId) override
    {
        if (filter.GetRecipientCount() == 0)
            return;
        BlueBridge_DeliverTempEntity(filter,delay,sender,table,classId);
    }
    bool LoadGameState(const char *map, bool) override
    {
        // No save writer/restore codec exists yet. Explicit failure is required,
        // even if a file with the requested map name happens to exist.
        ProviderLog(map ? "Source save restore is not connected; LoadGameState returned false."
                        : "LoadGameState received no map name.");
        return false;
    }
    void LoadAdjacentEnts(const char *, const char *) override
    {
        throw std::runtime_error("Adjacent-level entity restore requires the Source save/restore codec.");
    }
    void ClearSaveDir() override
    {
        uint32_t deleted = 0;
        Need(API().ClearTransitionSaves(m_control, m_directory.c_str(), &deleted),
             "Clear transition scratch saves");
    }
    void ClearSaveDirAfterClientLoad() override
    {
        Need(API().DeferSaveClear(m_control, 1), "Defer transition scratch cleanup until actual client ACK");
    }
    void DrawMapToScratchPad(IScratchPad3D *pad, unsigned long) override
    {
        if (!pad)
            throw std::runtime_error("Scratchpad is null.");
        const char *map = m_view.GetMapName();
        if (!map || !*map)
            return;
        std::vector<uint8_t> bytes;
        std::string source, error;
        const std::string path = "maps/" + std::string(map) + ".bsp";
        if (!m_content->ReadFile(path, bytes, source, error))
            throw std::runtime_error(error);
        const int handle = Bsp_LoadMemory(bytes.data(), bytes.size(), path.c_str());
        if (handle < 0)
            throw std::runtime_error("Cannot decode scratchpad world mesh.");
        struct Guard
        {
            int handle;
            ~Guard()
            {
                Bsp_Free(handle);
            }
        } guard{handle};
        BspMeshSlice mesh{};
        if (Bsp_GetMesh(handle, &mesh) != 0)
            throw std::runtime_error("Scratchpad world mesh is unavailable.");
        for (int i = 0; i + 2 < mesh.indexCount; i += 3)
        {
            CSPVert v[3];
            for (int n = 0; n < 3; ++n)
            {
                const auto &p = mesh.vertices[mesh.indices[i + n]];
                v[n].m_vPos.Init(p.pos[0], -p.pos[1], p.pos[2]);
                v[n].m_vColor = CSPColor(1, 1, 1);
            }
            for (int n = 0; n < 3; ++n)
                pad->DrawLine(v[n], v[(n + 1) % 3]);
        }
        pad->Flush();
    }
    void ForceExactFile(const char *file) override
    {
        Constraint(1, file, nullptr, nullptr);
    }
    void ForceModelBounds(const char *file, const Vector &mins, const Vector &maxs) override
    {
        Constraint(2, file, &mins, &maxs);
    }
    void ForceSimpleMaterial(const char *file) override
    {
        Constraint(3, file, nullptr, nullptr);
    }
    void ChangeTeam(const char *team) override
    {
        if (!team || !*team || std::strlen(team) > 127 || std::strpbrk(team, "\r\n\";"))
            throw std::runtime_error("Invalid team name.");
        const std::string text = "jointeam \"" + std::string(team) + "\"";
        CCommand args;
        if (!args.Tokenize(text.c_str()))
            throw std::runtime_error("Cannot tokenize team command.");
        for (int i = 1; i <= Entities().MaxClients(); ++i)
        {
            auto *edict = Entities().At(i);
            if (!edict->IsFree() && edict->GetUnknown())
                m_clients->ClientCommand(edict, args);
        }
    }
    void ClientCommandKeyValues(edict_t *player, KeyValues *command) override
    {
        struct Guard
        {
            KeyValues *p;
            ~Guard()
            {
                if (p)
                    p->deleteThis();
            }
        } guard{command};
        if (!command || !player || Entities().IndexOf(player) < 1)
            throw std::runtime_error("Invalid client KeyValues command.");
        throw std::runtime_error(
            "Client KeyValues message delivery is not connected; command was not delivered.");
    }
    IServer *GetIServer() override
    {
        return &m_view;
    }

  private:
    void RollbackFakeClient(edict_t *edict, BlueHostClient token, bool accepted)
    {
        if (accepted && edict)
        {
            try
            {
                m_clients->ClientDisconnect(edict);
            }
            catch (...)
            {
                ProviderLog("SDK bot disconnect threw; continuing native registration cleanup.");
            }
        }
        if (token)
        {
            const auto r = BlueGameHostBinding::Get().UnregisterClient(BlueBridge_GetGameHost(), token);
            if (r != R::Ok && r != R::InvalidHandle)
                ProviderLog("Unable to remove failed bot registration.");
        }
        if (edict && !edict->GetUnknown())
            Entities().Remove(edict, Globals()->curtime);
    }
    void Constraint(uint32_t kind, const char *file, const Vector *mins, const Vector *maxs)
    {
        const auto path = BlueSource::ServerFilePath(file);
        std::vector<uint8_t> bytes;
        std::string backing, error;
        if (!m_content->ReadFile(path, bytes, backing, error))
            throw std::runtime_error(error);
        BlueServerRequirement record{};
        record.size = sizeof(record);
        record.kind = kind;
        record.crc = CRC(bytes);
        record.bytes = bytes.size();
        Copy(record.file, path);
        if (mins && maxs)
        {
            record.mins[0] = mins->x;
            record.mins[1] = -maxs->y;
            record.mins[2] = mins->z;
            record.maxs[0] = maxs->x;
            record.maxs[1] = -mins->y;
            record.maxs[2] = maxs->z;
        }
        Need(API().RequireFile(m_control, &record), "Record Engine resource consistency requirement");
    }
    ServerView m_view;
    const ContentSystem *m_content = nullptr;
    IServerGameDLL *m_server = nullptr;
    IServerGameClients *m_clients = nullptr;
    HMODULE m_module = nullptr;
    BlueServerControl m_control = 0;
    std::string m_directory;
    BlueSource::ServerAudio m_audio;
};
static_assert(!std::is_abstract_v<EngineServer>,
              "Every IVEngineServer virtual method must have an implementation.");
static_assert(!std::is_abstract_v<ServerView>, "Every IServer query must be concrete.");

int ServerView::GetNumClients() const
{
    return m_owner.CountClients();
}
int ServerView::GetNumProxies() const
{
    return m_owner.CountClients(BLUE_HOST_CLIENT_RELAY);
}
int ServerView::GetNumFakeClients() const
{
    return m_owner.CountClients(BLUE_HOST_CLIENT_FAKE);
}
int ServerView::GetMaxClients() const
{
    return m_owner.EntitiesConstMax();
}
IClient *ServerView::GetClient(int index)
{
    if (index >= 0 && index < GetMaxClients())
    {
        BlueHostClientInfo info{};
        info.size = sizeof(info);
        if (BlueGameHostBinding::Get().ReadClient(BlueBridge_GetGameHost(), index, &info) == R::Ok)
            ProviderLog("IClient network-channel view is not implemented for this registered peer.");
    }
    return nullptr;
}
float ServerView::GetTime() const
{
    return m_owner.Globals()->curtime;
}
int ServerView::GetTick() const
{
    return m_owner.Globals()->tickcount;
}
float ServerView::GetTickInterval() const
{
    return m_owner.Globals()->interval_per_tick;
}
const char *ServerView::GetName() const
{
    auto *c = BlueBridge_GetCvarInterface();
    auto *v = c ? c->FindVar("hostname") : nullptr;
    return v ? v->GetString() : "";
}
const char *ServerView::GetMapName() const
{
    const auto name = m_owner.Globals()->mapname;
    return name == NULL_STRING ? "" : STRING(name);
}
int ServerView::GetSpawnCount() const
{
    return m_owner.Globals()->serverCount;
}
int ServerView::GetNumClasses() const
{
    return int(m_owner.Status().classes);
}
int ServerView::GetClassBits() const
{
    int bits = 0;
    unsigned count = unsigned(GetNumClasses());
    while (count)
    {
        ++bits;
        count >>= 1;
    }
    return bits;
}
bool ServerView::GetPlayerInfo(int index, player_info_t *info)
{
    return m_owner.GetPlayerInfo(index + 1, info);
}
bool ServerView::IsActive() const
{
    return m_owner.Status().phase == 3;
}
bool ServerView::IsLoading() const
{
    const auto phase = m_owner.Status().phase;
    return phase == 1 || phase == 2;
}
bool ServerView::IsDedicated() const
{
    return m_owner.IsDedicatedServer();
}
bool ServerView::IsPaused() const
{
    return m_owner.IsPaused();
}
const char *ServerView::GetPassword() const
{
    auto *c = BlueBridge_GetCvarInterface();
    auto *v = c ? c->FindVar("sv_password") : nullptr;
    return v ? v->GetString() : "";
}
void ServerView::SetPassword(const char *p)
{
    auto *c = BlueBridge_GetCvarInterface();
    auto *v = c ? c->FindVar("sv_password") : nullptr;
    if (!v)
        throw std::runtime_error("sv_password is not registered.");
    v->SetValue(p ? p : "");
}
void ServerView::SetPaused(bool paused)
{
    m_owner.SetPausedForced(paused);
}
void ServerView::BroadcastMessage(INetMessage &, bool, bool)
{
    if (GetNumClients())
        throw std::runtime_error(
            "Source INetMessage transport is not implemented; broadcast was not delivered.");
}
void ServerView::BroadcastMessage(INetMessage &, IRecipientFilter &f)
{
    if (f.GetRecipientCount())
        throw std::runtime_error(
            "Source INetMessage transport is not implemented; filtered broadcast was not delivered.");
}
void ServerView::DisconnectClient(IClient *, const char *)
{
    throw std::runtime_error("No IClient network adapter is registered; no client was disconnected.");
}

std::unique_ptr<ContentSystem> g_content;
std::unique_ptr<EngineServer> g_provider;
} // namespace

bool BlueBridge_InitializeEngineServer(const wchar_t *directory, CGlobalVars *globals, HMODULE module,
                                       void *serverObject)
{
    if (g_provider)
        return g_provider->Globals() == globals;
    try
    {
        auto content = std::make_unique<ContentSystem>();
        std::wstring executable = L"BlueBridge", option = L"-game", dir = directory;
        wchar_t *argv[] = {executable.data(), option.data(), dir.data()};
        std::string error;
        if (!content->Initialize(3, argv, error))
            throw std::runtime_error(error);
        auto provider = std::make_unique<EngineServer>();
        if (!provider->Initialize(globals, *content, module, static_cast<IServerGameDLL *>(serverObject)))
            throw std::runtime_error("Cannot configure concrete server adapter.");
        if (BlueBridge_RegisterSourceTestInterface(INTERFACEVERSION_VENGINESERVER,
                                                   static_cast<IVEngineServer *>(provider.get())) != 1u)
        {
            provider->Close();
            return false;
        }
        g_content = std::move(content);
        g_provider = std::move(provider);
        BlueTier0Binding::Get().WriteText(
            BlueTier0LogLevel::Info, "EngineServer",
            "VEngineServer023 concrete provider registered; stable edicts, globals, command dispatch and "
            "native Engine services are connected.");
        return true;
    }
    catch (const std::exception &e)
    {
        ProviderLog(e.what());
        return false;
    }
}
void BlueBridge_ShutdownEngineServer()
{
    if (!g_provider)
        return;
    if (!g_provider->Close())
        return;
    BlueBridge_UnregisterSourceTestInterface(INTERFACEVERSION_VENGINESERVER,
                                             static_cast<IVEngineServer *>(g_provider.get()));
    g_provider.reset();
    g_content.reset();
}
void BlueBridge_SetServerPhase(uint32_t phase)
{
    if (g_provider)
        g_provider->Phase(phase);
}
void BlueBridge_ResetServerLevelState()
{
    if (g_provider)
        g_provider->ResetLevel();
}
void BlueBridge_PumpServerServices()
{
    if (g_provider)
    {
        g_provider->Pump();
        BlueBridge_PumpEngineSound();
    }
}
bool BlueBridge_PrepareServerMapContent(const char *name, std::string &error)
{
    if (!g_content)
    {
        error = "Server content is not initialized.";
        return false;
    }
    std::string normalized;
    if (!BlueSource::ServerMapState::NormalizeName(name, normalized))
    {
        error = "Invalid server map name.";
        return false;
    }
    std::vector<uint8_t> bytes;
    std::string source;
    const std::string logical = "maps/" + normalized + ".bsp";
    return g_content->ReadFile(logical, bytes, source, error) &&
           g_content->MountMapPak(bytes.data(), bytes.size(), logical, error);
}
extern "C" BLUE_BRIDGE_API uint32_t __cdecl BlueBridge_SourceTakeLevelRequest(BlueServerRequest *request)
{
    if (!g_provider)
        return 0;
    const auto result = API().Take(g_provider->Control(), request);
    if (result == R::NotReady)
        return 0;
    Need(result, "Take server request");
    return 1;
}

// 只在 Bridge 内部共享 SDK 外壳，不向 Engine 公开 Source 类型。
// Share the configured SDK adapter only inside Bridge.
BlueSource::EngineServerBase *BlueBridge_GetConfiguredEngineServer()
{
    return g_provider.get();
}

void BlueBridge_RequestMapCommand(const char* name)
{
    if (!g_provider)
        throw std::runtime_error("Local server is not initialized.");
    // Validate and enqueue through the existing Blue server-control API.
    // Actual map loading stays outside console/UI callbacks.
    g_provider->ChangeLevel(name, nullptr);
}

// SDK 适配器共享服务器上下文；Engine 不依赖这些内部入口。
// Share the existing server context among Bridge adapters only.
const ContentSystem *BlueBridge_GetConfiguredServerContent()
{
    return g_content.get();
}
BlueAudioContext BlueBridge_GetServerAudioContext()
{
    return g_provider ? g_provider->AudioContext() : 0;
}
// 使用 Engine 保存的真实 lightstyle 文本，以 Source 的 10 Hz 节奏采样。
// Sample Engine-owned lightstyle text at Source's 10 Hz cadence.
float BlueBridge_ReadLightStyle(int style)
{
    if(!g_provider || style<0)return 1.f;
    char text[1025]{};uint32_t count=0;
    const auto result=API().ReadStyle(g_provider->Control(),uint32_t(style),text,sizeof(text),&count);
    if(result==R::NotReady)return 1.f;
    Need(result,"Read actual lightstyle");
    const auto length=strlen(text);if(!length)return 1.f;
    const auto tick=uint64_t(g_provider->Globals()->curtime*10);
    return float(text[tick%length]-'a')/12.f;
}
