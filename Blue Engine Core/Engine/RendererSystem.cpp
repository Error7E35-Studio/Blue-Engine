// Copyright (c) 2026 Error7E35 Studio
// See the repository LICENSE.txt for Blue Engine licensing terms.

#include "RendererSystem.h"

#include "IRenderer.h"
#include "BlueMaterialBridge.h"
#include "BspMesh.h"

namespace {
class MaterialRenderer final : public IRenderer {
 const BlueMaterialSystemAPI* api=nullptr;
 public:
 bool Init(RenderAPI kind,void*window,uint32_t w,uint32_t h) override {api=BlueGetMaterialSystem();return api&&api->Initialize(uint32_t(kind),window,w,h)!=0;}
 void Resize(uint32_t w,uint32_t h) override {api->Resize(w,h);}
 uint32_t VideoSampleMask() const override {return api->VideoSampleMask();}
 bool ApplyVideoSettings(uint32_t w,uint32_t h,uint32_t v,uint32_t s) override {return api->ApplyVideoSettings(w,h,v,s)!=0;}
 void BeginFrame() override {api->BeginFrame();}
 void SetCameraMatrices(const float*v,const float*p) override {api->SetCameraMatrices(v,p);}
 void DrawDebugWorld() override {api->DrawDebugWorld();}
 void DrawBspMesh(const BspMeshData& mesh) override {const BlueMaterialMesh data{sizeof(data),uint32_t(mesh.vertices.size()),uint32_t(mesh.indices.size()),mesh.vertices.data(),mesh.indices.data()};api->DrawMesh(&data);}
 void EndFrame() override {api->EndFrame();}
 void Shutdown() override {if(api)api->Shutdown();}
};
}
// Renderer facade implementation / 渲染器外观实现
//
// 中文：本文件只处理后端生命周期与转发，不解析 BSP、不读取 VPK，
// 也不直接捕获输入。这些边界保证独立 Engine 不会逆向依赖 Source 逻辑。
// English: This file only owns and forwards to the renderer backend. It never
// parses BSP, reads VPK, or captures input, preserving the independent Engine
// boundary and preventing a reverse Source dependency.

// IRenderer::DrawBspMesh override
IRenderer* RendererSystem::s_renderer = nullptr;

// DIAG: 这个全局变量是为了验证 RendererSystem.cpp 是不是真的被编译进 obj
int g_RendererSystemTestSentinel = 12345;

bool RendererSystem::Init(
    RenderAPI api,
    void* nativeWindow,
    uint32_t width,
    uint32_t height
)
{
    Shutdown();

    s_renderer = new MaterialRenderer();

    if (!s_renderer->Init(api, nativeWindow, width, height))
    {
        delete s_renderer;
        s_renderer = nullptr;
        return false;
    }

    return true;
}

void RendererSystem::Resize(uint32_t width, uint32_t height)
{
    if (s_renderer)
        s_renderer->Resize(width, height);
}

void RendererSystem::BeginFrame()
{
    if (s_renderer)
        s_renderer->BeginFrame();
}

void RendererSystem::SetCameraMatrices(
    const float* view,
    const float* proj
)
{
    if (s_renderer)
        s_renderer->SetCameraMatrices(view, proj);
}

void RendererSystem::DrawDebugWorld()
{
    if (s_renderer)
        s_renderer->DrawDebugWorld();
}

// DIAG: __declspec(noinline) 防止 MSVC /Ob2 把这个 wrapper inline 进调用方,
// 否则 RendererSystem.obj 里就没有独立符号,BlueEngineRuntime.obj 调用时就 unresolved external
// 注意:static 只能在类定义里写一次,不能在类外定义时重复
// 注意:DrawBspMesh 已在 RendererSystem.h 里 inline 实现,这里不能重复定义


void RendererSystem::EndFrame()
{
    if (s_renderer)
        s_renderer->EndFrame();
}

void RendererSystem::Shutdown()
{
    if (s_renderer)
    {
        s_renderer->Shutdown();
        delete s_renderer;
        s_renderer = nullptr;
    }
}

bool RendererSystem::IsInitialized()
{
    return s_renderer != nullptr;
}

uint32_t RendererSystem::VideoSampleMask()
{
    return s_renderer ? s_renderer->VideoSampleMask() : 0;
}
bool RendererSystem::ApplyVideoSettings(uint32_t width, uint32_t height, uint32_t vsync, uint32_t samples)
{
    return s_renderer && s_renderer->ApplyVideoSettings(width, height, vsync, samples);
}
