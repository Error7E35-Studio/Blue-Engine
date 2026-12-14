// Copyright (c) 2026 Error7E35 Studio
// See the repository LICENSE.txt for Blue Engine licensing terms.

// Blue 拥有客户端状态、按键绑定、命令队列与窗口查询；不接收任何 Source 对象。
// Blue owns client state, bindings, command queues and window queries; no Source objects enter this file.
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include "BlueClientHostAPI.h"
#include "BlueClientConnectionAPI.h"
#include "BluePlatformInputAPI.h"
#include "BlueEngineAPI.h"
#include "CameraSystem.h"
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstring>
#include <deque>
#include <map>
#include <memory>
#include <set>
#include <string>
#include <thread>
#include <tuple>
#include <vector>
#include <bx/math.h>

extern "C" const BlueGameHostAPI *__cdecl BlueEngine_GetGameHostAPI(uint32_t, uint32_t);
extern "C" const BluePlatformInputAPI *__cdecl BlueEngine_GetPlatformInputAPI(uint32_t, uint32_t);
namespace
{
using R = BlueEntityResult;
const BlueGameHostAPI &Host()
{
    return *BlueEngine_GetGameHostAPI(1, sizeof(BlueGameHostAPI));
}
const BluePlatformInputAPI &Input()
{
    return *BlueEngine_GetPlatformInputAPI(1, sizeof(BluePlatformInputAPI));
}
struct Command
{
    BlueClientCommandKind kind;
    std::string text;
};
struct Session
{
    BlueGameHost host = 0;
    std::thread::id owner = std::this_thread::get_id();
    std::chrono::steady_clock::time_point start = std::chrono::steady_clock::now();
    uint32_t flags = BlueClientRestrictServer | BlueClientRestrictClient, appId = 0;
    std::string game, language, level, recent, presence;
    std::map<uint32_t, std::string> bindings;
    std::deque<Command> commands;
    bool pumping = false, trapping = false, hasInputAngles = false;
    float inputAngles[3]{};
    uint32_t trapKey = UINT32_MAX;
    uint8_t lastKeys[256]{};
};
std::map<BlueClientHost, std::unique_ptr<Session>> sessions;
BlueClientHost nextId = 1;
// 该服务在宿主线程创建、使用、销毁。回调可以重入，但不能销毁当前泵。
// Create/use/destroy this service on the host thread. Callbacks may reenter but cannot destroy the active
// pump.
const std::thread::id processOwner = std::this_thread::get_id();
template <class F> R Use(BlueClientHost id, F fn)
{
    if (std::this_thread::get_id() != processOwner)
        return R::WrongThread;
    const auto it = sessions.find(id);
    if (it == sessions.end())
        return R::InvalidHandle;
    try
    {
        return fn(*it->second);
    }
    catch (const std::bad_alloc &)
    {
        return R::AllocationFailed;
    }
    catch (...)
    {
        return R::InternalError;
    }
}
R Copy(const std::string &value, char *output, uint32_t capacity, uint32_t *count)
{
    if (!count || (!output && capacity))
        return R::InvalidArgument;
    *count = uint32_t(value.size() + 1);
    if (capacity < *count)
        return R::BufferTooSmall;
    std::memcpy(output, value.c_str(), *count);
    return R::Ok;
}
std::string *TextField(Session &s, BlueClientText field)
{
    switch (field)
    {
    case BlueClientText::GameDirectory:
        return &s.game;
    case BlueClientText::Language:
        return &s.language;
    case BlueClientText::Level:
        return &s.level;
    case BlueClientText::RecentSave:
        return &s.recent;
    case BlueClientText::Presence:
        return &s.presence;
    default:
        return nullptr;
    }
}
R __cdecl Create(const BlueClientDescription *input, BlueClientHost *output)
{
    if (std::this_thread::get_id() != processOwner)
        return R::WrongThread;
    if (!input || input->size != sizeof(*input) || !output || !input->gameDirectory ||
        !*input->gameDirectory || !nextId)
        return R::InvalidArgument;
    BlueGameHostInfo host{};
    host.size = sizeof(host);
    auto status = Host().ReadHost(input->host, &host);
    if (status != R::Ok)
        return status;
    try
    {
        auto s = std::make_unique<Session>();
        s->host = input->host;
        s->appId = input->appId;
        s->game = input->gameDirectory;
        if (s->game.size() > 32767)
            return R::InvalidArgument;
        const auto uiLanguage = GetUserDefaultUILanguage();
        const auto dialect = SUBLANGID(uiLanguage);
        const bool traditional = dialect == SUBLANG_CHINESE_TRADITIONAL ||
                                 dialect == SUBLANG_CHINESE_HONGKONG || dialect == SUBLANG_CHINESE_MACAU;
        s->language = input->language && *input->language         ? input->language
                      : PRIMARYLANGID(uiLanguage) == LANG_CHINESE ? (traditional ? "tchinese" : "schinese")
                                                                  : "english";
        if (s->language.size() > 63)
            return R::InvalidArgument;
        const auto id = nextId++;
        sessions.emplace(id, std::move(s));
        *output = id;
        return R::Ok;
    }
    catch (...)
    {
        return R::AllocationFailed;
    }
}
R __cdecl Destroy(BlueClientHost id)
{
    return Use(id, [&](Session &s) {
        if (s.pumping)
            return R::NotReady;
        sessions.erase(id);
        return R::Ok;
    });
}
R __cdecl CanUseSoloSnapshot(BlueGameHost host,BlueHostClient local,uint32_t* output){
    if(!output)return R::InvalidArgument;*output=0;
    BlueGameHostInfo state{};state.size=sizeof(state);auto result=Host().ReadHost(host,&state);
    if(result!=R::Ok)return result;bool present=false;
    for(uint32_t slot=0;slot<state.maxClients;++slot){
        BlueHostClientInfo client{};client.size=sizeof(client);result=Host().ReadClient(host,slot,&client);
        if(result==R::NotReady)continue;if(result!=R::Ok)return result;
        if(client.client==local){if(client.flags&BLUE_HOST_CLIENT_FAKE)return R::InvalidArgument;if(!(client.flags&BLUE_HOST_CLIENT_LOCAL))return R::Ok;present=true;}
        else if(!(client.flags&BLUE_HOST_CLIENT_FAKE))return R::Ok;
    }
    if(!present)return R::InvalidHandle;*output=1;return R::Ok;
}
R __cdecl ReadConnection(BlueClientHost id,BlueClientConnectionState* output)
{
    return Use(id,[&](Session& s){
        if(!output || output->size!=sizeof(*output))return R::InvalidArgument;
        BlueGameHostInfo host{};host.size=sizeof(host);auto result=Host().ReadHost(s.host,&host);
        if(result!=R::Ok)return result;
        BlueClientConnectionState state{};state.size=sizeof(state);state.flags=s.flags;
        state.maxClients=host.maxClients;state.appId=s.appId;
        for(uint32_t slot=0;slot<host.maxClients;++slot){
            BlueHostClientInfo client{};client.size=sizeof(client);result=Host().ReadClient(s.host,slot,&client);
            if(result==R::NotReady)continue;if(result!=R::Ok)return result;
            if((client.flags&BLUE_HOST_CLIENT_LOCAL)&&!(client.flags&BLUE_HOST_CLIENT_FAKE)){
                state.connected=1;state.localPlayer=slot+1;break;
            }
        }
        state.inGame=state.connected&&!s.level.empty();
        if(!state.inGame || !s.hasInputAngles){const auto& camera=CameraSystem::GetCamera();state.angles[0]=camera.pitch;state.angles[1]=camera.yaw;state.angles[2]=camera.roll;}
        else std::copy_n(s.inputAngles,3,state.angles);
        *output=state;return R::Ok;
    });
}
R __cdecl Read(BlueClientHost id, BlueClientStatus *output)
{
    return Use(id, [&](Session &s) {
        if (!output || output->size != sizeof(*output))
            return R::InvalidArgument;
        BlueGameHostInfo info{};
        info.size = sizeof(info);
        auto status = Host().ReadHost(s.host, &info);
        if (status != R::Ok)
            return status;
        BlueClientStatus result{};
        result.size = sizeof(result);
        result.flags = s.flags;
        result.maxClients = info.maxClients;
        result.appId = s.appId;
        for (uint32_t slot = 0; slot < info.maxClients; ++slot)
        {
            BlueHostClientInfo client{};
            client.size = sizeof(client);
            status = Host().ReadClient(s.host, slot, &client);
            if (status == R::NotReady)
                continue;
            if (status != R::Ok)
                return status;
            if ((client.flags & BLUE_HOST_CLIENT_LOCAL) && !(client.flags & BLUE_HOST_CLIENT_FAKE))
            {
                result.connected = 1;
                result.localPlayer = slot + 1;
                break;
            }
        }
        // 真实连接和已提交关卡状态必须同时存在，不能因 Init 被调用就假装进了游戏。
        // Init alone never implies a connection or an active game level.
        result.inGame = result.connected && !s.level.empty();
        HWND window = static_cast<HWND>(Input().HostWindow());
        RECT rect{};
        if (window && GetClientRect(window, &rect))
        {
            result.width = rect.right;
            result.height = rect.bottom;
            result.active = GetForegroundWindow() == window;
            const auto style = GetWindowLongPtrW(window, GWL_STYLE);
            result.windowed = (style & WS_OVERLAPPEDWINDOW) != 0;
        }
        result.desktopWidth = GetSystemMetrics(SM_CXSCREEN);
        result.desktopHeight = GetSystemMetrics(SM_CYSCREEN);
        result.seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - s.start).count();
        const auto &camera = CameraSystem::GetCamera();
        // 游戏输入角度与带后坐力/观察者偏移的渲染相机分开保存。
        // Keep control angles separate from the rendered camera's recoil/observer offsets.
        if (!result.inGame || !s.hasInputAngles)
        {
            result.angles[0] = camera.pitch;
            result.angles[1] = camera.yaw;
            result.angles[2] = camera.roll;
        }
        else std::copy_n(s.inputAngles, 3, result.angles);
        *output = result;
        return R::Ok;
    });
}
R __cdecl ReadText(BlueClientHost id, BlueClientText field, char *output, uint32_t capacity, uint32_t *count)
{
    return Use(id, [&](Session &s) {
        const auto *value = TextField(s, field);
        return value ? Copy(*value, output, capacity, count) : R::InvalidArgument;
    });
}
R __cdecl SetText(BlueClientHost id, BlueClientText field, const char *value)
{
    return Use(id, [&](Session &s) {
        auto *out = TextField(s, field);
        if (!out || !value || strlen(value) > 32767)
            return R::InvalidArgument;
        *out = value;
        return R::Ok;
    });
}
R __cdecl Options(BlueClientHost id, uint32_t mask, uint32_t value)
{
    return Use(id, [&](Session &s) {
        constexpr uint32_t all = BlueClientConsole | BlueClientLoading | BlueClientMapFailed |
                                 BlueClientRestrictServer | BlueClientRestrictClient | BlueClientPaused |
                                 BlueClientUIVisible | BlueClientGameplayUI;
        if ((mask | value) & ~all)
            return R::InvalidArgument;
        s.flags = (s.flags & ~mask) | (value & mask);
        return R::Ok;
    });
}
R __cdecl SetAngles(BlueClientHost id, const float *a)
{
    return Use(id, [&](Session &s) {
        if (!a || !std::isfinite(a[0]) || !std::isfinite(a[1]) || !std::isfinite(a[2]))
            return R::InvalidArgument;
        const auto old = CameraSystem::GetCamera();
        BlueCameraData camera{};
        camera.size = sizeof(camera);
        camera.valid = 1;
        camera.origin[0] = old.x;
        camera.origin[1] = old.y;
        camera.origin[2] = old.z;
        for (int i = 0; i < 3; ++i)
        {
            camera.angles[i] = std::remainder(a[i], 360.0f);
            s.inputAngles[i] = camera.angles[i];
        }
        s.hasInputAngles = true;
        camera.fov = old.fov;
        camera.nearZ = old.nearZ;
        camera.farZ = old.farZ;
        auto next = old;
        next.pitch = camera.angles[0];
        next.yaw = camera.angles[1];
        next.roll = camera.angles[2];
        // 同一帧的 GetViewAngles 必须立刻看到刚写入的角度。
        // GetViewAngles must immediately observe angles written during the same frame.
        CameraSystem::SetCamera(next);
        BlueEngine_SetCamera(&camera);
        return R::Ok;
    });
}
R __cdecl Matrices(BlueClientHost id, float *view, float *vp)
{
    return Use(id, [&](Session &) {
        if (!view || !vp || !Input().HostWindow())
            return R::NotReady;
        float projection[16];
        CameraSystem::BuildMatrices(view, projection);
        bx::mtxMul(vp, view, projection);
        return R::Ok;
    });
}
R __cdecl Bind(BlueClientHost id, uint32_t key, const char *value)
{
    return Use(id, [&](Session &s) {
        if (key >= BLUE_PLATFORM_BUTTONS || !value || strlen(value) > 510)
            return R::InvalidArgument;
        if (!*value)
            s.bindings.erase(key);
        else
            s.bindings[key] = value;
        return R::Ok;
    });
}
R __cdecl Binding(BlueClientHost id, uint32_t key, char *output, uint32_t capacity, uint32_t *count)
{
    return Use(id, [&](Session &s) {
        const auto it = s.bindings.find(key);
        return Copy(it == s.bindings.end() ? std::string() : it->second, output, capacity, count);
    });
}
R __cdecl KeyForBinding(BlueClientHost id, const char *value, uint32_t *output)
{
    return Use(id, [&](Session &s) {
        if (!value || !output)
            return R::InvalidArgument;
        for (const auto &[key, binding] : s.bindings)
            if (!_stricmp(value, binding.c_str()))
            {
                *output = key;
                return R::Ok;
            }
        *output = UINT32_MAX;
        return R::NotReady;
    });
}
R __cdecl StartTrap(BlueClientHost id)
{
    return Use(id, [](Session &s) {
        s.trapping = true;
        s.trapKey = UINT32_MAX;
        for (int i = 0; i < 256; ++i)
            s.lastKeys[i] = (GetAsyncKeyState(i) & 0x8000) != 0;
        return R::Ok;
    });
}
R __cdecl CheckTrap(BlueClientHost id, uint32_t *output)
{
    return Use(id, [&](Session &s) {
        if (!output)
            return R::InvalidArgument;
        if (s.trapping)
        {
            for (uint32_t i = 0; i < 256; ++i)
            {
                const bool down = (GetAsyncKeyState(i) & 0x8000) != 0;
                if (down && !s.lastKeys[i] && GetForegroundWindow() == Input().HostWindow())
                {
                    s.trapKey = i;
                    s.trapping = false;
                    break;
                }
                s.lastKeys[i] = uint8_t(down);
            }
        }
        if (s.trapKey == UINT32_MAX)
            return R::NotReady;
        *output = s.trapKey;
        s.trapKey = UINT32_MAX;
        return R::Ok;
    });
}
R __cdecl Queue(BlueClientHost id, BlueClientCommandKind kind, const char *text)
{
    return Use(id, [&](Session &s) {
        if (!text || strlen(text) > 65535 || uint32_t(kind) > 2)
            return R::InvalidArgument;
        std::vector<Command> added;
        std::string part;
        bool quote = false, comment = false;
        for (const char *p = text;; ++p)
        {
            char ch = *p;
            if (comment && ch && ch != '\n' && ch != '\r')
                continue;
            if (!quote && ch == '/' && p[1] == '/')
            {
                comment = true;
                ++p;
                continue;
            }
            if (!ch || (!quote && (ch == ';' || ch == '\n' || ch == '\r')))
            {
                if (!part.empty())
                    added.push_back({kind, std::move(part)});
                part.clear();
                comment = false;
                if (!ch)
                    break;
            }
            else
            {
                if (ch == '"')
                    quote = !quote;
                part += ch;
                if (part.size() > 510)
                    return R::InvalidArgument;
            }
        }
        if (quote || s.commands.size() + added.size() > 4096)
            return R::InvalidArgument;
        const auto original = s.commands.size();
        try
        {
            for (auto &c : added)
                s.commands.push_back(std::move(c));
        }
        catch (...)
        {
            while (s.commands.size() > original)
                s.commands.pop_back();
            throw;
        }
        return R::Ok;
    });
}
R __cdecl Pump(BlueClientHost id, BlueClientCommandFn callback, void *user, uint32_t *executed)
{
    return Use(id, [&](Session &s) {
        if (!callback || !executed)
            return R::InvalidArgument;
        if (s.pumping)
            return R::NotReady;
        s.pumping = true;
        struct Guard
        {
            bool &flag;
            ~Guard()
            {
                flag = false;
            }
        } guard{s.pumping};
        *executed = 0;
        const auto count = (std::min)(s.commands.size(), size_t(256));
        bool failed = false;
        for (size_t i = 0; i < count; ++i)
        {
            auto c = std::move(s.commands.front());
            s.commands.pop_front();
            if (!callback(user, c.kind, c.text.c_str()))
                failed = true;
            ++*executed;
        }
        return failed ? R::NotReady : R::Ok;
    });
}
R __cdecl Modes(BlueClientHost id, BlueClientMode *output, uint32_t capacity, uint32_t *count)
{
    return Use(id, [&](Session &) {
        if (!count || (!output && capacity))
            return R::InvalidArgument;
        std::set<std::tuple<int, int, int, int>> found;
        DEVMODEW m{};
        m.dmSize = sizeof(m);
        for (DWORD i = 0; i < 4096 && EnumDisplaySettingsW(nullptr, i, &m); ++i)
            found.emplace(m.dmPelsWidth, m.dmPelsHeight, m.dmBitsPerPel, m.dmDisplayFrequency);
        *count = uint32_t(found.size());
        if (capacity < *count)
            return R::BufferTooSmall;
        uint32_t n = 0;
        for (const auto &[w, h, bits, hz] : found)
            output[n++] = {w, h, bits, hz};
        return R::Ok;
    });
}
R __cdecl Disconnect(BlueClientHost id)
{
    return Use(id, [](Session &s) {
        BlueGameHostInfo info{};
        info.size = sizeof(info);
        auto r = Host().ReadHost(s.host, &info);
        if (r != R::Ok)
            return r;
        for (uint32_t slot = 0; slot < info.maxClients; ++slot)
        {
            BlueHostClientInfo c{};
            c.size = sizeof(c);
            r = Host().ReadClient(s.host, slot, &c);
            if (r == R::NotReady)
                continue;
            if (r != R::Ok)
                return r;
            if (c.flags & BLUE_HOST_CLIENT_LOCAL)
            {
                r = Host().UnregisterClient(s.host, c.client);
                if (r != R::Ok)
                    return r;
            }
        }
        s.level.clear();
        s.flags &= ~(BlueClientLoading | BlueClientPaused);
        return R::Ok;
    });
}
const BlueClientHostAPI api{sizeof(BlueClientHostAPI),
                            1,
                            Create,
                            Destroy,
                            Read,
                            ReadText,
                            SetText,
                            Options,
                            SetAngles,
                            Matrices,
                            Bind,
                            Binding,
                            KeyForBinding,
                            StartTrap,
                            CheckTrap,
                            Queue,
                            Pump,
                            Modes,
                            Disconnect};
} // namespace
extern "C" __declspec(dllexport)
const BlueClientHostAPI *__cdecl BlueEngine_GetClientHostAPI(uint32_t version, uint32_t size)
{
    return version == 1 && size == sizeof(api) ? &api : nullptr;
}

// 原生窗口输入策略只查看自有会话标志，不接受任何 SDK 对象。
// Native window input policy reads only native session flags, never SDK objects.
bool BlueClientWantsUIInput()
{
    if (std::this_thread::get_id() != processOwner) return false;
    for (const auto& entry : sessions)
        if (entry.second->flags & (BlueClientUIVisible|BlueClientGameplayUI|BlueClientConsole)) return true;
    return false;
}
bool BlueClientIsLoading()
{
    if(std::this_thread::get_id()!=processOwner)return false;
    for(const auto &entry:sessions)if(entry.second->flags&BlueClientLoading)return true;
    return false;
}

extern "C" __declspec(dllexport) const BlueClientConnectionAPI* __cdecl BlueEngine_GetClientConnectionAPI(uint32_t version,uint32_t size){
 static const BlueClientConnectionAPI connection{sizeof(BlueClientConnectionAPI),1,ReadConnection,CanUseSoloSnapshot};
 return version==1 && size==sizeof(connection)?&connection:nullptr;
}
