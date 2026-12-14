// Copyright (c) 2026 Error7E35 Studio (Blue Engine contributions).
// See the repository LICENSE.txt for Blue Engine licensing terms.

// SDK 上下文外壳只在 Bridge；生命周期、暂存数据及可用的渲染状态由 Core 拥有。
// SDK context wrappers stay in Bridge; Core owns lifetime, scratch data and supported rendering state.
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
#include "BlueRenderContextAPI.h"
#include "BlueWorldServiceBinding.h"
#include "Color.h"
#include "materialsystem/imaterialsystem.h"
#include "materialsystem/imaterial.h"
#include "mathlib/vmatrix.h"
#include <cstdarg>
#include <cstdio>
#include <memory>
#include <stdexcept>
#include <string>
#include <type_traits>
uint64_t BlueBridge_GetNativeMaterialHandle(IMaterial*);
namespace
{
const BlueRenderContextAPI &API()
{
    return BlueWorldServiceBinding::Acquire<BlueRenderContextAPI>("BlueEngine_GetRenderContextAPI", 1);
}
void Need(BlueEntityResult r)
{
    if (r != BlueEntityResult::Ok)
        throw std::runtime_error("Native render-context status=" + std::to_string(uint32_t(r)));
}
[[noreturn]] void Unsupported(const char *method)
{
    BlueTier0Binding::Get().WriteText(BlueTier0LogLevel::Error, "RenderContext", method);
    throw std::runtime_error(std::string(method) + ": renderer operation is not implemented.");
}
class Context final : public IMatRenderContext
{
    uint64_t id = 0;
    BlueRenderContextState State() const
    {
        BlueRenderContextState s{};
        s.size = sizeof(s);
        Need(API().Read(id, &s));
        return s;
    }
    int Ref(int delta)
    {
        uint32_t refs = 0;
        Need(API().Reference(id, delta, &refs));
        return int(refs);
    }
    void Tone(uint32_t operation, float scale)
    {
        const float values[]{scale, scale, scale};
        Need(API().Tone(id, operation, values));
    }

  public:
    uint64_t BoundMaterial() const { return State().material; }
    Context()
    {
        Need(API().Create(&id));
    }
    ~Context()
    {
        const auto result = API().Destroy(id);
        if (result != BlueEntityResult::Ok)
            BlueTier0Binding::Get().WriteText(
                BlueTier0LogLevel::Error, "RenderContext",
                "Context shutdown has outstanding references, scopes or render-data locks.");
    }
    int AddRef() override
    {
        return Ref(1);
    }
    int Release() override
    {
        return Ref(-1);
    }
    void BeginRender() override
    {
        Need(API().Scope(id, 1));
    }

    void EndRender() override
    {
        Need(API().Scope(id, 0));
    }

    void Flush(bool flushHardware) override
    {
        if (flushHardware)
            Unsupported(
                "GPU synchronization fence"); // Single-thread CPU state writes are already synchronous.
    }

    void BindLocalCubemap(ITexture *pTexture) override
    {
        if (pTexture)
            Unsupported("Cubemap binding");
    }

    void SetRenderTarget(ITexture *pTexture) override
    {
        if (pTexture)
            Unsupported("Texture render target");
        Need(API().Viewport(id, 3, 0, 0, 0, 0));
    }

    ITexture *GetRenderTarget(void) override
    {
        return nullptr; // The actual target is the backbuffer.
    }

    void GetRenderTargetDimensions(int &width, int &height) const override
    {
        const auto s = State();
        width = int(s.width);
        height = int(s.height);
    }

    void Bind(IMaterial *material, void *proxyData) override
    {
        if(material)material->CallBindProxy(proxyData);
        Need(API().Bind(id,material?BlueBridge_GetNativeMaterialHandle(material):0));
    }

    void BindLightmapPage(int lightmapPageID) override
    {
        Unsupported("IMatRenderContext::BindLightmapPage");
    }

    void DepthRange(float zNear, float zFar) override
    {
        Unsupported("IMatRenderContext::DepthRange");
    }

    void ClearBuffers(bool bClearColor, bool bClearDepth, bool bClearStencil) override
    {
        Need(API().Clear(id, (bClearColor ? BlueClearColor : 0u) | (bClearDepth ? BlueClearDepth : 0u) |
                                 (bClearStencil ? BlueClearStencil : 0u)));
    }

    void ReadPixels(int x, int y, int width, int height, unsigned char *data, ImageFormat dstFormat) override
    {
        Unsupported("IMatRenderContext::ReadPixels");
    }

    void SetAmbientLight(float r, float g, float b) override
    {
        Unsupported("IMatRenderContext::SetAmbientLight");
    }

    void SetLight(int lightNum, const LightDesc_t &desc) override
    {
        Unsupported("IMatRenderContext::SetLight");
    }

    void SetAmbientLightCube(Vector4D cube[6]) override
    {
        Unsupported("IMatRenderContext::SetAmbientLightCube");
    }

    void CopyRenderTargetToTexture(ITexture *pTexture) override
    {
        Unsupported("IMatRenderContext::CopyRenderTargetToTexture");
    }

    void SetFrameBufferCopyTexture(ITexture *pTexture, int textureIndex) override
    {
        Unsupported("IMatRenderContext::SetFrameBufferCopyTexture");
    }

    ITexture *GetFrameBufferCopyTexture(int textureIndex) override
    {
        Unsupported("IMatRenderContext::GetFrameBufferCopyTexture");
    }

    void MatrixMode(MaterialMatrixMode_t matrixMode) override
    {
        Unsupported("IMatRenderContext::MatrixMode");
    }

    void PushMatrix(void) override
    {
        Unsupported("IMatRenderContext::PushMatrix");
    }

    void PopMatrix(void) override
    {
        Unsupported("IMatRenderContext::PopMatrix");
    }

    void LoadMatrix(VMatrix const &matrix) override
    {
        Unsupported("IMatRenderContext::LoadMatrix");
    }

    void LoadMatrix(matrix3x4_t const &matrix) override
    {
        Unsupported("IMatRenderContext::LoadMatrix");
    }

    void MultMatrix(VMatrix const &matrix) override
    {
        Unsupported("IMatRenderContext::MultMatrix");
    }

    void MultMatrix(matrix3x4_t const &matrix) override
    {
        Unsupported("IMatRenderContext::MultMatrix");
    }

    void MultMatrixLocal(VMatrix const &matrix) override
    {
        Unsupported("IMatRenderContext::MultMatrixLocal");
    }

    void MultMatrixLocal(matrix3x4_t const &matrix) override
    {
        Unsupported("IMatRenderContext::MultMatrixLocal");
    }

    void GetMatrix(MaterialMatrixMode_t matrixMode, VMatrix *matrix) override
    {
        Unsupported("IMatRenderContext::GetMatrix");
    }

    void GetMatrix(MaterialMatrixMode_t matrixMode, matrix3x4_t *matrix) override
    {
        Unsupported("IMatRenderContext::GetMatrix");
    }

    void LoadIdentity(void) override
    {
        Unsupported("IMatRenderContext::LoadIdentity");
    }

    void Ortho(double left, double top, double right, double bottom, double zNear, double zFar) override
    {
        Unsupported("IMatRenderContext::Ortho");
    }

    void PerspectiveX(double fovx, double aspect, double zNear, double zFar) override
    {
        Unsupported("IMatRenderContext::PerspectiveX");
    }

    void PickMatrix(int x, int y, int width, int height) override
    {
        Unsupported("IMatRenderContext::PickMatrix");
    }

    void Rotate(float angle, float x, float y, float z) override
    {
        Unsupported("IMatRenderContext::Rotate");
    }

    void Translate(float x, float y, float z) override
    {
        Unsupported("IMatRenderContext::Translate");
    }

    void Scale(float x, float y, float z) override
    {
        Unsupported("IMatRenderContext::Scale");
    }

    void Viewport(int x, int y, int width, int height) override
    {
        Need(API().Viewport(id, 0, x, y, width, height));
    }

    void GetViewport(int &x, int &y, int &width, int &height) const override
    {
        const auto s = State();
        x = s.x;
        y = s.y;
        width = s.viewportWidth;
        height = s.viewportHeight;
    }

    void CullMode(MaterialCullMode_t cullMode) override
    {
        Unsupported("IMatRenderContext::CullMode");
    }

    void SetHeightClipMode(MaterialHeightClipMode_t nHeightClipMode) override
    {
        Unsupported("IMatRenderContext::SetHeightClipMode");
    }

    void SetHeightClipZ(float z) override
    {
        Unsupported("IMatRenderContext::SetHeightClipZ");
    }

    void FogMode(MaterialFogMode_t fogMode) override
    {
        Unsupported("IMatRenderContext::FogMode");
    }

    void FogStart(float fStart) override
    {
        Unsupported("IMatRenderContext::FogStart");
    }

    void FogEnd(float fEnd) override
    {
        Unsupported("IMatRenderContext::FogEnd");
    }

    void SetFogZ(float fogZ) override
    {
        Unsupported("IMatRenderContext::SetFogZ");
    }

    MaterialFogMode_t GetFogMode(void) override
    {
        Unsupported("IMatRenderContext::GetFogMode");
    }

    void FogColor3f(float r, float g, float b) override
    {
        Unsupported("IMatRenderContext::FogColor3f");
    }

    void FogColor3fv(float const *rgb) override
    {
        Unsupported("IMatRenderContext::FogColor3fv");
    }

    void FogColor3ub(unsigned char r, unsigned char g, unsigned char b) override
    {
        Unsupported("IMatRenderContext::FogColor3ub");
    }

    void FogColor3ubv(unsigned char const *rgb) override
    {
        Unsupported("IMatRenderContext::FogColor3ubv");
    }

    void GetFogColor(unsigned char *rgb) override
    {
        Unsupported("IMatRenderContext::GetFogColor");
    }

    void SetNumBoneWeights(int numBones) override
    {
        Unsupported("IMatRenderContext::SetNumBoneWeights");
    }

    IMesh *CreateStaticMesh(VertexFormat_t fmt, const char *pTextureBudgetGroup,
                            IMaterial *pMaterial) override
    {
        Unsupported("IMatRenderContext::CreateStaticMesh");
    }

    void DestroyStaticMesh(IMesh *mesh) override
    {
        Unsupported("IMatRenderContext::DestroyStaticMesh");
    }

    IMesh *GetDynamicMesh(bool buffered, IMesh *pVertexOverride, IMesh *pIndexOverride,
                          IMaterial *pAutoBind) override
    {
        Unsupported("IMatRenderContext::GetDynamicMesh");
    }

    IVertexBuffer *CreateStaticVertexBuffer(VertexFormat_t fmt, int nVertexCount,
                                            const char *pTextureBudgetGroup) override
    {
        Unsupported("IMatRenderContext::CreateStaticVertexBuffer");
    }

    IIndexBuffer *CreateStaticIndexBuffer(MaterialIndexFormat_t fmt, int nIndexCount,
                                          const char *pTextureBudgetGroup) override
    {
        Unsupported("IMatRenderContext::CreateStaticIndexBuffer");
    }

    void DestroyVertexBuffer(IVertexBuffer *) override
    {
        Unsupported("IMatRenderContext::DestroyVertexBuffer");
    }

    void DestroyIndexBuffer(IIndexBuffer *) override
    {
        Unsupported("IMatRenderContext::DestroyIndexBuffer");
    }

    IVertexBuffer *GetDynamicVertexBuffer(int streamID, VertexFormat_t vertexFormat, bool bBuffered) override
    {
        Unsupported("IMatRenderContext::GetDynamicVertexBuffer");
    }

    IIndexBuffer *GetDynamicIndexBuffer(MaterialIndexFormat_t fmt, bool bBuffered) override
    {
        Unsupported("IMatRenderContext::GetDynamicIndexBuffer");
    }

    void BindVertexBuffer(int streamID, IVertexBuffer *pVertexBuffer, int nOffsetInBytes, int nFirstVertex,
                          int nVertexCount, VertexFormat_t fmt, int nRepetitions) override
    {
        Unsupported("IMatRenderContext::BindVertexBuffer");
    }

    void BindIndexBuffer(IIndexBuffer *pIndexBuffer, int nOffsetInBytes) override
    {
        Unsupported("IMatRenderContext::BindIndexBuffer");
    }

    void Draw(MaterialPrimitiveType_t primitiveType, int firstIndex, int numIndices) override
    {
        Unsupported("IMatRenderContext::Draw");
    }

    int SelectionMode(bool selectionMode) override
    {
        Unsupported("IMatRenderContext::SelectionMode");
    }

    void SelectionBuffer(unsigned int *pBuffer, int size) override
    {
        Unsupported("IMatRenderContext::SelectionBuffer");
    }

    void ClearSelectionNames() override
    {
        Unsupported("IMatRenderContext::ClearSelectionNames");
    }

    void LoadSelectionName(int name) override
    {
        Unsupported("IMatRenderContext::LoadSelectionName");
    }

    void PushSelectionName(int name) override
    {
        Unsupported("IMatRenderContext::PushSelectionName");
    }

    void PopSelectionName() override
    {
        Unsupported("IMatRenderContext::PopSelectionName");
    }

    void ClearColor3ub(unsigned char r, unsigned char g, unsigned char b) override
    {
        const uint8_t color[]{r, g, b, 255};
        Need(API().ClearColor(id, color));
    }

    void ClearColor4ub(unsigned char r, unsigned char g, unsigned char b, unsigned char a) override
    {
        const uint8_t color[]{r, g, b, a};
        Need(API().ClearColor(id, color));
    }

    void OverrideDepthEnable(bool bEnable, bool bDepthEnable) override
    {
        Unsupported("IMatRenderContext::OverrideDepthEnable");
    }

    void DrawScreenSpaceQuad(IMaterial *pMaterial) override
    {
        Unsupported("IMatRenderContext::DrawScreenSpaceQuad");
    }

    void SyncToken(const char *pToken) override
    {
        Unsupported("IMatRenderContext::SyncToken");
    }

    float ComputePixelWidthOfSphere(const Vector &origin, float flRadius) override
    {
        Unsupported("IMatRenderContext::ComputePixelWidthOfSphere");
    }

    OcclusionQueryObjectHandle_t CreateOcclusionQueryObject(void) override
    {
        uint64_t token=0;Need(API().Query(id,0,&token,nullptr));return reinterpret_cast<OcclusionQueryObjectHandle_t>(uintptr_t(token));
    }

    void DestroyOcclusionQueryObject(OcclusionQueryObjectHandle_t handle) override
    {
        if(!handle)return;uint64_t token=uintptr_t(handle);Need(API().Query(id,1,&token,nullptr));
    }

    void BeginOcclusionQueryDrawing(OcclusionQueryObjectHandle_t handle) override
    {
        uint64_t token=uintptr_t(handle);Need(API().Query(id,2,&token,nullptr));
    }

    void EndOcclusionQueryDrawing(OcclusionQueryObjectHandle_t handle) override
    {
        uint64_t token=uintptr_t(handle);Need(API().Query(id,3,&token,nullptr));
    }

    int OcclusionQuery_GetNumPixelsRendered(OcclusionQueryObjectHandle_t handle) override
    {
        uint64_t token=uintptr_t(handle);int32_t pixels=-1;Need(API().Query(id,4,&token,&pixels));return pixels;
    }

    void SetFlashlightMode(bool bEnable) override
    {
        Unsupported("IMatRenderContext::SetFlashlightMode");
    }

    void SetFlashlightState(const FlashlightState_t &state, const VMatrix &worldToTexture) override
    {
        Unsupported("IMatRenderContext::SetFlashlightState");
    }

    MaterialHeightClipMode_t GetHeightClipMode() override
    {
        Unsupported("IMatRenderContext::GetHeightClipMode");
    }

    float ComputePixelDiameterOfSphere(const Vector &vecAbsOrigin, float flRadius) override
    {
        Unsupported("IMatRenderContext::ComputePixelDiameterOfSphere");
    }

    void EnableUserClipTransformOverride(bool bEnable) override
    {
        Unsupported("IMatRenderContext::EnableUserClipTransformOverride");
    }

    void UserClipTransform(const VMatrix &worldToView) override
    {
        Unsupported("IMatRenderContext::UserClipTransform");
    }

    bool GetFlashlightMode() const override
    {
        Unsupported("IMatRenderContext::GetFlashlightMode");
    }

    void ResetOcclusionQueryObject(OcclusionQueryObjectHandle_t handle) override
    {
        uint64_t token=uintptr_t(handle);Need(API().Query(id,5,&token,nullptr));
    }

    IMorph *CreateMorph(MorphFormat_t format, const char *pDebugName) override
    {
        Unsupported("IMatRenderContext::CreateMorph");
    }

    void DestroyMorph(IMorph *pMorph) override
    {
        Unsupported("IMatRenderContext::DestroyMorph");
    }

    void BindMorph(IMorph *pMorph) override
    {
        Unsupported("IMatRenderContext::BindMorph");
    }

    void SetFlexWeights(int nFirstWeight, int nCount, const MorphWeight_t *pWeights) override
    {
        Unsupported("IMatRenderContext::SetFlexWeights");
    }

    void ReadPixelsAndStretch(Rect_t *pSrcRect, Rect_t *pDstRect, unsigned char *pBuffer,
                              ImageFormat dstFormat, int nDstStride) override
    {
        Unsupported("IMatRenderContext::ReadPixelsAndStretch");
    }

    void GetWindowSize(int &width, int &height) const override
    {
        const auto s = State();
        width = int(s.width);
        height = int(s.height);
    }

    void DrawScreenSpaceRectangle(IMaterial *pMaterial, int destx, int desty, int width, int height,
                                  float src_texture_x0, float src_texture_y0, float src_texture_x1,
                                  float src_texture_y1, int src_texture_width, int src_texture_height,
                                  void *pClientRenderable, int nXDice, int nYDice) override
    {
        Unsupported("IMatRenderContext::DrawScreenSpaceRectangle");
    }

    void LoadBoneMatrix(int boneIndex, const matrix3x4_t &matrix) override
    {
        Unsupported("IMatRenderContext::LoadBoneMatrix");
    }

    void PushRenderTargetAndViewport() override
    {
        const auto s = State();
        Need(API().Viewport(id, 1, s.x, s.y, s.viewportWidth, s.viewportHeight));
    }

    void PushRenderTargetAndViewport(ITexture *pTexture) override
    {
        const auto s = State();
        if (pTexture)
            Unsupported("Texture render-target stack");
        Need(API().Viewport(id, 1, s.x, s.y, s.viewportWidth, s.viewportHeight));
    }

    void PushRenderTargetAndViewport(ITexture *pTexture, int nViewX, int nViewY, int nViewW,
                                     int nViewH) override
    {
        const auto s = State();
        if (pTexture)
            Unsupported("Texture render-target stack");
        Need(API().Viewport(id, 1, nViewX, nViewY, nViewW, nViewH));
    }

    void PushRenderTargetAndViewport(ITexture *pTexture, ITexture *pDepthTexture, int nViewX, int nViewY,
                                     int nViewW, int nViewH) override
    {
        const auto s = State();
        if (pTexture)
            Unsupported("Texture render-target stack");
        if (pDepthTexture)
            Unsupported("Separate depth texture");
        Need(API().Viewport(id, 1, nViewX, nViewY, nViewW, nViewH));
    }

    void PopRenderTargetAndViewport(void) override
    {
        Need(API().Viewport(id, 2, 0, 0, 0, 0));
    }

    void BindLightmapTexture(ITexture *pLightmapTexture) override
    {
        Unsupported("IMatRenderContext::BindLightmapTexture");
    }

    void CopyRenderTargetToTextureEx(ITexture *pTexture, int nRenderTargetID, Rect_t *pSrcRect,
                                     Rect_t *pDstRect) override
    {
        Unsupported("IMatRenderContext::CopyRenderTargetToTextureEx");
    }

    void CopyTextureToRenderTargetEx(int nRenderTargetID, ITexture *pTexture, Rect_t *pSrcRect,
                                     Rect_t *pDstRect) override
    {
        Unsupported("IMatRenderContext::CopyTextureToRenderTargetEx");
    }

    void PerspectiveOffCenterX(double fovx, double aspect, double zNear, double zFar, double bottom,
                               double top, double left, double right) override
    {
        Unsupported("IMatRenderContext::PerspectiveOffCenterX");
    }

    void SetFloatRenderingParameter(int parm_number, float value) override
    {
        Unsupported("IMatRenderContext::SetFloatRenderingParameter");
    }

    void SetIntRenderingParameter(int parm_number, int value) override
    {
        Unsupported("IMatRenderContext::SetIntRenderingParameter");
    }

    void SetVectorRenderingParameter(int parm_number, Vector const &value) override
    {
        Unsupported("IMatRenderContext::SetVectorRenderingParameter");
    }

    void SetStencilEnable(bool onoff) override
    {
        Unsupported("IMatRenderContext::SetStencilEnable");
    }

    void SetStencilFailOperation(StencilOperation_t op) override
    {
        Unsupported("IMatRenderContext::SetStencilFailOperation");
    }

    void SetStencilZFailOperation(StencilOperation_t op) override
    {
        Unsupported("IMatRenderContext::SetStencilZFailOperation");
    }

    void SetStencilPassOperation(StencilOperation_t op) override
    {
        Unsupported("IMatRenderContext::SetStencilPassOperation");
    }

    void SetStencilCompareFunction(StencilComparisonFunction_t cmpfn) override
    {
        Unsupported("IMatRenderContext::SetStencilCompareFunction");
    }

    void SetStencilReferenceValue(int ref) override
    {
        Unsupported("IMatRenderContext::SetStencilReferenceValue");
    }

    void SetStencilTestMask(uint32 msk) override
    {
        Unsupported("IMatRenderContext::SetStencilTestMask");
    }

    void SetStencilWriteMask(uint32 msk) override
    {
        Unsupported("IMatRenderContext::SetStencilWriteMask");
    }

    void ClearStencilBufferRectangle(int xmin, int ymin, int xmax, int ymax, int value) override
    {
        Unsupported("IMatRenderContext::ClearStencilBufferRectangle");
    }

    void SetRenderTargetEx(int nRenderTargetID, ITexture *pTexture) override
    {
        Unsupported("IMatRenderContext::SetRenderTargetEx");
    }

    void PushCustomClipPlane(const float *pPlane) override
    {
        Unsupported("IMatRenderContext::PushCustomClipPlane");
    }

    void PopCustomClipPlane(void) override
    {
        Unsupported("IMatRenderContext::PopCustomClipPlane");
    }

    void GetMaxToRender(IMesh *pMesh, bool bMaxUntilFlush, int *pMaxVerts, int *pMaxIndices) override
    {
        Unsupported("IMatRenderContext::GetMaxToRender");
    }

    int GetMaxVerticesToRender(IMaterial *pMaterial) override
    {
        Unsupported("IMatRenderContext::GetMaxVerticesToRender");
    }

    int GetMaxIndicesToRender() override
    {
        Unsupported("IMatRenderContext::GetMaxIndicesToRender");
    }

    void DisableAllLocalLights() override
    {
        Unsupported("IMatRenderContext::DisableAllLocalLights");
    }

    int CompareMaterialCombos(IMaterial *pMaterial1, IMaterial *pMaterial2, int lightMapID1,
                              int lightMapID2) override
    {
        Unsupported("IMatRenderContext::CompareMaterialCombos");
    }

    IMesh *GetFlexMesh() override
    {
        Unsupported("IMatRenderContext::GetFlexMesh");
    }

    void SetFlashlightStateEx(const FlashlightState_t &state, const VMatrix &worldToTexture,
                              ITexture *pFlashlightDepthTexture) override
    {
        Unsupported("IMatRenderContext::SetFlashlightStateEx");
    }

    ITexture *GetLocalCubemap() override
    {
        return nullptr; // No cubemap has been bound.
    }

    void ClearBuffersObeyStencil(bool bClearColor, bool bClearDepth) override
    {
        Unsupported("IMatRenderContext::ClearBuffersObeyStencil");
    }

    bool EnableClipping(bool bEnable) override
    {
        Unsupported("IMatRenderContext::EnableClipping");
    }

    void GetFogDistances(float *fStart, float *fEnd, float *fFogZ) override
    {
        Unsupported("IMatRenderContext::GetFogDistances");
    }

    void BeginPIXEvent(unsigned long color, const char *szName) override
    {
        Unsupported("IMatRenderContext::BeginPIXEvent");
    }

    void EndPIXEvent() override
    {
        Unsupported("IMatRenderContext::EndPIXEvent");
    }

    void SetPIXMarker(unsigned long color, const char *szName) override
    {
        Unsupported("IMatRenderContext::SetPIXMarker");
    }

    void BeginBatch(IMesh *pIndices) override
    {
        Unsupported("IMatRenderContext::BeginBatch");
    }

    void BindBatch(IMesh *pVertices, IMaterial *pAutoBind) override
    {
        Unsupported("IMatRenderContext::BindBatch");
    }

    void DrawBatch(int firstIndex, int numIndices) override
    {
        Unsupported("IMatRenderContext::DrawBatch");
    }

    void EndBatch() override
    {
        Unsupported("IMatRenderContext::EndBatch");
    }

    ICallQueue *GetCallQueue() override
    {
        return nullptr; // Native context executes CPU operations on its owning thread, without a queued
                        // proxy.
    }

    void GetWorldSpaceCameraPosition(Vector *pCameraPos) override
    {
        Unsupported("IMatRenderContext::GetWorldSpaceCameraPosition");
    }

    void GetWorldSpaceCameraVectors(Vector *pVecForward, Vector *pVecRight, Vector *pVecUp) override
    {
        Unsupported("IMatRenderContext::GetWorldSpaceCameraVectors");
    }

    void ResetToneMappingScale(float monoscale) override
    {
        Tone(0, monoscale);
    }

    void SetGoalToneMappingScale(float monoscale) override
    {
        Tone(1, monoscale);
    }

    void TurnOnToneMapping() override
    {
        Need(API().Tone(id, 2, nullptr));
    }

    void SetToneMappingScaleLinear(const Vector &scale) override
    {
        const float values[]{scale.x, scale.y, scale.z};
        Need(API().Tone(id, 3, values));
    }

    Vector GetToneMappingScaleLinear(void) override
    {
        const auto s = State();
        return Vector(s.tone[0], s.tone[1], s.tone[2]);
    }

    void SetShadowDepthBiasFactors(float fSlopeScaleDepthBias, float fDepthBias) override
    {
        Unsupported("IMatRenderContext::SetShadowDepthBiasFactors");
    }

    void PerformFullScreenStencilOperation(void) override
    {
        Unsupported("IMatRenderContext::PerformFullScreenStencilOperation");
    }

    void SetLightingOrigin(Vector vLightingOrigin) override
    {
        Unsupported("IMatRenderContext::SetLightingOrigin");
    }

    void SetScissorRect(const int nLeft, const int nTop, const int nRight, const int nBottom,
                        const bool bEnableScissor) override
    {
        Unsupported("IMatRenderContext::SetScissorRect");
    }

    void BeginMorphAccumulation() override
    {
        Unsupported("IMatRenderContext::BeginMorphAccumulation");
    }

    void EndMorphAccumulation() override
    {
        Unsupported("IMatRenderContext::EndMorphAccumulation");
    }

    void AccumulateMorph(IMorph *pMorph, int nMorphCount, const MorphWeight_t *pWeights) override
    {
        Unsupported("IMatRenderContext::AccumulateMorph");
    }

    void PushDeformation(DeformationBase_t const *Deformation) override
    {
        Unsupported("IMatRenderContext::PushDeformation");
    }

    void PopDeformation() override
    {
        Unsupported("IMatRenderContext::PopDeformation");
    }

    int GetNumActiveDeformations() const override
    {
        return 0; // PushDeformation explicitly rejects unsupported work.
    }

    bool GetMorphAccumulatorTexCoord(Vector2D *pTexCoord, IMorph *pMorph, int nVertex) override
    {
        Unsupported("IMatRenderContext::GetMorphAccumulatorTexCoord");
    }

    IMesh *GetDynamicMeshEx(VertexFormat_t vertexFormat, bool bBuffered, IMesh *pVertexOverride,
                            IMesh *pIndexOverride, IMaterial *pAutoBind) override
    {
        Unsupported("IMatRenderContext::GetDynamicMeshEx");
    }

    void FogMaxDensity(float flMaxDensity) override
    {
        Unsupported("IMatRenderContext::FogMaxDensity");
    }

    IMaterial *GetCurrentMaterial() override
    {
        return nullptr; // Material binding is explicitly unsupported until mesh submission is connected.
    }

    int GetCurrentNumBones() const override
    {
        return 0; // No skinned mesh is bound.
    }

    void *GetCurrentProxy() override
    {
        return nullptr;
    }

    void EnableColorCorrection(bool bEnable) override
    {
        Unsupported("IMatRenderContext::EnableColorCorrection");
    }

    ColorCorrectionHandle_t AddLookup(const char *pName) override
    {
        Unsupported("IMatRenderContext::AddLookup");
    }

    bool RemoveLookup(ColorCorrectionHandle_t handle) override
    {
        Unsupported("IMatRenderContext::RemoveLookup");
    }

    void LockLookup(ColorCorrectionHandle_t handle) override
    {
        Unsupported("IMatRenderContext::LockLookup");
    }

    void LoadLookup(ColorCorrectionHandle_t handle, const char *pLookupName) override
    {
        Unsupported("IMatRenderContext::LoadLookup");
    }

    void UnlockLookup(ColorCorrectionHandle_t handle) override
    {
        Unsupported("IMatRenderContext::UnlockLookup");
    }

    void SetLookupWeight(ColorCorrectionHandle_t handle, float flWeight) override
    {
        Unsupported("IMatRenderContext::SetLookupWeight");
    }

    void ResetLookupWeights() override
    {
        // AddLookup 仍明确拒绝，所以此上下文不可能拥有任何 LUT；空集合重置合法。
        // AddLookup still explicitly rejects LUT creation: this context cannot own any lookup weights.
        // Resetting that empty set is valid; this does not claim GPU color correction support.
    }

    void SetResetable(ColorCorrectionHandle_t handle, bool bResetable) override
    {
        Unsupported("IMatRenderContext::SetResetable");
    }

    void SetFullScreenDepthTextureValidityFlag(bool bIsValid) override
    {
        Unsupported("IMatRenderContext::SetFullScreenDepthTextureValidityFlag");
    }

    void SetNonInteractivePacifierTexture(ITexture *pTexture, float flNormalizedX, float flNormalizedY,
                                          float flNormalizedSize) override
    {
        Unsupported("IMatRenderContext::SetNonInteractivePacifierTexture");
    }

    void SetNonInteractiveTempFullscreenBuffer(ITexture *pTexture, MaterialNonInteractiveMode_t mode) override
    {
        Unsupported("IMatRenderContext::SetNonInteractiveTempFullscreenBuffer");
    }

    void EnableNonInteractiveMode(MaterialNonInteractiveMode_t mode) override
    {
        Unsupported("IMatRenderContext::EnableNonInteractiveMode");
    }

    void RefreshFrontBufferNonInteractive() override
    {
        Unsupported("IMatRenderContext::RefreshFrontBufferNonInteractive");
    }

    void *LockRenderData(int nSizeInBytes) override
    {
        if (nSizeInBytes <= 0)
            return nullptr;
        void *pointer = nullptr;
        Need(API().Data(id, uint32_t(nSizeInBytes), &pointer));
        return pointer;
    }

    void UnlockRenderData(void *pData) override
    {
        Need(API().UnlockData(id, pData));
    }

    void AddRefRenderData() override
    {
        Need(API().DataReference(id, 1));
    }

    void ReleaseRenderData() override
    {
        Need(API().DataReference(id, -1));
    }

    bool IsRenderData(const void *pData) const override
    {
        uint32_t found = 0;
        Need(API().IsData(id, pData, &found));
        return found != 0;
    }

    void PrintfVA(char *fmt, va_list vargs) override
    {
        char text[4096]{};
        vsnprintf_s(text, sizeof(text), _TRUNCATE, fmt, vargs);
        BlueTier0Binding::Get().WriteText(BlueTier0LogLevel::Info, "RenderContext", text);
    }

    void Printf(const char *fmt, ...) override
    {
        va_list args;
        va_start(args, fmt);
        char text[4096]{};
        vsnprintf_s(text, sizeof(text), _TRUNCATE, fmt, args);
        va_end(args);
        BlueTier0Binding::Get().WriteText(BlueTier0LogLevel::Info, "RenderContext", text);
    }

    float Knob(char *knobname, float *setvalue) override
    {
        Unsupported("IMatRenderContext::Knob");
    }

    void OverrideAlphaWriteEnable(bool bEnable, bool bAlphaWriteEnable) override
    {
        Unsupported("IMatRenderContext::OverrideAlphaWriteEnable");
    }

    void OverrideColorWriteEnable(bool bOverrideEnable, bool bColorWriteEnable) override
    {
        Unsupported("IMatRenderContext::OverrideColorWriteEnable");
    }

    void ClearBuffersObeyStencilEx(bool bClearColor, bool bClearAlpha, bool bClearDepth) override
    {
        Unsupported("IMatRenderContext::ClearBuffersObeyStencilEx");
    }

    void AsyncCreateTextureFromRenderTarget(ITexture *pSrcRt, const char *pDstName, ImageFormat dstFmt,
                                            bool bGenMips, int nAdditionalCreationFlags,
                                            IAsyncTextureOperationReceiver *pRecipient,
                                            void *pExtraArgs) override
    {
        Unsupported("IMatRenderContext::AsyncCreateTextureFromRenderTarget");
    }

    void FogRadial(bool bRadial) override
    {
        Unsupported("IMatRenderContext::FogRadial");
    }

    bool GetFogRadial() override
    {
        Unsupported("IMatRenderContext::GetFogRadial");
    }
};
static_assert(!std::is_abstract_v<Context>);
std::unique_ptr<Context> context;
} // namespace
IMatRenderContext *BlueBridge_GetMaterialRenderContext()
{
    if (!context)
        context = std::make_unique<Context>();
    context->AddRef();
    return context.get();
}
void BlueBridge_ShutdownMaterialRenderContext()
{
    context.reset();
}
uint64_t BlueBridge_GetBoundMaterialHandle()
{
    return context ? context->BoundMaterial() : 0;
}
