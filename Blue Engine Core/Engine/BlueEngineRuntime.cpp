// Copyright (c) 2026 Error7E35 Studio
// See the repository LICENSE.txt for Blue Engine licensing terms.
bool BlueClientWantsUIInput();
bool BlueClientIsLoading();
#include "BlueEngineRuntime.h"
#include "BlueMaterialBridge.h"

#include "CrashHandler.h"
#include "RendererSystem.h"   // 间接 include bgfx/bgfx.h
#include "RenderAPI.h"
#include "CameraSystem.h"
#include "BlueVideoSettingsInternal.h"
#include "CameraTypes.h"
#include "include/Tier0.h"


// Runtime implementation / 运行时实现
//
// 中文：每帧顺序是窗口事件、输入快照、相机更新、渲染提交。来自
// 桥接层的相机/玩家/世界数据在边界复制，Engine 不保留调用方指针。
// English: Each frame processes window events, captures input, updates camera
// state, and submits rendering in that order. Camera, player, and world data
// arriving from the bridge is copied at the ABI boundary; caller pointers are
// never retained by Engine.

// windows.h 必须在所有可能间接 include bgfx 的头之后,
// 否则 windows.h 的 min/max 宏会污染 bx::min/bx::max
#include <windows.h>

#include <GLFW/glfw3.h>

#include <cstdio>
#include <atomic>
#include <iostream>
#include <cmath>
#include <mutex>
#include <typeindex>
#include <utility>
#include <new>
#include <algorithm>
#include <limits>
#include <vector>

static RenderAPI ConvertBlueRenderAPI(int api)
{
    switch (api)
    {
//-------------------------------------------------------------------------------------------------------------------------------------------------
// 这些都是Blue Engine未来预留的兼容后端
// 目前它们还处于未实现状态，Engine 只支持 D3D11、D3D12、Vulkan，OpenGL 和 Metal。
// These are compatibility backends reserved for future implementation in Blue Engine. 
// They are currently unimplemented. At present, Blue Engine only supports Direct3D 11, Direct3D 12, Vulkan, OpenGL, and Metal.
//  case BLUE_RENDER_D3D10:
//     return RenderAPI::D3D10;
//
//  case BLUE_RENDER_D3D9:
//		return RenderAPI::D3D9;
//
//  case BLUE_RENDER_D3D8:
//		return RenderAPI::D3D8;
//
//  case BLUE_RENDER_D3D7:
//		return RenderAPI::D3D7;
// 
//  case BLUE_RENDER_D3D6:
//		return RenderAPI::D3D6;
// 
//  case BLUE_RENDER_Glide:
//		return RenderAPI::Glide;
//
//-------------------------------------------------------------------------------------------------------------------------------------------------
    case BLUE_RENDER_D3D11:
        return RenderAPI::D3D11;

    case BLUE_RENDER_D3D12:
        return RenderAPI::D3D12;

    case BLUE_RENDER_VULKAN:
        return RenderAPI::Vulkan;

    case BLUE_RENDER_OPENGL:
        return RenderAPI::OpenGL;

    case BLUE_RENDER_METAL:
        return RenderAPI::Metal;

    case BLUE_RENDER_AUTO:
    default:
        return RenderAPI::Auto;
    }
}

static bool IsWindows7OrEarlier()
{
    using RtlGetVersionFn = LONG(WINAPI*)(OSVERSIONINFOW*);
    HMODULE ntdll = GetModuleHandleW(L"ntdll.dll");
    const auto rtlGetVersion = ntdll
        ? reinterpret_cast<RtlGetVersionFn>(
            GetProcAddress(ntdll, "RtlGetVersion"))
        : nullptr;
    OSVERSIONINFOW version{};
    version.dwOSVersionInfoSize = sizeof(version);
    if (!rtlGetVersion || rtlGetVersion(&version) != 0)
        return false;
    return version.dwMajorVersion < 6 ||
        (version.dwMajorVersion == 6 && version.dwMinorVersion <= 1);
}
// 检测 Windows 10 及以上版本，包括 Windows 11。
// Detect Windows 10 or later, including Windows 11.
static bool IsWindows10OrLater()
{
    using RtlGetVersionFn = LONG(WINAPI*)(OSVERSIONINFOW*);

    HMODULE ntdll = GetModuleHandleW(L"ntdll.dll");
    const auto rtlGetVersion = ntdll
        ? reinterpret_cast<RtlGetVersionFn>(
            GetProcAddress(ntdll, "RtlGetVersion"))
        : nullptr;

    OSVERSIONINFOW version{};
    version.dwOSVersionInfoSize = sizeof(version);

    if (!rtlGetVersion || rtlGetVersion(&version) != 0)
        return false;

    return version.dwMajorVersion >= 10;
}

bool BlueEngineRuntime::Init(const BlueEngineConfig* config)
{
    
    // 实体结构修改与 Engine 初始化/帧循环使用同一宿主线程。
// Entity structural changes use the Engine's host thread.
    m_entityOwnerThread = std::this_thread::get_id();
    
    if (m_initialized)
    {
        std::cout << "[BlueEngineRuntime] already initialized\n";
        return true;
    }

    m_uiOwnsPointer = false;
    m_lastEscapeDown = false;
    m_inputPrepared = false;
    Blue::Tier0::Config tier0Config{};
    tier0Config.logging.minimumLevel = Blue::Log::Level::Trace;
    tier0Config.logging.maximumFileBytes = 16ULL * 1024ULL * 1024ULL;
    tier0Config.logging.flushEveryMessage = true;
    if (!Blue::Tier0::Initialize(tier0Config))
        return false;

    // Engine 启动时通过 HAL 使用一次默认 SIMD 后端。
    // 支持 AVX-512F 且操作系统已保存 ZMM 状态时，这里会直接进入 MASM 实现。
    alignas(64) float simdLeft[16]{};
    alignas(64) float simdRight[16]{};
    alignas(64) float simdAddend[16]{};
    alignas(64) float simdResult[16]{};
    for (int index = 0; index < 16; ++index)
    {
        simdLeft[index] = static_cast<float>(index + 1);
        simdRight[index] = 2.0f;
        simdAddend[index] = 1.0f;
    }
    Blue::HAL::SIMDFusedMultiplyAddFloat32(
        simdResult, simdLeft, simdRight, simdAddend, 16);
    for (int index = 0; index < 16; ++index)
    {
        if (simdResult[index] != simdLeft[index] * 2.0f + 1.0f)
        {
            BLUE_LOG_ERROR("Engine", "Default SIMD backend validation failed");
            Blue::Tier0::Shutdown();
            return false;
        }
    }
    BLUE_LOG_INFO("Engine", "Default SIMD backend=%s Float32Lanes=%u",
        Blue::HAL::DefaultSIMDName(), Blue::HAL::DefaultSIMDFloat32LaneCount());

    // NUMA discovery belongs to HAL; Engine caches the immutable topology and
    // starts one node-aware worker fabric for ECS systems and streaming jobs.
    m_numaTopology = Blue::HAL::QueryNumaTopology();
    BLUE_LOG_INFO("NUMA", "Topology nodes=%u groups=%u logicalProcessors=%u multiNode=%s",
        static_cast<unsigned>(m_numaTopology.nodes.size()),
        m_numaTopology.processorGroupCount, m_numaTopology.logicalProcessorCount,
        m_numaTopology.numaAvailable ? "yes" : "no");
    for (const Blue::HAL::NumaNodeInfo& node : m_numaTopology.nodes)
    {
        BLUE_LOG_INFO("NUMA", "Node=%u processors=%u availableMemory=%llu MiB",
            node.id, static_cast<unsigned>(node.processors.size()),
            static_cast<unsigned long long>(node.availableMemoryBytes / (1024ULL * 1024ULL)));
    }
    if (!m_jobs.Initialize(m_numaTopology))
    {
        BLUE_LOG_ERROR("Jobs", "Could not initialize NUMA-aware worker scheduler");
        Blue::Tier0::Shutdown();
        return false;
    }

    m_entities.runtime = m_ecs.Create();
    m_entities.input = m_entities.runtime;
    m_entities.camera = m_ecs.Create();
    m_entities.player = m_ecs.Create();
    m_entities.world = m_ecs.Create();
    m_ecs.Emplace<Blue::EngineECS::RuntimeState>(m_entities.runtime);
    m_ecs.Emplace<Blue::EngineECS::InputState>(m_entities.input);
    m_ecs.Emplace<Blue::EngineECS::SchedulerTelemetry>(m_entities.runtime);
    m_ecs.Emplace<Blue::EngineECS::CameraState>(m_entities.camera);
    m_ecs.Emplace<Blue::EngineECS::PlayerState>(m_entities.player);
    m_ecs.Emplace<Blue::EngineECS::WorldState>(m_entities.world);
    RegisterSystems();

    BlueCrashHandler::Install();

    if (!ValidateConfig(config))
    {
        BLUE_FATAL("Invalid BlueEngineConfig");

        // Fatal 被抑制时，也不能继续解引用无效配置。
        // Do not dereference invalid configuration after suppression.
        return false;
    }

    const int width = config->width > 0 ? config->width : 1280;
    const int height = config->height > 0 ? config->height : 720;
    const char* title = config->title ? config->title : "Blue Engine";

    BLUE_LOG_INFO("Engine", "Runtime initialization started (%dx%d, title=%s)",
        width, height, title);

    std::cout << "[BlueEngineRuntime] init begin\n";
    std::cout << "[BlueEngineRuntime] window size: "
        << width << "x" << height << "\n";

    /*
        这里是触发崩溃测试?
        因为窗口还没建出来,CrashHandler 应退到 MessageBox
    */
    // BLUE_FATAL("Test crash before window init");

    if (!m_window.Init(width, height, title))
    {
        BLUE_FATAL("Failed to initialize main GLFW window");

        // 没有窗口时不能继续初始化窗口相关服务。
        // Window-dependent initialization cannot continue.
        return false;
    }

    /*
        窗口创建成功后,CrashHandler 可以接管主窗口
        触发崩溃测试会覆盖窗口为崩溃屏
    */
    BlueCrashHandler::SetMainWindowHandle(m_window.GetNativeHandle());

    /*
        这里是触发崩溃测试?
        应直接把崩溃屏覆盖在主窗口
    */
    // BLUE_FATAL("Test crash after window init");

    if (!InitRenderer(config))
    {
        BLUE_FATAL("Failed to initialize renderer");

        // 不让帧循环使用初始化失败的渲染器。
        // Do not enter the frame loop with an invalid renderer.
        return false;
    }

    // Reveal the native window only after bgfx owns a valid backbuffer. Startup
    // work after this point is presented by launcher.dll while physics cooks.
    BlueVideoAttach(&m_window);
    m_window.Show();

    CameraSystem::Init(
        static_cast<uint32_t>(m_window.GetWidth()),
        static_cast<uint32_t>(m_window.GetHeight())
    );

    m_ecs.Get<Blue::EngineECS::CameraState>(m_entities.camera).camera =
        CameraSystem::GetCamera();

    m_initialized = true;
    auto& runtime = m_ecs.Get<Blue::EngineECS::RuntimeState>(m_entities.runtime);
    runtime.running = true;
    runtime.frameIndex = 0;
    m_lastF8Down = false;

    BLUE_LOG_INFO("Engine", "Runtime initialization completed");
    std::cout << "[BlueEngineRuntime] init ok\n";
    OutputDebugStringA("[BlueEngineRuntime] Init OK\n");

    return true;
}

bool BlueEngineRuntime::InitRenderer(const BlueEngineConfig* config)
{
    if (!config)
        return false;

    void* nativeWindow = m_window.GetNativeHandle();

    if (!nativeWindow)
    {
        std::cout << "[BlueEngineRuntime] native window is null\n";
        return false;
    }

    RenderAPI api = ConvertBlueRenderAPI(config->renderApi);

    // Win7 has no supported D3D12 runtime. Explicitly choose D3D11 instead of
    // probing newer backends on legacy drivers. Explicit OpenGL remains valid.
    if (IsWindows7OrEarlier() &&
        (api == RenderAPI::Auto || api == RenderAPI::D3D12))
    {
        api = RenderAPI::D3D11;
        BLUE_LOG_INFO("Renderer", "Windows 7 detected; forcing Direct3D 11");
        std::cout << "[BlueEngineRuntime] Windows 7 renderer fallback: D3D11\n";
    }
    // 自动模式下，Windows 10 及以上默认使用 Direct3D 12。
    // 显式指定的其他渲染后端保持不变。
    // Default to Direct3D 12 on Windows 10 or later in Auto mode.
    // Preserve explicitly selected rendering backends.
    if (api == RenderAPI::Auto && IsWindows10OrLater())
    {
        api = RenderAPI::D3D12;

        BLUE_LOG_INFO(
            "Renderer",
            "Windows 10 or later detected; selecting Direct3D 12");

        std::cout
            << "[BlueEngineRuntime] Auto renderer: D3D12\n";
    }

    std::cout << "[BlueEngineRuntime] initializing renderer\n";

    return RendererSystem::Init(
        api,
        nativeWindow,
        static_cast<uint32_t>(m_window.GetWidth()),
        static_cast<uint32_t>(m_window.GetHeight())
    );
}

// Main loop entry. ECS systems own the phase order and declare their component
// access; main-thread-only GLFW/bgfx work is never submitted to workers.
void BlueEngineRuntime::BeginFrame()
{
    BlueCrashHandler::WaitIfCrashing();
    if (!IsRunning() || m_inputPrepared)
        return;
    TickWindow();
    if (IsRunning())
        TickInputFrame();
    m_inputPrepared = true;
}

void BlueEngineRuntime::Tick()
{
    BlueCrashHandler::WaitIfCrashing();
    // DIAG: confirm Tick is being called by the main loop
    static bool s_firstTick = true;
    if (s_firstTick)
    {
        s_firstTick = false;
        OutputDebugStringA("[BlueEngineRuntime] Tick first call\n");
    }

    if (!IsRunning())
        return;

    auto& runtime = m_ecs.Get<Blue::EngineECS::RuntimeState>(m_entities.runtime);
    m_systems.Run(m_ecs, m_jobs, m_window.GetDeltaTime(), runtime.frameIndex);
    m_inputPrepared = false;
    if (runtime.running) ++runtime.frameIndex;
}

// 没有外部相机(Source 桥没推)时,用 GLFW 键盘鼠标更新 CameraSystem 的相机
//   WASD      = 沿 forward / 左右平移
//   Space/Ctrl = 上下(+Z / -Z)
//   Shift     = 加速(×3)
//   鼠标      = 改 yaw / pitch (pitch 钳 ±89°)
void BlueEngineRuntime::TickInput(Camera& cam)
{
    if (!m_window.IsMouseCaptured() || !m_window.IsFocused())
        return;

    const float dt = static_cast<float>(m_window.GetDeltaTime());
    if (dt <= 0.0f)
        return;

    // DIAG: dump full input state every 60 frames
    static int s_tickInputCount = 0;
    if (++s_tickInputCount % 60 == 0)
    {
        double mdx = 0.0, mdy = 0.0;
        m_window.GetMouseDelta(mdx, mdy);
        char dbg[512];
        sprintf_s(dbg,
            "[BlueEngineRuntime] TickInput dt=%.4f mdx=%.2f mdy=%.2f "
            "W=%d A=%d S=%d D=%d SPACE=%d LSHIFT=%d LCTRL=%d ESC=%d\n",
            dt, mdx, mdy,
            m_window.IsKeyDown(GLFW_KEY_W),
            m_window.IsKeyDown(GLFW_KEY_A),
            m_window.IsKeyDown(GLFW_KEY_S),
            m_window.IsKeyDown(GLFW_KEY_D),
            m_window.IsKeyDown(GLFW_KEY_SPACE),
            m_window.IsKeyDown(GLFW_KEY_LEFT_SHIFT),
            m_window.IsKeyDown(GLFW_KEY_LEFT_CONTROL),
            m_window.IsKeyDown(GLFW_KEY_ESCAPE));
        OutputDebugStringA(dbg);
    }

    // 鼠标 → pitch / yaw
    double mdx = 0.0;
    double mdy = 0.0;
    m_window.GetMouseDelta(mdx, mdy);

    const float sensitivity = 0.1f; // 度 / 像素
    // bx::mtxLookAt Handedness::Left view matrix:
    //   world +Y 投到屏幕右半 (camera right axis = world +Y)
    //   world -Y 投到屏幕左半
    // 鼠标向右拖 (mdx > 0) → 玩家期望视角向屏幕右转 →
    //   forward 朝 screen right = world +Y → sy>0 → yaw 增大
    //   所以 mdx>0 → yaw 增大 → cam.yaw += mdx * sensitivity
    cam.yaw += static_cast<float>(mdx) * sensitivity;
    cam.pitch += static_cast<float>(mdy) * sensitivity;

    if (cam.pitch > 89.0f)  cam.pitch = 89.0f;
    if (cam.pitch < -89.0f) cam.pitch = -89.0f;

    // Source SDK 2013 约定 (mp/src/mathlib/mathlib_base.cpp::AngleVectors):
    //   X = forward, Y = LEFT (左手坐标系), Z = up
    //   yaw > 0 = 左转(从玩家视角)
    //   positive pitch = 俯视
    const float kPI = 3.14159265358979323846f;
    const float pitchRad = cam.pitch * kPI / 180.0f;
    const float yawRad = cam.yaw * kPI / 180.0f;
    const float cp = std::cos(pitchRad);
    const float sp = std::sin(pitchRad);
    const float cy = std::cos(yawRad);
    const float sy = std::sin(yawRad);

    // forward = (cp*cy, cp*sy, -sp)   ← 跟 Source AngleVectors 一致
    const float fx = cp * cy;
    const float fy = cp * sy;
    const float fz = -sp;

    // right 向量 (镜像后):在 Left-handed view 下 world +Y 投到屏幕右半
    //   D 按下 cam += right = (-sy, +cy, 0). yaw=0: (0, +1) → cam.y += 1 → camera 沿 +Y → screen 右
    //   → 玩家感觉 camera 向屏幕右移 ✓ (D = 右)
    //   A 按下 cam -= right = (0, -1, 0) → cam.y -= 1 → camera 沿 -Y → screen 左 ✓
    const float rx = -sy;
    const float ry = +cy;
    const float rz = 0.0f;

    float speed = 200.0f; // 单位 / 秒
    if (m_window.IsKeyDown(GLFW_KEY_LEFT_SHIFT))
        speed *= 3.0f;

    if (m_window.IsKeyDown(GLFW_KEY_W))
    {
        cam.x += fx * speed * dt;
        cam.y += fy * speed * dt;
        cam.z += fz * speed * dt;
    }
    if (m_window.IsKeyDown(GLFW_KEY_S))
    {
        cam.x -= fx * speed * dt;
        cam.y -= fy * speed * dt;
        cam.z -= fz * speed * dt;
    }
    if (m_window.IsKeyDown(GLFW_KEY_D))
    {
        cam.x += rx * speed * dt;
        cam.y += ry * speed * dt;
        cam.z += rz * speed * dt;
    }
    if (m_window.IsKeyDown(GLFW_KEY_A))
    {
        cam.x -= rx * speed * dt;
        cam.y -= ry * speed * dt;
        cam.z -= rz * speed * dt;
    }
    if (m_window.IsKeyDown(GLFW_KEY_SPACE))
        cam.z += speed * dt;
    if (m_window.IsKeyDown(GLFW_KEY_LEFT_CONTROL))
        cam.z -= speed * dt;

}

void BlueEngineRuntime::CaptureInputSnapshot()
{
    BlueInputSnapshot snapshot{};
    snapshot.size = sizeof(snapshot);
    snapshot.forwardMove =
        (m_window.IsKeyDown(GLFW_KEY_W) ? 1.0f : 0.0f) -
        (m_window.IsKeyDown(GLFW_KEY_S) ? 1.0f : 0.0f);
    snapshot.sideMove =
        (m_window.IsKeyDown(GLFW_KEY_D) ? 1.0f : 0.0f) -
        (m_window.IsKeyDown(GLFW_KEY_A) ? 1.0f : 0.0f);
    snapshot.upMove =
        (m_window.IsKeyDown(GLFW_KEY_SPACE) ? 1.0f : 0.0f) -
        (m_window.IsKeyDown(GLFW_KEY_LEFT_CONTROL) ? 1.0f : 0.0f);

    double mouseX = 0.0;
    double mouseY = 0.0;
    m_window.GetMouseDelta(mouseX, mouseY);
    snapshot.lookDelta[0] = static_cast<float>(mouseX);
    snapshot.lookDelta[1] = static_cast<float>(mouseY);
    snapshot.frameDeltaSeconds = static_cast<float>(m_window.GetDeltaTime());

    if (m_window.IsKeyDown(GLFW_KEY_SPACE))
        snapshot.buttons |= BLUE_INPUT_JUMP;
    if (m_window.IsKeyDown(GLFW_KEY_LEFT_CONTROL))
        snapshot.buttons |= BLUE_INPUT_DUCK;
    if (m_window.IsKeyDown(GLFW_KEY_LEFT_SHIFT))
        snapshot.buttons |= BLUE_INPUT_SPEED;
    // Left Alt requests Source's IN_WALK mode. Do not reduce the axis here:
    // HL2/HL2MP owns stamina, ducking and max-speed precedence.
    // 左 Alt 只表达静步意图，不在 Engine 里缩放输入轴；耐力、蹲伏与速度
    // 优先级统一交给 HL2/HL2MP 的权威移动代码处理。
    if (m_window.IsKeyDown(GLFW_KEY_LEFT_ALT))
        snapshot.buttons |= BLUE_INPUT_WALK;
    if (m_window.IsMouseButtonDown(GLFW_MOUSE_BUTTON_LEFT))
        snapshot.buttons |= BLUE_INPUT_ATTACK;
    if (m_window.IsKeyDown(GLFW_KEY_E))
        snapshot.buttons |= BLUE_INPUT_USE;

    snapshot.active = m_window.IsMouseCaptured() && m_window.IsFocused() ? 1 : 0;
    auto& input = m_ecs.Get<Blue::EngineECS::InputState>(m_entities.input);
    snapshot.sequence = ++input.nextSequence;
    input.snapshot = snapshot;

    std::lock_guard<std::mutex> lock(m_inputMutex);
    m_latestInput = snapshot;
}

void BlueEngineRuntime::ApplyExternalState()
{
    auto& cameraState = m_ecs.Get<Blue::EngineECS::CameraState>(m_entities.camera);
    auto& playerState = m_ecs.Get<Blue::EngineECS::PlayerState>(m_entities.player);

    {
        std::lock_guard<std::mutex> lock(m_cameraMutex);
        if (m_hasCamera)
        {
            cameraState.externalCamera = m_latestCamera;
            cameraState.hasExternalCamera = true;
        }
    }
    {
        std::lock_guard<std::mutex> lock(m_playerStateMutex);
        if (m_hasPlayerState)
        {
            playerState.state = m_latestPlayerState;
            playerState.hasState = true;
        }
        if (m_hasPendingPlayerSpawn)
        {
            playerState.spawn = m_pendingPlayerSpawn;
            playerState.hasSpawn = true;
        }
    }

    if (cameraState.hasExternalCamera)
    {
        const BlueCameraData& source = cameraState.externalCamera;
        Camera& camera = cameraState.camera;
        camera.x = source.origin[0];
        camera.y = source.origin[1];
        camera.z = source.origin[2];
        camera.pitch = source.angles[0];
        camera.yaw = source.angles[1];
        camera.roll = source.angles[2];
        camera.fov = source.fov;
        camera.nearZ = source.nearZ;
        camera.farZ = source.farZ;
    }
}

void BlueEngineRuntime::RenderFrame()
{
    BlueCrashHandler::WaitIfCrashing();
    // 关闭请求后停止提交，保留最后一帧菜单直到窗口销毁。
    // Stop presenting after quit, retaining the final menu frame until window destruction.
    if (!IsRunning() || m_window.IsMinimized() || !m_ecs.Get<Blue::EngineECS::RuntimeState>(m_entities.runtime).running) return;
    const auto& cameraState =
        m_ecs.Get<Blue::EngineECS::CameraState>(m_entities.camera);
    std::lock_guard<std::mutex> worldLock(m_worldMutex);
    const auto& world = m_ecs.Get<Blue::EngineECS::WorldState>(m_entities.world);

    CameraSystem::SetCamera(cameraState.camera);
    float view[16]{};
    float projection[16]{};
    CameraSystem::BuildMatrices(view, projection);

    RendererSystem::BeginFrame();
    RendererSystem::SetCameraMatrices(view, projection);
    if (world.loaded&&!BlueClientIsLoading()) RendererSystem::DrawBspMesh(world.mesh);
    // 无关卡时由 GameUI 绘制背景；主菜单与退出淡出不显示开发测试世界。
    // Without a level, GameUI owns the background; never expose the test world during menu fades.
    RendererSystem::EndFrame();
}

void BlueEngineRuntime::RegisterSystems()
{
    using namespace Blue::ECS;
    using namespace Blue::EngineECS;

    m_systems.Clear();
    m_systems.Add({ "Window", SystemPhase::Platform, ExecutionDomain::MainThread,
        Blue::Jobs::JobSystem::AnyNumaNode, {},
        SystemScheduler::Components<RuntimeState>(),
        [this](SystemContext&) { if (!m_inputPrepared) TickWindow(); } });
    m_systems.Add({ "Input", SystemPhase::Input, ExecutionDomain::MainThread,
        Blue::Jobs::JobSystem::AnyNumaNode, {},
        SystemScheduler::Components<InputState>(),
        [this](SystemContext&) { if (!m_inputPrepared) TickInputFrame(); } });
    m_systems.Add({ "ExternalState", SystemPhase::Simulation,
        ExecutionDomain::MainThread, Blue::Jobs::JobSystem::AnyNumaNode, {},
        SystemScheduler::Components<CameraState, PlayerState>(),
        [this](SystemContext&) { ApplyExternalState(); } });
    m_systems.Add({ "FreeCamera", SystemPhase::Simulation,
        ExecutionDomain::MainThread, Blue::Jobs::JobSystem::AnyNumaNode,
        SystemScheduler::Components<InputState>(),
        SystemScheduler::Components<CameraState>(),
        [this](SystemContext&)
        {
            auto& camera = m_ecs.Get<CameraState>(m_entities.camera);
            if (!camera.hasExternalCamera) TickInput(camera.camera);
            TickCameraDebug();
        } });
    m_systems.Add({ "Renderer", SystemPhase::Presentation,
        ExecutionDomain::MainThread, Blue::Jobs::JobSystem::AnyNumaNode,
        SystemScheduler::Components<CameraState, WorldState>(), {},
        [this](SystemContext&) { RenderFrame(); } });
    m_systems.Add({ "SchedulerTelemetry", SystemPhase::Presentation,
        ExecutionDomain::Worker, Blue::Jobs::JobSystem::AnyNumaNode,
        SystemScheduler::Components<RuntimeState, InputState>(),
        SystemScheduler::Components<SchedulerTelemetry>(),
        [this](SystemContext& context)
        {
            context.world.Each<RuntimeState, InputState, SchedulerTelemetry>(
                [this](Blue::ECS::Entity, RuntimeState& runtime, InputState& input,
                    SchedulerTelemetry& telemetry)
                {
                    telemetry.observedFrame = runtime.frameIndex;
                    telemetry.observedInputSequence = input.snapshot.sequence;
                    telemetry.workerCount = m_jobs.WorkerCount();
                    telemetry.numaNodeCount = m_jobs.NumaNodeCount();
                });
        },
        [](const SystemContext& context)
        {
            return context.frameIndex == 0 || (context.frameIndex % 600) == 0;
        } });

    BLUE_LOG_INFO("ECS", "World initialized: entities=%u systems=%u",
        static_cast<unsigned>(m_ecs.EntityCount()),
        static_cast<unsigned>(m_systems.SystemCount()));
}

void BlueEngineRuntime::RunStandalone()
{
    std::cout << "[BlueEngineRuntime] standalone loop begin\n";

    while (IsRunning())
    {
        Tick();
    }

    std::cout << "[BlueEngineRuntime] standalone loop end\n";
}

void BlueEngineRuntime::Shutdown()
{
    m_window.Hide();
    
    m_worldVolumesReady = false;
    m_worldVolumes.clear();
    m_volumePlanes.clear();
    
    if (!m_initialized)
    {
        m_jobs.Shutdown();
        m_systems.Clear();
        // Shutdown 前必须已经停止外部游戏调用。
        // External game calls must stop before Engine shutdown.
        m_externalEntities.clear();
        m_ecs.Clear();
        ClearWorldMeshInternal();
        BlueVideoDetach();
    RendererSystem::Shutdown();
        BlueCrashHandler::Shutdown();
        Blue::Tier0::Shutdown();
        return;
    }

    const uint64_t finalFrame = m_ecs.IsAlive(m_entities.runtime)
        ? m_ecs.Get<Blue::EngineECS::RuntimeState>(m_entities.runtime).frameIndex : 0;
    BLUE_LOG_INFO("Engine", "Runtime shutdown started at frame %llu",
        static_cast<unsigned long long>(finalFrame));
    std::cout << "[BlueEngineRuntime] shutdown begin\n";

    BlueVideoDetach();
    RendererSystem::Shutdown();

    m_window.Shutdown();

    {
        std::lock_guard<std::mutex> lock(m_cameraMutex);
        m_hasCamera = false;
        m_latestCamera = {};
    }

    {
        std::lock_guard<std::mutex> lock(m_inputMutex);
        m_latestInput = {};
    }
    {
        std::lock_guard<std::mutex> lock(m_playerStateMutex);
        m_latestPlayerState = {};
        m_hasPlayerState = false;
        m_pendingPlayerSpawn = {};
        m_hasPendingPlayerSpawn = false;
    }

    ClearWorldMeshInternal();

    m_jobs.Shutdown();
    m_systems.Clear();
    // 与 ECS 同步清空外部句柄表，避免下一轮运行继承失效句柄。
    // Clear the external handle set with the ECS so a re-init cannot inherit stale handles.
    m_externalEntities.clear();
    m_ecs.Clear();
    m_entities = {};
    m_numaTopology = {};

    m_initialized = false;
    m_lastF8Down = false;
    m_lastEscapeDown = false;
    m_inputPrepared = false;

    BlueCrashHandler::Shutdown();

    std::cout << "[BlueEngineRuntime] shutdown ok\n";
    BLUE_LOG_INFO("Engine", "Runtime shutdown completed");
    Blue::Tier0::Shutdown();
}

bool BlueEngineRuntime::IsRunning() const
{
    BlueCrashHandler::WaitIfCrashing();
    if (!m_initialized || !m_ecs.IsAlive(m_entities.runtime)) return false;
    const auto* runtime =
        m_ecs.TryGet<Blue::EngineECS::RuntimeState>(m_entities.runtime);
    return runtime && runtime->running;
}

void BlueEngineRuntime::SetCamera(const BlueCameraData* camera)
{
    if (!camera)
        return;

    if (camera->size != sizeof(BlueCameraData))
        return;

    if (!ValidateCamera(*camera))
        return;

    std::lock_guard<std::mutex> lock(m_cameraMutex);

    m_latestCamera = *camera;
    m_hasCamera = true;
}

bool BlueEngineRuntime::GetInputSnapshot(BlueInputSnapshot* snapshot) const
{
    if (!snapshot || snapshot->size != sizeof(BlueInputSnapshot) || !m_initialized)
        return false;

    std::lock_guard<std::mutex> lock(m_inputMutex);
    if (m_latestInput.size != sizeof(BlueInputSnapshot))
        return false;
    *snapshot = m_latestInput;
    return true;
}

void BlueEngineRuntime::SetPlayerState(const BluePlayerStateData* state)
{
    if (!state || state->size != sizeof(BluePlayerStateData) ||
        !ValidatePlayerState(*state))
    {
        return;
    }

    BlueCameraData camera{};
    camera.size = sizeof(camera);
    for (int index = 0; index < 3; ++index)
    {
        camera.origin[index] = state->origin[index];
        camera.angles[index] = state->viewAngles[index];
    }
    camera.fov = state->fov;
    camera.nearZ = state->nearZ;
    camera.farZ = state->farZ;
    camera.frameIndex = state->simulationTick;
    camera.valid = state->valid;
    SetCamera(&camera);

    std::lock_guard<std::mutex> lock(m_playerStateMutex);
    m_latestPlayerState = *state;
    m_hasPlayerState = true;
}

void BlueEngineRuntime::SetPlayerSpawn(const BluePlayerSpawnData* spawn)
{
    if (!spawn || spawn->size != sizeof(BluePlayerSpawnData) || !spawn->valid)
        return;
    for (int index = 0; index < 3; ++index)
    {
        if (!std::isfinite(spawn->origin[index]) || !std::isfinite(spawn->angles[index]))
            return;
    }

    {
        std::lock_guard<std::mutex> lock(m_playerStateMutex);
        m_pendingPlayerSpawn = *spawn;
        m_hasPendingPlayerSpawn = true;
    }

    // 出生点只初始化独立运行相机，不把它标记成外部玩家状态。
    Camera camera{};
    camera.x = spawn->origin[0];
    camera.y = spawn->origin[1];
    camera.z = spawn->origin[2] + 64.0f;
    camera.pitch = spawn->angles[0];
    camera.yaw = spawn->angles[1];
    camera.roll = spawn->angles[2];
    camera.fov = 90.0f;
    camera.nearZ = 1.0f;
    camera.farZ = 32768.0f;
    if (m_ecs.IsAlive(m_entities.camera))
        m_ecs.Get<Blue::EngineECS::CameraState>(m_entities.camera).camera = camera;
    BLUE_LOG_INFO("PlayerSpawn", "Spawn accepted at (%.1f, %.1f, %.1f)",
        spawn->origin[0], spawn->origin[1], spawn->origin[2]);
}

bool BlueEngineRuntime::SetWorldMesh(const BlueWorldMeshData* mesh)
{
    if (!m_initialized)
    {
        BLUE_LOG_ERROR("WorldMesh", "Rejected mesh because Engine is not initialized");
        std::cerr << "[BlueEngineRuntime] SetWorldMesh: engine not initialized\n";
        return false;
    }

    if (!mesh || mesh->size != sizeof(BlueWorldMeshData))
    {
        BLUE_LOG_ERROR("WorldMesh", "Rejected invalid world mesh descriptor");
        std::cerr << "[BlueEngineRuntime] SetWorldMesh: invalid descriptor\n";
        return false;
    }

    if (mesh->vertexCount == 0 || mesh->indexCount == 0 ||
        !mesh->vertices || !mesh->indices ||
        (mesh->indexCount % 3) != 0)
    {
        BLUE_LOG_ERROR("WorldMesh", "Rejected invalid buffers (vertices=%u indices=%u)",
            mesh->vertexCount, mesh->indexCount);
        std::cerr << "[BlueEngineRuntime] SetWorldMesh: invalid buffers\n";
        return false;
    }

    static_assert(sizeof(BlueWorldVertex) == sizeof(BspMeshVertex));
    static_assert(sizeof(BlueWorldVertex) == 16);

    const uint64_t preparationStart = Blue::HAL::MonotonicTimeNanoseconds();
    BspMeshData newMesh;
    newMesh.vertices.resize(mesh->vertexCount);
    newMesh.indices.resize(mesh->indexCount);
    newMesh.faceCountEmitted = mesh->sourceFaceCount;
    newMesh.faceCountSkipped = mesh->skippedFaceCount;
    newMesh.triCount = mesh->indexCount / 3;

    // Large BSP buffers are validated and first-touched in chunks across NUMA
    // node queues. SetWorldMesh still waits for completion, preserving the ABI
    // guarantee that caller-owned pointers may be released on return.
    std::atomic<uint32_t> firstInvalidIndex{ UINT32_MAX };
    m_jobs.ParallelFor(mesh->vertexCount, 32768,
        [&](size_t begin, size_t end)
        {
            std::memcpy(newMesh.vertices.data() + begin, mesh->vertices + begin,
                (end - begin) * sizeof(BspMeshVertex));
        });
    m_jobs.ParallelFor(mesh->indexCount, 65536,
        [&](size_t begin, size_t end)
        {
            std::memcpy(newMesh.indices.data() + begin, mesh->indices + begin,
                (end - begin) * sizeof(uint32_t));
            for (size_t index = begin; index < end; ++index)
            {
                if (mesh->indices[index] < mesh->vertexCount) continue;
                uint32_t observed = firstInvalidIndex.load(std::memory_order_relaxed);
                const uint32_t candidate = static_cast<uint32_t>(index);
                while (candidate < observed &&
                    !firstInvalidIndex.compare_exchange_weak(observed, candidate,
                        std::memory_order_relaxed)) {}
                break;
            }
        });

    const uint32_t invalidIndex = firstInvalidIndex.load(std::memory_order_relaxed);
    if (invalidIndex != UINT32_MAX)
    {
        BLUE_LOG_ERROR("WorldMesh", "Index %u references vertex %u but vertexCount=%u",
            invalidIndex, mesh->indices[invalidIndex], mesh->vertexCount);
        std::cerr << "[BlueEngineRuntime] SetWorldMesh: index out of range\n";
        return false;
    }
    const uint64_t preparationNanoseconds =
        Blue::HAL::MonotonicTimeNanoseconds() - preparationStart;

    std::lock_guard<std::mutex> worldLock(m_worldMutex);
    auto& world = m_ecs.Get<Blue::EngineECS::WorldState>(m_entities.world);
    for (int i = 0; i < 3; ++i)
    {
        world.boundsMins[i] = mesh->boundsMins[i];
        world.boundsMaxs[i] = mesh->boundsMaxs[i];
    }

    world.mesh = std::move(newMesh);
    world.loaded = true;

    // 独立运行时采用网格包围盒设置一个默认观察位置。
    Camera cam{};
    BluePlayerSpawnData spawn{};
    bool hasSpawn = false;
    {
        std::lock_guard<std::mutex> lock(m_playerStateMutex);
        spawn = m_pendingPlayerSpawn;
        hasSpawn = m_hasPendingPlayerSpawn;
    }
    if (hasSpawn)
    {
        cam.x = spawn.origin[0];
        cam.y = spawn.origin[1];
        cam.z = spawn.origin[2] + 64.0f;
        cam.pitch = spawn.angles[0];
        cam.yaw = spawn.angles[1];
        cam.roll = spawn.angles[2];
    }
    else
    {
        cam.x = (world.boundsMins[0] + world.boundsMaxs[0]) * 0.5f;
        cam.y = (world.boundsMins[1] + world.boundsMaxs[1]) * 0.5f;
        cam.z = world.boundsMaxs[2] + 200.0f;
        cam.pitch = 35.0f;
        cam.yaw = 0.0f;
        cam.roll = 0.0f;
    }
    cam.fov = 90.0f;
    cam.nearZ = 1.0f;
    cam.farZ = 32768.0f;
    m_ecs.Get<Blue::EngineECS::CameraState>(m_entities.camera).camera = cam;

    char logBuf[512];
    sprintf_s(logBuf,
        "[BlueEngineRuntime] SetWorldMesh OK: %u source faces, %u skipped, "
        "%u triangles, %zu verts, bounds mins=(%.0f,%.0f,%.0f) maxs=(%.0f,%.0f,%.0f)\n",
        world.mesh.faceCountEmitted, world.mesh.faceCountSkipped,
        world.mesh.triCount, world.mesh.vertices.size(),
        world.boundsMins[0], world.boundsMins[1], world.boundsMins[2],
        world.boundsMaxs[0], world.boundsMaxs[1], world.boundsMaxs[2]);
    OutputDebugStringA(logBuf);
    std::cout << logBuf;
    BLUE_LOG_INFO("WorldMesh", "%u triangles, %zu vertices, %u skipped source faces; "
        "NUMA preparation=%.3f ms workers=%u",
        world.mesh.triCount, world.mesh.vertices.size(), world.mesh.faceCountSkipped,
        static_cast<double>(preparationNanoseconds) / 1000000.0,
        m_jobs.WorkerCount());

    return true;
}

void BlueEngineRuntime::ClearWorldMesh()
{
    ClearWorldMeshInternal();
}

void BlueEngineRuntime::TickInputFrame()
{
    if (!IsRunning())
        return;
    const bool escapeDown = m_window.IsKeyDown(GLFW_KEY_ESCAPE);
    // Preserve pointer ownership and Escape edges when input is prepared early.
    if (BlueClientWantsUIInput())
    {
        if (m_window.IsMouseCaptured()) m_window.ToggleMouseCapture();
        m_uiOwnsPointer = true;
    }
    else if (m_uiOwnsPointer)
    {
        if (!m_window.IsMouseCaptured()) m_window.ToggleMouseCapture();
        m_uiOwnsPointer = false;
    }
    else if (escapeDown && !m_lastEscapeDown)
        m_window.ToggleMouseCapture();
    m_lastEscapeDown = escapeDown;
    CaptureInputSnapshot();
}

void BlueEngineRuntime::TickWindow()
{
    BlueVideoPump();
    m_window.PollEvents();

    if (m_window.ShouldClose())
    {
        m_window.Hide();
        std::cout << "[BlueEngineRuntime] window close requested\n";
        m_ecs.Get<Blue::EngineECS::RuntimeState>(m_entities.runtime).running = false;
        return;
    }


    const bool f8Down = m_window.IsF8Down();

    if (f8Down && !m_lastF8Down)
    {
        BLUE_FATAL("Manual crash test triggered by F8");
    }

    m_lastF8Down = f8Down;

    if (m_window.UpdateFramebufferSize())
    {
        std::cout << "[BlueEngineRuntime] framebuffer resized: "
            << m_window.GetWidth()
            << "x"
            << m_window.GetHeight()
            << "\n";

        RendererSystem::Resize(
            static_cast<uint32_t>(m_window.GetWidth()),
            static_cast<uint32_t>(m_window.GetHeight())
        );

        CameraSystem::Resize(
            static_cast<uint32_t>(m_window.GetWidth()),
            static_cast<uint32_t>(m_window.GetHeight())
        );
    }
}

void BlueEngineRuntime::TickCameraDebug()
{
    const auto& state = m_ecs.Get<Blue::EngineECS::CameraState>(m_entities.camera);
    if (!state.hasExternalCamera)
        return;

    const BlueCameraData& camera = state.externalCamera;
    const uint64_t frameIndex =
        m_ecs.Get<Blue::EngineECS::RuntimeState>(m_entities.runtime).frameIndex;

    if ((frameIndex % 120) == 0)
    {
        std::cout << "[BlueEngineRuntime] camera frame="
            << camera.frameIndex
            << " pos("
            << camera.origin[0] << ", "
            << camera.origin[1] << ", "
            << camera.origin[2] << ") ang("
            << camera.angles[0] << ", "
            << camera.angles[1] << ", "
            << camera.angles[2] << ") fov="
            << camera.fov
            << "\n";
    }
}

bool BlueEngineRuntime::ValidateConfig(const BlueEngineConfig* config) const
{
    if (!config)
        return false;

    if (config->size != sizeof(BlueEngineConfig))
        return false;

    return true;
}

bool BlueEngineRuntime::ValidateCamera(const BlueCameraData& camera) const
{
    if (!camera.valid)
        return false;

    if (!std::isfinite(camera.origin[0]) ||
        !std::isfinite(camera.origin[1]) ||
        !std::isfinite(camera.origin[2]))
    {
        return false;
    }

    if (!std::isfinite(camera.angles[0]) ||
        !std::isfinite(camera.angles[1]) ||
        !std::isfinite(camera.angles[2]))
    {
        return false;
    }

    if (!std::isfinite(camera.fov))
        return false;

    if (camera.fov <= 1.0f || camera.fov >= 179.0f)
        return false;

    if (!std::isfinite(camera.nearZ) ||
        !std::isfinite(camera.farZ))
    {
        return false;
    }

    if (camera.nearZ <= 0.0f)
        return false;

    if (camera.farZ <= camera.nearZ)
        return false;

    return true;
}

bool BlueEngineRuntime::ValidatePlayerState(const BluePlayerStateData& state) const
{
    if (!state.valid || !std::isfinite(state.fov) ||
        state.fov <= 1.0f || state.fov >= 179.0f ||
        !std::isfinite(state.nearZ) || !std::isfinite(state.farZ) ||
        state.nearZ <= 0.0f || state.farZ <= state.nearZ)
    {
        return false;
    }

    for (int index = 0; index < 3; ++index)
    {
        if (!std::isfinite(state.origin[index]) ||
            !std::isfinite(state.velocity[index]) ||
            !std::isfinite(state.viewAngles[index]))
        {
            return false;
        }
    }
    return true;
}

void BlueEngineRuntime::ClearWorldMeshInternal()
{
    BlueWorldRenderClear();
    {
        std::lock_guard<std::mutex> worldLock(m_worldMutex);
        if (m_ecs.IsAlive(m_entities.world))
            m_ecs.Get<Blue::EngineECS::WorldState>(m_entities.world) = {};
    }
    std::lock_guard<std::mutex> lock(m_playerStateMutex);
    m_pendingPlayerSpawn = {};
    m_hasPendingPlayerSpawn = false;
    if (m_ecs.IsAlive(m_entities.player))
        m_ecs.Get<Blue::EngineECS::PlayerState>(m_entities.player) = {};
}

namespace
{
    BlueEntityHandle EncodeBlueEntity(Blue::ECS::Entity entity)
    {
        return
            (static_cast<uint64_t>(entity.generation) << 32) |
            static_cast<uint64_t>(entity.index);
    }

    Blue::ECS::Entity DecodeBlueEntity(BlueEntityHandle handle)
    {
        return {
            static_cast<uint32_t>(handle & 0xFFFFFFFFull),
            static_cast<uint32_t>(handle >> 32)
        };
    }
}

BlueEntityResult BlueEngineRuntime::CreateExternalEntity(
    BlueEntityHandle* output)
{
    if (!output)
        return BlueEntityResult::InvalidArgument;

    *output = 0;

    // 先核对线程，再访问非原子的运行时状态。
    // Validate thread affinity before accessing runtime state.
    if (std::this_thread::get_id() != m_entityOwnerThread)
        return BlueEntityResult::WrongThread;

    if (!m_initialized)
        return BlueEntityResult::NotReady;

    Blue::ECS::Entity created{};
    bool allocated = false;

    try
    {
        created = m_ecs.Create();
        allocated = true;

        const BlueEntityHandle handle = EncodeBlueEntity(created);

        const auto inserted = m_externalEntities.insert(handle);

        if (!inserted.second)
        {
            m_ecs.Destroy(created);
            return BlueEntityResult::InternalError;
        }

        *output = handle;
        return BlueEntityResult::Ok;
    }
    catch (const std::bad_alloc&)
    {
        // 尚未给新实体添加组件，回收不涉及组件移动。
        // The new entity has no components yet.
        if (allocated)
            m_ecs.Destroy(created);

        return BlueEntityResult::AllocationFailed;
    }
    catch (...)
    {
        if (allocated)
            m_ecs.Destroy(created);

        return BlueEntityResult::InternalError;
    }
}

BlueEntityResult BlueEngineRuntime::DestroyExternalEntity(
    BlueEntityHandle handle)
{
    if (std::this_thread::get_id() != m_entityOwnerThread)
        return BlueEntityResult::WrongThread;

    if (!m_initialized)
        return BlueEntityResult::NotReady;

    if (handle == 0)
        return BlueEntityResult::InvalidHandle;

    const auto found = m_externalEntities.find(handle);

    if (found == m_externalEntities.end())
        return BlueEntityResult::InvalidHandle;

    const Blue::ECS::Entity entity = DecodeBlueEntity(handle);

    try
    {
        if (!m_ecs.IsAlive(entity))
        {
            // 句柄还在集合里但实体已死：销毁是幂等的，按成功处理并清理残留句柄。
            // The handle is tracked but the entity is already gone; destruction is idempotent.
            m_externalEntities.erase(found);
            return BlueEntityResult::Ok;
        }

        if (!m_ecs.Destroy(entity))
            return BlueEntityResult::InternalError;

        m_externalEntities.erase(found);
        return BlueEntityResult::Ok;
    }
    catch (...)
    {
        return BlueEntityResult::InternalError;
    }
}

BlueEntityResult BlueEngineRuntime::IsExternalEntityAlive(
    BlueEntityHandle handle,
    uint32_t* output)
{
    if (!output)
        return BlueEntityResult::InvalidArgument;

    *output = 0;

    if (std::this_thread::get_id() != m_entityOwnerThread)
        return BlueEntityResult::WrongThread;

    if (!m_initialized)
        return BlueEntityResult::NotReady;

    if (handle == 0 ||
        m_externalEntities.find(handle) == m_externalEntities.end())
    {
        return BlueEntityResult::Ok;
    }

    *output = m_ecs.IsAlive(DecodeBlueEntity(handle)) ? 1u : 0u;
    return BlueEntityResult::Ok;
}

BlueEntityResult BlueEngineRuntime::SetExternalEntityTransform(
    BlueEntityHandle handle,
    const BlueEntityTransform* input)
{
    if (!input || input->size != sizeof(BlueEntityTransform))
        return BlueEntityResult::InvalidArgument;

    if (std::this_thread::get_id() != m_entityOwnerThread)
        return BlueEntityResult::WrongThread;

    if (!m_initialized)
        return BlueEntityResult::NotReady;

    if (handle == 0 ||
        m_externalEntities.find(handle) == m_externalEntities.end())
    {
        return BlueEntityResult::InvalidHandle;
    }

    const Blue::ECS::Entity entity = DecodeBlueEntity(handle);

    if (!m_ecs.IsAlive(entity))
        return BlueEntityResult::InvalidHandle;

    BlueEntityTransform value = *input;

    for (float coordinate : value.position)
    {
        if (!std::isfinite(coordinate))
            return BlueEntityResult::InvalidArgument;
    }

    for (float scale : value.scale)
    {
        // 暂不接受零缩放或镜像缩放，避免不可逆变换。
        // Reject singular and mirrored scale in this initial API.
        if (!std::isfinite(scale) || scale <= 0.0f)
            return BlueEntityResult::InvalidArgument;
    }

    double lengthSquared = 0.0;

    for (float component : value.rotation)
    {
        if (!std::isfinite(component))
            return BlueEntityResult::InvalidArgument;

        lengthSquared +=
            static_cast<double>(component) * component;
    }

    if (!std::isfinite(lengthSquared) ||
        lengthSquared < 1.0e-12)
    {
        return BlueEntityResult::InvalidArgument;
    }

    const double inverseLength =
        1.0 / std::sqrt(lengthSquared);

    for (float& component : value.rotation)
    {
        component = static_cast<float>(
            component * inverseLength);
    }

    try
    {
        auto* component =
            m_ecs.TryGet<Blue::EngineECS::EntityTransform>(entity);

        if (!component)
        {
            component =
                &m_ecs.Emplace<Blue::EngineECS::EntityTransform>(
                    entity);
        }

        component->value = value;

        // 变换改变后，旧世界边界不能继续用于空间查询。
        // Invalidate supplied world bounds after a transform update.
        m_ecs.Remove<Blue::EngineECS::EntitySpatialBounds>(entity);

        return BlueEntityResult::Ok; 
    }
    catch (const std::bad_alloc&)
    {
        return BlueEntityResult::AllocationFailed;
    }
    catch (...)
    {
        return BlueEntityResult::InternalError;
    }
}

BlueEntityResult BlueEngineRuntime::GetExternalEntityTransform(
    BlueEntityHandle handle,
    BlueEntityTransform* output)
{
    if (!output || output->size != sizeof(BlueEntityTransform))
        return BlueEntityResult::InvalidArgument;

    if (std::this_thread::get_id() != m_entityOwnerThread)
        return BlueEntityResult::WrongThread;

    if (!m_initialized)
        return BlueEntityResult::NotReady;

    if (handle == 0 ||
        m_externalEntities.find(handle) == m_externalEntities.end())
    {
        return BlueEntityResult::InvalidHandle;
    }

    const Blue::ECS::Entity entity = DecodeBlueEntity(handle);

    // 优先采用游戏/物理服务明确提供的世界边界。
// Prefer explicitly supplied world-space bounds.

    if (!m_ecs.IsAlive(entity))
        return BlueEntityResult::InvalidHandle;

    const auto* component =
        m_ecs.TryGet<Blue::EngineECS::EntityTransform>(entity);

    if (component)
    {
        *output = component->value;
    }
    else
    {
        // 尚未写入的实体，其默认变换为单位变换。
        // An entity without a component has the identity transform.
        *output = Blue::EngineECS::EntityTransform{}.value;
    }

    return BlueEntityResult::Ok;
}

BlueEntityResult BlueEngineRuntime::CopyExternalEntitySnapshots(
    BlueEntitySnapshot* records,
    uint32_t capacity,
    uint32_t* count)
{
    if (!count)
        return BlueEntityResult::InvalidArgument;

    *count = 0;

    if ((!records && capacity != 0) ||
        (records && capacity == 0))
    {
        return BlueEntityResult::InvalidArgument;
    }

    if (std::this_thread::get_id() != m_entityOwnerThread)
        return BlueEntityResult::WrongThread;

    if (!m_initialized)
        return BlueEntityResult::NotReady;

    try
    {
        // 先剔除失效句柄，再按剩余集合生成快照。
        // Drop stale handles first; they must not fail the whole snapshot.
        for (auto it = m_externalEntities.begin(); it != m_externalEntities.end();)
        {
            if (*it == 0 || !m_ecs.IsAlive(DecodeBlueEntity(*it)))
                it = m_externalEntities.erase(it);
            else
                ++it;
        }

        const size_t required = m_externalEntities.size();

        if (required >
            static_cast<size_t>(
                (std::numeric_limits<uint32_t>::max)()))
        {
            return BlueEntityResult::InternalError;
        }

        *count = static_cast<uint32_t>(required);

        // 仅查询容量。
        // Capacity-only query.
        if (!records)
            return BlueEntityResult::Ok;

        if (capacity < required)
            return BlueEntityResult::BufferTooSmall;

        uint32_t written = 0;

        for (BlueEntityHandle handle : m_externalEntities)
        {
            const Blue::ECS::Entity entity =
                DecodeBlueEntity(handle);

            BlueEntitySnapshot snapshot{};
            snapshot.size =
                static_cast<uint32_t>(sizeof(snapshot));
            snapshot.entity = handle;

            const auto* component =
                m_ecs.TryGet<Blue::EngineECS::EntityTransform>(
                    entity);

            if (component)
            {
                snapshot.flags |= BLUE_ENTITY_HAS_TRANSFORM;
                snapshot.transform = component->value;
            }
            else
            {
                // 尚无变换组件的实体返回单位变换，
                // flags 用于区分默认值和实际组件。
                // Distinguish identity fallback from an actual component.
                snapshot.transform =
                    Blue::EngineECS::EntityTransform{}.value;
            }

            records[written++] = snapshot;
        }

        // 输出顺序稳定，便于快照比较和调试。
        // Stable ordering for snapshot comparison and diagnostics.
        if (written > 1)
        {
            std::sort(
                records,
                records + written,
                [](const BlueEntitySnapshot& left,
                    const BlueEntitySnapshot& right)
                {
                    return left.entity < right.entity;
                });
        }

        *count = written;
        return BlueEntityResult::Ok;
    }
    catch (...)
    {
        *count = 0;
        return BlueEntityResult::InternalError;
    }
}

BlueEntityResult BlueEngineRuntime::SetExternalEntityLocalBounds(
    BlueEntityHandle handle,
    const BlueEntityBounds* input)
{
    if (!input || input->size != sizeof(BlueEntityBounds))
        return BlueEntityResult::InvalidArgument;

    uint32_t alive = 0;

    const BlueEntityResult status =
        IsExternalEntityAlive(handle, &alive);

    if (status != BlueEntityResult::Ok)
        return status;

    if (!alive)
        return BlueEntityResult::InvalidHandle;

    for (int axis = 0; axis < 3; ++axis)
    {
        if (!std::isfinite(input->mins[axis]) ||
            !std::isfinite(input->maxs[axis]) ||
            input->mins[axis] > input->maxs[axis])
        {
            return BlueEntityResult::InvalidArgument;
        }
    }

    const Blue::ECS::Entity entity = DecodeBlueEntity(handle);

    try
    {
        auto* component =
            m_ecs.TryGet<Blue::EngineECS::EntityLocalBounds>(
                entity);

        if (!component)
        {
            component =
                &m_ecs.Emplace<Blue::EngineECS::EntityLocalBounds>(
                    entity);
        }

        component->value = *input;
        return BlueEntityResult::Ok;
    }
    catch (const std::bad_alloc&)
    {
        return BlueEntityResult::AllocationFailed;
    }
    catch (...)
    {
        return BlueEntityResult::InternalError;
    }
}

BlueEntityResult BlueEngineRuntime::GetExternalEntityWorldBounds(
    BlueEntityHandle handle,
    BlueEntityBounds* output)
{
    if (!output || output->size != sizeof(BlueEntityBounds))
        return BlueEntityResult::InvalidArgument;

    // 此调用同时检查线程、运行时状态及实体归属。
    // Also validates thread, runtime state and entity ownership.
    BlueEntityTransform transform{};
    transform.size =
        static_cast<uint32_t>(sizeof(transform));

    const BlueEntityResult status =
        GetExternalEntityTransform(handle, &transform);

    if (status != BlueEntityResult::Ok)
        return status;

    const Blue::ECS::Entity entity = DecodeBlueEntity(handle);

    // 优先采用游戏/物理服务明确提供的世界边界。
    // Prefer explicitly supplied world-space bounds.
    if (const auto* spatial =
        m_ecs.TryGet<Blue::EngineECS::EntitySpatialBounds>(entity))
    {
        *output = spatial->value;
        return BlueEntityResult::Ok;
    }

    const auto* component =
        m_ecs.TryGet<Blue::EngineECS::EntityLocalBounds>(entity);

    if (!component)
    {
        // 没有设置边界，不能假装已有有效碰撞范围。
        // No bounds component means bounds are not ready.
        return BlueEntityResult::NotReady;
    }

    const BlueEntityBounds& local = component->value;

    const double x = transform.rotation[0];
    const double y = transform.rotation[1];
    const double z = transform.rotation[2];
    const double w = transform.rotation[3];

    // 与 Core 的 x,y,z,w 单位四元数约定一致。
    // Rotation matrix for the Core's unit quaternion convention.
    const double rotation[3][3]{
        {
            1.0 - 2.0 * (y * y + z * z),
            2.0 * (x * y - z * w),
            2.0 * (x * z + y * w)
        },
        {
            2.0 * (x * y + z * w),
            1.0 - 2.0 * (x * x + z * z),
            2.0 * (y * z - x * w)
        },
        {
            2.0 * (x * z - y * w),
            2.0 * (y * z + x * w),
            1.0 - 2.0 * (x * x + y * y)
        }
    };

    double center[3]{};
    double extent[3]{};

    for (int axis = 0; axis < 3; ++axis)
    {
        center[axis] =
            (static_cast<double>(local.mins[axis]) +
                static_cast<double>(local.maxs[axis])) *
            0.5 * transform.scale[axis];

        extent[axis] =
            (static_cast<double>(local.maxs[axis]) -
                static_cast<double>(local.mins[axis])) *
            0.5 * transform.scale[axis];
    }

    BlueEntityBounds world{};
    world.size = static_cast<uint32_t>(sizeof(world));

    const double maximum =
        static_cast<double>((std::numeric_limits<float>::max)());

    for (int row = 0; row < 3; ++row)
    {
        double worldCenter = transform.position[row];
        double worldExtent = 0.0;

        for (int column = 0; column < 3; ++column)
        {
            worldCenter +=
                rotation[row][column] * center[column];

            worldExtent +=
                std::fabs(rotation[row][column]) * extent[column];
        }

        const double minimum = worldCenter - worldExtent;
        const double upper = worldCenter + worldExtent;

        if (!std::isfinite(minimum) ||
            !std::isfinite(upper) ||
            minimum < -maximum ||
            upper > maximum)
        {
            return BlueEntityResult::InvalidArgument;
        }

        world.mins[row] = static_cast<float>(minimum);
        world.maxs[row] = static_cast<float>(upper);
    }

    // 成功后才写入调用方缓冲区。
    // Commit output only after all axes have been validated.
    *output = world;
    return BlueEntityResult::Ok;
}

BlueEntityResult BlueEngineRuntime::QueryExternalEntitiesAABB(
    const BlueEntityBounds* query,
    BlueEntityHandle ignoreEntity,
    BlueEntityOverlap* output,
    uint32_t capacity,
    uint32_t* count)
{
    if (!count)
        return BlueEntityResult::InvalidArgument;

    *count = 0;

    if (!query || query->size != sizeof(BlueEntityBounds))
        return BlueEntityResult::InvalidArgument;

    if ((!output && capacity != 0) ||
        (output && capacity == 0))
    {
        return BlueEntityResult::InvalidArgument;
    }

    // 在写入输出前复制查询条件，避免调用方缓冲区重叠影响查询。
    // Copy query bounds before writing any caller output.
    const BlueEntityBounds search = *query;

    for (int axis = 0; axis < 3; ++axis)
    {
        if (!std::isfinite(search.mins[axis]) ||
            !std::isfinite(search.maxs[axis]) ||
            search.mins[axis] > search.maxs[axis])
        {
            return BlueEntityResult::InvalidArgument;
        }
    }

    if (std::this_thread::get_id() != m_entityOwnerThread)
        return BlueEntityResult::WrongThread;

    if (!m_initialized)
        return BlueEntityResult::NotReady;

    try
    {
        std::vector<BlueEntityOverlap> matches;

        for (auto it = m_externalEntities.begin(); it != m_externalEntities.end();)
        {
            const BlueEntityHandle handle = *it;

            // 失效句柄直接剔除，不再让整个查询失败。
            // Stale handles are pruned instead of failing the whole query.
            if (handle == 0 || !m_ecs.IsAlive(DecodeBlueEntity(handle)))
            {
                it = m_externalEntities.erase(it);
                continue;
            }
            ++it;

            if (handle == ignoreEntity)
                continue;

            const Blue::ECS::Entity entity = DecodeBlueEntity(handle);

            // 没有显式边界的实体不参与空间查询。
            // Entities without explicit bounds are not spatial candidates.
            if (!m_ecs.Has<Blue::EngineECS::EntityLocalBounds>(entity) &&
                !m_ecs.Has<Blue::EngineECS::EntitySpatialBounds>(entity))
            {
                continue;
            }

            BlueEntityBounds bounds{};
            bounds.size =
                static_cast<uint32_t>(sizeof(bounds));

            const BlueEntityResult result =
                GetExternalEntityWorldBounds(handle, &bounds);

            if (result != BlueEntityResult::Ok)
                return result;

            bool overlaps = true;

            for (int axis = 0; axis < 3; ++axis)
            {
                // 边界接触也作为候选，交给后续精确测试判断。
                // Include touching bounds as broad-phase candidates.
                if (bounds.maxs[axis] < search.mins[axis] ||
                    bounds.mins[axis] > search.maxs[axis])
                {
                    overlaps = false;
                    break;
                }
            }

            if (!overlaps)
                continue;

            BlueEntityOverlap match{};
            match.size =
                static_cast<uint32_t>(sizeof(match));
            match.entity = handle;
            match.worldBounds = bounds;

            matches.push_back(match);
        }

        if (matches.size() >
            static_cast<size_t>(
                (std::numeric_limits<uint32_t>::max)()))
        {
            return BlueEntityResult::InternalError;
        }

        *count = static_cast<uint32_t>(matches.size());

        if (!output)
            return BlueEntityResult::Ok;

        if (capacity < matches.size())
            return BlueEntityResult::BufferTooSmall;

        // 固定结果顺序，便于调试和回归比较。
        // Keep deterministic ordering for diagnostics.
        std::sort(
            matches.begin(),
            matches.end(),
            [](const BlueEntityOverlap& left,
                const BlueEntityOverlap& right)
            {
                return left.entity < right.entity;
            });

        for (size_t i = 0; i < matches.size(); ++i)
            output[i] = matches[i];

        return BlueEntityResult::Ok;
    }
    catch (const std::bad_alloc&)
    {
        *count = 0;
        return BlueEntityResult::AllocationFailed;
    }
    catch (...)
    {
        *count = 0;
        return BlueEntityResult::InternalError;
    }
}

BlueEntityResult BlueEngineRuntime::SetExternalEntitySpatialBounds(
    BlueEntityHandle handle,
    const BlueEntityBounds* bounds)
{
    if (!bounds || bounds->size != sizeof(BlueEntityBounds))
        return BlueEntityResult::InvalidArgument;

    uint32_t alive = 0;

    const BlueEntityResult status =
        IsExternalEntityAlive(handle, &alive);

    if (status != BlueEntityResult::Ok)
        return status;

    if (!alive)
        return BlueEntityResult::InvalidHandle;

    for (int axis = 0; axis < 3; ++axis)
    {
        if (!std::isfinite(bounds->mins[axis]) ||
            !std::isfinite(bounds->maxs[axis]) ||
            bounds->mins[axis] > bounds->maxs[axis])
        {
            return BlueEntityResult::InvalidArgument;
        }
    }

    const Blue::ECS::Entity entity = DecodeBlueEntity(handle);

    try
    {
        auto* component =
            m_ecs.TryGet<Blue::EngineECS::EntitySpatialBounds>(
                entity);

        if (!component)
        {
            component =
                &m_ecs.Emplace<Blue::EngineECS::EntitySpatialBounds>(
                    entity);
        }

        component->value = *bounds;
        return BlueEntityResult::Ok;
    }
    catch (const std::bad_alloc&)
    {
        return BlueEntityResult::AllocationFailed;
    }
    catch (...)
    {
        return BlueEntityResult::InternalError;
    }
}

BlueEntityResult BlueEngineRuntime::ClearExternalEntitySpatialBounds(
    BlueEntityHandle handle)
{
    uint32_t alive = 0;

    const BlueEntityResult status =
        IsExternalEntityAlive(handle, &alive);

    if (status != BlueEntityResult::Ok)
        return status;

    if (!alive)
        return BlueEntityResult::InvalidHandle;

    m_ecs.Remove<Blue::EngineECS::EntitySpatialBounds>(
        DecodeBlueEntity(handle));

    return BlueEntityResult::Ok;
}

BlueEntityResult BlueEngineRuntime::QueryExternalEntityRayCandidates(
    const BlueRayQuery* input,
    BlueRayCandidate* output,
    uint32_t capacity,
    uint32_t* count)
{
    if (!count)
        return BlueEntityResult::InvalidArgument;

    *count = 0;

    if (!input || input->size != sizeof(BlueRayQuery))
        return BlueEntityResult::InvalidArgument;

    if ((!output && capacity != 0) ||
        (output && capacity == 0))
    {
        return BlueEntityResult::InvalidArgument;
    }

    const BlueRayQuery query = *input;

    BlueEntityBounds search{};
    search.size = static_cast<uint32_t>(sizeof(search));

    for (int axis = 0; axis < 3; ++axis)
    {
        if (!std::isfinite(query.start[axis]) ||
            !std::isfinite(query.end[axis]))
        {
            return BlueEntityResult::InvalidArgument;
        }

        search.mins[axis] =
            (std::min)(query.start[axis], query.end[axis]);

        search.maxs[axis] =
            (std::max)(query.start[axis], query.end[axis]);
    }

    // 先通过已有范围查询获取候选，同时检查宿主线程和运行时状态。
    // Reuse the AABB query and its thread/runtime validation.
    uint32_t required = 0;

    BlueEntityResult result = QueryExternalEntitiesAABB(
        &search,
        query.ignoreEntity,
        nullptr,
        0,
        &required);

    if (result != BlueEntityResult::Ok)
        return result;

    if (required == 0)
        return BlueEntityResult::Ok;

    try
    {
        std::vector<BlueEntityOverlap> overlaps(required);

        uint32_t copied = 0;

        result = QueryExternalEntitiesAABB(
            &search,
            query.ignoreEntity,
            overlaps.data(),
            required,
            &copied);

        if (result != BlueEntityResult::Ok)
            return result;

        std::vector<BlueRayCandidate> candidates;
        candidates.reserve(copied);

        for (uint32_t i = 0; i < copied; ++i)
        {
            const BlueEntityOverlap& overlap = overlaps[i];
            const BlueEntityBounds& bounds = overlap.worldBounds;

            double enter = 0.0;
            double leave = 1.0;

            bool intersects = true;
            bool startsInside = true;

            for (int axis = 0; axis < 3; ++axis)
            {
                const double start = query.start[axis];
                const double end = query.end[axis];
                const double direction = end - start;

                const double minimum = bounds.mins[axis];
                const double maximum = bounds.maxs[axis];

                if (start < minimum || start > maximum)
                    startsInside = false;

                if (direction == 0.0)
                {
                    if (start < minimum || start > maximum)
                    {
                        intersects = false;
                        break;
                    }

                    continue;
                }

                double nearFraction =
                    (minimum - start) / direction;

                double farFraction =
                    (maximum - start) / direction;

                if (nearFraction > farFraction)
                    std::swap(nearFraction, farFraction);

                enter = (std::max)(enter, nearFraction);
                leave = (std::min)(leave, farFraction);

                if (enter > leave)
                {
                    intersects = false;
                    break;
                }
            }

            if (!intersects)
                continue;

            BlueRayCandidate candidate{};
            candidate.size =
                static_cast<uint32_t>(sizeof(candidate));

            candidate.entity = overlap.entity;
            candidate.enterFraction = static_cast<float>(enter);
            candidate.exitFraction = static_cast<float>(leave);

            if (startsInside)
                candidate.flags |= BLUE_RAY_START_INSIDE_BOUNDS;

            candidates.push_back(candidate);
        }

        std::sort(
            candidates.begin(),
            candidates.end(),
            [](const BlueRayCandidate& left,
                const BlueRayCandidate& right)
            {
                if (left.enterFraction != right.enterFraction)
                    return left.enterFraction < right.enterFraction;

                return left.entity < right.entity;
            });

        if (candidates.size() >
            static_cast<size_t>(
                (std::numeric_limits<uint32_t>::max)()))
        {
            return BlueEntityResult::InternalError;
        }

        *count = static_cast<uint32_t>(candidates.size());

        if (!output)
            return BlueEntityResult::Ok;

        if (capacity < candidates.size())
            return BlueEntityResult::BufferTooSmall;

        for (size_t i = 0; i < candidates.size(); ++i)
            output[i] = candidates[i];

        return BlueEntityResult::Ok;
    }
    catch (const std::bad_alloc&)
    {
        *count = 0;
        return BlueEntityResult::AllocationFailed;
    }
    catch (...)
    {
        *count = 0;
        return BlueEntityResult::InternalError;
    }
}

BlueEntityResult BlueEngineRuntime::QueryExternalEntityHullCandidates(
    const BlueHullQuery* input,
    BlueHullCandidate* output,
    uint32_t capacity,
    uint32_t* count)
{
    if (!count)
        return BlueEntityResult::InvalidArgument;

    *count = 0;

    if (!input || input->size != sizeof(BlueHullQuery))
        return BlueEntityResult::InvalidArgument;

    if ((!output && capacity != 0) ||
        (output && capacity == 0))
    {
        return BlueEntityResult::InvalidArgument;
    }

    const BlueHullQuery query = *input;

    BlueEntityBounds search{};
    search.size = static_cast<uint32_t>(sizeof(search));

    const double floatMaximum =
        static_cast<double>((std::numeric_limits<float>::max)());

    for (int axis = 0; axis < 3; ++axis)
    {
        if (!std::isfinite(query.start[axis]) ||
            !std::isfinite(query.end[axis]) ||
            !std::isfinite(query.halfExtents[axis]) ||
            query.halfExtents[axis] < 0.0f)
        {
            return BlueEntityResult::InvalidArgument;
        }

        const double minimum =
            (std::min)(
                static_cast<double>(query.start[axis]),
                static_cast<double>(query.end[axis])) -
            static_cast<double>(query.halfExtents[axis]);

        const double maximum =
            (std::max)(
                static_cast<double>(query.start[axis]),
                static_cast<double>(query.end[axis])) +
            static_cast<double>(query.halfExtents[axis]);

        if (minimum < -floatMaximum || maximum > floatMaximum)
            return BlueEntityResult::InvalidArgument;

        // 向外舍入，避免宽阶段因浮点取整漏掉边界接触。
        // Round outward to preserve broad-phase coverage.
        float lower = static_cast<float>(minimum);
        float upper = static_cast<float>(maximum);

        if (static_cast<double>(lower) > minimum)
        {
            lower = std::nextafter(
                lower,
                -(std::numeric_limits<float>::infinity)());
        }

        if (static_cast<double>(upper) < maximum)
        {
            upper = std::nextafter(
                upper,
                (std::numeric_limits<float>::infinity)());
        }

        search.mins[axis] = lower;
        search.maxs[axis] = upper;
    }

    uint32_t required = 0;

    BlueEntityResult result = QueryExternalEntitiesAABB(
        &search,
        query.ignoreEntity,
        nullptr,
        0,
        &required);

    if (result != BlueEntityResult::Ok)
        return result;

    if (required == 0)
        return BlueEntityResult::Ok;

    try
    {
        std::vector<BlueEntityOverlap> overlaps(required);

        uint32_t copied = 0;

        result = QueryExternalEntitiesAABB(
            &search,
            query.ignoreEntity,
            overlaps.data(),
            required,
            &copied);

        if (result != BlueEntityResult::Ok)
            return result;

        std::vector<BlueHullCandidate> candidates;
        candidates.reserve(copied);

        for (uint32_t i = 0; i < copied; ++i)
        {
            const BlueEntityOverlap& overlap = overlaps[i];

            double enter = 0.0;
            double leave = 1.0;

            bool intersects = true;
            bool startsOverlapping = true;

            for (int axis = 0; axis < 3; ++axis)
            {
                // Minkowski 扩张：
                // 将运动盒体简化成中心线段，将目标 AABB 扩大半尺寸。
                // Expand target bounds by the moving box's half extents.
                const double minimum =
                    static_cast<double>(
                        overlap.worldBounds.mins[axis]) -
                    static_cast<double>(query.halfExtents[axis]);

                const double maximum =
                    static_cast<double>(
                        overlap.worldBounds.maxs[axis]) +
                    static_cast<double>(query.halfExtents[axis]);

                const double start = query.start[axis];
                const double direction =
                    static_cast<double>(query.end[axis]) - start;

                if (start < minimum || start > maximum)
                    startsOverlapping = false;

                if (direction == 0.0)
                {
                    if (start < minimum || start > maximum)
                    {
                        intersects = false;
                        break;
                    }

                    continue;
                }

                double nearFraction =
                    (minimum - start) / direction;

                double farFraction =
                    (maximum - start) / direction;

                if (nearFraction > farFraction)
                    std::swap(nearFraction, farFraction);

                enter = (std::max)(enter, nearFraction);
                leave = (std::min)(leave, farFraction);

                if (enter > leave)
                {
                    intersects = false;
                    break;
                }
            }

            if (!intersects)
                continue;

            BlueHullCandidate candidate{};
            candidate.size =
                static_cast<uint32_t>(sizeof(candidate));

            candidate.entity = overlap.entity;
            candidate.enterFraction = static_cast<float>(enter);
            candidate.exitFraction = static_cast<float>(leave);

            if (startsOverlapping)
            {
                candidate.flags |=
                    BLUE_HULL_START_OVERLAPPING_BOUNDS;
            }

            candidates.push_back(candidate);
        }

        std::sort(
            candidates.begin(),
            candidates.end(),
            [](const BlueHullCandidate& left,
                const BlueHullCandidate& right)
            {
                if (left.enterFraction != right.enterFraction)
                    return left.enterFraction < right.enterFraction;

                return left.entity < right.entity;
            });

        if (candidates.size() >
            static_cast<size_t>(
                (std::numeric_limits<uint32_t>::max)()))
        {
            return BlueEntityResult::InternalError;
        }

        *count = static_cast<uint32_t>(candidates.size());

        if (!output)
            return BlueEntityResult::Ok;

        if (capacity < candidates.size())
            return BlueEntityResult::BufferTooSmall;

        for (size_t i = 0; i < candidates.size(); ++i)
            output[i] = candidates[i];

        return BlueEntityResult::Ok;
    }
    catch (const std::bad_alloc&)
    {
        *count = 0;
        return BlueEntityResult::AllocationFailed;
    }
    catch (...)
    {
        *count = 0;
        return BlueEntityResult::InternalError;
    }
}

BlueEntityResult BlueEngineRuntime::ReplaceWorldVolumes(
    const BlueVolumePlane* planes,
    uint32_t planeCount,
    const BlueWorldVolume* volumes,
    uint32_t volumeCount)
{
    if ((planeCount != 0 && !planes) ||
        (volumeCount != 0 && !volumes))
    {
        return BlueEntityResult::InvalidArgument;
    }

    if (std::this_thread::get_id() != m_entityOwnerThread)
        return BlueEntityResult::WrongThread;

    if (!m_initialized)
        return BlueEntityResult::NotReady;

    try
    {
        std::vector<BlueVolumePlane> newPlanes;
        std::vector<BlueWorldVolume> newVolumes;

        if (planeCount != 0)
            newPlanes.assign(planes, planes + planeCount);

        if (volumeCount != 0)
            newVolumes.assign(volumes, volumes + volumeCount);

        const double maximum =
            static_cast<double>(
                (std::numeric_limits<float>::max)());

        for (BlueVolumePlane& plane : newPlanes)
        {
            if (!std::isfinite(plane.normal[0]) ||
                !std::isfinite(plane.normal[1]) ||
                !std::isfinite(plane.normal[2]) ||
                !std::isfinite(plane.distance))
            {
                return BlueEntityResult::InvalidArgument;
            }

            const double x = plane.normal[0];
            const double y = plane.normal[1];
            const double z = plane.normal[2];

            const double lengthSquared =
                x * x + y * y + z * z;

            if (!std::isfinite(lengthSquared) ||
                lengthSquared < 1.0e-12)
            {
                return BlueEntityResult::InvalidArgument;
            }

            const double inverseLength =
                1.0 / std::sqrt(lengthSquared);

            const double distance =
                static_cast<double>(plane.distance) *
                inverseLength;

            if (!std::isfinite(distance) ||
                distance < -maximum ||
                distance > maximum)
            {
                return BlueEntityResult::InvalidArgument;
            }

            // 同时归一化法线和距离，保持平面不变。
            // Normalize both terms without changing the plane.
            plane.normal[0] = static_cast<float>(x * inverseLength);
            plane.normal[1] = static_cast<float>(y * inverseLength);
            plane.normal[2] = static_cast<float>(z * inverseLength);
            plane.distance = static_cast<float>(distance);
        }

        std::unordered_set<uint32_t> ids;

        for (const BlueWorldVolume& volume : newVolumes)
        {
            if (volume.planeCount < 4)
                return BlueEntityResult::InvalidArgument;

            const uint64_t end =
                static_cast<uint64_t>(volume.firstPlane) +
                static_cast<uint64_t>(volume.planeCount);

            if (end > newPlanes.size())
                return BlueEntityResult::InvalidArgument;

            if (!ids.insert(volume.id).second)
                return BlueEntityResult::InvalidArgument;
        }

        // 到此才替换，加载失败不会破坏旧地图体积数据。
        // Commit only after complete input validation.
        m_volumePlanes.swap(newPlanes);
        m_worldVolumes.swap(newVolumes);
        m_worldVolumesReady = true;

        return BlueEntityResult::Ok;
    }
    catch (const std::bad_alloc&)
    {
        return BlueEntityResult::AllocationFailed;
    }
    catch (...)
    {
        return BlueEntityResult::InternalError;
    }
}

BlueEntityResult BlueEngineRuntime::ClearWorldVolumes()
{
    if (std::this_thread::get_id() != m_entityOwnerThread)
        return BlueEntityResult::WrongThread;

    if (!m_initialized)
        return BlueEntityResult::NotReady;

    m_volumePlanes.clear();
    m_worldVolumes.clear();
    m_worldVolumesReady = false;

    return BlueEntityResult::Ok;
}

BlueEntityResult BlueEngineRuntime::QueryWorldVolumePoint(
    const float* position,
    float tolerance,
    uint32_t* ids,
    uint32_t capacity,
    uint32_t* count)
{
    if (!count)
        return BlueEntityResult::InvalidArgument;

    *count = 0;

    if (!position ||
        !std::isfinite(tolerance) ||
        tolerance < 0.0f ||
        (!ids && capacity != 0) ||
        (ids && capacity == 0))
    {
        return BlueEntityResult::InvalidArgument;
    }

    const double point[3]{
        position[0],
        position[1],
        position[2]
    };

    for (double coordinate : point)
    {
        if (!std::isfinite(coordinate))
            return BlueEntityResult::InvalidArgument;
    }

    if (std::this_thread::get_id() != m_entityOwnerThread)
        return BlueEntityResult::WrongThread;

    if (!m_initialized || !m_worldVolumesReady)
        return BlueEntityResult::NotReady;

    const auto contains = [&](const BlueWorldVolume& volume)
        {
            const size_t end =
                static_cast<size_t>(volume.firstPlane) +
                volume.planeCount;

            for (size_t i = volume.firstPlane; i < end; ++i)
            {
                const BlueVolumePlane& plane = m_volumePlanes[i];

                const double distance =
                    static_cast<double>(plane.normal[0]) * point[0] +
                    static_cast<double>(plane.normal[1]) * point[1] +
                    static_cast<double>(plane.normal[2]) * point[2] -
                    static_cast<double>(plane.distance);

                if (distance > static_cast<double>(tolerance))
                    return false;
            }

            return true;
        };

    uint32_t required = 0;

    for (const BlueWorldVolume& volume : m_worldVolumes)
    {
        if (contains(volume))
            ++required;
    }

    *count = required;

    if (!ids)
        return BlueEntityResult::Ok;

    if (capacity < required)
        return BlueEntityResult::BufferTooSmall;

    uint32_t written = 0;

    // 同一宿主线程内执行，两次扫描之间不调用外部回调。
    // No callbacks or concurrent mutations occur between these passes.
    for (const BlueWorldVolume& volume : m_worldVolumes)
    {
        if (contains(volume))
            ids[written++] = volume.id;
    }

    return BlueEntityResult::Ok;
}

BlueEntityResult BlueEngineRuntime::CastWorldVolumes(
    const BlueVolumeCast* input,
    BlueVolumeInterval* output,
    uint32_t capacity,
    uint32_t* count)
{
    if (!count)
        return BlueEntityResult::InvalidArgument;

    *count = 0;

    if (!input || input->size != sizeof(BlueVolumeCast))
        return BlueEntityResult::InvalidArgument;

    if ((!output && capacity != 0) ||
        (output && capacity == 0))
    {
        return BlueEntityResult::InvalidArgument;
    }

    const BlueVolumeCast query = *input;

    for (int axis = 0; axis < 3; ++axis)
    {
        if (!std::isfinite(query.start[axis]) ||
            !std::isfinite(query.end[axis]) ||
            !std::isfinite(query.halfExtents[axis]) ||
            query.halfExtents[axis] < 0.0f)
        {
            return BlueEntityResult::InvalidArgument;
        }
    }

    if (std::this_thread::get_id() != m_entityOwnerThread)
        return BlueEntityResult::WrongThread;

    if (!m_initialized || !m_worldVolumesReady)
        return BlueEntityResult::NotReady;

    try
    {
        std::vector<BlueVolumeInterval> intervals;

        for (const BlueWorldVolume& volume : m_worldVolumes)
        {
            double enter = 0.0;
            double leave = 1.0;

            bool intersects = true;
            bool startContained = true;
            bool startStrictlyInside = true;

            const BlueVolumePlane* entryPlane = nullptr;

            const size_t end =
                static_cast<size_t>(volume.firstPlane) +
                volume.planeCount;

            for (size_t index = volume.firstPlane;
                index < end;
                ++index)
            {
                const BlueVolumePlane& plane =
                    m_volumePlanes[index];

                double expandedDistance = plane.distance;

                // 将轴对齐运动盒体转换为对扩张体积的中心线段查询。
                // Cast the center against expanded half-spaces.
                for (int axis = 0; axis < 3; ++axis)
                {
                    expandedDistance +=
                        std::fabs(
                            static_cast<double>(plane.normal[axis])) *
                        static_cast<double>(query.halfExtents[axis]);
                }

                double startDistance = -expandedDistance;
                double endDistance = -expandedDistance;

                for (int axis = 0; axis < 3; ++axis)
                {
                    startDistance +=
                        static_cast<double>(plane.normal[axis]) *
                        static_cast<double>(query.start[axis]);

                    endDistance +=
                        static_cast<double>(plane.normal[axis]) *
                        static_cast<double>(query.end[axis]);
                }

                if (startDistance > 0.0)
                    startContained = false;

                if (startDistance >= 0.0)
                    startStrictlyInside = false;

                // 整条线段都在某个平面外侧，不可能进入该凸体。
                // Both endpoints outside one half-space reject the volume.
                if (startDistance > 0.0 && endDistance > 0.0)
                {
                    intersects = false;
                    break;
                }

                if (startDistance <= 0.0 && endDistance <= 0.0)
                {
                    // 从边界向内部移动时，保留进入面的法线。
                    // Preserve the entry normal when moving inward from a boundary.
                    if (startDistance == 0.0 &&
                        endDistance < 0.0 &&
                        enter == 0.0 &&
                        !entryPlane)
                    {
                        entryPlane = &plane;
                    }

                    continue;
                }

                const double fraction =
                    startDistance /
                    (startDistance - endDistance);

                if (startDistance > endDistance)
                {
                    if (fraction >= enter)
                    {
                        enter = fraction;
                        entryPlane = &plane;
                    }
                }
                else
                {
                    leave = (std::min)(leave, fraction);
                }

                if (enter > leave)
                {
                    intersects = false;
                    break;
                }
            }

            if (!intersects)
                continue;

            BlueVolumeInterval interval{};
            interval.size =
                static_cast<uint32_t>(sizeof(interval));
            interval.volumeId = volume.id;

            interval.enterFraction = static_cast<float>(enter);
            interval.exitFraction = static_cast<float>(leave);

            if (startContained)
                interval.flags |= BLUE_VOLUME_START_CONTAINED;

            if (startStrictlyInside)
                interval.flags |= BLUE_VOLUME_START_STRICTLY_INSIDE;

            if (entryPlane)
            {
                interval.flags |= BLUE_VOLUME_HAS_ENTRY_NORMAL;

                for (int axis = 0; axis < 3; ++axis)
                {
                    interval.entryNormal[axis] =
                        entryPlane->normal[axis];
                }

                // 返回 Core 保存的归一化原始平面距离。
                // Return the stored normalized plane distance.
                interval.entryPlaneDistance = entryPlane->distance;
            }

            intervals.push_back(interval);
        }

        std::sort(
            intervals.begin(),
            intervals.end(),
            [](const BlueVolumeInterval& left,
                const BlueVolumeInterval& right)
            {
                if (left.enterFraction != right.enterFraction)
                    return left.enterFraction < right.enterFraction;

                if (left.exitFraction != right.exitFraction)
                    return left.exitFraction > right.exitFraction;

                return left.volumeId < right.volumeId;
            });

        if (intervals.size() >
            static_cast<size_t>(
                (std::numeric_limits<uint32_t>::max)()))
        {
            return BlueEntityResult::InternalError;
        }

        *count = static_cast<uint32_t>(intervals.size());

        if (!output)
            return BlueEntityResult::Ok;

        if (capacity < intervals.size())
            return BlueEntityResult::BufferTooSmall;

        for (size_t i = 0; i < intervals.size(); ++i)
            output[i] = intervals[i];

        return BlueEntityResult::Ok;
    }
    catch (const std::bad_alloc&)
    {
        *count = 0;
        return BlueEntityResult::AllocationFailed;
    }
    catch (...)
    {
        *count = 0;
        return BlueEntityResult::InternalError;
    }
}
