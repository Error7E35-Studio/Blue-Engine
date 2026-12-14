// Copyright (c) 2026 Error7E35 Studio (Blue Engine contributions).
// See the repository LICENSE.txt for Blue Engine licensing terms.

// SDK 虚函数表仅存在于 Bridge；场景和实例状态位于 Engine。
// SDK virtual tables stay in Bridge; Engine owns scene and instance state.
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
#include "Color.h"
#include "BlueClientSceneAPI.h"
#include "BlueWorldServiceBinding.h"
#include "engine/ivmodelrender.h"
#include "ivrenderview.h"
#include "iclientrenderable.h"
#include "iclientunknown.h"
#include "SourceEngineServerBase.h"
#include "mathlib/vmatrix.h"
#include "view_shared.h"
#include "cdll_int.h"
#include <map>
#include <stdexcept>
#include <string>
#include <type_traits>
#include <vector>
extern "C" uint32_t __cdecl BlueBridge_RegisterSourceTestInterface(const char *, void *);
void BlueBridge_UnregisterSourceTestInterface(const char *, void *);
IVEngineClient *BlueBridge_GetEngineClient();
BlueSource::EngineServerBase *BlueBridge_GetConfiguredEngineServer();
void BlueBridge_ProjectSurfaceDecal(uint64_t,const char*,const float*,const float*,const float*,uint32_t,uint32_t,const float*);
void BlueBridge_RemoveSurfaceDecals(uint64_t);
void BlueBridge_PaintEngineVGUI();
int BlueBridge_WorldLeafArea(int);
namespace
{
const BlueClientSceneAPI &API()
{
    return BlueWorldServiceBinding::Acquire<BlueClientSceneAPI>("BlueEngine_GetClientSceneAPI", 1);
}
void Need(BlueEntityResult r, const char *name)
{
    if (r != BlueEntityResult::Ok)
        throw std::runtime_error(std::string(name) + ": scene status=" + std::to_string(uint32_t(r)));
}
[[noreturn]] void Unsupported(const char *name)
{
    const std::string message = std::string("Unimplemented scene operation: ") + name;
    BlueTier0Binding::Get().WriteText(BlueTier0LogLevel::Error, "ClientScene", message.c_str());
    throw std::runtime_error(message);
}
BlueClientSceneState State()
{
    BlueClientSceneState s{};
    s.size = sizeof(s);
    Need(API().Read(&s), "Read native scene");
    return s;
}
struct InstanceShadow
{
    IClientRenderable *renderable;
    LightCacheHandle_t lighting;
};
std::map<ModelInstanceHandle_t, InstanceShadow> instances;
uint8_t areaShadow[MAX_AREA_STATE_BYTES]{},portalShadow[MAX_AREA_PORTAL_STATE_BYTES]{};
uint8_t* areaPointer=areaShadow;
IMaterial *forcedMaterial = nullptr;
OverrideType_t overrideType = OVERRIDE_NORMAL;
IBrushRenderer *brushRenderer = nullptr;
class IVModelRenderAdapter final : public IVModelRender
{
  public:
    int DrawModel(int flags, IClientRenderable *pRenderable, ModelInstanceHandle_t instance, int entity_index,
                  const model_t *model, Vector const &origin, QAngle const &angles, int skin, int body,
                  int hitboxset, const matrix3x4_t *modelToWorld, const matrix3x4_t *pLightingOffset) override
    {
        Unsupported("IVModelRender::DrawModel");
    }

    void ForcedMaterialOverride(IMaterial *newMaterial, OverrideType_t nOverrideType) override
    {
        forcedMaterial = newMaterial;
        overrideType = nOverrideType;
    }

    void SetViewTarget(const CStudioHdr *pStudioHdr, int nBodyIndex, const Vector &target) override
    {
        Unsupported("IVModelRender::SetViewTarget");
    }

    ModelInstanceHandle_t CreateInstance(IClientRenderable *pRenderable, LightCacheHandle_t *pCache) override
    {
        if (!pRenderable)
            return MODEL_INSTANCE_INVALID;
        if (pCache && *pCache)
            Unsupported("Lighting cache ownership");
        uint32_t id = 0;
        Need(API().Instance(&id), "Create real model instance");
        try
        {
            instances.emplace(ModelInstanceHandle_t(id), InstanceShadow{pRenderable, {}});
        }
        catch (...)
        {
            API().Release(id);
            throw;
        }
        return ModelInstanceHandle_t(id);
    }

    void DestroyInstance(ModelInstanceHandle_t handle) override
    {
        auto it = instances.find(handle);
        if (it == instances.end())
            return;
        if(auto *unknown=it->second.renderable->GetIClientUnknown())
            BlueBridge_RemoveSurfaceDecals(uint64_t(unknown->GetRefEHandle().ToInt())+1);
        Need(API().Release(handle), "Release native model instance");
        instances.erase(it);
    }

    void SetStaticLighting(ModelInstanceHandle_t handle, LightCacheHandle_t *pHandle) override
    {
        auto it = instances.find(handle);
        if (it == instances.end())
            throw std::invalid_argument("Unknown model instance.");
        if (pHandle && *pHandle)
            Unsupported("Static lighting cache");
        it->second.lighting = {};
    }

    LightCacheHandle_t GetStaticLighting(ModelInstanceHandle_t handle) override
    {
        auto it = instances.find(handle);
        if (it == instances.end())
            return {};
        return it->second.lighting;
    }

    bool ChangeInstance(ModelInstanceHandle_t handle, IClientRenderable *pRenderable) override
    {
        auto it = instances.find(handle);
        if (it == instances.end() || !pRenderable)
            return false;
        if (it->second.renderable->GetModel() != pRenderable->GetModel())
            return false;
        it->second.renderable = pRenderable;
        return true;
    }

    void AddDecal(ModelInstanceHandle_t handle, Ray_t const &ray, Vector const &decalUp, int decalIndex,
                  int body, bool noPokeThru, int maxLODToDecal) override
    {
        AddColoredDecal(handle,ray,decalUp,decalIndex,body,Color(255,255,255,255),noPokeThru,maxLODToDecal);
    }

    void RemoveAllDecals(ModelInstanceHandle_t handle) override
    {
        const auto found=instances.find(handle);if(found==instances.end())return;
        if(auto *unknown=found->second.renderable->GetIClientUnknown())
            BlueBridge_RemoveSurfaceDecals(uint64_t(unknown->GetRefEHandle().ToInt())+1);
    }

    void RemoveAllDecalsFromAllModels() override
    {
        BlueBridge_RemoveSurfaceDecals(UINT64_MAX-1);
    }

    matrix3x4_t *DrawModelShadowSetup(IClientRenderable *pRenderable, int body, int skin,
                                      DrawModelInfo_t *pInfo, matrix3x4_t *pCustomBoneToWorld) override
    {
        Unsupported("IVModelRender::DrawModelShadowSetup");
    }

    void DrawModelShadow(IClientRenderable *pRenderable, const DrawModelInfo_t &info,
                         matrix3x4_t *pCustomBoneToWorld) override
    {
        Unsupported("IVModelRender::DrawModelShadow");
    }

    bool RecomputeStaticLighting(ModelInstanceHandle_t handle) override
    {
        Unsupported("IVModelRender::RecomputeStaticLighting");
    }

    void ReleaseAllStaticPropColorData(void) override
    {
        Unsupported("IVModelRender::ReleaseAllStaticPropColorData");
    }

    void RestoreAllStaticPropColorData(void) override
    {
        Unsupported("IVModelRender::RestoreAllStaticPropColorData");
    }

    int DrawModelEx(ModelRenderInfo_t &pInfo) override
    {
        Unsupported("IVModelRender::DrawModelEx");
    }

    int DrawModelExStaticProp(ModelRenderInfo_t &pInfo) override
    {
        Unsupported("IVModelRender::DrawModelExStaticProp");
    }

    bool DrawModelSetup(ModelRenderInfo_t &pInfo, DrawModelState_t *pState, matrix3x4_t *pCustomBoneToWorld,
                        matrix3x4_t **ppBoneToWorldOut) override
    {
        Unsupported("IVModelRender::DrawModelSetup");
    }

    void DrawModelExecute(const DrawModelState_t &state, const ModelRenderInfo_t &pInfo,
                          matrix3x4_t *pCustomBoneToWorld) override
    {
        Unsupported("IVModelRender::DrawModelExecute");
    }

    void SetupLighting(const Vector &vecCenter) override
    {
        Unsupported("IVModelRender::SetupLighting");
    }

    int DrawStaticPropArrayFast(StaticPropRenderInfo_t *pProps, int count, bool bShadowDepth) override
    {
        Unsupported("IVModelRender::DrawStaticPropArrayFast");
    }

    void SuppressEngineLighting(bool bSuppress) override
    {
        Need(API().Lighting(bSuppress ? 1 : 0), "Set native scene lighting mode");
    }

    void SetupColorMeshes(int nTotalVerts) override
    {
        Unsupported("IVModelRender::SetupColorMeshes");
    }

    void AddColoredDecal(ModelInstanceHandle_t handle, Ray_t const &ray, Vector const &decalUp,
                         int decalIndex, int body, Color cColor, bool noPokeThru, int maxLODToDecal) override
    {
        const auto found=instances.find(handle);if(found==instances.end())return;
        auto *unknown=found->second.renderable->GetIClientUnknown();if(!unknown)return;
        auto *server=BlueBridge_GetConfiguredEngineServer();const auto *cache=server?server->Resources():nullptr;
        const auto *decal=cache?cache->DecalAt(decalIndex):nullptr;if(!decal)return;
        const float rgba[]{cColor.r()/255.f,cColor.g()/255.f,cColor.b()/255.f,cColor.a()/255.f};
        BlueBridge_ProjectSurfaceDecal(uint64_t(unknown->GetRefEHandle().ToInt())+1,decal->name.c_str(),
            ray.m_Start.Base(),ray.m_Delta.Base(),decalUp.Base(),0,noPokeThru?1u:0u,rgba);
    }

    void GetMaterialOverride(IMaterial **ppOutForcedMaterial, OverrideType_t *pOutOverrideType) override
    {
        if (ppOutForcedMaterial)
            *ppOutForcedMaterial = forcedMaterial;
        if (pOutOverrideType)
            *pOutOverrideType = overrideType;
    }
};
static_assert(!std::is_abstract_v<IVModelRenderAdapter>);
class IVRenderViewAdapter final : public IVRenderView
{
  public:
    void DrawBrushModel(IClientEntity *baseentity, model_t *model, const Vector &origin, const QAngle &angles,
                        bool bUnused) override
    {
        Unsupported("IVRenderView::DrawBrushModel");
    }

    void DrawIdentityBrushModel(IWorldRenderList *pList, model_t *model) override
    {
        Unsupported("IVRenderView::DrawIdentityBrushModel");
    }

    void TouchLight(struct dlight_t *light) override
    {
        Unsupported("IVRenderView::TouchLight");
    }

    void Draw3DDebugOverlays(void) override
    {
        Unsupported("IVRenderView::Draw3DDebugOverlays");
    }

    void SetBlend(float blend) override
    {
        Need(API().Blend(blend), "Set actual world alpha");
    }

    float GetBlend(void) override
    {
        return State().blend;
    }

    void SetColorModulation(float const *blend) override
    {
        Need(API().Color(blend), "Set actual world color modulation");
    }

    void GetColorModulation(float *blend) override
    {
        if (!blend)
            throw std::invalid_argument("Missing scene color output.");
        auto s = State();
        for (int i = 0; i < 3; ++i)
            blend[i] = s.color[i];
    }

    void SceneBegin(void) override
    {
        Need(API().Scope(1), "Begin native scene");
    }

    void SceneEnd(void) override
    {
        Need(API().Scope(0), "End native scene");
    }

    void GetVisibleFogVolume(const Vector &eyePoint, VisibleFogVolumeInfo_t *pInfo) override
    {
        Unsupported("IVRenderView::GetVisibleFogVolume");
    }

    IWorldRenderList *CreateWorldList() override
    {
        Unsupported("IVRenderView::CreateWorldList");
    }

    void BuildWorldLists(IWorldRenderList *pList, WorldListInfo_t *pInfo, int iForceFViewLeaf,
                         const VisOverrideData_t *pVisData, bool bShadowDepth,
                         float *pReflectionWaterHeight) override
    {
        Unsupported("IVRenderView::BuildWorldLists");
    }

    void DrawWorldLists(IWorldRenderList *pList, unsigned long flags, float waterZAdjust) override
    {
        Unsupported("IVRenderView::DrawWorldLists");
    }

    void DrawTopView(bool enable) override
    {
        Unsupported("IVRenderView::DrawTopView");
    }

    void TopViewBounds(Vector2D const &mins, Vector2D const &maxs) override
    {
        Unsupported("IVRenderView::TopViewBounds");
    }

    void DrawLights(void) override
    {
        Unsupported("IVRenderView::DrawLights");
    }

    void DrawMaskEntities(void) override
    {
        Unsupported("IVRenderView::DrawMaskEntities");
    }

    void DrawTranslucentSurfaces(IWorldRenderList *pList, int sortIndex, unsigned long flags,
                                 bool bShadowDepth) override
    {
        Unsupported("IVRenderView::DrawTranslucentSurfaces");
    }

    void DrawLineFile(void) override
    {
        Unsupported("IVRenderView::DrawLineFile");
    }

    void DrawLightmaps(IWorldRenderList *pList, int pageId) override
    {
        Unsupported("IVRenderView::DrawLightmaps");
    }

    void ViewSetupVis(bool novis, int numorigins, const Vector origin[]) override
    {
        Unsupported("IVRenderView::ViewSetupVis");
    }

    bool AreAnyLeavesVisible(int *leafList, int nLeaves) override
    {
        if(nLeaves<0 || (nLeaves && !leafList))throw std::runtime_error("Invalid visible leaf list");
        std::vector<uint32_t> areas;areas.reserve(nLeaves);
        for(int i=0;i<nLeaves;++i){const int area=BlueBridge_WorldLeafArea(leafList[i]);
            if(area<0)throw std::runtime_error("Visible leaf outside loaded world");areas.push_back(uint32_t(area));}
        uint32_t visible=0;Need(API().AreasVisible(areas.data(),uint32_t(areas.size()),&visible),"Test native area visibility");
        return visible!=0;
    }

    void VguiPaint(void) override
    {
        BlueBridge_PaintEngineVGUI();
    }

    void ViewDrawFade(byte *color, IMaterial *pMaterial) override
    {
        Unsupported("IVRenderView::ViewDrawFade");
    }

    void OLD_SetProjectionMatrix(float fov, float zNear, float zFar) override
    {
        Unsupported("IVRenderView::OLD_SetProjectionMatrix");
    }

    colorVec GetLightAtPoint(Vector &pos) override
    {
        Unsupported("IVRenderView::GetLightAtPoint");
    }

    int GetViewEntity(void) override
    {
        auto *engine = BlueBridge_GetEngineClient();
        return engine ? engine->GetLocalPlayer() : 0;
    }

    float GetFieldOfView(void) override
    {
        Unsupported("IVRenderView::GetFieldOfView");
    }

    unsigned char **GetAreaBits(void) override
    {
        Need(API().AreaState(0,areaShadow,sizeof(areaShadow),portalShadow,sizeof(portalShadow)),"Read actual area state");
        return &areaPointer;
    }

    void SetFogVolumeState(int nVisibleFogVolume, bool bUseHeightFog) override
    {
        Unsupported("IVRenderView::SetFogVolumeState");
    }

    void InstallBrushSurfaceRenderer(IBrushRenderer *pBrushRenderer) override
    {
        brushRenderer = pBrushRenderer; // SDK 回调地址仅存在于 Bridge。 / SDK callback remains in Bridge.
    }

    void DrawBrushModelShadow(IClientRenderable *pRenderable) override
    {
        Unsupported("IVRenderView::DrawBrushModelShadow");
    }

    bool LeafContainsTranslucentSurfaces(IWorldRenderList *pList, int sortIndex, unsigned long flags) override
    {
        Unsupported("IVRenderView::LeafContainsTranslucentSurfaces");
    }

    bool DoesBoxIntersectWaterVolume(const Vector &mins, const Vector &maxs, int leafWaterDataID) override
    {
        Unsupported("IVRenderView::DoesBoxIntersectWaterVolume");
    }

    void SetAreaState(unsigned char chAreaBits[MAX_AREA_STATE_BYTES],
                      unsigned char chAreaPortalBits[MAX_AREA_PORTAL_STATE_BYTES]) override
    {
        Need(API().AreaState(1,chAreaBits,MAX_AREA_STATE_BYTES,chAreaPortalBits,MAX_AREA_PORTAL_STATE_BYTES),"Store actual client area state");
    }

    void VGui_Paint(int mode) override
    {
        if (mode & 3)
            BlueBridge_PaintEngineVGUI();
    }

    void Push3DView(const CViewSetup &view, int nFlags, ITexture *pRenderTarget,
                    Frustum frustumPlanes) override
    {
        Unsupported("IVRenderView::Push3DView");
    }

    void Push2DView(const CViewSetup &view, int nFlags, ITexture *pRenderTarget,
                    Frustum frustumPlanes) override
    {
        Unsupported("IVRenderView::Push2DView");
    }

    void PopView(Frustum frustumPlanes) override
    {
        Unsupported("IVRenderView::PopView");
    }

    void SetMainView(const Vector &vecOrigin, const QAngle &angles) override
    {
        Unsupported("IVRenderView::SetMainView");
    }

    void ViewSetupVisEx(bool novis, int numorigins, const Vector origin[], unsigned int &returnFlags) override
    {
        Unsupported("IVRenderView::ViewSetupVisEx");
    }

    void OverrideViewFrustum(Frustum custom) override
    {
        Unsupported("IVRenderView::OverrideViewFrustum");
    }

    void DrawBrushModelShadowDepth(IClientEntity *baseentity, model_t *model, const Vector &origin,
                                   const QAngle &angles, ERenderDepthMode DepthMode) override
    {
        Unsupported("IVRenderView::DrawBrushModelShadowDepth");
    }

    void UpdateBrushModelLightmap(model_t *model, IClientRenderable *pRenderable) override
    {
        Unsupported("IVRenderView::UpdateBrushModelLightmap");
    }

    void BeginUpdateLightmaps(void) override
    {
        Unsupported("IVRenderView::BeginUpdateLightmaps");
    }

    void EndUpdateLightmaps(void) override
    {
        Unsupported("IVRenderView::EndUpdateLightmaps");
    }

    void OLD_SetOffCenterProjectionMatrix(float fov, float zNear, float zFar, float flAspectRatio,
                                          float flBottom, float flTop, float flLeft, float flRight) override
    {
        Unsupported("IVRenderView::OLD_SetOffCenterProjectionMatrix");
    }

    void OLD_SetProjectionMatrixOrtho(float left, float top, float right, float bottom, float zNear,
                                      float zFar) override
    {
        Unsupported("IVRenderView::OLD_SetProjectionMatrixOrtho");
    }

    void Push3DView(const CViewSetup &view, int nFlags, ITexture *pRenderTarget, Frustum frustumPlanes,
                    ITexture *pDepthTexture) override
    {
        Unsupported("IVRenderView::Push3DView");
    }

    void GetMatricesForView(const CViewSetup &view, VMatrix *pWorldToView, VMatrix *pViewToProjection,
                            VMatrix *pWorldToProjection, VMatrix *pWorldToPixels) override
    {
        Unsupported("IVRenderView::GetMatricesForView");
    }

    void DrawBrushModelEx(IClientEntity *baseentity, model_t *model, const Vector &origin,
                          const QAngle &angles, DrawBrushModelMode_t mode) override
    {
        Unsupported("IVRenderView::DrawBrushModelEx");
    }
};
static_assert(!std::is_abstract_v<IVRenderViewAdapter>);

IVModelRenderAdapter models;
IVRenderViewAdapter view;
} // namespace
bool BlueBridge_InitializeClientScene()
{
    try
    {
        State();
        if (BlueBridge_RegisterSourceTestInterface(VENGINE_HUDMODEL_INTERFACE_VERSION, &models) != 1u)
            return false;
        if (BlueBridge_RegisterSourceTestInterface(VENGINE_RENDERVIEW_INTERFACE_VERSION, &view) != 1u)
        {
            BlueBridge_UnregisterSourceTestInterface(VENGINE_HUDMODEL_INTERFACE_VERSION, &models);
            return false;
        }
        return true;
    }
    catch (const std::exception &e)
    {
        BlueTier0Binding::Get().WriteText(BlueTier0LogLevel::Error, "Scene init", e.what());
        return false;
    }
}
void BlueBridge_ShutdownClientScene()
{
    BlueBridge_UnregisterSourceTestInterface(VENGINE_HUDMODEL_INTERFACE_VERSION, &models);
    BlueBridge_UnregisterSourceTestInterface(VENGINE_RENDERVIEW_INTERFACE_VERSION, &view);
    for (auto &[id, shadow] : instances)
        API().Release(id);
    instances.clear();
    API().Blend(1);
    const float white[3]{1, 1, 1};
    API().Color(white);
    API().Lighting(0);
    forcedMaterial = nullptr;
    brushRenderer = nullptr;
    overrideType = OVERRIDE_NORMAL;
}
