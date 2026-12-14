// Copyright (c) 2026 Error7E35 Studio
// See the repository LICENSE.txt for Blue Engine licensing terms.

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <filesystem>
#include <cstdio>
#include "bgfx_p.h"
#include "../shaderapi/BlueShaderDeviceAPI.h"

namespace
{
struct DeviceModule
{
    const wchar_t* name;
    uint32_t backend;
    HMODULE module = nullptr;
    const BlueShaderDeviceAPI* api = nullptr;
    bool Load()
    {
        if (!module)
        {
            HMODULE owner = nullptr;
            if (!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS |
                GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                reinterpret_cast<LPCWSTR>(&BlueShaderModuleAnchor), &owner)) return false;
            wchar_t file[32768]{};
            if (!GetModuleFileNameW(owner, file, 32768)) return false;
            const auto path = std::filesystem::path(file).parent_path() / name;
            module = LoadLibraryExW(path.c_str(), nullptr,
                LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR | LOAD_LIBRARY_SEARCH_DEFAULT_DIRS);
            if (!module) { std::fprintf(stderr,"[ShaderAPI] Load %ls failed: %lu\n",path.c_str(),GetLastError()); return false; }
            const auto get = reinterpret_cast<BlueShaderDeviceGetAPIFn>(GetProcAddress(module,"BlueShader_GetAPI"));
            api = get ? get(1, sizeof(BlueShaderDeviceAPI)) : nullptr;
            if (!api || api->backend != backend || api->bgfxVersion != BGFX_API_VERSION ||
                api->initBytes != sizeof(bgfx::Init) || !api->Supported || !api->Create || !api->Destroy || !api->Prepare || !api->AfterInitialize || !api->BeforeShutdown || !api->Release || !api->VideoSampleMask || !api->ReadAdapter || !api->ReadGraphicsDevice || !api->Supported())
            { Unload(); return false; }
            std::printf("[ShaderAPI] loaded %ls backend=%u\n",path.c_str(),backend);
        }
        return true;
    }
    bgfx::RendererContextI* Create(const bgfx::Init& init)
    {
        if(!Load())return nullptr;
        auto* result=static_cast<bgfx::RendererContextI*>(api->Create(&init,sizeof(init)));
        if(!result)Unload();
        return result;
    }
    static void BlueShaderModuleAnchor() {}
    void Unload() { if(api&&api->Release)api->Release(); api = nullptr; if (module) { FreeLibrary(module); module = nullptr; } }
    void Destroy() { if (api) api->Destroy(); Unload(); }
};
DeviceModule dx11{L"shaderdx11.dll",1},dx12{L"shaderdx12.dll",2},
    vkDevice{L"shadervk.dll",3},ogl{L"shaderogl.dll",4},mtlDevice{L"shadermtl.dll",5};
}
namespace bgfx {
#define BLUE_DEVICE_FORWARD(ns, instance) namespace ns { \
    RendererContextI* rendererCreate(const Init& init) { return instance.Create(init); } \
    void rendererDestroy() { instance.Destroy(); } }
BLUE_DEVICE_FORWARD(d3d11,dx11)
BLUE_DEVICE_FORWARD(d3d12,dx12)
BLUE_DEVICE_FORWARD(vk,vkDevice)
BLUE_DEVICE_FORWARD(gl,ogl)
BLUE_DEVICE_FORWARD(mtl,mtlDevice)
#undef BLUE_DEVICE_FORWARD
}

namespace {
DeviceModule* Device(bgfx::RendererType::Enum type){switch(type){
 case bgfx::RendererType::Direct3D11:return &dx11;
 case bgfx::RendererType::Direct3D12:return &dx12;
 case bgfx::RendererType::Vulkan:return &vkDevice;
 case bgfx::RendererType::OpenGL:return &ogl;
 case bgfx::RendererType::Metal:return &mtlDevice;
 default:return nullptr;
}}
}
bool BlueBgfxPrepareDevice(bgfx::Init& init){auto*d=Device(init.type);if(!d)return init.type==bgfx::RendererType::Count;
 if(!d->Load())return false;if(d->api->Prepare(&init,sizeof(init)))return true;d->Unload();return false;}
void BlueBgfxDeviceAfterInitialize(bgfx::RendererType::Enum type){auto*d=Device(type);if(d&&d->api)d->api->AfterInitialize();}
void BlueBgfxDeviceBeforeShutdown(bgfx::RendererType::Enum type){auto*d=Device(type);if(d&&d->api)d->api->BeforeShutdown();}
void BlueBgfxReleasePreparedDevice(bgfx::RendererType::Enum type){auto*d=Device(type);if(d)d->Unload();}
uint32_t BlueBgfxDeviceSampleMask(bgfx::RendererType::Enum type){auto*d=Device(type);return d&&d->api?d->api->VideoSampleMask():1u<<1;}

#include "../Engine/BlueMaterialCatalogAPI.h"
BlueEntityResult BlueReadRenderDevice(BlueRenderDeviceInfo*);
BlueEntityResult BlueBgfxReadAdapter(BlueGraphicsAdapterInfo*p){
 if(!p||p->size!=sizeof(*p))return BlueEntityResult::InvalidArgument;
 BlueRenderDeviceInfo ready{sizeof(ready)};if(BlueReadRenderDevice(&ready)!=BlueEntityResult::Ok)return BlueEntityResult::NotReady;
 auto*d=Device(bgfx::getRendererType());return d&&d->api?d->api->ReadAdapter(p):BlueEntityResult::NotReady;
}
BlueEntityResult BlueBgfxReadGraphicsDevice(BlueGraphicsDeviceInfo*p){
 if(!p||p->size!=sizeof(*p))return BlueEntityResult::InvalidArgument;
 BlueRenderDeviceInfo ready{sizeof(ready)};if(BlueReadRenderDevice(&ready)!=BlueEntityResult::Ok)return BlueEntityResult::NotReady;
 auto*d=Device(bgfx::getRendererType());return d&&d->api?d->api->ReadGraphicsDevice(p):BlueEntityResult::NotReady;
}
