// Copyright (c) 2026 Error7E35 Studio
// See the repository LICENSE.txt for Blue Engine licensing terms.

#define WIN32_LEAN_AND_MEAN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <cstring>
#include <bgfx/bgfx.h>
#include "BlueMaterialSystemAPI.h"
#include "BgfxRenderer.h"
#include "BspMesh.h"
#include "BlueEngineAPI.h"
#include "BlueWorldRenderInternal.h"
#include "BlueWorldServicesInternal.h"
#include "BlueSceneLightingInternal.h"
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
extern "C" const BlueClientSceneAPI* __cdecl BlueEngine_GetClientSceneAPI(uint32_t,uint32_t);
extern "C" const BlueFrustumAPI* __cdecl BlueEngine_GetFrustumAPI(uint32_t,uint32_t);
extern "C" const BlueDebugOverlayAPI* __cdecl BlueEngine_GetDebugOverlayAPI(uint32_t,uint32_t);
extern "C" const BlueDeviceEventsAPI* __cdecl BlueEngine_GetDeviceEventsAPI(uint32_t,uint32_t);
extern "C" const BlueGraphicsAdapterAPI* __cdecl BlueEngine_GetGraphicsAdapterAPI(uint32_t,uint32_t);
extern "C" const BlueGraphicsDeviceAPI* __cdecl BlueEngine_GetGraphicsDeviceAPI(uint32_t,uint32_t);
extern "C" const BlueMaterialCatalogAPI* __cdecl BlueEngine_GetMaterialCatalogAPI(uint32_t,uint32_t);
extern "C" const BlueRenderContextAPI* __cdecl BlueEngine_GetRenderContextAPI(uint32_t,uint32_t);
extern "C" const BlueScreenNoticeAPI* __cdecl BlueEngine_GetScreenNoticeAPI(uint32_t,uint32_t);
extern "C" const BlueUICanvasAPI* __cdecl BlueEngine_GetUICanvasAPI(uint32_t,uint32_t);
extern "C" const BlueWorldRenderAPI* __cdecl BlueEngine_GetWorldRenderAPI(uint32_t,uint32_t);
extern "C" const BlueModelRenderAPI* __cdecl BlueEngine_GetModelRenderAPI(uint32_t,uint32_t);
extern "C" const BlueModelDecalAPI* __cdecl BlueEngine_GetModelDecalAPI(uint32_t,uint32_t);
extern "C" const BlueWaterRenderAPI* __cdecl BlueEngine_GetWaterRenderAPI(uint32_t,uint32_t);
void BlueResetMaterialCatalog();
void BlueResetDebugOverlays();
namespace { BgfxRenderer renderer; void* window=nullptr; bool initialized=false;
BlueMaterialSystemHost host{};
uint32_t __cdecl Configure(const BlueMaterialSystemHost* input) {
 if(!input||input->size!=sizeof(*input)||input->version!=1)return 0;host=*input;return 1;
}
uint32_t __cdecl Initialize(uint32_t backend,void* native,uint32_t w,uint32_t h) {
 if(backend>5||!native||!w||!h)return 0;if(initialized)renderer.Shutdown();initialized=false;renderer=BgfxRenderer{};window=native;
 initialized=true;initialized=renderer.Init(static_cast<RenderAPI>(backend),native,w,h);return initialized;
}
void __cdecl Shutdown(){renderer.Shutdown();initialized=false;window=nullptr;}
void __cdecl Resize(uint32_t w,uint32_t h){renderer.Resize(w,h);}
uint32_t __cdecl Samples(){return renderer.VideoSampleMask();}
uint32_t __cdecl Settings(uint32_t w,uint32_t h,uint32_t v,uint32_t s){return renderer.ApplyVideoSettings(w,h,v,s);}
void __cdecl Begin(){renderer.BeginFrame();}
void __cdecl Camera(const float*v,const float*p){renderer.SetCameraMatrices(v,p);}
void __cdecl Debug(){renderer.DrawDebugWorld();}
void __cdecl Mesh(const BlueMaterialMesh* mesh){if(mesh&&mesh->size==sizeof(*mesh))renderer.DrawMesh(static_cast<const BspMeshVertex*>(mesh->vertices),mesh->vertexCount,mesh->indices,mesh->indexCount);}
void __cdecl End(){renderer.EndFrame();}
const void* __cdecl Query(const char* name,uint32_t version,uint32_t size){if(!name)return nullptr;
    if (std::strcmp(name,"BlueEngine_GetClientSceneAPI") == 0) return BlueEngine_GetClientSceneAPI(version,size);
    if (std::strcmp(name,"BlueEngine_GetFrustumAPI") == 0) return BlueEngine_GetFrustumAPI(version,size);
    if (std::strcmp(name,"BlueEngine_GetDebugOverlayAPI") == 0) return BlueEngine_GetDebugOverlayAPI(version,size);
    if (std::strcmp(name,"BlueEngine_GetDeviceEventsAPI") == 0) return BlueEngine_GetDeviceEventsAPI(version,size);
    if (std::strcmp(name,"BlueEngine_GetGraphicsAdapterAPI") == 0) return BlueEngine_GetGraphicsAdapterAPI(version,size);
    if (std::strcmp(name,"BlueEngine_GetGraphicsDeviceAPI") == 0) return BlueEngine_GetGraphicsDeviceAPI(version,size);
    if (std::strcmp(name,"BlueEngine_GetMaterialCatalogAPI") == 0) return BlueEngine_GetMaterialCatalogAPI(version,size);
    if (std::strcmp(name,"BlueEngine_GetRenderContextAPI") == 0) return BlueEngine_GetRenderContextAPI(version,size);
    if (std::strcmp(name,"BlueEngine_GetScreenNoticeAPI") == 0) return BlueEngine_GetScreenNoticeAPI(version,size);
    if (std::strcmp(name,"BlueEngine_GetUICanvasAPI") == 0) return BlueEngine_GetUICanvasAPI(version,size);
    if (std::strcmp(name,"BlueEngine_GetWorldRenderAPI") == 0) return BlueEngine_GetWorldRenderAPI(version,size);
    if (std::strcmp(name,"BlueEngine_GetModelRenderAPI") == 0) return BlueEngine_GetModelRenderAPI(version,size);
    if (std::strcmp(name,"BlueEngine_GetModelDecalAPI") == 0) return BlueEngine_GetModelDecalAPI(version,size);
    if (std::strcmp(name,"BlueEngine_GetWaterRenderAPI") == 0) return BlueEngine_GetWaterRenderAPI(version,size);
 return nullptr;
}
void __cdecl Reset(uint32_t flags){
 if(flags&1)BlueWorldRenderClear();if(flags&2)BlueResetMaterialCatalog();if(flags&4)BlueResetScreenNotices();
 if(flags&8)BlueResetDebugOverlays();if(flags&16)BlueResetSceneLights();
}
}
void* BlueGetInputHostWindow(){return window;}
bool BlueClientIsLoading(){return host.IsLoading&&host.IsLoading()!=0;}
BlueEntityResult BlueReadRenderDevice(BlueRenderDeviceInfo *output)
{
    if (!output || output->size != sizeof(*output))
        return BlueEntityResult::InvalidArgument;
    *output = {};
    output->size = sizeof(*output);
    // 请求退出不等于设备已销毁；Client LevelShutdown 仍会查询真实设备能力。
    // A quit request does not destroy the device; client LevelShutdown still queries capabilities.
    if (!initialized)
        return BlueEntityResult::NotReady;
    const auto *caps = bgfx::getCaps();
    if (!caps)
        return BlueEntityResult::NotReady;
    RECT bounds{};
    if (!GetClientRect(static_cast<HWND>(window), &bounds))
        return BlueEntityResult::NotReady;
    output->ready = 1;
    output->width = uint32_t(bounds.right - bounds.left);
    output->height = uint32_t(bounds.bottom - bounds.top);
    switch (caps->rendererType)
    {
    case bgfx::RendererType::Direct3D11:
        output->backend = BLUE_RENDER_D3D11;
        break;
    case bgfx::RendererType::Direct3D12:
        output->backend = BLUE_RENDER_D3D12;
        break;
    case bgfx::RendererType::Vulkan:
        output->backend = BLUE_RENDER_VULKAN;
        break;
    case bgfx::RendererType::OpenGL:
    case bgfx::RendererType::OpenGLES:
        output->backend = BLUE_RENDER_OPENGL;
        break;
    case bgfx::RendererType::Metal:
        output->backend = BLUE_RENDER_METAL;
        break;
    default:
        output->backend = BLUE_RENDER_AUTO;
        break;
    }
    output->textureLimit = caps->limits.maxTextureSize;
    output->samplerLimit = caps->limits.maxTextureSamplers;
    output->colorAttachments = caps->limits.maxFBAttachments;
    output->vertexStreams = caps->limits.maxVertexStreams;
    output->homogeneousDepth = caps->homogeneousDepth;
    output->texture3D = !!(caps->supported & BGFX_CAPS_TEXTURE_3D);
    output->textureBlit = !!(caps->supported & BGFX_CAPS_TEXTURE_BLIT);
    output->textureReadback = !!(caps->supported & BGFX_CAPS_TEXTURE_READ_BACK);
    output->bc1 = !!(caps->formats[bgfx::TextureFormat::BC1] & BGFX_CAPS_FORMAT_TEXTURE_2D);
    output->bc3 = !!(caps->formats[bgfx::TextureFormat::BC3] & BGFX_CAPS_FORMAT_TEXTURE_2D);
    output->bc5 = !!(caps->formats[bgfx::TextureFormat::BC5] & BGFX_CAPS_FORMAT_TEXTURE_2D);
    output->srgb = !!(caps->formats[bgfx::TextureFormat::RGBA8] & BGFX_CAPS_FORMAT_TEXTURE_2D_SRGB);
    output->depthTexture = !!(caps->formats[bgfx::TextureFormat::D24S8] & BGFX_CAPS_FORMAT_TEXTURE_2D);
    output->vertexTexture = 0; // 当前没有开放顶点采样路径。 / No exposed vertex-sampling path yet.
    // BGFX 没有公开当前设备的最大各向异性；0 表示未获知，而非编造上限。
    // BGFX exposes no maximum anisotropy query; zero explicitly means unknown.
    output->maxAnisotropy = 0;
    strncpy_s(output->name, bgfx::getRendererName(caps->rendererType), _TRUNCATE);
    return BlueEntityResult::Ok;
}

namespace { const BlueMaterialSystemAPI api{sizeof(api),1,Configure,Initialize,Shutdown,Resize,Samples,Settings,Begin,Camera,Debug,Mesh,End,BlueReadRenderDevice,Query,Reset}; }
extern "C" __declspec(dllexport) const BlueMaterialSystemAPI* __cdecl BlueMaterialSystem_GetAPI(uint32_t v,uint32_t n){return v==1&&n==sizeof(api)?&api:nullptr;}
