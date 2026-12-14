// Copyright (c) 2026 Error7E35 Studio
// See the repository LICENSE.txt for Blue Engine licensing terms.

// GLFW_EXPOSE_NATIVE_WIN32 必须在 glfw3.h 之前,
// 否则 glfw3native.h 不会暴露 Win32 原生窗口句柄
#define GLFW_EXPOSE_NATIVE_WIN32

#include "BlueWindowGLFW.h"

// windows.h 必须在 GLFW/glfw3.h 之前,避免宏冲突
#include <windows.h>

#include <GLFW/glfw3.h>
#include <GLFW/glfw3native.h>

#include <cstring>
#include <cstdio>
#include <iostream>

// GLFW window implementation / GLFW 窗口实现
//
// 中文：GLFW 回调通过 window user pointer 找回所属对象，只更新定长状态表和
// 累积鼠标位移，不在回调内调用渲染或玩家逻辑。
// English: GLFW callbacks recover the owner from the window user pointer and
// update only fixed state tables or accumulated mouse deltas. They never invoke
// rendering or player logic from inside an event callback.

static void BlueGLFWErrorCallback(int error, const char* description)
{
    std::cerr << "[BlueWindowGLFW] GLFW error "
        << error << ": "
        << (description ? description : "unknown")
        << std::endl;
}

// GLFW 键盘回调：更新 m_keys[] 状态表，每次按下/抬起调用。
// GLFW key callback: update m_keys[] once per press/release transition.
void BlueWindowGLFW::KeyCallbackStatic(GLFWwindow* w, int key, int, int action, int)
{
    auto* self = reinterpret_cast<BlueWindowGLFW*>(glfwGetWindowUserPointer(w));
    if (!self)
        return;
    if (key < 0 || key >= BlueWindowGLFW::kKeyCount)
        return;
    if (action == GLFW_PRESS)
        self->m_keys[key] = true;
    else if (action == GLFW_RELEASE)
        self->m_keys[key] = false;

    // DIAG: log key state changes for movement-related keys only
    if (key == GLFW_KEY_W || key == GLFW_KEY_A || key == GLFW_KEY_S ||
        key == GLFW_KEY_D || key == GLFW_KEY_SPACE ||
        key == GLFW_KEY_LEFT_SHIFT || key == GLFW_KEY_LEFT_CONTROL ||
        key == GLFW_KEY_LEFT_ALT ||
        key == GLFW_KEY_ESCAPE)
    {
        char dbg[128];
        sprintf_s(dbg, "[BlueWindowGLFW] key=%d %s\n",
            key, action == GLFW_PRESS ? "DOWN" : "UP");
        OutputDebugStringA(dbg);
    }
}

// GLFW 鼠标回调:累计每帧鼠标移动 delta (单位:像素)
// 第一帧只记录基准位置,不产生 delta,避免启动时跳一下
void BlueWindowGLFW::CursorPosCallbackStatic(GLFWwindow* w, double x, double y)
{
    auto* self = reinterpret_cast<BlueWindowGLFW*>(glfwGetWindowUserPointer(w));
    if (!self)
        return;

    if (!self->m_mouseCaptured || !self->IsFocused())
    {
        self->m_hasLastMouse = false;
        return;
    }

    if (!self->m_hasLastMouse)
    {
        self->m_lastMouseX = x;
        self->m_lastMouseY = y;
        self->m_hasLastMouse = true;

        // DIAG: confirm cursor callback fired
        char dbg[128];
        sprintf_s(dbg, "[BlueWindowGLFW] first mouse pos=(%.1f, %.1f) capture=ON\n", x, y);
        OutputDebugStringA(dbg);
        return;
    }

    self->m_mouseDX += (x - self->m_lastMouseX);
    self->m_mouseDY += (y - self->m_lastMouseY);
    self->m_lastMouseX = x;
    self->m_lastMouseY = y;
}

// 切出/切回时清空瞬态输入，避免后台移动和重新捕获时的鼠标跳变。
// Clear transient input across activation changes to prevent stale movement and cursor jumps.
void BlueWindowGLFW::FocusCallbackStatic(GLFWwindow* w, int focused)
{
    auto* self = static_cast<BlueWindowGLFW*>(glfwGetWindowUserPointer(w));
    if (!self) return;
    if (!focused) std::memset(self->m_keys, 0, sizeof(self->m_keys));
    self->m_mouseDX = self->m_mouseDY = 0;
    self->m_hasLastMouse = false;
    self->m_lastTime = glfwGetTime();
    self->m_deltaTime = 0;
}

void BlueWindowGLFW::InstallCallbacks()
{
    if (!m_window)
        return;

    glfwSetWindowUserPointer(m_window, this);
    glfwSetKeyCallback(m_window, KeyCallbackStatic);
    glfwSetCursorPosCallback(m_window, CursorPosCallbackStatic);
    glfwSetWindowFocusCallback(m_window, FocusCallbackStatic);
}

void BlueWindowGLFW::UpdateDeltaTime()
{
    double now = glfwGetTime();
    if (m_lastTime <= 0.0)
        m_deltaTime = 0.0;
    else
        m_deltaTime = now - m_lastTime;
    m_lastTime = now;
}

void BlueWindowGLFW::ResetInputState()
{
    std::memset(m_keys, 0, sizeof(m_keys));
    m_mouseDX = 0.0;
    m_mouseDY = 0.0;
    m_hasLastMouse = false;
    m_lastMouseX = 0.0;
    m_lastMouseY = 0.0;
    m_lastTime = 0.0;   // 第一帧 UpdateDeltaTime 看到 0 就会把 dt 设成 0
    m_deltaTime = 0.0;
    m_mouseCaptured = false;
}

// 初始化 GLFW + 创建窗口 + 注册输入回调 + 默认 FPS 风格捕获鼠标
bool BlueWindowGLFW::Init(int width, int height, const char* title)
{
    m_width = width > 0 ? width : 1280;
    m_height = height > 0 ? height : 720;

    ResetInputState();

    glfwSetErrorCallback(BlueGLFWErrorCallback);

    if (!glfwInit())
    {
        std::cerr << "[BlueWindowGLFW] glfwInit failed\n";
        return false;
    }

    glfwWindowHint(GLFW_CLIENT_API, GLFW_NO_API);
    // 固定用户窗口尺寸，同时 GLFW/Win32 去掉最大化和可拖动边框。
    // Fixed user sizing removes Win32 maximize and thick-frame styles.
    glfwWindowHint(GLFW_RESIZABLE, GLFW_FALSE);
    glfwWindowHint(GLFW_MAXIMIZED, GLFW_FALSE);
    // Keep the Win32 surface hidden until bgfx has a valid backbuffer. This
    // avoids exposing an unpainted white client area on slow/legacy drivers.
    // bgfx 建立有效后备缓冲前不显示窗口，避免旧驱动上暴露白屏。
    glfwWindowHint(GLFW_VISIBLE, GLFW_FALSE);

    m_window = glfwCreateWindow(
        m_width,
        m_height,
        title ? title : "Blue Engine",
        nullptr,
        nullptr
    );

    if (!m_window)
    {
        std::cerr << "[BlueWindowGLFW] glfwCreateWindow failed\n";
        glfwTerminate();
        return false;
    }

    // 独占全屏窗口失焦时 GLFW 默认会自动最小化；崩溃界面需要窗口保持可见。
    // GLFW minimizes a fullscreen window when it loses focus; the crash screen
    // needs the window to stay visible.
    glfwSetWindowAttrib(m_window, GLFW_AUTO_ICONIFY, GLFW_FALSE);

    InstallCallbacks();

    // 采集卡/虚拟显示会改变显示器列表与模式；启动时记录全部显示器和实际
    // 后备缓冲，便于判断窗口落在哪块屏、是否被 DPI 缩放。
    // Capture cards and virtual displays change the monitor list and modes;
    // record every monitor and the real framebuffer at startup.
    {
        int monitorCount = 0;
        GLFWmonitor** monitors = glfwGetMonitors(&monitorCount);
        GLFWmonitor* primary = glfwGetPrimaryMonitor();

        for (int index = 0; index < monitorCount; ++index)
        {
            int mx = 0, my = 0;
            glfwGetMonitorPos(monitors[index], &mx, &my);
            const GLFWvidmode* mode = glfwGetVideoMode(monitors[index]);
            const char* name = glfwGetMonitorName(monitors[index]);
            std::cerr << "[Display] monitor " << index << " name=" << (name ? name : "?")
                      << " pos=" << mx << "," << my
                      << " mode=" << (mode ? mode->width : 0) << "x" << (mode ? mode->height : 0)
                      << "@" << (mode ? mode->refreshRate : 0)
                      << (monitors[index] == primary ? " primary" : "") << "\n";
        }

        int windowWidth = 0, windowHeight = 0, framebufferWidth = 0, framebufferHeight = 0;
        glfwGetWindowSize(m_window, &windowWidth, &windowHeight);
        glfwGetFramebufferSize(m_window, &framebufferWidth, &framebufferHeight);
        std::cerr << "[Display] window=" << windowWidth << "x" << windowHeight
                  << " framebuffer=" << framebufferWidth << "x" << framebufferHeight << "\n";
    }

    // 默认 FPS 风格:隐藏并捕获鼠标
    glfwSetInputMode(m_window, GLFW_CURSOR, GLFW_CURSOR_DISABLED);
    if (glfwRawMouseMotionSupported())
    {
        glfwSetInputMode(m_window, GLFW_RAW_MOUSE_MOTION, GLFW_TRUE);
    }
    m_mouseCaptured = true;

    // DIAG: confirm Init succeeded
    OutputDebugStringA("[BlueWindowGLFW] Init OK\n");

    return true;
}

void BlueWindowGLFW::Show()
{
    if (m_window)
        glfwShowWindow(m_window);
}

void BlueWindowGLFW::Hide()
{
    if (!m_window) return;
    // 保留 HWND 到 GPU 关闭完成，但不暴露后端清屏/销毁期间的颜色。
    // Keep HWND alive for GPU teardown while hiding backend clears and destruction frames.
    glfwSetInputMode(m_window, GLFW_CURSOR, GLFW_CURSOR_NORMAL);
    m_mouseCaptured = false;
    glfwSetWindowAttrib(m_window, GLFW_AUTO_ICONIFY, GLFW_FALSE);
    // GLFW 对独占全屏的 HideWindow 不执行操作，Win32 主窗口仍需显式隐藏。
    // GLFW ignores HideWindow for fullscreen windows; hide the retained native HWND explicitly.
    if (glfwGetWindowMonitor(m_window))
        ::ShowWindow(glfwGetWin32Window(m_window), SW_HIDE);
    else
        glfwHideWindow(m_window);
}

bool BlueWindowGLFW::IsF8Down() const
{
    if (!m_window)
        return false;
    return glfwGetKey(m_window, GLFW_KEY_F8) == GLFW_PRESS;
}

bool BlueWindowGLFW::IsKeyDown(int glfwKey) const
{
    if (!m_window)
        return false;
    if (glfwKey < 0 || glfwKey >= kKeyCount)
        return false;
    return m_keys[glfwKey];
}

bool BlueWindowGLFW::IsMouseButtonDown(int glfwButton) const
{
    return m_window && glfwGetMouseButton(m_window, glfwButton) == GLFW_PRESS;
}

bool BlueWindowGLFW::IsFocused() const
{
    return m_window && !IsMinimized() && glfwGetWindowAttrib(m_window, GLFW_FOCUSED) == GLFW_TRUE;
}

bool BlueWindowGLFW::IsMinimized() const
{
    return m_window && glfwGetWindowAttrib(m_window, GLFW_ICONIFIED) == GLFW_TRUE;
}

void BlueWindowGLFW::GetMouseDelta(double& outDX, double& outDY) const
{
    outDX = m_mouseDX;
    outDY = m_mouseDY;
}

// ESC 调用:在 FPS 风格鼠标捕获 ↔ 正常光标 之间切换
// 切回捕获时丢弃之前的鼠标 delta,避免跳变
void BlueWindowGLFW::ToggleMouseCapture()
{
    if (!m_window)
        return;

    m_mouseCaptured = !m_mouseCaptured;

    glfwSetInputMode(
        m_window,
        GLFW_CURSOR,
        m_mouseCaptured ? GLFW_CURSOR_DISABLED : GLFW_CURSOR_NORMAL
    );

    // 切回捕获态时丢弃已有的鼠标 delta,避免跳变
    m_mouseDX = 0.0;
    m_mouseDY = 0.0;
    m_hasLastMouse = false;

    // DIAG: log to debugger instead of stdout (GUI subsystem has no console)
    char dbg[128];
    sprintf_s(dbg, "[BlueWindowGLFW] mouse capture %s\n",
        m_mouseCaptured ? "ON" : "OFF");
    OutputDebugStringA(dbg);
}

// 主循环每帧调用一次:
//   1. 清零上一帧累计的鼠标 delta
//   2. 更新 deltaTime (上一帧到现在的时间)
//   3. glfwPollEvents 触发所有待处理回调
void BlueWindowGLFW::PollEvents()
{
    // DIAG: confirm main loop is running
    static bool s_firstPoll = true;
    if (s_firstPoll)
    {
        s_firstPoll = false;
        OutputDebugStringA("[BlueWindowGLFW] PollEvents first call\n");
    }

    // 上一帧累计的 delta 在 PollEvents 起点清零
    m_mouseDX = 0.0;
    m_mouseDY = 0.0;

    // 先算 deltaTime 再 poll 事件:dt 表示从上一帧到现在的时长
    UpdateDeltaTime();

    glfwPollEvents();
}

void BlueWindowGLFW::Shutdown()
{
    if (m_window)
    {
        glfwDestroyWindow(m_window);
        m_window = nullptr;
    }
    glfwTerminate();

    ResetInputState();
}

bool BlueWindowGLFW::ShouldClose() const
{
    if (!m_window)
        return true;
    return glfwWindowShouldClose(m_window);
}

void* BlueWindowGLFW::GetNativeHandle() const
{
    if (!m_window)
        return nullptr;
    return glfwGetWin32Window(m_window);
}

GLFWwindow* BlueWindowGLFW::GetGLFWWindow() const
{
    return m_window;
}

int BlueWindowGLFW::GetWidth() const
{
    return m_width;
}

int BlueWindowGLFW::GetHeight() const
{
    return m_height;
}

bool BlueWindowGLFW::UpdateFramebufferSize()
{
    if (!m_window)
        return false;

    int width = 0;
    int height = 0;

    glfwGetFramebufferSize(m_window, &width, &height);

    if (width <= 0 || height <= 0)
        return false;

    if (width == m_width && height == m_height)
        return false;

    m_width = width;
    m_height = height;

    return true;
}

void BlueWindowGLFW::RequestClose()
{
    if (m_window)
    {
        // GLFW 允许跨线程设置关闭标记；隐藏窗口留给宿主线程的 Tick/Shutdown。
        // GLFW permits this flag from other threads; Tick/Shutdown hide on the owner thread.
        glfwSetWindowShouldClose(m_window, GLFW_TRUE);
    }
}
