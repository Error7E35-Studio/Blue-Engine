# SDK 接口静态扫描

该报告不编译或修改引擎。扫描公开头文件、库链接器符号、项目显式源文件和已有 Release 对象。

方法声明数是文本候选，不能当作准确 vtable 槽数；源码条件分支未预处理；旧对象可能过时。

## 分组规模

| 分组 | 头文件 | 类/结构声明候选 | virtual 声明候选 | 库符号 | Client 对象匹配候选 | Server 对象匹配候选 |
|---|---|---|---|---|---|---|
| appframework | 7 | 20 | 71 | 382 | 0 | 0 |
| bitmap | 7 | 22 | 0 | 381 | 4 | 0 |
| datamodel | 10 | 67 | 159 | 5527 | 0 | 0 |
| dmxloader | 3 | 6 | 0 | 549 | 0 | 0 |
| gcsdk | 26 | 67 | 73 | 5762 | 1 | 1 |
| particles | 1 | 31 | 12 | 3818 | 47 | 12 |
| shaderlib | 3 | 5 | 16 | 200 | 0 | 0 |
| tier0 | 51 | 246 | 68 | 869 | 63 | 70 |
| tier2 | 14 | 29 | 20 | 336 | 31 | 8 |
| tier3 | 5 | 4 | 0 | 156 | 21 | 9 |
| vpklib | 1 | 8 | 0 | 278 | 0 | 0 |
| vstdlib | 10 | 20 | 53 | 127 | 12 | 5 |
| vtf | 1 | 12 | 65 | 307 | 2 | 0 |
| steam | 45 | 266 | 952 | 2140 | 9 | 9 |

## 静态库间依赖候选

此处检查整个 archive 的未定义符号，不表示最终链接器会选入全部成员。直接引用为零不能据此删除库。

- appframework → tier2：5 个符号候选，例如 `void __cdecl ConnectTier2Libraries(void * __ptr64 (__cdecl** __ptr64)(char const * __ptr64,int * __ptr64),int); void __cdecl DisconnectTier2Libraries(void); class IFileSystem * __ptr64 __ptr64 g_pFullFileSystem`
- appframework → tier3：3 个符号候选，例如 `void __cdecl ConnectTier3Libraries(void * __ptr64 (__cdecl** __ptr64)(char const * __ptr64,int * __ptr64),int); void __cdecl DisconnectTier3Libraries(void); class IMatSystemSurface * __ptr64 __ptr64 g_pMatSystemSurface`
- appframework → tier0：3 个符号候选，例如 `CommandLine_Tier0; Error; Warning`
- appframework → vstdlib：1 个符号候选，例如 `VStdLib_GetICVarFactory`
- bitmap → tier2：3 个符号候选，例如 `public: __cdecl CUtlStreamBuffer::CUtlStreamBuffer(char const * __ptr64,char const * __ptr64,int,bool) __ptr64; public: __cdecl CUtlStreamBuffer::~CUtlStreamBuffer(void) __ptr64; class IFileSystem * __ptr64 __ptr64 g_pFullFileSystem`
- bitmap → tier0：6 个符号候选，例如 `CreateSimpleThread; Error; GetCPUInformation`
- bitmap → vstdlib：1 个符号候选，例如 `RandomInt`
- datamodel → tier2：4 个符号候选，例如 `public: __cdecl CUtlStreamBuffer::CUtlStreamBuffer(char const * __ptr64,char const * __ptr64,int,bool) __ptr64; public: __cdecl CUtlStreamBuffer::~CUtlStreamBuffer(void) __ptr64; bool __cdecl GenerateFullPath(char const * __ptr64,char const * __ptr64,char * __ptr64,int)`
- datamodel → tier0：15 个符号候选，例如 `public: __cdecl CThreadSpinRWLock::CThreadSpinRWLock(void) __ptr64; void __cdecl ConColorMsg(class Color const & __ptr64,char const * __ptr64,...); void __cdecl ConMsg(char const * __ptr64,...)`
- dmxloader → tier2：1 个符号候选，例如 `class IFileSystem * __ptr64 __ptr64 g_pFullFileSystem`
- dmxloader → tier0：14 个符号候选，例如 `public: __cdecl CThreadSpinRWLock::CThreadSpinRWLock(void) __ptr64; public: void __cdecl CThreadSpinRWLock::LockForRead(void) __ptr64; public: void __cdecl CThreadSpinRWLock::LockForWrite(void) __ptr64`
- gcsdk → tier0：46 个符号候选，例如 `protected: virtual unsigned int (__cdecl*__cdecl CThread::GetThreadProc(void) __ptr64)(void * __ptr64); protected: virtual bool __cdecl CThread::Init(void) __ptr64; protected: virtual bool __cdecl CThread::IsThreadRunning(void) __ptr64`
- gcsdk → vstdlib：5 个符号候选，例如 `Coroutine_Continue; Coroutine_Create; Coroutine_DebugAssert`
- gcsdk → steam：2 个符号候选，例如 `SteamAPI_RegisterCallback; SteamAPI_UnregisterCallback`
- particles → tier2：17 个符号候选，例如 `public: __cdecl CMaterialReference::CMaterialReference(char const * __ptr64,char const * __ptr64,bool) __ptr64; public: __cdecl CMaterialReference::~CMaterialReference(void) __ptr64; public: void __cdecl CBeamSegDraw::End(void) __ptr64`
- particles → dmxloader：18 个符号候选，例如 `public: class CDmxAttribute * __ptr64 __cdecl CDmxElement::AddAttribute(char const * __ptr64) __ptr64; private: void __cdecl CDmxElement::AddAttributesFromStructure_Internal(void const * __ptr64,unsigned __int64,struct DmxElementUnpackStructure_t const * __ptr64) __ptr64; private: void __cdecl CDmxAttribute::AllocateDataMemory(enum DmAttributeType_t) __ptr64`
- particles → tier0：11 个符号候选，例如 `public: void __cdecl CVProfile::EnterScope(char const * __ptr64,int,char const * __ptr64,bool,int) __ptr64; public: void __cdecl CVProfile::ExitScope(void) __ptr64; DevWarning`
- particles → vstdlib：1 个符号候选，例如 `RandomFloat`
- shaderlib → tier2：1 个符号候选，例如 `class IMaterialSystem * __ptr64 __ptr64 g_pMaterialSystem`
- tier2 → datamodel：2 个符号候选，例如 `class IDataModel * __ptr64 __ptr64 g_pDataModel; class IDmElementFramework * __ptr64 __ptr64 g_pDmElementFramework`
- tier2 → tier0：9 个符号候选，例如 `CommandLine_Tier0; DefaultSpewFuncAbortOnAsserts; Error`
- tier3 → tier2：1 个符号候选，例如 `class IMaterialSystem * __ptr64 __ptr64 g_pMaterialSystem`
- tier3 → tier0：3 个符号候选，例如 `void __cdecl ConMsg(char const * __ptr64,...); Error; Warning`
- vpklib → tier2：1 个符号候选，例如 `class IFileSystem * __ptr64 __ptr64 g_pFullFileSystem`
- vpklib → tier0：20 个符号候选，例如 `public: __cdecl CThreadRWLock::CThreadRWLock(void) __ptr64; public: __cdecl CThreadSyncObject::~CThreadSyncObject(void) __ptr64; private: void __cdecl CThreadFastMutex::Lock(unsigned __int64,unsigned int)volatile __ptr64`
- vtf → bitmap：18 个符号候选，例如 `bool __cdecl ImageLoader::ConvertImageFormat(unsigned char const * __ptr64,enum ImageFormat,unsigned char * __ptr64,enum ImageFormat,int,int,int,int); void __cdecl ImageLoader::ConvertNormalMapRGBA8888ToDUDVMapUV88(unsigned char const * __ptr64,int,int,unsigned char * __ptr64); void __cdecl ImageLoader::ConvertNormalMapRGBA8888ToDUDVMapUVLX8888(unsigned char const * __ptr64,int,int,unsigned char * __ptr64)`
- vtf → tier0：4 个符号候选，例如 `Error; Msg; Warning`

## 工厂请求

这些是请求位置；是否为该配置的必需项应检查调用处条件和失败处理。

| 调用方 | 版本宏 | 版本值 | 位置 |
|---|---|---|---|
| client | VENGINE_CLIENT_INTERFACE_VERSION | VEngineClient014 | source-sdk-2013-master/src/game/client/cdll_client_int.cpp:907 |
| client | VENGINE_HUDMODEL_INTERFACE_VERSION | VEngineModel016 | source-sdk-2013-master/src/game/client/cdll_client_int.cpp:909 |
| client | VENGINE_EFFECTS_INTERFACE_VERSION | VEngineEffects001 | source-sdk-2013-master/src/game/client/cdll_client_int.cpp:911 |
| client | INTERFACEVERSION_ENGINETRACE_CLIENT | EngineTraceClient003 | source-sdk-2013-master/src/game/client/cdll_client_int.cpp:913 |
| client | VENGINE_RENDERVIEW_INTERFACE_VERSION | VEngineRenderView014 | source-sdk-2013-master/src/game/client/cdll_client_int.cpp:915 |
| client | VDEBUG_OVERLAY_INTERFACE_VERSION | VDebugOverlay003 | source-sdk-2013-master/src/game/client/cdll_client_int.cpp:917 |
| client | DATACACHE_INTERFACE_VERSION | VDataCache003 | source-sdk-2013-master/src/game/client/cdll_client_int.cpp:919 |
| client | VMODELINFO_CLIENT_INTERFACE_VERSION | VModelInfoClient006 | source-sdk-2013-master/src/game/client/cdll_client_int.cpp:923 |
| client | VENGINE_VGUI_VERSION | VEngineVGui002 | source-sdk-2013-master/src/game/client/cdll_client_int.cpp:925 |
| client | INTERFACENAME_NETWORKSTRINGTABLECLIENT | VEngineClientStringTable001 | source-sdk-2013-master/src/game/client/cdll_client_int.cpp:927 |
| client | INTERFACEVERSION_SPATIALPARTITION | SpatialPartition001 | source-sdk-2013-master/src/game/client/cdll_client_int.cpp:929 |
| client | ENGINE_SHADOWMGR_INTERFACE_VERSION | VEngineShadowMgr002 | source-sdk-2013-master/src/game/client/cdll_client_int.cpp:931 |
| client | INTERFACEVERSION_STATICPROPMGR_CLIENT | StaticPropMgrClient004 | source-sdk-2013-master/src/game/client/cdll_client_int.cpp:933 |
| client | IENGINESOUND_CLIENT_INTERFACE_VERSION | IEngineSoundClient003 | source-sdk-2013-master/src/game/client/cdll_client_int.cpp:935 |
| client | FILESYSTEM_INTERFACE_VERSION | VFileSystem022 | source-sdk-2013-master/src/game/client/cdll_client_int.cpp:937 |
| client | VENGINE_CLIENT_RANDOM_INTERFACE_VERSION | VEngineRandom001 | source-sdk-2013-master/src/game/client/cdll_client_int.cpp:939 |
| client | VENGINE_GAMEUIFUNCS_VERSION | VENGINE_GAMEUIFUNCS_VERSION005 | source-sdk-2013-master/src/game/client/cdll_client_int.cpp:941 |
| client | INTERFACEVERSION_GAMEEVENTSMANAGER2 | GAMEEVENTSMANAGER002 | source-sdk-2013-master/src/game/client/cdll_client_int.cpp:943 |
| client | SOUNDEMITTERSYSTEM_INTERFACE_VERSION | VSoundEmitter002 | source-sdk-2013-master/src/game/client/cdll_client_int.cpp:945 |
| client | INPUTSYSTEM_INTERFACE_VERSION | InputSystemVersion001 | source-sdk-2013-master/src/game/client/cdll_client_int.cpp:947 |
| client | SCENE_FILE_CACHE_INTERFACE_VERSION | SceneFileCache002 | source-sdk-2013-master/src/game/client/cdll_client_int.cpp:949 |
| client | XBOXSYSTEM_INTERFACE_VERSION | XboxSystemInterface001 | source-sdk-2013-master/src/game/client/cdll_client_int.cpp:951 |
| client | VENGINE_MATCHMAKING_VERSION | VENGINE_MATCHMAKING_VERSION001 | source-sdk-2013-master/src/game/client/cdll_client_int.cpp:953 |
| client | INTERFACEVERSION_UPLOADGAMESTATS | ServerUploadGameStats001 | source-sdk-2013-master/src/game/client/cdll_client_int.cpp:956 |
| client | SOURCE_VIRTUAL_REALITY_INTERFACE_VERSION | SourceVirtualReality001 | source-sdk-2013-master/src/game/client/cdll_client_int.cpp:973 |
| client | MATERIAL_SYSTEM_STUB_INTERFACE_VERSION | VMaterialSystemStub001 | source-sdk-2013-master/src/game/client/cdll_client_int.cpp:993 |
| client | G15_INTERFACE_VERSION | G15_INTERFACE_VERSION001 | source-sdk-2013-master/src/game/client/hud_lcd.cpp:194 |
| client | VPHYSICS_INTERFACE_VERSION | VPhysics031 | source-sdk-2013-master/src/game/client/physics.cpp:146 |
| client | VPHYSICS_SURFACEPROPS_INTERFACE_VERSION | VPhysicsSurfaceProps001 | source-sdk-2013-master/src/game/client/physics.cpp:147 |
| client | VPHYSICS_COLLISION_INTERFACE_VERSION | VPhysicsCollision007 | source-sdk-2013-master/src/game/client/physics.cpp:148 |
| client | "SixenseAPI" | SixenseAPI | source-sdk-2013-master/src/game/client/sixense/in_sixense.cpp:407 |
| client | "FPSViewAngles0" | FPSViewAngles0 | source-sdk-2013-master/src/game/client/sixense/in_sixense.cpp:433 |
| client | "FPSPlayerMovement0" | FPSPlayerMovement0 | source-sdk-2013-master/src/game/client/sixense/in_sixense.cpp:434 |
| client | "FPSEvents0" | FPSEvents0 | source-sdk-2013-master/src/game/client/sixense/in_sixense.cpp:435 |
| client | "LaserPointer0" | LaserPointer0 | source-sdk-2013-master/src/game/client/sixense/in_sixense.cpp:437 |
| client | "Derivatives0" | Derivatives0 | source-sdk-2013-master/src/game/client/sixense/in_sixense.cpp:439 |
| client | "Derivatives1" | Derivatives1 | source-sdk-2013-master/src/game/client/sixense/in_sixense.cpp:440 |
| client | "ButtonStates0" | ButtonStates0 | source-sdk-2013-master/src/game/client/sixense/in_sixense.cpp:442 |
| client | "ButtonStates1" | ButtonStates1 | source-sdk-2013-master/src/game/client/sixense/in_sixense.cpp:443 |
| client | "ControllerManager" | ControllerManager | source-sdk-2013-master/src/game/client/sixense/in_sixense.cpp:445 |
| client | VCLIENTENGINETOOLS_INTERFACE_VERSION | VCLIENTENGINETOOLS001 | source-sdk-2013-master/src/game/client/toolframework_client.cpp:67 |
| client | VGUI_INPUTINTERNAL_INTERFACE_VERSION | VGUI_InputInternal001 | source-sdk-2013-master/src/game/client/vgui_int.cpp:173 |
| client | HAPTICS_INTERFACE_VERSION | HapticsInterface001 | source-sdk-2013-master/src/public/haptics/haptic_utils.cpp:109 |
| server | INTERFACEVERSION_VENGINESERVER | VEngineServer023 | source-sdk-2013-master/src/game/server/gameinterface.cpp:587 |
| server | INTERFACEVERSION_VOICESERVER | VoiceServer002 | source-sdk-2013-master/src/game/server/gameinterface.cpp:589 |
| server | INTERFACENAME_NETWORKSTRINGTABLESERVER | VEngineServerStringTable001 | source-sdk-2013-master/src/game/server/gameinterface.cpp:591 |
| server | INTERFACEVERSION_STATICPROPMGR_SERVER | StaticPropMgrServer002 | source-sdk-2013-master/src/game/server/gameinterface.cpp:593 |
| server | VENGINE_SERVER_RANDOM_INTERFACE_VERSION | VEngineRandom001 | source-sdk-2013-master/src/game/server/gameinterface.cpp:595 |
| server | IENGINESOUND_SERVER_INTERFACE_VERSION | IEngineSoundServer003 | source-sdk-2013-master/src/game/server/gameinterface.cpp:597 |
| server | INTERFACEVERSION_SPATIALPARTITION | SpatialPartition001 | source-sdk-2013-master/src/game/server/gameinterface.cpp:599 |
| server | VMODELINFO_SERVER_INTERFACE_VERSION | VModelInfoServer004 | source-sdk-2013-master/src/game/server/gameinterface.cpp:601 |
| server | INTERFACEVERSION_ENGINETRACE_SERVER | EngineTraceServer003 | source-sdk-2013-master/src/game/server/gameinterface.cpp:603 |
| server | FILESYSTEM_INTERFACE_VERSION | VFileSystem022 | source-sdk-2013-master/src/game/server/gameinterface.cpp:605 |
| server | INTERFACEVERSION_GAMEEVENTSMANAGER2 | GAMEEVENTSMANAGER002 | source-sdk-2013-master/src/game/server/gameinterface.cpp:607 |
| server | DATACACHE_INTERFACE_VERSION | VDataCache003 | source-sdk-2013-master/src/game/server/gameinterface.cpp:609 |
| server | SOUNDEMITTERSYSTEM_INTERFACE_VERSION | VSoundEmitter002 | source-sdk-2013-master/src/game/server/gameinterface.cpp:611 |
| server | INTERFACEVERSION_UPLOADGAMESTATS | ServerUploadGameStats001 | source-sdk-2013-master/src/game/server/gameinterface.cpp:614 |
| server | INTERFACEVERSION_ISERVERPLUGINHELPERS | ISERVERPLUGINHELPERS001 | source-sdk-2013-master/src/game/server/gameinterface.cpp:619 |
| server | SCENE_FILE_CACHE_INTERFACE_VERSION | SceneFileCache002 | source-sdk-2013-master/src/game/server/gameinterface.cpp:621 |
| server | XBOXSYSTEM_INTERFACE_VERSION | XboxSystemInterface001 | source-sdk-2013-master/src/game/server/gameinterface.cpp:623 |
| server | VENGINE_MATCHMAKING_VERSION | VENGINE_MATCHMAKING_VERSION001 | source-sdk-2013-master/src/game/server/gameinterface.cpp:625 |
| server | VSCRIPT_INTERFACE_VERSION | VScriptManager010 | source-sdk-2013-master/src/game/server/gameinterface.cpp:630 |
| server | VSERVERENGINETOOLS_INTERFACE_VERSION | VSERVERENGINETOOLS001 | source-sdk-2013-master/src/game/server/gameinterface.cpp:638 |
| server | VDEBUG_OVERLAY_INTERFACE_VERSION | VDebugOverlay003 | source-sdk-2013-master/src/game/server/gameinterface.cpp:736 |
| server | VPHYSICS_INTERFACE_VERSION | VPhysics031 | source-sdk-2013-master/src/game/server/physics.cpp:175 |
| server | VPHYSICS_COLLISION_INTERFACE_VERSION | VPhysicsCollision007 | source-sdk-2013-master/src/game/server/physics.cpp:176 |
| server | VPHYSICS_SURFACEPROPS_INTERFACE_VERSION | VPhysicsSurfaceProps001 | source-sdk-2013-master/src/game/server/physics.cpp:177 |
| server | VSERVERENGINETOOLS_INTERFACE_VERSION | VSERVERENGINETOOLS001 | source-sdk-2013-master/src/game/server/toolframework_server.cpp:58 |
| server | HAPTICS_INTERFACE_VERSION | HapticsInterface001 | source-sdk-2013-master/src/public/haptics/haptic_utils.cpp:109 |
| bridge | VCLIENTENTITYLIST_INTERFACE_VERSION | VClientEntityList003 | Bridge/Bridge/SourceClientCollisionProvider.cpp:772 |
| bridge | CVAR_INTERFACE_VERSION | VEngineCvar004 | Bridge/Bridge/SourceCvarProvider.cpp:213 |
| bridge | INTERFACEVERSION_SERVERGAMECLIENTS | ServerGameClients005 | Bridge/Bridge/SourceEngineServerProvider.cpp:206 |
| bridge | VCLIENTENTITYLIST_INTERFACE_VERSION | VClientEntityList003 | Bridge/Bridge/SourceGameUIProviders.cpp:120 |
| bridge | DATACACHE_INTERFACE_VERSION | VDataCache003 | Bridge/Bridge/SourceInitTest.cpp:413 |
| bridge | SCENE_FILE_CACHE_INTERFACE_VERSION | SceneFileCache002 | Bridge/Bridge/SourceInitTest.cpp:490 |
| bridge | PROCESS_UTILS_INTERFACE_VERSION | VProcessUtils001 | Bridge/Bridge/SourceProcessProvider.cpp:129 |
| bridge | "VFileSystem022" | VFileSystem022 | Bridge/Bridge/SourceSoundEmitterProvider.cpp:511 |

## 已有 Bridge 注册点

注册点存在不证明实现完整、行为正确或 ARM64 可编译。

- `INTERFACEVERSION_ENGINETRACE_CLIENT` — Bridge/Bridge/SourceClientCollisionProvider.cpp:776
- `INTERFACEVERSION_STATICPROPMGR_CLIENT` — Bridge/Bridge/SourceClientCollisionProvider.cpp:778
- `VDEBUG_OVERLAY_INTERFACE_VERSION` — Bridge/Bridge/SourceClientDebugProvider.cpp:259
- `VENGINE_EFFECTS_INTERFACE_VERSION` — Bridge/Bridge/SourceClientEffectsProvider.cpp:178
- `VENGINE_HUDMODEL_INTERFACE_VERSION` — Bridge/Bridge/SourceClientSceneProvider.cpp:560
- `VENGINE_RENDERVIEW_INTERFACE_VERSION` — Bridge/Bridge/SourceClientSceneProvider.cpp:562
- `ENGINE_SHADOWMGR_INTERFACE_VERSION` — Bridge/Bridge/SourceClientShadowProvider.cpp:251
- `INTERFACENAME_NETWORKSTRINGTABLECLIENT` — Bridge/Bridge/SourceClientStringTables.cpp:279
- `VCLIENTENGINETOOLS_INTERFACE_VERSION` — Bridge/Bridge/SourceClientToolsProvider.cpp:166
- `CVAR_INTERFACE_VERSION` — Bridge/Bridge/SourceCvarProvider.cpp:258
- `DATACACHE_INTERFACE_VERSION` — Bridge/Bridge/SourceDataCache.cpp:290
- `VENGINE_CLIENT_INTERFACE_VERSION` — Bridge/Bridge/SourceEngineClientProvider.cpp:1420
- `VENGINE_CLIENT_INTERFACE_VERSION_13` — Bridge/Bridge/SourceEngineClientProvider.cpp:1423
- `VENGINE_VGUI_VERSION` — Bridge/Bridge/SourceEngineClientProvider.cpp:1429
- `VENGINE_GAMEUIFUNCS_VERSION` — Bridge/Bridge/SourceEngineClientProvider.cpp:1431
- `INTERFACEVERSION_VENGINESERVER` — Bridge/Bridge/SourceEngineServerProvider.cpp:776
- `IENGINESOUND_SERVER_INTERFACE_VERSION` — Bridge/Bridge/SourceEngineSoundProvider.cpp:800
- `IENGINESOUND_CLIENT_INTERFACE_VERSION` — Bridge/Bridge/SourceEngineSoundProvider.cpp:803
- `INTERFACEVERSION_ENGINETRACE_SERVER` — Bridge/Bridge/SourceEngineTraceProvider.cpp:315
- `FILESYSTEM_INTERFACE_VERSION` — Bridge/Bridge/SourceFileSystemProvider.cpp:1738
- `BASEFILESYSTEM_INTERFACE_VERSION` — Bridge/Bridge/SourceFileSystemProvider.cpp:1741
- `INTERFACEVERSION_GAMEEVENTSMANAGER2` — Bridge/Bridge/SourceGameEvents.cpp:484
- `INTERFACEVERSION_UPLOADGAMESTATS` — Bridge/Bridge/SourceGameStatsProvider.cpp:139
- `INPUTSYSTEM_INTERFACE_VERSION` — Bridge/Bridge/SourceInputSystem.cpp:462
- `MATERIAL_SYSTEM_INTERFACE_VERSION` — Bridge/Bridge/SourceMaterialSystemProvider.cpp:1941
- `MATERIAL_SYSTEM_INTERFACE_VERSION_OLD` — Bridge/Bridge/SourceMaterialSystemProvider.cpp:1944
- `MATERIALSYSTEM_HARDWARECONFIG_INTERFACE_VERSION` — Bridge/Bridge/SourceMaterialSystemProvider.cpp:1950
- `VMODELINFO_SERVER_INTERFACE_VERSION` — Bridge/Bridge/SourceModelInfoProvider.cpp:1172
- `MDLCACHE_INTERFACE_VERSION` — Bridge/Bridge/SourceModelInfoProvider.cpp:1174
- `VMODELINFO_CLIENT_INTERFACE_VERSION` — Bridge/Bridge/SourceModelInfoProvider.cpp:1179
- `PROCESS_UTILS_INTERFACE_VERSION` — Bridge/Bridge/SourceProcessProvider.cpp:165
- `QUEUEDLOADER_INTERFACE_VERSION` — Bridge/Bridge/SourceQueuedLoader.cpp:380
- `SCENE_FILE_CACHE_INTERFACE_VERSION` — Bridge/Bridge/SourceSceneFileCache.cpp:208
- `INTERFACEVERSION_ISERVERPLUGINHELPERS` — Bridge/Bridge/SourceServerPluginProvider.cpp:343
- `INTERFACENAME_NETWORKSTRINGTABLESERVER` — Bridge/Bridge/SourceServerStringTables.cpp:543
- `VSERVERENGINETOOLS_INTERFACE_VERSION` — Bridge/Bridge/SourceServerToolsProvider.cpp:126
- `SOUNDEMITTERSYSTEM_INTERFACE_VERSION` — Bridge/Bridge/SourceSoundEmitterProvider.cpp:1140
- `INTERFACEVERSION_SPATIALPARTITION` — Bridge/Bridge/SourceSpatialPartition.cpp:333
- `INTERFACEVERSION_STATICPROPMGR_SERVER` — Bridge/Bridge/SourceStaticProps.cpp:649
- `INTERFACEVERSION_VOICESERVER` — Bridge/Bridge/SourceVoiceProvider.cpp:205

## appframework

- `source-sdk-2013-master/src/public/appframework/AppFramework.h`：CSteamApplication
- `source-sdk-2013-master/src/public/appframework/IAppSystem.h`：IAppSystem, CBaseAppSystem, CTier0AppSystem, IAppSystemV0
- `source-sdk-2013-master/src/public/appframework/IAppSystemGroup.h`：IAppSystemGroup, AppSystemInfo_t, CAppSystemGroup, Module_t, CSteamAppSystemGroup, CDefaultAppSystemGroup
- `source-sdk-2013-master/src/public/appframework/ilaunchermgr.h`：ILauncherMgr, CCocoaEvent
- `source-sdk-2013-master/src/public/appframework/tier2app.h`：CTier2SteamApp, CTier2DmSteamApp
- `source-sdk-2013-master/src/public/appframework/tier3app.h`：CTier3SteamApp, CTier3DmSteamApp, CVguiSteamApp, CVguiDmSteamApp
- `source-sdk-2013-master/src/public/appframework/VguiMatSysApp.h`：CVguiMatSysApp

## bitmap

- `source-sdk-2013-master/src/public/bitmap/bitmap.h`：Bitmap_t
- `source-sdk-2013-master/src/public/bitmap/cubemap.h`：CCubeMap
- `source-sdk-2013-master/src/public/bitmap/float_bm.h`：PixRGBAF, PixRGBA8, FloatBitMap_t, FloatCubeMap_t, FloatImagePyramid_t
- `source-sdk-2013-master/src/public/bitmap/imageformat.h`：BGRA8888_t, BGRX8888_t, RGBA8888_t, RGB888_t, BGR888_t, BGR565_t, BGRA5551_t, BGRA4444_t, RGBX5551_t, ImageFormatInfo_t, ResampleInfo_t
- `source-sdk-2013-master/src/public/bitmap/psd.h`：PSDImageResources, ResElement, PSDResFileInfo, ResFileInfoElement
- `source-sdk-2013-master/src/public/bitmap/tgaloader.h`：函数/类型声明
- `source-sdk-2013-master/src/public/bitmap/tgawriter.h`：函数/类型声明

已有 client 对象的匹配候选（最多列 12 个）：

- `bool __cdecl TGALoader::GetInfo(char const * __ptr64,int * __ptr64,int * __ptr64,enum ImageFormat * __ptr64,float * __ptr64)`
- `int __cdecl ImageLoader::GetMemRequired(int,int,int,enum ImageFormat,bool)`
- `bool __cdecl TGALoader::Load(unsigned char * __ptr64,char const * __ptr64,int,int,enum ImageFormat,float,bool)`
- `bool __cdecl TGAWriter::WriteToBuffer(unsigned char * __ptr64,class CUtlBuffer & __ptr64,int,int,enum ImageFormat,enum ImageFormat)`

## datamodel

- `source-sdk-2013-master/src/public/datamodel/attributeflags.h`：函数/类型声明
- `source-sdk-2013-master/src/public/datamodel/dmattribute.h`：CDmAttribute
- `source-sdk-2013-master/src/public/datamodel/dmattributetypes.h`：DmUnknownAttribute_t, DmElementAttribute_t, DmElementArray_t, CDmAttributeInfo
- `source-sdk-2013-master/src/public/datamodel/dmattributevar.h`：CDmaColor, CDmaObjectId, CDmaBinaryBlock, CDmaElement, CDmrGenericArrayConst, CDmrGenericArray, CDmaArrayConstBase, CDmaArrayBase, CDmaStringArrayConstBase, CDmaStringArrayBase, CDmaElementArrayConstBase, CDmaElementArrayBase, CDmaDataInternal, CDmaDataExternal, CDmaDecorator, CDmrDecoratorConst, CDmrDecorator, CDmaArray, CDmrArrayConst, CDmrArray, CDmaStringArray, CDmrStringArray, CDmrStringArrayConst, CDmaElementArray, CDmrElementArrayConst, CDmrElementArray
- `source-sdk-2013-master/src/public/datamodel/dmehandle.h`：CDmeHandle, CDmAttributeUndoStorageType
- `source-sdk-2013-master/src/public/datamodel/dmelement.h`：ElementPathItem_t, DmAttributeList_t, CDmeElementRefHelper, DmElementReference_t, CDmElement
- `source-sdk-2013-master/src/public/datamodel/dmelementfactoryhelper.h`：IDmElementFactoryInternal, CDmElementFactoryHelper, CDmElementFactory, CDmAbstractElementFactory
- `source-sdk-2013-master/src/public/datamodel/dmelementhandle.h`：DmElementHandle_t
- `source-sdk-2013-master/src/public/datamodel/dmvar.h`：CDmaVar, CDmaString
- `source-sdk-2013-master/src/public/datamodel/idatamodel.h`：DmxHeader_t, IDmElementFramework, IDmeOperator, IDmElementFactory, IDmSerializer, IDmLegacyUpdater, IDmFormatUpdater, IElementForKeyValueCallback, IClipboardCleanup, IDmNotify, UndoInfo_t, IUndoElement, IDataModel, CUndoElement, CUndoScopeGuard, CChangeUndoScopeGuard, CDisableUndoScopeGuard, CEnableUndoScopeGuard, CNotifyScopeGuard, CChangeNotifyScopeGuard, CDisableNotifyScopeGuard, CEnableNotifyScopeGuard

## dmxloader

- `source-sdk-2013-master/src/public/dmxloader/dmxattribute.h`：CDmxAttribute
- `source-sdk-2013-master/src/public/dmxloader/dmxelement.h`：CDmxAttributeLess, DmxElementUnpackStructure_t, CDmxElement, CDmxElementModifyScope
- `source-sdk-2013-master/src/public/dmxloader/dmxloader.h`：CDMXContextHelper

## gcsdk

- `source-sdk-2013-master/src/public/gcsdk/bufferpool.h`：CBufferPool, CBufferPoolMT
- `source-sdk-2013-master/src/public/gcsdk/enumutils.h`：EnumString_s
- `source-sdk-2013-master/src/public/gcsdk/gcclient.h`：CGCClient
- `source-sdk-2013-master/src/public/gcsdk/gcclient_sharedobjectcache.h`：ISharedObjectListener, CGCClientSharedObjectContext, CGCClientSharedObjectTypeCache, CGCClientSharedObjectCache
- `source-sdk-2013-master/src/public/gcsdk/gcclientjob.h`：CGCClientJob
- `source-sdk-2013-master/src/public/gcsdk/gcclientsdk.h`：函数/类型声明
- `source-sdk-2013-master/src/public/gcsdk/gcconstants.h`：函数/类型声明
- `source-sdk-2013-master/src/public/gcsdk/gclogger.h`：CGCEmitGroup
- `source-sdk-2013-master/src/public/gcsdk/gcmsg.h`：GCMsgHdr_t, GCMsgHdrEx_t, ProtoBufMsgHeader_t, CStructNetPacket, GCMsgInterHdr_t, CGCMsg
- `source-sdk-2013-master/src/public/gcsdk/gcsdk_auto.h`：函数/类型声明
- `source-sdk-2013-master/src/public/gcsdk/gcsdk_types.h`：函数/类型声明
- `source-sdk-2013-master/src/public/gcsdk/gcsteamdefines.h`：CRWLockAutoWrite
- `source-sdk-2013-master/src/public/gcsdk/job.h`：CDoNotYieldScope, JobType_t, JobMsgInfo_t, CJob, CLock, CAutoCLock
- `source-sdk-2013-master/src/public/gcsdk/jobmgr.h`：JobStats_t, JobStatsBucket_t, JobProfileStats_t, CJobMgr, JobYielding_t, JobSleeping_t, JobTimeout_t
- `source-sdk-2013-master/src/public/gcsdk/jobtime.h`：CJobTime
- `source-sdk-2013-master/src/public/gcsdk/messagelist.h`：MsgInfo_t, Stats_t, CMessageList
- `source-sdk-2013-master/src/public/gcsdk/msgbase.h`：IMsgNetPacket, CIMsgNetPacketAutoRelease, CMsgBase_t
- `source-sdk-2013-master/src/public/gcsdk/msgprotobuf.h`：CProtoBufNetPacket, CProtoBufMsgBase, IProtoBufSendHandler, CProtoBufMsgMemoryPoolBase, CProtoBufMsgMemoryPool, CProtoBufMsgMemoryPoolMgr, CProtoBufPtrMsg, CProtoBufMsg, CProtoBufPoolObj
- `source-sdk-2013-master/src/public/gcsdk/netpacket.h`：CNetPacket
- `source-sdk-2013-master/src/public/gcsdk/netpacketpool.h`：CNetPacketPool
- `source-sdk-2013-master/src/public/gcsdk/protobufsharedobject.h`：CProtoBufSharedObjectBase, CProtoBufSharedObject, CProtoBufSharedObjectWrapper
- `source-sdk-2013-master/src/public/gcsdk/refcount.h`：CAutoPtr, CRefCount
- `source-sdk-2013-master/src/public/gcsdk/sharedobject.h`：CSharedObject, SharedObjectInfo_t
- `source-sdk-2013-master/src/public/gcsdk/sharedobjectcache.h`：CSharedObjectTypeCache, CSharedObjectCache
- `source-sdk-2013-master/src/public/gcsdk/webapi_response.h`：CWebAPIResponse, CWebAPIValues, WebAPIBinaryValue_t, CWebAPIValuesAD
- `source-sdk-2013-master/src/public/gcsdk/workthreadpool.h`：CWorkItem, CWorkThread, IWorkThreadFactory, CWorkThreadFactory, IWorkThreadPoolSignal, CWorkThreadPool

已有 client 对象的匹配候选（最多列 12 个）：

- `public: bool __cdecl CSteamID::SetFromStringStrict(char const * __ptr64,enum EUniverse) __ptr64`

已有 server 对象的匹配候选（最多列 12 个）：

- `public: bool __cdecl CSteamID::SetFromStringStrict(char const * __ptr64,enum EUniverse) __ptr64`

## particles

- `source-sdk-2013-master/src/public/particles/particles.h`：CParticleVisibilityInputs, ModelHitBoxInfo_t, CModelHitBoxesInfo, IParticleSystemQuery, CParticleSystemMgr, RenderCache_t, BatchStep_t, Batch_t, IParticleOperatorDefinition, CParticleOperatorInstance, CParticleRenderOperatorInstance, CParticleOperatorDefinition, ParticleRenderData_t, ExtendedParticleRenderData_t, _FourInts, CPathParameters, CParticleVisibilityData, CParticleControlPoint, CParticleSIMDTransformation, CParticleCollection, CM128InitialAttributeIterator, CM128AttributeIterator, C4IAttributeIterator, C4IAttributeWriteIterator, CM128AttributeWriteIterator, C4VAttributeIterator, C4VInitialAttributeIterator, C4VAttributeWriteIterator, ParticleChildrenInfo_t, CParticleSystemDefinition, CParticlesCheckFloatNameScope

已有 client 对象的匹配候选（最多列 12 个）：

- `protected: __cdecl CParticleCollection::CParticleCollection(void) __ptr64`
- `public: __cdecl CParticleCollection::~CParticleCollection(void) __ptr64`
- `public: static void * __ptr64 __cdecl CParticleCollection::operator new(unsigned __int64)`
- `public: static void __cdecl CParticleCollection::operator delete(void * __ptr64)`
- `public: void __cdecl CParticleSystemMgr::AddBuiltinRenderingOperators(void) __ptr64`
- `public: void __cdecl CParticleSystemMgr::AddBuiltinSimulationOperators(void) __ptr64`
- `public: void __cdecl CParticleSystemMgr::AddToRenderCache(class CParticleCollection * __ptr64) __ptr64`
- `protected: void __cdecl CParticleCollection::BloatBoundsUsingControlPoint(void) __ptr64`
- `public: void __cdecl CParticleSystemMgr::CommitProfileInformation(bool) __ptr64`
- `public: class CParticleCollection * __ptr64 __cdecl CParticleSystemMgr::CreateParticleCollection(char const * __ptr64,float,int) __ptr64`
- `public: bool __cdecl CParticleSystemMgr::Debug_FrameWarningNeededTestAndReset(void) __ptr64`
- `public: void __cdecl CParticleSystemMgr::DecommitTempMemory(void) __ptr64`

已有 server 对象的匹配候选（最多列 12 个）：

- `public: void __cdecl CParticleSystemMgr::DecommitTempMemory(void) __ptr64`
- `public: class CParticleSystemDefinition * __ptr64 __cdecl CParticleSystemMgr::FindParticleSystem(char const * __ptr64) __ptr64`
- `public: int __cdecl CParticleSystemMgr::GetParticleSystemCount(void) __ptr64`
- `public: char const * __ptr64 __cdecl CParticleSystemMgr::GetParticleSystemNameFromIndex(int) __ptr64`
- `public: bool __cdecl CParticleSystemMgr::Init(class IParticleSystemQuery * __ptr64) __ptr64`
- `public: bool __cdecl CParticleSystemMgr::ReadParticleConfigFile(class CUtlBuffer & __ptr64,bool,bool,char const * __ptr64) __ptr64`
- `public: bool __cdecl CParticleSystemMgr::ReadParticleConfigFile(char const * __ptr64,bool,bool) __ptr64`
- `public: void __cdecl CParticleSystemMgr::RecreateDictionary(void) __ptr64`
- `public: bool __cdecl CParticleSystemDefinition::ShouldAlwaysPrecache(void)const __ptr64`
- `public: void __cdecl CParticleSystemMgr::ShouldLoadSheets(bool) __ptr64`
- `public: void __cdecl CParticleSystemMgr::UncacheAllParticleSystems(void) __ptr64`
- `class CParticleSystemMgr * __ptr64 __ptr64 g_pParticleSystemMgr`

## shaderlib

- `source-sdk-2013-master/src/public/shaderlib/BaseShader.h`：CBaseShader, CBasePerMaterialContextData
- `source-sdk-2013-master/src/public/shaderlib/cshader.h`：CShader, CShader
- `source-sdk-2013-master/src/public/shaderlib/ShaderDLL.h`：IShaderDLL

已有 shaders 对象的匹配候选（最多列 12 个）：

- `public: __cdecl CBaseShader::CBaseShader(void) __ptr64`
- `public: void __cdecl CBaseShader::BindTexture(enum Sampler_t,int,int) __ptr64`
- `public: void __cdecl CBaseShader::BindTexture(enum Sampler_t,class ITexture * __ptr64,int) __ptr64`
- `public: void __cdecl CBaseShader::ComputeModulationColor(float * __ptr64) __ptr64`
- `public: virtual int __cdecl CBaseShader::ComputeModulationFlags(class IMaterialVar * __ptr64 * __ptr64,class IShaderDynamicAPI * __ptr64) __ptr64`
- `public: void __cdecl CBaseShader::DefaultFog(void) __ptr64`
- `public: void __cdecl CBaseShader::Draw(bool) __ptr64`
- `public: virtual void __cdecl CBaseShader::DrawElements(class IMaterialVar * __ptr64 * __ptr64,int,class IShaderShadow * __ptr64,class IShaderDynamicAPI * __ptr64,enum VertexCompressionType_t,class CBasePerMaterialContextData * __ptr64 * __ptr64) __ptr64`
- `public: void __cdecl CBaseShader::EnableAlphaBlending(enum ShaderBlendFactor_t,enum ShaderBlendFactor_t) __ptr64`
- `public: void __cdecl CBaseShader::FogToBlack(void) __ptr64`
- `public: virtual int __cdecl CBaseShader::GetNumParams(void)const __ptr64`
- `public: virtual char const * __ptr64 __cdecl CBaseShader::GetParamDefault(int)const __ptr64`

## tier0

- `source-sdk-2013-master/src/public/tier0/annotations.h`：函数/类型声明
- `source-sdk-2013-master/src/public/tier0/basetypes.h`：color24, color32_s, colorVec, vrect_t, Rect_t, interval_t, CBaseIntHandle, CIntHandle16, CIntHandle32
- `source-sdk-2013-master/src/public/tier0/cache_hints.h`：函数/类型声明
- `source-sdk-2013-master/src/public/tier0/commonmacros.h`：函数/类型声明
- `source-sdk-2013-master/src/public/tier0/cpumonitoring.h`：CPUFrequencyResults
- `source-sdk-2013-master/src/public/tier0/dbg.h`：CScopeMsg, CReentryGuard, CDbgFmtMsg, CDataWatcher, CDataWatcher
- `source-sdk-2013-master/src/public/tier0/dbgflag.h`：函数/类型声明
- `source-sdk-2013-master/src/public/tier0/dynfunction.h`：CDynamicFunction, CDynamicFunctionMustInit
- `source-sdk-2013-master/src/public/tier0/etwprof.h`：CETWScope, CETWScope
- `source-sdk-2013-master/src/public/tier0/EventMasks.h`：函数/类型声明
- `source-sdk-2013-master/src/public/tier0/EventModes.h`：P4P4Event_TC_deliver_mode, P4P4Event_BPU_fetch_request, P4P4Event_ITLB_reference, P4Event_memory_cancel, P4Event_memory_complete, P4Event_load_port_replay, P4Event_store_port_replay, P4Event_MOB_load_replay, P4Event_page_walk_type, P4Event_BSQ_cache_reference, P4Event_IOQ_allocation, P4Event_IOQ_active_entries, P4Event_FSB_data_activity, P4Event_BSQ_allocation, P4Event_BSQ_active_entries, P4Event_SSE_input_assist, P4Event_packed_SP_uop, P4Event_packed_DP_uop, P4Event_scalar_SP_uop, P4Event_scalar_DP_uop, P4Event_64bit_MMX_uop, P4Event_128bit_MMX_uop, P4Event_x87_FP_uop, P4Event_x87_SIMD_moves_uop, P4Event_TC_misc, P4Event_global_power_events, P4Event_tc_ms_xfer, P4Event_uop_queue_writes, P4Event_retired_mispred_branch_type, P4Event_retired_branch_type, P4Event_resource_stall, P4Event_WC_Buffer, P4Event_b2b_cycles, P4Event_bnr, P4Event_snoop, P4Event_response, P4Event_front_end_event, P4Event_execution_event, P4Event_replay_event, P4Event_instr_retired, P4Event_uops_retired, P4Event_uop_type, P4Event_branch_retired, P4Event_mispred_branch_retired, P4Event_x87_assist, P4Event_machine_clear
- `source-sdk-2013-master/src/public/tier0/fasttimer.h`：CCycleCount, CClockSpeedInit, CFastTimer, CTimeScope, CTimeAdder, CAverageCycleCounter, CAverageTimeMarker, CLimitTimer
- `source-sdk-2013-master/src/public/tier0/ia32detect.h`：ia32detect, version_t, misc_t, feature_t
- `source-sdk-2013-master/src/public/tier0/icommandline.h`：ICommandLine
- `source-sdk-2013-master/src/public/tier0/IOCTLCodes.h`：函数/类型声明
- `source-sdk-2013-master/src/public/tier0/K8PerformanceCounters.h`：k8BaseEvent, k8Event_DISPATCHED_FPU_OPS, k8Event_NO_FPU_OPS, k8Event_FAST_FPU_OPS, k8Event_SEG_REG_LOAD, k8Event_SELF_MODIFY_RESYNC, k8Event_LS_RESYNC_BY_SNOOP, k8Event_LS_BUFFER_FULL, k8Event_LOCKED_OP, k8Event_OP_LATE_CANCEL, k8Event_CFLUSH_RETIRED, k8Event_CPUID_RETIRED, k8Event_DATA_CACHE_ACCESSES, k8Event_DATA_CACHE_MISSES, k8Event_DATA_CACHE_REFILLS_FROM_L2, k8Event_DATA_CACHE_REFILLS_FROM_SYSTEM, k8Event_DATA_CACHE_WRITEBACKS, k8Event_L1_DTLB_MISSES_AND_L2_DTLB_HITS, k8Event_L1_AND_L2_DTLB_MISSES, k8Event_MISALIGNED_DATA_REFERENCES, k8Event_ACCESS_CANCEL_LATE, k8Event_ACCESS_CANCEL_EARLY, k8Event_ECC_BIT_ERR, k8Event_DISPATCHED_PRE_INSTRS, k8Event_LOCK_ACCESSES, k8Event_CYCLES_PROCESSOR_IS_RUNNING, k8Event_BU_INT_L2_REQ, k8Event_BU_FILL_REQ, k8Event_BU_FILL_L2, k8Event_INSTRUCTION_CACHE_FETCHES, k8Event_INSTRUCTION_CACHE_MISSES, k8Event_IC_REFILL_FROM_L2, k8Event_IC_REFILL_FROM_SYS, k8Event_L1_ITLB_MISSES_AND_L2_ITLB_HITS, k8Event_L1_AND_L2_ITLB_MISSES, k8Event_IC_RESYNC_BY_SNOOP, k8Event_IC_FETCH_STALL, k8Event_IC_STACK_HIT, k8Event_IC_STACK_OVERFLOW, k8Event_RETIRED_INSTRUCTIONS, k8Event_RETIRED_OPS, k8Event_RETIRED_BRANCHES, k8Event_RETIRED_BRANCHES_MISPREDICTED, k8Event_RETIRED_TAKEN_BRANCHES, k8Event_RETIRED_TAKEN_BRANCHES_MISPREDICTED, k8Event_RETIRED_FAR_CONTROL_TRANSFERS, k8Event_RETIRED_RESYNC_BRANCHES, k8Event_RETIRED_NEAR_RETURNS, k8Event_RETIRED_RETURNS_MISPREDICT, k8Event_RETIRED_BRANCH_MISCOMPARE, k8Event_RETIRED_FPU_INSTRS, k8Event_RETIRED_FASTPATH_INSTRS, k8Event_INTERRUPTS_MASKED_CYCLES, k8Event_INTERRUPTS_MASKED_WHILE_PENDING_CYCLES, k8Event_NUMBER_OF_TAKEN_HARDWARE_INTERRUPTS, k8Event_DECODER_EMPTY, k8Event_DISPATCH_STALLS, k8Event_DISPATCH_STALL_FROM_BRANCH_ABORT, k8Event_DISPATCH_STALL_SERIALIZATION, k8Event_DISPATCH_STALL_SEG_LOAD, k8Event_DISPATCH_STALL_REORDER_BUFFER, k8Event_DISPATCH_STALL_RESERVE_STATIONS, k8Event_DISPATCH_STALL_FPU, k8Event_DISPATCH_STALL_LS, k8Event_DISPATCH_STALL_QUIET_WAIT, k8Event_DISPATCH_STALL_PENDING, k8Event_FPU_EXCEPTIONS, k8Event_DR0_BREAKPOINTS, k8Event_DR1_BREAKPOINTS, k8Event_DR2_BREAKPOINTS, k8Event_DR3_BREAKPOINTS, k8Event_MEM_PAGE_ACCESS, k8Event_MEM_PAGE_TBL_OVERFLOW, k8Event_DRAM_SLOTS_MISSED, k8Event_MEM_TURNAROUND, k8Event_MEM_BYPASS_SAT, k8Event_SIZED_COMMANDS, k8Event_PROBE_RESULT, k8Event_HYPERTRANSPORT_BUS0_WIDTH, k8Event_HYPERTRANSPORT_BUS1_WIDTH, k8Event_HYPERTRANSPORT_BUS2_WIDTH
- `source-sdk-2013-master/src/public/tier0/l2cache.h`：CL2Cache
- `source-sdk-2013-master/src/public/tier0/mem.h`：函数/类型声明
- `source-sdk-2013-master/src/public/tier0/memalloc.h`：IMemAlloc, CMemAllocAttributeAlloction, MemAllocFileLine_t, aligned_tmp_t, CAlignedNewDelete
- `source-sdk-2013-master/src/public/tier0/memdbgoff.h`：函数/类型声明
- `source-sdk-2013-master/src/public/tier0/memdbgon.h`：函数/类型声明
- `source-sdk-2013-master/src/public/tier0/minidump.h`：函数/类型声明
- `source-sdk-2013-master/src/public/tier0/noncastable_int.h`：is_copy_cheap, is_copy_cheap
- `source-sdk-2013-master/src/public/tier0/P4PerformanceCounters.h`：P4BaseEvent
- `source-sdk-2013-master/src/public/tier0/P5P6PerformanceCounters.h`：函数/类型声明
- `source-sdk-2013-master/src/public/tier0/platform.h`：CPUInformation, MemoryInformation, CReuseVaList, RemoveReference_, CScopeGuardLambdaImpl, CDynamicFunction, AlignOf_t, AlignedByteArrayExplicit_t, AlignedByteArray_t
- `source-sdk-2013-master/src/public/tier0/pmc360.h`：CPMCData, PMCounters
- `source-sdk-2013-master/src/public/tier0/PMELib.h`：PME
- `source-sdk-2013-master/src/public/tier0/progressbar.h`：函数/类型声明
- `source-sdk-2013-master/src/public/tier0/protected_things.h`：函数/类型声明
- `source-sdk-2013-master/src/public/tier0/stacktools.h`：CCallStackStorage, CStackTop_Base, CStackTop_CopyParentStack, CStackTop_ReferenceParentStack, FullStackInfo_t
- `source-sdk-2013-master/src/public/tier0/systeminformation.h`：PAGED_POOL_INFO_t
- `source-sdk-2013-master/src/public/tier0/testthread.h`：函数/类型声明
- `source-sdk-2013-master/src/public/tier0/threadtools.h`：CThreadLocalBase, CThreadLocal, CThreadLocalInt, CThreadLocalPtr, CInterlockedIntT, CInterlockedPtr, ReentrancyVerifier, CThreadMutex, CThreadFastMutex, CAlignedThreadFastMutex, CThreadNullMutex, CThreadConditionalMutex, CThreadTerminalMutex, CAutoLockT, CThreadSyncObject, CThreadSemaphore, CThreadFullMutex, CThreadEvent, CThreadManualEvent, CThreadRWLock, CThreadSpinRWLock, LockInfo_t, CThread, ThreadInit_t, CValidatableThread, CWorkerThread, CMessageQueue, MsgNode
- `source-sdk-2013-master/src/public/tier0/tmapi_dummy.h`：函数/类型声明
- `source-sdk-2013-master/src/public/tier0/tslist.h`：TSLNodeBase_t, Value_t, Value32_t, CTSListBase, CTSSimpleList, CTSPool, simpleTSPoolStruct_t, CTSList, Node_t, CTSListWithFreeList, Node_t, CTSQueue, Node_t, Value_t
- `source-sdk-2013-master/src/public/tier0/type_traits.h`：V_remove_const
- `source-sdk-2013-master/src/public/tier0/validator.h`：CValidator
- `source-sdk-2013-master/src/public/tier0/valobject.h`：CValObject
- `source-sdk-2013-master/src/public/tier0/valve_logging_off.h`：函数/类型声明
- `source-sdk-2013-master/src/public/tier0/valve_logging_on.h`：函数/类型声明
- `source-sdk-2013-master/src/public/tier0/valve_minmax_off.h`：函数/类型声明
- `source-sdk-2013-master/src/public/tier0/valve_minmax_on.h`：函数/类型声明
- `source-sdk-2013-master/src/public/tier0/valve_off.h`：函数/类型声明
- `source-sdk-2013-master/src/public/tier0/valve_on.h`：函数/类型声明
- `source-sdk-2013-master/src/public/tier0/vcr_shared.h`：函数/类型声明
- `source-sdk-2013-master/src/public/tier0/vcrmode.h`：IVCRHelpers, IVCRTrace, VCR_s
- `source-sdk-2013-master/src/public/tier0/vprof.h`：CVProfNode, CVProfile, CBudgetGroup, CVProfSpikeDetector, CVProfScope, CVProfCounter, CPIXRecorder
- `source-sdk-2013-master/src/public/tier0/vprof_telemetry.h`：CTelemetryLock, CTelemetrySpikeDetector, TelemetryData, CTelemetryLock, CTelemetrySpikeDetector
- `source-sdk-2013-master/src/public/tier0/wchartypes.h`：函数/类型声明
- `source-sdk-2013-master/src/public/tier0/xbox_codeline_defines.h`：函数/类型声明

已有 client 对象的匹配候选（最多列 12 个）：

- `protected: virtual unsigned int (__cdecl*__cdecl CThread::GetThreadProc(void) __ptr64)(void * __ptr64)`
- `protected: virtual bool __cdecl CThread::Init(void) __ptr64`
- `protected: virtual bool __cdecl CThread::IsThreadRunning(void) __ptr64`
- `protected: virtual void __cdecl CThread::OnExit(void) __ptr64`
- `public: virtual bool __cdecl CThread::Start(unsigned int) __ptr64`
- `public: __cdecl CThreadLocalBase::CThreadLocalBase(void) __ptr64`
- `public: __cdecl CThreadSpinRWLock::CThreadSpinRWLock(void) __ptr64`
- `public: __cdecl CWorkerThread::CWorkerThread(void) __ptr64`
- `public: virtual __cdecl CThread::~CThread(void) __ptr64`
- `public: __cdecl CThreadLocalBase::~CThreadLocalBase(void) __ptr64`
- `public: __cdecl CThreadSyncObject::~CThreadSyncObject(void) __ptr64`
- `public: int __cdecl CWorkerThread::CallWorker(unsigned int,unsigned int,bool,class CFunctor * __ptr64) __ptr64`

已有 server 对象的匹配候选（最多列 12 个）：

- `protected: virtual unsigned int (__cdecl*__cdecl CThread::GetThreadProc(void) __ptr64)(void * __ptr64)`
- `protected: virtual bool __cdecl CThread::Init(void) __ptr64`
- `protected: virtual bool __cdecl CThread::IsThreadRunning(void) __ptr64`
- `protected: virtual void __cdecl CThread::OnExit(void) __ptr64`
- `public: virtual bool __cdecl CThread::Start(unsigned int) __ptr64`
- `public: __cdecl CThreadLocalBase::CThreadLocalBase(void) __ptr64`
- `public: __cdecl CThreadSpinRWLock::CThreadSpinRWLock(void) __ptr64`
- `public: __cdecl CWorkerThread::CWorkerThread(void) __ptr64`
- `public: virtual __cdecl CThread::~CThread(void) __ptr64`
- `public: __cdecl CThreadLocalBase::~CThreadLocalBase(void) __ptr64`
- `public: __cdecl CThreadSyncObject::~CThreadSyncObject(void) __ptr64`
- `public: int __cdecl CVProfile::BudgetGroupNameToBudgetGroupID(char const * __ptr64) __ptr64`

已有 shaders 对象的匹配候选（最多列 12 个）：

- `Plat_IsInDebugSession`
- `WriteMiniDump`
- `g_pMemAlloc`

已有 bridge 对象的匹配候选（最多列 12 个）：

- `public: __cdecl CThreadEvent::CThreadEvent(bool) __ptr64`
- `public: __cdecl CThreadSyncObject::~CThreadSyncObject(void) __ptr64`
- `public: static void __cdecl CClockSpeedInit::Init(void)`
- `public: void __cdecl CThreadMutex::Lock(void) __ptr64`
- `public: bool __cdecl CThreadEvent::Set(void) __ptr64`
- `Error`
- `ThreadGetCurrentId`
- `ThreadInterlockedAssignIf128`
- `void __cdecl DevMsg(char const * __ptr64,...)`
- `private: void __cdecl CThreadFastMutex::Lock(unsigned __int64,unsigned int)volatile __ptr64`
- `CommandLine_Tier0`
- `Error`

## tier2

- `source-sdk-2013-master/src/public/tier2/beamsegdraw.h`：BeamSeg_t, CBeamSegDraw, CBeamSegDrawArbitrary
- `source-sdk-2013-master/src/public/tier2/camerautils.h`：Camera_t
- `source-sdk-2013-master/src/public/tier2/fileutils.h`：CBaseFile, COutputFile, COutputTextFile, CAppendTextFile, CInputFile, CInputTextFile, CRequiredInputTextFile, CRequiredInputFile
- `source-sdk-2013-master/src/public/tier2/keybindings.h`：CKeyBindings
- `source-sdk-2013-master/src/public/tier2/keyvaluesmacros.h`：函数/类型声明
- `source-sdk-2013-master/src/public/tier2/meshutils.h`：函数/类型声明
- `source-sdk-2013-master/src/public/tier2/p4helpers.h`：CP4File, CP4File_Dummy, CP4Factory, CP4AutoEditFile, CP4AutoAddFile, CP4AutoEditAddFile, CP4AutoRevertFile
- `source-sdk-2013-master/src/public/tier2/renderutils.h`：函数/类型声明
- `source-sdk-2013-master/src/public/tier2/riff.h`：IFileReadBinary, InFileRIFF, IterateRIFF, IFileWriteBinary, OutFileRIFF, IterateOutputRIFF
- `source-sdk-2013-master/src/public/tier2/soundutils.h`：函数/类型声明
- `source-sdk-2013-master/src/public/tier2/tier2.h`：CTier2AppSystem
- `source-sdk-2013-master/src/public/tier2/tier2dm.h`：CTier2DmAppSystem
- `source-sdk-2013-master/src/public/tier2/utlstreambuffer.h`：CUtlStreamBuffer
- `source-sdk-2013-master/src/public/tier2/vconfig.h`：函数/类型声明

已有 client 对象的匹配候选（最多列 12 个）：

- `public: __cdecl CMaterialReference::CMaterialReference(char const * __ptr64,char const * __ptr64,bool) __ptr64`
- `public: __cdecl CTextureReference::CTextureReference(class CTextureReference const & __ptr64) __ptr64`
- `public: __cdecl CTextureReference::CTextureReference(void) __ptr64`
- `public: __cdecl CMaterialReference::~CMaterialReference(void) __ptr64`
- `public: __cdecl CTextureReference::~CTextureReference(void) __ptr64`
- `public: void __cdecl CTextureReference::operator=(class CTextureReference & __ptr64) __ptr64`
- `void __cdecl ConnectTier2Libraries(void * __ptr64 (__cdecl** __ptr64)(char const * __ptr64,int * __ptr64),int)`
- `void __cdecl DisconnectTier2Libraries(void)`
- `public: void __cdecl CBeamSegDraw::End(void) __ptr64`
- `void __cdecl GenerateLineLoopIndexBuffer(unsigned short * __ptr64,int,int)`
- `void __cdecl GenerateLineStripIndexBuffer(unsigned short * __ptr64,int,int)`
- `void __cdecl GeneratePolygonIndexBuffer(unsigned short * __ptr64,int,int)`

已有 server 对象的匹配候选（最多列 12 个）：

- `public: class CP4File * __ptr64 __cdecl CP4Factory::AccessFile(char const * __ptr64)const __ptr64`
- `void __cdecl ConnectTier2Libraries(void * __ptr64 (__cdecl** __ptr64)(char const * __ptr64,int * __ptr64),int)`
- `void __cdecl DisconnectTier2Libraries(void)`
- `void __cdecl SetupLightNormalFromProps(class QAngle const & __ptr64,float,float,class Vector & __ptr64)`
- `class CP4Factory * __ptr64 __ptr64 g_p4factory`
- `class IFileSystem * __ptr64 __ptr64 g_pFullFileSystem`
- `class IMaterialSystemHardwareConfig * __ptr64 __ptr64 g_pMaterialSystemHardwareConfig`
- `class IP4 * __ptr64 __ptr64 p4`

## tier3

- `source-sdk-2013-master/src/public/tier3/choreoutils.h`：函数/类型声明
- `source-sdk-2013-master/src/public/tier3/mdlutils.h`：MDLSquenceLayer_t, CMDL
- `source-sdk-2013-master/src/public/tier3/scenetokenprocessor.h`：函数/类型声明
- `source-sdk-2013-master/src/public/tier3/tier3.h`：CTier3AppSystem
- `source-sdk-2013-master/src/public/tier3/tier3dm.h`：CTier3DmAppSystem

已有 client 对象的匹配候选（最多列 12 个）：

- `public: void __cdecl CJiggleBones::BuildJiggleTransformations(int,float,struct mstudiojigglebone_t const * __ptr64,struct matrix3x4_t const & __ptr64,struct matrix3x4_t & __ptr64,bool) __ptr64`
- `void __cdecl ConnectTier3Libraries(void * __ptr64 (__cdecl** __ptr64)(char const * __ptr64,int * __ptr64),int)`
- `void __cdecl DisconnectTier3Libraries(void)`
- `public: unsigned char * __ptr64 __cdecl studiohdr_t::GetAnimBlock(int)const __ptr64`
- `public: int __cdecl studiohdr_t::GetAutoplayList(unsigned short * __ptr64 * __ptr64)const __ptr64`
- `public: struct studiohdr_t * __ptr64 __cdecl CMDL::GetStudioHdr(void) __ptr64`
- `public: struct studiohdr_t const * __ptr64 __cdecl virtualgroup_t::GetStudioHdr(void)const __ptr64`
- `public: struct virtualmodel_t * __ptr64 __cdecl studiohdr_t::GetVirtualModel(void)const __ptr64`
- `public: void __cdecl CSceneTokenProcessor::SetBuffer(char * __ptr64) __ptr64`
- `class CSceneTokenProcessor g_TokenProcessor`
- `class IMDLCache * __ptr64 __ptr64 g_pMDLCache`
- `class IMatSystemSurface * __ptr64 __ptr64 g_pMatSystemSurface`

已有 server 对象的匹配候选（最多列 12 个）：

- `void __cdecl ConnectTier3Libraries(void * __ptr64 (__cdecl** __ptr64)(char const * __ptr64,int * __ptr64),int)`
- `void __cdecl DisconnectTier3Libraries(void)`
- `public: unsigned char * __ptr64 __cdecl studiohdr_t::GetAnimBlock(int)const __ptr64`
- `public: int __cdecl studiohdr_t::GetAutoplayList(unsigned short * __ptr64 * __ptr64)const __ptr64`
- `public: struct studiohdr_t const * __ptr64 __cdecl virtualgroup_t::GetStudioHdr(void)const __ptr64`
- `public: struct virtualmodel_t * __ptr64 __cdecl studiohdr_t::GetVirtualModel(void)const __ptr64`
- `public: void __cdecl CSceneTokenProcessor::SetBuffer(char * __ptr64) __ptr64`
- `class CSceneTokenProcessor g_TokenProcessor`
- `class IMDLCache * __ptr64 __ptr64 mdlcache`

## vpklib

- `source-sdk-2013-master/src/public/vpklib/packedstore.h`：ChunkHashFraction_t, ChunkHashFractionLess_t, CPackedStoreFileHandle, FileHandleTracker_t, VPKContentFileInfo_t, CachedVPKRead_t, CPackedStoreReadCache, CPackedStore

## vstdlib

- `source-sdk-2013-master/src/public/vstdlib/coroutine.h`：函数/类型声明
- `source-sdk-2013-master/src/public/vstdlib/cvar.h`：函数/类型声明
- `source-sdk-2013-master/src/public/vstdlib/IKeyValuesSystem.h`：IKeyValuesSystem
- `source-sdk-2013-master/src/public/vstdlib/iprocessutils.h`：IProcessUtils
- `source-sdk-2013-master/src/public/vstdlib/jobthread.h`：ThreadPoolStartParams_t, IThreadPool, CJob, CFunctorJob, CJobSet, CJobItemProcessor, CFuncJobItemProcessor, CMemberFuncJobItemProcessor, CParallelProcessor, CParallelLoopProcessor, CParallelProcessorBase
- `source-sdk-2013-master/src/public/vstdlib/osversion.h`：函数/类型声明
- `source-sdk-2013-master/src/public/vstdlib/pch_vstdlib.h`：函数/类型声明
- `source-sdk-2013-master/src/public/vstdlib/random.h`：IUniformRandomStream, CUniformRandomStream, CGaussianRandomStream, CDefaultUniformRandomStream
- `source-sdk-2013-master/src/public/vstdlib/vcover.h`：CVCoverage, Location_t, CLocationLess
- `source-sdk-2013-master/src/public/vstdlib/vstdlib.h`：函数/类型声明

已有 client 对象的匹配候选（最多列 12 个）：

- `public: __cdecl CGaussianRandomStream::CGaussianRandomStream(class IUniformRandomStream * __ptr64) __ptr64`
- `public: __cdecl CUniformRandomStream::CUniformRandomStream(void) __ptr64`
- `public: void __cdecl CGaussianRandomStream::AttachToStream(class IUniformRandomStream * __ptr64) __ptr64`
- `public: float __cdecl CGaussianRandomStream::RandomFloat(float,float) __ptr64`
- `public: virtual float __cdecl CUniformRandomStream::RandomFloat(float,float) __ptr64`
- `public: virtual void __cdecl CUniformRandomStream::SetSeed(int) __ptr64`
- `DestroyThreadPool`
- `KeyValuesSystem`
- `RandomFloat`
- `RandomInt`
- `RandomSeed`
- `g_pThreadPool`

已有 server 对象的匹配候选（最多列 12 个）：

- `public: __cdecl CUniformRandomStream::CUniformRandomStream(void) __ptr64`
- `RandomFloat`
- `RandomInt`
- `RandomSeed`
- `g_pThreadPool`

## vtf

- `source-sdk-2013-master/src/public/vtf/vtf.h`：VtfProcessingOptions, IVTFTexture, VTFFileBaseHeader_t, VTFFileHeaderV7_1_t, VTFFileHeaderV7_2_t, ResourceEntryInfo, VTFFileHeaderV7_3_t, VTFFileHeader_t, VTFFileHeaderX360_t, TextureLODControlSettings_t, TextureSettingsEx_t, TextureStreamSettings_t

已有 client 对象的匹配候选（最多列 12 个）：

- `class IVTFTexture * __ptr64 __cdecl CreateVTFTexture(void)`
- `void __cdecl DestroyVTFTexture(class IVTFTexture * __ptr64)`

## steam

- `source-sdk-2013-master/src/public/steam/isteamapplist.h`：ISteamAppList
- `source-sdk-2013-master/src/public/steam/isteamapps.h`：ISteamApps, DlcInstalled_t, NewUrlLaunchParameters_t, AppProofOfPurchaseKeyResponse_t, FileDetailsResult_t, TimedTrialStatus_t
- `source-sdk-2013-master/src/public/steam/isteamappticket.h`：ISteamAppTicket
- `source-sdk-2013-master/src/public/steam/isteamchat.h`：ISteamChat
- `source-sdk-2013-master/src/public/steam/isteamclient.h`：ISteamClient
- `source-sdk-2013-master/src/public/steam/isteamcontroller.h`：ControllerAnalogActionData_t, ControllerDigitalActionData_t, ControllerMotionData_t, ISteamController
- `source-sdk-2013-master/src/public/steam/isteamdualsense.h`：ScePadTriggerEffectOffParam, ScePadTriggerEffectFeedbackParam, ScePadTriggerEffectWeaponParam, ScePadTriggerEffectVibrationParam, ScePadTriggerEffectMultiplePositionFeedbackParam, ScePadTriggerEffectSlopeFeedbackParam, ScePadTriggerEffectMultiplePositionVibrationParam, ScePadTriggerEffectCommand, ScePadTriggerEffectParam
- `source-sdk-2013-master/src/public/steam/isteamfriends.h`：FriendGameInfo_t, ISteamFriends, PersonaStateChange_t, GameOverlayActivated_t, GameServerChangeRequested_t, GameLobbyJoinRequested_t, AvatarImageLoaded_t, ClanOfficerListResponse_t, FriendRichPresenceUpdate_t, GameRichPresenceJoinRequested_t, GameConnectedClanChatMsg_t, GameConnectedChatJoin_t, GameConnectedChatLeave_t, DownloadClanActivityCountsResult_t, JoinClanChatRoomCompletionResult_t, GameConnectedFriendChatMsg_t, FriendsGetFollowerCount_t, FriendsIsFollowing_t, FriendsEnumerateFollowingList_t, SetPersonaNameResponse_t, UnreadChatMessagesChanged_t, OverlayBrowserProtocolNavigation_t, EquippedProfileItemsChanged_t, EquippedProfileItems_t
- `source-sdk-2013-master/src/public/steam/isteamgameserver.h`：ISteamGameServer, GSClientApprove_t, GSClientDeny_t, GSClientKick_t, GSClientAchievementStatus_t, GSPolicyResponse_t, GSGameplayStats_t, GSClientGroupStatus_t, GSReputation_t, AssociateWithClanResult_t, ComputeNewPlayerCompatibilityResult_t
- `source-sdk-2013-master/src/public/steam/isteamgameserverstats.h`：ISteamGameServerStats, GSStatsReceived_t, GSStatsStored_t, GSStatsUnloaded_t
- `source-sdk-2013-master/src/public/steam/isteamgamestats.h`：ISteamGameStats, GameStatsSessionIssued_t, GameStatsSessionClosed_t
- `source-sdk-2013-master/src/public/steam/isteamhtmlsurface.h`：ISteamHTMLSurface
- `source-sdk-2013-master/src/public/steam/isteamhttp.h`：ISteamHTTP, HTTPRequestCompleted_t, HTTPRequestHeadersReceived_t, HTTPRequestDataReceived_t
- `source-sdk-2013-master/src/public/steam/isteaminput.h`：InputAnalogActionData_t, InputDigitalActionData_t, InputMotionData_t, InputMotionDataV2_t, SteamInputActionEvent_t, AnalogAction_t, DigitalAction_t, ISteamInput, SteamInputDeviceConnected_t, SteamInputDeviceDisconnected_t, SteamInputConfigurationLoaded_t, SteamInputGamepadSlotChange_t
- `source-sdk-2013-master/src/public/steam/isteaminventory.h`：SteamItemDetails_t, ISteamInventory, SteamInventoryResultReady_t, SteamInventoryFullUpdate_t, SteamInventoryDefinitionUpdate_t, SteamInventoryEligiblePromoItemDefIDs_t, SteamInventoryStartPurchaseResult_t, SteamInventoryRequestPricesResult_t
- `source-sdk-2013-master/src/public/steam/isteammatchmaking.h`：ISteamMatchmaking, ISteamMatchmakingServerListResponse, ISteamMatchmakingPingResponse, ISteamMatchmakingPlayersResponse, ISteamMatchmakingRulesResponse, ISteamMatchmakingServers, ISteamGameSearch, SteamPartyBeaconLocation_t, ISteamParties, FavoritesListChanged_t, LobbyInvite_t, LobbyEnter_t, LobbyDataUpdate_t, LobbyChatUpdate_t, LobbyChatMsg_t, LobbyGameCreated_t, LobbyMatchList_t, LobbyKicked_t, LobbyCreated_t, PSNGameBootInviteResult_t, FavoritesListAccountsUpdated_t, SearchForGameProgressCallback_t, SearchForGameResultCallback_t, RequestPlayersForGameProgressCallback_t, RequestPlayersForGameResultCallback_t, RequestPlayersForGameFinalResultCallback_t, SubmitPlayerResultResultCallback_t, EndGameResultCallback_t, JoinPartyCallback_t, CreateBeaconCallback_t, ReservationNotificationCallback_t, ChangeNumOpenSlotsCallback_t, AvailableBeaconLocationsUpdated_t, ActiveBeaconsUpdated_t
- `source-sdk-2013-master/src/public/steam/isteammusic.h`：ISteamMusic
- `source-sdk-2013-master/src/public/steam/isteammusicremote.h`：ISteamMusicRemote
- `source-sdk-2013-master/src/public/steam/isteamnetworking.h`：P2PSessionState_t, ISteamNetworking, P2PSessionRequest_t, P2PSessionConnectFail_t, SocketStatusCallback_t
- `source-sdk-2013-master/src/public/steam/isteamnetworkingmessages.h`：ISteamNetworkingMessages, SteamNetworkingMessagesSessionRequest_t, SteamNetworkingMessagesSessionFailed_t
- `source-sdk-2013-master/src/public/steam/isteamnetworkingsockets.h`：ISteamNetworkingSockets, SteamNetConnectionStatusChangedCallback_t, SteamNetAuthenticationStatus_t
- `source-sdk-2013-master/src/public/steam/isteamnetworkingutils.h`：ISteamNetworkingUtils, SteamRelayNetworkStatus_t, SteamNetworkingIdentityRender, SteamNetworkingIPAddrRender
- `source-sdk-2013-master/src/public/steam/isteamparentalsettings.h`：ISteamParentalSettings, SteamParentalSettingsChanged_t
- `source-sdk-2013-master/src/public/steam/isteamremoteplay.h`：ISteamRemotePlay
- `source-sdk-2013-master/src/public/steam/isteamremotestorage.h`：SteamParamStringArray_t, ISteamRemoteStorage, RemoteStorageFileShareResult_t, RemoteStoragePublishFileResult_t, RemoteStorageDeletePublishedFileResult_t, RemoteStorageEnumerateUserPublishedFilesResult_t, RemoteStorageSubscribePublishedFileResult_t, RemoteStorageEnumerateUserSubscribedFilesResult_t, RemoteStorageUnsubscribePublishedFileResult_t, RemoteStorageUpdatePublishedFileResult_t, RemoteStorageDownloadUGCResult_t, RemoteStorageGetPublishedFileDetailsResult_t, RemoteStorageEnumerateWorkshopFilesResult_t, RemoteStorageGetPublishedItemVoteDetailsResult_t, RemoteStoragePublishedFileSubscribed_t, RemoteStoragePublishedFileUnsubscribed_t, RemoteStoragePublishedFileDeleted_t, RemoteStorageUpdateUserPublishedItemVoteResult_t, RemoteStorageUserVoteDetails_t, RemoteStorageEnumerateUserSharedWorkshopFilesResult_t, RemoteStorageSetUserPublishedFileActionResult_t, RemoteStorageEnumeratePublishedFilesByUserActionResult_t, RemoteStoragePublishFileProgress_t, RemoteStoragePublishedFileUpdated_t, RemoteStorageFileWriteAsyncComplete_t, RemoteStorageFileReadAsyncComplete_t
- `source-sdk-2013-master/src/public/steam/isteamscreenshots.h`：ISteamScreenshots, ScreenshotReady_t, ScreenshotRequested_t
- `source-sdk-2013-master/src/public/steam/isteamtimeline.h`：ISteamTimeline
- `source-sdk-2013-master/src/public/steam/isteamtv.h`：SteamTVRegion_t, ISteamTV
- `source-sdk-2013-master/src/public/steam/isteamugc.h`：SteamUGCDetails_t, ISteamUGC, SteamUGCQueryCompleted_t, SteamUGCRequestUGCDetailsResult_t, CreateItemResult_t, SubmitItemUpdateResult_t, ItemInstalled_t, DownloadItemResult_t, UserFavoriteItemsListChanged_t, SetUserItemVoteResult_t, GetUserItemVoteResult_t, StartPlaytimeTrackingResult_t, StopPlaytimeTrackingResult_t, AddUGCDependencyResult_t, RemoveUGCDependencyResult_t, AddAppDependencyResult_t, RemoveAppDependencyResult_t, GetAppDependenciesResult_t, DeleteItemResult_t, UserSubscribedItemsListChanged_t, WorkshopEULAStatus_t
- `source-sdk-2013-master/src/public/steam/isteamuser.h`：ISteamUser, SteamServersConnected_t, SteamServerConnectFailure_t, SteamServersDisconnected_t, ClientGameServerDeny_t, IPCFailure_t, LicensesUpdated_t, ValidateAuthTicketResponse_t, MicroTxnAuthorizationResponse_t, EncryptedAppTicketResponse_t, GetAuthSessionTicketResponse_t, GameWebCallback_t, StoreAuthURLResponse_t, MarketEligibilityResponse_t, DurationControl_t, GetTicketForWebApiResponse_t
- `source-sdk-2013-master/src/public/steam/isteamuserstats.h`：LeaderboardEntry_t, ISteamUserStats, UserStatsReceived_t, UserStatsStored_t, UserAchievementStored_t, LeaderboardFindResult_t, LeaderboardScoresDownloaded_t, LeaderboardScoreUploaded_t, NumberOfCurrentPlayers_t, UserStatsUnloaded_t, UserAchievementIconFetched_t, GlobalAchievementPercentagesReady_t, LeaderboardUGCSet_t, PS3TrophiesInstalled_t, GlobalStatsReceived_t
- `source-sdk-2013-master/src/public/steam/isteamutils.h`：ISteamUtils, IPCountry_t, LowBatteryPower_t, SteamAPICallCompleted_t, SteamShutdown_t, CheckFileSignature_t, GamepadTextInputDismissed_t, FloatingGamepadTextInputDismissed_t, FilterTextDictionaryChanged_t
- `source-sdk-2013-master/src/public/steam/isteamvideo.h`：ISteamVideo
- `source-sdk-2013-master/src/public/steam/matchmakingtypes.h`：MatchMakingKeyValuePair_t, servernetadr_t, gameserveritem_t
- `source-sdk-2013-master/src/public/steam/steam_api.h`：函数/类型声明
- `source-sdk-2013-master/src/public/steam/steam_api_common.h`：CCallbackBase, CCallbackImpl, CCallResult, CCallback, CCallbackManual
- `source-sdk-2013-master/src/public/steam/steam_api_flat.h`：函数/类型声明
- `source-sdk-2013-master/src/public/steam/steam_api_internal.h`：CallbackMsg_t, callbackname, CSteamAPIContext, CSteamGameServerAPIContext
- `source-sdk-2013-master/src/public/steam/steam_gameserver.h`：函数/类型声明
- `source-sdk-2013-master/src/public/steam/steamclientpublic.h`：CSteamID, SteamIDComponent_t, CGameID, GameID_t, ValvePackingSentinel_t
- `source-sdk-2013-master/src/public/steam/steamhttpenums.h`：函数/类型声明
- `source-sdk-2013-master/src/public/steam/steamnetworkingtypes.h`：SteamNetworkingIPAddr, IPv4MappedAddress, SteamNetworkingIdentity, SteamNetConnectionInfo_t, SteamNetConnectionRealTimeStatus_t, SteamNetConnectionRealTimeLaneStatus_t, SteamNetworkingMessage_t, SteamNetworkPingLocation_t, SteamNetworkingConfigValue_t, SteamNetworkingPOPIDRender
- `source-sdk-2013-master/src/public/steam/steamrealm.h`：函数/类型声明
- `source-sdk-2013-master/src/public/steam/steamtypes.h`：SteamIPAddress_t
- `source-sdk-2013-master/src/public/steam/steamuniverse.h`：函数/类型声明

已有 client 对象的匹配候选（最多列 12 个）：

- `SteamAPI_GetHSteamPipe`
- `SteamAPI_GetHSteamUser`
- `SteamAPI_InitSafe`
- `SteamAPI_RegisterCallback`
- `SteamAPI_SetTryCatchCallbacks`
- `SteamAPI_UnregisterCallback`
- `SteamInternal_ContextInit`
- `SteamInternal_CreateInterface`
- `SteamInternal_FindOrCreateUserInterface`

已有 server 对象的匹配候选（最多列 12 个）：

- `SteamAPI_GetHSteamPipe`
- `SteamAPI_GetHSteamUser`
- `SteamAPI_RegisterCallback`
- `SteamAPI_UnregisterCallback`
- `SteamGameServer_GetHSteamUser`
- `SteamInternal_ContextInit`
- `SteamInternal_CreateInterface`
- `SteamInternal_FindOrCreateGameServerInterface`
- `SteamInternal_FindOrCreateUserInterface`
