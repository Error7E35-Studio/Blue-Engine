// Copyright (c) 2026 Error7E35 Studio
// See the repository LICENSE.txt for Blue Engine licensing terms.

// 工具状态和数据属于原生 Engine；回调协议不包含 SDK 类型。
// Native Engine owns tool state and data; the callback protocol has no SDK types.
#include "BlueClientToolsAPI.h"
#include <cmath>
#include <map>
#include <thread>
extern "C" const BlueLifecycleAPI *__cdecl BlueEngine_GetLifecycleAPI(uint32_t, uint32_t);
namespace
{
using R = BlueEntityResult;
const auto owner = std::this_thread::get_id();
std::map<uint64_t, BlueClientToolState> records;
uint64_t next = 1;
const BlueLifecycleAPI &Lifecycle()
{
    return *BlueEngine_GetLifecycleAPI(1, sizeof(BlueLifecycleAPI));
}
template <class F> R Use(uint64_t id, F fn)
{
    if (owner != std::this_thread::get_id())
        return R::WrongThread;
    auto it = records.find(id);
    if (it == records.end())
        return R::InvalidHandle;
    try
    {
        return fn(it->second);
    }
    catch (...)
    {
        return R::AllocationFailed;
    }
}
R __cdecl Create(uint64_t *output)
{
    if (!output)
        return R::InvalidArgument;
    *output = 0;
    if (owner != std::this_thread::get_id())
        return R::WrongThread;
    if (!next)
        return R::AllocationFailed;
    BlueClientToolState s{};
    s.size = sizeof(s);
    s.fov = 90;
    auto r = Lifecycle().Create(&s.lifecycle);
    if (r != R::Ok)
        return r;
    try
    {
        const auto id = next++;
        records.emplace(id, s);
        *output = id;
        return R::Ok;
    }
    catch (...)
    {
        Lifecycle().Destroy(s.lifecycle);
        return R::AllocationFailed;
    }
}
R __cdecl Destroy(uint64_t id)
{
    return Use(id, [&](BlueClientToolState &s) {
        const auto r = Lifecycle().Destroy(s.lifecycle);
        if (r == R::Ok)
            records.erase(id);
        return r;
    });
}
R __cdecl Read(uint64_t id, BlueClientToolState *out)
{
    return Use(id, [&](BlueClientToolState &s) {
        if (!out || out->size != sizeof(*out))
            return R::InvalidArgument;
        *out = s;
        return R::Ok;
    });
}
R __cdecl Configure(uint64_t id, const BlueClientToolState *value)
{
    return Use(id, [&](BlueClientToolState &s) {
        if (!value || value->size != sizeof(*value) || value->options & ~15u || value->underwater > 1)
            return R::InvalidArgument;
        if ((value->options & BlueToolViewport) &&
            (value->x < 0 || value->y < 0 || value->width <= 0 || value->height <= 0 ||
             int64_t(value->x) + value->width > 65535 || int64_t(value->y) + value->height > 65535))
            return R::InvalidArgument;
        for (const auto *array : {value->origin, value->angles, value->audioOrigin, value->audioAngles})
            for (int n = 0; n < 3; ++n)
                if (!std::isfinite(array[n]))
                    return R::InvalidArgument;
        if (!std::isfinite(value->fov) || value->fov <= 0 || value->fov >= 180)
            return R::InvalidArgument;
        BlueLifecycleStatus status{};
        status.size = sizeof(status);
        auto r = Lifecycle().Read(s.lifecycle, &status);
        if (r != R::Ok)
            return r;
        // Enable 会在回调中返回 Busy，借此避免通知过程中替换工具配置。
        // Enable returns Busy during callbacks, preventing replacement of an active tool configuration.
        r = Lifecycle().Enable(s.lifecycle, status.enabled);
        if (r != R::Ok)
            return r;
        const auto channel = s.lifecycle, entity = s.entity;
        const auto paint = s.paintMode;
        s = *value;
        s.lifecycle = channel;
        s.entity = entity;
        s.paintMode = paint;
        return R::Ok;
    });
}
R __cdecl Message(uint64_t id, uint64_t entity, const char *text)
{
    return Use(id, [&](BlueClientToolState &s) {
        const auto r = Lifecycle().SetDocument(s.lifecycle, text);
        if (r == R::Ok)
            s.entity = entity;
        return r;
    });
}
R __cdecl PaintMode(uint64_t id, uint32_t mode)
{
    return Use(id, [&](BlueClientToolState &s) {
        s.paintMode = mode;
        return R::Ok;
    });
}
const BlueClientToolsAPI api{sizeof(api), 1, Create, Destroy, Read, Configure, Message, PaintMode};
} // namespace
extern "C" __declspec(dllexport)
const BlueClientToolsAPI *__cdecl BlueEngine_GetClientToolsAPI(uint32_t version, uint32_t size)
{
    return version == 1 && size == sizeof(api) ? &api : nullptr;
}
