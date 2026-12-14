// Copyright (c) 2026 Error7E35 Studio
// See the repository LICENSE.txt for Blue Engine licensing terms.

#include "BgfxRenderer.h"
#include "BlueUICanvasInternal.h"
#include "BlueWorldRenderInternal.h"
#include "BlueClientSceneAPI.h"
#include "BlueDebugOverlayGPU.h"
#include "BlueDeviceEventsAPI.h"
#include "BlueRenderContextAPI.h"
#include "BlueScreenNoticeLayout.h"
#include "BlueBgfxDeviceLifecycle.h"

#include "BlueEngineVersion.h"

#include <bgfx/bgfx.h>
#include <bgfx/platform.h>

#include <bx/math.h>

// Keep windows.h after bgfx/bx headers so Win32 min/max macros cannot affect
// their templates.
#include <windows.h>

#include <filesystem>
#include <span>
#include <iostream>
#include <fstream>
#include <vector>
#include <string>
#include <cstring>

#include "BspMesh.h"


// bgfx backend implementation / bgfx 后端实现
//
// 中文：所有 bgfx API 都集中在本翻译单元，后端类型不会穿过 Engine 稳定边界。
// 句柄由本类创建并按依赖逆序销毁；Init 的任意失败点都必须留下可安全 Shutdown
// 的状态。CPU 网格由 Runtime 持有，本类只在 DrawBspMesh 期间借用，并复制到
// transient buffer，绝不跨帧保存 vector 指针。BeginFrame 准备 view，Draw*
// 只提交命令，EndFrame 统一绘制水印并推进 bgfx::frame。这个严格生命周期也
// 保证笔记本显卡初始化失败、窗口最小化或崩溃清理时不会发生二次访问冲突。
// English: Every bgfx call is confined to this translation unit so backend types
// never cross the stable Engine boundary. Handles are created here and destroyed
// in reverse dependency order; every partial Init state remains safe to Shutdown.
// Runtime owns CPU meshes and DrawBspMesh copies borrowed data into transient
// buffers without retaining vector pointers. BeginFrame prepares the view, draw
// calls submit work, and EndFrame adds the watermark and advances bgfx::frame.

namespace
{
// 当前引擎只有一个 bgfx 渲染器实例。
// 采集器必须在原生设备释放前停止。
// The engine owns one bgfx renderer instance.
// Stop this collector before releasing the native device.

} // namespace

struct DebugVertex
{
    float x;
    float y;
    float z;
    uint32_t color;
};

bgfx::RendererType::Enum BgfxRenderer::ConvertRendererType(RenderAPI api)
{
    // Auto 返回 Count，按 bgfx 约定表示自动选择；强制值保持一一映射。
    // Auto returns Count per bgfx convention; forced values map one-to-one.
    switch (api)
    {
    case RenderAPI::D3D11:
        return bgfx::RendererType::Direct3D11;

    case RenderAPI::D3D12:
        return bgfx::RendererType::Direct3D12;

    case RenderAPI::Vulkan:
        return bgfx::RendererType::Vulkan;

    case RenderAPI::OpenGL:
        return bgfx::RendererType::OpenGL;

    case RenderAPI::Metal:
        return bgfx::RendererType::Metal;

    case RenderAPI::Auto:
    default:
        return bgfx::RendererType::Count;
    }
}

static std::filesystem::path GetExecutableDirectory()
{
    // Do not use the process working directory here. Launching from Visual
    // Studio, a shortcut, or another process may give the engine an arbitrary
    // CWD, while the deployed shader directory always lives beside betest.exe.
    std::vector<wchar_t> path(260);
    for (;;)
    {
        const DWORD length = GetModuleFileNameW(nullptr, path.data(), static_cast<DWORD>(path.size()));
        if (length == 0)
            return {};
        if (length < path.size() - 1)
            return std::filesystem::path(path.data(), path.data() + length).parent_path();
        if (path.size() >= 32768)
            return {};
        path.resize(path.size() * 2);
    }
}

static std::filesystem::path GetShaderDirectory()
{
    bgfx::RendererType::Enum type = bgfx::getRendererType();

    const std::filesystem::path runtimeRoot = GetExecutableDirectory();
    const std::filesystem::path shaderRoot =
        runtimeRoot.empty() ? std::filesystem::path("shader") : runtimeRoot / "shader";

    switch (type)
    {
    case bgfx::RendererType::Direct3D11:
    case bgfx::RendererType::Direct3D12:
        return shaderRoot / "dx11";

    case bgfx::RendererType::Vulkan:
        return shaderRoot / "spirv";

    case bgfx::RendererType::OpenGL:
        return shaderRoot / "glsl";

    case bgfx::RendererType::Metal:
        return shaderRoot / "metal";

    default:
        return shaderRoot / "dx11";
    }
}

bgfx::ShaderHandle BgfxRenderer::LoadShader(const char *name)
{
    // bgfx::copy 创建后端自有副本，createShader 返回后本地 vector 即可释放。
    // bgfx::copy creates backend-owned bytes, so the local vector may then die.
    const std::filesystem::path path = GetShaderDirectory() / name;

    std::wcout << L"[BgfxRenderer] loading shader: " << path.native() << L"\n";

    std::ifstream file(path, std::ios::binary | std::ios::ate);

    if (!file.is_open())
    {
        std::wcout << L"[BgfxRenderer] failed to open shader: " << path.native() << L"\n";

        return BGFX_INVALID_HANDLE;
    }

    std::streamsize size = file.tellg();

    if (size <= 0)
    {
        std::wcout << L"[BgfxRenderer] shader file is empty: " << path.native() << L"\n";

        return BGFX_INVALID_HANDLE;
    }

    file.seekg(0, std::ios::beg);

    std::vector<char> data(static_cast<size_t>(size));

    if (!file.read(data.data(), size))
    {
        std::wcout << L"[BgfxRenderer] failed to read shader: " << path.native() << L"\n";

        return BGFX_INVALID_HANDLE;
    }

    const bgfx::Memory *mem = bgfx::copy(data.data(), static_cast<uint32_t>(data.size()));

    bgfx::ShaderHandle shader = bgfx::createShader(mem);

    if (!bgfx::isValid(shader))
    {
        std::wcout << L"[BgfxRenderer] bgfx::createShader failed: " << path.native() << L"\n";
    }

    return shader;
}

bgfx::ProgramHandle BgfxRenderer::LoadProgram(const char *vsName, const char *fsName)
{
    bgfx::ShaderHandle vs = LoadShader(vsName);
    bgfx::ShaderHandle fs = LoadShader(fsName);

    if (!bgfx::isValid(vs) || !bgfx::isValid(fs))
    {
        std::cout << "[BgfxRenderer] shader handle invalid\n";

        if (bgfx::isValid(vs))
        {
            bgfx::destroy(vs);
        }

        if (bgfx::isValid(fs))
        {
            bgfx::destroy(fs);
        }

        return BGFX_INVALID_HANDLE;
    }

    bgfx::ProgramHandle program = bgfx::createProgram(vs, fs, true);

    if (!bgfx::isValid(program))
    {
        std::cout << "[BgfxRenderer] bgfx::createProgram failed\n";
    }

    return program;
}

bool BgfxRenderer::InitDebugWorld()
{
    // 调试 program 是持久 GPU 资源，与每帧 transient BSP buffer 生命周期不同。
    // The debug program persists on GPU, unlike per-frame transient BSP buffers.
    m_posColorLayout.begin()
        .add(bgfx::Attrib::Position, 3, bgfx::AttribType::Float)
        .add(bgfx::Attrib::Color0, 4, bgfx::AttribType::Uint8, true)
        .end();

    m_debugProgram = LoadProgram("vs_debug_color.bin", "fs_debug_color.bin");
    m_worldProgram = LoadProgram("vs_world.bin", "fs_world.bin");
    m_worldLitProgram = LoadProgram("vs_world.bin", "fs_world_lit.bin");
    m_waterProgram = LoadProgram("vs_water.bin", "fs_water.bin");
    if(bgfx::isValid(m_worldProgram))BlueWorldRenderInitialize(m_worldProgram, m_waterProgram, m_worldLitProgram);

    if (!bgfx::isValid(m_debugProgram) || !bgfx::isValid(m_worldProgram) || !bgfx::isValid(m_worldLitProgram))
    {
        std::cout << "[BgfxRenderer] debug program load failed\n";
        return false;
    }

    std::cout << "[BgfxRenderer] debug program loaded\n";

    return true;
}

void BgfxRenderer::ShutdownDebugWorld()
{
    BlueWorldRenderShutdown();
    if(bgfx::isValid(m_worldProgram))bgfx::destroy(m_worldProgram);
    m_worldProgram=BGFX_INVALID_HANDLE;
    if(bgfx::isValid(m_worldLitProgram))bgfx::destroy(m_worldLitProgram);
    m_worldLitProgram=BGFX_INVALID_HANDLE;
    if(bgfx::isValid(m_waterProgram))bgfx::destroy(m_waterProgram);
    m_waterProgram=BGFX_INVALID_HANDLE;
    if (bgfx::isValid(m_debugProgram))
    {
        bgfx::destroy(m_debugProgram);
        m_debugProgram = BGFX_INVALID_HANDLE;
    }
}

bool BgfxRenderer::Init(RenderAPI api, void *nativeWindow, uint32_t width, uint32_t height)
{
    // nativeWindow 只借用并传入 bgfx platformData，本类不拥有或销毁窗口。
    // nativeWindow is borrowed for platformData; this class never destroys it.
    if (!nativeWindow)
    {
        std::cout << "[BgfxRenderer] native window is null\n";
        return false;
    }

    m_width = width;
    m_height = height;
    BlueUISetViewport(width, height);

    bgfx::Init init{};
    init.type = ConvertRendererType(api);
    init.fallback = api == RenderAPI::Auto;
    if (!BlueBgfxPrepareDevice(init)) return false;

    init.platformData.nwh = nativeWindow;

    init.resolution.width = width;
    init.resolution.height = height;
    init.resolution.reset = m_resetFlags;

    if (!bgfx::init(init))
    {
        std::cout << "[BgfxRenderer] bgfx::init failed\n";
        BlueBgfxReleasePreparedDevice(init.type);
        return false;
    }
    BlueBgfxDeviceAfterInitialize(bgfx::getRendererType());

    bgfx::setViewClear(0, BGFX_CLEAR_COLOR | BGFX_CLEAR_DEPTH, 0x000000ff, 1.0f, 0);

    bgfx::setViewRect(0, 0, 0, width, height);
    bgfx::setDebug(BGFX_DEBUG_TEXT);

    m_initialized = true;

    std::cout << "[BgfxRenderer] init ok\n";

    if (!InitDebugWorld())
    {
        Shutdown();
        return false;
    }

    // 创建独立 UI 管线，失败时按正常关闭顺序回收设备。
    // Create the independent UI pipeline; failures use the normal shutdown order.
    if (!BlueUIInitializeGPU())
    {
        Shutdown();
        return false;
    }
    BlueUISetViewport(width, height);
    if (BluePublishDeviceEvent(BlueDeviceEvent::AfterStartup, width, height, 0) != BlueEntityResult::Ok)
    {
        Shutdown();
        return false;
    }
    return true;
}

uint32_t BgfxRenderer::VideoSampleMask() const
{ return m_initialized ? BlueBgfxDeviceSampleMask(bgfx::getRendererType()) : 1u << 1; }
bool BgfxRenderer::ApplyVideoSettings(uint32_t width, uint32_t height, uint32_t vsync, uint32_t samples)
{
    if (!m_initialized || !width || !height || vsync > 1 || samples > 16 ||
        !(VideoSampleMask() & (1u << samples))) return false;
    uint32_t flags = m_resetFlags & ~(BGFX_RESET_VSYNC | BGFX_RESET_MSAA_MASK);
    if (vsync) flags |= BGFX_RESET_VSYNC;
    switch (samples)
    {
    case 2: flags |= BGFX_RESET_MSAA_X2; break;
    case 4: flags |= BGFX_RESET_MSAA_X4; break;
    case 8: flags |= BGFX_RESET_MSAA_X8; break;
    case 16: flags |= BGFX_RESET_MSAA_X16; break;
    }
    if (width == m_width && height == m_height && flags == m_resetFlags) return true;
    if (BluePublishDeviceEvent(BlueDeviceEvent::BeforeReset, width, height, 0) != BlueEntityResult::Ok)
    {
        std::cerr << "[BgfxRenderer] device-release observer rejected video change\n";
        BluePublishDeviceEvent(BlueDeviceEvent::AfterReset, m_width, m_height, 0);
        return false;
    }
    m_width = width;
    m_height = height;
    m_resetFlags = flags;
    BlueUISetViewport(width, height);
    bgfx::reset(width, height, flags);
    bgfx::setViewRect(0, 0, 0, width, height);
    if (BluePublishDeviceEvent(BlueDeviceEvent::AfterReset, width, height, 0) != BlueEntityResult::Ok)
        std::cerr << "[BgfxRenderer] device-restore observer reported failure\n";
    std::cout << "[BgfxRenderer] video reset: " << width << 'x' << height
              << " vsync=" << vsync << " samples=" << samples << '\n';
    return true;
}
void BgfxRenderer::Resize(uint32_t width, uint32_t height)
{
    uint32_t samples = 1;
    switch (m_resetFlags & BGFX_RESET_MSAA_MASK)
    {
    case BGFX_RESET_MSAA_X2: samples = 2; break;
    case BGFX_RESET_MSAA_X4: samples = 4; break;
    case BGFX_RESET_MSAA_X8: samples = 8; break;
    case BGFX_RESET_MSAA_X16: samples = 16; break;
    }
    ApplyVideoSettings(width, height, (m_resetFlags & BGFX_RESET_VSYNC) ? 1u : 0u, samples);
}

void BgfxRenderer::BeginFrame()
{
    if (!m_initialized)
        return;

    bgfx::setViewRect(0, 0, 0, m_width, m_height);
    int32_t vx = 0, vy = 0, vw = 0, vh = 0;
    if (BlueReadRenderViewport(&vx, &vy, &vw, &vh))
        bgfx::setViewRect(0, uint16_t(vx), uint16_t(vy), uint16_t(vw), uint16_t(vh));
    uint32_t clearFlags = 0;
    uint8_t clear[4]{};
    if (BlueTakeRenderClear(&clearFlags, clear))
    {
        const uint16_t mask = (clearFlags & BlueClearColor ? BGFX_CLEAR_COLOR : 0) |
                              (clearFlags & BlueClearDepth ? BGFX_CLEAR_DEPTH : 0) |
                              (clearFlags & BlueClearStencil ? BGFX_CLEAR_STENCIL : 0);
        const uint32_t color =
            uint32_t(clear[0]) << 24 | uint32_t(clear[1]) << 16 | uint32_t(clear[2]) << 8 | clear[3];
        bgfx::setViewClear(0, mask, color, 1.0f, 0);
    }
    else
        bgfx::setViewClear(0, BGFX_CLEAR_COLOR | BGFX_CLEAR_DEPTH, 0x000000ff, 1.0f, 0);
    bgfx::dbgTextClear();

    bgfx::touch(0);
}

void BgfxRenderer::SetCameraMatrices(const float *view, const float *proj)
{
    if (!m_initialized)
        return;

    if (!view || !proj)
        return;

    std::memcpy(m_view, view, sizeof(m_view));
    std::memcpy(m_proj, proj, sizeof(m_proj));

    bgfx::setViewTransform(0, m_view, m_proj);
}

void BgfxRenderer::DrawDebugWorld()
{
    if (!m_initialized)
    {
        std::cout << "[BgfxRenderer] DrawDebugWorld skipped: not initialized\n";
        return;
    }

    if (!bgfx::isValid(m_debugProgram))
    {
        std::cout << "[BgfxRenderer] DrawDebugWorld skipped: debug program invalid\n";
        return;
    }

    static bool s_logged = false;

    if (!s_logged)
    {
        std::cout << "[BgfxRenderer] DrawDebugWorld called\n";
        s_logged = true;
    }

    const uint32_t vertexCount = 6;

    if (bgfx::getAvailTransientVertexBuffer(vertexCount, m_posColorLayout) < vertexCount)
    {
        std::cout << "[BgfxRenderer] no transient vertex buffer available\n";
        return;
    }

    bgfx::TransientVertexBuffer tvb{};
    bgfx::allocTransientVertexBuffer(&tvb, vertexCount, m_posColorLayout);

    DebugVertex *v = reinterpret_cast<DebugVertex *>(tvb.data);

    const float len = 100.0f;

    // BGFX 顶点颜色按 ABGR 格式写入
    const uint32_t xColor = 0xff0000ff; // X 轴：红色
    const uint32_t yColor = 0xff00ff00; // Y 轴：绿色
    const uint32_t zColor = 0xffff0000; // Z 轴：蓝色

    v[0] = {0.0f, 0.0f, 0.0f, xColor};
    v[1] = {len, 0.0f, 0.0f, xColor};

    v[2] = {0.0f, 0.0f, 0.0f, yColor};
    v[3] = {0.0f, len, 0.0f, yColor};

    v[4] = {0.0f, 0.0f, 0.0f, zColor};
    v[5] = {0.0f, 0.0f, len, zColor};

    float model[16]{};
    bx::mtxIdentity(model);

    bgfx::setTransform(model);

    bgfx::setVertexBuffer(0, &tvb);

    bgfx::setState(BGFX_STATE_WRITE_RGB | BGFX_STATE_WRITE_A | BGFX_STATE_PT_LINES | BGFX_STATE_MSAA);

    bgfx::submit(0, m_debugProgram);
}

// DIAG: __declspec(noinline) 防止 MSVC /Ob2 inline
void BgfxRenderer::DrawBspMesh(const BspMeshData &mesh)
{ DrawMesh(mesh.vertices.data(),uint32_t(mesh.vertices.size()),mesh.indices.data(),uint32_t(mesh.indices.size())); }
void BgfxRenderer::DrawMesh(const BspMeshVertex* vertices,uint32_t vertexSize,const uint32_t* indices,uint32_t indexSize)
{
    struct MeshView { std::span<const BspMeshVertex> vertices; std::span<const uint32_t> indices; uint32_t triCount; };
    const MeshView mesh{{vertices,vertexSize},{indices,indexSize},indexSize/3};
    if(m_initialized && BlueDrawWorldMaterials(m_view,m_proj))return;
    // 顶点与 32 位索引 transient 容量必须同时满足；不足时跳过本帧，绝不越界。
    // Both transient vertex and 32-bit index capacities must fit; otherwise skip.
    if (!m_initialized)
        return;

    if (mesh.vertices.empty() || mesh.indices.empty())
        return;

    if (!bgfx::isValid(m_debugProgram))
        return;

    static bool s_loggedFirst = false;
    if (!s_loggedFirst)
    {
        std::cout << "[BgfxRenderer] DrawBspMesh: " << mesh.vertices.size() << " verts, "
                  << mesh.indices.size() << " indices, " << mesh.triCount << " triangles\n";
        s_loggedFirst = true;
    }

    const uint32_t vertexCount = (uint32_t)mesh.vertices.size();
    const uint32_t indexCount = (uint32_t)mesh.indices.size();

    if (bgfx::getAvailTransientVertexBuffer(vertexCount, m_posColorLayout) < vertexCount)
    {
        std::cout << "[BgfxRenderer] DrawBspMesh: no transient VB\n";
        return;
    }
    if (bgfx::getAvailTransientIndexBuffer(indexCount, true /*32-bit*/) < indexCount)
    {
        std::cout << "[BgfxRenderer] DrawBspMesh: no transient IB (32-bit)\n";
        return;
    }

    bgfx::TransientVertexBuffer tvb{};
    bgfx::allocTransientVertexBuffer(&tvb, vertexCount, m_posColorLayout);
    std::memcpy(tvb.data, mesh.vertices.data(), vertexCount * sizeof(BspMeshVertex));
    // 客户端场景颜色真正作用于提交的世界顶点，而不只存储一个返回值。
    // Client scene modulation actually changes submitted world vertices.
    float modulation[3], opacity = 1;
    BlueReadSceneModulation(modulation, &opacity);
    float tone[3];
    BlueReadRenderTone(tone);
    auto *sceneVertices = reinterpret_cast<BspMeshVertex *>(tvb.data);
    for (uint32_t i = 0; i < vertexCount; ++i)
    {
        float lighting[3];
        BlueSampleSceneLights(sceneVertices[i].pos, lighting);
        auto *rgba = reinterpret_cast<uint8_t *>(&sceneVertices[i].color);
        for (int c = 0; c < 3; ++c)
            rgba[c] =
                uint8_t(std::min(255.0f, (float(rgba[c]) * modulation[c] + lighting[c] * 255.0f) * tone[c]));
        rgba[3] = uint8_t(float(rgba[3]) * opacity);
    }

    bgfx::TransientIndexBuffer tib{};
    bgfx::allocTransientIndexBuffer(&tib, indexCount, true /*32-bit*/);
    std::memcpy(tib.data, mesh.indices.data(), indexCount * sizeof(uint32_t));

    float model[16]{};
    bx::mtxIdentity(model);

    bgfx::setTransform(model);
    bgfx::setVertexBuffer(0, &tvb);
    bgfx::setIndexBuffer(&tib);
    bgfx::setState(BGFX_STATE_MSAA | BGFX_STATE_WRITE_RGB | BGFX_STATE_WRITE_A | BGFX_STATE_WRITE_Z |
                   BGFX_STATE_DEPTH_TEST_LESS | BGFX_STATE_BLEND_ALPHA);
    bgfx::submit(0, m_debugProgram);
}

void BgfxRenderer::EndFrame()
{
    if (!m_initialized)
        return;

    // 只在真实渲染帧取出通知；屏外单帧通知保留到能显示时。
    // Drain visible notices on actual render frames only.
    if (m_width >= 8 && m_height >= 64)
    {
        const auto notices = BlueTakeScreenNotices(BlueVisibleScreenNoticeLines(m_height));
        for (const auto &notice : notices)
        {
            BlueScreenNoticeCell cell{};
            if (BlueBuildScreenNoticeCell(notice, m_width, m_height, cell))
                bgfx::dbgTextPrintf(cell.x, cell.y, cell.color, "%s", cell.text);
        }
    }
    extern bool BlueClientIsLoading();
    if(!BlueClientIsLoading())BlueRenderDebugOverlays(m_debugProgram, m_posColorLayout);
    BlueUIRenderGPU(m_width, m_height);
    DrawWatermark();
    bgfx::frame();
    // 低频输出实际后端计时，区分游戏模拟开销和渲染线程等待。
    // Sample actual backend timing at low frequency to separate simulation from render waits.
    static uint32_t diagnosticFrame = 0;
    if (++diagnosticFrame % 120 == 0)
    {
        const auto* stats = bgfx::getStats();
        const double cpuScale = stats->cpuTimerFreq ? 1000.0 / stats->cpuTimerFreq : 0.0;
        const double gpuScale = stats->gpuTimerFreq ? 1000.0 / stats->gpuTimerFreq : 0.0;
        std::printf("[RenderProfile] draws=%u triangles=%u render=%.3f gpu=%.3f wait=%.3f ms\n",
            stats->numDraw, stats->numPrims[bgfx::Topology::TriList],
            (stats->cpuTimeEnd - stats->cpuTimeBegin) * cpuScale,
            (stats->gpuTimeEnd - stats->gpuTimeBegin) * gpuScale, stats->waitRender * cpuScale);
    }
}

void BgfxRenderer::DrawWatermark()
{
    static constexpr char kWatermark[] = BLUE_ENGINE_DISPLAY_VERSION;

    // bgfx debug font uses an 8x16 cell in normal-size mode.
    const uint32_t columns = m_width / 8u;
    const uint32_t textLength = static_cast<uint32_t>(sizeof(kWatermark) - 1u);
    const uint16_t x = static_cast<uint16_t>(columns > textLength + 1u ? columns - textLength - 1u : 0u);

    bgfx::dbgTextPrintf(x, 1, 0x0f, "%s", kWatermark);
}

void BgfxRenderer::Shutdown()
{
    // 按依赖顺序释放资源、设备引用和模块，并复位拥有的指针，支持重复关闭。
    // Release resources, device references and modules in dependency order; reset owned pointers for repeated
    // shutdown.
    if (!m_initialized)
        return;

    // 先停止诊断线程，再销毁渲染资源和设备。
    // SDK 等外部观察者必须在 GPU 资源被释放前收到通知。
    // External observers must be notified before GPU resources are released.
    if (BluePublishDeviceEvent(BlueDeviceEvent::BeforeShutdown, m_width, m_height, 0) != BlueEntityResult::Ok)
        std::cerr << "[BgfxRenderer] device-shutdown observer reported failure\n";
    BlueBgfxDeviceBeforeShutdown(bgfx::getRendererType());
    BlueResetDebugOverlays();
    BlueUIShutdownGPU();
    ShutdownDebugWorld();
    bgfx::shutdown();

    m_initialized = false;

    std::cout << "[BgfxRenderer] shutdown ok\n";
}
