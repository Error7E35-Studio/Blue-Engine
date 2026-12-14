// Copyright (c) 2026 Error7E35 Studio (Blue Engine contributions).
// See the repository LICENSE.txt for Blue Engine licensing terms.

// 工具 SDK 回调封装仅存在于 Bridge，数据和通知通道属于 Engine。
// Tool SDK wrappers exist only in Bridge; Engine owns data and notification channels.
#ifdef UNICODE
#undef UNICODE
#endif
#ifdef _UNICODE
#undef _UNICODE
#endif
#define COMPILER_MSVC 1
#define COMPILER_MSVC64 1
#define PLATFORM_64BITS 1
#include <cassert>
#include "BlueClientToolsAPI.h"
#include "BridgeExport.h"
#include "BlueWorldServiceBinding.h"
#include "cdll_int.h"
#include "toolframework/iclientenginetools.h"
#include "tier1/KeyValues.h"
#include "tier1/utlbuffer.h"
#include <memory>
#include <stdexcept>
#include <type_traits>
extern "C" uint32_t __cdecl BlueBridge_RegisterSourceTestInterface(const char *, void *);
void BlueBridge_UnregisterSourceTestInterface(const char *, void *);
namespace
{
const BlueClientToolsAPI &Tools()
{
    return BlueWorldServiceBinding::Acquire<BlueClientToolsAPI>("BlueEngine_GetClientToolsAPI", 1);
}
const BlueLifecycleAPI &Lifecycle()
{
    return BlueWorldServiceBinding::Acquire<BlueLifecycleAPI>("BlueEngine_GetLifecycleAPI", 1);
}
void Need(BlueEntityResult r)
{
    if (r != BlueEntityResult::Ok)
        throw std::runtime_error("Native client-tool operation failed.");
}
class ClientTools final : public IClientEngineTools
{
    uint64_t id = 0;
    BlueClientToolState State()
    {
        BlueClientToolState s{};
        s.size = sizeof(s);
        Need(Tools().Read(id, &s));
        return s;
    }
    bool Active()
    {
        BlueLifecycleStatus status{};
        status.size = sizeof(status);
        Need(Lifecycle().Read(State().lifecycle, &status));
        return status.enabled != 0;
    }
    void Emit(BlueLifecycleEvent event)
    {
        Need(Lifecycle().Emit(State().lifecycle, event));
    }

  public:
    uint64_t NativeContext() const { return id; }
    ClientTools()
    {
        Need(Tools().Create(&id));
    }
    ~ClientTools() override
    {
        Tools().Destroy(id);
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
    void PreRenderAllTools() override
    {
        Emit(BlueLifecycleEvent::BeforeRender);
    }
    void PostRenderAllTools() override
    {
        Emit(BlueLifecycleEvent::AfterRender);
    }
    void PostToolMessage(HTOOLHANDLE entity, KeyValues *message) override
    {
        if (!message)
            return;
        CUtlBuffer bytes(0, 0, CUtlBuffer::TEXT_BUFFER);
        message->RecursiveSaveToFile(bytes, 0);
        bytes.PutChar(0);
        Need(Tools().Message(id, uint64_t(entity), static_cast<const char *>(bytes.Base())));
        Emit(BlueLifecycleEvent::ToolMessage);
    }
    void AdjustEngineViewport(int &x, int &y, int &width, int &height) override
    {
        const auto s = State();
        if (Active() && (s.options & BlueToolViewport))
        {
            x = s.x;
            y = s.y;
            width = s.width;
            height = s.height;
        }
    }
    bool SetupEngineView(Vector &origin, QAngle &angles, float &fov) override
    {
        const auto s = State();
        if (!Active() || !(s.options & BlueToolCamera))
            return false;
        origin.Init(s.origin[0], -s.origin[1], s.origin[2]);
        angles.Init(s.angles[0], -s.angles[1], -s.angles[2]);
        fov = s.fov;
        return true;
    }
    bool SetupAudioState(AudioState_t &audio) override
    {
        const auto s = State();
        if (!Active() || !(s.options & BlueToolAudio))
            return false;
        audio.m_Origin.Init(s.audioOrigin[0], -s.audioOrigin[1], s.audioOrigin[2]);
        audio.m_Angles.Init(s.audioAngles[0], -s.audioAngles[1], -s.audioAngles[2]);
        audio.m_bIsUnderwater = s.underwater != 0;
        return true;
    }
    void VGui_PreRenderAllTools(int mode) override
    {
        Need(Tools().PaintMode(id, uint32_t(mode)));
        Emit(BlueLifecycleEvent::BeforeUI);
    }
    void VGui_PostRenderAllTools(int mode) override
    {
        Need(Tools().PaintMode(id, uint32_t(mode)));
        Emit(BlueLifecycleEvent::AfterUI);
    }
    bool IsThirdPersonCamera() override
    {
        return Active() && (State().options & BlueToolThirdPerson) != 0;
    }
    bool InToolMode() override
    {
        return Active();
    }
};
static_assert(!std::is_abstract_v<ClientTools>);
std::unique_ptr<ClientTools> provider;
} // namespace
bool BlueBridge_InitializeClientTools()
{
    if (provider)
        return true;
    try
    {
        auto value = std::make_unique<ClientTools>();
        if (BlueBridge_RegisterSourceTestInterface(VCLIENTENGINETOOLS_INTERFACE_VERSION, value.get()) != 1)
            return false;
        provider = std::move(value);
        return true;
    }
    catch (const std::exception &e)
    {
        BlueTier0Binding::Get().WriteText(BlueTier0LogLevel::Error, "ClientTools", e.what());
        return false;
    }
}
void BlueBridge_ShutdownClientTools()
{
    if (provider)
    {
        BlueBridge_UnregisterSourceTestInterface(VCLIENTENGINETOOLS_INTERFACE_VERSION, provider.get());
        provider.reset();
    }
}
// 宿主取得的仍是 Blue 句柄；通过 BlueClientToolsAPI::Read 获取生命周期通道。
// Hosts receive a Blue handle; BlueClientToolsAPI::Read returns its lifecycle channel.
extern "C" BLUE_BRIDGE_API uint64_t __cdecl BlueBridge_GetClientToolContext()
{
    return provider ? provider->NativeContext() : 0;
}
