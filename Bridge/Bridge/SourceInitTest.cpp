// Copyright (c) 2026 Error7E35 Studio (Blue Engine contributions).
// See the repository LICENSE.txt for Blue Engine licensing terms.

// Source 接口使用窄字符 ABI。
// Source interfaces use the narrow-character ABI.
#ifdef _UNICODE
#undef _UNICODE
#endif

#ifdef UNICODE
#undef UNICODE
#endif

#if !defined(_MSC_VER) || !defined(_M_X64) || defined(_DEBUG)
#error Build SourceInitTest.cpp as Release Windows x64.
#endif

#ifndef COMPILER_MSVC
#define COMPILER_MSVC 1
#endif

#ifndef COMPILER_MSVC64
#define COMPILER_MSVC64 1
#endif

#ifndef PLATFORM_64BITS
#define PLATFORM_64BITS 1
#endif

#include "../../Blue Engine Core/tier0/DebugPolicy.h"
#include "BlueTier0Binding.h"
#include "BridgeExport.h"

#include "SourceServerLifecycle.h"
#include <cassert>
#include <cstdint>
#include <cstdio>
#include <mutex>
#include <string>
#include <unordered_map>
#include <chrono>

// 使用 SDK 的真实接口声明。
// Use the SDK's actual interface declarations.
#include "cdll_int.h"
#include "datacache/idatacache.h"
#include "eiface.h"
#include "iprediction.h"
#include "SourceInputCodes.h"
#include "inputsystem/IInputSystem.h"
IInputSystem* BlueBridge_GetInputSystem();
#include "scenefilecache/ISceneFileCache.h"

// Provider 对象由 Bridge 管理，必须先初始化再登记接口。
// Bridge owns providers; initialize them before registering interfaces.
bool BlueBridge_InitializeVoiceProvider(int maxClients);

bool BlueBridge_InitializeCvarProvider(CreateInterfaceFn hostFactory);

bool BlueBridge_InitializeRandomProvider();

bool BlueBridge_InitializeProcessProvider(CreateInterfaceFn hostFactory);

bool BlueBridge_InitializeServerStringTables();
bool BlueBridge_InitializeQueuedLoader(const wchar_t *, CreateInterfaceFn);
void BlueBridge_PumpQueuedLoader();
void BlueBridge_PrepareQueuedLoaderUnload();
bool BlueBridge_InitializeInputSystem(CreateInterfaceFn factory);
void BlueBridge_PollInputSystem();
bool BlueBridge_PrepareClientVGUI();
bool BlueBridge_InitializeSpatialPartition();
bool BlueBridge_InitializeGameEvents(const wchar_t *gameDirectory);
bool BlueBridge_InitializeHostCvars(CreateInterfaceFn factory);
bool BlueBridge_InitializeGameHost(uint32_t maxClients);
bool BlueBridge_InitializeEngineServer(const wchar_t *, CGlobalVars *, HMODULE, void *);
void BlueBridge_SetServerPhase(uint32_t);
void BlueBridge_PumpServerServices();
bool BlueBridge_InitializeStaticProps(const wchar_t *);
bool BlueBridge_InitializeEngineSound();
bool BlueBridge_InitializeModelInfo();
bool BlueBridge_InitializeEngineTrace();
bool BlueBridge_InitializeFileSystem();
bool BlueBridge_InitializeMaterialSystem();
bool BlueBridge_InitializeEngineClient();
bool BlueBridge_InitializeClientScene();
bool BlueBridge_InitializeClientEffects();
bool BlueBridge_InitializeClientDebug();
bool BlueBridge_InitializeClientStringTables();
bool BlueBridge_InitializeClientShadows();
bool BlueBridge_InitializeClientTools();
void BlueBridge_PumpClientEffects();
void BlueBridge_PumpMaterialModeChanges();
bool BlueBridge_InitializeClientCollision();
void BlueBridge_PumpClientHost();
bool BlueBridge_InitializeVGUI();
void BlueBridge_PresentHostLoading();
bool BlueBridge_InitializePhysics();
bool BlueBridge_InitializeServerTools();
bool BlueBridge_InitializeSoundEmitter();
bool BlueBridge_InitializeGameStats();
bool BlueBridge_InitializeServerPluginHelpers();
bool BlueBridge_InitializeDataCache(CreateInterfaceFn factory);
bool BlueBridge_InitializeSceneFileCache(const wchar_t *gameDirectory, CreateInterfaceFn factory);

namespace
{
IServerGameDLL *g_testServer = nullptr;
IBaseClientDLL *g_testClient = nullptr;

// 借用 SourceGameModules 持有的真实模块；在卸载前停止生命周期。
HMODULE g_serverModule = nullptr;
HMODULE g_gameUIClientModule = nullptr;
bool g_serverInitAttempted = false;
bool g_clientInitAttempted = false;
bool g_initializationHadErrors = false;
BlueSource::EngineServerBase *g_engineServer = nullptr;
BlueSource::ServerLifecycle g_serverLifecycle;
CGlobalVars *g_activeServerGlobals = nullptr;
bool g_attempted = false;
bool g_serverInitialized = false;
bool g_clientInitialized = false;
bool g_postInitialized = false;

// 静态存储先清零，再执行 SDK 构造函数。
// Static storage is zero-initialized before SDK construction.
CGlobalVars g_serverGlobals(false);
CGlobalVarsBase g_clientGlobals(true);

std::mutex g_interfacesMutex;
std::unordered_map<std::string, void *> g_interfaces;

void Log(BlueTier0LogLevel level, const char *text)
{
    BlueTier0Binding::Get().WriteText(level, "SourceTest", text);
}

// 开关开启时只记录，不改变控制流；普通模式保持原来的主动退出。
// With the override, return to the next statement without disabling Source.
void ReportSourceFailure(const char *reason)
{
    g_initializationHadErrors = true;
    Log(BlueTier0LogLevel::Error, reason);
    if (Blue::Debug::NoCoreDebug())
    {
        Log(BlueTier0LogLevel::Warning,
            "-nocoredebug 1: explicit Source stop suppressed; continuing execution.");
        return;
    }
    BlueTier0Binding::Exit(3);
}

void *Lookup(const char *factoryName, const char *version, int *returnCode)
{
    void *object = nullptr;

    {
        std::lock_guard<std::mutex> lock(g_interfacesMutex);

        if (version)
        {
            const auto found = g_interfaces.find(version);

            if (found != g_interfaces.end())
                object = found->second;
        }
    }

    if (returnCode)
        *returnCode = object ? 0 : 1;

    char message[512]{};
    std::snprintf(message, sizeof(message), "%s: %s -> %s", factoryName, version ? version : "(null)",
                  object ? "provided" : "MISSING");

    Log(object ? BlueTier0LogLevel::Info : BlueTier0LogLevel::Warning, message);

    // 缺少真实实现时返回 nullptr。
    // Missing implementations return nullptr.
    return object;
}

void *__cdecl EngineFactory(const char *name, int *result)
{
    return Lookup("EngineFactory", name, result);
}

void *__cdecl PhysicsFactory(const char *name, int *result)
{
    return Lookup("PhysicsFactory", name, result);
}

void *__cdecl FileSystemFactory(const char *name, int *result)
{
    return Lookup("FileSystemFactory", name, result);
}

// 在进入 SDK 前一次列出缺失依赖；不改变 DLLInit/Init 的真实调用和返回值。
// List missing dependencies before entering SDK code; preserve actual calls and results.
void ReportInitializationInterfaces(const char *stage, const char *const *versions, size_t count)
{
    size_t missing = 0;
    for (size_t i = 0; i < count; ++i)
    {
        bool present = false;
        {
            std::lock_guard<std::mutex> lock(g_interfacesMutex);
            present = g_interfaces.contains(versions[i]);
        }
        if (!present)
        {
            ++missing;
            char message[320];
            std::snprintf(message, sizeof(message), "%s required interface missing: %s", stage, versions[i]);
            Log(BlueTier0LogLevel::Warning, message);
        }
    }
    char message[320];
    std::snprintf(message, sizeof(message),
                  "%s interface pointers: %zu/%zu present; %zu missing. Actual SDK initialization still "
                  "determines success.",
                  stage, count - missing, count, missing);
    Log(missing ? BlueTier0LogLevel::Warning : BlueTier0LogLevel::Info, message);
}
void ReportInitializationDependencies()
{
    static const char *const server[] = {"VEngineCvar004",
                                         "VEngineServer023",
                                         "VoiceServer002",
                                         "VEngineServerStringTable001",
                                         "StaticPropMgrServer002",
                                         "VEngineRandom001",
                                         "IEngineSoundServer003",
                                         "SpatialPartition001",
                                         "VModelInfoServer004",
                                         "EngineTraceServer003",
                                         "VFileSystem022",
                                         "GAMEEVENTSMANAGER002",
                                         "VDataCache003",
                                         "VSoundEmitter002",
                                         "ServerUploadGameStats001",
                                         "MDLCache004",
                                         "ISERVERPLUGINHELPERS001",
                                         "SceneFileCache002",
                                         "VMaterialSystem082",
                                         "MaterialSystemHardwareConfig012",
                                         "VPhysics031",
                                         "VPhysicsCollision007",
                                         "VPhysicsSurfaceProps001",
                                         "VSERVERENGINETOOLS001"};
    static const char *const client[] = {"VEngineCvar004",
                                         "VEngineClient014",
                                         "VEngineModel016",
                                         "VEngineEffects001",
                                         "EngineTraceClient003",
                                         "VEngineRenderView014",
                                         "VDebugOverlay003",
                                         "VDataCache003",
                                         "MDLCache004",
                                         "VModelInfoClient006",
                                         "VEngineVGui002",
                                         "VEngineClientStringTable001",
                                         "SpatialPartition001",
                                         "VEngineShadowMgr002",
                                         "StaticPropMgrClient004",
                                         "IEngineSoundClient003",
                                         "VFileSystem022",
                                         "VEngineRandom001",
                                         "VENGINE_GAMEUIFUNCS_VERSION005",
                                         "GAMEEVENTSMANAGER002",
                                         "VSoundEmitter002",
                                         "InputSystemVersion001",
                                         "SceneFileCache002",
                                         "ServerUploadGameStats001",
                                         "VMaterialSystem082",
                                         "MaterialSystemHardwareConfig012",
                                         "MatSystemSurface008",
                                         "VGUI_ivgui008",
                                         "VGUI_Input005",
                                         "VGUI_Panel009",
                                         "VGUI_Surface030",
                                         "VGUI_Scheme010",
                                         "VGUI_System010",
                                         "VGUI_Localize005"};
    ReportInitializationInterfaces("Server DLLInit", server, sizeof(server) / sizeof(server[0]));
    ReportInitializationInterfaces("Client Init", client, sizeof(client) / sizeof(client[0]));
}

void InitializeGlobals(CGlobalVarsBase &globals)
{
    globals.realtime = 0.0f;
    globals.framecount = 0;
    globals.absoluteframetime = 0.0f;
    globals.curtime = 0.0f;
    globals.frametime = 0.0f;
    globals.maxClients = 1;
    globals.tickcount = 0;
    globals.interval_per_tick = 0.015f;
    globals.interpolation_amount = 0.0f;
    globals.simTicksThisFrame = 0;
    globals.network_protocol = 0;
    globals.pSaveData = nullptr;
}
} // namespace

// 注册已初始化的具体接口对象。
// Register initialized concrete interface objects.
// 对象必须存活到游戏 DLL 关闭及静态析构完成之后。
// Objects must outlive game DLL shutdown and static destruction.
extern "C" BLUE_BRIDGE_API uint32_t __cdecl BlueBridge_RegisterSourceTestInterface(const char *version,
                                                                                   void *object)
{
    if (!version || !*version || !object)
        return 0;

    try
    {
        std::lock_guard<std::mutex> lock(g_interfacesMutex);

        if (g_attempted)
            return 0;

        const auto found = g_interfaces.find(version);

        if (found != g_interfaces.end())
            return found->second == object ? 1u : 0u;

        g_interfaces.emplace(version, object);
        return 1;
    }
    catch (...)
    {
        return 0;
    }
}

// 同时匹配版本及对象，避免误删其他对象的注册。
// Match both version and object when unregistering.
void BlueBridge_UnregisterSourceTestInterface(const char *version, void *object)
{
    if (!version || !object)
        return;

    std::lock_guard<std::mutex> lock(g_interfacesMutex);
    const auto found = g_interfaces.find(version);

    if (found != g_interfaces.end() && found->second == object)
        g_interfaces.erase(found);
}

// SourceGameModules.cpp 调用此入口；Source 类型留在 Bridge 内。
// Called by SourceGameModules.cpp; Source types stay inside Bridge.
uint32_t BlueBridge_RunSourceInitTest(void *serverObject, void *clientObject, const wchar_t *gameDirectory,
                                      HMODULE serverModule, HMODULE clientModule)
{
    if (!serverObject || !clientObject || !serverModule || !clientModule || !gameDirectory || !*gameDirectory)
        return 0;

    // 重复调用不重新初始化 provider 或游戏 DLL。
    // Repeated calls do not reinitialize providers or game DLLs.
    {
        std::lock_guard<std::mutex> lock(g_interfacesMutex);

        if (g_attempted)
        {
            return g_testServer == static_cast<IServerGameDLL *>(serverObject) &&
                           g_testClient == static_cast<IBaseClientDLL *>(clientObject) &&
                           g_serverInitialized && g_clientInitialized && g_postInitialized
                       ? 1u
                       : 0u;
        }
    }

    // 必须在 g_attempted 锁定接口注册之前创建这两个服务。
    // Create these services before g_attempted locks registration.
    if (!BlueBridge_InitializeServerStringTables())
    {
        Log(BlueTier0LogLevel::Error, "Server string-table initialization failed.");
        g_initializationHadErrors = true;
        if (!Blue::Debug::NoCoreDebug())
            return 0;
    }

    if (!BlueBridge_InitializeInputSystem(&EngineFactory))
    {
        Log(BlueTier0LogLevel::Error, "InputSystemVersion001 initialization failed.");
        g_initializationHadErrors = true;
        if (!Blue::Debug::NoCoreDebug())
            return 0;
    }

    if (!BlueBridge_InitializeQueuedLoader(gameDirectory, &EngineFactory))
    {
        Log(BlueTier0LogLevel::Error, "QueuedLoaderVersion004 initialization failed.");
        g_initializationHadErrors = true;
        if (!Blue::Debug::NoCoreDebug())
            return 0;
    }

    if (!BlueBridge_InitializeSpatialPartition())
    {
        Log(BlueTier0LogLevel::Error, "SpatialPartition001 initialization failed.");
        g_initializationHadErrors = true;
        if (!Blue::Debug::NoCoreDebug())
            return 0;
    }

    // 注册真正的完整共享缓存接口，供 ConnectTier3Libraries 和游戏 DLL 使用。
    if (!BlueBridge_InitializeDataCache(&EngineFactory))
    {
        Log(BlueTier0LogLevel::Error, "VDataCache003 initialization failed.");
        g_initializationHadErrors = true;
        if (!Blue::Debug::NoCoreDebug())
            return 0;
    }
    int cacheCode = 1;
    auto *cache = static_cast<IDataCache *>(EngineFactory(DATACACHE_INTERFACE_VERSION, &cacheCode));
    if (!cache || cacheCode != 0 || cache->QueryInterface(DATACACHE_INTERFACE_VERSION) != cache)
    {
        Log(BlueTier0LogLevel::Error, "VDataCache003 factory/vtable self-check failed.");
        g_initializationHadErrors = true;
        if (!Blue::Debug::NoCoreDebug())
            return 0;
    }
    DataCacheStatus_t cacheStatus{};
    cache->GetStatus(&cacheStatus);

    if (!BlueBridge_InitializeProcessProvider(&EngineFactory))
    {
        Log(BlueTier0LogLevel::Warning, "ProcessUtils provider unavailable; "
                                        "continuing initialization diagnostics.");
    }

    // 与 globals.maxClients = 1 保持一致。
    // Match the current one-client globals configuration.
    if (!BlueBridge_InitializeVoiceProvider(1))
    {
        Log(BlueTier0LogLevel::Error, "Voice routing provider initialization failed.");
        g_initializationHadErrors = true;
        if (!Blue::Debug::NoCoreDebug())
            return 0;
    }

    if (!BlueBridge_InitializeCvarProvider(&EngineFactory))
    {
        Log(BlueTier0LogLevel::Error, "Cvar provider initialization failed; "
                                      "Source provider initialization failed.");
        g_initializationHadErrors = true;
        if (!Blue::Debug::NoCoreDebug())
            return 0;
    }

    if (!BlueBridge_InitializeRandomProvider())
    {
        Log(BlueTier0LogLevel::Error, "Random provider initialization failed; "
                                      "Source provider initialization failed.");
        g_initializationHadErrors = true;
        if (!Blue::Debug::NoCoreDebug())
            return 0;
    }

    // 先建立 Bridge 自己的 tier1/Cvar，再创建使用 SDK KeyValues 的事件服务。
    // Connect Bridge tier1/Cvars before constructing SDK KeyValues event objects.
    if (!BlueBridge_InitializeHostCvars(&EngineFactory))
    {
        Log(BlueTier0LogLevel::Error, "Engine host Cvar initialization failed.");
        g_initializationHadErrors = true;
        if (!Blue::Debug::NoCoreDebug())
            return 0;
    }

    if (!BlueBridge_InitializeGameEvents(gameDirectory))
    {
        Log(BlueTier0LogLevel::Error, "GAMEEVENTSMANAGER002 initialization failed.");
        g_initializationHadErrors = true;
        if (!Blue::Debug::NoCoreDebug())
            return 0;
    }

    // 实际创建缓存并登记完整 SDK 工厂，先于 DLLInit / Client Init。
    // Initialize the concrete scene cache before either game DLL initializes.
    if (!BlueBridge_InitializeSceneFileCache(gameDirectory, &EngineFactory))
    {
        Log(BlueTier0LogLevel::Error, "SceneFileCache002 initialization failed.");
        g_initializationHadErrors = true;
        if (!Blue::Debug::NoCoreDebug())
            return 0;
    }

    // 通过真正的工厂路由和 SDK 虚函数表核对注册，不只检查 provider 返回值。
    // Verify both factory routing and the real SDK IAppSystem vtable.
    int sceneResult = 1;
    auto *sceneCache =
        static_cast<ISceneFileCache *>(EngineFactory(SCENE_FILE_CACHE_INTERFACE_VERSION, &sceneResult));
    if (!sceneCache || sceneResult != 0 ||
        sceneCache->QueryInterface(SCENE_FILE_CACHE_INTERFACE_VERSION) != sceneCache)
    {
        Log(BlueTier0LogLevel::Error, "SceneFileCache002 factory self-check failed.");
        g_initializationHadErrors = true;
        if (!Blue::Debug::NoCoreDebug())
            return 0;
    }

    // 与 InitializeGlobals 的 maxClients=1 一致。只有真实接受连接后才登记客户端。
    // Match the current globals configuration; no synthetic player is registered.
    if (!BlueBridge_InitializeGameHost(1))
    {
        Log(BlueTier0LogLevel::Error, "Engine game-host context initialization failed.");
        g_initializationHadErrors = true;
        if (!Blue::Debug::NoCoreDebug())
            return 0;
    }

    // 在注册被锁定前创建具体服务端；DLLInit/LevelInit 使用同一份 globals/edict。
    // Publish the real server adapter before freezing factory registration.
    InitializeGlobals(g_serverGlobals);
    if (!BlueBridge_InitializeEngineServer(gameDirectory, &g_serverGlobals, serverModule, serverObject))
    {
        ReportSourceFailure("Concrete VEngineServer023 initialization failed.");
        if (!Blue::Debug::NoCoreDebug())
            return 0;
    }
    // 在 SDK 开始查询工厂之前登记具体静态道具接口。
    // Register the concrete provider before SDK factory lookups are frozen.
    if (!BlueBridge_InitializeStaticProps(gameDirectory))
        ReportSourceFailure("StaticPropMgrServer002 initialization failed.");

    // 音效接口必须在 DLLInit 查询工厂之前注册。
    // Publish the real sound adapter before DLLInit queries the factory.
    if (!BlueBridge_InitializeEngineSound())
        ReportSourceFailure("IEngineSoundServer003 initialization failed.");

    // 在工厂冻结之前提供模型查询及真实 CPU 模型缓存。
    // Publish model metadata and CPU cache adapters before factory freeze.
    if (!BlueBridge_InitializeModelInfo())
        ReportSourceFailure("VModelInfoServer004 / MDLCache004 initialization failed.");

    // 提供完整 SDK 虚函数表，所有初始化必须发生在工厂冻结之前。
    // Register concrete SDK tables before the factory becomes immutable.
    if (!BlueBridge_InitializeEngineTrace())
        ReportSourceFailure("EngineTraceServer003 initialization failed.");
    if (!BlueBridge_InitializeFileSystem())
        ReportSourceFailure("VFileSystem022 initialization failed.");

    // DLLInit 在文件系统之后要求这些真实提供者。
    // DLLInit requires these concrete providers after filesystem setup.
    // 粒子系统在 Server DLLInit 内要求真实的材质系统和硬件能力。
    // Particle initialization requires real material and hardware providers inside DLLInit.
    if (!BlueBridge_InitializeMaterialSystem())
        ReportSourceFailure("VMaterialSystem082 / MaterialSystemHardwareConfig012 initialization failed.");

    if (!BlueBridge_InitializeServerTools())
        ReportSourceFailure("VSERVERENGINETOOLS001 initialization failed.");

    if (!BlueBridge_InitializeEngineClient())
        ReportSourceFailure("Native VEngineClient014 initialization failed.");
    // UI 基础词表与客户端使用同一宿主语言；工厂仍未冻结。
    // Base UI dictionaries share the client host's language; the factory is still unfrozen.
    if (!BlueBridge_InitializeVGUI())
        ReportSourceFailure("Blue VGUI core/surface initialization failed.");
    else
        BlueBridge_PresentHostLoading();
    if (!BlueBridge_InitializeClientTools())
        ReportSourceFailure("Native client tools initialization failed.");

    if (!BlueBridge_InitializeClientStringTables())
        ReportSourceFailure("Native client string tables failed.");
    if (!BlueBridge_InitializeClientShadows())
        ReportSourceFailure("Native client projection resources failed.");
    if (!BlueBridge_InitializeClientDebug())
        ReportSourceFailure("Native client debug overlays failed.");
    if (!BlueBridge_InitializeClientEffects())
        ReportSourceFailure("Native client effects initialization failed.");
    if (!BlueBridge_InitializeClientScene())
        ReportSourceFailure("Native client scene initialization failed.");
    if (!BlueBridge_InitializeClientCollision())
        ReportSourceFailure("Native client collision initialization failed.");

    if (!BlueBridge_InitializePhysics())
        ReportSourceFailure(
            "VPhysics031 / VPhysicsCollision007 / VPhysicsSurfaceProps001 initialization failed.");

    if (!BlueBridge_InitializeSoundEmitter())
        ReportSourceFailure("VSoundEmitter002 initialization failed.");
    if (!BlueBridge_InitializeGameStats())
        ReportSourceFailure("ServerUploadGameStats001 initialization failed.");
    if (!BlueBridge_InitializeServerPluginHelpers())
        ReportSourceFailure("ISERVERPLUGINHELPERS001 initialization failed.");

    {
        std::lock_guard<std::mutex> lock(g_interfacesMutex);

        if (g_attempted)
            return 0;

        g_attempted = true;
    }

    g_testServer = static_cast<IServerGameDLL *>(serverObject);
    g_testClient = static_cast<IBaseClientDLL *>(clientObject);

    InitializeGlobals(g_serverGlobals);
    InitializeGlobals(g_clientGlobals);

    g_serverGlobals.mapversion = 0;
    g_serverGlobals.eLoadType = MapLoad_NewGame;
    g_serverGlobals.bMapLoadFailed = false;
    g_serverGlobals.deathmatch = false;
    g_serverGlobals.coop = false;
    g_serverGlobals.teamplay = false;
    g_serverGlobals.maxEntities = 0;
    g_serverGlobals.serverCount = 0;
    g_activeServerGlobals = &g_serverGlobals;
    g_serverModule = serverModule;
    g_gameUIClientModule = clientModule;

    // 使用同一个具体 EngineServer 及 globals 进入 DLLInit 和 LevelInit。
    // 不创建抽象对象、不伪造完整 IVEngineServer 虚表。
    {
        std::lock_guard<std::mutex> lock(g_interfacesMutex);
        const auto found = g_interfaces.find(INTERFACEVERSION_VENGINESERVER);
        if (found != g_interfaces.end())
        {
            auto *sdk = static_cast<IVEngineServer *>(found->second);
            g_engineServer = dynamic_cast<BlueSource::EngineServerBase *>(sdk);
            if (!g_engineServer || !g_engineServer->Globals())
                ReportSourceFailure("Registered VEngineServer023 is not a configured Blue server adapter.");
            g_activeServerGlobals = g_engineServer->Globals();
            const int clients = g_engineServer->Entities().MaxClients();
            const int capacity = g_engineServer->Entities().Capacity();
            if (clients != 1 || capacity <= clients)
                ReportSourceFailure("Source host configuration and server edict storage are inconsistent.");
            InitializeGlobals(*g_activeServerGlobals);
            g_activeServerGlobals->maxClients = clients;
            g_activeServerGlobals->maxEntities = capacity;
            g_activeServerGlobals->mapversion = 0;
            g_activeServerGlobals->serverCount = 0;
            g_activeServerGlobals->eLoadType = MapLoad_NewGame;
            g_activeServerGlobals->bMapLoadFailed = false;
            g_activeServerGlobals->deathmatch = false;
            g_activeServerGlobals->coop = false;
            g_activeServerGlobals->teamplay = false;
            g_activeServerGlobals->mapname = NULL_STRING;
            g_activeServerGlobals->startspot = NULL_STRING;
        }
    }

    if (g_engineServer && !g_engineServer->Transmission().Bind(g_serverModule, g_engineServer->Entities()))
        ReportSourceFailure("Could not bind actual ServerGameClients/ServerGameEnts transmission callbacks.");

    // 此入口执行 DLL 初始化，尚不激活关卡。
    // This entry initializes DLLs; it does not activate a level.
    ReportInitializationDependencies();
    Log(BlueTier0LogLevel::Info, "Calling IServerGameDLL::DLLInit.");

    try
    {
        BlueBridge_SetServerPhase(1);
        g_serverInitAttempted = true;
        g_serverInitialized =
            g_testServer->DLLInit(&EngineFactory, &PhysicsFactory, &FileSystemFactory, g_activeServerGlobals);
    }
    catch (...)
    {
        ReportSourceFailure("Server DLLInit threw a C++ exception.");
    }

    Log(g_serverInitialized ? BlueTier0LogLevel::Info : BlueTier0LogLevel::Error,
        g_serverInitialized ? "Server DLLInit returned true." : "Server DLLInit returned false.");

    BlueBridge_SetServerPhase(2);

    // Server 正常返回 false 时，仍收集 Client 的初始化结果。
    // Also collect the client result when the server returns false normally.
    Log(BlueTier0LogLevel::Info, "Calling IBaseClientDLL::Init.");

    try
    {
        g_clientInitAttempted = true;
        g_clientInitialized = g_testClient->Init(&EngineFactory, &PhysicsFactory, &g_clientGlobals) != 0;
    }
    catch (const std::exception &error)
    {
        Log(BlueTier0LogLevel::Error, error.what());
        ReportSourceFailure("Client Init threw a C++ exception; details were logged above.");
    }
    catch (...)
    {
        ReportSourceFailure("Client Init threw a C++ exception.");
    }

    Log(g_clientInitialized ? BlueTier0LogLevel::Info : BlueTier0LogLevel::Error,
        g_clientInitialized ? "Client Init returned success." : "Client Init returned failure.");

    if (!g_serverInitialized || !g_clientInitialized)
    {
        // 不伪造成功；强制模式从错误报告返回后继续真实 PostInit。
        // Preserve failure flags while continuing the actual SDK call chain.
        ReportSourceFailure("Source DLL initialization failed.");
    }

    if (!g_engineServer || !g_engineServer->Messages().Bind(g_testServer, g_testClient, clientModule,
                                                            g_engineServer->Entities()))
        ReportSourceFailure("Could not bind actual Client DLL/entity-list to the Engine message service.");

    Log(BlueTier0LogLevel::Info, "Calling Server and Client PostInit.");

    bool serverPostInitCompleted = false;
    bool clientPostInitCompleted = false;
    try
    {
        g_testServer->PostInit();
        serverPostInitCompleted = true;
    }
    catch (...)
    {
        ReportSourceFailure("Server PostInit threw a C++ exception.");
    }
    // 单个 SDK 回调抛出 C++ 异常后，仍尝试后续回调；不安装 SEH 恢复器。
    // Continue at the host catch boundary; native faults remain Windows' responsibility.
    try
    {
        g_testClient->PostInit();
        clientPostInitCompleted = true;
    }
    catch (...)
    {
        ReportSourceFailure("Client PostInit threw a C++ exception.");
    }
    g_postInitialized = serverPostInitCompleted && clientPostInitCompleted;

    const bool succeeded =
        g_serverInitialized && g_clientInitialized && g_postInitialized && !g_initializationHadErrors;
    Log(succeeded ? BlueTier0LogLevel::Info : BlueTier0LogLevel::Error,
        succeeded ? "Source DLL initialization completed. Awaiting BSP/Jolt world preparation."
                  : "Source initialization remains failed; -nocoredebug 1 continues subsequent calls without "
                    "reporting success.");
    return succeeded ? 1u : 0u;
}

#include "SourceLocalClient.inl"

// Launcher 在真正的 BSP/Jolt 世界就绪后调用；参数是挂载系统中的逻辑地图名。
extern "C" BLUE_BRIDGE_API uint32_t __cdecl BlueBridge_SourceStartLevel(const char *mapName)
{
    if (!g_postInitialized || !g_serverInitialized || !g_clientInitialized || !g_engineServer)
    {
        ReportSourceFailure("Level activation has incomplete DLL initialization or missing VEngineServer023; "
                            "continuing only when explicitly requested.");
    }
    try
    {
        std::string error;
        if (!g_serverLifecycle.Start(g_testServer, g_engineServer, g_serverModule, mapName, error))
        {
            Log(BlueTier0LogLevel::Error, error.c_str());
            return 0;
        }
        LocalSource::connection.Start(mapName);
        return 1;
    }
    catch (const std::exception &error)
    {
        ReportSourceFailure(error.what());
    }
    catch (...)
    {
        ReportSourceFailure("Actual Source level activation threw an exception.");
    }
    return 0;
}

void BlueBridge_ProcessGameplayKeyEvents(){LocalSource::connection.KeyEvents();}
void BlueBridge_PrepareHUDPaint()
{
    if(!LocalSource::connection.active)return;
    const auto module=GetModuleHandleW(L"client.dll");
    const auto prepare=module?reinterpret_cast<void(__cdecl*)()>(GetProcAddress(module,"BlueSourceClient_PrepareHUDPaint")):nullptr;
    if(!prepare)throw std::runtime_error("Rebuild client.dll with HUD paint visibility lifecycle");
    prepare();
}
extern "C" BLUE_BRIDGE_API uint32_t __cdecl BlueBridge_SourceRunFrame()
{
    if (!g_postInitialized && !Blue::Debug::NoCoreDebug())
        return 0;
    try
    {
        using Clock=std::chrono::steady_clock;
        const auto begin=Clock::now();
        BlueBridge_PollInputSystem();
        LocalSource::connection.KeyEvents();
        BlueBridge_PumpClientHost();
        LocalSource::connection.ProcessInputFrame();
        BlueBridge_PumpMaterialModeChanges();
        BlueBridge_PumpQueuedLoader();
        BlueBridge_PumpServerServices();
        if (!g_engineServer)
            ReportSourceFailure("Source frame has no concrete VEngineServer023 adapter.");
        g_engineServer->ServerExecute();
        g_engineServer->Messages().Pump();
        const auto servicesEnd=Clock::now();
        const bool ran = g_serverLifecycle.RunFrame();
        const auto serverEnd=Clock::now();
        if (ran)
        {
            LocalSource::connection.Frame();
            g_engineServer->Messages().Pump();
        }
        // 本帧 SDK 效果写完后再提交；短寿命枪口灯不能延迟到下一帧才出现。
        // Flush after SDK effects are written so short-lived muzzle lights reach this frame.
        BlueBridge_PumpClientEffects();
        const auto end=Clock::now();
        static uint64_t samples=0;static double services=0,server=0,client=0;
        services+=std::chrono::duration<double,std::milli>(servicesEnd-begin).count();
        server+=std::chrono::duration<double,std::milli>(serverEnd-servicesEnd).count();
        client+=std::chrono::duration<double,std::milli>(end-serverEnd).count();
        if(++samples%60==0)
        {
            char line[256];std::snprintf(line,sizeof(line),"[FrameProfile] source services=%.3f ms server=%.3f ms client=%.3f ms",services/60,server/60,client/60);
            BlueTier0Binding::Get().WriteText(BlueTier0LogLevel::Debug,"FrameProfile",line);
            services=server=client=0;
        }
        return ran ? 1u : 0u;
    }
    catch (const std::exception &error)
    {
        ReportSourceFailure(error.what());
    }
    catch (...)
    {
        ReportSourceFailure("Actual Source server frame threw an exception.");
    }
    return 0;
}

void BlueBridge_ShutdownSourceInitTest()
{
    // Drain and detach SDK resource callbacks before LevelShutdown/DLLShutdown.
    try
    {
        BlueBridge_PrepareQueuedLoaderUnload();
    }
    catch (const std::exception &error)
    {
        ReportSourceFailure(error.what());
    }
    catch (...)
    {
        ReportSourceFailure("Could not detach SDK resource callbacks safely.");
    }
    // 先关真实关卡与游戏，再调用 Client Shutdown / Server DLLShutdown。
    // The SDK providers and game modules must still be alive here.
    try
    {
        LocalSource::connection.Stop();
        g_serverLifecycle.Stop();
    }
    catch (const std::exception &error)
    {
        ReportSourceFailure(error.what());
    }
    catch (...)
    {
        ReportSourceFailure("Actual Source level shutdown threw an exception.");
    }
    // 必须在 FreeLibrary(client/server) 之前执行。
    // Run before unloading either game DLL.
    g_postInitialized = false;

    if (g_testClient && (g_clientInitialized || (Blue::Debug::NoCoreDebug() && g_clientInitAttempted)))
    {
        g_clientInitialized = false;

        try
        {
            g_testClient->Shutdown();
        }
        catch (...)
        {
            ReportSourceFailure("Client Shutdown threw a C++ exception.");
        }
    }

    if (g_testServer && (g_serverInitialized || (Blue::Debug::NoCoreDebug() && g_serverInitAttempted)))
    {
        g_serverInitialized = false;

        try
        {
            g_testServer->DLLShutdown();
        }
        catch (...)
        {
            ReportSourceFailure("Server DLLShutdown threw a C++ exception.");
        }
    }

    // 游戏 Shutdown 仍可提交消息；SDK 对象卸载前解除所有接收回调。
    if (g_engineServer)
    {
        g_engineServer->Messages().Unbind();
        g_engineServer->Transmission().Unbind();
    }
    g_testClient = nullptr;
    g_testServer = nullptr;
    g_engineServer = nullptr;
    g_serverModule = nullptr;
    g_activeServerGlobals = nullptr;
    BlueSourceBridge::Shutdown();

    // Provider 留到 SourceGameModules 卸载游戏 DLL 后再关闭。
    // Providers stay alive until SourceGameModules unloads the game DLLs.
    // 保留 attempted：本诊断模式不支持进程内重新启动。
    // Keep attempted set; this diagnostic mode requires a fresh process.
}

extern "C" BLUE_BRIDGE_API uint32_t __cdecl BlueBridge_SourceStopLevel()
{
    try
    {
        LocalSource::connection.Stop();
        g_serverLifecycle.Stop();
        return 1;
    }
    catch (const std::exception &error)
    {
        ReportSourceFailure(error.what());
    }
    catch (...)
    {
        ReportSourceFailure("Source level shutdown failed.");
    }
    return 0;
}

CGlobalVarsBase *BlueBridge_GetClientGlobals()
{
    return &g_clientGlobals;
}

// GameUI 接口工厂只在 Bridge 中传递 SDK 类型。
// SDK factories for the original GameUI never cross the native Engine boundary.
CreateInterfaceFn BlueBridge_GetGameUIEngineFactory() { return g_postInitialized ? EngineFactory : nullptr; }
CreateInterfaceFn BlueBridge_GetGameUIClientFactory()
{
    return g_postInitialized && g_gameUIClientModule ? reinterpret_cast<CreateInterfaceFn>(
        GetProcAddress(g_gameUIClientModule, "CreateInterface")) : nullptr;
}
