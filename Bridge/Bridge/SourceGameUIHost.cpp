// Copyright (c) 2026 Error7E35 Studio (Blue Engine contributions).
// See the repository LICENSE.txt for Blue Engine licensing terms.

// 原版 GameUI 的 SDK 外壳和生命周期仅存在于 Bridge。
// The stock GameUI SDK boundary and lifecycle stay entirely inside Bridge.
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
#include <cmath>
#include <chrono>
#include <cstdio>
#include "BridgeExport.h"
#include "SourceGameConsole.h"
#include "SourceVideoSettings.h"
void BlueBridge_PumpMaterialModeChanges();
#include "icvar.h"
#include "tier1/convar.h"
#include "tier0/icommandline.h"
#include "BlueTier0Binding.h"
#include "BlueClientHostAPI.h"
#include "BlueWorldServiceBinding.h"
#include "GameUI/IGameUI.h"
#include "inputsystem/iinputsystem.h"
#include <filesystem>
#include <stdexcept>
#include <string>

void BlueBridge_LoadClientConfiguration();
void BlueBridge_SetStartupLoading(bool);
void BlueBridge_RefreshClientUIPause();
CreateInterfaceFn BlueBridge_GetGameUIEngineFactory();
CreateInterfaceFn BlueBridge_GetGameUIClientFactory();
BlueClientHost BlueBridge_GetNativeClientHost();
void BlueBridge_SetGameUIPanelVisible(bool);
void BlueBridge_PaintEngineVGUI();
bool BlueBridge_HasKeyboardPopup();
void BlueBridge_PollInputSystem();
void BlueBridge_ProcessGameplayKeyEvents();
void BlueBridge_PumpClientHost();
IInputSystem* BlueBridge_GetInputSystem();
void* BlueBridge_GetGameUIAuxInterface(const char*);
ICvar* BlueBridge_GetCvarInterface();

namespace
{
HMODULE module = nullptr;
IGameUI* gameUI = nullptr;
bool initialized = false, started = false, active = false, escapeDown = false, insideFrame = false;
bool allowEscapeShow=true,allowEscapeHide=true;
bool loading=false;

void* __cdecl AppFactory(const char* name, int* result)
{
    if (auto* object = BlueBridge_GetGameUIAuxInterface(name))
    {
        if (result) *result = 0;
        return object;
    }
    auto factory = BlueBridge_GetGameUIEngineFactory();
    if (!factory)
    {
        if (result) *result = 1;
        return nullptr;
    }
    return factory(name, result);
}

// Connect 需要游戏接口集合：原版 GameUI、真实 Client 和宿主引擎/UI 接口。
// Connect needs stock GameUI, actual Client and host engine/UI interfaces.
// 原版平台模块会保存这个工厂，用它初始化自身的 vgui_controls。
// Stock platform modules retain this factory to initialize their vgui_controls.
void* __cdecl GameFactory(const char* name, int* result)
{
    if (!name || !*name)
    {
        if (result) *result = 1;
        return nullptr;
    }
    // RunGameEngine005 等同级接口由原版 GameUI 自己实现。
    // The stock GameUI supplies peer interfaces such as RunGameEngine005 itself.
    const auto self = module ? reinterpret_cast<CreateInterfaceFn>(
        GetProcAddress(module, "CreateInterface")) : nullptr;
    if (self)
    {
        int code = 1;
        if (void* object = self(name, &code))
        {
            if (result) *result = 0;
            return object;
        }
    }
    if (auto client = BlueBridge_GetGameUIClientFactory())
    {
        int code = 1;
        if (void* object = client(name, &code))
        {
            if (result) *result = 0;
            return object;
        }
    }
    return AppFactory(name, result);
}

void Log(BlueTier0LogLevel level, const char* text)
{
    BlueTier0Binding::Get().WriteText(level, "GameUI", text);
}
const BlueClientHostAPI& Client()
{
    return BlueWorldServiceBinding::Acquire<BlueClientHostAPI>("BlueEngine_GetClientHostAPI", 1);
}
void Need(BlueEntityResult result, const char* operation)
{
    if (result != BlueEntityResult::Ok)
        throw std::runtime_error(std::string(operation) + ": native status=" + std::to_string(uint32_t(result)));
}
BlueClientStatus Status()
{
    BlueClientStatus value{};
    value.size = sizeof(value);
    Need(Client().Read(BlueBridge_GetNativeClientHost(), &value), "Read actual client session");
    return value;
}
void Show(bool visible)
{
    if (!initialized || !started || !gameUI)
        throw std::runtime_error("GameUI is not started.");
    // 主菜单不允许消失在空白宿主中；进入真实游戏后 Escape 才可隐藏。
    // Keep the main menu visible without a game; Escape may hide it during play.
    if (!visible && !Status().inGame)
        return;
    if (visible == active)
        return;
    const bool previous = active;
    Need(Client().Options(BlueBridge_GetNativeClientHost(), BlueClientUIVisible,
                          visible ? BlueClientUIVisible : 0), "Publish actual GameUI visibility");
    active = visible;
    try
    {
        BlueBridge_SetGameUIPanelVisible(visible);
        if (visible) gameUI->OnGameUIActivated();
        else gameUI->OnGameUIHidden();
    }
    catch (...)
    {
        active = previous;
        Client().Options(BlueBridge_GetNativeClientHost(), BlueClientUIVisible,
                          previous ? BlueClientUIVisible : 0);
        BlueBridge_SetGameUIPanelVisible(previous);
        throw;
    }
}
std::filesystem::path ModuleDirectory()
{
    HMODULE self = nullptr;
    if (!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS |
                               GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                           reinterpret_cast<LPCWSTR>(&ModuleDirectory), &self))
        throw std::runtime_error("Cannot locate Bridge module.");
    wchar_t path[32768]{};
    const DWORD size = GetModuleFileNameW(self, path, DWORD(std::size(path)));
    if (!size || size >= std::size(path))
        throw std::runtime_error("Bridge module path is invalid.");
    return std::filesystem::path(std::wstring(path, size)).parent_path();
}
}

// 真实 Initialize/Connect/PostInit/Start，不替换菜单对象或伪造可见状态。
// Call the real lifecycle; never substitute a menu object or fake visibility.
extern "C" BLUE_BRIDGE_API uint32_t __cdecl BlueBridge_InitializeGameUI()
{
    if (started)
        return 1;
    if (module || insideFrame)
        return 0;
    try
    {
        BlueBridge_LoadClientConfiguration();
        auto engineFactory = BlueBridge_GetGameUIEngineFactory();
        auto clientFactory = BlueBridge_GetGameUIClientFactory();
        if (!engineFactory || !clientFactory || !BlueBridge_GetNativeClientHost())
            throw std::runtime_error("Initialize real Client/Server before GameUI.");
        const auto path = ModuleDirectory() / L"GameUI.dll";
        module = LoadLibraryExW(path.c_str(), nullptr, LOAD_WITH_ALTERED_SEARCH_PATH);
        if (!module)
            throw std::runtime_error("GameUI.dll load failed: Windows error=" +
                                     std::to_string(GetLastError()));
        // The legacy menu's process-global platform mutexes belong to its old platform host.
        // Offline compatibility scopes only those two names to this Engine process.
        const auto platform = GetModuleHandleW(L"steam_api64.dll");
        const auto configure = platform ? reinterpret_cast<bool(__cdecl*)(void*)>(
            GetProcAddress(platform, "BlueOfflinePlatform_ConfigureLegacyUI")) : nullptr;
        if (!configure || !configure(module))
            throw std::runtime_error("Blue offline platform adapter is missing or incompatible.");
        Log(BlueTier0LogLevel::Info, "Offline platform owns legacy menu synchronization.");
        const auto factory = reinterpret_cast<CreateInterfaceFn>(GetProcAddress(module, "CreateInterface"));
        int code = 1;
        gameUI = factory ? static_cast<IGameUI*>(factory(GAMEUI_INTERFACE_VERSION, &code)) : nullptr;
        if (!gameUI || code)
            throw std::runtime_error("GameUI.dll does not provide GameUI011.");
        Log(BlueTier0LogLevel::Info, "Calling original IGameUI::Initialize.");
        gameUI->Initialize(AppFactory);
        initialized = true;
        Log(BlueTier0LogLevel::Info, "Calling original IGameUI::Connect.");
        gameUI->Connect(GameFactory);
        Log(BlueTier0LogLevel::Info, "Calling original IGameUI::PostInit.");
        gameUI->PostInit();
        Log(BlueTier0LogLevel::Info, "Calling original IGameUI::Start.");
        gameUI->SetProgressOnStart();
        gameUI->Start();
        started = true;
        Show(true);
        if(!BlueBridge_InitializeGameConsole())
            throw std::runtime_error("Original GameUI does not provide a working GameConsole004.");
        Log(BlueTier0LogLevel::Info, "Original GameUI started and activated.");
        BlueBridge_SetStartupLoading(false);
        return 1;
    }
    catch (const std::exception& error)
    {
        Log(BlueTier0LogLevel::Error, error.what());
    }
    catch (...)
    {
        Log(BlueTier0LogLevel::Error, "Original GameUI initialization threw an exception.");
    }
    return 0;
}

void BlueBridge_PumpAudioSettings();

extern "C" BLUE_BRIDGE_API uint32_t __cdecl BlueBridge_GameUIFrame()
{
    if (!started || !gameUI || insideFrame)
        return 0;
    insideFrame = true;
    struct Reset { ~Reset() { insideFrame = false; } } reset;
    try
    {
        BlueBridge_BeginConsoleFrame();
        using Clock=std::chrono::steady_clock;
        auto profileMark=Clock::now();
        static double settingsMS=0,callbacksMS=0,gameMS=0,paintMS=0;
        static unsigned profileCount=0;
        const auto profile=[&](double &sum){const auto now=Clock::now();sum+=std::chrono::duration<double,std::milli>(now-profileMark).count();profileMark=now;};
        BlueBridge_PollInputSystem();
        // This second poll can receive edges after the simulation poll. Deliver
        // them before the next poll clears the native event batch.
        BlueBridge_ProcessGameplayKeyEvents();
        BlueBridge_PumpClientHost();
        BlueBridge_PumpVideoSettings();
        BlueBridge_PumpAudioSettings();
        BlueBridge_PumpMaterialModeChanges();
        auto* input = BlueBridge_GetInputSystem();
        const bool down = input && input->IsButtonDown(KEY_ESCAPE);
        if (down && !escapeDown)
        {
            // 控制台 Esc 由 UI 输入路由处理，弹窗交给原版控件，宿主不重复切换菜单。
            // UI input owns console Esc and stock controls own popup keys; avoid a second menu toggle.
            if (!BlueBridge_GameConsoleCommand(4) && !BlueBridge_HasKeyboardPopup() &&
                (active?allowEscapeHide:allowEscapeShow)) Show(!active);
        }
        escapeDown = down;
        BlueBridge_PumpGameConsole();
        profile(settingsMS);
        // Local menus have no external platform callback pump. Future platform work
        // belongs behind the Bridge-owned adapter rather than SDK calls in Core.
        profile(callbacksMS);
        gameUI->RunFrame();
        profile(gameMS);
        BlueBridge_SetGameUIPanelVisible(active);
        BlueBridge_RefreshClientUIPause();
        BlueBridge_PaintEngineVGUI();
        profile(paintMS);
        if(++profileCount==120){char text[192];std::snprintf(text,sizeof(text),"[UIProfile] settings=%.3f callbacks=%.3f game=%.3f paint=%.3f ms",settingsMS/120,callbacksMS/120,gameMS/120,paintMS/120);Log(BlueTier0LogLevel::Debug,text);settingsMS=callbacksMS=gameMS=paintMS=0;profileCount=0;}
        return 1;
    }
    catch (const std::exception& error)
    {
        Log(BlueTier0LogLevel::Error, error.what());
    }
    catch (...)
    {
        Log(BlueTier0LogLevel::Error, "Original GameUI frame threw an exception.");
    }
    return 0;
}

extern "C" BLUE_BRIDGE_API uint32_t __cdecl BlueBridge_SetGameUIVisible(uint32_t visible)
{
    try { Show(visible != 0); return 1; }
    catch (const std::exception& error) { Log(BlueTier0LogLevel::Error, error.what()); return 0; }
}

void BlueBridge_AllowEscapeMenu(uint32_t kind,bool allowed)
{
    if(kind==0)allowEscapeShow=allowed;else allowEscapeHide=allowed;
}

extern "C" BLUE_BRIDGE_API uint32_t __cdecl BlueBridge_GameUICommand(const char* command)
{
    if (!started || !gameUI || !command || !*command) return 0;
    try { gameUI->SendMainMenuCommand(command); return 1; }
    catch (const std::exception& error) { Log(BlueTier0LogLevel::Error, error.what()); }
    catch (...) { Log(BlueTier0LogLevel::Error, "Original menu command failed."); }
    return 0;
}

extern "C" BLUE_BRIDGE_API uint32_t __cdecl BlueBridge_IsMainMenuVisible()
{
    return started && gameUI && gameUI->IsMainMenuVisible() ? 1u : 0u;
}

extern "C" BLUE_BRIDGE_API uint32_t __cdecl BlueBridge_GameUILoadProgress(float fraction)
{
    if(!started||!gameUI||!loading||!std::isfinite(fraction)||fraction<0||fraction>1)return 0;
    gameUI->UpdateProgressBar(fraction,"#GameUI_Loading");return 1;
}
extern "C" BLUE_BRIDGE_API uint32_t __cdecl BlueBridge_GameUILoading(uint32_t begin, uint32_t error)
{
    if (!started || !gameUI) return 0;
    try
    {
        if (begin)
        {
            loading=true;
            Need(Client().Options(BlueBridge_GetNativeClientHost(), BlueClientLoading, BlueClientLoading),
                 "Start actual loading UI");
            BlueBridge_GameConsoleCommand(2);
            Show(true);
            // 2 表示主菜单后台载入：使用原版后台 Loading，不弹出地图进度框。
            // 2 denotes menu background loading, without a foreground map progress dialog.
            gameUI->OnLevelLoadingStarted(begin != 2);
            gameUI->UpdateProgressBar(0.0f, "#GameUI_Loading");
        }
        else
        {
            // 手动 map 可能在菜单首帧前完成，之后旧的后台完成通知不能再次激活 GameUI。
            // A manual map can finish before the first menu frame; ignore its stale completion.
            if(!loading)return 1;
            gameUI->OnLevelLoadingFinished(error != 0, error ? "Map activation failed" : nullptr, nullptr);
            loading=false;
            Need(Client().Options(BlueBridge_GetNativeClientHost(), BlueClientLoading, 0), "Finish loading UI");
            if (!error && Status().inGame)
            {
                Show(false);
                Log(BlueTier0LogLevel::Info,"Original loading finished; main menu hidden for active local game.");
            }
        }
        return 1;
    }
    catch (const std::exception& issue) { Log(BlueTier0LogLevel::Error, issue.what()); }
    catch (...) { Log(BlueTier0LogLevel::Error, "Original loading UI callback failed."); }
    return 0;
}

// 必须在 Client/Server 和 VGUI 提供者卸载前关闭菜单与 SDK 回调。
// Shut down menu callbacks before unloading Client/Server or the VGUI providers.
extern "C" BLUE_BRIDGE_API void __cdecl BlueBridge_ShutdownGameUI()
{
    if (!module || insideFrame)
        return;
    try
    {
        BlueBridge_ShutdownGameConsole();
        if (initialized && gameUI)
        {
            if (active)
                gameUI->OnGameUIHidden();
            gameUI->Shutdown();
        }
        if (BlueBridge_GetNativeClientHost())
            Client().Options(BlueBridge_GetNativeClientHost(), BlueClientUIVisible, 0);
        BlueBridge_SetGameUIPanelVisible(false);
        gameUI = nullptr;
        initialized = started = active = escapeDown = false;
        allowEscapeShow=allowEscapeHide=true;
        loading=false;
        // VGUI 仍可能处理延迟删除、焦点和卸载消息，暂不卸载 SDK 回调代码。
        // Deferred panel/focus/unload callbacks may still run; retain their code.
        Log(BlueTier0LogLevel::Info, "Original GameUI lifecycle stopped; module retained until VGUI is released.");
    }
    catch (const std::exception& error)
    {
        // 若关闭失败，保留模块引用，避免仍存活的面板回调进入已卸载代码。
        // Keep the module alive on failure; live panel callbacks must not dangle.
        Log(BlueTier0LogLevel::Error, error.what());
    }
    catch (...) { Log(BlueTier0LogLevel::Error, "Original GameUI shutdown failed; module retained."); }
}

extern "C" BLUE_BRIDGE_API void __cdecl BlueBridge_UnloadGameUI()
{
    if (!module || started || initialized || insideFrame)
        return;
    const HMODULE old = module;
    module = nullptr;
    FreeLibrary(old);
    Log(BlueTier0LogLevel::Info, "Original GameUI module unloaded after VGUI shutdown.");
}
