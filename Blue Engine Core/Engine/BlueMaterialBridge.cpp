// Copyright (c) 2026 Error7E35 Studio
// See the repository LICENSE.txt for Blue Engine licensing terms.

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <filesystem>
#include <cstdio>
#include <atomic>
#include <mutex>
#include "../MaterialSystem_bgfx/BlueMaterialSystemAPI.h"
#include "BlueMaterialBridge.h"
#include "BlueEngineAPI.h"
#include "BlueClientSceneAPI.h"
#include "BlueFrustumAPI.h"
#include "BlueDebugOverlayAPI.h"
#include "BlueDeviceEventsAPI.h"
#include "BlueGraphicsAdapterAPI.h"
#include "BlueGraphicsDeviceAPI.h"
#include "BlueMaterialCatalogAPI.h"
#include "BlueRenderContextAPI.h"
#include "BlueScreenNoticeAPI.h"
#include "BlueUIAPI.h"
#include "BlueWorldRenderAPI.h"
#include "BlueModelRenderAPI.h"
#include "BlueModelDecalAPI.h"
#include "BlueWaterRenderAPI.h"
bool BlueClientIsLoading();
namespace { HMODULE library=nullptr;std::atomic<const BlueMaterialSystemAPI*> published{nullptr};std::mutex loadMutex;
uint32_t __cdecl Loading(){return BlueClientIsLoading()?1u:0u;}
}
const BlueMaterialSystemAPI* BlueGetMaterialSystem(){
 if(auto* ready=published.load(std::memory_order_acquire))return ready;
 std::lock_guard<std::mutex> lock(loadMutex);
 if(auto* ready=published.load(std::memory_order_relaxed))return ready;
 HMODULE engine=nullptr;if(!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS|GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,reinterpret_cast<LPCWSTR>(&BlueGetMaterialSystem),&engine))return nullptr;
 wchar_t path[32768]{};if(!GetModuleFileNameW(engine,path,32768))return nullptr;
 auto file=std::filesystem::path(path).parent_path()/L"MaterialSystem_bgfx.dll";
 library=LoadLibraryExW(file.c_str(),nullptr,LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR|LOAD_LIBRARY_SEARCH_DEFAULT_DIRS);
 if(!library){std::fprintf(stderr,"[MaterialSystem] Load %ls failed: %lu\n",file.c_str(),GetLastError());return nullptr;}
 auto get=reinterpret_cast<BlueMaterialSystemGetAPIFn>(GetProcAddress(library,"BlueMaterialSystem_GetAPI"));const auto* material=get?get(1,sizeof(BlueMaterialSystemAPI)):nullptr;
 const BlueMaterialSystemHost host{sizeof(host),1,Loading};
 if(!material||!material->Configure(&host)){FreeLibrary(library);library=nullptr;return nullptr;}
 published.store(material,std::memory_order_release);
 std::printf("[MaterialSystem] loaded %ls\n",file.c_str());return material;
}
BlueEntityResult BlueReadRenderDevice(BlueRenderDeviceInfo* output){auto*a=BlueGetMaterialSystem();return a?a->Device(output):BlueEntityResult::NotReady;}
BLUE_API const BlueClientSceneAPI* __cdecl BlueEngine_GetClientSceneAPI(uint32_t version,uint32_t size){auto*a=BlueGetMaterialSystem();return a?static_cast<const BlueClientSceneAPI*>(a->Query("BlueEngine_GetClientSceneAPI",version,size)):nullptr;}
BLUE_API const BlueFrustumAPI* __cdecl BlueEngine_GetFrustumAPI(uint32_t version,uint32_t size){auto*a=BlueGetMaterialSystem();return a?static_cast<const BlueFrustumAPI*>(a->Query("BlueEngine_GetFrustumAPI",version,size)):nullptr;}
BLUE_API const BlueDebugOverlayAPI* __cdecl BlueEngine_GetDebugOverlayAPI(uint32_t version,uint32_t size){auto*a=BlueGetMaterialSystem();return a?static_cast<const BlueDebugOverlayAPI*>(a->Query("BlueEngine_GetDebugOverlayAPI",version,size)):nullptr;}
BLUE_API const BlueDeviceEventsAPI* __cdecl BlueEngine_GetDeviceEventsAPI(uint32_t version,uint32_t size){auto*a=BlueGetMaterialSystem();return a?static_cast<const BlueDeviceEventsAPI*>(a->Query("BlueEngine_GetDeviceEventsAPI",version,size)):nullptr;}
BLUE_API const BlueGraphicsAdapterAPI* __cdecl BlueEngine_GetGraphicsAdapterAPI(uint32_t version,uint32_t size){auto*a=BlueGetMaterialSystem();return a?static_cast<const BlueGraphicsAdapterAPI*>(a->Query("BlueEngine_GetGraphicsAdapterAPI",version,size)):nullptr;}
BLUE_API const BlueGraphicsDeviceAPI* __cdecl BlueEngine_GetGraphicsDeviceAPI(uint32_t version,uint32_t size){auto*a=BlueGetMaterialSystem();return a?static_cast<const BlueGraphicsDeviceAPI*>(a->Query("BlueEngine_GetGraphicsDeviceAPI",version,size)):nullptr;}
BLUE_API const BlueMaterialCatalogAPI* __cdecl BlueEngine_GetMaterialCatalogAPI(uint32_t version,uint32_t size){auto*a=BlueGetMaterialSystem();return a?static_cast<const BlueMaterialCatalogAPI*>(a->Query("BlueEngine_GetMaterialCatalogAPI",version,size)):nullptr;}
BLUE_API const BlueRenderContextAPI* __cdecl BlueEngine_GetRenderContextAPI(uint32_t version,uint32_t size){auto*a=BlueGetMaterialSystem();return a?static_cast<const BlueRenderContextAPI*>(a->Query("BlueEngine_GetRenderContextAPI",version,size)):nullptr;}
BLUE_API const BlueScreenNoticeAPI* __cdecl BlueEngine_GetScreenNoticeAPI(uint32_t version,uint32_t size){auto*a=BlueGetMaterialSystem();return a?static_cast<const BlueScreenNoticeAPI*>(a->Query("BlueEngine_GetScreenNoticeAPI",version,size)):nullptr;}
BLUE_API const BlueUICanvasAPI* __cdecl BlueEngine_GetUICanvasAPI(uint32_t version,uint32_t size){auto*a=BlueGetMaterialSystem();return a?static_cast<const BlueUICanvasAPI*>(a->Query("BlueEngine_GetUICanvasAPI",version,size)):nullptr;}
BLUE_API const BlueWorldRenderAPI* __cdecl BlueEngine_GetWorldRenderAPI(uint32_t version,uint32_t size){auto*a=BlueGetMaterialSystem();return a?static_cast<const BlueWorldRenderAPI*>(a->Query("BlueEngine_GetWorldRenderAPI",version,size)):nullptr;}
BLUE_API const BlueModelRenderAPI* __cdecl BlueEngine_GetModelRenderAPI(uint32_t version,uint32_t size){auto*a=BlueGetMaterialSystem();return a?static_cast<const BlueModelRenderAPI*>(a->Query("BlueEngine_GetModelRenderAPI",version,size)):nullptr;}
BLUE_API const BlueModelDecalAPI* __cdecl BlueEngine_GetModelDecalAPI(uint32_t version,uint32_t size){auto*a=BlueGetMaterialSystem();return a?static_cast<const BlueModelDecalAPI*>(a->Query("BlueEngine_GetModelDecalAPI",version,size)):nullptr;}
BLUE_API const BlueWaterRenderAPI* __cdecl BlueEngine_GetWaterRenderAPI(uint32_t version,uint32_t size){auto*a=BlueGetMaterialSystem();return a?static_cast<const BlueWaterRenderAPI*>(a->Query("BlueEngine_GetWaterRenderAPI",version,size)):nullptr;}
void BlueWorldRenderClear(){auto*a=BlueGetMaterialSystem();if(a)a->Reset(1);}
void BlueResetMaterialCatalog(){auto*a=BlueGetMaterialSystem();if(a)a->Reset(2);}
void BlueResetScreenNotices(){auto*a=BlueGetMaterialSystem();if(a)a->Reset(4);}
void BlueResetDebugOverlays(){auto*a=BlueGetMaterialSystem();if(a)a->Reset(8);}
void BlueResetSceneLights(){auto*a=BlueGetMaterialSystem();if(a)a->Reset(16);}
