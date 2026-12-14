// Copyright (c) 2026 Error7E35 Studio
// See the repository LICENSE.txt for Blue Engine licensing terms.

#include "BlueGraphicsPreferenceAPI.h"
// Blue Engine launcher.dll runtime host / Blue Engine launcher.dll 运行时宿主
//
// 中文：启动器只做进程级编排。内容系统与 BSP/VPK 解析位于 Bridge；
// Engine.dll 负责窗口、输入和渲染，并调用 VPhysics-Jolt.dll 完成 Jolt
// 碰撞与 Source 风格玩家移动。默认启动路径绝不加载 Source launcher.dll，
// 因而不会启动 Half-Life 游戏宿主。
// English: Blue Engine's launcher.dll performs process-level orchestration. Content and
// BSP/VPK parsing live in Bridge; Engine.dll owns window/input/rendering and
// calls VPhysics-Jolt.dll for collision plus Source-style player motion.
// It does not load Valve's Source launcher runtime, so it cannot boot Half-Life.

#include <windows.h>
#include <utility>
#include <algorithm>
#include <chrono>
#include <cstdint>
#include <filesystem>
#include <future>
#include <iostream>
#include <string>
#include <thread>
#include <vector>

#include "BlueEngineAPI.h"
#include "BlueEngineVersion.h"
#include "BlueDllSearch.h"
#include "BlueLauncherAPI.h"
#include "BspBridge.h"
#include "SourceWorldRender.h"
#include "ContentSystem.h"
#include "LauncherLocalization.h"
#include "BluePhysicsTraceAPI.h"
#include "BlueServerControlAPI.h"
#include "BlueStaticPropAPI.h"
#include "../tier0/DebugPolicy.h"

using FnBlueEngineInit = bool (*)(const BlueEngineConfig*);
using FnBlueEngineTick = void (*)();
using FnBlueEngineShutdown = void (*)();
using FnBlueEngineIsRunning = bool (*)();
using FnBlueEngineSetWorldMesh = bool (*)(const BlueWorldMeshData*);
using FnBlueEngineSetPlayerSpawn = void (*)(const BluePlayerSpawnData*);
using FnBlueEngineInitializePhysicsWorld = bool (*)(
    const BlueWorldMeshData*, const BluePlayerSpawnData*);

// Launcher 持有 Bridge 模块及其初始化生命周期。
// Launcher owns the Bridge module reference and initialization lifetime.
struct BridgeRuntimeModule
{
    using InitializeFn = uint32_t(__cdecl*)();
    using ShutdownFn = void(__cdecl*)();

    HMODULE module = nullptr;
    ShutdownFn shutdown = nullptr;
    bool initialized = false;

    BridgeRuntimeModule() = default;
    BridgeRuntimeModule(const BridgeRuntimeModule&) = delete;
    BridgeRuntimeModule& operator=(const BridgeRuntimeModule&) = delete;

    void Close()
    {
        if (std::exchange(initialized, false) && shutdown)
            shutdown();

        shutdown = nullptr;

        if (HMODULE oldModule = std::exchange(module, nullptr))
            FreeLibrary(oldModule);
    }

    ~BridgeRuntimeModule()
    {
        Close();
    }
};

static std::wstring GetLastErrorString()
{
    const DWORD error = GetLastError();
    if (error == 0) return L"No error";
    wchar_t* buffer = nullptr;
    const DWORD size = FormatMessageW(
        FORMAT_MESSAGE_ALLOCATE_BUFFER | FORMAT_MESSAGE_FROM_SYSTEM |
            FORMAT_MESSAGE_IGNORE_INSERTS,
        nullptr, error, MAKELANGID(LANG_NEUTRAL, SUBLANG_DEFAULT),
        reinterpret_cast<LPWSTR>(&buffer), 0, nullptr);
    const std::wstring message = size && buffer ? buffer : L"Unknown error";
    if (buffer) LocalFree(buffer);
    return message;
}

static std::filesystem::path GetExeDirectory()
{
    std::vector<wchar_t> path(32768);
    const DWORD length = GetModuleFileNameW(
        nullptr, path.data(), static_cast<DWORD>(path.size()));
    if (length == 0 || length >= path.size()) return L".";
    return std::filesystem::path(path.data()).parent_path();
}

static void ShowError(const std::wstring& title, const std::wstring& message)
{
    // Runtime failures use the Engine crash UI, including GameUI failures.
    // Pre-engine startup errors retain the bootstrap error presentation.
    const auto engine=GetModuleHandleW(L"Engine.dll");
    const auto fatal=engine?reinterpret_cast<void(__cdecl*)(const char*,const char*)>(GetProcAddress(engine,"BlueEngine_ReportFatal")):nullptr;
    if(fatal){
        const auto utf8=[](const std::wstring &value){const int n=WideCharToMultiByte(CP_UTF8,0,value.data(),int(value.size()),nullptr,0,nullptr,nullptr);std::string text(n,'\0');if(n)WideCharToMultiByte(CP_UTF8,0,value.data(),int(value.size()),text.data(),n,nullptr,nullptr);return text;};
        const auto reason=utf8(message),operation=utf8(title);fatal(reason.c_str(),operation.c_str());return;
    }
    MessageBoxW(nullptr, message.c_str(), title.c_str(), MB_ICONERROR | MB_OK);
}

static std::wstring Utf8ToWide(const std::string& text)
{
    if (text.empty()) return {};
    const int count = MultiByteToWideChar(
        CP_UTF8, 0, text.data(), static_cast<int>(text.size()), nullptr, 0);
    std::wstring output(static_cast<std::size_t>(count), L'\0');
    if (count > 0)
        MultiByteToWideChar(CP_UTF8, 0, text.data(),
            static_cast<int>(text.size()), output.data(), count);
    return output;
}
// 解析 Graphics_API="DX11"，允许等号两侧包含空格。
// 未指定时使用 AUTO；重复指定时以最后一次为准。
// Parse Graphics_API="DX11", allowing spaces around '='.
// Default to AUTO; the last occurrence wins.
static bool RequestedGraphicsAPI(
    int argc,
    wchar_t* argv[],
    BlueRenderAPI& output,
    std::wstring& error)
{
    output = BLUE_RENDER_AUTO;
    error.clear();

    const auto trim = [](const std::wstring& text) -> std::wstring
        {
            const auto first = text.find_first_not_of(L" \t\r\n");
            if (first == std::wstring::npos)
                return {};

            const auto last = text.find_last_not_of(L" \t\r\n");
            return text.substr(first, last - first + 1);
        };

    for (int index = 1; index < argc; ++index)
    {
        const std::wstring argument =
            trim(argv[index] ? argv[index] : L"");

        const auto equals = argument.find(L'=');
        const std::wstring key = trim(argument.substr(0, equals));

        if (_wcsicmp(key.c_str(), L"-Graphics_API") != 0)
            continue;

        std::wstring value;

        if (equals != std::wstring::npos)
        {
            value = trim(argument.substr(equals + 1));
        }
        else
        {
            // 处理独立的等号 token，例如 Graphics_API = "DX11"。
            // Handle a separate '=' token, as in Graphics_API = "DX11".
            if (index + 1 >= argc || !argv[index + 1])
            {
                error = L"Expected Graphics_API=\"DX11\".";
                return false;
            }

            const std::wstring assignment = trim(argv[++index]);

            if (assignment.empty() || assignment.front() != L'=')
            {
                error = L"Expected '=' after Graphics_API.";
                return false;
            }

            value = trim(assignment.substr(1));
        }

        // 处理 Graphics_API= "DX11"，其值位于下一个参数中。
        // Handle Graphics_API= "DX11", with the value in the next argument.
        if (value.empty())
        {
            if (index + 1 >= argc || !argv[index + 1])
            {
                error = L"Graphics_API requires a value.";
                return false;
            }

            value = trim(argv[++index]);
        }

        // Windows 通常已经移除命令行引号，此处兼容仍保留引号的情况。
        // Windows normally removes argument quotes; also accept retained quotes.
        if (value.size() >= 2 &&
            value.front() == L'"' && value.back() == L'"')
        {
            value = trim(value.substr(1, value.size() - 2));
        }

        if (_wcsicmp(value.c_str(), L"AUTO") == 0)
            output = BLUE_RENDER_AUTO;
        else if (_wcsicmp(value.c_str(), L"DX11") == 0 ||
            _wcsicmp(value.c_str(), L"D3D11") == 0)
            output = BLUE_RENDER_D3D11;
        else if (_wcsicmp(value.c_str(), L"DX12") == 0 ||
            _wcsicmp(value.c_str(), L"D3D12") == 0)
            output = BLUE_RENDER_D3D12;
        else if (_wcsicmp(value.c_str(), L"VULKAN") == 0)
            output = BLUE_RENDER_VULKAN;
        else if (_wcsicmp(value.c_str(), L"OPENGL") == 0)
            output = BLUE_RENDER_OPENGL;
        else
        {
            error = L"Invalid Graphics_API value: \"" + value +
                L"\".\nSupported: AUTO, DX11, DX12, VULKAN, OPENGL.";
            return false;
        }

        std::wcout << L"[Launcher] Graphics_API=" << value << L'\n';
    }

    return true;
}
// Parse +map/-map without coupling command-line policy to content mounting.
// 解析 +map/-map；内容系统只负责挂载，不负责决定启动地图。
static std::string RequestedMap(int argc, wchar_t* argv[])
{
    std::wstring requested;
    for (int index = 1; index < argc; ++index)
    {
        const std::wstring current = argv[index] ? argv[index] : L"";
        if ((_wcsicmp(current.c_str(), L"+map") == 0 ||
             _wcsicmp(current.c_str(), L"-map") == 0) && index + 1 < argc)
            requested = argv[++index];
    }
    if (requested.empty()) return {};
    std::replace(requested.begin(), requested.end(), L'\\', L'/');
    if (requested.rfind(L"maps/", 0) != 0) requested = L"maps/" + requested;
    if (requested.size() < 4 ||
        _wcsicmp(requested.c_str() + requested.size() - 4, L".bsp") != 0)
        requested += L".bsp";

    const int count = WideCharToMultiByte(CP_UTF8, 0, requested.data(),
        static_cast<int>(requested.size()), nullptr, 0, nullptr, nullptr);
    std::string output(static_cast<std::size_t>(count), '\0');
    if (count > 0)
        WideCharToMultiByte(CP_UTF8, 0, requested.data(),
            static_cast<int>(requested.size()), output.data(), count, nullptr, nullptr);
    return output;
}

// 地图物理世界准备完成后执行一次真实 Jolt 查询。
// Issue real Jolt queries after collision cooking completes.
static void QueryLoadedJoltWorld(
    const BluePlayerSpawnData* spawn)
{
    if (!spawn || !spawn->valid)
    {
        std::cout
            << "[JoltQuery] No player spawn; queries skipped.\n";
        return;
    }

    HMODULE engine = GetModuleHandleW(L"Engine.dll");

    if (!engine)
    {
        std::cerr << "[JoltQuery] Engine.dll is not loaded.\n";
        return;
    }

    const auto traceRay =
        reinterpret_cast<BlueTraceWorldRayFn>(
            GetProcAddress(engine, "BlueEngine_TraceWorldRay"));

    const auto traceBox =
        reinterpret_cast<BlueTraceWorldBoxFn>(
            GetProcAddress(engine, "BlueEngine_TraceWorldBox"));

    if (!traceRay || !traceBox)
    {
        std::cerr
            << "[JoltQuery] Required Engine trace exports are missing.\n";
        return;
    }

    // spawn 已经转换为 Blue 坐标，禁止再次反射 Y。
    // Spawn is already in Blue coordinates.
    BlueWorldRay ray{};
    ray.size = static_cast<uint32_t>(sizeof(ray));

    ray.start[0] = spawn->origin[0];
    ray.start[1] = spawn->origin[1];
    ray.start[2] = spawn->origin[2] + 128.0f;

    ray.end[0] = ray.start[0];
    ray.end[1] = ray.start[1];
    ray.end[2] = spawn->origin[2] - 256.0f;

    BlueWorldRayHit rayHit{};
    rayHit.size = static_cast<uint32_t>(sizeof(rayHit));

    const BluePhysicsQueryResult rayStatus =
        traceRay(&ray, &rayHit);

    if (rayStatus == BluePhysicsQueryResult::Ok)
    {
        std::cout
            << "[JoltQuery] Ray"
            << " hit=" << rayHit.hit
            << " fraction=" << rayHit.fraction
            << " position=("
            << rayHit.position[0] << ", "
            << rayHit.position[1] << ", "
            << rayHit.position[2] << ")"
            << " normal=("
            << rayHit.normal[0] << ", "
            << rayHit.normal[1] << ", "
            << rayHit.normal[2] << ")\n";
    }
    else
    {
        std::cerr
            << "[JoltQuery] Ray query failed; status="
            << static_cast<uint32_t>(rayStatus) << '\n';
    }

    BlueWorldBoxCast box{};
    box.size = static_cast<uint32_t>(sizeof(box));

    for (int axis = 0; axis < 3; ++axis)
    {
        box.start[axis] = ray.start[axis];
        box.end[axis] = ray.end[axis];
    }

    // 接近站立玩家的盒体尺寸；位置表示盒体中心。
    // Approximate standing-player dimensions; positions are box centers.
    box.halfExtents[0] = 16.0f;
    box.halfExtents[1] = 16.0f;
    box.halfExtents[2] = 36.0f;

    BlueWorldBoxHit boxHit{};
    boxHit.size = static_cast<uint32_t>(sizeof(boxHit));

    const BluePhysicsQueryResult boxStatus =
        traceBox(&box, &boxHit);

    if (boxStatus == BluePhysicsQueryResult::Ok)
    {
        std::cout
            << "[JoltQuery] Box"
            << " hit=" << boxHit.hit
            << " fraction=" << boxHit.fraction
            << " flags=" << boxHit.flags
            << " center=("
            << boxHit.center[0] << ", "
            << boxHit.center[1] << ", "
            << boxHit.center[2] << ")"
            << " normal=("
            << boxHit.normal[0] << ", "
            << boxHit.normal[1] << ", "
            << boxHit.normal[2] << ")"
            << " penetration=" << boxHit.penetrationDepth
            << '\n';
    }
    else
    {
        std::cerr
            << "[JoltQuery] Box query failed; status="
            << static_cast<uint32_t>(boxStatus) << '\n';
    }

    std::cout << std::flush;
}

// Convert Bridge-owned BSP memory to the stable Engine ABI. Engine copies render
// data and VPhysics-Jolt cooks collision before Bsp_Free, so no pointer escapes.
// 将 Bridge 拥有的 BSP 内存转换为稳定 Engine ABI。Engine 复制渲染数据，
// VPhysics-Jolt 在 Bsp_Free 前完成碰撞烘焙，因此不会泄漏借用指针。
static bool SubmitBsp(FnBlueEngineSetWorldMesh setWorldMesh,
                      FnBlueEngineSetPlayerSpawn setPlayerSpawn,
                      FnBlueEngineInitializePhysicsWorld initializePhysics,
                      FnBlueEngineTick tickEngine,
                      FnBlueEngineIsRunning isRunning,
                      const std::vector<std::uint8_t>& bytes,
                      const std::string& source,
                      const wchar_t* gameDirectory,
                      const ContentSystem& content,
                      uint32_t(__cdecl* paintLoading)())
{
    if (!setWorldMesh || !setPlayerSpawn || !initializePhysics || !tickEngine ||
        !isRunning || bytes.empty())
        return false;

    const int handle = Bsp_LoadMemory(bytes.data(), bytes.size(), source.c_str());
    if (handle < 0) return false;
    const auto bridge=GetModuleHandleW(L"Bridge.dll");
    const auto progress=bridge?reinterpret_cast<uint32_t(__cdecl*)(float)>(GetProcAddress(bridge,"BlueBridge_GameUILoadProgress")):nullptr;
    if(progress)progress(.15f);

    BspMeshSlice slice{};
    if (Bsp_GetMesh(handle, &slice) != 0 || !slice.valid ||
        slice.vertexCount <= 0 || slice.indexCount <= 0)
    {
        Bsp_Free(handle);
        return false;
    }
    static_assert(sizeof(BspVertex) == sizeof(BlueWorldVertex),
        "Bridge and Engine public vertex ABI must remain byte-identical");

    BlueWorldMeshData mesh{};
    mesh.size = sizeof(mesh);
    mesh.vertices = reinterpret_cast<const BlueWorldVertex*>(slice.vertices);
    mesh.vertexCount = static_cast<std::uint32_t>(slice.vertexCount);
    mesh.indices = slice.indices;
    mesh.indexCount = static_cast<std::uint32_t>(slice.indexCount);
    mesh.sourceFaceCount = static_cast<std::uint32_t>(slice.numFaces);
    mesh.skippedFaceCount = static_cast<std::uint32_t>(slice.numFacesSkipped);
    mesh.boundsMins[0] = slice.worldspawnMins[0];
    mesh.boundsMaxs[0] = slice.worldspawnMaxs[0];
    // BSP vertices are reflected on Y by BspBridge, so bounds must match.
    // BspBridge 会反射 BSP 顶点的 Y，因此包围盒也必须同步反射。
    mesh.boundsMins[1] = -slice.worldspawnMaxs[1];
    mesh.boundsMaxs[1] = -slice.worldspawnMins[1];
    mesh.boundsMins[2] = slice.worldspawnMins[2];
    mesh.boundsMaxs[2] = slice.worldspawnMaxs[2];

    // 读取真正的静态道具 PHY 分块；只扩充物理网格，不拿碰撞壳冒充渲染模型。
    // Append authored collision hulls to physics only; keep render geometry separate.
    if (BlueBridge_PrepareStaticProps(gameDirectory, bytes.data(), bytes.size()) != 1u)
    {
        std::cerr << "[Main] Static-prop scene preparation failed.\n" << std::flush;
        Bsp_Free(handle);
        return false;
    }

    uint32_t propVertexCount = 0;
    uint32_t propIndexCount = 0;
    const uint32_t counted = BlueBridge_ReadStaticPropCollision(
        nullptr, 0, nullptr, 0, &propVertexCount, &propIndexCount);
    if (counted != 1u && counted != 2u)
    {
        Bsp_Free(handle);
        return false;
    }

    std::vector<BlueStaticVertex> propVertices(propVertexCount);
    std::vector<uint32_t> propIndices(propIndexCount);
    if (BlueBridge_ReadStaticPropCollision(propVertices.data(), propVertexCount,
        propIndices.data(), propIndexCount, &propVertexCount, &propIndexCount) != 1u)
    {
        Bsp_Free(handle);
        return false;
    }

    std::vector<BlueWorldVertex> collisionVertices(mesh.vertices, mesh.vertices + mesh.vertexCount);
    std::vector<uint32_t> collisionIndices(mesh.indices, mesh.indices + mesh.indexCount);
    BlueWorldMeshData collisionMesh = mesh;
    for (const auto& propVertex : propVertices)
    {
        BlueWorldVertex vertex{};
        for (int axis = 0; axis < 3; ++axis)
        {
            vertex.pos[axis] = propVertex.position[axis];
            collisionMesh.boundsMins[axis] = (std::min)(collisionMesh.boundsMins[axis], vertex.pos[axis]);
            collisionMesh.boundsMaxs[axis] = (std::max)(collisionMesh.boundsMaxs[axis], vertex.pos[axis]);
        }
        collisionVertices.push_back(vertex);
    }
    for (uint32_t index : propIndices) collisionIndices.push_back(mesh.vertexCount + index);
    collisionMesh.vertices = collisionVertices.data();
    collisionMesh.vertexCount = static_cast<uint32_t>(collisionVertices.size());
    collisionMesh.indices = collisionIndices.data();
    collisionMesh.indexCount = static_cast<uint32_t>(collisionIndices.size());

    const auto engine=GetModuleHandleW(L"Engine.dll");
    const auto query=engine?reinterpret_cast<BlueWorldRenderGetAPIFn>(GetProcAddress(engine,"BlueEngine_GetWorldRenderAPI")):nullptr;
    const auto* worldRender=query?query(1,sizeof(BlueWorldRenderAPI)):nullptr;
    const bool renderAccepted = setWorldMesh(&mesh) &&
        BlueBridge_LoadWorldRender(bytes.data(),bytes.size(),&content,worldRender);
    if(progress)progress(.55f);
    BluePlayerSpawnData spawn{};
    const BluePlayerSpawnData* spawnPointer = nullptr;
    if (renderAccepted && slice.hasPlayerStart)
    {
        spawn.size = sizeof(spawn);
        spawn.valid = 1;
        spawn.origin[0] = slice.playerStartOrigin[0];
        spawn.origin[1] = -slice.playerStartOrigin[1];
        spawn.origin[2] = slice.playerStartOrigin[2];
        spawn.angles[0] = slice.playerStartAngles[0];
        spawn.angles[1] = -slice.playerStartAngles[1];
        spawn.angles[2] = -slice.playerStartAngles[2];
        setPlayerSpawn(&spawn);
        spawnPointer = &spawn;
        std::cout << (slice.playerStartUsedTypo
            ? "[Main] Bridge found compatibility info_player_strat\n"
            : "[Main] Bridge found info_player_start\n");
    }

    bool physicsAccepted = false;
    if (renderAccepted)
    {
        // Collision cooking can take several seconds on older CPUs. Build it on
        // a worker while the owning thread continues polling and presenting the
        // already-submitted world mesh, preventing Win7's white "Not Responding"
        // startup window. BSP storage remains alive until the future completes.
        // 旧 CPU 上碰撞烘焙可能耗时数秒。工作线程构建碰撞，主线程
        // 继续派发窗口消息并呈现已提交的世界网格。
        auto physics = std::async(std::launch::async, [&]() {
            // 调用进入 Engine.dll，再由 Engine 调用 VPhysics-Jolt.dll；
            // Launcher 不再链接或拥有任何 Jolt/物理实现。
            // The call enters Engine.dll, which owns the VPhysics-Jolt call.
            return initializePhysics(&collisionMesh, spawnPointer);
        });
        while (physics.wait_for(std::chrono::milliseconds(0)) !=
            std::future_status::ready)
        {
            if (paintLoading) paintLoading();
            tickEngine();
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        }
        physicsAccepted = physics.get();
        if(progress)progress(.85f);
    }
    if (renderAccepted && physicsAccepted)
    {
        // 异步物理烘焙已完成，此处在 Engine 宿主线程提交体积。
        // Commit volumes on the host thread after collision cooking.
        if (BlueBridge_InstallWorldBrushVolumes(
            bytes.data(), bytes.size()) != 1u)
        {
            std::cerr
                << "[Main] Failed to install BSP world brush volumes.\n";

            Bsp_Free(handle);
            return false;
        }

        if (BlueBridge_SetStaticPropPhysicsReady(1u) != 1u)
        {
            Bsp_Free(handle);
            return false;
        }
        QueryLoadedJoltWorld(spawnPointer);
    }
    Bsp_Free(handle);
    return renderAccepted && physicsAccepted;
}
int __cdecl LauncherMain(int argc, wchar_t* argv[])
{
    std::cout << "[Launcher] " << BLUE_ENGINE_DISPLAY_VERSION << " start\n";

    // Validate content before creating a graphics window, so startup errors are
    // localized and leave no half-initialized renderer behind.
    // 创建图形窗口前先验证内容；启动错误可本地化，也不会留下半初始化渲染器。
    // 在加载引擎 DLL 前验证图形参数，错误时给出明确提示。
    // Validate graphics arguments before loading the engine DLL.
    BlueRenderAPI requestedGraphicsAPI = BLUE_RENDER_AUTO;
    std::wstring graphicsError;

    if (!RequestedGraphicsAPI(
        argc, argv, requestedGraphicsAPI, graphicsError))
    {
        ShowError(L"Blue Engine graphics argument error", graphicsError);
        return -1;
    }
    ContentSystem content;
    std::string contentError;
    if (!content.Initialize(argc, argv, contentError))
    {
        const auto& failed = content.GetDiscovery();
        const std::filesystem::path exeDirectory = GetExeDirectory();
        const std::filesystem::path exeStem = failed.executablePath.empty()
            ? std::filesystem::path(L"game") : failed.executablePath.stem();
        const std::filesystem::path expectedDirectory = failed.gameDirectory.empty()
            ? exeDirectory / exeStem : failed.gameDirectory;
        const std::filesystem::path expectedInfo = failed.gameInfoPath.empty()
            ? expectedDirectory / L"gameinfo.txt" : failed.gameInfoPath;

        std::error_code fileError;
        if (!std::filesystem::is_regular_file(expectedInfo, fileError))
        {
            const std::wstring displayPath = failed.usedGameArgument
                ? expectedInfo.wstring() : (exeStem / L"gameinfo.txt").wstring();
            const LauncherLanguage language = LauncherLocalization::DetectLanguage(
                exeDirectory, expectedDirectory);
            const LauncherErrorMessage message =
                LauncherLocalization::BuildGameNotFound(language, displayPath);
            std::wcerr << message.body << L"\n[Content] "
                << Utf8ToWide(contentError) << L'\n';
            ShowError(message.title, message.body);
        }
        else
        {
            const std::wstring message = L"gameinfo.txt could not be loaded:\n" +
                expectedInfo.wstring() + L"\n\n" + Utf8ToWide(contentError);
            ShowError(L"Blue Engine content error", message);
        }
        return -1;
    }

    const auto& discovery = content.GetDiscovery();
    std::wcout << L"[Main] gameinfo: " << discovery.gameInfoPath.wstring() << L'\n'
        << L"[Main] discovery: "
        << (discovery.usedGameArgument ? L"-game fallback" : L"executable name")
        << L'\n' << L"[Main] mounts: " << content.MountCount() << L'\n';

    std::string mapPath = RequestedMap(argc, argv);
    // 未指定地图时默认进入真实主菜单，不自动开启测试关卡。
    // Without +map, normal startup opens the original main menu.
    const bool menuStartup = mapPath.empty();
    std::vector<std::uint8_t> bspBytes;
    std::string bspSource;
    if (!menuStartup)
    {
        if (!content.ReadFile(mapPath, bspBytes, bspSource, contentError))
        {
            const std::wstring message =
                L"No loadable BSP map was found in gameinfo SearchPaths.\n" +
                Utf8ToWide(contentError);
            ShowError(L"Blue Engine map error", message);
            return -1;
        }
        std::cout << "[Main] logical map: " << mapPath
            << "\n[Main] content source: " << bspSource << '\n';
        // 在任何地图材质加载之前挂载 BSP 内嵌资源。
    // BSP 数据已经由 ContentSystem 从松散文件或 VPK 中读取。
    // Mount embedded BSP resources before loading any map materials.
    // ContentSystem has already read the BSP from a loose file or VPK.
        if (!content.MountMapPak(
            bspBytes.data(),
            bspBytes.size(),
            mapPath,
            contentError))
        {
            ShowError(
                L"Blue Engine map resource error",
                L"Could not mount embedded BSP resources:\n" +
                Utf8ToWide(contentError));
            return -1;
        }

        std::cout << "[Content] map pak mounted: " << mapPath
            << "\n[Content] embedded files: "
            << content.MapPakFileCount() << '\n';

        // Runtime DLLs are resolved from the executable-relative bin directory,
        // never a hard-coded development path.
        // 运行时 DLL 始终从 EXE 相对的 bin 目录定位，不写死开发路径。
    }
    else
    {
        std::cout << "[Main] Source main menu startup; no BSP/physics world requested.\n";
    }

    const std::filesystem::path moduleDirectory = GetExeDirectory();
    const std::filesystem::path dependencyDirectory = moduleDirectory / L"bin";
    const std::filesystem::path enginePath = dependencyDirectory / L"Engine.dll";
    BlueDllSearchPath dllSearch;
    if (!dllSearch.Initialize(dependencyDirectory.c_str()))
    {
        ShowError(L"Blue Engine Launcher",
            L"Could not register the dependency directory:\n" +
            dependencyDirectory.wstring() + L"\n\n" + GetLastErrorString());
        return -1;
    }
    HMODULE engineDll = dllSearch.Load(enginePath.c_str());
    if (!engineDll)
    {
        ShowError(L"Failed to load Engine.dll", L"Path:\n" + enginePath.wstring() +
            L"\n\nError:\n" + GetLastErrorString());
        return -1;
    }

    const auto blueInit = reinterpret_cast<FnBlueEngineInit>(
        GetProcAddress(engineDll, "BlueEngine_Init"));
    const auto blueTick = reinterpret_cast<FnBlueEngineTick>(
        GetProcAddress(engineDll, "BlueEngine_Tick"));
    const auto blueBeginFrame = reinterpret_cast<FnBlueEngineTick>(
        GetProcAddress(engineDll, "BlueEngine_BeginFrame"));
    const auto blueShutdown = reinterpret_cast<FnBlueEngineShutdown>(
        GetProcAddress(engineDll, "BlueEngine_Shutdown"));
    const auto blueIsRunning = reinterpret_cast<FnBlueEngineIsRunning>(
        GetProcAddress(engineDll, "BlueEngine_IsRunning"));
    const auto blueSetWorldMesh = reinterpret_cast<FnBlueEngineSetWorldMesh>(
        GetProcAddress(engineDll, "BlueEngine_SetWorldMesh"));
    const auto blueSetPlayerSpawn = reinterpret_cast<FnBlueEngineSetPlayerSpawn>(
        GetProcAddress(engineDll, "BlueEngine_SetPlayerSpawn"));
    const auto blueInitializePhysics =
        reinterpret_cast<FnBlueEngineInitializePhysicsWorld>(
            GetProcAddress(engineDll, "BlueEngine_InitializePhysicsWorld"));
    if (!blueInit || !blueTick || !blueBeginFrame || !blueShutdown || !blueIsRunning ||
        !blueSetWorldMesh || !blueSetPlayerSpawn || !blueInitializePhysics)
    {
        ShowError(L"Blue Engine Launcher",
            L"Engine.dll is missing one or more required ABI exports.");
        FreeLibrary(engineDll);
        return -1;
    }

    BlueEngineConfig config{};
    config.size = sizeof(config);
    config.width = 1280;
    config.height = 720;
    // 优先使用 gameinfo.txt 中的名称；为空时使用默认名称。
    // Prefer the gameinfo.txt name; use the fallback when empty.
    config.title = content.GetGameName().empty()
        ? "Blue Engine"
        : content.GetGameName().c_str();
    // 显式参数覆盖自动选择；AUTO 交给 Engine 按系统规则选择。
    // Explicit arguments override automatic selection.
    config.renderApi = requestedGraphicsAPI;
    bool explicitAPI = false;
    for (int i = 1; i < argc; ++i)
        if (argv[i] && !_wcsnicmp(argv[i], L"-Graphics_API", 13) &&
            (argv[i][13] == 0 || argv[i][13] == L'=' || argv[i][13] == L' ')) explicitAPI = true;
    if (!explicitAPI)
    {
        using Query = const BlueGraphicsPreferenceAPI* (__cdecl*)(uint32_t, uint32_t);
        const auto query = reinterpret_cast<Query>(GetProcAddress(engineDll, "BlueEngine_GetGraphicsPreferenceAPI"));
        const auto* api = query ? query(1, sizeof(BlueGraphicsPreferenceAPI)) : nullptr;
        uint32_t backend = 0;
        const auto file = content.GetDiscovery().gameDirectory / L"cfg" / L"graphics_api.cfg";
        if (api && api->Read(file.c_str(), &backend) == BlueEntityResult::Ok)
            config.renderApi = backend == 11 ? BLUE_RENDER_D3D11 : backend == 12 ? BLUE_RENDER_D3D12 :
                               backend == 20 ? BLUE_RENDER_OPENGL : BLUE_RENDER_VULKAN;
    }
    if (!blueInit(&config))
    {
        ShowError(L"Blue Engine Launcher", L"BlueEngine_Init failed.");
        FreeLibrary(engineDll);
        return -1;
    }

    // Engine 已初始化，Blue tier0 应已由 Engine 的依赖链加载。
// Engine is initialized; its dependency chain should have loaded Blue tier0.
    BridgeRuntimeModule bridge;
    const std::filesystem::path bridgePath =
        dependencyDirectory / L"Bridge.dll";

    bridge.module = dllSearch.Load(bridgePath.c_str());
    if (!bridge.module)
    {
        // 先捕获错误，避免后续清理覆盖 GetLastError。
    // Capture the load error before cleanup changes GetLastError.
        const std::wstring loadError = GetLastErrorString();

        ShowError(
            L"Blue Engine bridge error",
            L"Could not load Bridge.dll:\n" +
            bridgePath.wstring() + L"\n\n" + loadError);

        blueShutdown();
        FreeLibrary(engineDll);
        return -1;
    }

    const auto bridgeInitialize =
        reinterpret_cast<BridgeRuntimeModule::InitializeFn>(
            GetProcAddress(bridge.module, "BlueBridge_Initialize"));

    bridge.shutdown =
        reinterpret_cast<BridgeRuntimeModule::ShutdownFn>(
            GetProcAddress(bridge.module, "BlueBridge_Shutdown"));

    if (!bridgeInitialize || !bridge.shutdown)
    {
        ShowError(
            L"Blue Engine bridge error",
            L"Bridge.dll is missing BlueBridge_Initialize or "
            L"BlueBridge_Shutdown.\nPlease deploy the rebuilt Bridge.dll.");

        bridge.Close();
        blueShutdown();
        FreeLibrary(engineDll);
        return -1;
    }

    if (bridgeInitialize() != 1u)
    {
        ShowError(
            L"Blue Engine bridge error",
            L"Bridge initialization failed.\n"
            L"Check that the loaded Blue tier0.dll exports "
            L"a compatible BlueTier0_GetAPI.");

        bridge.Close();
        blueShutdown();
        FreeLibrary(engineDll);
        return -1;
    }

    bridge.initialized = true;
    using LoadGameModulesFn = uint32_t(__cdecl*)(const wchar_t*);

    const auto loadGameModules = reinterpret_cast<LoadGameModulesFn>(
        GetProcAddress(bridge.module, "BlueBridge_LoadGameModules"));

    if (!loadGameModules)
    {
        ShowError(
            L"Blue Engine bridge error",
            L"Bridge.dll is missing BlueBridge_LoadGameModules.");

        bridge.Close();
        blueShutdown();
        FreeLibrary(engineDll);
        return -1;
    }

    if (loadGameModules(discovery.gameDirectory.c_str()) != 1u)
    {
        ShowError(
            L"Blue Engine game module error",
            L"Client/Server loading or interface lookup failed.\n"
            L"See the SourceGameModules log for the module path and error code.");

        bridge.Close();
        blueShutdown();
        FreeLibrary(engineDll);
        return -1;
    }

    std::wcout << L"[Main] Bridge initialized: "
        << bridgePath.wstring() << std::endl;
    using SourceStartLevelFn = uint32_t(__cdecl*)(const char*);
    using SourceRunFrameFn = uint32_t(__cdecl*)();
    SourceStartLevelFn sourceStartLevel = nullptr;
    SourceRunFrameFn sourceRunFrame = nullptr;
    // 实际成功状态独立保存；强制继续只影响流程，不能伪造初始化成功。
    // Keep actual success separate from the explicit continuation policy.
    bool sourceReady = false;
    bool sourceLevelRequested = !menuStartup;
    using SourceTakeLevelFn = uint32_t(__cdecl*)(BlueServerRequest*);
    using SourceStopLevelFn = uint32_t(__cdecl*)();
    const auto sourceTakeLevel = reinterpret_cast<SourceTakeLevelFn>(GetProcAddress(bridge.module,"BlueBridge_SourceTakeLevelRequest"));
    const auto sourceStopLevel = reinterpret_cast<SourceStopLevelFn>(GetProcAddress(bridge.module,"BlueBridge_SourceStopLevel"));
    if ((!sourceTakeLevel || !sourceStopLevel))
    {
        ShowError(L"Blue Engine Source lifecycle",L"Deploy the Bridge.dll with the concrete EngineServer provider.");
        bridge.Close();blueShutdown();FreeLibrary(engineDll);return -1;
    }
    const bool continueAfterSourceError = Blue::Debug::NoCoreDebug();
    using GameUIFn = uint32_t(__cdecl*)();
    using GameUILoadingFn = uint32_t(__cdecl*)(uint32_t, uint32_t);
    const auto gameUIInitialize = reinterpret_cast<GameUIFn>(GetProcAddress(bridge.module, "BlueBridge_InitializeGameUI"));
    const auto gameUIFrame = reinterpret_cast<GameUIFn>(GetProcAddress(bridge.module, "BlueBridge_GameUIFrame"));
    const auto gameUILoading = reinterpret_cast<GameUILoadingFn>(GetProcAddress(bridge.module, "BlueBridge_GameUILoading"));
    const auto clearWorld = reinterpret_cast<void(__cdecl*)()>(GetProcAddress(engineDll, "BlueEngine_ClearWorldMesh"));
    bool gameUIReady = false;

    // 游戏模块初始化是正常启动路径，不再依赖测试参数。
    // Game DLL initialization is the normal startup path, independent of test arguments.
    {
        sourceStartLevel = reinterpret_cast<SourceStartLevelFn>(
            GetProcAddress(bridge.module, "BlueBridge_SourceStartLevel"));
        sourceRunFrame = reinterpret_cast<SourceRunFrameFn>(
            GetProcAddress(bridge.module, "BlueBridge_SourceRunFrame"));
        if (!sourceStartLevel || !sourceRunFrame)
        {
            ShowError(L"Blue Engine Source lifecycle", L"Bridge.dll is missing real server lifecycle exports. Deploy the matching Bridge.dll.");
            bridge.Close();
            blueShutdown();
            FreeLibrary(engineDll);
            return -1;
        }
        using SourceInitializeFn = uint32_t(__cdecl*)();

        const auto initializeSource =
            reinterpret_cast<SourceInitializeFn>(
                GetProcAddress(
                    bridge.module,
                    "BlueBridge_SourceTestInitialize"));

        if (!initializeSource)
        {
            ShowError(
                L"Blue Engine Source initialization",
                L"Bridge.dll is missing BlueBridge_SourceTestInitialize.\n"
                L"Deploy the rebuilt Bridge.dll.");

            bridge.Close();
            blueShutdown();
            FreeLibrary(engineDll);
            return -1;
        }

        std::cout
            << "[Source] Initializing Source game modules by default.\n"
            << std::flush;

        // 初始化返回失败也保留后续调用：参数只抑制主动中止，不禁用 Source。
        // A failed result remains failed; the override continues the same path.
        sourceReady = initializeSource() == 1u;
        if (!sourceReady)
        {
            if (!continueAfterSourceError)
            {
                ShowError(
                    L"Blue Engine Source initialization",
                    L"Source DLL initialization failed. See SourceTest logs.");
                bridge.Close();
                blueShutdown();
                FreeLibrary(engineDll);
                return -1;
            }

            std::cerr
                << "[Source] -nocoredebug 1: Source initialization failed; "
                << "continuing actual Source level and frame calls.\n"
                << std::flush;
        }
        else
        {
            std::cout
                << "[Source] Client/Server initialization completed.\n"
                << (menuStartup
                    ? "[Source] Starting original GameUI without a level.\n"
                    : "[Source] Preparing BSP/Jolt before server level activation.\n")
                << std::flush;
        }
    }

    if (sourceReady)
    {
        if (!gameUIInitialize || !gameUIFrame || !gameUILoading)
        {
            ShowError(L"Blue Engine GameUI", L"Bridge.dll is missing the original GameUI lifecycle exports.");
            bridge.Close(); blueShutdown(); FreeLibrary(engineDll); return -1;
        }
        gameUIReady = gameUIInitialize() == 1u;
        if (!gameUIReady && !continueAfterSourceError)
        {
            ShowError(L"Blue Engine GameUI", L"Original GameUI initialization failed. See GameUI logs.");
            bridge.Close(); blueShutdown(); FreeLibrary(engineDll); return -1;
        }
    }
    if (gameUIReady)
    {
        gameUILoading(menuStartup ? 2u : 1u, 0);
        blueTick();
        gameUIFrame();
        blueTick();
    }

    if (!menuStartup && !SubmitBsp(blueSetWorldMesh, blueSetPlayerSpawn, blueInitializePhysics,
        blueTick, blueIsRunning, bspBytes, bspSource, discovery.gameDirectory.c_str(), content,
        gameUIReady ? gameUIFrame : nullptr))
    {
        ShowError(L"Blue Engine physics error",
            L"The BSP was rendered, but its Jolt collision world could not be created.");
        bridge.Close();
        blueShutdown();
        FreeLibrary(engineDll);
        return -1;
    }

    // 加载结果必须真实传给 GameUI，强制继续模式也不把失败变成成功。
    // Report the actual load result, even when the explicit continuation policy is enabled.
    bool initialLevelActivated = !sourceLevelRequested;
    if (sourceLevelRequested && (sourceReady || continueAfterSourceError))
        initialLevelActivated = sourceStartLevel(mapPath.c_str()) == 1u;
    if (sourceLevelRequested && !initialLevelActivated)
    {
        if (!continueAfterSourceError)
        {
            ShowError(L"Blue Engine Source lifecycle", L"Actual Source server level activation failed. See SourceLifecycle/SourceTest logs.");
            bridge.Close();
            blueShutdown();
            FreeLibrary(engineDll);
            return -1;
        }
        std::cerr << "[Source] -nocoredebug 1: level activation failed; continuing Source frames.\n" << std::flush;
    }

    if (!menuStartup && gameUIReady)
        gameUILoading(0, initialLevelActivated ? 0u : 1u);

    // Engine captures devices and drives its VPhysics-Jolt module each tick.
    // No Source game executable or Source launcher DLL participates in the pump.
    // Engine 负责设备/物理；Bridge 调用真实 server.dll。
    std::cout << "[Main] independent frame pump started\n" << std::flush;
    bool firstFrame = true;
    uint64_t profileFrames=0;double sourceMS=0,uiMS=0,engineMS=0;
    while (blueIsRunning())
    {
        // Poll/capture this frame's input before Source encodes commands and
        // simulates. Tick must not sample again and erase/advance that snapshot.
        blueBeginFrame();
        if (!blueIsRunning())
            break;
        // SDK ChangeLevel only queues an Engine request. Launcher owns BSP/Jolt replacement.
        if (sourceTakeLevel)
        {
            BlueServerRequest request{};
            request.size = sizeof(request);
            if (sourceTakeLevel(&request) == 1u)
            {
                bool changed = sourceStopLevel() == 1u;
                if (request.kind == BLUE_SERVER_END_GAME)
                {
                    sourceLevelRequested = false;
                    if (clearWorld)
                        clearWorld();
                    if (gameUIReady)
                    {
                        using ShowUIFn = uint32_t(__cdecl*)(uint32_t);
                        const auto show = reinterpret_cast<ShowUIFn>(
                            GetProcAddress(bridge.module, "BlueBridge_SetGameUIVisible"));
                        if (show)
                            show(1);
                    }
                }
                else if (request.kind == BLUE_SERVER_CHANGE_MAP)
                {
                    // Launcher 拥有关卡切换；Bridge 只把 SDK 请求转成原生队列。
                    // Launcher owns map replacement; Bridge only translates SDK requests.
                    if (gameUIReady)
                    {
                        gameUILoading(1, 0);
                        gameUIFrame();
                        blueTick();
                    }
                    const std::string nextMap = "maps/" + std::string(request.map) + ".bsp";
                    std::vector<uint8_t> nextBytes;
                    std::string nextSource, error;
                    changed = changed && content.ReadFile(nextMap, nextBytes, nextSource, error);
                    changed = changed && content.MountMapPak(
                        nextBytes.data(), nextBytes.size(), nextMap, error);
                    changed = changed && SubmitBsp(
                        blueSetWorldMesh, blueSetPlayerSpawn, blueInitializePhysics,
                        blueTick, blueIsRunning, nextBytes, nextSource,
                        discovery.gameDirectory.c_str(), content, gameUIReady ? gameUIFrame : nullptr);
                    if (changed)
                    {
                        mapPath = nextMap;
                        bspBytes.swap(nextBytes);
                        bspSource.swap(nextSource);
                        changed = sourceStartLevel(mapPath.c_str()) == 1u;
                        sourceLevelRequested = true;
                    }
                    if (gameUIReady)
                        gameUILoading(0, changed ? 0u : 1u);
                    if (!changed)
                        std::cerr << "[Source] Map transition failed: " << error << '\n' << std::flush;
                }
                if (!changed && !continueAfterSourceError)
                {
                    bridge.Close();
                    blueShutdown();
                    FreeLibrary(engineDll);
                    return -1;
                }
            }
        }
        const auto profileStart=std::chrono::steady_clock::now();
        if (sourceLevelRequested && (sourceReady || continueAfterSourceError) &&
            sourceRunFrame() != 1u)
        {
            if (!continueAfterSourceError)
            {
                ShowError(L"Blue Engine Source lifecycle", L"Source server simulation stopped unexpectedly.");
                bridge.Close();
                blueShutdown();
                FreeLibrary(engineDll);
                return -1;
            }
            std::cerr << "[Source] -nocoredebug 1: Source frame failed; continuing execution.\n" << std::flush;
        }
        const auto sourceEnd=std::chrono::steady_clock::now();
        if ((gameUIReady || continueAfterSourceError) && gameUIFrame && gameUIFrame() != 1u)
        {
            if (!continueAfterSourceError)
            {
                ShowError(L"Blue Engine GameUI", L"Original GameUI frame failed. See GameUI/VGUI logs.");
                bridge.Close(); blueShutdown(); FreeLibrary(engineDll); return -1;
            }
            std::cerr << "[GameUI] Frame failed; -nocoredebug continues the actual path.\n";
        }
        const auto uiEnd=std::chrono::steady_clock::now();
        blueTick();
        const auto engineEnd=std::chrono::steady_clock::now();
        sourceMS+=std::chrono::duration<double,std::milli>(sourceEnd-profileStart).count();
        uiMS+=std::chrono::duration<double,std::milli>(uiEnd-sourceEnd).count();
        engineMS+=std::chrono::duration<double,std::milli>(engineEnd-uiEnd).count();
        if(++profileFrames%60==0){std::cout<<"[FrameProfile] source="<<sourceMS/60<<" ms ui="<<uiMS/60<<" ms engine="<<engineMS/60<<" ms\n"<<std::flush;sourceMS=uiMS=engineMS=0;}
        if (firstFrame)
        {
            // 第一帧资源已经绘制/提交后，再结束主菜单的后台载入通知。
            // Complete menu background loading after its first real paint/presentation.
            if (menuStartup && gameUIReady) gameUILoading(0, 0);
            std::cout << (menuStartup
                ? "[Main] first original GameUI + Engine tick completed\n"
                : "[Main] first Engine + VPhysics tick completed\n") << std::flush;
            firstFrame = false;
        }
    }

    // 先停止桥接，再关闭 Engine。
    // Stop the bridge before shutting down Engine.
    bridge.Close();
    blueShutdown();
    FreeLibrary(engineDll);

    std::wcout << L"[Main] Shutdown OK\n";
    return 0;
}
