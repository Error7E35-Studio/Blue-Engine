// Copyright (c) 2026 Error7E35 Studio (Blue Engine contributions).
// See the repository LICENSE.txt for Blue Engine licensing terms.

// 仅转换 SDK 调试图元和返回布局；数据、寿命、绘图均由 Blue Core 管理。
// Translate SDK primitives/return layouts only; Blue Core owns data, lifetime and drawing.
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
#include "BlueWorldServiceBinding.h"
#include "BlueDebugOverlayAPI.h"
#include "Color.h"
#include "cdll_int.h"
#include "engine/ivdebugoverlay.h"
#include "overlaytext.h"
#include "mathlib/vmatrix.h"
#include "icliententitylist.h"
#include "icliententity.h"
#include <algorithm>
#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <vector>
#include <stdexcept>
extern "C" uint32_t __cdecl BlueBridge_RegisterSourceTestInterface(const char *, void *);
void BlueBridge_UnregisterSourceTestInterface(const char *, void *);
IVEngineClient *BlueBridge_GetEngineClient();
namespace
{
const BlueDebugOverlayAPI &API()
{
    return BlueWorldServiceBinding::Acquire<BlueDebugOverlayAPI>("BlueEngine_GetDebugOverlayAPI", 1);
}
void Need(BlueEntityResult r)
{
    if (r != BlueEntityResult::Ok)
        throw std::runtime_error("Native debug overlay operation failed.");
}
uint32_t RGBA(int r, int g, int b, int a)
{
    return uint32_t((std::clamp)(r, 0, 255)) | uint32_t((std::clamp)(g, 0, 255)) << 8 |
           uint32_t((std::clamp)(b, 0, 255)) << 16 | uint32_t((std::clamp)(a, 0, 255)) << 24;
}
BlueDebugVertex Vertex(const Vector &p, uint32_t color)
{
    return {{p.x, -p.y, p.z}, color};
}
std::vector<OverlayText_t> textShadows;
void Text(const Vector &position, bool world, int line, float duration, uint32_t color, const char *format,
          va_list args)
{
    BlueDebugText t{};
    t.size = sizeof(t);
    t.world = world;
    t.position[0] = position.x;
    t.position[1] = world ? -position.y : position.y;
    t.position[2] = position.z;
    t.line = line;
    t.duration = duration;
    t.rgba = color;
    vsnprintf_s(t.text, sizeof(t.text), _TRUNCATE, format, args);
    Need(API().Text(&t));
}
void PlainText(float x, float y, int line, float duration, int r, int g, int b, int a, const char *value)
{
    BlueDebugText t{};
    t.size = sizeof(t);
    t.position[0] = x;
    t.position[1] = y;
    t.line = line;
    t.duration = duration;
    t.rgba = RGBA(r, g, b, a);
    strncpy_s(t.text, value ? value : "", _TRUNCATE);
    Need(API().Text(&t));
}
class Debug final : public IVDebugOverlay
{
  public:
    void AddEntityTextOverlay(int entity, int line, float duration, int r, int g, int b, int a,
                              const char *format, ...) override
    {
        auto module = GetModuleHandleW(L"client.dll");
        auto fn =
            module ? reinterpret_cast<CreateInterfaceFn>(GetProcAddress(module, "CreateInterface")) : nullptr;
        auto *list =
            fn ? static_cast<IClientEntityList *>(fn(VCLIENTENTITYLIST_INTERFACE_VERSION, nullptr)) : nullptr;
        auto *e = list ? list->GetClientEntity(entity) : nullptr;
        if (!e)
            return;
        const Vector position = e->GetAbsOrigin();
        va_list args;
        va_start(args, format);
        Text(position, true, line, duration, RGBA(r, g, b, a), format, args);
        va_end(args);
    }
    void AddBoxOverlay(const Vector &p, const Vector &mins, const Vector &maxs, const QAngle &angle, int r,
                       int g, int b, int a, float duration) override
    {
        AddBoxOverlay2(p, mins, maxs, angle, Color(r, g, b, a), Color(r, g, b, 255), duration);
    }
    void AddBoxOverlay2(const Vector &p, const Vector &mins, const Vector &maxs, const QAngle &angle,
                        const Color &face, const Color &edge, float duration) override
    {
        const float origin[3]{p.x, -p.y, p.z}, angles[3]{angle.x, -angle.y, -angle.z};
        const float lo[3]{mins.x, -maxs.y, mins.z}, hi[3]{maxs.x, -mins.y, maxs.z};
        Need(API().Box(origin, angles, lo, hi, RGBA(face.r(), face.g(), face.b(), face.a()),
                       RGBA(edge.r(), edge.g(), edge.b(), edge.a()), duration));
    }
    void AddTriangleOverlay(const Vector &a, const Vector &b, const Vector &c, int r, int g, int blue,
                            int alpha, bool noDepth, float duration) override
    {
        const auto color = RGBA(r, g, blue, alpha);
        const BlueDebugVertex v[3]{Vertex(a, color), Vertex(b, color), Vertex(c, color)};
        Need(API().Geometry(v, 3, 0, noDepth, duration));
    }
    void AddLineOverlay(const Vector &a, const Vector &b, int r, int g, int blue, bool noDepth,
                        float duration) override
    {
        AddLineOverlayAlpha(a, b, r, g, blue, 255, noDepth, duration);
    }
    void AddLineOverlayAlpha(const Vector &a, const Vector &b, int r, int g, int blue, int alpha,
                             bool noDepth, float duration) override
    {
        const auto color = RGBA(r, g, blue, alpha);
        const BlueDebugVertex v[2]{Vertex(a, color), Vertex(b, color)};
        Need(API().Geometry(v, 2, 1, noDepth, duration));
    }
    void AddTextOverlay(const Vector &p, float duration, const char *format, ...) override
    {
        va_list args;
        va_start(args, format);
        Text(p, true, 0, duration, 0xffffffffu, format, args);
        va_end(args);
    }
    void AddTextOverlay(const Vector &p, int line, float duration, const char *format, ...) override
    {
        va_list args;
        va_start(args, format);
        Text(p, true, line, duration, 0xffffffffu, format, args);
        va_end(args);
    }
    void AddTextOverlayRGB(const Vector &p, int line, float duration, int r, int g, int b, int a,
                           const char *format, ...) override
    {
        va_list args;
        va_start(args, format);
        Text(p, true, line, duration, RGBA(r, g, b, a), format, args);
        va_end(args);
    }
    void AddTextOverlayRGB(const Vector &p, int line, float duration, float r, float g, float b, float a,
                           const char *format, ...) override
    {
        va_list args;
        va_start(args, format);
        Text(p, true, line, duration, RGBA(int(r * 255), int(g * 255), int(b * 255), int(a * 255)), format,
             args);
        va_end(args);
    }
    void AddScreenTextOverlay(float x, float y, float duration, int r, int g, int b, int a,
                              const char *text) override
    {
        PlainText(x, y, 0, duration, r, g, b, a, text);
    }
    void AddScreenTextOverlay2(float x, float y, int line, float duration, int r, int g, int b, int a,
                               const char *text) override
    {
        PlainText(x, y, line, duration, r, g, b, a, text);
    }
    void AddSweptBoxOverlay(const Vector &, const Vector &, const Vector &, const Vector &, const QAngle &,
                            int, int, int, int, float) override
    {
        throw std::runtime_error("Swept debug-box envelope geometry is not implemented.");
    }
    void AddGridOverlay(const Vector &p) override
    {
        for (int i = -8; i <= 8; ++i)
        {
            const float offset = float(i * 16);
            AddLineOverlay(p + Vector(-128, offset, 0), p + Vector(128, offset, 0), 90, 90, 90, false, 0);
            AddLineOverlay(p + Vector(offset, -128, 0), p + Vector(offset, 128, 0), 90, 90, 90, false, 0);
        }
    }
    int ScreenPosition(const Vector &p, Vector &output) override
    {
        auto *engine = BlueBridge_GetEngineClient();
        if (!engine)
            return 1;
        const VMatrix &m = engine->WorldToScreenMatrix();
        const float w = m[3][0] * p.x + m[3][1] * p.y + m[3][2] * p.z + m[3][3];
        if (w <= 0.001f)
            return 1;
        int width = 0, height = 0;
        engine->GetScreenSize(width, height);
        output.Init((1 + (m[0][0] * p.x + m[0][1] * p.y + m[0][2] * p.z + m[0][3]) / w) * width * 0.5f,
                    (1 - (m[1][0] * p.x + m[1][1] * p.y + m[1][2] * p.z + m[1][3]) / w) * height * 0.5f, 0);
        return 0;
    }
    int ScreenPosition(float x, float y, Vector &output) override
    {
        auto *engine = BlueBridge_GetEngineClient();
        if (!engine)
            return 1;
        int w, h;
        engine->GetScreenSize(w, h);
        output.Init(x * w, y * h, 0);
        return 0;
    }
    OverlayText_t *GetFirst() override
    {
        uint32_t count = 0;
        auto r = API().ReadTexts(nullptr, 0, &count);
        if (r != BlueEntityResult::BufferTooSmall)
            Need(r);
        std::vector<BlueDebugText> input(count);
        Need(API().ReadTexts(input.data(), count, &count));
        textShadows.clear();
        textShadows.resize(count);
        for (uint32_t i = 0; i < count; ++i)
        {
            auto &s = input[i];
            auto &d = textShadows[i];
            d.origin.Init(s.position[0], -s.position[1], s.position[2]);
            d.bUseOrigin = s.world != 0;
            d.flXPos = s.position[0];
            d.flYPos = s.position[1];
            d.lineOffset = s.line;
            strncpy_s(d.text, s.text, _TRUNCATE);
            d.r = s.rgba & 255;
            d.g = (s.rgba >> 8) & 255;
            d.b = (s.rgba >> 16) & 255;
            d.a = s.rgba >> 24;
            d.nextOverlayText = i + 1 < count ? &textShadows[i + 1] : nullptr;
        }
        return textShadows.empty() ? nullptr : textShadows.data();
    }
    OverlayText_t *GetNext(OverlayText_t *p) override
    {
        for (auto &t : textShadows)
            if (&t == p)
                return t.nextOverlayText;
        return nullptr;
    }
    void ClearDeadOverlays() override
    {
        Need(API().Clear(0));
    }
    void ClearAllOverlays() override
    {
        Need(API().Clear(1));
        textShadows.clear();
    }
} provider;
} // namespace
bool BlueBridge_InitializeClientDebug()
{
    return BlueBridge_RegisterSourceTestInterface(VDEBUG_OVERLAY_INTERFACE_VERSION, &provider) == 1u;
}
void BlueBridge_ShutdownClientDebug()
{
    BlueBridge_UnregisterSourceTestInterface(VDEBUG_OVERLAY_INTERFACE_VERSION, &provider);
    provider.ClearAllOverlays();
}
