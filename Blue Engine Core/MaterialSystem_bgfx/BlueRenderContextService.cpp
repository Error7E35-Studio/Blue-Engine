// Copyright (c) 2026 Error7E35 Studio
// See the repository LICENSE.txt for Blue Engine licensing terms.

#include "BlueRenderContextAPI.h"
#include "BlueMaterialCatalogAPI.h"
#include <bgfx/bgfx.h>
#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <map>
#include <memory>
#include <thread>
#include <vector>
BlueEntityResult BlueReadRenderDevice(BlueRenderDeviceInfo *);
extern "C" const BlueMaterialCatalogAPI* __cdecl BlueEngine_GetMaterialCatalogAPI(uint32_t,uint32_t);
namespace
{
using R = BlueEntityResult;
using Clock = std::chrono::steady_clock;
struct Viewport
{
    int32_t x = 0, y = 0, width = 0, height = 0;
    bool set = false;
};
struct Allocation
{
    std::vector<uint8_t> bytes;
    bool locked = true;
};
struct Context
{
    std::map<uint64_t,bgfx::OcclusionQueryHandle> queries;
    uint64_t nextQuery=1,activeQuery=0;
    ~Context(){for(const auto& q:queries)bgfx::destroy(q.second);}
    BlueRenderContextState state{sizeof(state), 0, 0, 0, 0, 0, 0, 0, 0, 0, {1, 1, 1}, {1, 1, 1},
                                 {0, 0, 0, 255}};
    Viewport viewport;
    std::vector<Viewport> stack;
    std::map<void *, Allocation> allocations;
    size_t bytes = 0;
    Clock::time_point previous = Clock::now();
    bool interpolate = false;
    void Advance()
    {
        const auto now = Clock::now();
        const float f =
            interpolate ? 1.0f - std::exp(-float(std::chrono::duration<double>(now - previous).count())) : 0;
        for (int n = 0; n < 3; ++n)
            state.tone[n] += (state.goalTone[n] - state.tone[n]) * f;
        previous = now;
    }
    void Collect()
    {
        if (state.renderDataReferences)
            return;
        for (auto it = allocations.begin(); it != allocations.end();)
            if (!it->second.locked)
            {
                bytes -= it->second.bytes.size();
                it = allocations.erase(it);
            }
            else
                ++it;
    }
};
const auto owner = std::this_thread::get_id();
std::map<uint64_t, std::unique_ptr<Context>> contexts;
uint64_t next = 1, active = 0;
uint32_t pendingClear = 0;
std::array<uint8_t, 4> clearColor{0, 0, 0, 255};
template <class F> R Use(uint64_t id, F fn)
{
    if (owner != std::this_thread::get_id())
        return R::WrongThread;
    auto it = contexts.find(id);
    if (it == contexts.end())
        return R::InvalidHandle;
    try
    {
        return fn(*it->second);
    }
    catch (...)
    {
        return R::AllocationFailed;
    }
}
R __cdecl Create(uint64_t *out)
{
    if (!out)
        return R::InvalidArgument;
    *out = 0;
    if (owner != std::this_thread::get_id())
        return R::WrongThread;
    if (!next)
        return R::AllocationFailed;
    try
    {
        const auto id = next++;
        contexts.emplace(id, std::make_unique<Context>());
        if (!active)
            active = id;
        *out = id;
        return R::Ok;
    }
    catch (...)
    {
        return R::AllocationFailed;
    }
}
R __cdecl Destroy(uint64_t id)
{
    return Use(id, [&](Context &c) {
        if (c.state.references || c.state.depth || c.state.renderDataReferences)
            return R::NotReady;
        for (const auto &[pointer, data] : c.allocations)
            if (data.locked)
                return R::NotReady;
        contexts.erase(id);
        if (active == id)
            active = contexts.empty() ? 0 : contexts.begin()->first;
        return R::Ok;
    });
}
R __cdecl Reference(uint64_t id, int32_t delta, uint32_t *out)
{
    return Use(id, [&](Context &c) {
        if (!out || delta < -1 || delta > 1 || int64_t(c.state.references) + delta < 0 ||
            int64_t(c.state.references) + delta > INT32_MAX)
            return R::InvalidArgument;
        c.state.references = uint32_t(int64_t(c.state.references) + delta);
        *out = c.state.references;
        return R::Ok;
    });
}
R __cdecl Read(uint64_t id, BlueRenderContextState *out)
{
    return Use(id, [&](Context &c) {
        if (!out || out->size != sizeof(*out))
            return R::InvalidArgument;
        BlueRenderDeviceInfo d{};
        d.size = sizeof(d);
        auto r = BlueReadRenderDevice(&d);
        if (r != R::Ok)
            return r;
        c.Advance();
        *out = c.state;
        out->width = d.width;
        out->height = d.height;
        out->x = c.viewport.x;
        out->y = c.viewport.y;
        out->viewportWidth = c.viewport.set ? c.viewport.width : int32_t(d.width);
        out->viewportHeight = c.viewport.set ? c.viewport.height : int32_t(d.height);
        return R::Ok;
    });
}
R __cdecl Scope(uint64_t id, uint32_t begin)
{
    return Use(id, [&](Context &c) {
        if (begin > 1 || (!begin && !c.state.depth) || (!c.state.references) ||
            (begin && c.state.depth >= 1024))
            return R::InvalidArgument;
        if (begin)
        {
            ++c.state.depth;
            active = id;
        }
        else
            --c.state.depth;
        return R::Ok;
    });
}
R __cdecl SetViewport(uint64_t id, uint32_t op, int32_t x, int32_t y, int32_t width, int32_t height)
{
    return Use(id, [&](Context &c) {
        if (op > 3)
            return R::InvalidArgument;
        if (op == 2)
        {
            if (c.stack.empty())
                return R::InvalidArgument;
            c.viewport = c.stack.back();
            c.stack.pop_back();
            return R::Ok;
        }
        if (op == 3)
        {
            c.viewport = {};
            return R::Ok;
        }
        if (x < 0 || y < 0 || width <= 0 || height <= 0 || int64_t(x) + width > 65535 ||
            int64_t(y) + height > 65535)
            return R::InvalidArgument;
        if (op == 1)
        {
            if (c.stack.size() >= 1024)
                return R::AllocationFailed;
            c.stack.push_back(c.viewport);
        }
        c.viewport = {x, y, width, height, true};
        active = id;
        return R::Ok;
    });
}
R __cdecl Tone(uint64_t id, uint32_t op, const float *values)
{
    return Use(id, [&](Context &c) {
        if (op > 3 || (op != 2 && !values))
            return R::InvalidArgument;
        if (op != 2)
            for (int n = 0; n < 3; ++n)
                if (!std::isfinite(values[n]) || values[n] < 0 || values[n] > 64)
                    return R::InvalidArgument;
        c.Advance();
        if (op == 2)
            c.interpolate = true;
        else
        {
            for (int n = 0; n < 3; ++n)
            {
                c.state.goalTone[n] = values[n];
                if (op != 1)
                    c.state.tone[n] = values[n];
            }
        }
        active = id;
        return R::Ok;
    });
}
R __cdecl SetClearColor(uint64_t id, const uint8_t *bytes)
{
    return Use(id, [&](Context &c) {
        if (!bytes)
            return R::InvalidArgument;
        std::copy_n(bytes, 4, c.state.clear);
        return R::Ok;
    });
}
R __cdecl Clear(uint64_t id, uint32_t flags)
{
    return Use(id, [&](Context &c) {
        if (flags & ~7u)
            return R::InvalidArgument;
        if (c.viewport.set)
            return R::NotReady;
        pendingClear |= flags;
        std::copy_n(c.state.clear, 4, clearColor.begin());
        return R::Ok;
    });
}
R __cdecl Data(uint64_t id, uint32_t bytes, void **out)
{
    return Use(id, [&](Context &c) {
        if (!out || !bytes || bytes > 64 * 1024 * 1024 || c.bytes + bytes > 256 * 1024 * 1024)
            return R::InvalidArgument;
        *out = nullptr;
        Allocation data;
        data.bytes.resize(bytes);
        auto *pointer = data.bytes.data();
        c.allocations.emplace(pointer, std::move(data));
        c.bytes += bytes;
        *out = pointer;
        return R::Ok;
    });
}
R __cdecl UnlockData(uint64_t id, void *pointer)
{
    return Use(id, [&](Context &c) {
        const auto it = c.allocations.find(pointer);
        if (it == c.allocations.end() || !it->second.locked)
            return R::InvalidHandle;
        it->second.locked = false;
        c.Collect();
        return R::Ok;
    });
}
R __cdecl DataReference(uint64_t id, int32_t delta)
{
    return Use(id, [&](Context &c) {
        if ((delta != 1 && delta != -1) || int64_t(c.state.renderDataReferences) + delta < 0 ||
            int64_t(c.state.renderDataReferences) + delta > INT32_MAX)
            return R::InvalidArgument;
        c.state.renderDataReferences = uint32_t(int64_t(c.state.renderDataReferences) + delta);
        c.Collect();
        return R::Ok;
    });
}
R __cdecl IsData(uint64_t id, const void *pointer, uint32_t *out)
{
    return Use(id, [&](Context &c) {
        if (!out)
            return R::InvalidArgument;
        *out = pointer ? 0 : 1;
        const auto address = reinterpret_cast<uintptr_t>(pointer);
        for (const auto &[base, data] : c.allocations)
        {
            const auto first = reinterpret_cast<uintptr_t>(base);
            if (address >= first && address - first < data.bytes.size())
            {
                *out = 1;
                break;
            }
        }
        return R::Ok;
    });
}
R __cdecl Bind(uint64_t id,uint64_t material)
{
    return Use(id,[&](Context& c){
        const auto* catalog=BlueEngine_GetMaterialCatalogAPI(1,sizeof(BlueMaterialCatalogAPI));
        if(!catalog)return R::NotReady;
        if(material){BlueMaterialInfo info{sizeof(info)};const auto status=catalog->Read(material,&info);if(status!=R::Ok)return status;}
        c.state.material=material;
        return R::Ok;
    });
}
R __cdecl Query(uint64_t id,uint32_t operation,uint64_t* token,int32_t* pixels)
{
    return Use(id,[&](Context& c){
        if(!token || operation>5)return R::InvalidArgument;
        if(operation==0)
        {
            *token=0;if(!(bgfx::getCaps()->supported&BGFX_CAPS_OCCLUSION_QUERY))return R::Ok;
            const auto handle=bgfx::createOcclusionQuery();if(!bgfx::isValid(handle))return R::AllocationFailed;
            const auto key=c.nextQuery++;c.queries.emplace(key,handle);*token=key;return R::Ok;
        }
        const auto it=c.queries.find(*token);if(it==c.queries.end())return R::InvalidHandle;
        switch(operation)
        {
        case 1: if(c.activeQuery==*token)return R::NotReady;bgfx::destroy(it->second);c.queries.erase(it);break;
        case 2: if(c.activeQuery)return R::NotReady;c.activeQuery=*token;active=id;break;
        case 3: if(c.activeQuery!=*token)return R::InvalidArgument;c.activeQuery=0;break;
        case 4: if(!pixels)return R::InvalidArgument;
            if(bgfx::getResult(it->second,pixels)==bgfx::OcclusionQueryResult::NoResult)*pixels=-1;break;
        case 5: if(c.activeQuery==*token)return R::NotReady;
            {
                const auto replacement=bgfx::createOcclusionQuery();
                if(!bgfx::isValid(replacement))return R::AllocationFailed;
                bgfx::destroy(it->second);it->second=replacement;
            }
            break;
        }
        return R::Ok;
    });
}
const BlueRenderContextAPI api{sizeof(api), 1,     Create,      Destroy,       Reference,
                               Read,        Scope, SetViewport, Tone,          SetClearColor,
                               Clear,       Data,  UnlockData,  DataReference, IsData, Bind, Query};
} // namespace
void BlueReadRenderTone(float *out)
{
    if (!out)
        return;
    out[0] = out[1] = out[2] = 1;
    const auto it = contexts.find(active);
    if (it != contexts.end())
    {
        it->second->Advance();
        std::copy_n(it->second->state.tone, 3, out);
    }
}
bool BlueTakeRenderClear(uint32_t *flags, uint8_t *color)
{
    if (!flags || !color || !pendingClear)
        return false;
    *flags = pendingClear;
    pendingClear = 0;
    std::copy_n(clearColor.data(), 4, color);
    return true;
}
bool BlueReadRenderViewport(int32_t *x, int32_t *y, int32_t *width, int32_t *height)
{
    const auto it = contexts.find(active);
    if (it == contexts.end() || !it->second->viewport.set || !x || !y || !width || !height)
        return false;
    const auto &v = it->second->viewport;
    *x = v.x;
    *y = v.y;
    *width = v.width;
    *height = v.height;
    return true;
}
extern "C" __declspec(dllexport)
const BlueRenderContextAPI *__cdecl BlueEngine_GetRenderContextAPI(uint32_t version, uint32_t size)
{
    return version == 1 && size == sizeof(api) ? &api : nullptr;
}
bgfx::OcclusionQueryHandle BlueActiveOcclusionQuery()
{
    const auto context=contexts.find(active);
    if(context!=contexts.end())
    {
        const auto query=context->second->queries.find(context->second->activeQuery);
        if(query!=context->second->queries.end())return query->second;
    }
    return BGFX_INVALID_HANDLE;
}
