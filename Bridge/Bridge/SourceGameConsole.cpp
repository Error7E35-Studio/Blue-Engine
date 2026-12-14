// Copyright (c) 2026 Error7E35 Studio (Blue Engine contributions).
// See the repository LICENSE.txt for Blue Engine licensing terms.

// 原版 GameConsole004 的生命周期和日志适配，仅存在于 Bridge。
// Original GameConsole004 lifecycle/log adaptation lives exclusively in Bridge.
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
#include "SourceGameConsole.h"
#include "BlueTier0Binding.h"
#include "BlueClientHostAPI.h"
#include "BlueWorldServiceBinding.h"
#include "GameUI/IGameConsole.h"
#include "icvar.h"
#include "tier1/convar.h"
#include "tier0/icommandline.h"
#include <deque>
#include <atomic>
#include <mutex>
#include <string>
#include <cstring>

ICvar *BlueBridge_GetCvarInterface();
BlueClientHost BlueBridge_GetNativeClientHost();
vgui::VPANEL BlueBridge_GetEngineVGUIRoot(uint32_t);
void BlueBridge_RefreshClientUIPause();
namespace
{
struct Store
{
    std::mutex mutex;
    std::deque<std::string> pending;
    size_t pendingBytes = 0, frontOffset = 0;
    std::string delivery;
    IGameConsole *console = nullptr;
    DWORD owner = 0;
    bool toggled = false;
    const BlueLogAPI *logAPI = nullptr;
    uint64_t logSubscription = 0;
    std::atomic<bool> nativeLog{false};
    std::atomic<bool> developerOutput{false};
};
Store &State()
{
    static Store state;
    return state;
}
// 控制台回显不应再次进入日志订阅，否则每帧都会复制同一条记录。
// Console echoes must not reenter the log subscription and duplicate each frame.
thread_local bool g_deliveringLog = false;
struct DeliveryGuard
{
    bool previous = g_deliveringLog;
    DeliveryGuard()
    {
        g_deliveringLog = true;
    }
    ~DeliveryGuard()
    {
        g_deliveringLog = previous;
    }
};
void __cdecl CaptureLog(void *, const char *text) noexcept
{
    if (g_deliveringLog)
        return;
    if(!State().developerOutput.load(std::memory_order_relaxed)&&text&&
       (std::strstr(text,"[DEBUG]")||std::strstr(text,"[TRACE]")))return;
    // 此回调可能来自工作线程；仅排队，不能调用 ICvar 或任何 VGUI 对象。
    // This callback may run on workers: enqueue only, never call ICvar or VGUI.
    try
    {
        BlueBridge_QueueConsoleText(text);
    }
    catch (...)
    {
    }
}
void Publish()
{
    const auto client = BlueBridge_GetNativeClientHost();
    if (client)
    {
        const auto &api = BlueWorldServiceBinding::Acquire<BlueClientHostAPI>("BlueEngine_GetClientHostAPI", 1);
        const bool visible = State().console && State().console->IsConsoleVisible();
        api.Options(client, BlueClientConsole, visible ? BlueClientConsole : 0);
        BlueBridge_RefreshClientUIPause();
    }
}
} // namespace
void BlueBridge_QueueConsoleText(const char *text)
{
    if (!text || !*text)
        return;
    auto &state = State();
    std::lock_guard<std::mutex> lock(state.mutex);
    // 工作线程只排队，不触碰 VGUI；限制启动期间的日志积压。
    // Workers only enqueue, never touch VGUI; cap startup log backlog.
    state.pending.emplace_back(text);
    state.pendingBytes += state.pending.back().size();
    // 字节数也设上限；大量长日志不能无限挤占菜单内存。
    // Bound bytes as well as records so bursts of long messages cannot exhaust menu memory.
    while (state.pending.size() > 4096 || state.pendingBytes > 2 * 1024 * 1024)
    {
        state.pendingBytes -= state.pending.front().size() - state.frontOffset;
        state.pending.pop_front();
        state.frontOffset = 0;
    }
}
bool BlueBridge_StartConsoleLog()
{
    auto &state = State();
    if (state.nativeLog.load(std::memory_order_acquire))
        return true;
    HMODULE tier0 = GetModuleHandleW(L"tier0.dll");
    const auto query = tier0 ? reinterpret_cast<BlueLogGetAPIFn>(GetProcAddress(tier0, "BlueLog_GetAPI")) : nullptr;
    const auto *api = query ? query(1u, sizeof(BlueLogAPI)) : nullptr;
    if (!api || api->size != sizeof(BlueLogAPI) || api->version != 1u || !api->Subscribe || !api->Unsubscribe)
        return false;
    const uint64_t subscription = api->Subscribe(CaptureLog, nullptr, 1u);
    if (!subscription)
        return false;
    state.logAPI = api;
    state.logSubscription = subscription;
    state.nativeLog.store(true, std::memory_order_release);
    return true;
}
void BlueBridge_StopConsoleLog()
{
    auto &state = State();
    if (state.logAPI && state.logSubscription)
        state.logAPI->Unsubscribe(state.logSubscription);
    state.nativeLog.store(false, std::memory_order_release);
    state.logAPI = nullptr;
    state.logSubscription = 0;
    std::lock_guard<std::mutex> lock(state.mutex);
    state.pending.clear();
    state.pendingBytes = state.frontOffset = 0;
}
bool BlueBridge_HasNativeConsoleLog()
{
    return State().nativeLog.load(std::memory_order_acquire);
}
void BlueBridge_RecordConsoleOutput(BlueTier0LogLevel level, const char *text)
{
    if (g_deliveringLog)
        return;
    // ICvar 已把这条文字显示给控制台；这里只写文件/调试器，订阅不重复排队。
    // ICvar already displayed this text: retain file/debug output without requeueing it.
    DeliveryGuard delivery;
    BlueTier0Binding::Get().WriteText(level, "SourceCvar", text ? text : "");
}
bool BlueBridge_InitializeGameConsole()
{
    auto &state = State();
    if (state.console)
        return true;
    auto module = GetModuleHandleW(L"GameUI.dll");
    const auto factory =
        module ? reinterpret_cast<CreateInterfaceFn>(GetProcAddress(module, "CreateInterface")) : nullptr;
    int code = 1;
    auto *console = factory ? static_cast<IGameConsole *>(factory(GAMECONSOLE_INTERFACE_VERSION, &code)) : nullptr;
    if (!console || code)
        return false;
    console->Initialize();
    console->SetParent(BlueBridge_GetEngineVGUIRoot(0));
    state.console = console;
    state.owner = GetCurrentThreadId();
    if (CommandLine() && CommandLine()->FindParm("-console"))
        console->Activate();
    Publish();
    BlueTier0Binding::Get().WriteText(BlueTier0LogLevel::Info, "GameConsole",
                                      "Original GameConsole004 initialized inside the game window.");
    return true;
}
extern "C" BLUE_BRIDGE_API uint32_t __cdecl BlueBridge_GameConsoleCommand(uint32_t operation)
{
    auto &state = State();
    if (!state.console || state.owner != GetCurrentThreadId())
        return 0;
    switch (operation)
    {
    case 0:
        state.toggled = true;
        if (state.console->IsConsoleVisible())
            state.console->Hide();
        else
            state.console->Activate();
        break;
    case 1:
        state.console->Activate();
        break;
    case 2:
        state.console->Hide();
        break;
    case 3:
        state.console->Clear();
        break;
    case 4:
        return state.console->IsConsoleVisible() ? 1u : 0u;
    default:
        return 0;
    }
    Publish();
    return 1;
}
void BlueBridge_BeginConsoleFrame()
{
    State().toggled = false;
}
bool BlueBridge_SuppressConsoleCharacter(uint32_t character)
{
    return State().toggled && (character == '`' || character == '~');
}
void BlueBridge_PumpGameConsole()
{
    auto &state = State();
    if (!state.console)
        return;
    auto *cvar = BlueBridge_GetCvarInterface();
    if (!cvar || state.owner != GetCurrentThreadId())
        return;
    if(auto *developer=cvar->FindVar("developer"))state.developerOutput.store(developer->GetInt()>0,std::memory_order_relaxed);
    Publish();
    // Console history is live while hidden too. Visibility controls painting,
    // not delivery to the SDK console display callback.
    auto &text = state.delivery;
    text.clear();
    text.reserve(8192);
    {
        std::lock_guard<std::mutex> lock(state.mutex);
        // 同时限制条数与字节数；一次批量追加，避免每条日志都触发 RichText 排版。
        // Bound records and bytes; append once instead of relaying out RichText per record.
        for (size_t n = 0; n < 32 && !state.pending.empty(); ++n)
        {
            const auto &next = state.pending.front();
            const auto remaining = next.size() - state.frontOffset;
            size_t count = (std::min)(remaining, 8192 - text.size());
            // 长记录跨帧发送，UTF-8 多字节字符不能在帧边界被切开。
            // Split long records across frames without splitting a UTF-8 code point.
            if (count < remaining)
                while (count && (static_cast<unsigned char>(next[state.frontOffset + count]) & 0xc0) == 0x80)
                    --count;
            if (!count)
                break;
            text.append(next, state.frontOffset, count);
            state.pendingBytes -= count;
            state.frontOffset += count;
            if (state.frontOffset == next.size())
            {
                state.pending.pop_front();
                state.frontOffset = 0;
            }
            if (text.size() == 8192)
                break;
        }
    }
    // 原版控制台通过 ICvar 的显示回调接收内容，避免猜测其私有虚函数布局。
    // The original console receives ICvar display callbacks; never guess private vtable slots.
    if (!text.empty())
    {
        DeliveryGuard delivery;
        cvar->ConsolePrintf("%s", text.c_str());
    }
    Publish();
}
void BlueBridge_ShutdownGameConsole()
{
    auto &state = State();
    if (state.console)
        state.console->Hide();
    state.console = nullptr;
    state.owner = 0;
    std::lock_guard<std::mutex> lock(state.mutex);
    state.pending.clear();
    state.pendingBytes = state.frontOffset = 0;
    state.delivery.clear();
}
