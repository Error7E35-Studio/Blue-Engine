// Copyright (c) 2026 Error7E35 Studio (Blue Engine contributions).
// See the repository LICENSE.txt for Blue Engine licensing terms.

#include "BlueTier0Binding.h"
#include "BridgeExport.h"
#include "SourceModuleLoader.h"

#include <cstdio>
#include <filesystem>
#include <mutex>
#include <string>

#if defined(_M_IX86) && !defined(BLUE_BRIDGE_STATIC)
#pragma comment(linker, "/EXPORT:BlueBridge_LoadGameModules=_BlueBridge_LoadGameModules")
#pragma comment(linker, "/EXPORT:BlueBridge_UnloadGameModules=_BlueBridge_UnloadGameModules")
#endif

// 实现在 SourceInitTest.cpp。
// Implemented in SourceInitTest.cpp.
uint32_t BlueBridge_RunSourceInitTest(void *serverObject, void *clientObject, const wchar_t *gameDirectory,
                                      HMODULE serverModule, HMODULE clientModule);

void BlueBridge_ShutdownSourceInitTest();
void BlueBridge_SaveClientConfiguration();
extern "C" void __cdecl BlueBridge_ShutdownGameUI();
extern "C" void __cdecl BlueBridge_UnloadGameUI();

void BlueBridge_ShutdownCvarProvider();

void BlueBridge_ShutdownRandomProvider();

void BlueBridge_ShutdownProcessProvider();

void BlueBridge_ShutdownVoiceProvider();
void BlueBridge_ShutdownGameEvents();
void BlueBridge_ShutdownHostCvars();
void BlueBridge_ShutdownGameHost();
void BlueBridge_ShutdownEngineServer();
void BlueBridge_ShutdownStaticProps();
void BlueBridge_ShutdownEngineSound();
void BlueBridge_PrepareModelInfoUnload();
void BlueBridge_ShutdownModelInfo();
void BlueBridge_ShutdownEngineTrace();
void BlueBridge_PrepareFileSystemUnload();
void BlueBridge_ShutdownFileSystem();
void BlueBridge_ShutdownMaterialSystem();
void BlueBridge_ShutdownEngineClient();
void BlueBridge_ShutdownClientScene();
void BlueBridge_ShutdownClientEffects();
void BlueBridge_ShutdownClientDebug();
void BlueBridge_ShutdownClientStringTables();
void BlueBridge_ShutdownClientShadows();
void BlueBridge_ShutdownClientTools();
void BlueBridge_ShutdownClientCollision();
void BlueBridge_ShutdownVGUI();
void BlueBridge_ShutdownPhysics();
void BlueBridge_ShutdownServerTools();
void BlueBridge_ShutdownSoundEmitter();
void BlueBridge_ShutdownGameStats();
void BlueBridge_PrepareServerPluginUnload();
void BlueBridge_ShutdownServerPluginHelpers();
void BlueBridge_ShutdownSceneFileCache();
void BlueBridge_PrepareDataCacheUnload();
void BlueBridge_ShutdownDataCache();
void BlueBridge_ShutdownSpatialPartition();
void BlueBridge_ShutdownServerStringTables();
void BlueBridge_ShutdownQueuedLoader();
void BlueBridge_ShutdownInputSystem();

namespace
{
using FactoryFn = void *(__cdecl *)(const char *, int *);

std::mutex g_modulesMutex;
HMODULE g_client = nullptr;
HMODULE g_server = nullptr;
void *g_clientInterface = nullptr;
void *g_serverInterface = nullptr;
std::wstring g_gameDirectory;

// 加载、初始化、关闭的状态由 SourceInitTest 管理。
// SourceInitTest tracks whether game shutdown methods are required.
void UnloadModules()
{
    // Client::Shutdown 会注销游戏 ConVar，必须在那之前提交完整归档。
    // Client::Shutdown unregisters game ConVars; save their values before that happens.
    try { BlueBridge_SaveClientConfiguration(); }
    catch (const std::exception& error)
    {
        BlueTier0Binding::Get().WriteText(BlueTier0LogLevel::Error, "Save client configuration", error.what());
    }
    catch (...)
    {
        BlueTier0Binding::Get().WriteText(BlueTier0LogLevel::Error, "Save client configuration", "Configuration save failed during shutdown.");
    }
    // 游戏关闭时仍可能访问 Cvar，必须先关闭游戏。
    // Game shutdown may still access Cvar.
    BlueBridge_ShutdownSourceInitTest();
    // Client::Shutdown 会运行 VGUI 帧；此时平台模块的 UI 接口仍必须有效。
    // Client::Shutdown pumps VGUI, so platform UI interfaces must remain connected.
    BlueBridge_ShutdownGameUI();
    // 缓存释放回调可能进入游戏 DLL；必须先释放资源，再 FreeLibrary。
    // Keep the empty provider alive for game DLL static destructors.
    BlueBridge_PrepareDataCacheUnload();
    BlueBridge_PrepareModelInfoUnload();
    BlueBridge_PrepareFileSystemUnload();
    BlueBridge_PrepareServerPluginUnload();

    g_clientInterface = nullptr;
    g_serverInterface = nullptr;

    // DLL 全局对象析构也可能注销 ConVar。
    // DLL static destructors may unregister ConVars.
    if (g_client)
    {
        FreeLibrary(g_client);
        g_client = nullptr;
    }

    if (g_server)
    {
        FreeLibrary(g_server);
        g_server = nullptr;
    }

    // 提供者持有 vstdlib 引用，因此最后释放。
    // The provider retains vstdlib and is released last.
    // Client/Server 已卸载，再释放提供者。
    // Release providers after unloading the game DLLs.
    // 游戏 DLL 的静态析构也可能使用事件、空间分区、字符串表和 Cvar。
    // Release these only after both game DLLs have been unloaded.
    // Host metadata must survive game DLL shutdown and static destruction.
    BlueBridge_ShutdownServerPluginHelpers();
    BlueBridge_ShutdownGameStats();
    BlueBridge_ShutdownSoundEmitter();
    BlueBridge_ShutdownServerTools();
    BlueBridge_ShutdownPhysics();
    BlueBridge_ShutdownClientCollision();
    BlueBridge_ShutdownClientStringTables();
    BlueBridge_ShutdownClientTools();
    BlueBridge_ShutdownClientShadows();
    BlueBridge_ShutdownClientDebug();
    BlueBridge_ShutdownClientEffects();
    BlueBridge_ShutdownClientScene();
    BlueBridge_ShutdownEngineClient();
    BlueBridge_ShutdownVGUI();
    BlueBridge_UnloadGameUI();
    // 平台模块的面板回调已释放，现在才释放保留的 DLL 代码引用。
    // Panel callbacks are gone; retained platform DLL code can now be released.
    BlueBridge_ReleaseFileSystemModuleCode();
    BlueBridge_ShutdownMaterialSystem();
    BlueBridge_ShutdownEngineTrace();
    BlueBridge_ShutdownStaticProps();
    BlueBridge_ShutdownEngineSound();
    BlueBridge_ShutdownModelInfo();
    BlueBridge_ShutdownFileSystem();
    BlueBridge_ShutdownEngineServer();
    BlueBridge_ShutdownQueuedLoader();
    BlueBridge_ShutdownSceneFileCache();
    BlueBridge_ShutdownDataCache();
    BlueBridge_ShutdownGameHost();
    BlueBridge_ShutdownGameEvents();
    BlueBridge_ShutdownSpatialPartition();
    BlueBridge_ShutdownServerStringTables();
    BlueBridge_ShutdownInputSystem();
    BlueBridge_ShutdownHostCvars();
    g_gameDirectory.clear();
    BlueBridge_ShutdownVoiceProvider();
    BlueBridge_ShutdownProcessProvider();
    BlueBridge_ShutdownRandomProvider();
    BlueBridge_ShutdownCvarProvider();
}

void Report(const char *stage, const std::filesystem::path &path, DWORD error)
{
    char message[4096]{};
    // 保留 UTF-8 字节，兼容 C++17 和 C++20。
    // Preserve UTF-8 bytes across C++17 and C++20.
    const auto utf8 = path.u8string();
    const std::string utf8Path(reinterpret_cast<const char *>(utf8.data()), utf8.size());

    _snprintf_s(message, sizeof(message), _TRUNCATE, "%s: %s; Windows error=%lu", stage, utf8Path.c_str(),
                static_cast<unsigned long>(error));

    BlueTier0Binding::Get().WriteText(BlueTier0LogLevel::Error, "SourceGameModules", message);
}

bool LoadModule(const std::filesystem::path &path, const char *interfaceVersion, HMODULE &module,
                void *&object)
{
    // 使用绝对路径；依赖从模块目录及宿主配置的安全目录解析。
    // Use an absolute path and the host's configured dependency directories.
    module = LoadLibraryExW(path.c_str(), nullptr,
                            LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR | LOAD_LIBRARY_SEARCH_DEFAULT_DIRS);

    if (!module)
    {
        const DWORD error = GetLastError();
        Report("LoadLibraryExW failed", path, error);
        return false;
    }

    const auto factory = reinterpret_cast<FactoryFn>(GetProcAddress(module, "CreateInterface"));

    if (!factory)
    {
        const DWORD error = GetLastError();
        Report("CreateInterface export missing", path, error);
        return false;
    }

    int result = 1;
    object = factory(interfaceVersion, &result);

    if (!object || result != 0)
    {
        BlueTier0Binding::Get().WriteText(BlueTier0LogLevel::Error, "SourceGameModules", interfaceVersion);
        Report("Requested interface unavailable", path, ERROR_NOT_SUPPORTED);
        return false;
    }

    return true;
}
} // namespace

// gameDirectory 必须是包含 gameinfo.txt 的游戏目录。
// gameDirectory must identify the directory containing gameinfo.txt.
extern "C" BLUE_BRIDGE_API uint32_t __cdecl BlueBridge_LoadGameModules(const wchar_t *gameDirectory)
{
    std::lock_guard<std::mutex> lock(g_modulesMutex);

    // 不允许在现有模块上悄悄切换游戏。
    // Do not silently switch games while modules are loaded.
    if (g_client || g_server)
        return 0;

    if (!gameDirectory || !gameDirectory[0])
        return 0;

    try
    {
        std::filesystem::path directory(gameDirectory);
        if (!directory.is_absolute())
            return 0;

        // 保存含 gameinfo.txt 的目录，初始化服务时使用同一份 -game 搜索路径。
        // Retain the game root for provider content discovery.
        g_gameDirectory = directory.wstring();
        directory /= L"bin";

        // 按进程位数选择，不按操作系统位数选择。
        // Select by process architecture, not OS architecture.
#if defined(_WIN64)
        directory /= L"x64";
#endif

        if (!LoadModule(directory / L"server.dll", "ServerGameDLL012", g_server, g_serverInterface) ||
            !LoadModule(directory / L"client.dll", "VClient017", g_client, g_clientInterface))
        {
            UnloadModules();
            return 0;
        }

        BlueTier0Binding::Get().WriteText(
            BlueTier0LogLevel::Info, "SourceGameModules",
            "Client/Server loaded; interfaces acquired. Game initialization pending.");

        return 1;
    }
    catch (...)
    {
        // C++ 异常不得越过宿主接口边界。
        // Do not propagate C++ exceptions across the host boundary.
        UnloadModules();
        return 0;
    }
}

extern "C" BLUE_BRIDGE_API void __cdecl BlueBridge_UnloadGameModules()
{
    std::lock_guard<std::mutex> lock(g_modulesMutex);
    UnloadModules();
}
extern "C" BLUE_BRIDGE_API uint32_t __cdecl BlueBridge_SourceTestInitialize()
{
    std::lock_guard<std::mutex> lock(g_modulesMutex);

    if (!g_server || !g_client || !g_serverInterface || !g_clientInterface)
    {
        BlueTier0Binding::Get().WriteText(BlueTier0LogLevel::Error, "SourceTest",
                                          "Load Client/Server before requesting Source initialization.");

        return 0;
    }

    return BlueBridge_RunSourceInitTest(g_serverInterface, g_clientInterface, g_gameDirectory.c_str(),
                                        g_server, g_client);
}
