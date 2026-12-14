// Copyright (c) 2026 Error7E35 Studio (Blue Engine contributions).
// See the repository LICENSE.txt for Blue Engine licensing terms.

#include "../../Blue Engine Core/Engine/BlueClientConnectionAPI.h"

// SDK 只存在于 Bridge；连接、窗口、绑定和命令队列由 Blue 客户端服务管理。
// SDK types stay in Bridge; Blue owns connection state, windows, bindings and command queues.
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
#include "BlueClientHostAPI.h"
#include "BlueClientSceneAPI.h"
#include "BlueFrustumAPI.h"
#include "BlueAudioAPI.h"
#include "BlueFileIOAPI.h"
#include "BlueStreamAPI.h"
#include <sstream>
#include "SourceGameConsole.h"
#include "SourceVideoSettings.h"
#include "SourceGraphicsPreferences.h"
#include "BlueMaterialCatalogAPI.h"
#include "BlueEngineVersion.h"
#include "BlueWorldServiceBinding.h"
#include "SourceEngineServerBase.h"
#include "SourceGameHostBinding.h"
#include "SourceInputCodes.h"
#include "cdll_int.h"
#include "ienginevgui.h"
#include "igameuifuncs.h"
#include "inputsystem/iinputsystem.h"
#include "engine/ivmodelinfo.h"
#include "mathlib/vmatrix.h"
#include "icvar.h"
#include "tier1/KeyValues.h"
#include "tier1/utlbuffer.h"
#include "tier1/convar.h"
#include "tier0/icommandline.h"
#include "filesystem.h"
#include <algorithm>
#include <cmath>
#include <cstdarg>
#include <cstdlib>
#include <cstdio>
#include <cstring>
#include <map>
#include <memory>
#include <stdexcept>
#include <string>
#include <type_traits>
#include <vector>
#ifdef CopyFile
#undef CopyFile
#endif

extern "C" uint32_t __cdecl BlueBridge_RegisterSourceTestInterface(const char *, void *);
void BlueBridge_UnregisterSourceTestInterface(const char *, void *);
BlueSource::EngineServerBase *BlueBridge_GetConfiguredEngineServer();
const ContentSystem *BlueBridge_GetConfiguredServerContent();
ICvar *BlueBridge_GetCvarInterface();
IVModelInfoClient *BlueBridge_GetClientModelInfo();
vgui::VPANEL BlueBridge_GetEngineVGUIRoot(uint32_t);
IInputSystem *BlueBridge_GetInputSystem();
IFileSystem *BlueBridge_GetFileSystem();
float BlueBridge_GetLocalSnapshotTime();
void BlueBridge_FireLocalClientEvents();
bool BlueBridge_SampleSurface(const char*,const float*,const float*,const float*,const float*,float*,char*,uint32_t);
IMaterial *BlueBridge_FindMaterial(const char *);
BlueAudioContext BlueBridge_GetServerAudioContext();
namespace BlueSource { int WorldLeafCount(); }
#include "SourceClientWorldQuery.inl"
int BlueBridge_WorldGameLumpVersion(int);
int BlueBridge_WorldGameLumpSize(int);
bool BlueBridge_WorldGameLumpRead(int,void*,int);
int BlueBridge_WorldLeafArea(int);
float BlueBridge_ReadLightStyle(int);
void BlueBridge_WorldAmbient(float*);
void BlueBridge_WorldPointLight(int,const float*,float*);
extern "C" uint32_t __cdecl BlueBridge_SetGameUIVisible(uint32_t);
void BlueBridge_AllowEscapeMenu(uint32_t,bool);
bool BlueBridge_DeliverClientCommand(const char*);
namespace
{
using R = BlueEntityResult;
const BlueClientHostAPI &API()
{
    return BlueWorldServiceBinding::Acquire<BlueClientHostAPI>("BlueEngine_GetClientHostAPI", 1);
}
void Need(R r, const char *what)
{
    if (r != R::Ok)
        throw std::runtime_error(std::string(what) + ": native client status=" + std::to_string(uint32_t(r)));
}
[[noreturn]] void Unsupported(const char *name)
{
    const std::string message = std::string("Unimplemented client service: ") + name;
    BlueTier0Binding::Get().WriteText(BlueTier0LogLevel::Error, "EngineClient", message.c_str());
    throw std::runtime_error(message);
}
BlueClientHost session = 0;
std::map<BlueClientText, std::string> textShadows;
std::map<ButtonCode_t, std::string> bindingShadows;
std::vector<vmode_t> modes;
IAchievementMgr *achievement = nullptr;
CGamestatsData *stats = nullptr;
VMatrix viewShadow, projectionShadow;
BlueClientStatus State()
{
    BlueClientStatus s{};
    s.size = sizeof(s);
    Need(API().Read(session, &s), "Read actual client state");
    return s;
}
BlueClientConnectionState ConnectionState(){
 const auto& api=BlueWorldServiceBinding::Acquire<BlueClientConnectionAPI>("BlueEngine_GetClientConnectionAPI",1);
 BlueClientConnectionState value{};value.size=sizeof(value);
 Need(api.Read(session,&value),"Read logical client connection");return value;
}
const char *Text(BlueClientText field)
{
    uint32_t n = 0;
    auto r = API().Text(session, field, nullptr, 0, &n);
    if (r != R::BufferTooSmall)
        Need(r, "Read client text length");
    auto &out = textShadows[field];
    out.resize(n);
    Need(API().Text(session, field, out.data(), n, &n), "Read client text");
    out.resize(n ? n - 1 : 0);
    return out.c_str();
}
const char *Binding(ButtonCode_t code)
{
    char text[511]{};
    uint32_t n = 0;
    Need(API().Binding(session, BlueSourceInput::Native(code), text, sizeof(text), &n),
         "Read native key binding");
    auto &out = bindingShadows[code];
    out = text;
    return out.c_str();
}
const char *KeyForBinding(const char *binding, bool exact)
{
    if (!binding)
        return nullptr;
    for (const auto &code : BlueSourceInput::Codes())
    {
        const char *actual = Binding(code.source);
        const char *wanted = binding;
        if (!exact)
        {
            if (*actual == '+')
                ++actual;
            if (*wanted == '+')
                ++wanted;
        }
        if (*actual && !_stricmp(actual, wanted))
            return code.name.c_str();
    }
    return nullptr;
}
void VideoModes(int &count, vmode_t *&output)
{
    uint32_t n = 0;
    auto r = API().Modes(session, nullptr, 0, &n);
    if (r != R::BufferTooSmall)
        Need(r, "Enumerate display modes");
    std::vector<BlueClientMode> source(n);
    Need(API().Modes(session, source.data(), n, &n), "Read real display modes");
    modes.clear();
    for (auto m : source)
        modes.push_back({m.width, m.height, m.bits, m.refresh});
    count = int(modes.size());
    output = modes.data();
}
#include "SourceClientConfig.inl"

// 命令策略在接触 SDK 回调前检查，不把远端命令当成本地管理员命令执行。
// Check command policy before SDK dispatch; remote commands never become trusted local commands.
bool manualPauseRequested=false,lastPausePublished=false;
void RefreshUIPause()
{
    auto *server=BlueBridge_GetConfiguredEngineServer();if(!server||!session)return;
    const auto status=State();
    if(!status.inGame){
        if(server->IsPaused())server->SetPausedForced(false);
        if(status.flags&BlueClientPaused)Need(API().Options(session,BlueClientPaused,0),"Clear disconnected pause state");
        manualPauseRequested=false;lastPausePublished=false;return;
    }
    if(server->IsPaused()!=lastPausePublished)manualPauseRequested=server->IsPaused();
    const bool uiPause=status.maxClients==1&&!(status.flags&BlueClientLoading)&&
        (status.flags&(BlueClientUIVisible|BlueClientConsole));
    const bool paused=manualPauseRequested||uiPause;
    if(server->IsPaused()!=paused)server->SetPausedForced(paused);
    if(bool(status.flags&BlueClientPaused)!=paused)
        Need(API().Options(session,BlueClientPaused,paused?BlueClientPaused:0),"Publish local UI pause state");
    lastPausePublished=paused;
}
uint32_t __cdecl Execute(void *, BlueClientCommandKind kind, const char *text)
{
    try
    {
        auto *registry = BlueBridge_GetCvarInterface();
        if (!registry)
            return 0;
        if (kind == BlueClientCommandKind::Server)
        {
            if (!ConnectionState().connected)
                return 0;
            // 玩家命令调用游戏 DLL 的 ClientCommand，不混入服务器控制台队列。
            // Player commands belong to the game DLL's ClientCommand, not the server console.
            return BlueBridge_DeliverClientCommand(text)?1u:0u;
        }
        CCommand args;
        if (!args.Tokenize(text))
            return 0;
        if (!args.ArgC())
            return 1;
        const bool trusted = kind == BlueClientCommandKind::LocalTrusted;
        if(trusted && args.ArgC()==1 && (!_stricmp(args[0],"setpause") || !_stricmp(args[0],"unpause") || !_stricmp(args[0],"pause")))
        {
            auto* server=BlueBridge_GetConfiguredEngineServer();if(!server)return 0;
            manualPauseRequested=!_stricmp(args[0],"pause")?!manualPauseRequested:!_stricmp(args[0],"setpause");
            RefreshUIPause();
            return 1;
        }
        if(trusted && args.ArgC()==1)
        {
            if(!_stricmp(args[0],"gameui_allowescapetoshow")){BlueBridge_AllowEscapeMenu(0,true);return 1;}
            if(!_stricmp(args[0],"gameui_preventescapetoshow")){BlueBridge_AllowEscapeMenu(0,false);return 1;}
            if(!_stricmp(args[0],"gameui_allowescape")){BlueBridge_AllowEscapeMenu(1,true);return 1;}
            if(!_stricmp(args[0],"gameui_preventescape")){BlueBridge_AllowEscapeMenu(1,false);return 1;}
        }
        if (trusted && !_stricmp(args[0], "host_writeconfig"))
        {
            if (args.ArgC() > 2) return 0;
            WriteClientConfig(args.ArgC() == 2 ? args[1] : nullptr);
            return 1;
        }
        if (trusted && args.ArgC() == 1 && !_stricmp(args[0], "unbindall"))
        {
            for (const auto& key : BlueSourceInput::Codes()) Need(API().Bind(session, key.native, ""), "Clear key binding");
            return 1;
        }
        const auto graphicsPreference = BlueBridge_GraphicsPreferenceCommand(args, trusted);
        if (graphicsPreference) return graphicsPreference == 1 ? 1u : 0u;
        const auto videoResult = BlueBridge_VideoCommand(args, trusted);
        if (videoResult) return videoResult == 1 ? 1u : 0u;
        // 菜单命令转成真实宿主请求，不能在回调中直接销毁 Engine。
        // Menu commands become real host requests; never destroy Engine inside a callback.
        if (trusted && args.ArgC() == 1 && (!_stricmp(args[0], "quit") || !_stricmp(args[0], "exit")))
        {
            const HMODULE engine = GetModuleHandleW(L"Engine.dll");
            const auto quit = engine ? reinterpret_cast<void(__cdecl*)()>(GetProcAddress(engine, "BlueEngine_RequestQuit")) : nullptr;
            if (!quit) throw std::runtime_error("Deploy Engine.dll with BlueEngine_RequestQuit.");
            // 配置保存失败需要记录，但不得阻止用户退出。
            // Report a failed save without blocking the user's quit request.
            try { WriteClientConfig(); }
            catch (const std::exception& error)
            {
                BlueTier0Binding::Get().WriteText(BlueTier0LogLevel::Error, "Save client configuration", error.what());
            }
            quit();
            return 1;
        }
        if(trusted && args.ArgC()==1)
        {
            if(!_stricmp(args[0],"toggleconsole"))return BlueBridge_GameConsoleCommand(0);
            if(!_stricmp(args[0],"showconsole"))return BlueBridge_GameConsoleCommand(1);
            if(!_stricmp(args[0],"hideconsole"))return BlueBridge_GameConsoleCommand(2);
            if(!_stricmp(args[0],"clear"))return BlueBridge_GameConsoleCommand(3);
        }
        if(trusted && !_stricmp(args[0],"echo"))
        {
            registry->ConsolePrintf("%s\n",args.ArgS());return 1;
        }
        if (trusted && args.ArgC() == 1 && !_stricmp(args[0], "gameui_activate"))
            return BlueBridge_SetGameUIVisible(1);
        if (trusted && args.ArgC() == 1 && !_stricmp(args[0], "gameui_hide"))
            return BlueBridge_SetGameUIVisible(0);
        if (trusted && args.ArgC() == 1 && !_stricmp(args[0], "disconnect"))
        {
            auto* server = BlueBridge_GetConfiguredEngineServer();
            if (!server) return 0;
            server->MultiplayerEndGame();
            return 1;
        }

        if (trusted && !_stricmp(args[0], "bind") && args.ArgC() == 3)
        {
            const auto key = BlueSourceInput::Native(BlueSourceInput::Parse(args[1]));
            return API().Bind(session, key, args[2]) == R::Ok;
        }
        if (trusted && !_stricmp(args[0], "unbind") && args.ArgC() == 2)
        {
            const auto key = BlueSourceInput::Native(BlueSourceInput::Parse(args[1]));
            return API().Bind(session, key, "") == R::Ok;
        }
        ConCommandBase *entry = registry->FindCommandBase(args[0]);
        if (!entry)
        {
            BlueTier0Binding::Get().WriteText(BlueTier0LogLevel::Warning, "Client command", text);
            return 0;
        }
        if (!trusted && (ConnectionState().flags & BlueClientRestrictClient) &&
            !entry->IsFlagSet(FCVAR_CLIENTCMD_CAN_EXECUTE))
            return 0;
        if (entry->IsFlagSet(FCVAR_CHEAT))
        {
            const auto *cheats = registry->FindVar("sv_cheats");
            if (!cheats || !cheats->GetBool())
                return 0;
        }
        if (entry->IsCommand())
        {
            static_cast<ConCommand *>(entry)->Dispatch(args);
            return 1;
        }
        auto *variable = static_cast<ConVar *>(entry);
        if (args.ArgC() == 1)
        {
            registry->ConsolePrintf("%s = %s\n", variable->GetName(),
                                    variable->IsFlagSet(FCVAR_PROTECTED) ? "<protected>"
                                                                         : variable->GetString());
            return 1;
        }
        if (args.ArgC() != 2 || variable->IsFlagSet(FCVAR_DEVELOPMENTONLY))
            return 0;
        variable->SetValue(args[1]);
        return 1;
    }
    catch (const std::exception &e)
    {
        BlueTier0Binding::Get().WriteText(BlueTier0LogLevel::Error, "Client command", e.what());
        return 0;
    }
}
void Queue(BlueClientCommandKind kind, const char *text)
{
    Need(API().Queue(session, kind, text), "Queue actual client command");
}
void Pump()
{
    uint32_t executed = 0;
    auto r = API().Pump(session, Execute, nullptr, &executed);
    if (r != R::NotReady)
        Need(r, "Pump client commands");
}
const char *ParseToken(const char *p, char *output, int size)
{
    if (!output || size <= 0)
        return nullptr;
    output[0] = 0;
    if (!p)
        return nullptr;
    for (;;)
    {
        while (*p && static_cast<unsigned char>(*p) <= 32)
            ++p;
        if (p[0] == '/' && p[1] == '/')
        {
            while (*p && *p != '\n')
                ++p;
            continue;
        }
        break;
    }
    if (!*p)
        return nullptr;
    std::string token;
    if (*p == '"')
    {
        ++p;
        while (*p && *p != '"')
            token += *p++;
        if (*p != '"')
            return nullptr;
        ++p;
    }
    else if (strchr("{}()':", *p))
        token += *p++;
    else
        while (*p && static_cast<unsigned char>(*p) > 32 && !strchr("{}()':", *p))
            token += *p++;
    if (token.size() >= size_t(size))
        return nullptr;
    std::memcpy(output, token.c_str(), token.size() + 1);
    return p;
}
class EngineClient final : public IVEngineClient
{
  public:
    int GetIntersectingSurfaces(const model_t *model, const Vector &vCenter, const float radius,
                                const bool bOnlyVisibleSurfaces, SurfInfo *pInfos,
                                const int nMaxInfos) override
    {
        Unsupported("GetIntersectingSurfaces");
    }

    Vector GetLightForPoint(const Vector &pos, bool bClamp) override
    {
        Vector color;int leaf=-1;BlueSource::QueryWorldLeaf(pos,&leaf,nullptr);
        BlueBridge_WorldPointLight(leaf,pos.Base(),color.Base());
        if(bClamp)for(int c=0;c<3;++c)color[c]=(std::clamp)(color[c],0.f,1.f);
        return color;
    }

    IMaterial *TraceLineMaterialAndLighting(const Vector &start, const Vector &end, Vector &diffuseLightColor,
                                            Vector &baseColor) override
    {
        diffuseLightColor=GetLightForPoint(end,true);char material[260];
        if(!BlueBridge_SampleSurface(nullptr,nullptr,nullptr,start.Base(),end.Base(),baseColor.Base(),
            material,sizeof(material))||!material[0])return nullptr;
        return BlueBridge_FindMaterial(material);
    }

    const char *ParseFile(const char *data, char *token, int maxlen) override
    {
        return ParseToken(data, token, maxlen);
    }

    bool CopyLocalFile(const char *source, const char *destination) override
    {
        auto *c = BlueBridge_GetConfiguredServerContent();
        return c && BlueSource::CopyServerFile(*c, Text(BlueClientText::GameDirectory), source, destination);
    }

    void GetScreenSize(int &width, int &height) override
    {
        const auto s = State();
        width = int(s.width);
        height = int(s.height);
    }

    void ServerCmd(const char *szCmdString, bool bReliable) override
    {
        Queue(BlueClientCommandKind::Server, szCmdString);
    }

    void ClientCmd(const char *szCmdString) override
    {
        Queue(BlueClientCommandKind::LocalRestricted, szCmdString);
    }

    bool GetPlayerInfo(int ent_num, player_info_t *pinfo) override
    {
        auto *s = BlueBridge_GetConfiguredEngineServer();
        return s && s->GetPlayerInfo(ent_num, pinfo);
    }

    int GetPlayerForUserID(int userID) override
    {
        const auto state = ConnectionState();
        for (uint32_t slot = 0; slot < state.maxClients; ++slot)
        {
            BlueHostClientInfo info{};
            info.size = sizeof(info);
            if (BlueGameHostBinding::Get().ReadClient(BlueBridge_GetGameHost(), slot, &info) == R::Ok &&
                info.userId == userID)
                return int(slot + 1);
        }
        return 0;
    }

    client_textmessage_t *TextMessageGet(const char *pName) override
    {
        auto* server=BlueBridge_GetConfiguredEngineServer();
        if(!server)throw std::runtime_error("Text message lookup has no configured content host");
        return server->TextMessageGet(pName);
    }

    bool Con_IsVisible(void) override
    {
        return (ConnectionState().flags & BlueClientConsole) != 0;
    }

    int GetLocalPlayer(void) override
    {
        return int(ConnectionState().localPlayer);
    }

    const model_t *LoadModel(const char *pName, bool bProp) override
    {
        auto *m = BlueBridge_GetClientModelInfo();
        return m ? m->FindOrLoadModel(pName) : nullptr;
    }

    float Time(void) override
    {
        // Source 的全局时间与 VGUI/Plat_FloatTime 使用同一个原生时钟。
        // Match VGUI and Plat_FloatTime; session age is not the global animation clock.
        return float(BlueTier0Binding::Get().ElapsedSeconds());
    }

    float GetLastTimeStamp(void) override
    {
        // 插值必须使用实际收到的本地快照时间，不能一直把所有快照标成零秒。
        // Interpolation uses the received local snapshot time, never a constant zero timestamp.
        return BlueBridge_GetLocalSnapshotTime();
    }

    CSentence *GetSentence(CAudioSource *pAudioSource) override
    {
        Unsupported("GetSentence");
    }

    float GetSentenceLength(CAudioSource *pAudioSource) override
    {
        Unsupported("GetSentenceLength");
    }

    bool IsStreaming(CAudioSource *pAudioSource) const override
    {
        Unsupported("IsStreaming");
    }

    void GetViewAngles(QAngle &va) override
    {
        auto s = ConnectionState();
        va.Init(s.angles[0], -s.angles[1], -s.angles[2]);
    }

    void SetViewAngles(QAngle &va) override
    {
        const float a[3]{va.x, -va.y, -va.z};
        Need(API().Angles(session, a), "Apply native camera angles");
    }

    int GetMaxClients(void) override
    {
        return int(ConnectionState().maxClients);
    }

    const char *Key_LookupBinding(const char *pBinding) override
    {
        return KeyForBinding(pBinding, false);
    }

    const char *Key_BindingForKey(ButtonCode_t code) override
    {
        return Binding(code);
    }

    void StartKeyTrapMode(void) override
    {
        Need(API().StartKeyTrap(session), "Start actual key trap");
    }

    bool CheckDoneKeyTrapping(ButtonCode_t &code) override
    {
        uint32_t key = UINT32_MAX;
        auto r = API().CheckKeyTrap(session, &key);
        if (r == R::NotReady)
            return false;
        Need(r, "Read key trap");
        code = BlueSourceInput::Source(key);
        return true;
    }

    bool IsInGame(void) override
    {
        return ConnectionState().inGame != 0;
    }

    bool IsConnected(void) override
    {
        return ConnectionState().connected != 0;
    }

    bool IsDrawingLoadingImage(void) override
    {
        return (ConnectionState().flags & BlueClientLoading) != 0;
    }

    void Con_NPrintf(int pos, const char *fmt, ...) override
    {
        con_nprint_t options{};
        options.index = pos;
        options.time_to_live = 1;
        options.color[0] = options.color[1] = options.color[2] = 1;
        va_list args;
        va_start(args, fmt);
        BlueSource::PostSourceScreenNotice(options, fmt, args);
        va_end(args);
    }

    void Con_NXPrintf(const struct con_nprint_s *info, const char *fmt, ...) override
    {
        if (!info)
            return;
        va_list args;
        va_start(args, fmt);
        BlueSource::PostSourceScreenNotice(*info, fmt, args);
        va_end(args);
    }

    int IsBoxVisible(const Vector &mins, const Vector &maxs) override
    {
        return IsBoxInViewCluster(mins, maxs);
    }

    int IsBoxInViewCluster(const Vector &mins, const Vector &maxs) override
    {
        auto *server = BlueBridge_GetConfiguredEngineServer();
        if (!server) return 0;
        float view[16], projection[16];
        Need(API().Matrices(session, view, projection), "Read native visibility view");
        // Invert the rigid native view matrix to recover its camera position.
        float position[3]{};
        for (int axis=0; axis<3; ++axis)
            for (int row=0; row<3; ++row)
                position[axis] -= view[axis*4+row] * view[12+row];
        Vector origin(position[0], -position[1], position[2]);
        const int cluster = server->GetClusterForOrigin(origin);
        const int bytes = server->GetPVSForCluster(cluster, 0, nullptr);
        if (bytes <= 0) return 0;
        std::vector<unsigned char> pvs(size_t(bytes), 0);
        server->GetPVSForCluster(cluster, bytes, pvs.data());
        return server->CheckBoxInPVS(mins, maxs, pvs.data(), bytes) ? 1 : 0;
    }

    bool CullBox(const Vector &mins, const Vector &maxs) override
    {
        float view[16], projection[16];
        Need(API().Matrices(session, view, projection), "Read native culling matrix");
        BlueEntityBounds bounds{};bounds.size=sizeof(bounds);
        bounds.mins[0]=mins.x; bounds.mins[1]=-maxs.y; bounds.mins[2]=mins.z;
        bounds.maxs[0]=maxs.x; bounds.maxs[1]=-mins.y; bounds.maxs[2]=maxs.z;
        const auto &catalog = BlueWorldServiceBinding::Acquire<BlueMaterialCatalogAPI>(
            "BlueEngine_GetMaterialCatalogAPI", 1);
        BlueRenderDeviceInfo device{sizeof(device)};
        Need(catalog.Device(&device), "Read native clip depth convention");
        const auto &frustum = BlueWorldServiceBinding::Acquire<BlueFrustumAPI>(
            "BlueEngine_GetFrustumAPI", 1);
        uint32_t visible=0;
        Need(frustum.BoxVisible(projection, &bounds, device.homogeneousDepth, &visible),
             "Cull converted native bounds");
        return visible == 0;
    }

    void Sound_ExtraUpdate(void) override
    {
        Unsupported("Sound_ExtraUpdate");
    }

    const char *GetGameDirectory(void) override
    {
        return Text(BlueClientText::GameDirectory);
    }

    const VMatrix &WorldToScreenMatrix() override
    {
        float view[16], vp[16];
        Need(API().Matrices(session, view, vp), "Read actual camera matrices");
        for (int r = 0; r < 4; ++r)
            for (int c = 0; c < 4; ++c)
                projectionShadow[r][c] = vp[c * 4 + r] * (c == 1 ? -1.0f : 1.0f);
        return projectionShadow;
    }

    const VMatrix &WorldToViewMatrix() override
    {
        float view[16], vp[16];
        Need(API().Matrices(session, view, vp), "Read actual camera view");
        for (int r = 0; r < 4; ++r)
            for (int c = 0; c < 4; ++c)
                viewShadow[r][c] = view[c * 4 + r] * (c == 1 ? -1.0f : 1.0f);
        return viewShadow;
    }

    int GameLumpVersion(int lumpId) const override
    {
        return BlueBridge_WorldGameLumpVersion(lumpId);
    }

    int GameLumpSize(int lumpId) const override
    {
        return BlueBridge_WorldGameLumpSize(lumpId);
    }

    bool LoadGameLump(int lumpId, void *pBuffer, int size) override
    {
        return BlueBridge_WorldGameLumpRead(lumpId,pBuffer,size);
    }

    int LevelLeafCount() const override
    {
        return BlueSource::WorldLeafCount();
    }

    ISpatialQuery *GetBSPTreeQuery() override
    {
        return &worldQuery;
    }

    void LinearToGamma(float *linear, float *gamma) override
    {
        if (!linear || !gamma)
            throw std::invalid_argument("Missing color array.");
        for (int i = 0; i < 3; ++i)
        {
            float x = (std::max)(0.0f, linear[i]);
            gamma[i] = x <= 0.0031308f ? 12.92f * x : 1.055f * std::pow(x, 1.0f / 2.4f) - 0.055f;
        }
    }

    float LightStyleValue(int style) override
    {
        return BlueBridge_ReadLightStyle(style);
    }

    void ComputeDynamicLighting(const Vector &pt, const Vector *pNormal, Vector &color) override
    {
        Unsupported("ComputeDynamicLighting");
    }

    void GetAmbientLightColor(Vector &color) override
    {
        BlueBridge_WorldAmbient(color.Base());
    }

    int GetDXSupportLevel() override
    {
        BlueRenderDeviceInfo d{};
        d.size = sizeof(d);
        Need(BlueWorldServiceBinding::Acquire<BlueMaterialCatalogAPI>("BlueEngine_GetMaterialCatalogAPI", 1)
                 .Device(&d),
             "Read real GPU capabilities");
        return d.ready ? 95 : 0;
    }

    bool SupportsHDR() override
    {
        return false; // 当前材质提交路径尚未提供 HDR。 / Current material submission has no HDR path.
    }

    void Mat_Stub(IMaterialSystem *pMatSys) override
    {
        Unsupported("Mat_Stub");
    }

    void GetChapterName(char *pchBuff, int iMaxLength) override
    {
        Unsupported("GetChapterName");
    }

    char const *GetLevelName(void) override
    {
        return Text(BlueClientText::Level);
    }

    int GetLevelVersion(void) override
    {
        return 0; // 未收到关卡激活元数据。 / No activated-level metadata yet.
    }

    struct IVoiceTweak_s *GetVoiceTweakAPI(void) override
    {
        Unsupported("GetVoiceTweakAPI");
    }

    void EngineStats_BeginFrame(void) override
    {
        Unsupported("EngineStats_BeginFrame");
    }

    void EngineStats_EndFrame(void) override
    {
        Unsupported("EngineStats_EndFrame");
    }

    void FireEvents() override
    {
        // 让 SDK 的渲染开始阶段消费真实临时实体事件队列，而不是提前或重复派发。
        // Drain the real temporary-entity queue at the SDK render-start stage, never early or twice.
        BlueBridge_FireLocalClientEvents();
    }

    int GetLeavesArea(int *pLeaves, int nLeaves) override
    {
        if(!pLeaves || nLeaves<=0)return -1;
        const auto area=BlueBridge_WorldLeafArea(pLeaves[0]);
        for(int i=1;i<nLeaves;++i)if(BlueBridge_WorldLeafArea(pLeaves[i])!=area)return -1;
        return area;
    }

    bool DoesBoxTouchAreaFrustum(const Vector &mins, const Vector &maxs, int iArea) override
    {
        Unsupported("DoesBoxTouchAreaFrustum");
    }

    void SetAudioState(const AudioState_t &state) override
    {
        auto *server = BlueBridge_GetConfiguredEngineServer();
        const auto context = BlueBridge_GetServerAudioContext();
        if (!server || !context)
            throw std::runtime_error("Client audio state has no bound native audio context.");
        BlueAudioListener listener{};
        listener.size = sizeof(listener);
        BlueHostClientInfo peer{};
        Vector ear;
        QAngle angles;
        if (server->Transmission().ListenerPose(0, peer, ear, angles))
        {
            listener.active = 1;
            listener.client = peer.client;
            constexpr float radians = 0.017453292519943295f;
            const float sy = std::sin(state.m_Angles.y * radians), cy = std::cos(state.m_Angles.y * radians);
            const float sp = std::sin(state.m_Angles.x * radians), cp = std::cos(state.m_Angles.x * radians);
            const float sr = std::sin(state.m_Angles.z * radians), cr = std::cos(state.m_Angles.z * radians);
            const float forward[]{cp * cy, cp * sy, -sp};
            const float right[]{-sr * sp * cy + cr * sy, -sr * sp * sy - cr * cy, -sr * cp};
            const float up[]{cr * sp * cy + sr * sy, cr * sp * sy - sr * cy, cr * cp};
            // Source 的听觉视点经 Y 反射后交给原生音频/OpenAL；不再只用服务端眼睛位置。
            // Reflect the Source hearing view across Y for native audio/OpenAL, rather than using only
            // the server eye position. Underwater DSP remains a separate audio feature.
            for (int axis = 0; axis < 3; ++axis)
            {
                const float sign = axis == 1 ? -1.f : 1.f;
                listener.position[axis] = state.m_Origin[axis] * sign;
                listener.forward[axis] = forward[axis] * sign;
                listener.right[axis] = right[axis] * sign;
                listener.up[axis] = up[axis] * sign;
            }
        }
        const auto &audio = BlueWorldServiceBinding::Acquire<BlueAudioAPI>("BlueEngine_GetAudioAPI", 1);
        Need(audio.Listener(context, &listener), "Publish actual client hearing view");
    }

    int SentenceGroupPick(int groupIndex, char *name, int nameBufLen) override
    {
        Unsupported("SentenceGroupPick");
    }

    int SentenceGroupPickSequential(int groupIndex, char *name, int nameBufLen, int sentenceIndex,
                                    int reset) override
    {
        Unsupported("SentenceGroupPickSequential");
    }

    int SentenceIndexFromName(const char *pSentenceName) override
    {
        Unsupported("SentenceIndexFromName");
    }

    const char *SentenceNameFromIndex(int sentenceIndex) override
    {
        Unsupported("SentenceNameFromIndex");
    }

    int SentenceGroupIndexFromName(const char *pGroupName) override
    {
        Unsupported("SentenceGroupIndexFromName");
    }

    const char *SentenceGroupNameFromIndex(int groupIndex) override
    {
        Unsupported("SentenceGroupNameFromIndex");
    }

    float SentenceLength(int sentenceIndex) override
    {
        Unsupported("SentenceLength");
    }

    void ComputeLighting(const Vector &pt, const Vector *pNormal, bool bClamp, Vector &color,
                         Vector *pBoxColors) override
    {
        Unsupported("ComputeLighting");
    }

    void ActivateOccluder(int nOccluderIndex, bool bActive) override
    {
        Unsupported("ActivateOccluder");
    }

    bool IsOccluded(const Vector &vecAbsMins, const Vector &vecAbsMaxs) override
    {
        Unsupported("IsOccluded");
    }

    void *SaveAllocMemory(size_t num, size_t size) override
    {
        if (size && num > SIZE_MAX / size)
            return nullptr;
        return BlueSource::ServerMemory::AllocateZeroed(num * size);
    }

    void SaveFreeMemory(void *pSaveMem) override
    {
        BlueSource::ServerMemory::Release(pSaveMem);
    }

    INetChannelInfo *GetNetChannelInfo(void) override
    {
        return nullptr; // 初始化阶段没有伪造网络通道。 / No synthetic network channel during initialization.
    }

    void DebugDrawPhysCollide(const CPhysCollide *pCollide, IMaterial *pMaterial, matrix3x4_t &transform,
                              const color32 &color) override
    {
        Unsupported("DebugDrawPhysCollide");
    }

    void CheckPoint(const char *pName) override
    {
        Unsupported("CheckPoint");
    }

    void DrawPortals() override
    {
        Unsupported("DrawPortals");
    }

    bool IsPlayingDemo(void) override
    {
        return false; // 当前没有对应的活动会话。 / No corresponding active session exists.
    }

    bool IsRecordingDemo(void) override
    {
        return false; // 当前没有对应的活动会话。 / No corresponding active session exists.
    }

    bool IsPlayingTimeDemo(void) override
    {
        return false; // 当前没有对应的活动会话。 / No corresponding active session exists.
    }

    int GetDemoRecordingTick(void) override
    {
        return 0; // 没有活动的 demo。 / No active demo.
    }

    int GetDemoPlaybackTick(void) override
    {
        return 0; // 没有活动的 demo。 / No active demo.
    }

    int GetDemoPlaybackStartTick(void) override
    {
        return 0; // 没有活动的 demo。 / No active demo.
    }

    float GetDemoPlaybackTimeScale(void) override
    {
        return 1.0f;
    }

    int GetDemoPlaybackTotalTicks(void) override
    {
        return 0; // 没有活动的 demo。 / No active demo.
    }

    bool IsPaused(void) override
    {
        return (ConnectionState().flags & BlueClientPaused) != 0;
    }

    bool IsTakingScreenshot(void) override
    {
        return false; // 当前没有对应的活动会话。 / No corresponding active session exists.
    }

    bool IsHLTV(void) override
    {
        return false; // 当前没有对应的活动会话。 / No corresponding active session exists.
    }

    bool IsLevelMainMenuBackground(void) override
    {
        return false; // 当前没有对应的活动会话。 / No corresponding active session exists.
    }

    void GetMainMenuBackgroundName(char *dest, int destlen) override
    {
        if (!dest || destlen <= 0) return;
        dest[0] = '\0';
        // 从实际游戏脚本选取已解锁章节的背景；不存在脚本时保持无背景。
        // Select the unlocked chapter's background from the mounted game script.
        struct DeleteKV { void operator()(KeyValues* p) const { p->deleteThis(); } };
        std::unique_ptr<KeyValues, DeleteKV> chapters(new KeyValues("chapters"));
        if (!chapters->LoadFromFile(BlueBridge_GetFileSystem(), "scripts/ChapterBackgrounds.txt", "GAME"))
            return;
        auto* unlocked = BlueBridge_GetCvarInterface()->FindVar("sv_unlockedchapters");
        const int chapter = (std::max)(1, unlocked ? unlocked->GetInt() : 1);
        int selected = 0;
        const char* name = "";
        for (auto* entry = chapters->GetFirstSubKey(); entry; entry = entry->GetNextKey())
        {
            const int index = std::atoi(entry->GetName());
            if (index > selected && index <= chapter && *entry->GetString())
            {
                selected = index;
                name = entry->GetString();
            }
        }
        strncpy_s(dest, size_t(destlen), name, _TRUNCATE);
    }

    void GetVideoModes(int &nCount, vmode_s *&pModes) override
    {
        VideoModes(nCount, pModes);
    }

    void SetOcclusionParameters(const OcclusionParams_t &params) override
    {
        const auto& scene=BlueWorldServiceBinding::Acquire<BlueClientSceneAPI>("BlueEngine_GetClientSceneAPI",1);
        Need(scene.Policy(0,params.m_flMaxOccludeeArea,params.m_flMinOccluderArea),"Set native occlusion thresholds");
    }

    void GetUILanguage(char *dest, int destlen) override
    {
        if (!dest || destlen <= 0)
            return;
        strncpy_s(dest, destlen, Text(BlueClientText::Language), _TRUNCATE);
    }

    SkyboxVisibility_t IsSkyboxVisibleFromPoint(const Vector &vecPoint) override
    {
        Unsupported("IsSkyboxVisibleFromPoint");
    }

    const char *GetMapEntitiesString() override
    {
        auto *s = BlueBridge_GetConfiguredEngineServer();
        return s ? s->GetMapEntitiesString() : "";
    }

    bool IsInEditMode(void) override
    {
        return false; // 当前没有对应的活动会话。 / No corresponding active session exists.
    }

    float GetScreenAspectRatio() override
    {
        auto s = State();
        return s.height ? float(s.width) / s.height : 1.0f;
    }

    bool REMOVED_SteamRefreshLogin(const char *password, bool isSecure) override
    {
        Unsupported("REMOVED_SteamRefreshLogin");
    }

    bool REMOVED_SteamProcessCall(bool &finished) override
    {
        Unsupported("REMOVED_SteamProcessCall");
    }

    unsigned int GetEngineBuildNumber() override
    {
        return unsigned(std::strtoul(BLUE_ENGINE_VERSION_BUILD, nullptr, 10));
    }

    const char *GetProductVersionString() override
    {
        return BLUE_ENGINE_DISPLAY_VERSION;
    }

    void GrabPreColorCorrectedFrame(int x, int y, int width, int height) override
    {
        Unsupported("GrabPreColorCorrectedFrame");
    }

    bool IsHammerRunning() const override
    {
        return false; // 当前没有对应的活动会话。 / No corresponding active session exists.
    }

    void ExecuteClientCmd(const char *szCmdString) override
    {
        Queue(BlueClientCommandKind::LocalTrusted, szCmdString);
        Pump();
    }

    bool MapHasHDRLighting(void) override
    {
        Unsupported("MapHasHDRLighting");
    }

    int GetAppID() override
    {
        return int(ConnectionState().appId);
    }

    Vector GetLightForPointFast(const Vector &pos, bool bClamp) override
    {
        return GetLightForPoint(pos,bClamp);
    }

    void ClientCmd_Unrestricted(const char *szCmdString) override
    {
        Queue(BlueClientCommandKind::LocalTrusted, szCmdString);
    }

    void SetRestrictServerCommands(bool bRestrict) override
    {
        Need(API().Options(session, BlueClientRestrictServer, bRestrict ? BlueClientRestrictServer : 0),
             "Change server-command restriction");
    }

    void SetRestrictClientCommands(bool bRestrict) override
    {
        Need(API().Options(session, BlueClientRestrictClient, bRestrict ? BlueClientRestrictClient : 0),
             "Change client-command restriction");
    }

    void SetOverlayBindProxy(int iOverlayID, void *pBindProxy) override
    {
        Unsupported("SetOverlayBindProxy");
    }

    bool CopyFrameBufferToMaterial(const char *pMaterialName) override
    {
        Unsupported("CopyFrameBufferToMaterial");
    }

    void ChangeTeam(const char *pTeamName) override
    {
        Unsupported("ChangeTeam");
    }

    void ReadConfiguration(const bool readDefault) override
    {
        Unsupported("ReadConfiguration");
    }

    void SetAchievementMgr(IAchievementMgr *pAchievementMgr) override
    {
        achievement = pAchievementMgr; // SDK 回调对象只保留在 Bridge。 / SDK callbacks stay in Bridge.
    }

    IAchievementMgr *GetAchievementMgr() override
    {
        return achievement;
    }

    bool MapLoadFailed(void) override
    {
        return (ConnectionState().flags & BlueClientMapFailed) != 0;
    }

    void SetMapLoadFailed(bool bState) override
    {
        Need(API().Options(session, BlueClientMapFailed, bState ? BlueClientMapFailed : 0),
             "Record actual map failure");
    }

    bool IsLowViolence() override
    {
        const auto* server=BlueBridge_GetConfiguredEngineServer();
        return server ? const_cast<BlueSource::EngineServerBase*>(server)->IsLowViolence() : CommandLine()->FindParm("-lv")!=0;
    }

    const char *GetMostRecentSaveGame(void) override
    {
        return Text(BlueClientText::RecentSave);
    }

    void SetMostRecentSaveGame(const char *lpszFilename) override
    {
        Need(API().SetText(session, BlueClientText::RecentSave, lpszFilename ? lpszFilename : ""),
             "Record recent save metadata");
    }

    void StartXboxExitingProcess() override
    {
        Unsupported("StartXboxExitingProcess");
    }

    bool IsSaveInProgress() override
    {
        return false; // 当前没有对应的活动会话。 / No corresponding active session exists.
    }

    uint OnStorageDeviceAttached(void) override
    {
        Unsupported("OnStorageDeviceAttached");
    }

    void OnStorageDeviceDetached(void) override
    {
        Unsupported("OnStorageDeviceDetached");
    }

    void ResetDemoInterpolation(void) override
    {
        Unsupported("ResetDemoInterpolation");
    }

    void SetGamestatsData(CGamestatsData *pGamestatsData) override
    {
        stats = pGamestatsData;
    }

    CGamestatsData *GetGamestatsData() override
    {
        return stats;
    }

#if defined(USE_SDL)
    void GetMouseDelta(int &x, int &y, bool bIgnoreNextMouseDelta) override
    {
        Unsupported("GetMouseDelta");
    }
#endif

    void ServerCmdKeyValues(KeyValues *pKeyValues) override
    {
        Unsupported("ServerCmdKeyValues");
    }

    bool IsSkippingPlayback(void) override
    {
        return false; // 当前没有对应的活动会话。 / No corresponding active session exists.
    }

    bool IsLoadingDemo(void) override
    {
        return false; // 当前没有对应的活动会话。 / No corresponding active session exists.
    }

    bool IsPlayingDemoALocallyRecordedDemo() override
    {
        return false; // 当前没有对应的活动会话。 / No corresponding active session exists.
    }

    const char *Key_LookupBindingExact(const char *pBinding) override
    {
        return KeyForBinding(pBinding, true);
    }

    void AddPhonemeFile(const char *pszPhonemeFile) override
    {
        Unsupported("AddPhonemeFile");
    }

    float GetPausedExpireTime(void) override
    {
        Unsupported("GetPausedExpireTime");
    }

    bool StartDemoRecording(const char *pszFilename, const char *pszFolder) override
    {
        Unsupported("StartDemoRecording");
    }

    void StopDemoRecording(void) override
    {
        Unsupported("StopDemoRecording");
    }

    void TakeScreenshot(const char *pszFilename, const char *pszFolder) override
    {
        Unsupported("TakeScreenshot");
    }

    uint GetProtocolVersion() override
    {
        Unsupported("GetProtocolVersion");
    }

    bool IsWindowedMode() override
    {
        return State().windowed != 0;
    }

    void FlashWindow() override
    {
        Unsupported("FlashWindow");
    }

    int GetClientVersion() const override
    {
        return int(std::strtoul(BLUE_ENGINE_VERSION_BUILD, nullptr, 10));
    }

    bool IsActiveApp() override
    {
        return State().active != 0;
    }

    void DisconnectInternal() override
    {
        Unsupported("DisconnectInternal");
    }

    int GetInstancesRunningCount() override
    {
        Unsupported("GetInstancesRunningCount");
    }

    void SetRichPresenceConnect(const char *pszOverride) override
    {
        Need(API().SetText(session, BlueClientText::Presence, pszOverride ? pszOverride : ""),
             "Store rich-presence connect metadata");
    }
};
static_assert(!std::is_abstract_v<EngineClient>,
              "Every client SDK slot must have an exact typed implementation.");
EngineClient provider;
} // namespace
// These adapters only route SDK calls to the native host/root/input services.
namespace
{
class EngineVGui final : public IEngineVGui
{
  public:
    vgui::VPANEL GetPanel(VGuiPanel_t type) override
    {
        return BlueBridge_GetEngineVGUIRoot(uint32_t(type));
    }
    bool IsGameUIVisible() override
    {
        return (ConnectionState().flags & BlueClientUIVisible) != 0;
    }
    bool GetWorkshopMap(uint32, WorkshopMapDesc_t *) override
    {
        return false;
    } // 尚未挂载 Workshop 提供者。 / No Workshop provider is mounted.
} engineVGui;
class GameUIFuncs final : public IGameUIFuncs
{
  public:
    bool IsKeyDown(const char *name, bool &down) override
    {
        const auto key = BlueSourceInput::Parse(name);
        auto *input = BlueBridge_GetInputSystem();
        down = input && key != BUTTON_CODE_INVALID && input->IsButtonDown(key);
        return key != BUTTON_CODE_INVALID && input;
    }
    const char *GetBindingForButtonCode(ButtonCode_t code) override
    {
        return Binding(code);
    }
    ButtonCode_t GetButtonCodeForBind(const char *bind) override
    {
        uint32_t key = UINT32_MAX;
        auto r = API().KeyForBinding(session, bind, &key);
        if (r == R::NotReady)
            return BUTTON_CODE_INVALID;
        Need(r, "Resolve actual key binding");
        return BlueSourceInput::Source(key);
    }
    void GetVideoModes(vmode_s **output, int *count) override
    {
        if (!output || !count)
            throw std::invalid_argument("Missing mode outputs.");
        VideoModes(*count, *output);
    }
    void SetFriendsID(uint, const char *) override
    {
        Unsupported("Platform profile publication");
    }
    void GetDesktopResolution(int &w, int &h) override
    {
        auto s = State();
        w = s.desktopWidth;
        h = s.desktopHeight;
    }
    bool IsConnectedToVACSecureServer() override
    {
        return false;
    } // 本地宿主未提供 VAC 会话。 / No VAC session exists in the local host.
} gameUIFuncs;
} // namespace

IVEngineClient *BlueBridge_GetEngineClient()
{
    return session ? &provider : nullptr;
}
void BlueBridge_PumpClientHost()
{
    if (session)
        Pump();
}
bool BlueBridge_InitializeEngineClient()
{
    if (session)
        return true;
    try
    {
        const auto *content = BlueBridge_GetConfiguredServerContent();
        if (!content)
            return false;
        auto folder = content->GetDiscovery().gameDirectory.u8string();
        std::string game(reinterpret_cast<const char *>(folder.data()), folder.size());
        uint32_t appId = 0;

        // 启动元数据读取已选定的文件，不把挂载的另一个游戏配置当成本游戏。
        // Read selected startup metadata rather than another mounted game's configuration.
        const auto selectedInfo = content->GetDiscovery().gameInfoPath.u8string();
        const std::string selectedPath(reinterpret_cast<const char*>(selectedInfo.data()), selectedInfo.size());
        CUtlBuffer selectedBytes;
        auto* files = BlueBridge_GetFileSystem();
        if (files && files->ReadFile(selectedPath.c_str(), nullptr, selectedBytes))
        {
            struct DeleteKV
            {
                void operator()(KeyValues *kv) const
                {
                    if (kv)
                        kv->deleteThis();
                }
            };
            std::unique_ptr<KeyValues, DeleteKV> kv(new KeyValues("GameInfo"));
            const auto* begin = static_cast<const char*>(selectedBytes.Base());
            std::string text(begin ? begin : "", size_t(selectedBytes.TellPut()));
            if (kv->LoadFromBuffer("gameinfo.txt", text.c_str()))
                appId = uint32_t(kv->GetInt("FileSystem/SteamAppId", 0));
        }
        const char *language = CommandLine()->ParmValue("-language", static_cast<const char *>(nullptr));
        BlueClientDescription description{sizeof(description), BlueBridge_GetGameHost(), game.c_str(),
                                          language, appId};
        Need(API().Create(&description, &session), "Create actual Blue client host");
        BlueBridge_ConfigureVideoSettings(BlueBridge_GetConfiguredServerContent()->GetDiscovery().gameDirectory);
        if (BlueBridge_RegisterSourceTestInterface(VENGINE_CLIENT_INTERFACE_VERSION,
                                                   static_cast<IVEngineClient *>(&provider)) != 1u)
            throw std::runtime_error("Cannot register VEngineClient014.");
        if (BlueBridge_RegisterSourceTestInterface(VENGINE_CLIENT_INTERFACE_VERSION_13,
                                                   static_cast<IVEngineClient013 *>(&provider)) != 1u)
        {
            BlueBridge_UnregisterSourceTestInterface(VENGINE_CLIENT_INTERFACE_VERSION, &provider);
            throw std::runtime_error("Cannot register compatible client prefix.");
        }
        if (BlueBridge_RegisterSourceTestInterface(VENGINE_VGUI_VERSION,
                                                   static_cast<IEngineVGui *>(&engineVGui)) != 1u ||
            BlueBridge_RegisterSourceTestInterface(VENGINE_GAMEUIFUNCS_VERSION,
                                                   static_cast<IGameUIFuncs *>(&gameUIFuncs)) != 1u)
            throw std::runtime_error("Cannot register real Engine VGUI/GameUI functions.");
        return true;
    }
    catch (const std::exception &e)
    {
        BlueTier0Binding::Get().WriteText(BlueTier0LogLevel::Error, "EngineClient init", e.what());
        BlueBridge_UnregisterSourceTestInterface(VENGINE_VGUI_VERSION, &engineVGui);
        BlueBridge_UnregisterSourceTestInterface(VENGINE_GAMEUIFUNCS_VERSION, &gameUIFuncs);
        BlueBridge_UnregisterSourceTestInterface(VENGINE_CLIENT_INTERFACE_VERSION, &provider);
        BlueBridge_UnregisterSourceTestInterface(VENGINE_CLIENT_INTERFACE_VERSION_13,
                                                 static_cast<IVEngineClient013 *>(&provider));
        if (session)
        {
            API().Destroy(session);
            session = 0;
        }
        return false;
    }
}
void BlueBridge_ShutdownEngineClient()
{
    if (!session)
        return;
    BlueBridge_UnregisterSourceTestInterface(VENGINE_VGUI_VERSION, static_cast<IEngineVGui *>(&engineVGui));
    BlueBridge_UnregisterSourceTestInterface(VENGINE_GAMEUIFUNCS_VERSION,
                                             static_cast<IGameUIFuncs *>(&gameUIFuncs));
    BlueBridge_UnregisterSourceTestInterface(VENGINE_CLIENT_INTERFACE_VERSION,
                                             static_cast<IVEngineClient *>(&provider));
    BlueBridge_UnregisterSourceTestInterface(VENGINE_CLIENT_INTERFACE_VERSION_13,
                                             static_cast<IVEngineClient013 *>(&provider));
    Need(API().Destroy(session), "Destroy native client host");
    clientConfigLoaded = false;
    session = 0;
    textShadows.clear();
    bindingShadows.clear();
    modes.clear();
    achievement = nullptr;
    stats = nullptr;
}

// Native handle shared only between Bridge adapters.
BlueClientHost BlueBridge_GetNativeClientHost() { return session; }
void BlueBridge_RefreshClientUIPause(){RefreshUIPause();}

// 在真实 Client 注册归档变量之后、菜单创建之前恢复配置。
// Restore after actual Client Cvars exist, before menu controls are created.
void BlueBridge_LoadClientConfiguration() { LoadClientConfig(); }
void BlueBridge_SaveClientConfiguration() { WriteClientConfig(); }

// 启动阶段使用真实的原生载入状态；不把 DLL 初始化伪装成已进入关卡。
// Publish actual startup loading without pretending that a level is active.
void BlueBridge_SetStartupLoading(bool loading)
{
    const uint32_t mask = loading ? BlueClientLoading | BlueClientUIVisible : BlueClientLoading;
    Need(API().Options(session, mask, loading ? mask : 0), "Set startup loading state");
}
