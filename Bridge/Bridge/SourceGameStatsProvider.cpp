// Copyright (c) 2026 Error7E35 Studio (Blue Engine contributions).
// See the repository LICENSE.txt for Blue Engine licensing terms.

#ifdef UNICODE
#undef UNICODE
#endif
#ifdef _UNICODE
#undef _UNICODE
#endif
#define COMPILER_MSVC 1
#define COMPILER_MSVC64 1
#define PLATFORM_64BITS 1
#include "../../Blue Engine Core/Engine/BlueStatsAPI.h"
#include "BlueBridgeServiceAPI.h"
#include "BlueWorldServiceBinding.h"
#include "BridgeExport.h"
#include "ContentSystem.h"
#include "eiface.h"
#include <algorithm>
#include <cassert>
#include <memory>
#include <stdexcept>
#include <type_traits>
extern "C" BLUE_BRIDGE_API uint32_t __cdecl BlueBridge_RegisterSourceTestInterface(const char *, void *);
void BlueBridge_UnregisterSourceTestInterface(const char *, void *);
const ContentSystem *BlueBridge_GetConfiguredServerContent();
namespace
{
const BlueStatsAPI &Stats()
{
    return BlueWorldServiceBinding::Acquire<BlueStatsAPI>("BlueEngine_GetStatsAPI", 1);
}
void Need(BlueEntityResult r, const char *message)
{
    if (r != BlueEntityResult::Ok)
        throw std::runtime_error(std::string(message) + ": Engine status=" + std::to_string(uint32_t(r)));
}
class GameStats final : public IUploadGameStats
{
    BlueStatsContext context = 0;
    BlueStatsStatus State()
    {
        BlueStatsStatus s{};
        s.size = sizeof(s);
        Need(Stats().ReadStatus(context, &s), "Read stats state");
        return s;
    }

  public:
    explicit GameStats(const std::filesystem::path &game)
    {
        auto p = (game / L"stats" / L"blue").generic_u8string();
        std::string root(reinterpret_cast<const char *>(p.data()), p.size());
        Need(Stats().Create(root.c_str(), &context), "Create native stats context");
    }
    ~GameStats()
    {
        if (context)
            Stats().Destroy(context);
    }
    bool UploadGameStats(const char *map, unsigned version, unsigned count, const void *bytes) override
    {
        BlueStatsPacket packet{sizeof(packet), version, count, 0, map ? map : "", bytes};
        uint32_t delivered = 0;
        auto r = Stats().Submit(context, &packet, &delivered);
        if (r != BlueEntityResult::Ok || !delivered)
        {
            BlueTier0Binding::Get().WriteText(
                BlueTier0LogLevel::Warning, "GameStats",
                r == BlueEntityResult::Ok
                    ? "Statistics retained in the native retry queue; no receiver acceptance, returning "
                      "false."
                    : "Statistics disabled, uninitialized or rejected; no upload occurred.");
            return false;
        }
        return true;
    }
    void InitConnection() override
    {
        Need(Stats().Initialize(context), "Initialize stats transport state");
        // 独立引擎不冒充 Valve CSER；默认关闭，只有宿主显式配置接收器后才可能上传。
        // Never impersonate Valve CSER. Host opt-in and a real receiver are required.
        BlueTier0Binding::Get().WriteText(
            BlueTier0LogLevel::Info, "GameStats",
            "Native stats state initialized; tracking disabled by default, no CSER connection fabricated.");
    }
    void UpdateConnection() override
    {
        uint32_t delivered = 0;
        auto r = Stats().Retry(context, &delivered);
        if (r != BlueEntityResult::NotReady)
            Need(r, "Retry statistics delivery");
    }
    bool IsGameStatsLoggingEnabled() override
    {
        return State().enabled != 0;
    }
    void GetPseudoUniqueId(char *out, size_t size) override
    {
        if (!out || !size)
            return;
        out[0] = 0;
        char identity[33]{};
        Need(Stats().Identity(context, identity, sizeof(identity)),
             "Read persistent anonymous local identity");
        size_t n = (std::min)(size_t(16), size - 1);
        memcpy(out, identity, n);
        out[n] = 0;
    }
    bool IsCyberCafeUser() override
    {
        return State().cyberCafe != 0;
    }
    bool IsHDREnabled() override
    {
        return State().hdr != 0;
    }
    BlueStatsContext Context() const
    {
        return context;
    }
};
static_assert(!std::is_abstract_v<GameStats>);
std::unique_ptr<GameStats> provider;
} // namespace
bool BlueBridge_InitializeGameStats()
{
    if (provider)
        return true;
    try
    {
        const auto *content = BlueBridge_GetConfiguredServerContent();
        if (!content)
            return false;
        auto engine = GetModuleHandleW(L"Engine.dll");
        auto query =
            engine ? reinterpret_cast<BlueStatsGetAPIFn>(GetProcAddress(engine, "BlueEngine_GetStatsAPI"))
                   : nullptr;
        if (!query || !query(1, sizeof(BlueStatsAPI)))
            throw std::runtime_error("Rebuild Engine.dll: stats API v1 is missing.");
        auto pending = std::make_unique<GameStats>(content->GetDiscovery().gameDirectory);
        if (!BlueBridge_RegisterSourceTestInterface(INTERFACEVERSION_UPLOADGAMESTATS, pending.get()))
            return false;
        provider = std::move(pending);
        BlueTier0Binding::Get().WriteText(
            BlueTier0LogLevel::Info, "GameStats",
            "ServerUploadGameStats001 registered with explicit native delivery status.");
        return true;
    }
    catch (const std::exception &e)
    {
        BlueTier0Binding::Get().WriteText(BlueTier0LogLevel::Error, "GameStats", e.what());
        return false;
    }
}
void BlueBridge_ShutdownGameStats()
{
    if (provider)
    {
        BlueBridge_UnregisterSourceTestInterface(INTERFACEVERSION_UPLOADGAMESTATS, provider.get());
        provider.reset();
    }
}
// 供经过用户配置的宿主安装自己的原生接收器；不携带任何默认网络目标。
// Host configuration can install its own native receiver; no default network destination.
extern "C" BLUE_BRIDGE_API BlueStatsContext __cdecl BlueBridge_GetStatsContext()
{
    return provider ? provider->Context() : 0;
}
