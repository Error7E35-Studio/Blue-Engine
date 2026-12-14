// Copyright (c) 2026 Error7E35 Studio (Blue Engine contributions).
// See the repository LICENSE.txt for Blue Engine licensing terms.

#include "BlueSourceBridge.h"

#include <windows.h>
#include <stdint.h>
#include <stdio.h>
#include <string>
#include <limits>
#include <cmath>

#include "BlueEngineAPI.h"
#include "BlueEngineVersion.h"
#include "BspBridge.h"

using FnBlueEngineInit = bool (*)(const BlueEngineConfig*);
using FnBlueEngineTick = void (*)();
using FnBlueEngineShutdown = void (*)();
using FnBlueEngineIsRunning = bool (*)();
using FnBlueEngineSetCamera = void (*)(const BlueCameraData*);
using FnBlueEngineSetWorldMesh = bool (*)(const BlueWorldMeshData*);
using FnBlueEngineGetInputSnapshot = bool (*)(BlueInputSnapshot*);
using FnBlueEngineSetPlayerState = void (*)(const BluePlayerStateData*);
using FnBlueEngineSetPlayerSpawn = void (*)(const BluePlayerSpawnData*);

// Runtime module state / 运行时模块状态。
// The bridge resolves a narrow exported C ABI dynamically so the Source module
// never links against Engine implementation classes. Function pointers are valid
// only while g_engineDll is loaded and are cleared before/after module teardown.
// Bridge 动态解析窄 C ABI，因此 Source 模块无需链接 Engine 实现类。函数指针
// 仅在 g_engineDll 已加载时有效，卸载前后都会被清空。
static HMODULE g_engineDll = nullptr;
static DLL_DIRECTORY_COOKIE g_dllDirectoryCookie = nullptr;
using FnRemoveDllDirectory = BOOL(WINAPI*)(DLL_DIRECTORY_COOKIE);
static FnRemoveDllDirectory g_removeDllDirectory = nullptr;
static bool g_modernDllSearchActive = false;
static bool g_legacyDllSearchActive = false;

static FnBlueEngineInit g_BlueInit = nullptr;
static FnBlueEngineTick g_BlueTick = nullptr;
static FnBlueEngineShutdown g_BlueShutdown = nullptr;
static FnBlueEngineIsRunning g_BlueIsRunning = nullptr;
static FnBlueEngineSetCamera g_BlueSetCamera = nullptr;
static FnBlueEngineSetWorldMesh g_BlueSetWorldMesh = nullptr;
static FnBlueEngineGetInputSnapshot g_BlueGetInputSnapshot = nullptr;
static FnBlueEngineSetPlayerState g_BlueSetPlayerState = nullptr;
static FnBlueEngineSetPlayerSpawn g_BlueSetPlayerSpawn = nullptr;

static bool g_loaded = false;
static bool g_initialized = false;
static bool g_ownsRuntime = false;
static bool g_inTick = false;

// Exchange bookkeeping / 交换记账。frameIndex 为旧相机入口合成 tick；
// the last input sequence enforces consume-once mouse deltas; BSP paths avoid
// reparsing an unchanged map while preserving whether the previous load succeeded.
// last input sequence 保证鼠标增量只消费一次；BSP 路径用于避免重复解析，
// 同时保留上次加载成功与否的结果。
static float g_stagedMouseX = 0, g_stagedMouseY = 0;
static uint64_t g_frameIndex = 0;
static uint64_t g_lastDeliveredInputSequence = 0;
static std::string g_lastRequestedBspPath;
static std::string g_loadedBspPath;

static void BridgeLog(const char* text)
{
    // Mirror diagnostics to the debugger and console without depending on the
    // Engine/tier0 logger; logging must remain usable before Engine_Init succeeds.
    // 同时输出到调试器与控制台，不依赖 Engine/tier0 日志，保证初始化失败也可诊断。
    OutputDebugStringA(text);
    OutputDebugStringA("\n");

    printf("%s\n", text);
}

static std::wstring GetDirectoryFromPath(const std::wstring& path)
{
    // Windows paths may contain either separator. Returning "." preserves the
    // existing relative-search fallback for a bare module name.
    // Windows 路径可包含两种分隔符；无目录时返回 "." 以保留相对搜索后备。
    size_t pos = path.find_last_of(L"\\/");

    if (pos == std::wstring::npos)
        return L".";

    return path.substr(0, pos);
}

static bool FileExistsW(const std::wstring& path)
{
    DWORD attr = GetFileAttributesW(path.c_str());

    return attr != INVALID_FILE_ATTRIBUTES &&
        !(attr & FILE_ATTRIBUTE_DIRECTORY);
}

static void ResetDllSearchPath()
{
    // Remove only the search scope installed by this Bridge instance. The
    // modern cookie is process-safe; the legacy fallback is needed on Windows 7
    // systems that do not export the KB2533623 directory APIs.
    // 只撤销本 Bridge 安装的搜索范围。新式 cookie 可精确撤销；未提供
    // KB2533623 DLL 目录 API 的 Windows 7 使用 SetDllDirectory 回退。
    if (g_dllDirectoryCookie && g_removeDllDirectory)
        g_removeDllDirectory(g_dllDirectoryCookie);
    else if (g_legacyDllSearchActive)
        SetDllDirectoryW(L"");

    g_dllDirectoryCookie = nullptr;
    g_removeDllDirectory = nullptr;
    g_modernDllSearchActive = false;
    g_legacyDllSearchActive = false;
}

static bool ConfigureDllSearchPath(const std::wstring& directory)
{
    using FnSetDefaultDllDirectories = BOOL(WINAPI*)(DWORD);
    using FnAddDllDirectory = DLL_DIRECTORY_COOKIE(WINAPI*)(PCWSTR);

    ResetDllSearchPath();

    HMODULE kernel32 = GetModuleHandleW(L"kernel32.dll");
    if (kernel32)
    {
        const auto setDefault = reinterpret_cast<FnSetDefaultDllDirectories>(
            GetProcAddress(kernel32, "SetDefaultDllDirectories"));
        const auto addDirectory = reinterpret_cast<FnAddDllDirectory>(
            GetProcAddress(kernel32, "AddDllDirectory"));
        g_removeDllDirectory = reinterpret_cast<FnRemoveDllDirectory>(
            GetProcAddress(kernel32, "RemoveDllDirectory"));

        if (setDefault && addDirectory && g_removeDllDirectory &&
            setDefault(LOAD_LIBRARY_SEARCH_DEFAULT_DIRS |
                LOAD_LIBRARY_SEARCH_USER_DIRS))
        {
            g_dllDirectoryCookie = addDirectory(directory.c_str());
            if (g_dllDirectoryCookie)
            {
                g_modernDllSearchActive = true;
                return true;
            }
        }
    }

    g_removeDllDirectory = nullptr;
    g_legacyDllSearchActive = SetDllDirectoryW(directory.c_str()) != FALSE;
    return g_legacyDllSearchActive;
}

static std::wstring GetCurrentProcessDirectory()
{
    wchar_t path[MAX_PATH]{};

    DWORD len = GetModuleFileNameW(nullptr, path, MAX_PATH);

    if (len == 0 || len >= MAX_PATH)
        return L".";

    return GetDirectoryFromPath(path);
}

static std::wstring GetThisModuleDirectory()
{
    // Resolve the DLL containing this function without incrementing its refcount.
    // 从函数地址定位当前 Bridge DLL，UNCHANGED_REFCOUNT 避免人为延长模块生命周期。
    HMODULE module = nullptr;

    BOOL ok = GetModuleHandleExW(
        GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS |
        GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
        reinterpret_cast<LPCWSTR>(&GetThisModuleDirectory),
        &module
    );

    if (!ok || !module)
        return GetCurrentProcessDirectory();

    wchar_t path[MAX_PATH]{};

    DWORD len = GetModuleFileNameW(module, path, MAX_PATH);

    if (len == 0 || len >= MAX_PATH)
        return GetCurrentProcessDirectory();

    return GetDirectoryFromPath(path);
}

static std::wstring PickEngineDllPath()
{
    /*
        推荐目录：

        Source 进程目录/
            Bin/
                Engine.dll
    */

    std::wstring bridgeDir = GetThisModuleDirectory();
    std::wstring processDir = GetCurrentProcessDirectory();

    // Blue Engine follows the Source-style runtime boundary: the process
    // executable is in the game root and all engine modules are in root/bin.
    // Source may statically host this Bridge inside <root>/<game>/bin/x64/client.dll,
    // so module-relative candidates walk back to the same canonical root/bin.
    // Blue Engine 遵循 Source 风格运行时边界：EXE 位于游戏根目录，所有引擎
    // 模块位于 root/bin。Bridge 可能静态进入 <root>/<game>/bin/x64/client.dll，
    // 因此模块相对候选只回溯到同一个标准 root/bin，不再接受根目录 Engine.dll。
    const std::wstring candidates[] =
    {
        processDir + L"\\bin\\Engine.dll",
        bridgeDir + L"\\..\\..\\..\\bin\\Engine.dll",
        bridgeDir + L"\\..\\..\\bin\\Engine.dll",
        processDir + L"\\bin\\BlueEngine.dll",
        bridgeDir + L"\\..\\..\\..\\bin\\BlueEngine.dll",
        bridgeDir + L"\\..\\..\\bin\\BlueEngine.dll"
    };

    for (const std::wstring& path : candidates)
    {
        if (FileExistsW(path))
            return path;
    }

    return L"";
}

static std::string WideToUtf8(const std::wstring& text)
{
    // Windows loader paths are UTF-16; diagnostic output is UTF-8. The first
    // call obtains space including NUL and the final resize removes that NUL.
    // Windows 加载器路径是 UTF-16，日志使用 UTF-8。首次调用计算含 NUL 容量，
    // 最后再移除 string 中的终止 NUL。
    if (text.empty())
        return std::string();

    int size = WideCharToMultiByte(
        CP_UTF8,
        0,
        text.c_str(),
        -1,
        nullptr,
        0,
        nullptr,
        nullptr
    );

    if (size <= 0)
        return std::string();

    std::string result;
    result.resize(static_cast<size_t>(size));

    WideCharToMultiByte(
        CP_UTF8,
        0,
        text.c_str(),
        -1,
        &result[0],   // 关键：别用 result.data()
        size,
        nullptr,
        nullptr
    );

    if (!result.empty() && result[result.size() - 1] == '\0')
    {
        result.resize(result.size() - 1);
    }

    return result;
}

static bool LoadBlueRuntimeDll()
{
    // Load and validate the ABI atomically from the caller's perspective. A DLL
    // with any required export missing is rejected and all partial state removed.
    // 从调用者视角原子地加载并校验 ABI；任一必需导出缺失都拒绝该 DLL，
    // 并完整回滚部分加载状态。
    if (g_loaded)
        return true;

    std::wstring dllPath = PickEngineDllPath();

    if (dllPath.empty())
    {
        BridgeLog("[BlueSourceBridge] Runtime DLL not found.");
        BridgeLog("[BlueSourceBridge] Expected: Bin\\Engine.dll or Bin\\BlueEngine.dll");
        return false;
    }

    std::wstring dllDir = GetDirectoryFromPath(dllPath);

    if (!ConfigureDllSearchPath(dllDir))
    {
        BridgeLog("[BlueSourceBridge] Could not configure the bin DLL search path.");
        return false;
    }

    const DWORD loadFlags = g_modernDllSearchActive
        ? (LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR |
            LOAD_LIBRARY_SEARCH_DEFAULT_DIRS |
            LOAD_LIBRARY_SEARCH_USER_DIRS)
        : LOAD_WITH_ALTERED_SEARCH_PATH;
    g_engineDll = LoadLibraryExW(dllPath.c_str(), nullptr, loadFlags);

    if (!g_engineDll)
    {
        DWORD err = GetLastError();

        char buffer[512]{};
        sprintf_s(
            buffer,
            "[BlueSourceBridge] LoadLibraryEx failed. err=%lu path=%s",
            err,
            WideToUtf8(dllPath).c_str()
        );

        BridgeLog(buffer);

        ResetDllSearchPath();
        return false;
    }

    g_BlueInit = reinterpret_cast<FnBlueEngineInit>(
        GetProcAddress(g_engineDll, "BlueEngine_Init")
        );

    g_BlueTick = reinterpret_cast<FnBlueEngineTick>(
        GetProcAddress(g_engineDll, "BlueEngine_Tick")
        );

    g_BlueShutdown = reinterpret_cast<FnBlueEngineShutdown>(
        GetProcAddress(g_engineDll, "BlueEngine_Shutdown")
        );

    g_BlueIsRunning = reinterpret_cast<FnBlueEngineIsRunning>(
        GetProcAddress(g_engineDll, "BlueEngine_IsRunning")
        );

    g_BlueSetCamera = reinterpret_cast<FnBlueEngineSetCamera>(
        GetProcAddress(g_engineDll, "BlueEngine_SetCamera")
        );

    g_BlueSetWorldMesh = reinterpret_cast<FnBlueEngineSetWorldMesh>(
        GetProcAddress(g_engineDll, "BlueEngine_SetWorldMesh")
        );
    g_BlueGetInputSnapshot = reinterpret_cast<FnBlueEngineGetInputSnapshot>(
        GetProcAddress(g_engineDll, "BlueEngine_GetInputSnapshot")
        );
    g_BlueSetPlayerState = reinterpret_cast<FnBlueEngineSetPlayerState>(
        GetProcAddress(g_engineDll, "BlueEngine_SetPlayerState")
        );
    g_BlueSetPlayerSpawn = reinterpret_cast<FnBlueEngineSetPlayerSpawn>(
        GetProcAddress(g_engineDll, "BlueEngine_SetPlayerSpawn")
        );

    if (!g_BlueInit ||
        !g_BlueTick ||
        !g_BlueShutdown ||
        !g_BlueIsRunning ||
        !g_BlueSetCamera ||
        !g_BlueSetWorldMesh ||
        !g_BlueGetInputSnapshot ||
        !g_BlueSetPlayerState ||
        !g_BlueSetPlayerSpawn)
    {
        BridgeLog("[BlueSourceBridge] Missing BlueEngine exports.");

        FreeLibrary(g_engineDll);
        g_engineDll = nullptr;

        g_BlueInit = nullptr;
        g_BlueTick = nullptr;
        g_BlueShutdown = nullptr;
        g_BlueIsRunning = nullptr;
        g_BlueSetCamera = nullptr;
        g_BlueSetWorldMesh = nullptr;
        g_BlueGetInputSnapshot = nullptr;
        g_BlueSetPlayerState = nullptr;
        g_BlueSetPlayerSpawn = nullptr;

        ResetDllSearchPath();

        return false;
    }

    g_loaded = true;

    std::string log = "[BlueSourceBridge] Runtime DLL loaded: ";
    log += WideToUtf8(dllPath);
    BridgeLog(log.c_str());

    return true;
}

bool BlueSourceBridge::Init()
{
    // Idempotence is required because map, input, and state entry points can all
    // be the first bridge call made by Source. / 地图、输入、状态入口都可能是首次调用，因此必须幂等。
    if (g_initialized)
        return true;

    if (!LoadBlueRuntimeDll())
        return false;

    // Launcher 已创建窗口与主循环时只附着，不重复初始化或接管其生命周期。
    // Attach to a running Launcher-owned runtime without reinitializing its window/lifetime.
    if(g_BlueIsRunning && g_BlueIsRunning())
    {
        g_initialized=true;
        g_ownsRuntime=false;
        g_lastDeliveredInputSequence=0;
        BridgeLog("[BlueSourceBridge] Attached to the existing Engine runtime.");
        return true;
    }

    BlueEngineConfig config{};
    config.size = sizeof(BlueEngineConfig);
    config.width = 1280;
    config.height = 720;
    config.title = BLUE_ENGINE_WINDOW_TITLE;
    config.renderApi = BLUE_RENDER_AUTO;

    if (!g_BlueInit(&config))
    {
        BridgeLog("[BlueSourceBridge] BlueEngine_Init failed.");
        return false;
    }

    g_initialized = true;
    g_ownsRuntime = true;
    g_stagedMouseX = g_stagedMouseY = 0;
    g_frameIndex = 0;
    g_lastDeliveredInputSequence = 0;
    g_lastRequestedBspPath.clear();
    g_loadedBspPath.clear();

    BridgeLog("[BlueSourceBridge] BlueEngine_Init OK.");

    return true;
}

void BlueSourceBridge::Shutdown()
{
    // Strict teardown order: call into Engine while exports are valid, clear
    // bridge state, unload the module, then remove the DLL search-directory cookie.
    // 严格退出顺序：导出有效时先关闭 Engine，再清状态、卸载模块、移除搜索目录 cookie。
    if (g_initialized && g_ownsRuntime && g_BlueShutdown)
    {
        g_BlueShutdown();
    }

    g_initialized = false;
    g_ownsRuntime = false;
    g_loaded = false;
    g_inTick = false;
    g_stagedMouseX = g_stagedMouseY = 0;
    g_frameIndex = 0;
    g_lastDeliveredInputSequence = 0;
    g_lastRequestedBspPath.clear();
    g_loadedBspPath.clear();

    g_BlueInit = nullptr;
    g_BlueTick = nullptr;
    g_BlueShutdown = nullptr;
    g_BlueIsRunning = nullptr;
    g_BlueSetCamera = nullptr;
    g_BlueSetWorldMesh = nullptr;
    g_BlueGetInputSnapshot = nullptr;
    g_BlueSetPlayerState = nullptr;
    g_BlueSetPlayerSpawn = nullptr;

    if (g_engineDll)
    {
        FreeLibrary(g_engineDll);
        g_engineDll = nullptr;
    }

    ResetDllSearchPath();

    BridgeLog("[BlueSourceBridge] Shutdown.");
}

bool BlueSourceBridge::IsInitialized()
{
    return g_initialized;
}

bool BlueSourceBridge::SetMapFromSource(const char* absoluteBspPath)
{
    // This function is the BSP-to-Engine choke point. BspBridge owns parsing and
    // temporary converted buffers; Engine sees only its generic world mesh ABI.
    // 这是 BSP 进入 Engine 的唯一收口。BspBridge 拥有解析与临时转换缓冲；
    // Engine 只看到自身的通用世界网格 ABI。
    if (!absoluteBspPath || absoluteBspPath[0] == '\0')
        return false;

    if (!Init() || !g_BlueSetWorldMesh)
        return false;

    const std::string requestedPath(absoluteBspPath);
    if (requestedPath == g_lastRequestedBspPath)
        return requestedPath == g_loadedBspPath;

    g_lastRequestedBspPath = requestedPath;

    std::string log = "[BlueSourceBridge] Parsing Source BSP in Bridge: ";
    log += requestedPath;
    BridgeLog(log.c_str());

    const int handle = Bsp_Load(requestedPath.c_str());
    if (handle < 0)
    {
        BridgeLog("[BlueSourceBridge] Bsp_Load failed.");
        return false;
    }

    BspMeshSlice slice{};
    if (Bsp_GetMesh(handle, &slice) != 0 || !slice.valid ||
        slice.vertexCount <= 0 || slice.indexCount <= 0)
    {
        Bsp_Free(handle);
        BridgeLog("[BlueSourceBridge] Bsp_GetMesh failed.");
        return false;
    }

    static_assert(sizeof(BspVertex) == sizeof(BlueWorldVertex));
    static_assert(sizeof(BspVertex) == 16);

    // The pointers below borrow BspCache storage. BlueEngine_SetWorldMesh must
    // consume/copy synchronously because Bsp_Free invalidates them immediately.
    // 下列指针借用 BspCache 存储。BlueEngine_SetWorldMesh 必须同步消费/复制，
    // 因为随后的 Bsp_Free 会立即使指针失效。两个 static_assert 保护 reinterpret_cast 布局契约。
    BlueWorldMeshData worldMesh{};
    worldMesh.size = sizeof(worldMesh);
    worldMesh.vertices = reinterpret_cast<const BlueWorldVertex*>(slice.vertices);
    worldMesh.vertexCount = static_cast<uint32_t>(slice.vertexCount);
    worldMesh.indices = slice.indices;
    worldMesh.indexCount = static_cast<uint32_t>(slice.indexCount);
    worldMesh.sourceFaceCount = static_cast<uint32_t>(slice.numFaces);
    worldMesh.skippedFaceCount = static_cast<uint32_t>(slice.numFacesSkipped);

    for (int i = 0; i < 3; ++i)
    {
        worldMesh.boundsMins[i] = slice.worldspawnMins[i];
        worldMesh.boundsMaxs[i] = slice.worldspawnMaxs[i];
    }

    const bool accepted = g_BlueSetWorldMesh(&worldMesh);

    if (accepted && slice.hasPlayerStart && g_BlueSetPlayerSpawn)
    {
        // Entity selection occurs in BspBridge, but coordinate conversion occurs
        // here, at the Source/Engine semantic boundary. The typo flag is metadata
        // only: info_player_start and info_player_strat produce the same packet.
        // 实体选择在 BspBridge 内完成，坐标转换则在 Source/Engine 语义边界完成。
        // 拼写兼容标记只是元数据；info_player_start 与 info_player_strat 生成相同出生包。
        BluePlayerSpawnData spawn{};
        spawn.size = sizeof(spawn);
        // 坐标反射属于 Source Bridge，独立 Engine 不感知 Source 坐标系。
        spawn.origin[0] = slice.playerStartOrigin[0];
        spawn.origin[1] = -slice.playerStartOrigin[1];
        spawn.origin[2] = slice.playerStartOrigin[2];
        spawn.angles[0] = slice.playerStartAngles[0];
        spawn.angles[1] = -slice.playerStartAngles[1];
        spawn.angles[2] = -slice.playerStartAngles[2];
        spawn.valid = 1;
        g_BlueSetPlayerSpawn(&spawn);
        BridgeLog(slice.playerStartUsedTypo
            ? "[BlueSourceBridge] Submitted compatibility info_player_strat spawn."
            : "[BlueSourceBridge] Submitted info_player_start spawn.");
    }
    Bsp_Free(handle);

    if (!accepted)
    {
        BridgeLog("[BlueSourceBridge] BlueEngine_SetWorldMesh failed.");
        return false;
    }

    g_loadedBspPath = requestedPath;
    BridgeLog("[BlueSourceBridge] Source BSP submitted as a generic world mesh.");
    return true;
}

bool BlueSourceBridge::PullMovementInput(MovementInput* output)
{
    // Engine owns device capture; Source owns interpretation. Copying through a
    // bridge packet avoids sharing window/input objects or mutable buffers.
    // Engine 拥有设备捕获，Source 拥有输入解释；通过桥接数据包复制，
    // 避免共享窗口/输入对象或可变缓冲。
    if (!output || !Init() || !g_BlueGetInputSnapshot)
        return false;

    BlueInputSnapshot snapshot{};
    snapshot.size = sizeof(snapshot);
    if (!g_BlueGetInputSnapshot(&snapshot) || !snapshot.active)
        return false;

    output->forwardMove = snapshot.forwardMove;
    output->sideMove = snapshot.sideMove;
    output->upMove = snapshot.upMove;
    output->frameDeltaSeconds = snapshot.frameDeltaSeconds;
    output->buttons = snapshot.buttons;
    output->sequence = snapshot.sequence;
    output->active = true;

    // Source may generate multiple CUserCmds per rendered frame. Held buttons
    // remain present in every copy, while edge-like mouse deltas are consumed once.
    // Source 可能在一个渲染帧内生成多个 CUserCmd：按键保持，类似边沿事件的
    // 鼠标增量仅在 sequence 改变时消费一次。符号反转属于坐标/视角语义转换。
    if (snapshot.sequence != g_lastDeliveredInputSequence)
    {
        output->lookPitchDelta = snapshot.lookDelta[1] * 0.1f;
        output->lookYawDelta = -snapshot.lookDelta[0] * 0.1f;
        g_lastDeliveredInputSequence = snapshot.sequence;
    }
    else
    {
        output->lookPitchDelta = 0.0f;
        output->lookYawDelta = 0.0f;
    }
    return true;
}

void BlueSourceBridge::StageMouseDelta(float x, float y)
{
    g_stagedMouseX = std::isfinite(x) ? x : 0.f;
    g_stagedMouseY = std::isfinite(y) ? y : 0.f;
}
bool BlueSourceBridge::ConsumeMouseDelta(float* x, float* y)
{
    if (!x || !y || !g_initialized) return false;
    *x = g_stagedMouseX; *y = g_stagedMouseY;
    g_stagedMouseX = g_stagedMouseY = 0;
    return true;
}

bool BlueSourceBridge::ConsumeStartupMap(char* output, uint32_t capacity)
{
    if (!output || capacity < 2)
        return false;

    output[0] = '\0';
    const DWORD length = GetEnvironmentVariableA(
        "BLUE_ENGINE_START_MAP", output, static_cast<DWORD>(capacity));
    if (length == 0 || length >= capacity)
    {
        output[0] = '\0';
        return false;
    }

    // Reject console separators and quoting characters before Source constructs
    // a command. / Source 构造命令前拒绝控制台分隔符与引号，避免命令注入。
    for (DWORD index = 0; index < length; ++index)
    {
        const char character = output[index];
        const bool safe =
            (character >= 'a' && character <= 'z') ||
            (character >= 'A' && character <= 'Z') ||
            (character >= '0' && character <= '9') ||
            character == '_' || character == '-' || character == '/';
        if (!safe)
        {
            output[0] = '\0';
            SetEnvironmentVariableA("BLUE_ENGINE_START_MAP", nullptr);
            return false;
        }
    }

    SetEnvironmentVariableA("BLUE_ENGINE_START_MAP", nullptr);
    return true;
}

void BlueSourceBridge::PushPlayerStateAndTick(const PlayerState& state)
{
    // Guard against recursive ticking and reject non-authoritative/invalid state.
    // The bridge copies values, reflects Source Y/yaw/roll into Engine convention,
    // publishes the state, and only then advances rendering by one tick.
    // 防止递归 Tick，并拒绝非权威/无效状态。Bridge 拷贝数值，将 Source 的
    // Y/yaw/roll 反射到 Engine 约定，先发布玩家状态，再推进一次渲染 Tick。
    if (g_inTick || !state.valid || !Init() ||
        !g_BlueIsRunning || !g_BlueIsRunning() || !g_BlueSetPlayerState)
    {
        return;
    }

    g_inTick = true;
    BluePlayerStateData blueState{};
    blueState.size = sizeof(blueState);
    blueState.origin[0] = state.origin[0];
    blueState.origin[1] = -state.origin[1];
    blueState.origin[2] = state.origin[2];
    blueState.velocity[0] = state.velocity[0];
    blueState.velocity[1] = -state.velocity[1];
    blueState.velocity[2] = state.velocity[2];
    blueState.viewAngles[0] = state.viewAngles[0];
    blueState.viewAngles[1] = -state.viewAngles[1];
    blueState.viewAngles[2] = -state.viewAngles[2];
    blueState.fov = state.fov;
    blueState.nearZ = state.nearZ;
    blueState.farZ = state.farZ;
    blueState.simulationTick = state.simulationTick;
    blueState.flags = state.flags;
    blueState.valid = 1;
    g_BlueSetPlayerState(&blueState);
    // 宿主拥有的运行时由 Launcher 每帧推进一次。
    // Launcher advances an attached runtime exactly once per frame.
    if(g_ownsRuntime)g_BlueTick();
    g_inTick = false;
}

void BlueSourceBridge::PushCameraAndTick(
    float ox,
    float oy,
    float oz,

    float pitch,
    float yaw,
    float roll,

    float fov
)
{
    // Legacy camera-only callers have no simulation tick; generate a monotonic
    // bridge-local sequence while routing through the authoritative state path.
    // 旧相机调用者没有 simulation tick，因此生成 Bridge 本地单调序号，
    // 但仍复用唯一玩家状态通道。
    PlayerState state{};
    state.origin[0] = ox;
    state.origin[1] = oy;
    state.origin[2] = oz;
    state.viewAngles[0] = pitch;
    state.viewAngles[1] = yaw;
    state.viewAngles[2] = roll;
    state.fov = fov;
    state.simulationTick = g_frameIndex++;
    state.valid = true;
    PushPlayerStateAndTick(state);
}
void BlueSourceBridge::SetFromSourceView(
    float ox,
    float oy,
    float oz,

    float pitch,
    float yaw,
    float roll,

    float fov
)
{
    PushCameraAndTick(
        ox,
        oy,
        oz,

        pitch,
        yaw,
        roll,

        fov
    );
}
