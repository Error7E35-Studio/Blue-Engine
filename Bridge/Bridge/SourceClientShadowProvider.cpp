// Copyright (c) 2026 Error7E35 Studio (Blue Engine contributions).
// See the repository LICENSE.txt for Blue Engine licensing terms.

// 兼容布局留在 Bridge；投影资源、参数和材质引用在 Core。
// Compatibility layout stays in Bridge; Core owns projection resources, parameters and material references.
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
#include "BlueProjectionAPI.h"
#include "BlueWorldServiceBinding.h"
#include "mathlib/vmatrix.h"
#include "mathlib/vector2d.h"
#include "engine/ivmodelrender.h"
#include "engine/ishadowmgr.h"
#include <map>
#include <stdexcept>
#include <string>
extern "C" uint32_t __cdecl BlueBridge_RegisterSourceTestInterface(const char *, void *);
void BlueBridge_UnregisterSourceTestInterface(const char *, void *);
uint64_t BlueBridge_GetNativeMaterialHandle(IMaterial *);
namespace
{
const BlueProjectionAPI &API()
{
    return BlueWorldServiceBinding::Acquire<BlueProjectionAPI>("BlueEngine_GetProjectionAPI", 1);
}
void Need(BlueEntityResult r)
{
    if (r != BlueEntityResult::Ok)
        throw std::runtime_error("Native projection operation failed.");
}
[[noreturn]] void Unsupported(const char *name)
{
    BlueTier0Binding::Get().WriteText(BlueTier0LogLevel::Error, "Projection", name);
    throw std::runtime_error(name);
}
struct Shadow
{
    ShadowInfo_t info{};
    void *bindProxy = nullptr;
};
std::map<ShadowHandle_t, Shadow> shadows;
BlueProjection Read(ShadowHandle_t id)
{
    BlueProjection p{};
    p.size = sizeof(p);
    Need(API().Read(id, &p));
    return p;
}
class Shadows final : public IShadowMgr
{
  public:
    ShadowHandle_t CreateShadow(IMaterial *pMaterial, IMaterial *pModelMaterial, void *pBindProxy,
                                int creationFlags) override
    {
        BlueProjection p{};
        p.size = sizeof(p);
        p.enabled = 1;
        p.kind = (creationFlags & SHADOW_FLASHLIGHT) ? 1 : 0;
        p.cache = (creationFlags & SHADOW_CACHE_VERTS) ? 1 : 0;
        for (int i = 0; i < 4; ++i)
            p.matrix[i * 4 + i] = 1;
        p.uv[2] = p.uv[3] = 1;
        p.receiverMaterial = BlueBridge_GetNativeMaterialHandle(pMaterial);
        p.casterMaterial = BlueBridge_GetNativeMaterialHandle(pModelMaterial);
        uint32_t id = 0;
        Need(API().Create(&p, &id));
        try
        {
            shadows[ShadowHandle_t(id)].bindProxy = pBindProxy;
        }
        catch (...)
        {
            API().Destroy(id);
            throw;
        }
        return ShadowHandle_t(id);
    }

    void DestroyShadow(ShadowHandle_t handle) override
    {
        if (!shadows.contains(handle))
            return;
        Need(API().Destroy(handle));
        shadows.erase(handle);
    }

    void SetShadowMaterial(ShadowHandle_t handle, IMaterial *pMaterial, IMaterial *pModelMaterial,
                           void *pBindProxy) override
    {
        auto p = Read(handle);
        p.receiverMaterial = BlueBridge_GetNativeMaterialHandle(pMaterial);
        p.casterMaterial = BlueBridge_GetNativeMaterialHandle(pModelMaterial);
        Need(API().Write(&p));
        shadows.at(handle).bindProxy = pBindProxy;
    }

    void ProjectShadow(ShadowHandle_t handle, const Vector &origin, const Vector &projectionDir,
                       const VMatrix &worldToShadow, const Vector2D &size, int nLeafCount,
                       const int *pLeafList, float maxHeight, float falloffOffset, float falloffAmount,
                       const Vector &vecCasterOrigin) override
    {
        Unsupported("ProjectShadow: GPU projected-shadow/flashlight receiver is not connected.");
    }

    void ProjectFlashlight(ShadowHandle_t handle, const VMatrix &worldToShadow, int nLeafCount,
                           const int *pLeafList) override
    {
        Unsupported("ProjectFlashlight: GPU projected-shadow/flashlight receiver is not connected.");
    }

    const ShadowInfo_t &GetInfo(ShadowHandle_t handle) override
    {
        auto p = Read(handle);
        auto &info = shadows.at(handle).info;
        for (int r = 0; r < 4; ++r)
            for (int c = 0; c < 4; ++c)
                info.m_WorldToShadow[r][c] = p.matrix[r * 4 + c] * (c == 1 ? -1.f : 1.f);
        info.m_TexOrigin.Init(p.uv[0], p.uv[1]);
        info.m_TexSize.Init(p.uv[2], p.uv[3]);
        info.m_FalloffOffset = p.falloffOffset;
        info.m_MaxDist = p.maximumDistance;
        info.m_FalloffAmount = p.falloffAmount;
        info.m_FalloffBias = uint8_t(p.bias);
        return info;
    }

    const Frustum_t &GetFlashlightFrustum(ShadowHandle_t handle) override
    {
        Unsupported("GetFlashlightFrustum: GPU projected-shadow/flashlight receiver is not connected.");
    }

    void AddShadowToBrushModel(ShadowHandle_t handle, model_t *pModel, const Vector &origin,
                               const QAngle &angles) override
    {
        Unsupported("AddShadowToBrushModel: GPU projected-shadow/flashlight receiver is not connected.");
    }

    void RemoveAllShadowsFromBrushModel(model_t *pModel) override
    {
        // No receiver can have been attached while projection support is absent.
        // SDK entity teardown unconditionally clears this already-empty set.
        if(!API().SupportsDepthProjection())return;
        Unsupported(
            "RemoveAllShadowsFromBrushModel: GPU projected-shadow/flashlight receiver is not connected.");
    }

    void SetShadowTexCoord(ShadowHandle_t handle, float x, float y, float w, float h) override
    {
        auto p = Read(handle);
        p.uv[0] = x;
        p.uv[1] = y;
        p.uv[2] = w;
        p.uv[3] = h;
        Need(API().Write(&p));
    }

    void AddShadowToModel(ShadowHandle_t shadow, ModelInstanceHandle_t instance) override
    {
        Unsupported("AddShadowToModel: GPU projected-shadow/flashlight receiver is not connected.");
    }

    void RemoveAllShadowsFromModel(ModelInstanceHandle_t instance) override
    {
        // No receiver can have been attached while projection support is absent.
        // SDK entity teardown unconditionally clears this already-empty set.
        if(!API().SupportsDepthProjection())return;
        Unsupported("RemoveAllShadowsFromModel: GPU projected-shadow/flashlight receiver is not connected.");
    }

    void ClearExtraClipPlanes(ShadowHandle_t shadow) override
    {
        auto p = Read(shadow);
        p.planeCount = 0;
        Need(API().Write(&p));
    }

    void AddExtraClipPlane(ShadowHandle_t shadow, const Vector &normal, float dist) override
    {
        auto p = Read(shadow);
        if (p.planeCount >= 6)
            throw std::runtime_error("Projection plane limit.");
        auto *plane = p.planes + p.planeCount++ * 4;
        plane[0] = normal.x;
        plane[1] = -normal.y;
        plane[2] = normal.z;
        plane[3] = dist;
        Need(API().Write(&p));
    }

    void EnableShadow(ShadowHandle_t shadow, bool bEnable) override
    {
        auto p = Read(shadow);
        p.enabled = bEnable;
        Need(API().Write(&p));
    }

    void SetFalloffBias(ShadowHandle_t shadow, unsigned char ucBias) override
    {
        auto p = Read(shadow);
        p.bias = ucBias;
        Need(API().Write(&p));
    }

    void UpdateFlashlightState(ShadowHandle_t shadowHandle, const FlashlightState_t &lightState) override
    {
        Unsupported("UpdateFlashlightState: GPU projected-shadow/flashlight receiver is not connected.");
    }

    void DrawFlashlightDepthTexture() override
    {
        Unsupported("DrawFlashlightDepthTexture: GPU projected-shadow/flashlight receiver is not connected.");
    }

    void AddFlashlightRenderable(ShadowHandle_t shadow, IClientRenderable *pRenderable) override
    {
        Unsupported("AddFlashlightRenderable: GPU projected-shadow/flashlight receiver is not connected.");
    }

    ShadowHandle_t CreateShadowEx(IMaterial *pMaterial, IMaterial *pModelMaterial, void *pBindProxy,
                                  int creationFlags) override
    {
        return CreateShadow(pMaterial, pModelMaterial, pBindProxy, creationFlags);
    }

    void SetFlashlightDepthTexture(ShadowHandle_t shadowHandle, ITexture *pFlashlightDepthTexture,
                                   unsigned char ucShadowStencilBit) override
    {
        Unsupported("SetFlashlightDepthTexture: GPU projected-shadow/flashlight receiver is not connected.");
    }

    const FlashlightState_t &GetFlashlightState(ShadowHandle_t handle) override
    {
        Unsupported("GetFlashlightState: GPU projected-shadow/flashlight receiver is not connected.");
    }

    void SetFlashlightRenderState(ShadowHandle_t handle) override
    {
        Unsupported("SetFlashlightRenderState: GPU projected-shadow/flashlight receiver is not connected.");
    }

} provider;
} // namespace
bool BlueBridge_InitializeClientShadows()
{
    return BlueBridge_RegisterSourceTestInterface(ENGINE_SHADOWMGR_INTERFACE_VERSION, &provider) == 1u;
}
void BlueBridge_ShutdownClientShadows()
{
    BlueBridge_UnregisterSourceTestInterface(ENGINE_SHADOWMGR_INTERFACE_VERSION, &provider);
    for (auto &[id, shadow] : shadows)
        API().Destroy(id);
    shadows.clear();
}
