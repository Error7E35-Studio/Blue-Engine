// Copyright (c) 2026 Error7E35 Studio
// See the repository LICENSE.txt for Blue Engine licensing terms.

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <bx/platform.h> // Define compiler ABI before bgfx's patched DirectX headers.
#include <windows.h>
#include <d3d12.h>
#include <d3d12sdklayers.h>
#include <dxgi.h>
#include <filesystem>
#include <iostream>
#include <vector>
#include "bgfx_p.h"
#include "Dx12Diagnostics.h"
#pragma comment(lib,"dxgi.lib")
namespace { void* m_d3d12Module=nullptr;void* m_d3d12Device=nullptr;Dx12Diagnostics g_dx12Diagnostics;
std::filesystem::path GetExecutableDirectory(){wchar_t path[32768]{};return GetModuleFileNameW(nullptr,path,32768)?std::filesystem::path(path).parent_path():std::filesystem::path();}
}
bool BlueDX12Prepare(bgfx::Init& init){
    // GPU 验证会改写 shader 并插入检查，不能随 DX12 的正常启动默认开启。
    // GPU validation instruments shaders and adds checks; normal DX12 startup must not force it on.
    wchar_t validationOption[2]{};
    const bool gpuValidation = GetEnvironmentVariableW(L"BLUE_DX12_GPU_VALIDATION", validationOption,
        DWORD(std::size(validationOption))) == 1 && validationOption[0] == L'1';
#if defined(_DEBUG)
    init.debug = true;
#else
    init.debug = gpuValidation;
#endif

    // 以 12_1 作为创建设备的最低等级，跳过 bgfx 的 12_2 探测。
    // 使用动态加载，避免 D3D11 / Win7 启动依赖 d3d12.dll。
    // Request a native device at minimum feature level 12_1, bypassing the
    // bgfx 12_2 probe. Dynamic loading keeps the D3D11/Win7 path independent.
    if (init.type == bgfx::RendererType::Direct3D12)
    {
        HMODULE module = LoadLibraryExW(L"d3d12.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
        if (!module)
            return false;

        using CreateDeviceFn = HRESULT(WINAPI *)(IUnknown *, D3D_FEATURE_LEVEL, REFIID, void **);
        using GetDebugFn = HRESULT(WINAPI *)(REFIID, void **);
        auto createDevice = reinterpret_cast<CreateDeviceFn>(GetProcAddress(module, "D3D12CreateDevice"));
        auto getDebug = reinterpret_cast<GetDebugFn>(GetProcAddress(module, "D3D12GetDebugInterface"));
        // 必须在 D3D12CreateDevice 之前配置验证和 DRED。
        // Configure validation and DRED before D3D12CreateDevice.
        if (init.debug && getDebug)
        {
            Microsoft::WRL::ComPtr<ID3D12Debug> debug;

            if (SUCCEEDED(getDebug(__uuidof(ID3D12Debug), reinterpret_cast<void **>(debug.GetAddressOf()))))
            {
                debug->EnableDebugLayer();

                Microsoft::WRL::ComPtr<ID3D12Debug1> debug1;

                if (gpuValidation && SUCCEEDED(debug.As(&debug1)))
                {
                    // GPU 验证用于发现描述符、资源状态等执行期错误。
                    // 此选项仅用于诊断，会降低运行速度。
                    // GPU validation detects execution-time descriptor/state errors.
                    // Diagnostic only: this adds significant overhead.
                    debug1->SetEnableGPUBasedValidation(TRUE);
                    debug1->SetEnableSynchronizedCommandQueueValidation(TRUE);
                }
            }

            Microsoft::WRL::ComPtr<ID3D12DeviceRemovedExtendedDataSettings> dredSettings;

            if (SUCCEEDED(getDebug(__uuidof(ID3D12DeviceRemovedExtendedDataSettings),
                                   reinterpret_cast<void **>(dredSettings.GetAddressOf()))))
            {
                dredSettings->SetAutoBreadcrumbsEnablement(D3D12_DRED_ENABLEMENT_FORCED_ON);

                dredSettings->SetPageFaultEnablement(D3D12_DRED_ENABLEMENT_FORCED_ON);
            }
        }

        ID3D12Device *device = nullptr;

        // 采集卡/串流会注册「虚拟显示适配器」，Windows 可能把它当成默认适配器；
        // 在它上面建 DX12 设备等于软件渲染。这里显式挑选真实 GPU。
        // Capture/streaming setups register a virtual display adapter that can be
        // the default adapter; creating a DX12 device on it means software
        // rendering. Pick the real GPU explicitly.
        IDXGIAdapter1 *preferredAdapter = nullptr;
        {
            IDXGIFactory1 *factory = nullptr;

            if (SUCCEEDED(CreateDXGIFactory1(IID_PPV_ARGS(&factory))) && factory)
            {
                size_t bestVideoMemory = 0;

                for (UINT index = 0;; ++index)
                {
                    IDXGIAdapter1 *adapter = nullptr;

                    if (factory->EnumAdapters1(index, &adapter) == DXGI_ERROR_NOT_FOUND)
                        break;

                    DXGI_ADAPTER_DESC1 description{};
                    adapter->GetDesc1(&description);

                    char name[256] = {};
                    WideCharToMultiByte(CP_UTF8, 0, description.Description, -1, name, sizeof(name),
                                        nullptr, nullptr);

                    char line[512] = {};
                    sprintf_s(line,
                              "[DX12] candidate[%u] %s vendor=0x%04X device=0x%04X flags=0x%X "
                              "dedicated=%llu MB\n",
                              index, name, description.VendorId, description.DeviceId,
                              description.Flags,
                              static_cast<unsigned long long>(description.DedicatedVideoMemory /
                                                              (1024ull * 1024ull)));
                    OutputDebugStringA(line);
                    std::cout << line;

                    const bool software =
                        (description.Flags & DXGI_ADAPTER_FLAG_SOFTWARE) != 0;

                    if (!software && description.DedicatedVideoMemory > bestVideoMemory)
                    {
                        if (preferredAdapter)
                            preferredAdapter->Release();

                        preferredAdapter = adapter;
                        bestVideoMemory = description.DedicatedVideoMemory;
                    }
                    else
                    {
                        adapter->Release();
                    }
                }

                factory->Release();
            }
        }

        const HRESULT result = createDevice
                                   ? createDevice(preferredAdapter, D3D_FEATURE_LEVEL_12_1,
                                                  __uuidof(ID3D12Device),
                                                  reinterpret_cast<void **>(&device))
                                   : E_NOINTERFACE;

        if (preferredAdapter)
            preferredAdapter->Release();

        if (FAILED(result))
        {
            char message[128];
            sprintf_s(message, "[DX12] Feature level 12_1 device failed: 0x%08lX\n",
                      static_cast<unsigned long>(result));
            OutputDebugStringA(message);
            FreeLibrary(module);
            return false;
        }

        m_d3d12Module = module;
        m_d3d12Device = device;
        init.platformData.context = device;
        OutputDebugStringA("[DX12] Native device created with minimum feature level 12_1\n");

        // 记录真实适配器：WARP / 基本渲染驱动会让所有 GPU 计时失去意义。
        // Log the real adapter: WARP or the basic render driver makes every GPU
        // timing meaningless.
        {
            Microsoft::WRL::ComPtr<IDXGIDevice> dxgiDevice;
            Microsoft::WRL::ComPtr<IDXGIAdapter> adapter;
            DXGI_ADAPTER_DESC description{};

            if (SUCCEEDED(device->QueryInterface(IID_PPV_ARGS(&dxgiDevice))) &&
                SUCCEEDED(dxgiDevice->GetAdapter(&adapter)) &&
                SUCCEEDED(adapter->GetDesc(&description)))
            {
                char name[256] = {};
                WideCharToMultiByte(CP_UTF8, 0, description.Description, -1, name, sizeof(name),
                                    nullptr, nullptr);

                char line[512] = {};
                sprintf_s(line,
                          "[DX12] adapter=%s vendor=0x%04X device=0x%04X "
                          "dedicatedVideo=%llu MB shared=%llu MB\n",
                          name, description.VendorId, description.DeviceId,
                          static_cast<unsigned long long>(description.DedicatedVideoMemory / (1024ull * 1024ull)),
                          static_cast<unsigned long long>(description.SharedSystemMemory / (1024ull * 1024ull)));
                OutputDebugStringA(line);
                std::cout << line;
            }
        }
    }

return true;}
void BlueDX12AfterInitialize(){
    // bgfx 初始化完成后重新开放诊断消息，并启动独立采集线程。
    // Start collection after bgfx initialization has installed its filters.
    if (m_d3d12Device)
    {
        const auto diagnosticPath = GetExecutableDirectory() / L"logs" / L"dx12_gpu.log";

        if (!g_dx12Diagnostics.Start(static_cast<ID3D12Device *>(m_d3d12Device), diagnosticPath))
        {
            OutputDebugStringA("[DX12] Could not start GPU diagnostic logging\n");
        }
    }

}
void BlueDX12BeforeShutdown(){
 g_dx12Diagnostics.Stop();
 if(m_d3d12Device){auto* device=static_cast<ID3D12Device*>(m_d3d12Device);m_d3d12Device=nullptr;device->Release();}
}
void BlueDX12Release(){BlueDX12BeforeShutdown();if(m_d3d12Module){FreeLibrary(static_cast<HMODULE>(m_d3d12Module));m_d3d12Module=nullptr;}}
