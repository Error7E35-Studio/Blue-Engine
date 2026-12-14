// Copyright (c) 2026 Error7E35 Studio (Blue Engine contributions).
// See the repository LICENSE.txt for Blue Engine licensing terms.

// 这里只转换 Source 的命令、CVar 和材质配置；窗口与 GPU 操作由 Engine 执行。
// Adapt Source commands, CVars and material configuration only; Engine owns window/GPU work.
#ifdef UNICODE
#undef UNICODE
#endif
#ifdef _UNICODE
#undef _UNICODE
#endif
#define COMPILER_MSVC 1
#define COMPILER_MSVC64 1
#define PLATFORM_64BITS 1
#include "SourceVideoSettings.h"
#include "SourceGraphicsPreferences.h"
#include "BlueVideoSettingsAPI.h"
#include "BlueWorldServiceBinding.h"
#include "BlueTier0Binding.h"
#include "tier1/convar.h"
#include "tier1/KeyValues.h"
#include "icvar.h"
#include "materialsystem/materialsystem_config.h"
#include <cerrno>
#include <cstdlib>
#include <cstring>
#include <string>
#include <stdexcept>

ICvar* BlueBridge_GetCvarInterface();
namespace {
using R = BlueEntityResult;
bool configured = false;
uint32_t lastGeneration = 0;
int seenVsync = 1, seenSamples = 0;
const BlueVideoSettingsAPI& Native()
{
    return BlueWorldServiceBinding::Acquire<BlueVideoSettingsAPI>("BlueEngine_GetVideoSettingsAPI", 1);
}
BlueVideoStatus Read()
{
    BlueVideoStatus state{};
    state.size = sizeof(state);
    const auto result = Native().Read(&state);
    if (result != R::Ok) throw std::runtime_error("Native video service is not ready.");
    return state;
}
void Report(const char* text)
{
    BlueTier0Binding::Get().WriteText(BlueTier0LogLevel::Warning, "Video", text);
    if (auto* cvar = BlueBridge_GetCvarInterface()) cvar->ConsolePrintf("[Video] %s\n", text);
}
void Publish(const BlueVideoSettings& settings)
{
    auto* registry = BlueBridge_GetCvarInterface();
    seenVsync = int(settings.vsync);
    seenSamples = settings.samples == 1 ? 0 : int(settings.samples);
    if (!registry) return;
    if (auto* value = registry->FindVar("mat_vsync")) value->SetValue(seenVsync);
    if (auto* value = registry->FindVar("mat_antialias")) value->SetValue(seenSamples);
    if (auto* value = registry->FindVar("mat_aaquality")) value->SetValue(0);
}
bool Integer(const char* text, uint32_t& value)
{
    if (!text || !*text || *text == '-') return false;
    char* end = nullptr;
    errno = 0;
    const auto number = std::strtoul(text, &end, 10);
    if (errno || !end || *end || number > UINT32_MAX) return false;
    value = uint32_t(number);
    return true;
}
}
void BlueBridge_ConfigureVideoSettings(const std::filesystem::path& gameDirectory)
{
    const auto file = gameDirectory / L"cfg" / L"blue_video.cfg";
    const auto result = Native().ConfigureFile(file.c_str());
    if (result != R::Ok) Report("Saved video settings could not be restored; keeping the current mode.");
    auto state = Read();
    Publish(state.pending ? state.requested : state.active);
    lastGeneration = state.generation;
    configured = true;
    BlueBridge_ConfigureGraphicsPreferences(gameDirectory);
}
void BlueBridge_PumpVideoSettings()
{
    if (!configured) return;
    const auto state = Read();
    if (state.generation != lastGeneration)
    {
        lastGeneration = state.generation;
        Publish(state.active);
        if (state.lastResult != R::Ok) Report("Video change failed; the previous configuration was restored.");
    }
    auto* registry = BlueBridge_GetCvarInterface();
    if (!registry) return;
    const auto* vsync = registry->FindVar("mat_vsync");
    const auto* aa = registry->FindVar("mat_antialias");
    const auto* quality = registry->FindVar("mat_aaquality");
    if (!vsync || !aa) return;
    if (vsync->GetInt() == seenVsync && aa->GetInt() == seenSamples && (!quality || quality->GetInt() == 0)) return;
    auto desired = state.pending ? state.requested : state.active;
    desired.vsync = vsync->GetBool() ? 1u : 0u;
    const int samples = aa->GetInt();
    desired.samples = samples == 0 ? 1u : uint32_t(samples);
    // CSAA quality values are not equivalent to regular MSAA.
    // CSAA 质量编号不能冒充普通 MSAA；不支持时明确拒绝并恢复值。
    if ((quality && quality->GetInt() != 0) || Native().Request(&desired) != R::Ok)
    {
        Report("Requested anti-aliasing mode is unsupported by this renderer/GPU.");
        Publish(state.pending ? state.requested : state.active);
        return;
    }
    seenVsync = int(desired.vsync);
    seenSamples = samples;
}
uint32_t BlueBridge_VideoCommand(const CCommand& args, bool trusted)
{
    if (!args.ArgC()) return 0;
    if (!_stricmp(args[0], "mat_setvideomode"))
    {
        uint32_t w, h, windowed, borderless = 0;
        if (!trusted || (args.ArgC() != 4 && args.ArgC() != 5) ||
            !Integer(args[1], w) || !Integer(args[2], h) || !Integer(args[3], windowed) || windowed > 1 ||
            (args.ArgC() == 5 && (!Integer(args[4], borderless) || borderless > 1)))
        {
            Report("Usage: mat_setvideomode <width> <height> <windowed 0|1> [borderless 0|1]");
            return 2;
        }
        const auto state = Read();
        auto desired = state.pending ? state.requested : state.active;
        desired.width = w;
        desired.height = h;
        desired.refresh = 0;
        desired.mode = !windowed ? BlueVideoMode::Fullscreen : borderless ? BlueVideoMode::Borderless : BlueVideoMode::Windowed;
        if (Native().Request(&desired) != R::Ok) { Report("Invalid or unsupported video mode."); return 2; }
        return 1;
    }
    if (!_stricmp(args[0], "mat_savechanges"))
    {
        if (!trusted || args.ArgC() != 1) return 2;
        BlueBridge_PumpVideoSettings();
        if (Native().Save() != R::Ok) { Report("Could not queue video configuration save."); return 2; }
        if (!BlueBridge_CommitGraphicsPreference()) { Report("Could not save the graphics API preference."); return 2; }
        return 1;
    }
    return 0;
}
void BlueBridge_ReadVideoConfig(MaterialSystem_Config_t& config)
{
    const auto state = Read();
    const auto& actual = state.active;
    config.m_VideoMode.m_Width = int(actual.width);
    config.m_VideoMode.m_Height = int(actual.height);
    config.m_VideoMode.m_RefreshRate = int(actual.refresh);
    config.SetFlag(MATSYS_VIDCFG_FLAGS_WINDOWED, actual.mode != BlueVideoMode::Fullscreen);
    config.SetFlag(MATSYS_VIDCFG_FLAGS_NO_WINDOW_BORDER, actual.mode == BlueVideoMode::Borderless);
    config.SetFlag(MATSYS_VIDCFG_FLAGS_NO_WAIT_FOR_VSYNC, !actual.vsync);
    config.m_nAASamples = int(actual.samples);
    config.m_nAAQuality = 0;
}
bool BlueBridge_RequestVideoConfig(const MaterialSystem_Config_t& config)
{
    if (config.m_nAAQuality != 0) return false;
    const auto state = Read();
    auto desired = state.pending ? state.requested : state.active;
    desired.width = uint32_t(config.m_VideoMode.m_Width);
    desired.height = uint32_t(config.m_VideoMode.m_Height);
    desired.refresh = uint32_t(config.m_VideoMode.m_RefreshRate);
    desired.mode = !config.Windowed() ? BlueVideoMode::Fullscreen :
                   config.NoWindowBorder() ? BlueVideoMode::Borderless : BlueVideoMode::Windowed;
    desired.vsync = config.WaitForVSync() ? 1u : 0u;
    desired.samples = config.m_nAASamples <= 1 ? 1u : uint32_t(config.m_nAASamples);
    return Native().Request(&desired) == R::Ok;
}
bool BlueBridge_SupportsVideoSamples(int samples)
{
    if (samples < 0 || samples > 16) return false;
    return (Read().sampleMask & (1u << (samples <= 1 ? 1 : samples))) != 0;
}
uint32_t BlueBridge_VideoGeneration() { return Read().generation; }
bool BlueBridge_RecommendVideoConfig(int dxLevel, KeyValues* output)
{
    if (!output || !Read().ready) return false;
    // 提供真实后端可用的保守基线；这不是硬件支持所有 Source shader 特性的声明。
    // Return a conservative usable baseline, without claiming all Source shader features exist.
    const struct { const char* name; int value; } values[] = {
        {"mat_dxlevel", dxLevel}, {"mat_picmip", 0}, {"mat_forceaniso", 1}, {"mat_trilinear", 0},
        {"mat_antialias", 0}, {"mat_aaquality", 0}, {"mat_vsync", 1}, {"r_rootlod", 0},
        {"r_shadowrendertotexture", 0}, {"r_flashlightdepthtexture", 0}, {"r_waterforceexpensive", 0},
        {"r_waterforcereflectentities", 0}, {"mat_reducefillrate", 0}, {"r_lightmap_bicubic", 0},
        {"mat_colorcorrection", 0}, {"mat_motion_blur_enabled", 0}
    };
    for (const auto& value : values)
        output->SetInt((std::string("ConVar.") + value.name).c_str(), value.value);
    return true;
}
