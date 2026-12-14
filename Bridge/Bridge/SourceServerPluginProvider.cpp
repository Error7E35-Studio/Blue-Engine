// Copyright (c) 2026 Error7E35 Studio (Blue Engine contributions).
// See the repository LICENSE.txt for Blue Engine licensing terms.

#ifdef UNICODE
#undef UNICODE
#endif
#ifdef _UNICODE
#undef _UNICODE
#endif
#define COMPILER_MSVC 1
#define COMPILER_MSVC64 1
#define PLATFORM_64BITS 1
#include "../../Blue Engine Core/Engine/BlueServerExtensionAPI.h"
#include "BlueBridgeServiceAPI.h"
#include "BridgeExport.h"
#include "SourceEngineServerBase.h"
#include "SourceScreenNotice.h"
#include "tier1/KeyValues.h"
#include <array>
#include <memory>
#include <type_traits>
#include <unordered_map>
extern "C" BLUE_BRIDGE_API uint32_t __cdecl BlueBridge_RegisterSourceTestInterface(const char *, void *);
void BlueBridge_UnregisterSourceTestInterface(const char *, void *);
BlueSource::EngineServerBase *BlueBridge_GetConfiguredEngineServer();
namespace
{
using R = BlueEntityResult;
const BlueServerExtensionAPI &Extensions()
{
    return BlueWorldServiceBinding::Acquire<BlueServerExtensionAPI>("BlueEngine_GetServerExtensionAPI", 1);
}
void Need(R r, const char *operation)
{
    if (r != R::Ok)
        throw std::runtime_error(std::string(operation) + ": Engine status=" + std::to_string(uint32_t(r)));
}
void PluginLog(const char *text)
{
    BlueTier0Binding::Get().WriteText(BlueTier0LogLevel::Warning, "ServerPluginHelpers", text);
}
template <size_t N> void Copy(char (&out)[N], const char *input)
{
    if (!input)
        input = "";
    size_t n = strlen(input);
    if (n >= N)
        throw std::runtime_error("Plugin dialog text exceeds supported capacity.");
    memcpy(out, input, n + 1);
}
struct Plugin
{
    BluePluginOwner owner = 0;
    IServerPluginCallbacks *callbacks = nullptr;
    HMODULE module = nullptr;
    ~Plugin()
    {
        if (module)
            FreeLibrary(module);
    }
};
class PluginHelpers final : public IServerPluginHelpers
{
    BlueServerExtensions context = 0;
    bool accepting = true;
    std::unordered_map<uint64_t, std::shared_ptr<Plugin>> plugins;
    std::unordered_map<IServerPluginCallbacks *, uint64_t> pointers;
    BlueSource::EngineServerBase &Server()
    {
        auto *p = BlueBridge_GetConfiguredEngineServer();
        if (!p)
            throw std::runtime_error("Plugin helper has no server host.");
        return *p;
    }

  public:
    PluginHelpers()
    {
        Need(Extensions().Create(BlueBridge_GetGameHost(), &context), "Create native server extension state");
    }
    ~PluginHelpers()
    {
        if (context)
            Extensions().Destroy(context);
    }
    BlueServerExtensions Context() const
    {
        return context;
    }
    bool Player(edict_t *entity, BlueHostClientInfo &output)
    {
        auto &edicts = Server().Entities();
        int index = edicts.IndexOf(entity);
        if (index < 1 || index > edicts.MaxClients() || !entity || entity->IsFree() || !entity->GetUnknown())
            return false;
        output = {};
        output.size = sizeof(output);
        return BlueGameHostBinding::Get().ReadClient(BlueBridge_GetGameHost(), uint32_t(index - 1),
                                                     &output) == R::Ok &&
               (output.flags & BLUE_HOST_CLIENT_LOCAL) && !(output.flags & BLUE_HOST_CLIENT_FAKE);
    }
    uint64_t Register(IServerPluginCallbacks *callback, HMODULE module)
    {
        if (!accepting || !callback || !module)
            return 0;
        auto old = pointers.find(callback);
        if (old != pointers.end())
            return old->second;
        HMODULE retained = nullptr;
        if (!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS, reinterpret_cast<LPCWSTR>(module),
                                &retained))
            return 0;
        auto pending = std::make_shared<Plugin>();
        pending->callbacks = callback;
        pending->module = retained;
        Need(Extensions().Register(context, &pending->owner), "Register native plugin owner");
        auto token = pending->owner;
        try
        {
            plugins.emplace(token, pending);
            pointers.emplace(callback, token);
        }
        catch (...)
        {
            plugins.erase(token);
            Extensions().Unregister(context, token);
            throw;
        }
        return token;
    }
    bool Unregister(uint64_t owner)
    {
        auto it = plugins.find(owner);
        if (it == plugins.end())
            return false;
        auto r = Extensions().Unregister(context, owner);
        if (r != R::Ok)
            return false;
        pointers.erase(it->second->callbacks);
        plugins.erase(it);
        return true;
    }
    bool Enter(uint64_t owner)
    {
        return accepting && Extensions().Enter(context, owner) == R::Ok;
    }
    bool Leave(uint64_t owner)
    {
        return Extensions().Leave(context, owner) == R::Ok;
    }
    void PrepareUnload()
    {
        accepting = false;
        Need(Extensions().ResetLevel(context), "Cancel plugin queries before DLL unload");
    }
    void ResetLevel()
    {
        Need(Extensions().ResetLevel(context), "Clear level plugin requests");
    }
    void CreateMessage(edict_t *entity, DIALOG_TYPE type, KeyValues *data,
                       IServerPluginCallbacks *plugin) override
    {
        if (!accepting || !data)
            return;
        BlueHostClientInfo client{};
        if (!Player(entity, client))
        {
            PluginLog("CreateMessage requires an actual connected local client.");
            return;
        }
        uint64_t owner = 0;
        if (plugin)
        {
            auto found = pointers.find(plugin);
            if (found == pointers.end())
            {
                PluginLog("Register the plugin and its module before creating a dialog.");
                return;
            }
            owner = found->second;
        }
        BluePluginDialog dialog{};
        dialog.size = sizeof(dialog);
        dialog.type = uint32_t(type);
        dialog.owner = owner;
        dialog.client = client.client;
        dialog.priority = uint32_t((std::max)(0, data->GetInt("level", 0)));
        dialog.seconds = (std::clamp)(data->GetFloat("time", 10), 10.f, 200.f);
        auto color = data->GetColor("color");
        for (int i = 0; i < 4; ++i)
            dialog.color[i] = color[i] / 255.f;
        if (!data->FindKey("color"))
        {
            for (float &component : dialog.color)
                component = 1;
        }
        Copy(dialog.title, data->GetString("title", ""));
        Copy(dialog.message, data->GetString("msg", ""));
        if (type == DIALOG_MENU)
            for (auto *option = data->GetFirstTrueSubKey(); option; option = option->GetNextTrueSubKey())
            {
                if (dialog.optionCount >= 16)
                    throw std::runtime_error("Plugin menu exceeds 16 options.");
                auto &target = dialog.options[dialog.optionCount++];
                Copy(target.label, option->GetString("msg", ""));
                Copy(target.command, option->GetString("command", ""));
            }
        auto r = Extensions().PostDialog(context, &dialog);
        if (r == R::NotReady)
        {
            PluginLog("A higher-priority unexpired plugin dialog is active.");
            return;
        }
        Need(r, "Queue native plugin dialog");
        BluePluginDialog committed{};
        committed.size = sizeof(committed);
        Need(Extensions().ReadDialog(context, client.client, &committed), "Read committed plugin dialog");
        if (type == DIALOG_MSG)
        {
            std::string text = std::string(dialog.title) +
                               (dialog.title[0] && dialog.message[0] ? "\n" : "") + dialog.message;
            if (text.size() > 2047)
            {
                PluginLog("Dialog retained for VGUI: combined text exceeds the temporary notice capacity.");
                return;
            }
            BlueScreenNotice notice{};
            notice.size = sizeof(notice);
            notice.line = 900 + client.slot;
            notice.seconds = dialog.seconds;
            notice.text = text.c_str();
            for (int i = 0; i < 3; ++i)
                notice.color[i] = dialog.color[i];
            Need(BlueSource::ScreenNoticeAPI().Post(&notice), "Display local plugin message");
            Need(Extensions().MarkDisplayed(context, client.client, committed.serial),
                 "Mark displayed plugin message");
        }
        else
            PluginLog("Plugin dialog stored in Engine; interactive display awaits the VGUI consumer. No "
                      "displayed acknowledgement was fabricated.");
    }
    void ClientCommand(edict_t *entity, const char *command) override
    {
        if (!accepting || !command)
            return;
        BlueHostClientInfo client{};
        if (!Player(entity, client))
        {
            PluginLog("ClientCommand has no actual local client.");
            return;
        }
        Server().ClientCommand(entity, "%s", command);
    }
    QueryCvarCookie_t StartQueryCvarValue(edict_t *entity, const char *name) override
    {
        if (!accepting)
            return InvalidQueryCvarCookie;
        uint64_t owner = 0;
        Need(Extensions().Current(context, &owner), "Read plugin callback context");
        if (!owner)
        {
            PluginLog("StartQueryCvarValue requires a registered active plugin callback context.");
            return InvalidQueryCvarCookie;
        }
        return Server().Messages().QueryValue(entity, name, true);
    }
    bool Bind(int32_t cookie, edict_t *entity)
    {
        if (!accepting)
            return false;
        BlueHostClientInfo client{};
        uint64_t owner = 0;
        if (!Player(entity, client))
            return false;
        if (Extensions().Current(context, &owner) != R::Ok || !owner)
            return false;
        return Extensions().BindQuery(context, cookie, client.client, owner) == R::Ok;
    }
    int Reply(int32_t cookie, edict_t *entity, EQueryCvarValueStatus status, const char *name,
              const char *value, bool invoke)
    {
        BlueHostClientInfo client{};
        if (!Player(entity, client))
            return false;
        return Dispatch(cookie, client.client, entity, status, name, value, invoke);
    }
    int Dispatch(int32_t cookie, BlueHostClient client, edict_t *entity, EQueryCvarValueStatus status,
                 const char *name, const char *value, bool invoke)
    {
        uint64_t owner = 0;
        auto r = Extensions().TakeQuery(context, cookie, client, &owner);
        if (r == R::NotReady)
            return false;
        if (r != R::Ok || !owner)
            return -1;
        auto it = plugins.find(owner);
        if (it == plugins.end())
            return -1;
        auto held = it->second;
        if (!invoke)
            return 1;
        if (!accepting)
            return -1;
        Need(Extensions().Enter(context, owner), "Enter plugin query callback");
        struct LeaveGuard
        {
            uint64_t context, owner;
            ~LeaveGuard()
            {
                Extensions().Leave(context, owner);
            }
        } guard{context, owner};
        try
        {
            held->callbacks->OnQueryCvarValueFinished(cookie, entity, status, name, value);
        }
        catch (const std::exception &error)
        {
            PluginLog(error.what());
            return -1;
        }
        catch (...)
        {
            PluginLog("Plugin Cvar callback threw; packet recorded as failed.");
            return -1;
        }
        return 1;
    }
};
static_assert(!std::is_abstract_v<PluginHelpers>);
std::unique_ptr<PluginHelpers> provider;
} // namespace
bool BlueBridge_InitializeServerPluginHelpers()
{
    if (provider)
        return true;
    try
    {
        auto engine = GetModuleHandleW(L"Engine.dll");
        auto query = engine ? reinterpret_cast<BlueServerExtensionGetAPIFn>(
                                  GetProcAddress(engine, "BlueEngine_GetServerExtensionAPI"))
                            : nullptr;
        if (!query || !query(1, sizeof(BlueServerExtensionAPI)))
            throw std::runtime_error("Rebuild Engine.dll: server extension API is missing.");
        auto pending = std::make_unique<PluginHelpers>();
        if (!BlueBridge_RegisterSourceTestInterface(INTERFACEVERSION_ISERVERPLUGINHELPERS, pending.get()))
            return false;
        provider = std::move(pending);
        BlueTier0Binding::Get().WriteText(
            BlueTier0LogLevel::Info, "ServerPluginHelpers",
            "ISERVERPLUGINHELPERS001 registered; native owner/query/dialog state connected.");
        return true;
    }
    catch (const std::exception &e)
    {
        PluginLog(e.what());
        return false;
    }
}
void BlueBridge_PrepareServerPluginUnload()
{
    if (provider)
        provider->PrepareUnload();
}
void BlueBridge_ShutdownServerPluginHelpers()
{
    if (provider)
    {
        uint64_t owner = 0;
        Need(Extensions().Current(provider->Context(), &owner), "Check plugin callback shutdown state");
        if (owner)
            throw std::runtime_error("Cannot destroy the plugin provider inside an active SDK callback.");
        BlueBridge_UnregisterSourceTestInterface(INTERFACEVERSION_ISERVERPLUGINHELPERS, provider.get());
        provider.reset();
    }
}
bool BlueBridge_BindPluginCvarQuery(int32_t cookie, edict_t *entity)
{
    return provider && provider->Bind(cookie, entity);
}
int BlueBridge_DispatchPluginCvarReply(int32_t cookie, edict_t *entity, EQueryCvarValueStatus status,
                                       const char *name, const char *value)
{
    return provider ? provider->Reply(cookie, entity, status, name, value, true) : 0;
}
void BlueBridge_CancelPluginCvarQuery(int32_t cookie, edict_t *entity)
{
    if (provider)
        provider->Reply(cookie, entity, eQueryCvarValueStatus_CvarNotFound, "", "", false);
}
void BlueBridge_ResetPluginLevel()
{
    if (provider)
        provider->ResetLevel();
}
// 插件加载器必须在执行 SDK 插件回调前进入上下文，并在卸载对象前注销。
// Loader contract: enter/leave around SDK callbacks, unregister before destroying the plugin object.
extern "C" BLUE_BRIDGE_API uint64_t __cdecl BlueBridge_RegisterServerPlugin(void *callbacks, void *module)
{
    return provider ? provider->Register(static_cast<IServerPluginCallbacks *>(callbacks),
                                         static_cast<HMODULE>(module))
                    : 0;
}
extern "C" BLUE_BRIDGE_API uint32_t __cdecl BlueBridge_UnregisterServerPlugin(uint64_t owner)
{
    return provider && provider->Unregister(owner);
}
extern "C" BLUE_BRIDGE_API uint32_t __cdecl BlueBridge_EnterServerPlugin(uint64_t owner)
{
    return provider && provider->Enter(owner);
}
extern "C" BLUE_BRIDGE_API uint32_t __cdecl BlueBridge_LeaveServerPlugin(uint64_t owner)
{
    return provider && provider->Leave(owner);
}
extern "C" BLUE_BRIDGE_API uint64_t __cdecl BlueBridge_GetServerExtensionContext()
{
    return provider ? provider->Context() : 0;
}
