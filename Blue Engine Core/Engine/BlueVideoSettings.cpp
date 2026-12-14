// Copyright (c) 2026 Error7E35 Studio
// See the repository LICENSE.txt for Blue Engine licensing terms.

// 窗口/视频设置的实际执行与持久化，不依赖任何游戏 SDK。
// Actual window/video application and persistence, independent of any game SDK.
#include "BlueVideoSettingsAPI.h"
#include "BlueVideoSettingsInternal.h"
#include "BlueWindowGLFW.h"
#include "RendererSystem.h"
#define GLFW_INCLUDE_NONE
#include <GLFW/glfw3.h>
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <algorithm>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <thread>

namespace {
using R = BlueEntityResult;
BlueWindowGLFW* windowOwner = nullptr;
std::thread::id owner;
BlueVideoStatus state{};
std::filesystem::path configFile;
bool saveRequested = false;
struct WindowPlacement { int x = 0, y = 0; bool valid = false; } windowedPlacement;

bool Same(const BlueVideoSettings& a, const BlueVideoSettings& b)
{
    return a.width == b.width && a.height == b.height && a.mode == b.mode &&
           a.vsync == b.vsync && a.samples == b.samples && a.refresh == b.refresh;
}
R CheckThread()
{
    if (!windowOwner) return R::NotReady;
    return owner == std::this_thread::get_id() ? R::Ok : R::WrongThread;
}
GLFWmonitor* CurrentMonitor(GLFWwindow* window)
{
    if (auto* monitor = glfwGetWindowMonitor(window)) return monitor;
    int x, y, w, h, count = 0;
    glfwGetWindowPos(window, &x, &y);
    glfwGetWindowSize(window, &w, &h);
    GLFWmonitor* best = glfwGetPrimaryMonitor();
    int64_t bestArea = -1;
    auto** monitors = glfwGetMonitors(&count);
    for (int i = 0; i < count; ++i)
    {
        int mx, my;
        glfwGetMonitorPos(monitors[i], &mx, &my);
        const auto* mode = glfwGetVideoMode(monitors[i]);
        if (!mode) continue;
        const int64_t area = int64_t((std::max)(0, (std::min)(x + w, mx + mode->width) - (std::max)(x, mx))) *
                             (std::max)(0, (std::min)(y + h, my + mode->height) - (std::max)(y, my));
        if (area > bestArea) { best = monitors[i]; bestArea = area; }
    }
    return best;
}
R __cdecl Read(BlueVideoStatus* output)
{
    const auto result = CheckThread();
    if (result != R::Ok) return result;
    if (!output || output->size != sizeof(*output)) return R::InvalidArgument;
    *output = state;
    return R::Ok;
}
R __cdecl Request(const BlueVideoSettings* settings)
{
    const auto result = CheckThread();
    if (result != R::Ok) return result;
    if (!settings || settings->size != sizeof(*settings) || settings->width < 640 ||
        settings->height < 480 || settings->width > 16384 || settings->height > 16384 ||
        uint32_t(settings->mode) > uint32_t(BlueVideoMode::Borderless) || settings->vsync > 1 ||
        settings->samples > 16 || !(state.sampleMask & (1u << settings->samples)) ||
        settings->refresh > 1000)
        return R::InvalidArgument;
    state.requested = *settings;
    state.pending = !Same(state.active, state.requested);
    state.lastResult = R::Ok;
    return R::Ok;
}
R __cdecl ConfigureFile(const wchar_t* path)
{
    const auto result = CheckThread();
    if (result != R::Ok) return result;
    if (!path || !*path) return R::InvalidArgument;
    try
    {
        configFile = path;
        std::ifstream file(configFile);
        if (!file) return std::filesystem::exists(configFile) ? R::InternalError : R::Ok;
        std::string magic;
        BlueVideoSettings loaded{sizeof(loaded)};
        uint32_t mode = 0;
        if (!(file >> magic >> loaded.width >> loaded.height >> mode >> loaded.vsync >> loaded.samples >> loaded.refresh) ||
            magic != "BlueVideo1") return R::InvalidArgument;
        loaded.mode = BlueVideoMode(mode);
        // 显卡更换后不加载已经不支持的采样数。
        // A changed GPU must not restore an unsupported sample count.
        if (loaded.samples > 16 || !(state.sampleMask & (1u << loaded.samples))) loaded.samples = 1;
        return Request(&loaded);
    }
    catch (...) { return R::InternalError; }
}
R __cdecl Save()
{
    const auto result = CheckThread();
    if (result != R::Ok) return result;
    if (configFile.empty()) return R::NotReady;
    saveRequested = true;
    return R::Ok;
}
bool WriteConfig()
{
    try
    {
        std::filesystem::create_directories(configFile.parent_path());
        auto temporary = configFile;
        temporary += L".tmp";
        std::ofstream file(temporary, std::ios::trunc);
        const auto& s = state.active;
        file << "BlueVideo1 " << s.width << ' ' << s.height << ' ' << uint32_t(s.mode) << ' '
             << s.vsync << ' ' << s.samples << ' ' << s.refresh << '\n';
        file.close();
        return !file.fail() && MoveFileExW(temporary.c_str(), configFile.c_str(),
                                         MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH);
    }
    catch (...) { return false; }
}
bool ApplyWindow(const BlueVideoSettings& requested, BlueVideoSettings& actual)
{
    auto* window = windowOwner->GetGLFWWindow();
    auto* monitor = CurrentMonitor(window);
    if (!window || !monitor) return false;
    // 采集卡常见问题：驱动列出模式却拒绝切换，或根本不提供视频模式。
    // Capture cards often advertise modes they reject, or expose no video mode.
    if (!glfwGetVideoMode(monitor))
    {
        std::cerr << "[Video] monitor reports no video mode; keeping windowed "
                  << requested.width << "x" << requested.height << "\n";

        int fallbackWidth = 0, fallbackHeight = 0;
        glfwGetFramebufferSize(window, &fallbackWidth, &fallbackHeight);

        if (fallbackWidth > 0 && fallbackHeight > 0 &&
            RendererSystem::ApplyVideoSettings(uint32_t(fallbackWidth), uint32_t(fallbackHeight),
                                               requested.vsync, requested.samples))
        {
            actual = requested;
            actual.mode = BlueVideoMode::Windowed;
            actual.width = uint32_t(fallbackWidth);
            actual.height = uint32_t(fallbackHeight);
            return true;
        }

        return false;
    }
    int x, y, width, height;
    glfwGetWindowPos(window, &x, &y);
    glfwGetWindowSize(window, &width, &height);
    auto* previousMonitor = glfwGetWindowMonitor(window);
    const int decorated = glfwGetWindowAttrib(window, GLFW_DECORATED);
    const auto* desktop = glfwGetVideoMode(monitor);
    if (!desktop) return false;
    const int desktopWidth = desktop->width, desktopHeight = desktop->height;
    const int desktopRefresh = desktop->refreshRate;
    const int previousRefresh = previousMonitor ? desktop->refreshRate : GLFW_DONT_CARE;
    // 窗口可能使用自定义尺寸；切全屏时由 GLFW 选择最近的真实显示模式。
    // A custom window size need not be a display mode; GLFW selects the closest real fullscreen mode.
    // 下方只发布实际后备缓冲尺寸，不把请求尺寸当作硬件已接受的尺寸。
    // Publish actual backbuffer dimensions below, never the unconfirmed requested size.
    const bool geometryChanged = requested.width != state.active.width || requested.height != state.active.height ||
                                 requested.mode != state.active.mode || requested.refresh != state.active.refresh;
    int windowError = GLFW_NO_ERROR;
    glfwGetError(nullptr);
    if (geometryChanged)
    {
        int mx, my;
        glfwGetMonitorPos(monitor, &mx, &my);
        if (!previousMonitor && state.active.mode == BlueVideoMode::Windowed)
            windowedPlacement = {x, y, true};
        glfwGetError(nullptr);
        glfwSetWindowAttrib(window, GLFW_DECORATED, requested.mode == BlueVideoMode::Borderless ? GLFW_FALSE : GLFW_TRUE);
        glfwSetWindowAttrib(window, GLFW_RESIZABLE, GLFW_FALSE);
        glfwSetWindowMonitor(window, requested.mode == BlueVideoMode::Fullscreen ? monitor : nullptr,
                             mx, my,
                             int(requested.width), int(requested.height),
                             requested.refresh ? int(requested.refresh) : GLFW_DONT_CARE);
        const int modeError = glfwGetError(nullptr);
        if (modeError != GLFW_NO_ERROR)
        {
            if (requested.mode != BlueVideoMode::Fullscreen)
                windowError = modeError;
            else
            {
                // 某些远程/虚拟显示驱动列出模式，却拒绝实际切换；回退到真实桌面全屏。
                // Some remote/virtual drivers advertise modes they cannot switch to; retry desktop fullscreen.
                std::cerr << "[Video] display-mode change rejected; retrying desktop fullscreen\n";
                glfwSetWindowMonitor(window, monitor, mx, my, desktopWidth, desktopHeight, desktopRefresh);
                // 成败仍由后面的 GLFW 错误及实际后备缓冲检查决定。
                // The error and actual backbuffer checks below still determine success.
            }
        }
        if (requested.mode != BlueVideoMode::Fullscreen)
        {
            // 独占全屏退出后桌面分辨率才恢复；此时再计算位置和边框占用。
            // Query placement after leaving exclusive mode, when the desktop resolution is restored.
            int areaX, areaY, areaWidth, areaHeight, left, top, right, bottom;
            glfwGetMonitorWorkarea(monitor, &areaX, &areaY, &areaWidth, &areaHeight);
            glfwGetWindowFrameSize(window, &left, &top, &right, &bottom);
            const int minX = areaX + left, minY = areaY + top;
            const int maxX = (std::max)(minX, areaX + areaWidth - int(requested.width) - right);
            const int maxY = (std::max)(minY, areaY + areaHeight - int(requested.height) - bottom);
            const bool restore = previousMonitor && requested.mode == BlueVideoMode::Windowed && windowedPlacement.valid;
            const int targetX = restore ? windowedPlacement.x : areaX + (areaWidth - int(requested.width) - left - right) / 2 + left;
            const int targetY = restore ? windowedPlacement.y : areaY + (areaHeight - int(requested.height) - top - bottom) / 2 + top;
            glfwSetWindowPos(window, (std::clamp)(targetX, minX, maxX), (std::clamp)(targetY, minY, maxY));
        }
    }
    const bool windowOK = glfwGetError(nullptr) == GLFW_NO_ERROR && windowError == GLFW_NO_ERROR;
    int fw, fh;
    glfwGetFramebufferSize(window, &fw, &fh);
    if (windowOK && fw > 0 && fh > 0 && RendererSystem::ApplyVideoSettings(uint32_t(fw), uint32_t(fh),
                                                                       requested.vsync, requested.samples))
    {
        actual = requested;
        actual.width = uint32_t(fw);
        actual.height = uint32_t(fh);
        return true;
    }
    // 不把失败请求当成当前配置，恢复窗口和后端之前的有效状态。
    // Never publish a failed request as current; restore the previous valid window/backend state.
    if (geometryChanged)
    {
        glfwSetWindowAttrib(window, GLFW_DECORATED, decorated);
        glfwSetWindowMonitor(window, previousMonitor, x, y, width, height, previousRefresh);
    }
    RendererSystem::ApplyVideoSettings(state.active.width, state.active.height,
                                       state.active.vsync, state.active.samples);
    return false;
}
const BlueVideoSettingsAPI api{sizeof(api), 1, Read, Request, ConfigureFile, Save};
}
extern "C" __declspec(dllexport)
const BlueVideoSettingsAPI* __cdecl BlueEngine_GetVideoSettingsAPI(uint32_t version, uint32_t size)
{
    return version == 1 && size == sizeof(api) ? &api : nullptr;
}
void BlueVideoAttach(BlueWindowGLFW* window)
{
    windowOwner = window;
    owner = std::this_thread::get_id();
    state = {};
    state.size = sizeof(state);
    state.ready = 1;
    state.sampleMask = RendererSystem::VideoSampleMask();
    state.active = {sizeof(BlueVideoSettings), uint32_t(window->GetWidth()), uint32_t(window->GetHeight()),
                    BlueVideoMode::Windowed, 1, 1, 0};
    state.requested = state.active;
    state.generation = 1;
    configFile.clear();
    saveRequested = false;
    windowedPlacement = {};
}
void BlueVideoPump()
{
    if (CheckThread() != R::Ok) return;
    // 最小化时后备缓冲可能不可用，等恢复后再执行已排队的模式变更。
    // A minimized backbuffer may be unavailable; defer queued changes until restoration.
    if (windowOwner->IsMinimized()) return;
    if (state.pending)
    {
        BlueVideoSettings actual{};
        state.pending = 0;
        if (ApplyWindow(state.requested, actual))
        {
            state.active = state.requested = actual;
            state.lastResult = R::Ok;
            std::cout << "[Video] applied " << actual.width << 'x' << actual.height << " mode="
                      << uint32_t(actual.mode) << " vsync=" << actual.vsync << " samples=" << actual.samples << '\n';
        }
        else
        {
            state.requested = state.active;
            state.lastResult = R::InternalError;
            std::cerr << "[Video] application failed; previous mode restored\n";
        }
        ++state.generation;
    }
    if (saveRequested)
    {
        saveRequested = false;
        if (!WriteConfig())
        {
            state.lastResult = R::InternalError;
            std::cerr << "[Video] could not save settings\n";
        }
    }
}
void BlueVideoDetach()
{
    if (saveRequested && !state.pending && !configFile.empty())
    {
        if (!WriteConfig()) std::cerr << "[Video] could not flush settings during shutdown\n";
    }
    windowOwner = nullptr;
    configFile.clear();
    state = {};
    saveRequested = false;
}
