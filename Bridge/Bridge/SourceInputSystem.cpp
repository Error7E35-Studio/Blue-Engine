// Copyright (c) 2026 Error7E35 Studio (Blue Engine contributions).
// See the repository LICENSE.txt for Blue Engine licensing terms.

// SDK virtual tables and code translation live in Bridge; Engine owns platform input.
#ifdef UNICODE
#undef UNICODE
#endif
#ifdef _UNICODE
#undef _UNICODE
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
#include <cassert>
#include <algorithm>
#include <cmath>
#include "BridgeExport.h"
#include "BlueWorldServiceBinding.h"
#include "../../Blue Engine Core/Engine/BluePlatformInputAPI.h"
#include "inputsystem/iinputsystem.h"
#include "SourceInputCodes.h"
#include <cstring>
#include <cstdio>
#include <memory>
#include <type_traits>
#include <vector>

extern "C" BLUE_BRIDGE_API uint32_t __cdecl BlueBridge_RegisterSourceTestInterface(const char *, void *);
void BlueBridge_UnregisterSourceTestInterface(const char *, void *);
namespace
{
using R = BlueEntityResult;
const BluePlatformInputAPI &API()
{
    const auto &a =
        BlueWorldServiceBinding::Acquire<BluePlatformInputAPI>("BlueEngine_GetPlatformInputAPI", 1);
    if (!a.HostWindow || !a.Create || !a.Destroy || !a.Attach || !a.Enable || !a.MessagePump || !a.Poll ||
        !a.Sample || !a.Read || !a.Events || !a.Post || !a.Reset || !a.RawMouse || !a.Cursor ||
        !a.SleepInput || !a.Joystick || !a.Primary || !a.Rumble || !a.Configure)
        BlueTier0Binding::Fail("Incomplete Engine platform-input API.");
    return a;
}
void Need(R result, const char *operation)
{
    if (result == R::Ok)
        return;
    char text[256]{};
    std::snprintf(text, sizeof(text), "%s: Engine input status=%u", operation, uint32_t(result));
    BlueTier0Binding::Fail(text);
}
class InputSystem final : public IInputSystem
{
  public:
    bool Connect(CreateInterfaceFn factory) override
    {
        if (!factory)
            return false;
        if (m_context)
            return m_factory == factory;
        if (API().Create(&m_context) != R::Ok)
            return false;
        m_factory = factory;
        return true;
    }
    void Disconnect() override
    {
        if (!m_context)
            return;
        Shutdown();
        Need(API().Destroy(m_context), "Destroy platform input");
        m_context = 0;
        m_factory = nullptr;
    }
    void *QueryInterface(const char *version) override
    {
        return version && !std::strcmp(version, INPUTSYSTEM_INTERFACE_VERSION)
                   ? static_cast<IInputSystem *>(this)
                   : nullptr;
    }
    InitReturnVal_t Init() override
    {
        if (!m_context)
            return INIT_FAILED;
        if (m_initialized)
            return INIT_OK;
        const auto state = State();
        void *window = API().HostWindow();
        if (!window && !state.consoleText)
            return INIT_FAILED;
        if (API().Attach(m_context, window) != R::Ok)
            return INIT_FAILED;
        // Engine/GLFW retains the message pump. Source sees the same real events.
        if (API().MessagePump(m_context, 0) != R::Ok)
        {
            API().Attach(m_context, nullptr);
            return INIT_FAILED;
        }
        m_initialized = true;
        PollInputState();
        return INIT_OK;
    }
    void Shutdown() override
    {
        if (!m_context)
            return;
        Need(API().Attach(m_context, nullptr), "Detach platform input");
        m_events.clear();
        m_initialized = false;
    }
    void AttachToWindow(void *window) override
    {
        Need(API().Attach(m_context, window), "Attach input window");
    }
    void DetachFromWindow() override
    {
        Need(API().Attach(m_context, nullptr), "Detach input window");
        m_events.clear();
    }
    void EnableInput(bool enabled) override
    {
        Need(API().Enable(m_context, enabled ? 1u : 0u), "Enable input");
    }
    void EnableMessagePump(bool enabled) override
    {
        Need(API().MessagePump(m_context, enabled ? 1u : 0u), "Configure input message pump");
    }
    void PollInputState() override
    {
        Need(API().Poll(m_context), "Poll platform input");
        RefreshEvents();
    }
    int GetPollTick() const override
    {
        return int(State().tick);
    }
    bool IsButtonDown(ButtonCode_t code) const override
    {
        const unsigned n = BlueSourceInput::Native(code);
        return n < BLUE_PLATFORM_BUTTONS && State().down[n] != 0;
    }
    int GetButtonPressedTick(ButtonCode_t code) const override
    {
        const unsigned n = BlueSourceInput::Native(code);
        return n < BLUE_PLATFORM_BUTTONS ? int(State().pressed[n]) : 0;
    }
    int GetButtonReleasedTick(ButtonCode_t code) const override
    {
        const unsigned n = BlueSourceInput::Native(code);
        return n < BLUE_PLATFORM_BUTTONS ? int(State().released[n]) : 0;
    }
    int GetAnalogValue(AnalogCode_t code) const override
    {
        return unsigned(code) < BLUE_PLATFORM_ANALOGS ? State().analog[code] : 0;
    }
    int GetAnalogDelta(AnalogCode_t code) const override
    {
        return unsigned(code) < BLUE_PLATFORM_ANALOGS ? State().delta[code] : 0;
    }
    int GetEventCount() const override
    {
        return int(m_events.size());
    }
    const InputEvent_t *GetEventData() const override
    {
        return m_events.empty() ? nullptr : m_events.data();
    }
    void PostUserEvent(const InputEvent_t &e) override
    {
        const BluePlatformEvent event{BLUE_INPUT_USER, uint32_t(e.m_nTick), e.m_nType,
                                      e.m_nData,       e.m_nData2,          e.m_nData3};
        Need(API().Post(m_context, &event), "Post Source user input event");
    }
    int GetJoystickCount() const override
    {
        return int(State().padCount);
    }
    void EnableJoystickInput(int joystick, bool enabled) override
    {
        if (joystick != 0)
            return;
        Need(API().Joystick(m_context, enabled ? 1u : 0u, UINT32_MAX), "Enable selected gamepad");
    }
    void EnableJoystickDiagonalPOV(int joystick, bool enabled) override
    {
        if (joystick != 0)
            return;
        Need(API().Joystick(m_context, UINT32_MAX, enabled ? 1u : 0u), "Configure gamepad POV");
    }
    void SampleDevices() override
    {
        Need(API().Sample(m_context), "Sample actual gamepad");
        RefreshEvents();
    }
    void SetRumble(float left, float right, int user = INVALID_USER_ID) override
    {
        // SDK effects are summed before reaching the device. The native device
        // API accepts normalized motor amplitudes only.
        if(!std::isfinite(left)||!std::isfinite(right))return;
        const auto r = API().Rumble(m_context, (std::clamp)(left,0.f,1.f), (std::clamp)(right,0.f,1.f), user==INVALID_USER_ID?-1:user);
        if (r != R::NotReady)
            Need(r, "Set controller rumble");
    }
    void StopRumble() override
    {
        const auto r = API().Rumble(m_context, 0, 0, -1);
        if (r != R::NotReady)
            Need(r, "Stop controller rumble");
    }
    void ResetInputState() override
    {
        Need(API().Reset(m_context), "Reset platform input");
        m_events.clear();
    }
    void SetPrimaryUserId(int user) override
    {
        Need(API().Primary(m_context, user), "Select actual XInput user");
    }
    const char *ButtonCodeToString(ButtonCode_t code) const override
    {
        return BlueSourceInput::Name(code);
    }
    const char *AnalogCodeToString(AnalogCode_t code) const override
    {
        return BlueSourceInput::AnalogName(code);
    }
    ButtonCode_t StringToButtonCode(const char *name) const override
    {
        return BlueSourceInput::Parse(name);
    }
    AnalogCode_t StringToAnalogCode(const char *name) const override
    {
        if (name)
            for (int n = 0; n < int(BLUE_PLATFORM_ANALOGS); ++n)
                if (!_stricmp(name, BlueSourceInput::AnalogName(n)))
                    return AnalogCode_t(n);
        return ANALOG_CODE_INVALID;
    }
    void SleepUntilInput(int milliseconds = -1) override
    {
        Need(API().SleepInput(m_context, milliseconds), "Wait for input messages");
    }
    ButtonCode_t VirtualKeyToButtonCode(int key) const override
    {
        return key >= 0 && key <= 255 ? BlueSourceInput::Source(BlueSourceInput::Virtual(key))
                                      : BUTTON_CODE_INVALID;
    }
    int ButtonCodeToVirtualKey(ButtonCode_t code) const override
    {
        const unsigned n = BlueSourceInput::Native(code);
        return n == 258 ? VK_RETURN : (n < 256 ? int(n) : 0);
    }
    ButtonCode_t ScanCodeToButtonCode(int param) const override
    {
        return BlueSourceInput::Source(BlueSourceInput::Scan(param));
    }
    int GetPollCount() const override
    {
        return int(State().polls);
    }
    void SetCursorPosition(int x, int y) override
    {
        Need(API().Cursor(m_context, x, y), "Set window client cursor position");
    }
    void *GetHapticsInterfaceAddress() const override
    {
        return nullptr;
    } // No Novint backend is advertised.
    void SetNovintPure(bool enabled) override
    {
        Option(UINT32_MAX, UINT32_MAX, enabled ? 1u : 0u);
    }
    bool GetRawMouseAccumulators(int &x, int &y) override
    {
        int32_t dx = 0, dy = 0;
        uint32_t available = 0;
        Need(API().RawMouse(m_context, &dx, &dy, &available), "Read and clear raw mouse accumulators");
        x = dx;
        y = dy;
        return available != 0;
    }
    void SetConsoleTextMode(bool enabled) override
    {
        Option(enabled ? 1u : 0u, UINT32_MAX, UINT32_MAX);
    }
    // Optional Steam Input is not connected: advertise no device/handle/action mapping.
    // It is never impersonated by the XInput backend.
    ISteamController *SteamControllerInterface() override
    {
        return nullptr;
    }
    uint32 GetNumSteamControllersConnected() override
    {
        return 0;
    }
    bool IsSteamControllerActive() override
    {
        return false;
    }
    bool IsSteamControllerConnected() override
    {
        return false;
    }
    int GetSteamControllerIndexForSlot(int) override
    {
        return -1;
    }
    bool GetRadialMenuStickValues(int, float &x, float &y) override
    {
        x = y = 0;
        return false;
    }
    void ActivateSteamControllerActionSetForSlot(uint64, GameActionSet_t) override
    {
        UnavailableSteamAction();
    }
    ControllerActionSetHandle_t GetActionSetHandle(GameActionSet_t) override
    {
        return 0;
    }
    ControllerActionSetHandle_t GetActionSetHandle(const char *) override
    {
        return 0;
    }
    EControllerActionOrigin GetSteamControllerActionOrigin(const char *, GameActionSet_t) override
    {
        return k_EControllerActionOrigin_None;
    }
    EControllerActionOrigin GetSteamControllerActionOrigin(const char *, ControllerActionSetHandle_t) override
    {
        return k_EControllerActionOrigin_None;
    }
    const wchar_t *GetSteamControllerFontCharacterForActionOrigin(EControllerActionOrigin) override
    {
        return L"";
    }
    const wchar_t *GetSteamControllerDescriptionForActionOrigin(EControllerActionOrigin) override
    {
        return L"";
    }
    void SetSkipControllerInitialization(bool skip) override
    {
        Option(UINT32_MAX, skip ? 1u : 0u, UINT32_MAX);
    }

  private:
    BluePlatformInputState State() const
    {
        BluePlatformInputState state{};
        state.size = sizeof(state);
        Need(API().Read(m_context, &state), "Read Engine input snapshot");
        return state;
    }
    void Option(uint32_t console, uint32_t skip, uint32_t novint)
    {
        BluePlatformInputOptions options{sizeof(options), console, skip, novint};
        Need(API().Configure(m_context, &options), "Configure Engine input devices");
    }
    static void UnavailableSteamAction()
    {
        // With zero enumerated Steam devices there is no target action set to activate.
        // Report the unavailable route instead of claiming an action was bound.
        static bool reported = false;
        if (!reported)
        {
            reported = true;
            BlueTier0Binding::Get().WriteText(
                BlueTier0LogLevel::Warning, "SourceInput",
                "Steam Input action set requested, but no Steam Input provider is connected.");
        }
    }
    void RefreshEvents()
    {
        const auto state = State();
        if (state.overflow)
            BlueTier0Binding::Fail("Platform input event queue overflow; input was not silently accepted.");
        uint32_t count = 0;
        auto r = API().Events(m_context, nullptr, 0, &count);
        if (r != R::BufferTooSmall)
            Need(r, "Count Engine input events");
        std::vector<BluePlatformEvent> events(count);
        Need(API().Events(m_context, events.data(), count, &count), "Copy Engine input events");
        m_events.clear();
        m_events.reserve(events.size());
        for (const auto &e : events)
        {
            InputEvent_t result{};
            result.m_nTick = int(e.tick);
            switch (e.kind)
            {
            case BLUE_INPUT_PRESS:
            case BLUE_INPUT_RELEASE:
            case BLUE_INPUT_DOUBLE:
                result.m_nData = BlueSourceInput::Source(unsigned(e.code));
                if (result.m_nData == BUTTON_CODE_INVALID)
                    continue;
                result.m_nType =
                    e.kind == BLUE_INPUT_PRESS
                        ? IE_ButtonPressed
                        : (e.kind == BLUE_INPUT_RELEASE ? IE_ButtonReleased : IE_ButtonDoubleClicked);
                break;
            case BLUE_INPUT_ANALOG:
                if (unsigned(e.code) >= BLUE_PLATFORM_ANALOGS)
                    continue;
                result.m_nType = IE_AnalogValueChanged;
                result.m_nData = e.code;
                result.m_nData2 = e.value;
                result.m_nData3 = e.delta;
                break;
            case BLUE_INPUT_QUIT:
                result.m_nType = IE_Quit;
                break;
            case BLUE_INPUT_PAD_ADDED:
            case BLUE_INPUT_PAD_REMOVED:
                result.m_nType =
                    e.kind == BLUE_INPUT_PAD_ADDED ? IE_ControllerInserted : IE_ControllerUnplugged;
                result.m_nData = 0;
                break;
            case BLUE_INPUT_TEXT:
            case BLUE_INPUT_REPEAT:
                // VGUI 从独立输入上下文接收字符/重复，避免重复分发给游戏。
                // VGUI consumes text/repeat through its own context; do not duplicate game events.
                continue;
            case BLUE_INPUT_USER:
                result.m_nType = e.code;
                result.m_nData = e.value;
                result.m_nData2 = e.delta;
                result.m_nData3 = e.extra;
                break;
            default:
                BlueTier0Binding::Fail("Unknown Engine input event type.");
            }
            m_events.push_back(result);
        }
    }
    BluePlatformInputContext m_context = 0;
    CreateInterfaceFn m_factory = nullptr;
    bool m_initialized = false;
    std::vector<InputEvent_t> m_events; // Borrowed SDK ABI event image only.
};
static_assert(!std::is_abstract_v<InputSystem>, "Every SDK InputSystem method must be accounted for.");
std::unique_ptr<InputSystem> g_input;
} // namespace
bool BlueBridge_InitializeInputSystem(CreateInterfaceFn factory)
{
    if (g_input)
        return true;
    try
    {
        auto input = std::make_unique<InputSystem>();
        if (!input->Connect(factory))
            return false;
        if (input->Init() != INIT_OK)
        {
            input->Disconnect();
            return false;
        }
        if (BlueBridge_RegisterSourceTestInterface(INPUTSYSTEM_INTERFACE_VERSION,
                                                   static_cast<IInputSystem *>(input.get())) != 1u)
        {
            input->Disconnect();
            return false;
        }
        g_input = std::move(input);
        BlueTier0Binding::Get().WriteText(BlueTier0LogLevel::Info, "SourceInput",
                                          "InputSystemVersion001 initialized: real Engine window events and "
                                          "XInput backend; Steam Input/Novint unavailable.");
        return true;
    }
    catch (const std::exception &error)
    {
        BlueTier0Binding::Get().WriteText(BlueTier0LogLevel::Error, "SourceInput", error.what());
        return false;
    }
}
void BlueBridge_PollInputSystem()
{
    if (g_input)
        g_input->PollInputState();
}
void BlueBridge_ShutdownInputSystem()
{
    if (!g_input)
        return;
    BlueBridge_UnregisterSourceTestInterface(INPUTSYSTEM_INTERFACE_VERSION, g_input.get());
    g_input->Disconnect();
    g_input.reset();
}

IInputSystem *BlueBridge_GetInputSystem()
{
    return g_input.get();
}
