// Copyright (c) 2026 Error7E35 Studio
// See the repository LICENSE.txt for Blue Engine licensing terms.

#pragma once

// GLFW window and raw input owner / GLFW 窗口与原始输入所有者
//
// 中文：本类封装引擎主窗口、帧缓冲尺寸、键盘状态和 FPS 鼠标捕获。
// 它只记录平台输入，不实现 Source 玩家移动；运行时会将快照交给桥接层。
// English: This class wraps the main window, framebuffer size, keyboard state,
// and FPS-style cursor capture. It records platform input but never implements
// Source player movement; runtime snapshots cross only through the bridge.

#include <stdint.h>

struct GLFWwindow;

class BlueWindowGLFW
{
public:
    bool Init(int width, int height, const char* title);
    void Show();
    void Hide();
    void PollEvents();
    void Shutdown();

    bool ShouldClose() const;
    // Set the close flag without destroying the live callback target.
    // 只设置关闭标记，不在活动菜单回调中销毁窗口。
    void RequestClose();

    void* GetNativeHandle() const;
    GLFWwindow* GetGLFWWindow() const;

    int GetWidth() const;
    int GetHeight() const;

    bool UpdateFramebufferSize();

    // 调试用:F8 是否按下
    bool IsF8Down() const;

    // ---- 输入 API（GLFW 已捕获的键盘/鼠标）/ Captured input API ----
    bool IsKeyDown(int glfwKey) const;
    bool IsMouseButtonDown(int glfwButton) const;
    void GetMouseDelta(double& outDX, double& outDY) const;
    double GetDeltaTime() const { return m_deltaTime; }
    bool IsFocused() const;
    bool IsMinimized() const;

    // ESC 切换：FPS 捕获 <-> 正常光标。/ ESC toggles FPS capture and normal cursor.
    void ToggleMouseCapture();
    bool IsMouseCaptured() const { return m_mouseCaptured; }

private:
    static void KeyCallbackStatic(GLFWwindow* w, int key, int scancode, int action, int mods);
    static void CursorPosCallbackStatic(GLFWwindow* w, double x, double y);
    static void FocusCallbackStatic(GLFWwindow* w, int focused);

    void InstallCallbacks();
    void UpdateDeltaTime();
    void ResetInputState();

private:
    GLFWwindow* m_window = nullptr;

    int m_width = 1280;
    int m_height = 720;

    // ---- 输入状态 ----
    static constexpr int kKeyCount = 512;

    bool m_keys[kKeyCount]{};

    double m_lastMouseX = 0.0;
    double m_lastMouseY = 0.0;
    double m_mouseDX = 0.0;
    double m_mouseDY = 0.0;
    bool m_hasLastMouse = false;

    double m_lastTime = 0.0;
    double m_deltaTime = 0.0;

    bool m_mouseCaptured = false;
};
