// Copyright (c) 2026 Error7E35 Studio
// See the repository LICENSE.txt for Blue Engine licensing terms.

#include "BlueShaderDeviceAPI.h"
#include "bgfx_p.h"

namespace bgfx { namespace BLUE_DEVICE_NAMESPACE {
    RendererContextI* rendererCreate(const Init&);
    void rendererDestroy();
} }
uint32_t BlueNativeSampleMask();
BlueEntityResult BlueNativeReadAdapter(BlueGraphicsAdapterInfo*);
BlueEntityResult BlueNativeReadGraphicsDevice(BlueGraphicsDeviceInfo*);
#if BLUE_DEVICE_BACKEND == 2
bool BlueDX12Prepare(bgfx::Init&);
void BlueDX12AfterInitialize();
void BlueDX12BeforeShutdown();
void BlueDX12Release();
#endif
namespace
{
uint32_t __cdecl Supported() { return BLUE_DEVICE_SUPPORTED ? 1u : 0u; }
void* __cdecl Create(const void* initialization, uint32_t bytes)
{
    if (!Supported() || !initialization || bytes != sizeof(bgfx::Init)) return nullptr;
    return bgfx::BLUE_DEVICE_NAMESPACE::rendererCreate(*static_cast<const bgfx::Init*>(initialization));
}
void __cdecl Destroy() { if (Supported()) bgfx::BLUE_DEVICE_NAMESPACE::rendererDestroy(); }
uint32_t __cdecl Prepare(void* data,uint32_t bytes){
 if(!Supported()||!data||bytes!=sizeof(bgfx::Init))return 0;
#if BLUE_DEVICE_BACKEND == 2
 return BlueDX12Prepare(*static_cast<bgfx::Init*>(data));
#else
 return 1;
#endif
}
void __cdecl AfterInitialize(){
#if BLUE_DEVICE_BACKEND == 2
 BlueDX12AfterInitialize();
#endif
}
void __cdecl BeforeShutdown(){
#if BLUE_DEVICE_BACKEND == 2
 BlueDX12BeforeShutdown();
#endif
}
void __cdecl Release(){
#if BLUE_DEVICE_BACKEND == 2
 BlueDX12Release();
#endif
}
const BlueShaderDeviceAPI api{sizeof(api), 1, BLUE_DEVICE_BACKEND, BGFX_API_VERSION,
    sizeof(bgfx::Init), Supported, Create, Destroy, Prepare, AfterInitialize, BeforeShutdown, Release, BlueNativeSampleMask, BlueNativeReadAdapter, BlueNativeReadGraphicsDevice};
}
extern "C" __declspec(dllexport) const BlueShaderDeviceAPI* __cdecl
BlueShader_GetAPI(uint32_t version, uint32_t size)
{
    return version == api.version && size == api.size ? &api : nullptr;
}
