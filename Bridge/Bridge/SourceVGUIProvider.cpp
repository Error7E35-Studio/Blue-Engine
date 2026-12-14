// Copyright (c) 2026 Error7E35 Studio (Blue Engine contributions).
// See the repository LICENSE.txt for Blue Engine licensing terms.

// Source ABI 仅存在于本转换层；原生 DLL 不包含 SDK，也不接收 SDK 对象。
// The Source ABI exists only in this adapter; native DLLs neither include the SDK nor receive SDK objects.
#ifdef UNICODE
#undef UNICODE
#endif
#ifdef _UNICODE
#undef _UNICODE
#endif
#define COMPILER_MSVC 1
#define COMPILER_MSVC64 1
#define PLATFORM_64BITS 1
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#ifdef SendMessage
#undef SendMessage
#endif
#include "BlueTier0Binding.h"
#include "BlueUIAPI.h"
#include "BlueSourceHUDMeshPacket.h"
#include "BlueUIResourcesAPI.h"
#include "BlueUIPlatformAPI.h"
#include "BlueUIInputAPI.h"
#include "BlueUIHitAPI.h"
#include "SourceGameConsole.h"
#include "icvar.h"
#include "tier1/convar.h"
#include "BlueGraphicsDeviceAPI.h"
#include "SourceGraphicsPreferences.h"
#include "BlueUIBitmapAPI.h"
#include "BlueUISurfaceExtrasAPI.h"
#include "BlueUIFontAPI.h"
#include "BlueUIGlyphAPI.h"
#include "BlueUIAudioAPI.h"
#include "SourceSoundFile.h"
#include "BlueWorldServiceBinding.h"
#include "BridgeExport.h"
#include "SourceInputCodes.h"
#include "SourceAssetLoader.h"
#include "filesystem.h"
#include "cdll_int.h"
#include "tier0/icommandline.h"
#include "vgui/IInputInternal.h"
#include "vgui/ILocalize.h"
#include "vgui/IScheme.h"
#ifdef GetCurrentTime
#undef GetCurrentTime
#endif
#include "vgui/ISystem.h"
#include "vgui/IBorder.h"
#include "vgui/IImage.h"
#include "vgui/Cursor.h"
#ifdef ShellExecute
#undef ShellExecute
#endif
#ifdef GetCurrentTime
#undef GetCurrentTime
#endif
#ifdef PostMessage
#undef PostMessage
#endif
#ifdef GetClassName
#undef GetClassName
#endif
#include "Color.h"
#include "VGuiMatSurface/IMatSystemSurface.h"
#include "tier1/KeyValues.h"
#include "tier1/utlbuffer.h"
#include "vgui/IClientPanel.h"
#include "vgui/IPanel.h"
#include "vgui/IVGui.h"
#include <algorithm>
#include <chrono>
#include <deque>
#include <cmath>
#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <map>
#include <set>
#include <sstream>
#include <type_traits>
#include <memory>
#include <stdexcept>
#include <string>
#include <vector>

extern "C" uint32_t __cdecl BlueBridge_RegisterSourceTestInterface(const char *, void *);
void BlueBridge_UnregisterSourceTestInterface(const char *, void *);
IFileSystem *BlueBridge_GetFileSystem();
const ContentSystem *BlueBridge_GetConfiguredServerContent();
vgui::VPANEL BlueBridge_GetEngineVGUIRoot(uint32_t);
IVEngineClient *BlueBridge_GetEngineClient();
ICvar* BlueBridge_GetCvarInterface();
namespace
{
void UIInputFrame();
void UIPlatformFrame();
void UISetMouseCapture(vgui::VPANEL,bool);
uint32_t __cdecl UIResolveHit(void*,uint32_t,int32_t,int32_t);
void UIInputDeleted(vgui::VPANEL);
namespace UIGraphics { void Clear(); void Frame(); void BeforeMessage(vgui::IClientPanel*, KeyValues*); }
std::wstring UIWide(const char *text)
{
    if (!text || !*text)
        return {};
    const int n = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, text, -1, nullptr, 0);
    if (!n)
        throw std::runtime_error("Invalid UTF-8 UI text.");
    std::wstring output(size_t(n), 0);
    MultiByteToWideChar(CP_UTF8, 0, text, -1, output.data(), n);
    output.pop_back();
    return output;
}
std::string UIUTF8(const wchar_t *text)
{
    if (!text || !*text)
        return {};
    const int n = WideCharToMultiByte(CP_UTF8, 0, text, -1, nullptr, 0, nullptr, nullptr);
    if (!n)
        throw std::runtime_error("Invalid UTF-16 UI text.");
    std::string output(size_t(n), 0);
    WideCharToMultiByte(CP_UTF8, 0, text, -1, output.data(), n, nullptr, nullptr);
    output.pop_back();
    return output;
}
void Need(BlueUIResult result, const char *operation)
{
    if (result != BlueUIResult::Ok)
        throw std::runtime_error(std::string(operation) +
                                 ": Blue UI status=" + std::to_string(uint32_t(result)));
}
[[noreturn]] void Unsupported(const char *operation)
{
    BlueTier0Binding::Get().WriteText(BlueTier0LogLevel::Error, "VGUI", operation);
    throw std::runtime_error(std::string(operation) + ": this UI feature is not implemented.");
}
struct KVDelete
{
    void operator()(KeyValues *p) const
    {
        if (p)
            p->deleteThis();
    }
};
struct Shadow
{
    vgui::IClientPanel *client = nullptr;
    vgui::SurfacePlat *platform = nullptr;
    CUtlVector<vgui::VPANEL> children;
    uint64_t childrenRevision=0;
};
struct Runtime
{
    uint64_t hierarchyRevision=1;
    HMODULE coreModule = nullptr, surfaceModule = nullptr;
    const BlueUICoreAPI *core = nullptr;
    const BlueUILayoutAPI *layout = nullptr;
    const BlueUIPopupAPI *popups = nullptr;
    const BlueUISurfaceAPI *surface = nullptr;
    const BlueUIBitmapAPI *bitmap = nullptr;
    const BlueUISurfaceExtrasAPI *extras = nullptr;
    const BlueUIFontAPI *fontMetrics = nullptr;
    const BlueAudioAPI *uiAudio = nullptr;
    BlueAudioContext uiAudioContext = 0;
    const BlueUICanvasAPI *canvas = nullptr;
    const BlueUIResourcesAPI *resources = nullptr;
    const BlueUIPlatformAPI *platform = nullptr;
    const BlueUIInputAPI *input = nullptr;
    const BlueUIHitAPI *hit = nullptr;
    void *inputState = nullptr;
    void *tree = nullptr, *painter = nullptr;
    uint64_t canvasId = 0, nextMessage = 1;
    std::map<uint32_t, std::unique_ptr<Shadow>> panels;
    std::vector<Shadow *> panelLookup;
    std::map<uint64_t, std::unique_ptr<KeyValues, KVDelete>> messages;
    std::chrono::steady_clock::time_point epoch = std::chrono::steady_clock::now();
    bool running = false, sleep = true;
    uint32_t mdlSerial = 0;
    ~Runtime()
    {
        if (uiAudio && uiAudioContext)
            uiAudio->Destroy(uiAudioContext);
        if (inputState)
            input->Destroy(inputState);
        if (surface)
            surface->SetFactory(nullptr);
        if (core)
            core->SetFactory(nullptr);
        if (painter)
            surface->Destroy(painter);
        if (canvasId)
            canvas->Destroy(canvasId);
        if (tree)
            core->Destroy(tree);
        if (surfaceModule)
            FreeLibrary(surfaceModule);
        if (coreModule)
            FreeLibrary(coreModule);
    }
    Shadow *FindPanel(uint32_t id) const
    {
        if (id < panelLookup.size() && panelLookup[id]) return panelLookup[id];
        auto it = panels.find(id);
        return it == panels.end() ? nullptr : it->second.get();
    }
    void Remember(uint32_t id, Shadow *panel)
    {
        if (id >= 65536) return;
        try {
            if (id >= panelLookup.size()) panelLookup.resize(size_t(id) + 1);
        } catch (const std::bad_alloc &) { return; }
        panelLookup[id] = panel;
    }
    vgui::IClientPanel *Client(vgui::VPANEL id) const
    {
        const auto *panel = FindPanel(uint32_t(id));
        return panel ? panel->client : nullptr;
    }
    BlueUIPanelState Read(vgui::VPANEL id) const
    {
        BlueUIPanelState result{};
        if (id && id <= UINT32_MAX)
            core->Read(tree, uint32_t(id), &result);
        return result;
    }
    void Change(vgui::VPANEL id, BlueUIChange op, const BlueUIPanelState &state)
    {
        if(op==BlueUIChange::Parent||op==BlueUIChange::Z||op==BlueUIChange::Front||op==BlueUIChange::Back||
           (op==BlueUIChange::Flags&&((Read(id).flags^state.flags)&BlueUITopmost)))++hierarchyRevision;
        Need(core->Change(tree, uint32_t(id), op, &state), "Change UI panel");
    }
    void Flag(vgui::VPANEL id, uint32_t bit, bool enabled)
    {
        auto state = Read(id);
        // Flags do not dispatch callbacks. Avoid submitting identical state.
        if (state.id && bool(state.flags & bit) == enabled)
            return;
        if (enabled)
            state.flags |= bit;
        else
            state.flags &= ~bit;
        Change(id, BlueUIChange::Flags, state);
    }
    double Time() const
    {
        return std::chrono::duration<double>(std::chrono::steady_clock::now() - epoch).count();
    }
    void Log(const char *format, va_list args)
    {
        char text[4096]{};
        vsnprintf_s(text, sizeof(text), _TRUNCATE, format, args);
        BlueTier0Binding::Get().WriteText(BlueTier0LogLevel::Info, "VGUI", text);
    }
};
std::unique_ptr<Runtime> runtime;
Runtime &UI()
{
    if (!runtime)
        throw std::runtime_error("Blue VGUI is not initialized.");
    return *runtime;
}
void __cdecl PanelEvent(void *user, uint32_t id, BlueUIEvent event, uint64_t a, uint64_t b)
{
    auto &ui = *static_cast<Runtime *>(user);
    // 先接管消息所有权，再调用游戏代码；回调可删除目标面板。
    // Take message ownership before game callbacks, which may delete the target panel.
    std::unique_ptr<KeyValues, KVDelete> message;
    if (event == BlueUIEvent::Message || event == BlueUIEvent::DropMessage)
    {
        auto it = ui.messages.find(a);
        if (it != ui.messages.end())
        {
            message = std::move(it->second);
            ui.messages.erase(it);
        }
    }
    try
    {
        auto *client = ui.Client(id);
        if (!client)
            return;
        switch (event)
        {
        case BlueUIEvent::ChildAdded:
            client->OnChildAdded(vgui::VPANEL(a));
            break;
        case BlueUIEvent::SizeChanged:
            client->OnSizeChanged(int(a), int(b));
            break;
        case BlueUIEvent::Tick:
            client->OnTick();
            break;
        case BlueUIEvent::Message:
            if (message)
            {
                UIGraphics::BeforeMessage(client, message.get());
                client->OnMessage(message.get(), vgui::VPANEL(b));
            }
            break;
        case BlueUIEvent::Delete:
            client->DeletePanel();
            break;
        default:
            break;
        }
    }
    catch (const std::exception &e)
    {
        BlueTier0Binding::Fail(e.what());
    }
    catch (...)
    {
        BlueTier0Binding::Fail("Unknown UI panel callback exception.");
    }
}
class VGui final : public vgui::IVGui
{
    CreateInterfaceFn host = nullptr;

  public:
    bool Connect(CreateInterfaceFn f) override
    {
        host = f;
        return runtime != nullptr;
    }
    void Disconnect() override
    {
        host = nullptr;
    }
    void *QueryInterface(const char *) override;
    InitReturnVal_t Init() override
    {
        return runtime ? INIT_OK : INIT_FAILED;
    }
    void Shutdown() override
    {
        Stop();
    }
    void Start() override
    {
        UI().running = true;
    }
    void Stop() override
    {
        UI().running = false;
    }
    bool IsRunning() override
    {
        return UI().running;
    }
    void RunFrame() override
    {
        if (UI().running)
        {
            UIPlatformFrame();
            UIInputFrame();
            Need(UI().core->RunFrame(UI().tree, UI().Time()), "VGUI RunFrame");
        }
    }
    void ShutdownMessage(unsigned int shutdownID) override
    {
        std::vector<uint32_t> roots;
        for (const auto &[id, shadow] : UI().panels)
            if (!UI().Read(id).parent)
                roots.push_back(id);
        for (auto id : roots)
        {
            auto *kv = new KeyValues("ShutdownRequest");
            kv->SetInt("id", shutdownID);
            PostMessage(id, kv, 0, 0.0f);
        }
    }
    vgui::VPANEL AllocPanel() override
    {
        uint32_t id = 0;
        Need(UI().core->Allocate(UI().tree, &id), "Allocate UI panel");
        ++UI().hierarchyRevision;
        auto inserted = UI().panels.emplace(id, std::make_unique<Shadow>());
        UI().Remember(id,inserted.first->second.get());
        return id;
    }
    void FreePanel(vgui::VPANEL panel) override
    {
        if (!UI().Read(panel).id)
            return;
        UIInputDeleted(panel);
        ++UI().hierarchyRevision;
        Need(UI().core->Free(UI().tree, uint32_t(panel)), "Free UI panel");
        if (panel < UI().panelLookup.size()) UI().panelLookup[size_t(panel)] = nullptr;
        UI().panels.erase(uint32_t(panel));
    }
    void DPrintf(const char *format, ...) override
    {
        va_list args;
        va_start(args, format);
        UI().Log(format, args);
        va_end(args);
    }
    void DPrintf2(const char *format, ...) override
    {
        va_list args;
        va_start(args, format);
        UI().Log(format, args);
        va_end(args);
    }
    void SpewAllActivePanelNames() override
    {
        for (const auto &[id, shadow] : UI().panels)
            DPrintf("panel %u: %s", id, shadow->client ? shadow->client->GetName() : "unbound");
    }
    vgui::HPanel PanelToHandle(vgui::VPANEL panel) override
    {
        auto s = UI().Read(panel);
        return s.id ? s.id : UINT32_MAX;
    }
    vgui::VPANEL HandleToPanel(vgui::HPanel handle) override
    {
        return UI().Read(handle).id;
    }
    void MarkPanelForDeletion(vgui::VPANEL panel) override
    {
        Need(UI().core->DeleteLater(UI().tree, uint32_t(panel)), "Queue panel deletion");
    }
    void AddTickSignal(vgui::VPANEL panel, int interval) override
    {
        Need(UI().core->Tick(UI().tree, uint32_t(panel), (std::max)(0, interval), 0), "Add panel tick");
    }
    void RemoveTickSignal(vgui::VPANEL panel) override
    {
        if (UI().Read(panel).id)
            Need(UI().core->Tick(UI().tree, uint32_t(panel), -1, 0), "Remove panel tick");
    }
    void PostMessage(vgui::VPANEL target, KeyValues *params, vgui::VPANEL from, float delay) override
    {
        std::unique_ptr<KeyValues, KVDelete> owned(params);
        if (!owned)
            return;
        if (!UI().Read(target).id)
            return;
        const auto token = UI().nextMessage++;
        UI().messages.emplace(token, std::move(owned));
        const auto result = UI().core->Post(UI().tree, uint32_t(target), token, uint32_t(from), delay);
        if (result != BlueUIResult::Ok)
        {
            UI().messages.erase(token);
            Need(result, "Post panel message");
        }
    }
    vgui::HContext CreateContext() override
    {
        uint32_t id = 0;
        Need(UI().core->Context(UI().tree, 0, &id, 0), "Create VGUI context");
        return id;
    }
    void DestroyContext(vgui::HContext context) override
    {
        Need(UI().core->Context(UI().tree, 1, &context, 0), "Destroy VGUI context");
    }
    void AssociatePanelWithContext(vgui::HContext context, vgui::VPANEL root) override
    {
        Need(UI().core->Context(UI().tree, 2, &context, uint32_t(root)), "Associate VGUI context");
    }
    void ActivateContext(vgui::HContext context) override
    {
        Need(UI().core->Context(UI().tree, 3, &context, 0), "Activate VGUI context");
    }
    void SetSleep(bool state) override
    {
        UI().sleep = state;
    }
    bool GetShouldVGuiControlSleep() override
    {
        return UI().sleep;
    }
    void SetVRMode(bool enabled) override
    {
        if (enabled)
            Unsupported("VGUI VR mode");
    }
    bool GetVRMode() override
    {
        return false;
    }
    void AddTickSignalToHead(vgui::VPANEL panel, int interval) override
    {
        Need(UI().core->Tick(UI().tree, uint32_t(panel), (std::max)(0, interval), 1), "Add first panel tick");
    }
    IVEngineClient *GetVGUIEngine() override
    {
        return host ? static_cast<IVEngineClient *>(host("VEngineClient014", nullptr))
                    : BlueBridge_GetEngineClient();
    }
    void InvalidateMdlCache() override
    {
        ++UI().mdlSerial;
    }
    uint32 GetMdlCacheSerial() override
    {
        return UI().mdlSerial;
    }
} vguiProvider;
class Panel final : public vgui::IPanel
{
    using P = vgui::VPANEL;

  public:
    void Init(P p, vgui::IClientPanel *c) override
    {
        auto *panel = UI().FindPanel(uint32_t(p));
        if (!panel)
            throw std::runtime_error("Unknown VGUI panel.");
        panel->client = c;
    }
    void SetPos(P p, int x, int y) override
    {
        auto s = UI().Read(p);
        s.x = x;
        s.y = y;
        UI().Change(p, BlueUIChange::Position, s);
    }
    void GetPos(P p, int &x, int &y) override
    {
        auto s = UI().Read(p);
        x = s.x;
        y = s.y;
    }
    void SetSize(P p, int w, int h) override
    {
        auto s = UI().Read(p);
        s.width = w;
        s.height = h;
        UI().Change(p, BlueUIChange::Size, s);
    }
    void GetSize(P p, int &w, int &h) override
    {
        auto s = UI().Read(p);
        w = s.width;
        h = s.height;
    }
    void SetMinimumSize(P p, int w, int h) override
    {
        auto s = UI().Read(p);
        s.minimumWidth = w;
        s.minimumHeight = h;
        UI().Change(p, BlueUIChange::MinimumSize, s);
    }
    void GetMinimumSize(P p, int &w, int &h) override
    {
        auto s = UI().Read(p);
        w = s.minimumWidth;
        h = s.minimumHeight;
    }
    void SetZPos(P p, int z) override
    {
        auto s = UI().Read(p);
        s.z = z;
        UI().Change(p, BlueUIChange::Z, s);
    }
    int GetZPos(P p) override
    {
        return UI().Read(p).z;
    }
    void GetAbsPos(P p, int &x, int &y) override
    {
        BlueUIRect clip{};
        uint32_t visible;
        Need(UI().core->Geometry(UI().tree, uint32_t(p), &x, &y, &clip, &visible),
             "Read absolute panel position");
    }
    void GetClipRect(P p, int &l, int &t, int &r, int &b) override
    {
        BlueUIRect clip{};
        int x, y;
        uint32_t visible;
        Need(UI().core->Geometry(UI().tree, uint32_t(p), &x, &y, &clip, &visible), "Read panel clip");
        l = clip.left;
        t = clip.top;
        r = clip.right;
        b = clip.bottom;
    }
    void SetInset(P p, int l, int t, int r, int b) override
    {
        auto s = UI().Read(p);
        s.insets = {l, t, r, b};
        UI().Change(p, BlueUIChange::Insets, s);
    }
    void GetInset(P p, int &l, int &t, int &r, int &b) override
    {
        auto q = UI().Read(p).insets;
        l = q.left;
        t = q.top;
        r = q.right;
        b = q.bottom;
    }
    void SetVisible(P p, bool flag) override
    {
        UI().Flag(p, BlueUIVisible, flag);
    }
    bool IsVisible(P p) override
    {
        return (UI().Read(p).flags & BlueUIVisible) != 0;
    }
    void SetParent(P p, P parent) override
    {
        auto s = UI().Read(p);
        s.parent = uint32_t(parent);
        UI().Change(p, BlueUIChange::Parent, s);
    }
    CUtlVector<P> &GetChildren(P p) override
    {
        auto *panel = UI().FindPanel(uint32_t(p));
        if (!panel)
            throw std::runtime_error("Unknown panel children.");
        auto &result = panel->children;
        if(panel->childrenRevision==UI().hierarchyRevision)return result;
        uint32_t count = 0;
        UI().core->Children(UI().tree, uint32_t(p), nullptr, 0, &count);
        std::vector<uint32_t> ids(count);
        Need(UI().core->Children(UI().tree, uint32_t(p), ids.data(), count, &count), "Read panel children");
        result.SetCount(int(count));
        for (uint32_t i = 0; i < count; ++i)
            result[int(i)] = ids[i];
        panel->childrenRevision=UI().hierarchyRevision;
        return result;
    }
    int GetChildCount(P p) override
    {
        return GetChildren(p).Count();
    }
    P GetChild(P p, int i) override
    {
        auto &c = GetChildren(p);
        return i >= 0 && i < c.Count() ? c[i] : 0;
    }
    P GetParent(P p) override
    {
        return UI().Read(p).parent;
    }
    void MoveToFront(P p) override
    {
        UI().Change(p, BlueUIChange::Front, UI().Read(p));
    }
    void MoveToBack(P p) override
    {
        UI().Change(p, BlueUIChange::Back, UI().Read(p));
    }
    bool HasParent(P p, P parent) override
    {
        // SDK Frame 的焦点判断也会传入窗口自身；自身属于自己的面板子树。
        // SDK Frame focus checks include the frame itself in its panel subtree.
        if (!p || !parent) return false;
        for (auto q = p; q; q = GetParent(q))
            if (q == parent)
                return true;
        return false;
    }
    bool IsPopup(P p) override
    {
        return (UI().Read(p).flags & BlueUIPopup) != 0;
    }
    void SetPopup(P p, bool b) override
    {
        UI().Flag(p, BlueUIPopup, b);
    }
    bool IsFullyVisible(P p) override
    {
        BlueUIRect clip{};
        int x, y;
        uint32_t v;
        Need(UI().core->Geometry(UI().tree, uint32_t(p), &x, &y, &clip, &v), "Read panel visibility");
        return v != 0;
    }
    vgui::HScheme GetScheme(P p) override
    {
        auto *c = UI().Client(p);
        return c ? c->GetScheme() : 0;
    }
    bool IsProportional(P p) override
    {
        auto *c = UI().Client(p);
        return c && c->IsProportional();
    }
    bool IsAutoDeleteSet(P p) override
    {
        auto *c = UI().Client(p);
        return c && c->IsAutoDeleteSet();
    }
    void DeletePanel(P p) override
    {
        if (auto *c = UI().Client(p))
            c->DeletePanel();
    }
    void SetKeyBoardInputEnabled(P p, bool b) override
    {
        UI().Flag(p, BlueUIKeyboard, b);
    }
    void SetMouseInputEnabled(P p, bool b) override
    {
        UI().Flag(p, BlueUIMouse, b);
    }
    bool IsKeyBoardInputEnabled(P p) override
    {
        return (UI().Read(p).flags & BlueUIKeyboard) != 0;
    }
    bool IsMouseInputEnabled(P p) override
    {
        return (UI().Read(p).flags & BlueUIMouse) != 0;
    }
    void Solve(P p) override
    {
        int x, y;
        GetAbsPos(p, x, y);
    }
    const char *GetName(P p) override
    {
        auto *c = UI().Client(p);
        return c ? c->GetName() : "";
    }
    const char *GetClassName(P p) override
    {
        auto *c = UI().Client(p);
        return c ? c->GetClassName() : "";
    }
    void SendMessage(P p, KeyValues *kv, P from) override
    {
        if (auto *c = UI().Client(p))
            c->OnMessage(kv, from);
    }
    void Think(P p) override
    {
        if (auto *c = UI().Client(p))
            c->Think();
    }
    void PerformApplySchemeSettings(P p) override
    {
        if (auto *c = UI().Client(p))
            c->PerformApplySchemeSettings();
    }
    void PaintTraverse(P p, bool force, bool allow) override
    {
        if (IsFullyVisible(p))
            if (auto *c = UI().Client(p))
                c->PaintTraverse(force, allow);
    }
    void Repaint(P p) override
    {
        if (auto *c = UI().Client(p))
            c->Repaint();
    }
    P IsWithinTraverse(P p, int x, int y, bool popups) override
    {
        auto *c = UI().Client(p);
        return c ? c->IsWithinTraverse(x, y, popups) : 0;
    }
    void OnChildAdded(P p, P child) override
    {
        if (auto *c = UI().Client(p))
            c->OnChildAdded(child);
    }
    void OnSizeChanged(P p, int w, int h) override
    {
        if (auto *c = UI().Client(p))
            c->OnSizeChanged(w, h);
    }
    void InternalFocusChanged(P p, bool lost) override
    {
        if (auto *c = UI().Client(p))
            c->InternalFocusChanged(lost);
    }
    bool RequestInfo(P p, KeyValues *kv) override
    {
        auto *c = UI().Client(p);
        return c && c->RequestInfo(kv);
    }
    void RequestFocus(P p, int direction) override
    {
        if (auto *c = UI().Client(p))
            c->RequestFocus(direction);
    }
    bool RequestFocusPrev(P p, P existing) override
    {
        auto *c = UI().Client(p);
        return c && c->RequestFocusPrev(existing);
    }
    bool RequestFocusNext(P p, P existing) override
    {
        auto *c = UI().Client(p);
        return c && c->RequestFocusNext(existing);
    }
    P GetCurrentKeyFocus(P p) override
    {
        auto *c = UI().Client(p);
        return c ? c->GetCurrentKeyFocus() : 0;
    }
    int GetTabPosition(P p) override
    {
        auto *c = UI().Client(p);
        return c ? c->GetTabPosition() : 0;
    }
    vgui::SurfacePlat *Plat(P p) override
    {
        auto it = UI().panels.find(uint32_t(p));
        return it == UI().panels.end() ? nullptr : it->second->platform;
    }
    void SetPlat(P p, vgui::SurfacePlat *value) override
    {
        auto it = UI().panels.find(uint32_t(p));
        if (it != UI().panels.end())
            it->second->platform = value;
    }
    vgui::Panel *GetPanel(P p, const char *module) override
    {
        auto *c = UI().Client(p);
        return c && module && c->GetModuleName() && !_stricmp(module, c->GetModuleName()) ? c->GetPanel()
                                                                                          : nullptr;
    }
    bool IsEnabled(P p) override
    {
        return (UI().Read(p).flags & BlueUIEnabled) != 0;
    }
    void SetEnabled(P p, bool b) override
    {
        UI().Flag(p, BlueUIEnabled, b);
    }
    bool IsTopmostPopup(P p) override
    {
        return (UI().Read(p).flags & BlueUITopmost) != 0;
    }
    void SetTopmostPopup(P p, bool b) override
    {
        UI().Flag(p, BlueUITopmost, b);
    }
    void SetSiblingPin(P panel, P sibling, byte own, byte target) override
    {
        const BlueUIAnchor points[]{BlueUIAnchor::TopLeft,    BlueUIAnchor::TopRight,
                                    BlueUIAnchor::BottomLeft, BlueUIAnchor::BottomRight,
                                    BlueUIAnchor::Top,        BlueUIAnchor::Right,
                                    BlueUIAnchor::Bottom,     BlueUIAnchor::Left};
        if (own >= 8 || target >= 8 || panel > UINT32_MAX || sibling > UINT32_MAX)
            throw std::runtime_error("Invalid SDK sibling anchor.");
        Need(UI().layout->Pin(UI().tree, uint32_t(panel), uint32_t(sibling), points[own], points[target]),
             "Pin native sibling panel");
    }
} panelProvider;

// 曲面适配器只转换 SDK 的颜色、顶点、字体句柄；绘制与字体缓存属于原生 DLL。
// The surface adapter translates SDK colors, vertices and font handles; native DLLs own drawing and glyph
// caches.
#include "SourceVGUISurface.inl"
#include "SourceVGUIAudio.inl"
#include "SourceVGUIPlatform.inl"
#include "SourceVGUIResources.inl"
#include "SourceVGUIInput.inl"

// SDK 专有弹出层和控件形状只在桥接判断，原生模块保留输入约束/捕获。
// SDK popup/control shapes stay in Bridge; native input keeps constraints/capture.
uint32_t __cdecl UIResolveHit(void*,uint32_t root,int32_t x,int32_t y)
{
    for(int n=surfaceProvider.GetPopupCount()-1;n>=0;--n)
    {
        const auto popup=surfaceProvider.GetPopup(n);
        if(panelProvider.IsFullyVisible(popup) && panelProvider.IsEnabled(popup) &&
           panelProvider.IsMouseInputEnabled(popup))
            if(const auto panel=panelProvider.IsWithinTraverse(popup,x,y,true))
                return uint32_t(panel);
    }
    return uint32_t(panelProvider.IsWithinTraverse(root,x,y,false));
}
void UISetMouseCapture(vgui::VPANEL panel,bool enabled)
{
    if(enabled) UIInput::provider.SetMouseCapture(panel);
    else if(UIInput::provider.GetMouseCapture()==panel) UIInput::provider.SetMouseCapture(0);
}
void UIInputFrame()
{
    UIPlatform::provider.RunFrame();
    UIInput::provider.RunFrame();
}
void UIInputDeleted(vgui::VPANEL panel)
{
    if (UI().inputState)
        UIInput::provider.PanelDeleted(panel);
}

void *__cdecl Factory(const char *name, int *code)
{
    void *result = nullptr;
    if (name)
    {
        if (!strcmp(name, VGUI_IVGUI_INTERFACE_VERSION))
            result = static_cast<vgui::IVGui *>(&vguiProvider);
        else if (!strcmp(name, VGUI_PANEL_INTERFACE_VERSION))
            result = static_cast<vgui::IPanel *>(&panelProvider);
        else if (!strcmp(name, VGUI_SURFACE_INTERFACE_VERSION))
            result = static_cast<vgui::ISurface *>(&surfaceProvider);
        else if (!strcmp(name, MAT_SYSTEM_SURFACE_INTERFACE_VERSION))
            result = static_cast<IMatSystemSurface *>(&surfaceProvider);
        else if (!strcmp(name, VGUI_INPUT_INTERFACE_VERSION))
            result = static_cast<vgui::IInput *>(&UIInput::provider);
        else if (!strcmp(name, VGUI_INPUTINTERNAL_INTERFACE_VERSION))
            result = static_cast<vgui::IInputInternal *>(&UIInput::provider);
        else if (!strcmp(name, VGUI_SCHEME_INTERFACE_VERSION))
            result = static_cast<vgui::ISchemeManager *>(&UIResources::schemes);
        else if (!strcmp(name, VGUI_LOCALIZE_INTERFACE_VERSION))
            result = static_cast<vgui::ILocalize *>(&UIResources::localize);
        else if (!strcmp(name, VGUI_SYSTEM_INTERFACE_VERSION))
            result = static_cast<vgui::ISystem *>(&UIPlatform::provider);
    }
    if (code)
        *code = result ? 0 : 1;
    return result;
}
void *VGui::QueryInterface(const char *name)
{
    return Factory(name, nullptr);
}
std::wstring ModuleFolder()
{
    HMODULE self = nullptr;
    if (!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS |
                                GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                            reinterpret_cast<const wchar_t *>(&ModuleFolder), &self))
        throw std::runtime_error("Locate Bridge.dll failed.");
    std::vector<wchar_t> path(32768);
    DWORD length = GetModuleFileNameW(self, path.data(), DWORD(path.size()));
    if (!length || length >= path.size())
        throw std::runtime_error("Bridge path is invalid.");
    std::wstring result(path.data(), length);
    return result.substr(0, result.find_last_of(L"\\/") + 1);
}
template <class T> const T *Query(HMODULE module, const char *entry)
{
    using Fn = const T *(__cdecl *)(uint32_t, uint32_t);
    const auto fn = reinterpret_cast<Fn>(GetProcAddress(module, entry));
    const auto *api = fn ? fn(1, sizeof(T)) : nullptr;
    if (!api || api->version != 1 || api->size != sizeof(T))
        throw std::runtime_error(std::string("Missing/incompatible UI API: ") + entry);
    return api;
}
} // namespace
bool BlueBridge_InitializeVGUI()
{
    if (runtime)
        return true;
    try
    {
        auto value = std::make_unique<Runtime>();
        const auto folder = ModuleFolder();
        value->coreModule =
            LoadLibraryExW((folder + L"VGUI2.dll").c_str(), nullptr,
                           LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR | LOAD_LIBRARY_SEARCH_DEFAULT_DIRS);
        value->surfaceModule =
            LoadLibraryExW((folder + L"vguimatsurface.dll").c_str(), nullptr,
                           LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR | LOAD_LIBRARY_SEARCH_DEFAULT_DIRS);
        if (!value->coreModule || !value->surfaceModule)
            throw std::runtime_error("Load Blue VGUI2.dll/vguimatsurface.dll failed: " +
                                     std::to_string(GetLastError()));
        value->core = Query<BlueUICoreAPI>(value->coreModule, "BlueVGUI_GetAPI");
        value->layout = Query<BlueUILayoutAPI>(value->coreModule, "BlueVGUI_GetLayoutAPI");
        value->popups = Query<BlueUIPopupAPI>(value->coreModule, "BlueVGUI_GetPopupAPI");
        value->resources = Query<BlueUIResourcesAPI>(value->coreModule, "BlueVGUI_GetResourcesAPI");
        value->platform = Query<BlueUIPlatformAPI>(value->coreModule, "BlueVGUI_GetPlatformAPI");
        value->input = Query<BlueUIInputAPI>(value->coreModule, "BlueVGUI_GetInputAPI");
        value->hit = Query<BlueUIHitAPI>(value->coreModule, "BlueVGUI_GetHitAPI");
        value->surface = Query<BlueUISurfaceAPI>(value->surfaceModule, "BlueSurface_GetAPI");
        value->bitmap = Query<BlueUIBitmapAPI>(value->surfaceModule, "BlueSurface_GetBitmapAPI");
        value->extras = Query<BlueUISurfaceExtrasAPI>(value->surfaceModule, "BlueSurface_GetExtrasAPI");
        value->fontMetrics = Query<BlueUIFontAPI>(value->surfaceModule, "BlueSurface_GetFontAPI");
        const auto engine = GetModuleHandleW(L"Engine.dll");
        if (!engine)
            throw std::runtime_error("Engine.dll must be loaded before VGUI.");
        value->canvas = Query<BlueUICanvasAPI>(engine, "BlueEngine_GetUICanvasAPI");
        Need(value->core->Create(PanelEvent, value.get(), &value->tree), "Create native VGUI tree");
        const auto &platformInput =
            BlueWorldServiceBinding::Acquire<BluePlatformInputAPI>("BlueEngine_GetPlatformInputAPI", 1);
        Need(value->input->Create(value->core, value->tree, &platformInput, UIInput::Event, value.get(),
                                  &value->inputState),
             "Create native UI input");
        Need(value->hit->SetResolver(value->inputState,UIResolveHit,value.get()),"Install control-aware hit resolver");
        Need(value->canvas->Create(&value->canvasId), "Create native UI canvas");
        Need(value->surface->Create(value->canvas, value->canvasId, &value->painter),
             "Create native UI surface");
        runtime = std::move(value);
        surfaceProvider.InstallPlaySoundFunc(UIAudio::Play);
        const char *versions[]{VGUI_IVGUI_INTERFACE_VERSION,   VGUI_PANEL_INTERFACE_VERSION,
                               VGUI_SURFACE_INTERFACE_VERSION, MAT_SYSTEM_SURFACE_INTERFACE_VERSION,
                               VGUI_INPUT_INTERFACE_VERSION,   VGUI_INPUTINTERNAL_INTERFACE_VERSION,
                               VGUI_SCHEME_INTERFACE_VERSION,  VGUI_SYSTEM_INTERFACE_VERSION,
                               VGUI_LOCALIZE_INTERFACE_VERSION};
        std::vector<const char *> registered;
        for (const auto *version : versions)
        {
            if (BlueBridge_RegisterSourceTestInterface(version, Factory(version, nullptr)) != 1u)
            {
                for (const auto *old : registered)
                    BlueBridge_UnregisterSourceTestInterface(old, Factory(old, nullptr));
                runtime.reset();
                return false;
            }
            registered.push_back(version);
        }
        Need(UI().core->SetFactory(Factory), "Register core ABI adapter");
        Need(UI().surface->SetFactory(Factory), "Register surface ABI adapter");
        if (!UIResources::schemes.LoadSchemeFromFile("resource/SourceScheme.res", "Default"))
            throw std::runtime_error("The base UI scheme resource/SourceScheme.res is missing or invalid.");
        // 这是宿主在加载客户端前提供的基础词表，客户端只补自己的聊天和字幕资源。
        // The host supplies base dictionaries before client loading; the client adds chat/caption resources.
        // VGUI 基础词表来自共享 platform，同时允许游戏内的同名文件覆盖。
        // Shared platform supplies base VGUI strings; game-mounted overrides remain valid.
        struct DictionaryFile { const char* file; const char* path; };
        const DictionaryFile dictionaries[]{
            {"resource/vgui_%language%.txt", nullptr},
            {"resource/platform_%language%.txt", "PLATFORM"},
            {"resource/valve_%language%.txt", "GAME"},
            {"resource/gameui_%language%.txt", "GAME"},
            {"resource/hl2_%language%.txt", "GAME"}
        };
        for (const auto& dictionary : dictionaries)
            if (!UIResources::localize.AddFile(dictionary.file, dictionary.path, true))
                BlueTier0Binding::Get().WriteText(
                    BlueTier0LogLevel::Warning, "VGUI localization", dictionary.file);
        return true;
    }
    catch (const std::exception &e)
    {
        BlueTier0Binding::Get().WriteText(BlueTier0LogLevel::Error, "VGUI initialization", e.what());
        if (runtime)
        {
            UIResources::schemes.Shutdown(true);
            UIResources::localize.RemoveAll();
        }
        runtime.reset();
        return false;
    }
}
void BlueBridge_ClearEngineVGUIRoots();
void BlueBridge_ShutdownVGUI()
{
    if (!runtime)
        return;
    const char *versions[]{VGUI_IVGUI_INTERFACE_VERSION,   VGUI_PANEL_INTERFACE_VERSION,
                           VGUI_SURFACE_INTERFACE_VERSION, MAT_SYSTEM_SURFACE_INTERFACE_VERSION,
                           VGUI_INPUT_INTERFACE_VERSION,   VGUI_INPUTINTERNAL_INTERFACE_VERSION,
                           VGUI_SCHEME_INTERFACE_VERSION,  VGUI_SYSTEM_INTERFACE_VERSION,
                           VGUI_LOCALIZE_INTERFACE_VERSION};
    for (const auto *version : versions)
        BlueBridge_UnregisterSourceTestInterface(version, Factory(version, nullptr));
    BlueBridge_ClearEngineVGUIRoots();
    UIPlatform::provider.Shutdown();
    UIResources::schemes.Shutdown(true);
    UIResources::localize.RemoveAll();
    UIInput::provider.Reset();
    surfaceProvider.Reset();
    runtime.reset();
}

// Root panels are ABI callback adapters only; native VGUI owns hierarchy and geometry.
namespace
{
class EngineRoot : public vgui::IClientPanel
{
  public:
    vgui::VPANEL id = 0;
    const char *name;
    explicit EngineRoot(const char *value) : name(value) {}
    vgui::VPANEL GetVPanel() override
    {
        return id;
    }
    void Think() override {}
    void PerformApplySchemeSettings() override {}
    void PaintTraverse(bool force, bool allow) override
    {
        UI().Flag(id, BlueUIRepaint, false);
        auto &list = panelProvider.GetChildren(id);
        std::vector<vgui::VPANEL> children;
        for (int i = 0; i < list.Count(); ++i)
            children.push_back(list[i]);
        for (auto child : children)
            if (UI().Read(child).id) {
                // Popups have their own ordered surface pass, just as in SDK panels.
                // Traversing them normally here paints them again in Paint(..., true).
                const bool paint=surfaceProvider.ShouldPaintChildPanel(child);
                if(!paint)surfaceProvider.Invalidate(child);
                panelProvider.PaintTraverse(child,paint?force:false,paint?allow:false);
            }
    }
    void Repaint() override
    {
        // 原生根面板只标记自身失效，绘图阶段负责向子树遍历。
        // Native roots only mark themselves dirty; painting performs the child traversal.
        if (id && UI().Read(id).id)
            UI().Flag(id, BlueUIRepaint, true);
    }
    vgui::VPANEL IsWithinTraverse(int x, int y, bool popups) override
    {
        if (!panelProvider.IsVisible(id))
            return 0;
        auto &list = panelProvider.GetChildren(id);
        std::vector<vgui::VPANEL> children;
        for (int i = 0; i < list.Count(); ++i)
            children.push_back(list[i]);
        for (auto it = children.rbegin(); it != children.rend(); ++it)
            if (auto target = panelProvider.IsWithinTraverse(*it, x, y, popups))
                return target;
        return 0; // 容器不吞掉未命中控件的输入。 / Containers do not consume empty-space input.
    }
    void GetInset(int &t, int &l, int &r, int &b) override
    {
        t = l = r = b = 0;
    }
    void GetClipRect(int &l, int &t, int &r, int &b) override
    {
        panelProvider.GetClipRect(id, l, t, r, b);
    }
    void OnChildAdded(vgui::VPANEL) override {}
    void OnSizeChanged(int, int) override
    {
        Repaint();
    }
    void InternalFocusChanged(bool) override {}
    bool RequestInfo(KeyValues *) override
    {
        return false;
    }
    void RequestFocus(int) override {}
    bool RequestFocusPrev(vgui::VPANEL) override
    {
        return false;
    }
    bool RequestFocusNext(vgui::VPANEL) override
    {
        return false;
    }
    void OnMessage(const KeyValues *message, vgui::VPANEL) override
    {
        if (message && !strcmp(message->GetName(), "Invalidate"))
            Repaint();
    }
    vgui::VPANEL GetCurrentKeyFocus() override
    {
        auto &list = panelProvider.GetChildren(id);
        std::vector<vgui::VPANEL> copy;
        for (int n = 0; n < list.Count(); ++n)
            copy.push_back(list[n]);
        for (auto it = copy.rbegin(); it != copy.rend(); ++it)
            if (UI().Read(*it).id && panelProvider.IsFullyVisible(*it) &&
                panelProvider.IsKeyBoardInputEnabled(*it))
                if (const auto focused = panelProvider.GetCurrentKeyFocus(*it))
                    return focused;
        return 0;
    }
    int GetTabPosition() override
    {
        return 0;
    }
    const char *GetName() override
    {
        return name;
    }
    const char *GetClassName() override
    {
        return "BlueEngineRoot";
    }
    vgui::HScheme GetScheme() override
    {
        return UIResources::schemes.GetDefaultScheme();
    }
    bool IsProportional() override
    {
        return false;
    }
    bool IsAutoDeleteSet() override
    {
        return false;
    }
    void DeletePanel() override
    {
        if (id)
        {
            vguiProvider.FreePanel(id);
            id = 0;
        }
    }
    void *QueryInterface(vgui::EInterfaceID) override
    {
        return nullptr;
    }
    vgui::Panel *GetPanel() override
    {
        return nullptr;
    } // No SDK vgui_controls::Panel instance is fabricated.
    const char *GetModuleName() override
    {
        return "BlueBridge";
    }
    void OnTick() override {}
};
#include "SourceGraphicsBackendUI.inl"
std::vector<std::unique_ptr<EngineRoot>> roots;
} // namespace
vgui::VPANEL BlueBridge_GetEngineVGUIRoot(uint32_t kind)
{
    if (!runtime || kind >= 8)
        return 0;
    if (roots.empty())
    {
        const char *names[]{"BlueRoot",    "BlueGameUI", "BlueClient",      "BlueTools",
                            "BlueScreens", "BlueGame",   "BlueClientTools", "BlueSizing"};
        try
        {
            int w = 0, h = 0;
            surfaceProvider.GetScreenSize(w, h);
            Need(UI().core->Viewport(UI().tree, w, h), "Set native root viewport");
            for (auto name : names)
            {
                auto p = std::make_unique<EngineRoot>(name);
                p->id = vguiProvider.AllocPanel();
                panelProvider.Init(p->id, p.get());
                const auto id = p->id;
                roots.push_back(std::move(p));
                panelProvider.SetSize(id, w, h);
                // 引擎根节点只是容器；不能遮住后方真实 SDK 控件的点击。
                // Engine roots are containers; never intercept pointer hits over actual SDK controls.
                // 子控件保留各自输入标志，仍可正常接收鼠标事件。
                // Descendants retain their own input flags and continue receiving pointer events.
                panelProvider.SetMouseInputEnabled(id, false);
                if (roots.size() > 1)
                    panelProvider.SetParent(id, roots[0]->id);
            }
            surfaceProvider.SetEmbeddedPanel(roots[0]->id);
            vguiProvider.Start();
        }
        catch (...)
        {
            for (auto &root : roots)
                root->DeletePanel();
            roots.clear();
            throw;
        }
    }
    return roots[kind]->id;
}
void BlueBridge_ClearEngineVGUIRoots()
{
    UIGraphics::Clear();
    if (runtime)
        for (auto &root : roots)
            root->DeletePanel();
    roots.clear();
}

// 将宿主绘图请求转换为面板回调，几何和 GPU 提交仍由原生模块完成。
// Route host painting to panel callbacks; native modules still own geometry and GPU submission.
bool BlueBridge_RefreshVGUISize()
{
    const auto root = BlueBridge_GetEngineVGUIRoot(0);
    if (!root)
        return false;
    int width = 0, height = 0;
    surfaceProvider.GetScreenSize(width, height);
    static int previousWidth = 0, previousHeight = 0;
    const bool changed=previousWidth&&(width!=previousWidth||height!=previousHeight);
    Need(UI().core->Viewport(UI().tree,width,height),"Refresh native UI viewport");
    for (auto &panel : roots)
        panelProvider.SetSize(panel->id, width, height);
    if (previousWidth && (width != previousWidth || height != previousHeight))
    {
        UIResources::schemes.ReloadFonts();
        // 使用 SDK 的正式屏幕变更消息，让它传播 scheme/layout 失效，不猜测对象字段。
        // Use the SDK screen-change message to propagate scheme/layout invalidation without private offsets.
        std::vector<vgui::VPANEL> topPanels;
        for (const auto& item : UI().panels)
        {
            auto* client = item.second->client;
            auto* parent = UI().Client(UI().Read(item.first).parent);
            if (client && client->GetPanel() && (!parent || !parent->GetPanel())) topPanels.push_back(item.first);
        }
        for (auto panel : topPanels)
        {
            auto* message = new KeyValues("OnScreenSizeChanged", "oldwide", previousWidth, "oldtall", previousHeight);
            vguiProvider.PostMessage(panel, message, 0, 0);
        }
    }
    previousWidth = width;
    previousHeight = height;
    return changed;
}
bool BlueBridge_PrepareClientVGUI()
{
    if(!BlueBridge_RefreshVGUISize())return false;
    // Resolution messages can reload HUD resources and their visibility.
    // Complete that layout before the SDK updates HUD visibility this frame.
    vguiProvider.RunFrame();
    surfaceProvider.SolveTraverse(BlueBridge_GetEngineVGUIRoot(0),false);
    return true;
}
void BlueBridge_PrepareHUDPaint();
void BlueBridge_PaintEngineVGUI()
{
    BlueBridge_RefreshVGUISize();
    const auto root=BlueBridge_GetEngineVGUIRoot(0);
    if(!root)return;
    auto profileMark=std::chrono::steady_clock::now();
    static double runMS=0,solveMS=0,graphicsMS=0,paintMS=0;static unsigned profileCount=0;
    const auto profile=[&](double &sum){const auto now=std::chrono::steady_clock::now();sum+=std::chrono::duration<double,std::milli>(now-profileMark).count();profileMark=now;};
    vguiProvider.RunFrame();
    profile(runMS);
    surfaceProvider.SolveTraverse(root, false);
    BlueBridge_PrepareHUDPaint();
    profile(solveMS);
    // GameUI 使用 Button 绘制标题；标题只展示，不参与鼠标和键盘导航。
    // Stock GameUI draws its title using Buttons; keep title controls display-only.
    for (const auto& entry : UI().panels)
    {
        auto* client = entry.second->client;
        if (!client || !client->GetName() || !client->GetModuleName() ||
            _stricmp(client->GetModuleName(), "GameUI"))
            continue;
        const char* name = client->GetName();
        if (!strcmp(name, "GameMenuButton") || !strcmp(name, "GameMenuButton2"))
        {
            panelProvider.SetMouseInputEnabled(entry.first, false);
            panelProvider.SetKeyBoardInputEnabled(entry.first, false);
        }
    }
    UIGraphics::Frame();
    profile(graphicsMS);
    surfaceProvider.PaintTraverseEx(root, true);
    profile(paintMS);
    if(++profileCount==120){char text[192];std::snprintf(text,sizeof(text),"[VGUIProfile] run=%.3f solve=%.3f graphics=%.3f paint=%.3f ms",runMS/120,solveMS/120,graphicsMS/120,paintMS/120);BlueTier0Binding::Get().WriteText(BlueTier0LogLevel::Debug,"VGUI",text);runMS=solveMS=graphicsMS=paintMS=0;profileCount=0;}
}

bool BlueBridge_HasKeyboardPopup()
{
    if (!runtime) return false;
    for (int n = surfaceProvider.GetPopupCount()-1; n >= 0; --n)
    {
        const auto popup=surfaceProvider.GetPopup(n);
        if (panelProvider.IsFullyVisible(popup) && panelProvider.IsEnabled(popup) &&
            panelProvider.IsKeyBoardInputEnabled(popup) && !surfaceProvider.IsMinimized(popup)) return true;
    }
    return false;
}

extern "C" BLUE_BRIDGE_API uint32_t __cdecl BlueBridge_SubmitHUDMeshPacket(const BlueSourceHUDMeshPacket *packet)
{
    if(!runtime||!packet||packet->size!=sizeof(*packet)||!packet->vertices||packet->vertexCount!=4||packet->additive>1||!packet->material)return 0;
    try{return surfaceProvider.HUDMesh(*packet)?1u:0u;}
    catch(const std::exception &error){BlueTier0Binding::Get().WriteText(BlueTier0LogLevel::Error,"HUDMesh",error.what());return 0;}
}

extern "C" __declspec(dllexport) void BlueBridge_DumpUIState(const char *label)
{
    int width=0,height=0;surfaceProvider.GetScreenSize(width,height);
    auto *engine=BlueBridge_GetEngineClient();int clientWidth=0,clientHeight=0;if(engine)engine->GetScreenSize(clientWidth,clientHeight);
    char text[512];std::snprintf(text,sizeof(text),"[UIState] %s surface=%dx%d client=%dx%d",label,width,height,clientWidth,clientHeight);
    DWORD written=0;WriteFile(GetStdHandle(STD_ERROR_HANDLE),text,DWORD(strlen(text)),&written,nullptr);WriteFile(GetStdHandle(STD_ERROR_HANDLE),"\n",1,&written,nullptr);
    for(const auto &[id,shadow]:UI().panels){
        auto *client=shadow->client;if(!client)continue;const char *name=client->GetName();if(!name)continue;
        if(strcmp(label,"all")&&!strstr(name,"Hud")&&!strstr(name,"Console")&&!strstr(name,"Viewport")&&!strstr(name,"Root")&&!strstr(name,"Info")&&!strstr(name,"Loading")&&!strstr(name,"Server")&&!strstr(name,"Multiplayer"))continue;
        auto state=UI().Read(id);int x=0,y=0;BlueUIRect clip{};uint32_t visible=0;
        UI().core->Geometry(UI().tree,id,&x,&y,&clip,&visible);
        std::snprintf(text,sizeof(text),"[UIPanel] %s id=%u parent=%u name=%s pos=%d,%d size=%d,%d abs=%d,%d clip=%d,%d,%d,%d visible=%u flags=%x",label,id,state.parent,name,state.x,state.y,state.width,state.height,x,y,clip.left,clip.top,clip.right,clip.bottom,visible,state.flags);
        WriteFile(GetStdHandle(STD_ERROR_HANDLE),text,DWORD(strlen(text)),&written,nullptr);WriteFile(GetStdHandle(STD_ERROR_HANDLE),"\n",1,&written,nullptr);
    }
}

void BlueBridge_SetStartupLoading(bool);
void BlueBridge_PresentHostLoading()
{
    BlueBridge_SetStartupLoading(true);
    const auto engine = GetModuleHandleW(L"Engine.dll");
    const auto tick = engine ? reinterpret_cast<void(__cdecl*)()>(GetProcAddress(engine,"BlueEngine_Tick")) : nullptr;
    if (!tick) throw std::runtime_error("Engine startup frame entry is missing.");
    tick(); // 先应用已保存的窗口模式。 / Apply saved window mode before measuring UI.
    BlueBridge_PaintEngineVGUI();
    tick(); // 提交真实的载入提示帧。 / Present the actual loading frame.
}

namespace
{
// 每帧更新 ISystem::GetFrameTime，原版菜单动画使用这个冻结的帧时间。
// Advance ISystem's frame snapshot; stock menu animations depend on it.
void UIPlatformFrame() { UIPlatform::provider.RunFrame(); }
}

// 仅改变原生面板树状态；SDK 菜单对象仍由原版 GameUI.dll 持有。
// Change native tree flags; the original DLL still owns the SDK menu objects.
void BlueBridge_SetGameUIPanelVisible(bool visible)
{
    if (!runtime) return;
    auto root = BlueBridge_GetEngineVGUIRoot(1);
    if (root) panelProvider.SetVisible(root, visible);
    // 没有真实游戏会话时，不绘制 Client 的游戏内 HUD 或世界面板。
    // Without an actual game session, hide in-game HUD/world panels.
    // 这与菜单可见性分开判断：暂停菜单之后仍可恢复真实关卡的面板。
    // Derive this from actual connection state, so pause menus preserve the world.
    auto* engine = BlueBridge_GetEngineClient();
    const bool inGame = engine && engine->IsInGame();
    for (uint32_t kind : {2u, 4u, 5u})
        if (auto panel = BlueBridge_GetEngineVGUIRoot(kind))
            panelProvider.SetVisible(panel, inGame);
}

// 游戏内重启提示请求。 / Queue the in-game restart notice.
void BlueBridge_ShowGraphicsRestartNotice()
{
    UIGraphics::RequestRestartNotice();
}
