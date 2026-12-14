// Copyright (c) 2026 Error7E35 Studio
// See the repository LICENSE.txt for Blue Engine licensing terms.

#include "BluePlatformInputAPI.h"
#include "BlueWorldServicesInternal.h"
#ifndef NOMINMAX
#define NOMINMAX
#endif
#define WIN32_LEAN_AND_MEAN
#include <Windows.h>
#include <windowsx.h>
#include <commctrl.h>
#include <Xinput.h>
#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <map>
#include <memory>
#include <mutex>
#include <new>
#include <vector>
#pragma comment(lib, "user32.lib")
#pragma comment(lib, "comctl32.lib")
// Defined by the runtime forwarding unit; no SDK/window objects cross this boundary.
void *BlueGetInputHostWindow();
namespace
{
using R = BlueEntityResult;
int32_t Clamp(int64_t n)
{
    return int32_t(std::clamp(n, int64_t(INT32_MIN), int64_t(INT32_MAX)));
}
uint32_t Tick()
{
    return GetTickCount();
}
struct PadAPI
{
    HMODULE dll = nullptr;
    decltype(&XInputGetState) read = nullptr;
    decltype(&XInputSetState) write = nullptr;
    void Load()
    {
        if (dll)
            return;
        for (const auto *name : {L"xinput1_4.dll", L"xinput9_1_0.dll"})
        {
            dll = LoadLibraryExW(name, nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
            if (!dll)
                continue;
            read = reinterpret_cast<decltype(read)>(GetProcAddress(dll, "XInputGetState"));
            write = reinterpret_cast<decltype(write)>(GetProcAddress(dll, "XInputSetState"));
            if (read && write)
                return;
            FreeLibrary(dll);
            dll = nullptr;
        }
    }
    ~PadAPI()
    {
        if (dll)
            FreeLibrary(dll);
    }
};
struct Context
{
    DWORD owner = GetCurrentThreadId();
    HWND window = nullptr;
    bool enabled = true, pump = false, joystick = false, diagonal = true, console = false, skip = false;
    bool focus = false, hasMouse = false;
    int primary = -1, active = -1;
    int64_t rawX = 0, rawY = 0, wheelRemainder = 0;
    uint32_t motors = 0;
    BluePlatformInputState state{};
    std::array<uint8_t, BLUE_PLATFORM_BUTTONS> physical{};
    std::array<int32_t, BLUE_PLATFORM_ANALOGS> values{};
    std::vector<BluePlatformEvent> pending, published;
    PadAPI pads;
    Context()
    {
        state.size = sizeof(state);
        state.enabled = 1;
        state.padUser = -1;
        pending.reserve(512);
        published.reserve(512);
    }
    bool Owner() const
    {
        return owner == GetCurrentThreadId();
    }
    void Event(uint32_t kind, int code = 0, int value = 0, int delta = 0, int extra = 0)
    {
        if (pending.size() >= 65536)
        {
            state.overflow = 1;
            return;
        }
        pending.push_back({kind, Tick(), code, value, delta, extra});
    }
    void Button(unsigned code, bool down)
    {
        if (code >= physical.size() || (physical[code] != 0) == down)
            return;
        physical[code] = down ? 1 : 0;
        Event(down ? BLUE_INPUT_PRESS : BLUE_INPUT_RELEASE, int(code));
    }
    void Analog(unsigned code, int32_t value)
    {
        if (code >= values.size() || values[code] == value)
            return;
        const int32_t delta = Clamp(int64_t(value) - values[code]);
        values[code] = value;
        Event(BLUE_INPUT_ANALOG, int(code), value, delta);
    }
    void ReleaseKeys()
    {
        for (unsigned n = 0; n < physical.size(); ++n)
            Button(n, false);
        rawX = rawY = 0;
        hasMouse = false;
    }
    void StopRumble()
    {
        if (!pads.write)
            return;
        XINPUT_VIBRATION v{};
        for (DWORD user = 0; user < 4; ++user)
            if (motors & (1u << user))
                pads.write(user, &v);
        motors = 0;
    }
    void Clear()
    {
        StopRumble();
        physical = {};
        values = {};
        pending.clear();
        published.clear();
        rawX = rawY = wheelRemainder = 0;
        hasMouse = false;
        const auto polls = state.polls, tick = state.tick;
        state = {};
        state.size = sizeof(state);
        state.polls = polls;
        state.tick = tick;
        state.enabled = enabled;
        state.consoleText = console;
        state.skipControllers = skip;
        state.padUser = -1;
        active = -1;
    }
    void Detach();
    ~Context()
    {
        Detach();
        StopRumble();
    }
};
struct StoreType
{
    std::recursive_mutex mutex;
    uint64_t next = 1;
    std::map<uint64_t, std::unique_ptr<Context>> contexts;
};
StoreType &Store()
{
    static StoreType s;
    return s;
}
template <class F> R Call(uint64_t id, F &&f) noexcept
{
    try
    {
        std::lock_guard<std::recursive_mutex> lock(Store().mutex);
        auto i = Store().contexts.find(id);
        if (i == Store().contexts.end())
            return R::InvalidHandle;
        if (!i->second->Owner())
            return R::NotReady;
        return f(*i->second);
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
unsigned Key(WPARAM key, LPARAM param)
{
    const bool extended = (param & (1ll << 24)) != 0;
    const unsigned scan = (unsigned(param) >> 16) & 255;
    if (!extended)
    {
        switch (scan)
        {
        case 0x47:
            return VK_NUMPAD7;
        case 0x48:
            return VK_NUMPAD8;
        case 0x49:
            return VK_NUMPAD9;
        case 0x4b:
            return VK_NUMPAD4;
        case 0x4c:
            return VK_NUMPAD5;
        case 0x4d:
            return VK_NUMPAD6;
        case 0x4f:
            return VK_NUMPAD1;
        case 0x50:
            return VK_NUMPAD2;
        case 0x51:
            return VK_NUMPAD3;
        case 0x52:
            return VK_NUMPAD0;
        case 0x53:
            return VK_DECIMAL;
        }
    }
    if (key == VK_SHIFT)
        return MapVirtualKeyW(scan, MAPVK_VSC_TO_VK_EX);
    if (key == VK_CONTROL)
        return extended ? VK_RCONTROL : VK_LCONTROL;
    if (key == VK_MENU)
        return extended ? VK_RMENU : VK_LMENU;
    if (key == VK_RETURN && extended)
        return 258;
    return unsigned(key);
}
void Capture(Context &c, UINT message, WPARAM wp, LPARAM lp)
{
    if (message == WM_SETFOCUS)
    {
        c.focus = true;
        c.hasMouse = false;
        return;
    }
    if (message == WM_KILLFOCUS)
    {
        c.focus = false;
        c.ReleaseKeys();
        c.StopRumble();
        return;
    }
    if (message == WM_CLOSE)
    {
        c.Event(BLUE_INPUT_QUIT);
        return;
    }
    if (!c.enabled)
        return;
    if (message == WM_KEYDOWN || message == WM_SYSKEYDOWN)
    {
        const auto key = Key(wp,lp);
        if (lp & (1ll << 30))
            c.Event(BLUE_INPUT_REPEAT,int(key));
        else
            c.Button(key,true);
        return;
    }
    if (message == WM_KEYUP || message == WM_SYSKEYUP)
    {
        c.Button(Key(wp, lp), false);
        return;
    }
    switch (message)
    {
    case WM_CHAR:
        // WM_CHAR 是布局/输入法处理后的 UTF-16 字符，不从 VK 猜测文字。
        // WM_CHAR carries translated UTF-16; never guess text from virtual keys.
        c.Event(BLUE_INPUT_TEXT,int(wp));
        break;
    case WM_LBUTTONDOWN:
    case WM_LBUTTONUP:
    case WM_LBUTTONDBLCLK:
    case WM_RBUTTONDOWN:
    case WM_RBUTTONUP:
    case WM_RBUTTONDBLCLK:
    case WM_MBUTTONDOWN:
    case WM_MBUTTONUP:
    case WM_MBUTTONDBLCLK:
    case WM_XBUTTONDOWN:
    case WM_XBUTTONUP:
    case WM_XBUTTONDBLCLK: {
        unsigned code =
            message >= WM_XBUTTONDOWN
                ? (GET_XBUTTON_WPARAM(wp) == XBUTTON1 ? VK_XBUTTON1 : VK_XBUTTON2)
                : (message >= WM_MBUTTONDOWN ? VK_MBUTTON
                                             : (message >= WM_RBUTTONDOWN ? VK_RBUTTON : VK_LBUTTON));
        const bool up = message == WM_LBUTTONUP || message == WM_RBUTTONUP || message == WM_MBUTTONUP ||
                        message == WM_XBUTTONUP;
        c.Button(code, !up);
        if (message == WM_LBUTTONDBLCLK || message == WM_RBUTTONDBLCLK || message == WM_MBUTTONDBLCLK ||
            message == WM_XBUTTONDBLCLK)
            c.Event(BLUE_INPUT_DOUBLE, code);
        break;
    }
    case WM_MOUSEMOVE: {
        const int x = GET_X_LPARAM(lp), y = GET_Y_LPARAM(lp);
        const bool changed = !c.hasMouse || x != c.values[0] || y != c.values[1];
        c.Analog(0, x);
        c.Analog(1, y);
        c.hasMouse = true;
        if (changed)
            c.Event(BLUE_INPUT_ANALOG, 2, x, y);
        break;
    }
    case WM_MOUSEWHEEL: {
        c.wheelRemainder += GET_WHEEL_DELTA_WPARAM(wp);
        const int64_t steps = c.wheelRemainder / WHEEL_DELTA;
        c.wheelRemainder %= WHEEL_DELTA;
        if (steps)
        {
            c.Analog(3, Clamp(int64_t(c.values[3]) + steps));
            for (int64_t n = 0; n < (std::min)(std::abs(steps), int64_t(1024)); ++n)
            {
                const unsigned key = steps > 0 ? 256 : 257;
                c.Button(key, true);
                c.Button(key, false);
            }
        }
        break;
    }
    case WM_INPUT: {
        if (!c.focus || GET_RAWINPUT_CODE_WPARAM(wp) != RIM_INPUT)
            break;
        UINT bytes = 0;
        if (GetRawInputData(reinterpret_cast<HRAWINPUT>(lp), RID_INPUT, nullptr, &bytes,
                            sizeof(RAWINPUTHEADER)) != 0 ||
            bytes > 1024 * 1024)
            break;
        std::vector<uint8_t> data(bytes);
        if (bytes < sizeof(RAWINPUTHEADER) ||
            GetRawInputData(reinterpret_cast<HRAWINPUT>(lp), RID_INPUT, data.data(), &bytes,
                            sizeof(RAWINPUTHEADER)) != bytes)
            break;
        const auto *raw = reinterpret_cast<const RAWINPUT *>(data.data());
        if (raw->header.dwType == RIM_TYPEMOUSE && !(raw->data.mouse.usFlags & MOUSE_MOVE_ABSOLUTE))
        {
            c.rawX = Clamp(c.rawX + raw->data.mouse.lLastX);
            c.rawY = Clamp(c.rawY + raw->data.mouse.lLastY);
        }
        break;
    }
    }
}
LRESULT CALLBACK WindowProc(HWND window, UINT message, WPARAM wp, LPARAM lp, UINT_PTR subclassId,
                            DWORD_PTR data)
{
    auto *c = reinterpret_cast<Context *>(data);
    try
    {
        std::lock_guard<std::recursive_mutex> lock(Store().mutex);
        Capture(*c, message, wp, lp);
    }
    catch (...)
    {
        c->state.overflow = 1;
    }
    if (message == WM_NCDESTROY)
    {
        RemoveWindowSubclass(window, WindowProc, subclassId);
        c->window = nullptr;
        c->focus = false;
    }
    // Always chain, including WM_INPUT: the original GLFW procedure owns raw-input cleanup.
    return DefSubclassProc(window, message, wp, lp);
}
void Context::Detach()
{
    if (window)
    {
        RemoveWindowSubclass(window, WindowProc, reinterpret_cast<UINT_PTR>(this));
        window = nullptr;
    }
    focus = false;
    Clear();
}
void SamplePad(Context &c)
{
    if (c.console || c.skip)
    {
        c.state.padCount = 0;
        return;
    }
    c.pads.Load();
    int selected = -1;
    XINPUT_STATE input{};
    if (c.pads.read)
        for (int n = 0; n < 4; ++n)
        {
            if (c.primary >= 0 && n != c.primary)
                continue;
            if (c.pads.read(n, &input) == ERROR_SUCCESS)
            {
                selected = n;
                break;
            }
        }
    if (selected != c.active)
    {
        if (c.active >= 0)
        {
            c.Event(BLUE_INPUT_PAD_REMOVED, c.active);
            c.StopRumble();
        }
        for (unsigned n = 272; n < 320; ++n)
            c.Button(n, false);
        if (selected >= 0)
            c.Event(BLUE_INPUT_PAD_ADDED, selected);
        c.active = selected;
    }
    c.state.padCount = selected >= 0 ? 1u : 0u;
    c.state.padUser = selected;
    if (selected < 0 || !c.focus || !c.joystick)
    {
        for (unsigned n = 272; n < 320; ++n)
            c.Button(n, false);
        for (unsigned n = 4; n < 10; ++n)
            c.Analog(n, 0);
        return;
    }
    const WORD bits = input.Gamepad.wButtons;
    constexpr WORD buttons[]{XINPUT_GAMEPAD_A,
                             XINPUT_GAMEPAD_B,
                             XINPUT_GAMEPAD_X,
                             XINPUT_GAMEPAD_Y,
                             XINPUT_GAMEPAD_LEFT_SHOULDER,
                             XINPUT_GAMEPAD_RIGHT_SHOULDER,
                             XINPUT_GAMEPAD_BACK,
                             XINPUT_GAMEPAD_START,
                             XINPUT_GAMEPAD_LEFT_THUMB,
                             XINPUT_GAMEPAD_RIGHT_THUMB};
    for (unsigned n = 0; n < 10; ++n)
        c.Button(272 + n, (bits & buttons[n]) != 0);
    bool pov[4]{bool(bits & XINPUT_GAMEPAD_DPAD_UP), bool(bits & XINPUT_GAMEPAD_DPAD_RIGHT),
                bool(bits & XINPUT_GAMEPAD_DPAD_DOWN), bool(bits & XINPUT_GAMEPAD_DPAD_LEFT)};
    if (!c.diagonal)
    {
        bool kept = false;
        for (bool &value : pov)
            if (value)
            {
                if (kept)
                    value = false;
                kept = true;
            }
    }
    for (unsigned n = 0; n < 4; ++n)
        c.Button(304 + n, pov[n]);
    const auto dead = [](SHORT x, int threshold) { return std::abs(int(x)) <= threshold ? 0 : int(x); };
    const int lx = dead(input.Gamepad.sThumbLX, XINPUT_GAMEPAD_LEFT_THUMB_DEADZONE),
              ly = -dead(input.Gamepad.sThumbLY, XINPUT_GAMEPAD_LEFT_THUMB_DEADZONE);
    const int rx = dead(input.Gamepad.sThumbRX, XINPUT_GAMEPAD_RIGHT_THUMB_DEADZONE),
              ry = -dead(input.Gamepad.sThumbRY, XINPUT_GAMEPAD_RIGHT_THUMB_DEADZONE);
    const int lt = input.Gamepad.bLeftTrigger > XINPUT_GAMEPAD_TRIGGER_THRESHOLD
                       ? int(input.Gamepad.bLeftTrigger) * 32768 / 255
                       : 0;
    const int rt = input.Gamepad.bRightTrigger > XINPUT_GAMEPAD_TRIGGER_THRESHOLD
                       ? int(input.Gamepad.bRightTrigger) * 32768 / 255
                       : 0;
    const int axes[]{lx, ly, lt - rt, rx, ry, 0};
    for (unsigned n = 0; n < 6; ++n)
        c.Analog(4 + n, axes[n]);
    for (unsigned n = 0; n < 6; ++n)
    {
        c.Button(308 + n * 2, axes[n] > 16384);
        c.Button(309 + n * 2, axes[n] < -16384);
    }
}
void Publish(Context &c, bool poll)
{
    if (poll)
    {
        ++c.state.polls;
        c.state.tick = Tick();
        c.state.delta[0] = c.state.delta[1] = c.state.delta[2] = 0;
        for (auto &d : c.state.delta)
            d = 0;
        c.published.clear();
    }
    if (c.enabled)
    {
        std::copy(c.physical.begin(), c.physical.end(), c.state.down);
        for (const auto &e : c.pending)
        {
            if ((e.kind == BLUE_INPUT_PRESS || e.kind == BLUE_INPUT_RELEASE) &&
                unsigned(e.code) < BLUE_PLATFORM_BUTTONS)
                (e.kind == BLUE_INPUT_PRESS ? c.state.pressed : c.state.released)[e.code] = e.tick;
            if (e.kind == BLUE_INPUT_ANALOG && unsigned(e.code) < BLUE_PLATFORM_ANALOGS && e.code != 2)
                c.state.delta[e.code] = Clamp(int64_t(c.state.delta[e.code]) + e.delta);
        }
        std::copy(c.values.begin(), c.values.end(), c.state.analog);
    }
    if (c.published.size() + c.pending.size() > 65536)
    {
        c.state.overflow = 1;
        c.pending.resize(65536 - c.published.size());
    }
    c.published.insert(c.published.end(), c.pending.begin(), c.pending.end());
    c.pending.clear();
    c.state.focused = c.focus ? 1u : 0u;
    c.state.enabled = c.enabled ? 1u : 0u;
}
R __cdecl Create(uint64_t *out)
{
    if (!out)
        return R::InvalidArgument;
    *out = 0;
    try
    {
        std::lock_guard<std::recursive_mutex> lock(Store().mutex);
        if (!Store().next)
            return R::InternalError;
        auto c = std::make_unique<Context>();
        const auto id = Store().next;
        Store().contexts.emplace(id, std::move(c));
        ++Store().next;
        *out = id;
        return R::Ok;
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
R __cdecl Destroy(uint64_t id)
{
    return Call(id, [&](Context &) {
        Store().contexts.erase(id);
        return R::Ok;
    });
}
R __cdecl Attach(uint64_t id, void *ptr)
{
    return Call(id, [&](Context &c) {
        HWND w = static_cast<HWND>(ptr);
        if (w == c.window)
            return R::Ok;
        if (w && (!IsWindow(w) || GetWindowThreadProcessId(w, nullptr) != c.owner))
            return R::InvalidArgument;
        c.Detach();
        if (!w)
            return R::Ok;
        // 每个消费者有独立子类 ID，VGUI 和游戏输入可观察同一窗口。
        // Each consumer has its own subclass ID, allowing VGUI and game input to observe the same window.
        if (!SetWindowSubclass(w, WindowProc, reinterpret_cast<UINT_PTR>(&c),
                               reinterpret_cast<DWORD_PTR>(&c)))
            return R::InternalError;
        c.window = w;
        c.focus = GetFocus() == w || IsChild(w, GetFocus());
        return R::Ok;
    });
}
R __cdecl Enable(uint64_t id, uint32_t enabled)
{
    if (enabled > 1)
        return R::InvalidArgument;
    return Call(id, [&](Context &c) {
        if (c.enabled != bool(enabled))
        {
            if (enabled)
                c.Clear();
            else
                c.StopRumble();
            c.enabled = enabled != 0;
            c.state.enabled = enabled;
        }
        return R::Ok;
    });
}
R __cdecl Pump(uint64_t id, uint32_t enabled)
{
    if (enabled > 1)
        return R::InvalidArgument;
    return Call(id, [&](Context &c) {
        c.pump = enabled != 0;
        return R::Ok;
    });
}
R __cdecl Poll(uint64_t id)
{
    return Call(id, [&](Context &c) {
        if (c.pump && c.window)
        {
            MSG msg;
            while (PeekMessageW(&msg, c.window, 0, 0, PM_REMOVE))
            {
                if (msg.message == WM_QUIT)
                {
                    c.Event(BLUE_INPUT_QUIT);
                    PostQuitMessage(int(msg.wParam));
                    break;
                }
                TranslateMessage(&msg);
                DispatchMessageW(&msg);
            }
        }
        if (c.enabled)
        {
            for (unsigned n = 0; n < 3; ++n)
                c.Button(259 + n,
                         (GetKeyState(n == 0 ? VK_CAPITAL : (n == 1 ? VK_NUMLOCK : VK_SCROLL)) & 1) != 0);
            SamplePad(c);
        }
        Publish(c, true);
        return R::Ok;
    });
}
R __cdecl Sample(uint64_t id)
{
    return Call(id, [&](Context &c) {
        if (c.enabled)
            SamplePad(c);
        Publish(c, false);
        return R::Ok;
    });
}
R __cdecl Read(uint64_t id, BluePlatformInputState *out)
{
    if (!out || out->size != sizeof(*out))
        return R::InvalidArgument;
    return Call(id, [&](Context &c) {
        *out = c.state;
        return R::Ok;
    });
}
R __cdecl Events(uint64_t id, BluePlatformEvent *out, uint32_t capacity, uint32_t *count)
{
    if (!count || (!out && capacity))
        return R::InvalidArgument;
    return Call(id, [&](Context &c) {
        *count = uint32_t(c.published.size());
        if (capacity < *count)
            return R::BufferTooSmall;
        if (*count)
            std::copy(c.published.begin(), c.published.end(), out);
        return R::Ok;
    });
}
R __cdecl Post(uint64_t id, const BluePlatformEvent *e)
{
    if (!e || e->kind != BLUE_INPUT_USER || e->code < 1000)
        return R::InvalidArgument;
    return Call(id, [&](Context &c) {
        if (c.pending.size() >= 65536)
            return R::NotReady;
        c.pending.push_back(*e);
        return R::Ok;
    });
}
R __cdecl Reset(uint64_t id)
{
    return Call(id, [&](Context &c) {
        c.Clear();
        return R::Ok;
    });
}
R __cdecl Raw(uint64_t id, int32_t *x, int32_t *y, uint32_t *available)
{
    if (!x || !y || !available)
        return R::InvalidArgument;
    return Call(id, [&](Context &c) {
        *x = *y = 0;
        *available = 0;
        UINT n = 0;
        if (GetRegisteredRawInputDevices(nullptr, &n, sizeof(RAWINPUTDEVICE)) == UINT(-1))
            return R::InternalError;
        if (n > 4096)
            return R::InternalError;
        std::vector<RAWINPUTDEVICE> devices(n);
        if (n && GetRegisteredRawInputDevices(devices.data(), &n, sizeof(RAWINPUTDEVICE)) == UINT(-1))
            return R::InternalError;
        for (const auto &d : devices)
            if (d.usUsagePage == 1 && d.usUsage == 2 && d.hwndTarget == c.window && c.window)
                *available = 1;
        if (*available && c.enabled && c.focus)
        {
            *x = Clamp(c.rawX);
            *y = Clamp(c.rawY);
        }
        c.rawX = c.rawY = 0;
        return R::Ok;
    });
}
R __cdecl Cursor(uint64_t id, int32_t x, int32_t y)
{
    return Call(id, [&](Context &c) {
        if (!c.window)
            return R::NotReady;
        POINT p{x, y};
        if (!ClientToScreen(c.window, &p) || !SetCursorPos(p.x, p.y))
            return R::InternalError;
        return R::Ok;
    });
}
R __cdecl SleepInput(uint64_t id, int32_t milliseconds)
{
    if (milliseconds < -1)
        return R::InvalidArgument;
    const auto valid = Call(id, [](Context &) { return R::Ok; });
    if (valid != R::Ok)
        return valid;
    // Waiting must not hold the global registry lock and stall another input owner.
    const DWORD wait = MsgWaitForMultipleObjectsEx(
        0, nullptr, milliseconds < 0 ? INFINITE : DWORD(milliseconds), QS_ALLINPUT, MWMO_INPUTAVAILABLE);
    return wait == WAIT_FAILED ? R::InternalError : R::Ok;
}
R __cdecl Joystick(uint64_t id, uint32_t enabled, uint32_t diagonal)
{
    if ((enabled > 1 && enabled != UINT32_MAX) || (diagonal > 1 && diagonal != UINT32_MAX))
        return R::InvalidArgument;
    return Call(id, [&](Context &c) {
        if (enabled != UINT32_MAX)
            c.joystick = enabled != 0;
        if (diagonal != UINT32_MAX)
            c.diagonal = diagonal != 0;
        if (enabled == 0)
        {
            c.StopRumble();
            for (unsigned n = 272; n < 320; ++n)
                c.Button(n, false);
            for (unsigned n = 4; n < 10; ++n)
                c.Analog(n, 0);
        }
        return R::Ok;
    });
}
R __cdecl Primary(uint64_t id, int32_t user)
{
    if (user < -1 || user > 3)
        return R::InvalidArgument;
    return Call(id, [&](Context &c) {
        if (c.primary != user)
            c.StopRumble();
        c.primary = user;
        return R::Ok;
    });
}
R __cdecl Rumble(uint64_t id, float left, float right, int32_t user)
{
    if (!std::isfinite(left) || !std::isfinite(right) || left < 0 || left > 1 || right < 0 || right > 1 ||
        user < -1 || user > 3)
        return R::InvalidArgument;
    return Call(id, [&](Context &c) {
        if (left == 0 && right == 0 && user < 0)
        {
            c.StopRumble();
            return R::Ok;
        }
        if (c.console || c.skip || !c.joystick)
            return R::NotReady;
        c.pads.Load();
        if (!c.pads.write)
            return R::NotReady;
        if (user < 0)
            user = c.active;
        if (user < 0 || (c.primary >= 0 && user != c.primary))
            return R::NotReady;
        XINPUT_VIBRATION v{};
        if (c.enabled && c.focus)
        {
            v.wLeftMotorSpeed = WORD(std::lround(left * 65535));
            v.wRightMotorSpeed = WORD(std::lround(right * 65535));
        }
        const auto r = c.pads.write(DWORD(user), &v);
        if (r == ERROR_SUCCESS)
        {
            if (v.wLeftMotorSpeed || v.wRightMotorSpeed)
                c.motors |= 1u << user;
            else
                c.motors &= ~(1u << user);
        }
        return r == ERROR_SUCCESS ? R::Ok
                                  : (r == ERROR_DEVICE_NOT_CONNECTED ? R::NotReady : R::InternalError);
    });
}
R __cdecl Configure(uint64_t id, const BluePlatformInputOptions *options)
{
    if (!options || options->size != sizeof(*options) ||
        (options->consoleText > 1 && options->consoleText != UINT32_MAX) ||
        (options->skipControllers > 1 && options->skipControllers != UINT32_MAX) ||
        (options->novintPure > 1 && options->novintPure != UINT32_MAX))
        return R::InvalidArgument;
    return Call(id, [&](Context &c) {
        if (options->novintPure == 1)
            return R::NotReady;
        if (options->consoleText != UINT32_MAX)
            c.console = options->consoleText != 0;
        if (options->skipControllers != UINT32_MAX)
            c.skip = options->skipControllers != 0;
        c.state.consoleText = c.console;
        c.state.skipControllers = c.skip;
        if (c.console || c.skip)
        {
            c.StopRumble();
            for (unsigned n = 272; n < 320; ++n)
                c.Button(n, false);
            for (unsigned n = 4; n < 10; ++n)
                c.Analog(n, 0);
            c.active = -1;
            c.state.padCount = 0;
            c.state.padUser = -1;
        }
        return R::Ok;
    });
}
const BluePlatformInputAPI api{sizeof(BluePlatformInputAPI),
                               1,
                               &BlueGetInputHostWindow,
                               &Create,
                               &Destroy,
                               &Attach,
                               &Enable,
                               &Pump,
                               &Poll,
                               &Sample,
                               &Read,
                               &Events,
                               &Post,
                               &Reset,
                               &Raw,
                               &Cursor,
                               &SleepInput,
                               &Joystick,
                               &Primary,
                               &Rumble,
                               &Configure};
} // namespace
BLUE_WORLD_SERVICE_EXPORT const BluePlatformInputAPI *__cdecl BlueEngine_GetPlatformInputAPI(uint32_t v,
                                                                                             uint32_t s)
{
    return v == api.version && s == api.size ? &api : nullptr;
}
void BlueResetPlatformInput()
{
    std::lock_guard<std::recursive_mutex> lock(Store().mutex);
    for (auto i = Store().contexts.begin(); i != Store().contexts.end();)
        if (i->second->Owner())
            i = Store().contexts.erase(i);
        else
            ++i;
}
