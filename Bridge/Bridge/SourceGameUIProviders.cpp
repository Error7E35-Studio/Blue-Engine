// Copyright (c) 2026 Error7E35 Studio (Blue Engine contributions).
// See the repository LICENSE.txt for Blue Engine licensing terms.

// PC 菜单的会话、平台与回放查询适配；不冒充 Xbox LIVE 或录像服务。
// PC menu session/platform/replay queries; unavailable console services report errors.
#ifdef UNICODE
#undef UNICODE
#endif
#ifdef _UNICODE
#undef _UNICODE
#endif
#define COMPILER_MSVC 1
#define COMPILER_MSVC64 1
#define PLATFORM_64BITS 1
#include <cassert>
#include "BlueTier0Binding.h"
#include "BlueWorldServiceBinding.h"
#include "BlueClientHostAPI.h"
#include "SourceGameHostBinding.h"
#include "BlueDebugOverlayAPI.h"
#include "cdll_int.h"
#include "engine/imatchmaking.h"
#include "ixboxsystem.h"
#include "replay/ienginereplay.h"
#include "globalvars_base.h"
#include "icliententitylist.h"
#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <stdexcept>
#include <type_traits>

IVEngineClient* BlueBridge_GetEngineClient();
CGlobalVarsBase* BlueBridge_GetClientGlobals();
CreateInterfaceFn BlueBridge_GetGameUIClientFactory();
BlueClientHost BlueBridge_GetNativeClientHost();

namespace
{
[[noreturn]] void Unavailable(const char* feature)
{
    throw std::runtime_error(std::string(feature) + ": not available in the Windows PC host.");
}
IVEngineClient& Engine()
{
    auto* engine = BlueBridge_GetEngineClient();
    if (!engine) throw std::runtime_error("The client host has not initialized.");
    return *engine;
}
class Matchmaking final : public IMatchmaking
{
public:
    void SessionNotification(SESSION_NOTIFY, int) override { Unavailable("Xbox LIVE notification"); }
    void AddSessionProperty(uint, const char*, const char*, const char*) override { Unavailable("Console session properties"); }
    void SetSessionProperties(KeyValues*) override { Unavailable("Console session properties"); }
    void SelectSession(uint) override { Unavailable("Xbox LIVE session selection"); }
    void ModifySession() override { Unavailable("Xbox LIVE session modification"); }
    void UpdateMuteList() override { Unavailable("Xbox LIVE mute list"); }
    void StartHost(bool) override { Unavailable("Xbox LIVE host creation"); }
    void StartClient(bool) override { Unavailable("Xbox LIVE client creation"); }
    bool StartGame() override { return false; } // No console session was accepted.
    bool CancelStartGame() override { return false; }
    void ChangeTeam(const char*) override { Unavailable("Console team session"); }
    void TellClientsToConnect() override { Unavailable("Xbox LIVE connection notification"); }
    void CancelCurrentOperation() override { Unavailable("Xbox LIVE operation cancellation"); }
    void KickPlayerFromSession(uint64) override { Unavailable("Xbox LIVE player removal"); }
    void JoinInviteSession(XSESSION_INFO*) override { Unavailable("Xbox LIVE invite"); }
    void JoinInviteSessionByID(XNKID) override { Unavailable("Xbox LIVE invite ID"); }
    void EndStatsReporting() override { Unavailable("Xbox LIVE statistics"); }
    KeyValues* GetSessionProperties() override { return nullptr; } // No Xbox LIVE session exists.
    uint64 PlayerIdToXuid(int player) override
    {
        BlueHostClientInfo info{};
        info.size = sizeof(info);
        return player > 0 && BlueGameHostBinding::Get().ReadClient(BlueBridge_GetGameHost(), uint32_t(player - 1), &info) == BlueEntityResult::Ok && info.authenticated
                   ? info.platformId : 0;
    }
    bool IsPlayerMuted(int, XUID) override { Unavailable("Xbox LIVE mute query"); }
    MM_QOS_t GetQosWithLIVE() override { Unavailable("Xbox LIVE quality measurement"); }
    bool PreventFullServerStartup() override { return false; } // No console cache-prime operation exists.
} matchmaking;

class ReplayQueries final : public IEngineClientReplay
{
    std::string shortLevel;
public:
    INetChannel* GetNetChannel() override
    {
        // 当前宿主尚无网络传输，不把 INetChannelInfo 强制转换成错误的虚函数表。
        // No transport exists yet; never cast a different SDK vtable into INetChannel.
        if (Engine().IsConnected()) Unavailable("Replay network transport");
        return nullptr;
    }
    bool IsConnected() override { return Engine().IsConnected(); }
    bool IsListenServer() override
    {
        if (!Engine().IsInGame()) return false;
        BlueHostClientInfo info{};
        info.size = sizeof(info);
        const int player = Engine().GetLocalPlayer();
        return player > 0 && BlueGameHostBinding::Get().ReadClient(BlueBridge_GetGameHost(), uint32_t(player - 1), &info) == BlueEntityResult::Ok && (info.flags & BLUE_HOST_CLIENT_LOCAL);
    }
    float GetLastServerTickTime() override
    {
        auto* globals = BlueBridge_GetClientGlobals();
        return globals ? globals->curtime : 0.0f;
    }
    const char* GetLevelName() override { return Engine().GetLevelName(); }
    const char* GetLevelNameShort() override
    {
        const char* level = Engine().GetLevelName();
        shortLevel = level ? level : "";
        const auto slash = shortLevel.find_last_of("/\\");
        if (slash != std::string::npos) shortLevel.erase(0, slash + 1);
        if (shortLevel.ends_with(".bsp")) shortLevel.resize(shortLevel.size() - 4);
        return shortLevel.c_str();
    }
    int GetPlayerSlot() override { return Engine().GetLocalPlayer() - 1; }
    bool IsPlayingReplayDemo() override { return false; } // The native host has no replay player.
    IClientEntityList* GetClientEntityList() override
    {
        auto factory = BlueBridge_GetGameUIClientFactory();
        return factory ? static_cast<IClientEntityList*>(factory(VCLIENTENTITYLIST_INTERFACE_VERSION, nullptr)) : nullptr;
    }
    IClientReplay* GetClientReplayInt() override { return nullptr; }
    uint32 GetClientSteamID() override
    {
        BlueHostClientInfo info{};
        info.size = sizeof(info);
        const int player = Engine().GetLocalPlayer();
        return player > 0 && BlueGameHostBinding::Get().ReadClient(BlueBridge_GetGameHost(), uint32_t(player - 1), &info) == BlueEntityResult::Ok && info.authenticated
                   ? info.profileAccountId : 0;
    }
    void Con_NPrintf(int position, const char* format, ...) override
    {
        if (!format) return;
        BlueDebugText text{};
        text.size = sizeof(text);
        text.id = uint32_t(position);
        text.line = position;
        text.rgba = 0xffffffff;
        va_list args;
        va_start(args, format);
        vsnprintf(text.text, sizeof(text.text), format, args);
        va_end(args);
        const auto& api = BlueWorldServiceBinding::Acquire<BlueDebugOverlayAPI>("BlueEngine_GetDebugOverlayAPI", 1);
        if (api.Text(&text) != BlueEntityResult::Ok) Unavailable("Replay debug text");
    }
    CGlobalVarsBase* GetClientGlobalVars() override { return BlueBridge_GetClientGlobals(); }
    void VGui_PlaySound(const char* sound) override { Unavailable("Replay sound routing"); }
    void EngineVGui_ConfirmQuit() override { Engine().ClientCmd_Unrestricted("quit"); }
    int GetScreenWidth() override { int w = 0, h = 0; Engine().GetScreenSize(w, h); return w; }
    int GetScreenHeight() override { int w = 0, h = 0; Engine().GetScreenSize(w, h); return h; }
    bool IsDemoPlayingBack() override { return Engine().IsPlayingDemo(); }
    bool IsGamePathValidAndSafeForDownload(const char*) override { return false; } // No replay download provider.
    bool IsInGame() override { return Engine().IsInGame(); }
    void InitSoundRecord() override { Unavailable("Replay audio capture"); }
    void Wave_CreateTmpFile(const char*) override { Unavailable("Replay wave recording"); }
    void Wave_AppendTmpFile(const char*, void*, int) override { Unavailable("Replay wave recording"); }
    void Wave_FixupTmpFile(const char*) override { Unavailable("Replay wave recording"); }
} replay;

// Xbox 平台适配定义位于本文件下方，由同一份 SDK 声明生成完整类型签名。
// The console adapter below uses the SDK's exact typed signatures.
class XboxPC final : public IXboxSystem
{
public:
    AsyncHandle_t CreateAsyncHandle(void) override
    {
        return nullptr;
    }
    void ReleaseAsyncHandle(AsyncHandle_t handle) override
    {
        if (handle) Unavailable("Xbox asynchronous handle");
    }
    int GetOverlappedResult(AsyncHandle_t handle, uint *pResultCode, bool bWait) override
    {
        if (pResultCode) *pResultCode = ERROR_NOT_SUPPORTED;
        return ERROR_NOT_SUPPORTED;
    }
    void CancelOverlappedOperation(AsyncHandle_t handle) override
    {
        if (handle) Unavailable("Xbox asynchronous handle");
    }
    void GetModSaveContainerNames(const char *pchModName, const wchar_t **ppchDisplayName, const char **ppchName) override
    {
        if (ppchDisplayName) *ppchDisplayName = nullptr;
        if (ppchName) *ppchName = nullptr;
    }
    uint GetContainerRemainingSpace(void) override
    {
        return 0;
    }
    bool DeviceCapacityAdequate(DWORD nStorageID, const char *pModName) override
    {
        return false;
    }
    DWORD DiscoverUserData(DWORD nUserID, const char *pModName) override
    {
        return 0xffffffffu;
    }
    bool ShowDeviceSelector(bool bForce, uint *pStorageID, AsyncHandle_t *pHandle) override
    {
        if (pHandle) *pHandle = nullptr;
        if (pStorageID) *pStorageID = 0xffffffffu;
        return false;
    }
    void ShowSigninUI(uint nPanes, uint nFlags) override
    {
        Unavailable("ShowSigninUI");
    }
    int UserSetContext(uint nUserIdx, uint nContextID, uint nContextValue, bool bAsync, AsyncHandle_t *pHandle) override
    {
        if (pHandle) *pHandle = nullptr;
        return ERROR_NOT_SUPPORTED;
    }
    int UserSetProperty(uint nUserIndex, uint nPropertyId, uint nBytes, const void *pvValue, bool bAsync, AsyncHandle_t *pHandle) override
    {
        if (pHandle) *pHandle = nullptr;
        return ERROR_NOT_SUPPORTED;
    }
    int CreateSession(uint nFlags, uint nUserIdx, uint nMaxPublicSlots, uint nMaxPrivateSlots, uint64 *pNonce, void *pSessionInfo, XboxHandle_t *pSessionHandle, bool bAsync, AsyncHandle_t *pAsyncHandle) override
    {
        if (pSessionHandle) *pSessionHandle = nullptr;
        if (pAsyncHandle) *pAsyncHandle = nullptr;
        return ERROR_NOT_SUPPORTED;
    }
    uint DeleteSession(XboxHandle_t hSession, bool bAsync, AsyncHandle_t *pAsyncHandle) override
    {
        if (pAsyncHandle) *pAsyncHandle = nullptr;
        return ERROR_NOT_SUPPORTED;
    }
    uint SessionSearch(uint nProcedureIndex, uint nUserIndex, uint nNumResults, uint nNumUsers, uint nNumProperties, uint nNumContexts, XUSER_PROPERTY *pSearchProperties, XUSER_CONTEXT *pSearchContexts, uint *pcbResultsBuffer, XSESSION_SEARCHRESULT_HEADER *pSearchResults, bool bAsync, AsyncHandle_t *pAsyncHandle) override
    {
        if (pAsyncHandle) *pAsyncHandle = nullptr;
        return ERROR_NOT_SUPPORTED;
    }
    uint SessionStart(XboxHandle_t hSession, uint nFlags, bool bAsync, AsyncHandle_t *pAsyncHandle) override
    {
        if (pAsyncHandle) *pAsyncHandle = nullptr;
        return ERROR_NOT_SUPPORTED;
    }
    uint SessionEnd(XboxHandle_t hSession, bool bAsync, AsyncHandle_t *pAsyncHandle) override
    {
        if (pAsyncHandle) *pAsyncHandle = nullptr;
        return ERROR_NOT_SUPPORTED;
    }
    int SessionJoinLocal(XboxHandle_t hSession, uint nUserCount, const uint *pUserIndexes, const bool *pPrivateSlots, bool bAsync, AsyncHandle_t *pAsyncHandle) override
    {
        if (pAsyncHandle) *pAsyncHandle = nullptr;
        return ERROR_NOT_SUPPORTED;
    }
    int SessionJoinRemote(XboxHandle_t hSession, uint nUserCount, const XUID *pXuids, const bool *pPrivateSlots, bool bAsync, AsyncHandle_t *pAsyncHandle) override
    {
        if (pAsyncHandle) *pAsyncHandle = nullptr;
        return ERROR_NOT_SUPPORTED;
    }
    int SessionLeaveLocal(XboxHandle_t hSession, uint nUserCount, const uint *pUserIndexes, bool bAsync, AsyncHandle_t *pAsyncHandle) override
    {
        if (pAsyncHandle) *pAsyncHandle = nullptr;
        return ERROR_NOT_SUPPORTED;
    }
    int SessionLeaveRemote(XboxHandle_t hSession, uint nUserCount, const XUID *pXuids, bool bAsync, AsyncHandle_t *pAsyncHandle) override
    {
        if (pAsyncHandle) *pAsyncHandle = nullptr;
        return ERROR_NOT_SUPPORTED;
    }
    int SessionMigrate(XboxHandle_t hSession, uint nUserIndex, void *pSessionInfo, bool bAsync, AsyncHandle_t *pAsyncHandle) override
    {
        if (pAsyncHandle) *pAsyncHandle = nullptr;
        return ERROR_NOT_SUPPORTED;
    }
    int SessionArbitrationRegister(XboxHandle_t hSession, uint nFlags, uint64 nonce, uint *pBytes, void *pBuffer, bool bAsync, AsyncHandle_t *pAsyncHandle) override
    {
        if (pAsyncHandle) *pAsyncHandle = nullptr;
        return ERROR_NOT_SUPPORTED;
    }
    int WriteStats(XboxHandle_t hSession, XUID xuid, uint nViews, void* pViews, bool bAsync, AsyncHandle_t *pAsyncHandle) override
    {
        if (pAsyncHandle) *pAsyncHandle = nullptr;
        return ERROR_NOT_SUPPORTED;
    }
    int EnumerateAchievements(uint nUserIdx, uint64 xuid, uint nStartingIdx, uint nCount, void *pBuffer, uint nBufferBytes, bool bAsync, AsyncHandle_t *pAsyncHandle) override
    {
        if (pAsyncHandle) *pAsyncHandle = nullptr;
        return ERROR_NOT_SUPPORTED;
    }
    void AwardAchievement(uint nUserIdx, uint nAchievementId) override
    {
        Unavailable("AwardAchievement");
    }
    void FinishContainerWrites(void) override
    {
        // No console containers were opened and no writes were accepted.
    }
    uint GetContainerOpenResult(void) override
    {
        return ERROR_NOT_SUPPORTED;
    }
    uint OpenContainers(void) override
    {
        return ERROR_NOT_SUPPORTED;
    }
    void CloseContainers(void) override
    {
        // No console containers were opened and no writes were accepted.
    }
} xbox;
static_assert(!std::is_abstract_v<Matchmaking> && !std::is_abstract_v<ReplayQueries> && !std::is_abstract_v<XboxPC>);
}
void* BlueBridge_GetGameUIAuxInterface(const char* name)
{
    if (!name) return nullptr;
    if (!std::strcmp(name, VENGINE_MATCHMAKING_VERSION)) return &matchmaking;
    if (!std::strcmp(name, XBOXSYSTEM_INTERFACE_VERSION)) return &xbox;
    if (!std::strcmp(name, ENGINE_REPLAY_CLIENT_INTERFACE_VERSION)) return &replay;
    return nullptr;
}
