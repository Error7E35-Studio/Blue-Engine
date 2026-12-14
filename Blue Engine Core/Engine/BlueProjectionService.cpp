// Copyright (c) 2026 Error7E35 Studio
// See the repository LICENSE.txt for Blue Engine licensing terms.

#include "BlueProjectionAPI.h"
#include "BlueMaterialCatalogAPI.h"
#include <cmath>
#include <map>
#include <thread>
extern "C" const BlueMaterialCatalogAPI *__cdecl BlueEngine_GetMaterialCatalogAPI(uint32_t, uint32_t);
// Core 保有资源及材质引用；未实现的 GPU 投影不宣称可用。
// Core owns resources/material references; unsupported GPU projection is never advertised as available.
namespace
{
using R = BlueEntityResult;
std::map<uint32_t, BlueProjection> records;
uint32_t nextId = 1;
const auto owner = std::this_thread::get_id();
const BlueMaterialCatalogAPI &Materials()
{
    return *BlueEngine_GetMaterialCatalogAPI(1, sizeof(BlueMaterialCatalogAPI));
}
bool Valid(const BlueProjection *p)
{
    if (!p || p->size != sizeof(*p) || p->kind > 1 || p->cache > 1 || p->enabled > 1 || p->bias > 255 ||
        p->planeCount > 6)
        return false;
    for (float v : p->matrix)
        if (!std::isfinite(v))
            return false;
    for (float v : p->uv)
        if (!std::isfinite(v))
            return false;
    for (float v : p->planes)
        if (!std::isfinite(v))
            return false;
    return std::isfinite(p->falloffOffset) && std::isfinite(p->maximumDistance) &&
           std::isfinite(p->falloffAmount);
}
R Reference(uint64_t id, int delta)
{
    return id ? Materials().Reference(id, delta) : R::Ok;
}
R __cdecl Create(const BlueProjection *p, uint32_t *output)
{
    if (owner != std::this_thread::get_id())
        return R::WrongThread;
    if (!Valid(p) || !output || nextId >= 65535)
        return R::InvalidArgument;
    auto r = Reference(p->receiverMaterial, 1);
    if (r != R::Ok)
        return r;
    r = Reference(p->casterMaterial, 1);
    if (r != R::Ok)
    {
        Reference(p->receiverMaterial, -1);
        return r;
    }
    try
    {
        auto value = *p;
        value.id = nextId++;
        records.emplace(value.id, value);
        *output = value.id;
        return R::Ok;
    }
    catch (...)
    {
        Reference(p->receiverMaterial, -1);
        Reference(p->casterMaterial, -1);
        return R::AllocationFailed;
    }
}
R __cdecl Destroy(uint32_t id)
{
    if (owner != std::this_thread::get_id())
        return R::WrongThread;
    auto it = records.find(id);
    if (it == records.end())
        return R::InvalidHandle;
    Reference(it->second.receiverMaterial, -1);
    Reference(it->second.casterMaterial, -1);
    records.erase(it);
    return R::Ok;
}
R __cdecl Read(uint32_t id, BlueProjection *output)
{
    if (owner != std::this_thread::get_id())
        return R::WrongThread;
    if (!output || output->size != sizeof(*output))
        return R::InvalidArgument;
    auto it = records.find(id);
    if (it == records.end())
        return R::InvalidHandle;
    *output = it->second;
    return R::Ok;
}
R __cdecl Write(const BlueProjection *value)
{
    if (owner != std::this_thread::get_id())
        return R::WrongThread;
    if (!Valid(value))
        return R::InvalidArgument;
    auto it = records.find(value->id);
    if (it == records.end())
        return R::InvalidHandle;
    auto r = Reference(value->receiverMaterial, 1);
    if (r != R::Ok)
        return r;
    r = Reference(value->casterMaterial, 1);
    if (r != R::Ok)
    {
        Reference(value->receiverMaterial, -1);
        return r;
    }
    const auto previous = it->second;
    it->second = *value;
    Reference(previous.receiverMaterial, -1);
    Reference(previous.casterMaterial, -1);
    return R::Ok;
}
uint32_t __cdecl SupportsDepth()
{
    return 0;
}
const BlueProjectionAPI api{sizeof(api), 1, Create, Destroy, Read, Write, SupportsDepth};
} // namespace
extern "C" __declspec(dllexport)
const BlueProjectionAPI *__cdecl BlueEngine_GetProjectionAPI(uint32_t v, uint32_t n)
{
    return v == 1 && n == sizeof(api) ? &api : nullptr;
}
