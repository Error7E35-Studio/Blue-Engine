// Copyright (c) 2026 Error7E35 Studio (Blue Engine contributions).
// See the repository LICENSE.txt for Blue Engine licensing terms.

// SDK 工具调用转换为 Blue 的通用生命周期通知，工具状态由 Engine 管理。
// Translate SDK tool hooks to generic Blue lifecycle notifications; Engine owns tool state.
#ifdef UNICODE
#undef UNICODE
#endif
#ifdef _UNICODE
#undef _UNICODE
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
#include "../../Blue Engine Core/Engine/BlueLifecycleAPI.h"
#include "BlueWorldServiceBinding.h"
#include "BridgeExport.h"
#include "toolframework/iserverenginetools.h"
#include <memory>
#include <stdexcept>
#include <string>
extern "C" uint32_t __cdecl BlueBridge_RegisterSourceTestInterface(const char *, void *);
void BlueBridge_UnregisterSourceTestInterface(const char *, void *);
namespace
{
const BlueLifecycleAPI &API()
{
    return BlueWorldServiceBinding::Acquire<BlueLifecycleAPI>("BlueEngine_GetLifecycleAPI", 1);
}
void Need(BlueEntityResult result, const char *what)
{
    if (result != BlueEntityResult::Ok)
        throw std::runtime_error(std::string(what) + ": native status=" + std::to_string(uint32_t(result)));
}
class ServerTools final : public IServerEngineTools
{
    uint64_t context = 0;
    std::string document;
    void Emit(BlueLifecycleEvent event)
    {
        Need(API().Emit(context, event), "Dispatch server tool lifecycle");
    }

  public:
    ServerTools()
    {
        Need(API().Create(&context), "Create tool lifecycle context");
    }
    ~ServerTools() override
    {
        API().Destroy(context);
    }
    uint64_t Context() const
    {
        return context;
    }
    void LevelInitPreEntityAllTools() override
    {
        Emit(BlueLifecycleEvent::LevelBegin);
    }
    void LevelInitPostEntityAllTools() override
    {
        Emit(BlueLifecycleEvent::EntitiesReady);
    }
    void LevelShutdownPreEntityAllTools() override
    {
        Emit(BlueLifecycleEvent::LevelStopping);
    }
    void LevelShutdownPostEntityAllTools() override
    {
        Emit(BlueLifecycleEvent::LevelStopped);
    }
    void FrameUpdatePreEntityThinkAllTools() override
    {
        Emit(BlueLifecycleEvent::BeforeThink);
    }
    void FrameUpdatePostEntityThinkAllTools() override
    {
        Emit(BlueLifecycleEvent::AfterThink);
    }
    void PreClientUpdateAllTools() override
    {
        Emit(BlueLifecycleEvent::BeforeClientUpdate);
    }
    void PreSetupVisibilityAllTools() override
    {
        Emit(BlueLifecycleEvent::BeforeVisibility);
    }
    const char *GetEntityData(const char *actual) override
    {
        uint32_t size = 0;
        auto result = API().ReadDocument(context, nullptr, 0, &size);
        if (result == BlueEntityResult::NotReady)
            return actual;
        if (result != BlueEntityResult::BufferTooSmall)
            Need(result, "Read tool document size");
        document.resize(size);
        Need(API().ReadDocument(context, document.data(), size, &size), "Read tool document");
        document.pop_back();
        return document.c_str();
    }
    bool InToolMode() override
    {
        BlueLifecycleStatus status{};
        status.size = sizeof(status);
        Need(API().Read(context, &status), "Read tool state");
        return status.enabled != 0;
    }
};
std::unique_ptr<ServerTools> provider;
} // namespace
bool BlueBridge_InitializeServerTools()
{
    if (provider)
        return true;
    try
    {
        const auto &api = API();
        if (!api.Create || !api.Destroy || !api.Read || !api.Enable || !api.Subscribe || !api.Unsubscribe ||
            !api.Emit || !api.SetDocument || !api.ReadDocument)
            throw std::runtime_error("Lifecycle API is incomplete.");
        auto value = std::make_unique<ServerTools>();
        if (BlueBridge_RegisterSourceTestInterface(VSERVERENGINETOOLS_INTERFACE_VERSION,
                                                   static_cast<IServerEngineTools *>(value.get())) != 1u)
            return false;
        provider = std::move(value);
        return true;
    }
    catch (const std::exception &e)
    {
        BlueTier0Binding::Get().WriteText(BlueTier0LogLevel::Error, "ServerTools", e.what());
        return false;
    }
}
void BlueBridge_ShutdownServerTools()
{
    if (provider)
    {
        BlueBridge_UnregisterSourceTestInterface(VSERVERENGINETOOLS_INTERFACE_VERSION, provider.get());
        provider.reset();
    }
}
// 宿主工具通过 Blue API 订阅；这里不暴露 Source 工具对象。
// Host tools subscribe through the Blue API; no Source tool object is exposed.
extern "C" BLUE_BRIDGE_API uint64_t __cdecl BlueBridge_GetServerToolContext()
{
    return provider ? provider->Context() : 0;
}
