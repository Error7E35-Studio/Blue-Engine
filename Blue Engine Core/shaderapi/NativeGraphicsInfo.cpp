// Copyright (c) 2026 Error7E35 Studio
// See the repository LICENSE.txt for Blue Engine licensing terms.

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <bx/platform.h> // Define compiler ABI before bgfx's patched DirectX headers.
#include <windows.h>
#include <d3d11.h>
#include <d3d12.h>
#include <dxgi1_4.h>
#include <bgfx/bgfx.h>
#include <bgfx/platform.h>
#include "BlueGraphicsAdapterAPI.h"
#include "BlueGraphicsDeviceAPI.h"
#include "BlueMaterialCatalogAPI.h"
#include <cstring>
#pragma comment(lib,"dxgi.lib")
BlueEntityResult BlueReadRenderDevice(BlueRenderDeviceInfo*);
namespace { using R=BlueEntityResult;
template <class T> struct Com
{
    T *value = nullptr;
    ~Com()
    {
        if (value)
            value->Release();
    }
    T **Address()
    {
        return &value;
    }
    T *operator->() const
    {
        return value;
    }
};
R __cdecl Current(BlueGraphicsAdapterInfo *out)
{
    if (!out || out->size != sizeof(*out))
        return R::InvalidArgument;
    BlueRenderDeviceInfo renderer{};
    renderer.size = sizeof(renderer);
    auto r = BlueReadRenderDevice(&renderer);
    if (r != R::Ok)
        return r;
    *out = {};
    out->size = sizeof(*out);
    if (!renderer.ready)
        return R::NotReady;
    out->available = 1;
    const auto *caps = bgfx::getCaps();
    out->vendor = caps->vendorId;
    out->device = caps->deviceId;
    strncpy_s(out->description, renderer.name, _TRUNCATE);
    const auto *internal = bgfx::getInternalData();
    Com<IDXGIAdapter1> adapter;
    if (bgfx::getRendererType() == bgfx::RendererType::Direct3D12 && internal && internal->context)
    {
        auto *device = static_cast<ID3D12Device *>(internal->context);
        Com<IDXGIFactory4> factory;
        if (SUCCEEDED(CreateDXGIFactory1(IID_PPV_ARGS(factory.Address()))))
            factory->EnumAdapterByLuid(device->GetAdapterLuid(), IID_PPV_ARGS(adapter.Address()));
    }
    else if (bgfx::getRendererType() == bgfx::RendererType::Direct3D11 && internal && internal->context)
    {
        auto *device = static_cast<ID3D11Device *>(internal->context);
        Com<IDXGIDevice> graphics;
        Com<IDXGIAdapter> base;
        if (SUCCEEDED(device->QueryInterface(IID_PPV_ARGS(graphics.Address()))) &&
            SUCCEEDED(graphics->GetAdapter(base.Address())))
            base->QueryInterface(IID_PPV_ARGS(adapter.Address()));
    }
    if (adapter.value)
    {
        DXGI_ADAPTER_DESC1 description{};
        if (FAILED(adapter->GetDesc1(&description)))
            return R::InternalError;
        out->vendor = description.VendorId;
        out->device = description.DeviceId;
        out->subsystem = description.SubSysId;
        out->revision = description.Revision;
        if (!WideCharToMultiByte(CP_UTF8, 0, description.Description, -1, out->description,
                                 sizeof(out->description), nullptr, nullptr))
            return R::InternalError;
        LARGE_INTEGER driver{};
        if (SUCCEEDED(adapter->CheckInterfaceSupport(__uuidof(IDXGIDevice), &driver)))
            out->driverVersion = uint64_t(driver.QuadPart);
    }
    return R::Ok;
}
uint32_t DeviceLevel(ID3D12Device* device)
{
    const D3D_FEATURE_LEVEL requested[]{D3D_FEATURE_LEVEL_12_2, D3D_FEATURE_LEVEL_12_1,
                                      D3D_FEATURE_LEVEL_12_0, D3D_FEATURE_LEVEL_11_1, D3D_FEATURE_LEVEL_11_0};
    D3D12_FEATURE_DATA_FEATURE_LEVELS levels{};
    levels.NumFeatureLevels = UINT(sizeof(requested) / sizeof(requested[0]));
    levels.pFeatureLevelsRequested = requested;
    auto result = device->CheckFeatureSupport(D3D12_FEATURE_FEATURE_LEVELS, &levels, sizeof(levels));
    if (result == E_INVALIDARG)
    {
        // 旧系统可能不识别 12_2 枚举，继续查询它能识别的等级。
        // Older runtimes may not recognize 12_2; retry the recognized levels.
        --levels.NumFeatureLevels;
        ++levels.pFeatureLevelsRequested;
        result = device->CheckFeatureSupport(D3D12_FEATURE_FEATURE_LEVELS, &levels, sizeof(levels));
    }
    return SUCCEEDED(result) ? uint32_t(levels.MaxSupportedFeatureLevel) : 0;
}
BlueEntityResult __cdecl ReadGraphicsDevice(BlueGraphicsDeviceInfo* output)
{
    if (!output || output->size != sizeof(*output)) return BlueEntityResult::InvalidArgument;
    BlueRenderDeviceInfo ready{};
    ready.size = sizeof(ready);
    if (BlueReadRenderDevice(&ready) != BlueEntityResult::Ok || !ready.ready) return BlueEntityResult::NotReady;
    const auto* internal = bgfx::getInternalData();
    if ((!internal || !internal->context) && bgfx::getRendererType() != bgfx::RendererType::OpenGL &&
        bgfx::getRendererType() != bgfx::RendererType::Vulkan) return BlueEntityResult::NotReady;
    BlueGraphicsDeviceInfo actual{};
    actual.size = sizeof(actual);
    if (bgfx::getRendererType() == bgfx::RendererType::Direct3D12)
    {
        actual.backend = 12;
        actual.deviceFeatureLevel = actual.adapterFeatureLevel = DeviceLevel(static_cast<ID3D12Device*>(internal->context));
    }
    else if (bgfx::getRendererType() == bgfx::RendererType::Direct3D11)
    {
        actual.backend = 11;
        auto* device = static_cast<ID3D11Device*>(internal->context);
        actual.deviceFeatureLevel = uint32_t(device->GetFeatureLevel());
        // 只按当前适配器探测最大等级，避免误报另一块 GPU 的能力；结果缓存到进程结束。
        // Probe the active adapter only, avoiding another GPU's capabilities; cache for this process.
        static void* probedDevice = nullptr;
        static uint32_t maximum = 0;
        if (probedDevice != device)
        {
            probedDevice = device;
            maximum = 0;
            Com<IDXGIDevice> graphics;
            Com<IDXGIAdapter> adapter;
            if (SUCCEEDED(device->QueryInterface(IID_PPV_ARGS(graphics.Address()))) &&
                SUCCEEDED(graphics->GetAdapter(adapter.Address())))
            {
                HMODULE module = LoadLibraryExW(L"d3d12.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
                using Create = HRESULT(WINAPI*)(IUnknown*, D3D_FEATURE_LEVEL, REFIID, void**);
                auto create = module ? reinterpret_cast<Create>(GetProcAddress(module, "D3D12CreateDevice")) : nullptr;
                Com<ID3D12Device> probe;
                if (create && SUCCEEDED(create(adapter.value, D3D_FEATURE_LEVEL_11_0, __uuidof(ID3D12Device),
                                               reinterpret_cast<void**>(probe.Address()))))
                    maximum = DeviceLevel(probe.value);
                // Release the COM object before releasing its module reference.
                // 先释放 COM 对象，再释放模块引用。
                if (probe.value) { probe.value->Release(); probe.value = nullptr; }
                if (module) FreeLibrary(module);
            }
        }
        actual.adapterFeatureLevel = maximum;
    }
    else if (bgfx::getRendererType() == bgfx::RendererType::OpenGL) actual.backend = 20;
    else if (bgfx::getRendererType() == bgfx::RendererType::Vulkan) actual.backend = 30;
    else return BlueEntityResult::NotReady;
    *output = actual;
    return BlueEntityResult::Ok;
}

}
BlueEntityResult BlueNativeReadAdapter(BlueGraphicsAdapterInfo*p){return Current(p);}
BlueEntityResult BlueNativeReadGraphicsDevice(BlueGraphicsDeviceInfo*p){return ReadGraphicsDevice(p);}
