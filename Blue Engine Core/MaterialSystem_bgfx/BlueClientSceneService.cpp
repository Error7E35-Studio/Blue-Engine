// Copyright (c) 2026 Error7E35 Studio
// See the repository LICENSE.txt for Blue Engine licensing terms.

// 原生场景状态与实例句柄。/ Native scene state and instance handles.
#include "BlueClientSceneAPI.h"
#include "BlueFrustumAPI.h"
#include "BlueSceneLightingInternal.h"
#include <algorithm>
#include <cmath>
#include <set>
#include <thread>
#include <array>
#include <cstring>
#include <vector>
namespace
{
using R = BlueEntityResult;
BlueClientSceneState state{sizeof(state), 0, 0, 0, 1, {1, 1, 1}};
std::set<uint32_t> instances;
uint32_t nextId = 1;
std::array<BlueClientLight, 64> lights{};
float lightTime = 0;
const auto owner = std::this_thread::get_id();
std::vector<uint8_t> areaMask,portalMask;
R Check()
{
    return std::this_thread::get_id() == owner ? R::Ok : R::WrongThread;
}
R __cdecl AdvanceLights(float now);
R __cdecl Read(BlueClientSceneState *output)
{
    if (Check() != R::Ok)
        return R::WrongThread;
    if (!output || output->size != sizeof(*output))
        return R::InvalidArgument;
    state.instances = uint32_t(instances.size());
    *output = state;
    return R::Ok;
}
R __cdecl Blend(float value)
{
    if (Check() != R::Ok)
        return R::WrongThread;
    if (!std::isfinite(value))
        return R::InvalidArgument;
    state.blend = (std::clamp)(value, 0.0f, 1.0f);
    return R::Ok;
}
R __cdecl Color(const float *color)
{
    if (Check() != R::Ok)
        return R::WrongThread;
    if (!color)
        return R::InvalidArgument;
    for (int i = 0; i < 3; ++i)
        if (!std::isfinite(color[i]) || color[i] < 0)
            return R::InvalidArgument;
    for (int i = 0; i < 3; ++i)
        state.color[i] = color[i];
    return R::Ok;
}
R __cdecl Scope(uint32_t begin)
{
    if (Check() != R::Ok)
        return R::WrongThread;
    if (begin)
    {
        if (state.depth == 1024)
            return R::InvalidArgument;
        ++state.depth;
    }
    else
    {
        if (!state.depth)
            return R::InvalidArgument;
        --state.depth;
    }
    return R::Ok;
}
R __cdecl Lighting(uint32_t value)
{
    if (Check() != R::Ok)
        return R::WrongThread;
    if (value > 1)
        return R::InvalidArgument;
    state.suppressLighting = value;
    return R::Ok;
}
R __cdecl CreateInstance(uint32_t *result)
{
    if (Check() != R::Ok)
        return R::WrongThread;
    if (!result || nextId >= 65535)
        return R::InvalidArgument;
    try
    {
        const auto id = nextId++;
        instances.insert(id);
        *result = id;
        return R::Ok;
    }
    catch (...)
    {
        return R::AllocationFailed;
    }
}
R __cdecl Release(uint32_t id)
{
    if (Check() != R::Ok)
        return R::WrongThread;
    return instances.erase(id) ? R::Ok : R::InvalidHandle;
}
R __cdecl Alive(uint32_t id, uint32_t *out)
{
    if (Check() != R::Ok)
        return R::WrongThread;
    if (!out)
        return R::InvalidArgument;
    *out = instances.contains(id);
    return R::Ok;
}
R __cdecl AllocateLight(int32_t key, uint32_t kind, float now, uint32_t *slot)
{
    if (Check() != R::Ok)
        return R::WrongThread;
    if (kind > 1 || !slot || !std::isfinite(now))
        return R::InvalidArgument;
    const auto advanced = AdvanceLights(now);
    if (advanced != R::Ok)
        return advanced;
    const uint32_t begin = kind ? 32 : 0, end = begin + 32;
    uint32_t chosen = begin;
    bool found = false;
    if (key)
        for (uint32_t i = begin; i < end; ++i)
            if (lights[i].size && lights[i].key == key)
            {
                chosen = i;
                found = true;
                break;
            }
    if (!found)
        for (uint32_t i = begin; i < end; ++i)
        {
            if (!lights[i].size || lights[i].die <= now || lights[i].radius <= 0)
            {
                chosen = i;
                found = true;
                break;
            }
            if (lights[i].die < lights[chosen].die)
                chosen = i;
        }
    lights[chosen] = {};
    lights[chosen].size = sizeof(BlueClientLight);
    lights[chosen].slot = chosen;
    lights[chosen].key = key;
    lights[chosen].kind = kind;
    *slot = chosen;
    return R::Ok;
}
R __cdecl WriteLight(const BlueClientLight *value)
{
    if (Check() != R::Ok)
        return R::WrongThread;
    if (!value || value->size != sizeof(*value) || value->slot >= lights.size() ||
        value->kind != uint32_t(value->slot >= 32))
        return R::InvalidArgument;
    for (int i = 0; i < 3; ++i)
        if (!std::isfinite(value->position[i]) || !std::isfinite(value->color[i]) || value->color[i] < 0 ||
            !std::isfinite(value->direction[i]))
            return R::InvalidArgument;
    if (!std::isfinite(value->radius) || value->radius < 0 || !std::isfinite(value->die) ||
        !std::isfinite(value->decay) || value->decay < 0 || !std::isfinite(value->innerAngle) ||
        !std::isfinite(value->outerAngle) || value->innerAngle < 0 || value->outerAngle < 0 ||
        value->innerAngle > value->outerAngle || value->outerAngle > 180)
        return R::InvalidArgument;
    lights[value->slot] = *value;
    return R::Ok;
}
R __cdecl ReadLight(uint32_t slot, BlueClientLight *value)
{
    if (Check() != R::Ok)
        return R::WrongThread;
    if (!value || value->size != sizeof(*value) || slot >= lights.size())
        return R::InvalidArgument;
    if (!lights[slot].size)
        return R::NotReady;
    *value = lights[slot];
    return R::Ok;
}
R __cdecl AdvanceLights(float now)
{
    if (Check() != R::Ok)
        return R::WrongThread;
    if (!std::isfinite(now))
        return R::InvalidArgument;
    const float dt = (std::max)(0.f, now - lightTime);
    lightTime = now;
    for (auto &l : lights)
        if (l.size)
        {
            l.radius = (std::max)(0.f, l.radius - l.decay * dt);
            if (l.die <= now)
                l.radius = 0;
        }
    return R::Ok;
}
R __cdecl Policy(uint32_t kind,float first,float second)
{
    if(Check()!=R::Ok)return R::WrongThread;
    if(kind>2 || !std::isfinite(first) || !std::isfinite(second) || (kind==0 && (first<0 || second<0)))
        return R::InvalidArgument;
    if(kind==0){state.maxOccludeeArea=first;state.minOccluderArea=second;}
    // Source 地图以负数表示未指定屏幕淡出范围；保留该哨兵，查询时不淡出。
    // Source maps use negative fade bounds for unspecified ranges; preserve the sentinel.
    else if(kind==1){state.levelFadeMin=first;state.levelFadeMax=second;}
    else {state.viewFadeMin=first;state.viewFadeMax=second;}
    return R::Ok;
}
R __cdecl ScreenFade(uint32_t kind,const float* view,const float* viewProjection,uint32_t width,
    const float* center,float radius,float scale,uint8_t* alpha)
{
    if(Check()!=R::Ok)return R::WrongThread;
    if(kind>1 || !view || !viewProjection || !center || !alpha || !width ||
        !std::isfinite(radius) || !std::isfinite(scale) || radius<0 || scale<0)return R::InvalidArgument;
    for(int i=0;i<16;++i)if(!std::isfinite(view[i]) || !std::isfinite(viewProjection[i]))return R::InvalidArgument;
    for(int i=0;i<3;++i)if(!std::isfinite(center[i]))return R::InvalidArgument;
    const float minimum=kind?state.viewFadeMin:state.levelFadeMin;
    const float maximum=kind?state.viewFadeMax:state.levelFadeMax;
    *alpha=255;
    if(maximum<=0 || scale==0)return R::Ok;
    float clipW=viewProjection[15],direction[3];
    for(int i=0;i<3;++i){clipW+=viewProjection[i*4+3]*center[i];direction[i]=view[i*4];}
    // 投影球体沿相机横轴的直径；近面相交物体保持不透明，避免相机附近闪烁。
    // Project sphere diameter along camera right; keep near-plane intersections opaque.
    if(clipW<=radius)return R::Ok;
    float projectedRight=0;for(int i=0;i<3;++i)projectedRight+=viewProjection[i*4]*direction[i];
    const float pixels=std::abs(projectedRight)*radius*float(width)/clipW/scale;
    const float fraction=maximum>minimum?(pixels-minimum)/(maximum-minimum):(pixels>=maximum?1.f:0.f);
    *alpha=uint8_t(std::lround((std::clamp)(fraction,0.f,1.f)*255.f));
    return R::Ok;
}
R __cdecl AreaState(uint32_t write,uint8_t* areas,uint32_t areaBytes,uint8_t* portals,uint32_t portalBytes)
{
    if(Check()!=R::Ok)return R::WrongThread;
    if(write>1 || !areas || !portals || !areaBytes || !portalBytes || areaBytes>8192 || portalBytes>8192)
        return R::InvalidArgument;
    if(write){areaMask.assign(areas,areas+areaBytes);portalMask.assign(portals,portals+portalBytes);}
    else
    {
        if(areaMask.empty())return R::NotReady;
        if(areaBytes<areaMask.size() || portalBytes<portalMask.size())return R::BufferTooSmall;
        std::memcpy(areas,areaMask.data(),areaMask.size());std::memcpy(portals,portalMask.data(),portalMask.size());
    }
    return R::Ok;
}
R __cdecl AreasVisible(const uint32_t* areas,uint32_t count,uint32_t* visible)
{
    if(Check()!=R::Ok)return R::WrongThread;
    if((count && !areas) || !visible)return R::InvalidArgument;
    if(areaMask.empty())return R::NotReady;
    *visible=0;
    for(uint32_t i=0;i<count;++i)
    {
        if(areas[i]/8>=areaMask.size())return R::InvalidArgument;
        if(areaMask[areas[i]/8]&(1u<<(areas[i]%8)))*visible=1;
    }
    return R::Ok;
}
const BlueClientSceneAPI api{sizeof(api),   1,          Read,           Blend,        Color,
                             Scope,         Lighting,   CreateInstance, Release,      Alive,
                             AllocateLight, WriteLight, ReadLight,      AdvanceLights,Policy,ScreenFade,AreaState,AreasVisible};
} // namespace
void BlueReadSceneModulation(float *color, float *alpha)
{
    for (int i = 0; i < 3; ++i)
        color[i] = state.color[i];
    *alpha = state.blend;
}
void BlueSampleSceneLights(const float *position, float *color)
{
    color[0] = color[1] = color[2] = 0;
    if (state.suppressLighting)
        return;
    for (const auto &light : lights)
    {
        if (!light.size || light.kind || light.radius <= 0 || light.die <= lightTime || (light.flags & 1u))
            continue;
        float delta[3], distanceSquared = 0;
        for (int k = 0; k < 3; ++k)
        {
            delta[k] = position[k] - light.position[k];
            distanceSquared += delta[k] * delta[k];
        }
        const float radiusSquared = light.radius * light.radius;
        if (distanceSquared >= radiusSquared)
            continue;
        float attenuation = 1 - distanceSquared / radiusSquared;
        if (light.outerAngle > 0 && distanceSquared > 0)
        {
            float dot = 0, axisLength = 0;
            for (int k = 0; k < 3; ++k)
            {
                dot += delta[k] * light.direction[k];
                axisLength += light.direction[k] * light.direction[k];
            }
            if (axisLength <= 0)
                continue;
            dot /= std::sqrt(distanceSquared * axisLength);
            const float outer = std::cos(light.outerAngle * 0.01745329252f),
                        inner = std::cos(light.innerAngle * 0.01745329252f);
            if (dot < outer)
                continue;
            if (inner > outer)
                attenuation *= (std::clamp)((dot - outer) / (inner - outer), 0.f, 1.f);
        }
        for (int k = 0; k < 3; ++k)
            color[k] += light.color[k] * attenuation;
    }
}
uint32_t BlueGatherSceneLights(bool models, const float *mins, const float *maxs,
                              BlueClientLight *output, uint32_t capacity)
{
    if (Check() != R::Ok || !mins || !maxs || !output || !capacity ||
        (models && state.suppressLighting))
        return 0;
    struct Candidate { float strength; const BlueClientLight *light; };
    std::array<Candidate, 64> candidates{};
    uint32_t count = 0;
    for (const auto &light : lights)
    {
        if (!light.size || light.radius <= 0 || light.die <= lightTime ||
            (!models && (light.kind || (light.flags & 1u))) ||
            (models && (light.flags & 2u)))
            continue;
        float distanceSquared = 0;
        for (int axis = 0; axis < 3; ++axis)
        {
            const float closest = (std::clamp)(light.position[axis], mins[axis], maxs[axis]);
            const float delta = light.position[axis] - closest;
            distanceSquared += delta * delta;
        }
        const float radiusSquared = light.radius * light.radius;
        if (distanceSquared >= radiusSquared) continue;
        const float brightness = (std::max)({light.color[0], light.color[1], light.color[2]});
        candidates[count++] = {brightness * (1.f - distanceSquared / radiusSquared), &light};
    }
    // 固定着色器预算内优先保留实际影响包围盒的强光，排序对同强度保持稳定。
    // Within the shader budget, retain the strongest bounds-affecting lights with stable ties.
    if (count > capacity)
        std::stable_sort(candidates.begin(), candidates.begin() + count,
                         [](const auto &a, const auto &b) { return a.strength > b.strength; });
    count = (std::min)(count, capacity);
    for (uint32_t i = 0; i < count; ++i) output[i] = *candidates[i].light;
    return count;
}
void BlueResetSceneLights()
{
    if (Check() != R::Ok) return;
    lights.fill(BlueClientLight{});
    lightTime = 0;
}
extern "C" __declspec(dllexport)
const BlueClientSceneAPI *__cdecl BlueEngine_GetClientSceneAPI(uint32_t v, uint32_t n)
{
    return v == 1 && n == sizeof(api) ? &api : nullptr;
}

namespace {
R __cdecl BoxInFrustum(const float *matrix, const BlueEntityBounds *bounds,
                      uint32_t homogeneous, uint32_t *visible)
{
    if (!matrix || !bounds || bounds->size!=sizeof(*bounds) || !visible || homogeneous > 1) return R::InvalidArgument;
    for (int i = 0; i < 16; ++i)
        if (!std::isfinite(matrix[i])) return R::InvalidArgument;
    for (int axis = 0; axis < 3; ++axis)
        if (!std::isfinite(bounds->mins[axis]) || !std::isfinite(bounds->maxs[axis]) ||
            bounds->mins[axis] > bounds->maxs[axis]) return R::InvalidArgument;
    uint32_t outside = 63;
    for (int corner = 0; corner < 8; ++corner) {
        float clip[4]{};
        for (int row = 0; row < 4; ++row) {
            clip[row] = matrix[12+row];
            for (int axis = 0; axis < 3; ++axis)
                clip[row] += matrix[axis*4+row] *
                    ((corner & (1<<axis)) ? bounds->maxs[axis] : bounds->mins[axis]);
        }
        const float x=clip[0], y=clip[1], z=clip[2], w=clip[3];
        const uint32_t mask = (x < -w ? 1u:0u) | (x > w ? 2u:0u) |
            (y < -w ? 4u:0u) | (y > w ? 8u:0u) |
            (z < (homogeneous ? -w : 0.f) ? 16u:0u) | (z > w ? 32u:0u);
        outside &= mask;
    }
    *visible = outside == 0;
    return R::Ok;
}
const BlueFrustumAPI frustumAPI{sizeof(BlueFrustumAPI), 1, BoxInFrustum};
}
extern "C" __declspec(dllexport)
const BlueFrustumAPI *__cdecl BlueEngine_GetFrustumAPI(uint32_t v, uint32_t n)
{
    return v == 1 && n == sizeof(frustumAPI) ? &frustumAPI : nullptr;
}
