// Copyright (c) 2026 Error7E35 Studio (Blue Engine contributions).
// See the repository LICENSE.txt for Blue Engine licensing terms.

// SDK 可写 dlight 外壳留在 Bridge；灯光生命周期和光照计算由 Engine 管理。
// Writable SDK dlight shadows stay in Bridge; Engine owns light lifetime and lighting calculations.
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
#include "BlueClientSceneAPI.h"
#include "BridgeCrashCapture.h"
#include "SourceEngineServerBase.h"
#include "BlueWorldServiceBinding.h"
#include "iefx.h"
#include "dlight.h"
#include "globalvars_base.h"
#include "materialsystem/imaterial.h"
#include <array>
#include <cmath>
#include <stdexcept>
extern "C" uint32_t __cdecl BlueBridge_RegisterSourceTestInterface(const char *, void *);
void BlueBridge_UnregisterSourceTestInterface(const char *, void *);
BlueSource::EngineServerBase *BlueBridge_GetConfiguredEngineServer();
void BlueBridge_ProjectSurfaceDecal(uint64_t,const char*,const float*,const float*,const float*,uint32_t,uint32_t,const float*);
void BlueBridge_FlushSurfaceDecals();
CGlobalVarsBase *BlueBridge_GetClientGlobals();
namespace
{
std::array<dlight_t, 64> shadows{};
std::array<bool, 64> allocated{};
const BlueClientSceneAPI &API()
{
    return BlueWorldServiceBinding::Acquire<BlueClientSceneAPI>("BlueEngine_GetClientSceneAPI", 1);
}
void Need(BlueEntityResult status)
{
    if (status != BlueEntityResult::Ok)
    {
        BlueSource::Crash::SetOperation("Client effects: native light operation");
        throw std::runtime_error("Native client light operation failed.");
    }
}
[[noreturn]] void Unsupported(const char *operation)
{
    // 崩溃报告需要知道是哪个未实现能力抛出的异常。
    // The crash report needs to know which missing capability threw.
    BlueSource::Crash::SetOperation(operation);
    throw std::runtime_error(operation);
}
float Time()
{
    auto *globals = BlueBridge_GetClientGlobals();
    return globals ? globals->curtime : 0;
}
void Flush()
{
    for (uint32_t i = 0; i < shadows.size(); ++i)
        if (allocated[i])
        {
            const auto &source = shadows[i];
            BlueClientLight value{};
            value.size = sizeof(value);
            value.slot = i;
            value.kind = i >= 32;
            value.key = source.key;
            if (source.flags & DLIGHT_NO_WORLD_ILLUMINATION)
                value.flags |= 1u;
            if (source.flags & DLIGHT_NO_MODEL_ILLUMINATION)
                value.flags |= 2u;
            if (source.flags & DLIGHT_DISPLACEMENT_MASK)
                Unsupported("Displacement-alpha dynamic lights are not implemented.");
            value.position[0] = source.origin.x;
            value.position[1] = -source.origin.y;
            value.position[2] = source.origin.z;
            value.direction[0] = source.m_Direction.x;
            value.direction[1] = -source.m_Direction.y;
            value.direction[2] = source.m_Direction.z;
            value.color[0] = std::ldexp(float(source.color.r) / 255, source.color.exponent);
            value.color[1] = std::ldexp(float(source.color.g) / 255, source.color.exponent);
            value.color[2] = std::ldexp(float(source.color.b) / 255, source.color.exponent);
            value.radius = source.radius;
            value.die = source.die;
            value.decay = source.decay;
            value.innerAngle = source.m_InnerAngle;
            value.outerAngle = source.m_OuterAngle;
            Need(API().WriteLight(&value));
        }
    Need(API().AdvanceLights(Time()));
    for (uint32_t i = 0; i < shadows.size(); ++i)
        if (allocated[i])
        {
            BlueClientLight light{};
            light.size = sizeof(light);
            Need(API().ReadLight(i, &light));
            shadows[i].radius = light.radius;
        }
}
dlight_t *Allocate(int key, uint32_t kind)
{
    Flush();
    uint32_t slot = 0;
    Need(API().AllocateLight(key, kind, Time(), &slot));
    shadows[slot] = {};
    shadows[slot].key = key;
    allocated[slot] = true;
    return &shadows[slot];
}
class Effects final : public IVEfx
{
  public:
    int Draw_DecalIndexFromName(char *name) override
    {
        auto *server = BlueBridge_GetConfiguredEngineServer();
        return server ? server->PrecacheDecal(name, true) : -1;
    }
    const char *Draw_DecalNameFromIndex(int index) override
    {
        auto *server = BlueBridge_GetConfiguredEngineServer();
        const auto *cache = server ? server->Resources() : nullptr;
        const auto *item = cache ? cache->DecalAt(index) : nullptr;
        return item ? item->name.c_str() : nullptr;
    }
    void DecalShoot(int index, int entity, const model_t *model, const Vector &origin, const QAngle &angles,
                    const Vector &position, const Vector *axis, int flags) override
    {
        const color32 white{255,255,255,255};
        DecalColorShoot(index,entity,model,origin,angles,position,axis,flags,white);
    }
    void DecalColorShoot(int index, int, const model_t *, const Vector &, const QAngle &, const Vector &position,
                         const Vector *axis, int, const color32 &color) override
    {
        const char *name=Draw_DecalNameFromIndex(index);if(!name)return;
        const float zero[]{0,0,0},rgba[]{color.r/255.f,color.g/255.f,color.b/255.f,color.a/255.f};
        BlueBridge_ProjectSurfaceDecal(0,name,position.Base(),zero,axis?axis->Base():zero,1,1,rgba);
    }
    void PlayerDecalShoot(IMaterial *material, void *, int, const model_t *, const Vector &, const QAngle &,
                          const Vector &position, const Vector *axis, int, const color32 &color) override
    {
        if(!material)return;
        const float zero[]{0,0,0},rgba[]{color.r/255.f,color.g/255.f,color.b/255.f,color.a/255.f};
        BlueBridge_ProjectSurfaceDecal(0,material->GetName(),position.Base(),zero,axis?axis->Base():zero,1,1,rgba);
    }
    dlight_t *CL_AllocDlight(int key) override
    {
        return Allocate(key, 0);
    }
    dlight_t *CL_AllocElight(int key) override
    {
        return Allocate(key, 1);
    }
    int CL_GetActiveDLights(dlight_t *output[MAX_DLIGHTS]) override
    {
        if (!output)
            throw std::invalid_argument("Missing light output.");
        Flush();
        int count = 0;
        for (size_t i = 0; i < 32; ++i)
            if (allocated[i] && shadows[i].radius > 0 && shadows[i].die > Time())
                output[count++] = &shadows[i];
        return count;
    }
    dlight_t *GetElightByKey(int key) override
    {
        if (!key)
            return nullptr;
        for (size_t i = 32; i < 64; ++i)
            if (allocated[i] && shadows[i].key == key)
                return &shadows[i];
        return nullptr;
    }
} provider;
} // namespace
bool BlueBridge_InitializeClientEffects()
{
    return BlueBridge_RegisterSourceTestInterface(VENGINE_EFFECTS_INTERFACE_VERSION, &provider) == 1u;
}
void BlueBridge_PumpClientEffects()
{
    Flush();
    extern void BlueBridge_FlushSpritePackets();
    BlueBridge_FlushSpritePackets();
    BlueBridge_FlushSurfaceDecals();
}
void BlueBridge_ResetClientEffects()
{
    for (uint32_t i = 0; i < 64; ++i)
        if (allocated[i])
        {
            BlueClientLight light{};
            light.size = sizeof(light);
            light.slot = i;
            light.kind = i >= 32;
            API().WriteLight(&light);
        }
    allocated.fill(false);
    shadows.fill(dlight_t{});
    Need(API().AdvanceLights(0));
}

void BlueBridge_ShutdownClientEffects()
{
    BlueBridge_UnregisterSourceTestInterface(VENGINE_EFFECTS_INTERFACE_VERSION, &provider);
    BlueBridge_ResetClientEffects();
}
const char *BlueBridge_GetDecalName(int index){return provider.Draw_DecalNameFromIndex(index);}
