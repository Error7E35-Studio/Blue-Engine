// Copyright (c) 2026 Error7E35 Studio
// See the repository LICENSE.txt for Blue Engine licensing terms.

#define GLFW_EXPOSE_NATIVE_WIN32

#include <windows.h>

#include <GLFW/glfw3.h>
#include <GLFW/glfw3native.h>

#include <atomic>
#include <mutex>
#include <iostream>
#include <cmath>

#include "BlueEngineAPI.h"

#include "RendererSystem.h"
#include "BgfxRenderer.h"
#include "Camera.h"

static GLFWwindow* g_Window = nullptr;

static std::atomic<bool> g_Initialized = false;
static std::atomic<bool> g_Running = false;

static int g_WindowWidth = 1280;
static int g_WindowHeight = 720;

static std::mutex g_CameraMutex;
static BlueCameraData g_LatestCamera{};
static bool g_HasCamera = false;

static void BlueGlfwErrorCallback(int error, const char* description)
{
    std::cerr << "[BlueEngine][GLFW] Error "
        << error << ": "
        << (description ? description : "unknown")
        << std::endl;
}

static bool IsValidCamera(const BlueCameraData& cam)
{
    if (!cam.valid)
        return false;

    if (!std::isfinite(cam.origin[0]) ||
        !std::isfinite(cam.origin[1]) ||
        !std::isfinite(cam.origin[2]))
    {
        return false;
    }

    if (!std::isfinite(cam.angles[0]) ||
        !std::isfinite(cam.angles[1]) ||
        !std::isfinite(cam.angles[2]))
    {
        return false;
    }

    if (!std::isfinite(cam.fov))
        return false;

    if (cam.fov <= 1.0f || cam.fov >= 179.0f)
        return false;

    return true;
}

static RenderAPI ConvertRenderAPI(int api)
{
    // 这里根据你们自己的 RenderAPI 枚举改一下
    switch (api)
    {
    case BLUE_RENDER_D3D11:
        return RenderAPI::DX11;

    case BLUE_RENDER_D3D12:
        return RenderAPI::DX12;

    case BLUE_RENDER_VULKAN:
        return RenderAPI::Vulkan;

    case BLUE_RENDER_AUTO:
    default:
        // Preserve the default used by a fresh legacy installation.
        return RenderAPI::DX12;
    }
}

bool BlueEngine_Init(const BlueEngineConfig* config)
{
    if (g_Initialized)
        return true;

    if (!config || config->size != sizeof(BlueEngineConfig))
        return false;

    g_WindowWidth = config->width > 0 ? config->width : 1280;
    g_WindowHeight = config->height > 0 ? config->height : 720;

    glfwSetErrorCallback(BlueGlfwErrorCallback);

    if (!glfwInit())
    {
        std::cerr << "[BlueEngine] glfwInit failed\n";
        return false;
    }

    glfwWindowHint(GLFW_CLIENT_API, GLFW_NO_API);
    glfwWindowHint(GLFW_RESIZABLE, GLFW_TRUE);

    g_Window = glfwCreateWindow(
        g_WindowWidth,
        g_WindowHeight,
        config->title ? config->title : "Blue Engine",
        nullptr,
        nullptr
    );

    if (!g_Window)
    {
        std::cerr << "[BlueEngine] glfwCreateWindow failed\n";
        glfwTerminate();
        return false;
    }

    HWND hwnd = glfwGetWin32Window(g_Window);

    RenderAPI api = ConvertRenderAPI(config->renderApi);

    if (!RendererSystem::Init(api, hwnd, g_WindowWidth, g_WindowHeight))
    {
        std::cerr << "[BlueEngine] RendererSystem::Init failed\n";

        glfwDestroyWindow(g_Window);
        g_Window = nullptr;
        glfwTerminate();

        return false;
    }

    CameraSystem::Init(g_WindowWidth, g_WindowHeight);

    g_Initialized = true;
    g_Running = true;

    std::cout << "[BlueEngine] Init OK\n";

    return true;
}

void BlueEngine_SetCamera(const BlueCameraData* camera)
{
    if (!camera || camera->size != sizeof(BlueCameraData))
        return;

    if (!IsValidCamera(*camera))
        return;

    std::lock_guard<std::mutex> lock(g_CameraMutex);

    g_LatestCamera = *camera;
    g_HasCamera = true;
}

void BlueEngine_Tick()
{
    if (!g_Initialized || !g_Window)
        return;

    if (glfwWindowShouldClose(g_Window))
    {
        g_Running = false;
        return;
    }

    glfwPollEvents();

    int framebufferWidth = 0;
    int framebufferHeight = 0;

    glfwGetFramebufferSize(
        g_Window,
        &framebufferWidth,
        &framebufferHeight
    );

    if (framebufferWidth <= 0 || framebufferHeight <= 0)
        return;

    if (framebufferWidth != g_WindowWidth || framebufferHeight != g_WindowHeight)
    {
        g_WindowWidth = framebufferWidth;
        g_WindowHeight = framebufferHeight;

        RendererSystem::Resize(g_WindowWidth, g_WindowHeight);
        CameraSystem::Resize(g_WindowWidth, g_WindowHeight);
    }

    BlueCameraData camera{};
    bool hasCamera = false;

    {
        std::lock_guard<std::mutex> lock(g_CameraMutex);

        if (g_HasCamera)
        {
            camera = g_LatestCamera;
            hasCamera = true;
        }
    }

    if (hasCamera)
    {
        // 你们可以在 CameraSystem 里面加这个函数
        CameraSystem::SetFromBlueCamera(camera);
    }

    CameraSystem::Update();

    RendererSystem::BeginFrame();

    // 现在先画 debug grid / 三角形 / 坐标轴
    // 等 Source camera 跑通后，再换成 RenderQueue
    RendererSystem::DrawDebugScene();

    RendererSystem::EndFrame();
}

void BlueEngine_RunStandalone()
{
    while (BlueEngine_IsRunning())
    {
        BlueEngine_Tick();
    }
}

void BlueEngine_Shutdown()
{
    if (!g_Initialized)
        return;

    RendererSystem::Shutdown();

    if (g_Window)
    {
        glfwDestroyWindow(g_Window);
        g_Window = nullptr;
    }

    glfwTerminate();

    g_Initialized = false;
    g_Running = false;

    std::cout << "[BlueEngine] Shutdown OK\n";
}

bool BlueEngine_IsRunning()
{
    return g_Initialized && g_Running;
}
