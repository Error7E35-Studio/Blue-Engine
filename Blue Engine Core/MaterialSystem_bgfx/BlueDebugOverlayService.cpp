// Copyright (c) 2026 Error7E35 Studio
// See the repository LICENSE.txt for Blue Engine licensing terms.

// Core 管理绘图数据、寿命和 bgfx 提交。/ Core owns draw data, lifetime and bgfx submission.
#include "BlueDebugOverlayAPI.h"
#include "BlueDebugOverlayGPU.h"
#include <chrono>
#include <algorithm>
#include <cmath>
#include <cstring>
#include <thread>
#include <vector>
namespace
{
using R = BlueEntityResult;
struct Draw
{
    std::vector<BlueDebugVertex> vertices;
    uint32_t lines, noDepth;
    double expires;
    bool once;
};
struct Text
{
    BlueDebugText value;
    double expires;
    bool once;
};
std::vector<Draw> draws;
std::vector<Text> texts;
uint32_t nextText = 1;
const auto owner = std::this_thread::get_id();
double Now()
{
    return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count();
}
R __cdecl Geometry(const BlueDebugVertex *data, uint32_t count, uint32_t lines, uint32_t noDepth,
                   float seconds)
{
    if (std::this_thread::get_id() != owner)
        return R::WrongThread;
    if (!data || !count || count > 65535 || lines > 1 || noDepth > 1 || count % (lines ? 2 : 3) ||
        !std::isfinite(seconds) || draws.size() >= 4096)
        return R::InvalidArgument;
    for (uint32_t i = 0; i < count; ++i)
        for (float v : data[i].position)
            if (!std::isfinite(v))
                return R::InvalidArgument;
    try
    {
        draws.push_back(
            {{data, data + count}, lines, noDepth, seconds < 0 ? 1e300 : Now() + seconds, seconds == 0});
        return R::Ok;
    }
    catch (...)
    {
        return R::AllocationFailed;
    }
}
R __cdecl AddText(const BlueDebugText *value)
{
    if (std::this_thread::get_id() != owner)
        return R::WrongThread;
    if (!value || value->size != sizeof(*value) || value->world > 1 || !std::isfinite(value->duration) ||
        texts.size() >= 8192 || !nextText || !std::memchr(value->text, 0, sizeof(value->text)))
        return R::InvalidArgument;
    for (float v : value->position)
        if (!std::isfinite(v))
            return R::InvalidArgument;
    try
    {
        auto t = *value;
        t.id = nextText++;
        texts.push_back({t, value->duration < 0 ? 1e300 : Now() + value->duration, value->duration == 0});
        return R::Ok;
    }
    catch (...)
    {
        return R::AllocationFailed;
    }
}
R __cdecl ReadTexts(BlueDebugText *output, uint32_t capacity, uint32_t *count)
{
    if (std::this_thread::get_id() != owner)
        return R::WrongThread;
    if (!count || (!output && capacity))
        return R::InvalidArgument;
    const auto now = Now();
    *count = 0;
    for (auto &t : texts)
        if (t.once || t.expires > now)
            ++*count;
    if (capacity < *count)
        return R::BufferTooSmall;
    uint32_t i = 0;
    for (auto &t : texts)
        if (t.once || t.expires > now)
            output[i++] = t.value;
    return R::Ok;
}
R __cdecl Clear(uint32_t all)
{
    if (std::this_thread::get_id() != owner)
        return R::WrongThread;
    if (all)
    {
        draws.clear();
        texts.clear();
        return R::Ok;
    }
    const auto now = Now();
    std::erase_if(draws, [&](const Draw &d) { return !d.once && d.expires <= now; });
    std::erase_if(texts, [&](const Text &t) { return t.once || t.expires <= now; });
    return R::Ok;
}
R __cdecl Box(const float *origin, const float *angles, const float *mins, const float *maxs, uint32_t face,
              uint32_t edge, float seconds)
{
    if (!origin || !angles || !mins || !maxs)
        return R::InvalidArgument;
    for (int i = 0; i < 3; ++i)
        if (!std::isfinite(origin[i]) || !std::isfinite(angles[i]) || !std::isfinite(mins[i]) ||
            !std::isfinite(maxs[i]) || mins[i] > maxs[i])
            return R::InvalidArgument;
    const float p = angles[0] * 0.01745329252f, y = angles[1] * 0.01745329252f,
                r = angles[2] * 0.01745329252f;
    const float cp = std::cos(p), sp = std::sin(p), cy = std::cos(y), sy = std::sin(y), cr = std::cos(r),
                sr = std::sin(r);
    const float m[9]{cy * cp,
                     cy * sp * sr - sy * cr,
                     cy * sp * cr + sy * sr,
                     sy * cp,
                     sy * sp * sr + cy * cr,
                     sy * sp * cr - cy * sr,
                     -sp,
                     cp * sr,
                     cp * cr};
    BlueDebugVertex corners[8]{};
    for (uint32_t i = 0; i < 8; ++i)
    {
        const float local[3]{i & 1 ? maxs[0] : mins[0], i & 2 ? maxs[1] : mins[1], i & 4 ? maxs[2] : mins[2]};
        for (int k = 0; k < 3; ++k)
            corners[i].position[k] =
                origin[k] + m[k * 3] * local[0] + m[k * 3 + 1] * local[1] + m[k * 3 + 2] * local[2];
    }
    if (edge >> 24)
    {
        BlueDebugVertex lines[24];
        uint32_t n = 0;
        for (uint32_t i = 0; i < 8; ++i)
            for (uint32_t axis = 1; axis <= 4; axis <<= 1)
                if (!(i & axis))
                {
                    lines[n] = corners[i];
                    lines[n++].rgba = edge;
                    lines[n] = corners[i | axis];
                    lines[n++].rgba = edge;
                }
        const auto status = Geometry(lines, n, 1, 0, seconds);
        if (status != R::Ok)
            return status;
    }
    if (face >> 24)
    {
        const uint32_t indices[36]{0, 1, 3, 0, 3, 2, 4, 6, 7, 4, 7, 5, 0, 4, 5, 0, 5, 1,
                                   2, 3, 7, 2, 7, 6, 0, 2, 6, 0, 6, 4, 1, 5, 7, 1, 7, 3};
        BlueDebugVertex triangles[36];
        for (int i = 0; i < 36; ++i)
        {
            triangles[i] = corners[indices[i]];
            triangles[i].rgba = face;
        }
        return Geometry(triangles, 36, 0, 0, seconds);
    }
    return R::Ok;
}
const BlueDebugOverlayAPI api{sizeof(api), 1, Geometry, AddText, ReadTexts, Clear, Box};
} // namespace
extern "C" __declspec(dllexport)
const BlueDebugOverlayAPI *__cdecl BlueEngine_GetDebugOverlayAPI(uint32_t v, uint32_t n)
{
    return v == 1 && n == sizeof(api) ? &api : nullptr;
}
void BlueRenderDebugOverlays(bgfx::ProgramHandle program, const bgfx::VertexLayout &layout)
{
    if (!bgfx::isValid(program))
        return;
    const auto now = Now();
    for (auto &d : draws)
    {
        if (!d.once && d.expires <= now)
            continue;
        const auto n = uint32_t(d.vertices.size());
        if (bgfx::getAvailTransientVertexBuffer(n, layout) < n)
            continue;
        bgfx::TransientVertexBuffer buffer{};
        bgfx::allocTransientVertexBuffer(&buffer, n, layout);
        std::memcpy(buffer.data, d.vertices.data(), n * sizeof(BlueDebugVertex));
        const float identity[16]{1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};
        bgfx::setTransform(identity);
        bgfx::setVertexBuffer(0, &buffer);
        bgfx::setState(BGFX_STATE_WRITE_RGB | BGFX_STATE_WRITE_A | BGFX_STATE_BLEND_ALPHA |
                       (d.lines ? BGFX_STATE_PT_LINES : 0) | (d.noDepth ? 0 : BGFX_STATE_DEPTH_TEST_LESS));
        bgfx::submit(0, program);
    }
    std::erase_if(draws, [&](const Draw &d) { return d.once || d.expires <= now; });
}
void BlueResetDebugOverlays()
{
    draws.clear();
    texts.clear();
}
