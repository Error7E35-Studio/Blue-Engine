// Copyright (c) 2026 Error7E35 Studio
// See the repository LICENSE.txt for Blue Engine licensing terms.

// 独立的二维提交队列；不持有 VGUI/Source 对象。
// Independent 2D submission queue; no VGUI/Source objects are retained.
#include "BlueUIAPI.h"
#include "BlueUICanvasInternal.h"
#include <algorithm>
#include <array>
#include <bgfx/bgfx.h>
#include <bx/math.h>
#include <cmath>
#include <cstring>
#include <map>
#include <memory>
#include <mutex>
#include <set>
#include <vector>

// 字节数组头文件依赖上方已经声明的 uint8_t。
// The byte-array headers require uint8_t from the headers above.
#include "../bgfx/source-build/upstream/bgfx/examples/common/imgui/fs_ocornut_imgui.bin.h"
#include "../bgfx/source-build/upstream/bgfx/examples/common/imgui/vs_ocornut_imgui.bin.h"

namespace
{
constexpr uint16_t UIView = 250;
constexpr uint32_t MaxVertices = 1000000, MaxTextureSide = 4096;
struct Texture
{
    uint32_t width, height, linear;
    uint64_t serial;
    std::vector<uint8_t> bytes;
};
struct Draw
{
    std::shared_ptr<const Texture> texture;
    std::vector<BlueUIVertex> vertices;
    std::vector<uint32_t> indices;
    BlueUIRect clip;
    bool additive;
};
struct Canvas
{
    std::map<uint32_t, std::shared_ptr<Texture>> textures;
    std::shared_ptr<const std::vector<Draw>> front = std::make_shared<const std::vector<Draw>>();
    std::vector<Draw> back;
    uint32_t nextTexture = 1;
    uint64_t vertexCount = 0;
    bool recording = false;
};
struct GPUTexture
{
    std::weak_ptr<const Texture> owner;
    bgfx::TextureHandle handle;
};
std::mutex mutex;
std::map<uint64_t, Canvas> canvases;
std::map<uint64_t, GPUTexture> gpuTextures;
uint64_t nextCanvas = 1, nextSerial = 1;
bgfx::ProgramHandle program = BGFX_INVALID_HANDLE;
bgfx::UniformHandle sampler = BGFX_INVALID_HANDLE;
bgfx::VertexLayout layout;
bgfx::DynamicVertexBufferHandle geometryVertices = BGFX_INVALID_HANDLE;
bgfx::DynamicIndexBufferHandle geometryIndices = BGFX_INVALID_HANDLE;
bool ready = false;
uint32_t viewportWidth = 0, viewportHeight = 0;
BlueUIResult __cdecl GetViewport(uint32_t *w, uint32_t *h)
{
    if (!w || !h)
        return BlueUIResult::InvalidArgument;
    std::lock_guard<std::mutex> lock(mutex);
    *w = viewportWidth;
    *h = viewportHeight;
    return viewportWidth && viewportHeight ? BlueUIResult::Ok : BlueUIResult::Failed;
}
template <class F> BlueUIResult Use(uint64_t id, F fn)
{
    std::lock_guard<std::mutex> lock(mutex);
    auto it = canvases.find(id);
    if (it == canvases.end())
        return BlueUIResult::InvalidHandle;
    try
    {
        return fn(it->second);
    }
    catch (...)
    {
        return BlueUIResult::Failed;
    }
}
BlueUIResult __cdecl Create(uint64_t *id)
{
    if (!id)
        return BlueUIResult::InvalidArgument;
    std::lock_guard<std::mutex> lock(mutex);
    try
    {
        if (!nextCanvas)
            return BlueUIResult::Failed;
        const auto n = nextCanvas++;
        canvases.emplace(n, Canvas{});
        *id = n;
        return BlueUIResult::Ok;
    }
    catch (...)
    {
        return BlueUIResult::Failed;
    }
}
BlueUIResult __cdecl Destroy(uint64_t id)
{
    std::lock_guard<std::mutex> lock(mutex);
    return canvases.erase(id) ? BlueUIResult::Ok : BlueUIResult::InvalidHandle;
}
BlueUIResult __cdecl Begin(uint64_t id)
{
    return Use(id, [](Canvas &c) {
        if (c.recording)
            return BlueUIResult::Busy;
        c.back.clear();
        c.vertexCount = 0;
        c.recording = true;
        return BlueUIResult::Ok;
    });
}
BlueUIResult __cdecl Commit(uint64_t id)
{
    return Use(id, [](Canvas &c) {
        if (!c.recording)
            return BlueUIResult::Busy;
        // 发布不可变帧，渲染线程只借用快照，不再复制控制台的全部顶点数组。
        // Publish an immutable frame; rendering borrows it instead of deep-copying console geometry.
        auto next = std::make_shared<std::vector<Draw>>();
        next->swap(c.back);
        c.front = std::move(next);
        c.recording = false;
        return BlueUIResult::Ok;
    });
}
BlueUIResult __cdecl Abort(uint64_t id)
{
    return Use(id, [](Canvas &c) {
        c.back.clear();
        c.recording = false;
        return BlueUIResult::Ok;
    });
}
BlueUIResult __cdecl SetTexture(uint64_t id, uint32_t *textureId, uint32_t w, uint32_t h, const uint8_t *data,
                                uint32_t linear)
{
    return Use(id, [&](Canvas &c) {
        if (!textureId || !data || !w || !h || w > MaxTextureSide || h > MaxTextureSide || linear > 1)
            return BlueUIResult::InvalidArgument;
        if (*textureId && !c.textures.contains(*textureId))
            return BlueUIResult::InvalidHandle;
        if ((!*textureId && c.nextTexture == UINT32_MAX) || !nextSerial)
            return BlueUIResult::Failed;
        auto t = std::make_shared<Texture>();
        t->width = w;
        t->height = h;
        t->linear = linear;
        t->serial = nextSerial++;
        t->bytes.assign(data, data + size_t(w) * h * 4);
        const auto n = *textureId ? *textureId : c.nextTexture++;
        c.textures[n] = std::move(t);
        *textureId = n;
        // 每次更新生成不可变版本，已提交的绘制继续使用原像素。
        // Updates create immutable versions; previous draws keep their original pixels.
        return BlueUIResult::Ok;
    });
}
BlueUIResult __cdecl RemoveTexture(uint64_t id, uint32_t texture)
{
    return Use(id,
               [&](Canvas &c) { return c.textures.erase(texture) ? BlueUIResult::Ok : BlueUIResult::InvalidHandle; });
}
BlueUIResult __cdecl Submit(uint64_t id, uint32_t texture, const BlueUIVertex *v, uint32_t nv, const uint32_t *ix,
                            uint32_t ni, BlueUIRect clip, uint32_t additive)
{
    return Use(id, [&](Canvas &c) {
        if (!c.recording)
            return BlueUIResult::Busy;
        if (!v || !ix || !nv || !ni || ni % 3 || nv > MaxVertices || ni > MaxVertices * 3 ||
            c.vertexCount + nv > MaxVertices || additive > 1)
            return BlueUIResult::InvalidArgument;
        auto t = c.textures.find(texture);
        if (t == c.textures.end())
            return BlueUIResult::InvalidHandle;
        for (uint32_t i = 0; i < nv; ++i)
            if (!std::isfinite(v[i].x) || !std::isfinite(v[i].y) || !std::isfinite(v[i].u) || !std::isfinite(v[i].v))
                return BlueUIResult::InvalidArgument;
        for (uint32_t i = 0; i < ni; ++i)
            if (ix[i] >= nv)
                return BlueUIResult::InvalidArgument;
        if (clip.right <= clip.left || clip.bottom <= clip.top)
            return BlueUIResult::Ok;
        // 仅合并相邻且绘制状态完全相同的命令，保留透明 UI 的覆盖顺序。
        // Merge adjacent identical states only; preserve transparent UI painter order.
        if (!c.back.empty())
        {
            auto &previous = c.back.back();
            if (previous.texture == t->second && previous.additive == (additive != 0) &&
                previous.clip.left == clip.left && previous.clip.top == clip.top && previous.clip.right == clip.right &&
                previous.clip.bottom == clip.bottom && previous.indices.size() + ni <= MaxVertices * 3)
            {
                const auto base = uint32_t(previous.vertices.size());
                previous.vertices.insert(previous.vertices.end(), v, v + nv);
                for (uint32_t i = 0; i < ni; ++i)
                    previous.indices.push_back(base + ix[i]);
                c.vertexCount += nv;
                return BlueUIResult::Ok;
            }
        }
        Draw d{t->second, {v, v + nv}, {ix, ix + ni}, clip, additive != 0};
        c.back.push_back(std::move(d));
        c.vertexCount += nv;
        return BlueUIResult::Ok;
    });
}
const BlueUICanvasAPI api{1,          sizeof(BlueUICanvasAPI), GetViewport, Create, Destroy, Begin, Commit, Abort,
                          SetTexture, RemoveTexture,           Submit};
} // namespace
extern "C" __declspec(dllexport)
const BlueUICanvasAPI *__cdecl BlueEngine_GetUICanvasAPI(uint32_t version, uint32_t size)
{
    return version == 1 && size == sizeof(api) ? &api : nullptr;
}

bool BlueUIInitializeGPU()
{
    if (ready)
        return true;
    // DX12 使用 DXIL，DX11 使用 DXBC。二者均来自当前 bgfx 自带的二维着色器。
    // DX12 uses DXIL and DX11 uses DXBC from this bgfx version's bundled 2D shaders.
    const auto type = bgfx::getRendererType();
    const uint8_t *vs = nullptr, *fs = nullptr;
    uint32_t nvs = 0, nfs = 0;
#define BLUE_SHADER_PAIR(suffix)                                                                                       \
    vs = vs_ocornut_imgui_##suffix;                                                                                    \
    fs = fs_ocornut_imgui_##suffix;                                                                                    \
    nvs = sizeof(vs_ocornut_imgui_##suffix);                                                                           \
    nfs = sizeof(fs_ocornut_imgui_##suffix)
    switch (type)
    {
    case bgfx::RendererType::Direct3D11: {
        BLUE_SHADER_PAIR(dxbc);
        break;
    }
    case bgfx::RendererType::Direct3D12: {
        BLUE_SHADER_PAIR(dxil);
        break;
    }
    case bgfx::RendererType::Vulkan: {
        BLUE_SHADER_PAIR(spv);
        break;
    }
    case bgfx::RendererType::OpenGL: {
        BLUE_SHADER_PAIR(glsl);
        break;
    }
    default:
        return false;
    }
#undef BLUE_SHADER_PAIR
    auto vertex = bgfx::createShader(bgfx::copy(vs, nvs));
    auto fragment = bgfx::createShader(bgfx::copy(fs, nfs));
    if (!bgfx::isValid(vertex) || !bgfx::isValid(fragment))
    {
        if (bgfx::isValid(vertex))
            bgfx::destroy(vertex);
        if (bgfx::isValid(fragment))
            bgfx::destroy(fragment);
        return false;
    }
    program = bgfx::createProgram(vertex, fragment, true);
    sampler = bgfx::createUniform("s_tex", bgfx::UniformType::Sampler);
    if (!bgfx::isValid(program) || !bgfx::isValid(sampler))
    {
        BlueUIShutdownGPU();
        return false;
    }
    layout.begin()
        .add(bgfx::Attrib::Position, 2, bgfx::AttribType::Float)
        .add(bgfx::Attrib::TexCoord0, 2, bgfx::AttribType::Float)
        .add(bgfx::Attrib::Color0, 4, bgfx::AttribType::Uint8, true)
        .end();
    static_assert(sizeof(BlueUIVertex) == 20);
    bgfx::setViewName(UIView, "Blue VGUI 2D");
    bgfx::setViewMode(UIView, bgfx::ViewMode::Sequential);
    ready = true;
    return true;
}
void BlueUISetViewport(unsigned int width, unsigned int height)
{
    std::lock_guard<std::mutex> lock(mutex);
    viewportWidth = width;
    viewportHeight = height;
}
void BlueUIRenderGPU(unsigned int width, unsigned int height)
{
    if (!ready || !width || !height)
        return;
    std::vector<std::shared_ptr<const std::vector<Draw>>> snapshots;
    {
        std::lock_guard<std::mutex> lock(mutex);
        for (const auto &[id, c] : canvases)
            snapshots.push_back(c.front);
    }
    std::vector<const Draw *> frame;
    for (const auto &snapshot : snapshots)
        for (const auto &draw : *snapshot)
            frame.push_back(&draw);
    float projection[16];
    bx::mtxOrtho(projection, 0, float(width), float(height), 0, 0, 1000, 0, bgfx::getCaps()->homogeneousDepth);
    bgfx::setViewRect(UIView, 0, 0, uint16_t((std::min)(width, 65535u)), uint16_t((std::min)(height, 65535u)));
    bgfx::setViewTransform(UIView, nullptr, projection);
    // 全帧共享两个几何缓冲，避免每个字形都创建/销毁独立 GPU 资源。
    // Share two geometry buffers per frame instead of creating/destroying GPU resources per glyph.
    uint64_t vertexCount = 0, indexCount = 0;
    for (const auto &draw : frame)
    {
        vertexCount += draw->vertices.size();
        indexCount += draw->indices.size();
    }
    if (vertexCount > UINT32_MAX / sizeof(BlueUIVertex) || indexCount > UINT32_MAX / sizeof(uint32_t))
        return;
    if (vertexCount && indexCount)
    {
        std::vector<BlueUIVertex> vertices;
        std::vector<uint32_t> indices;
        vertices.reserve(size_t(vertexCount));
        indices.reserve(size_t(indexCount));
        for (const auto &draw : frame)
        {
            const auto base = uint32_t(vertices.size());
            vertices.insert(vertices.end(), draw->vertices.begin(), draw->vertices.end());
            for (auto index : draw->indices)
                indices.push_back(base + index);
        }
        // 复用可扩容的 GPU 几何缓冲；打开控制台不应每帧创建和销毁两块 GPU 资源。
        // Reuse growable GPU buffers; opening the console must not allocate/destroy them every frame.
        if (!bgfx::isValid(geometryVertices))
            geometryVertices = bgfx::createDynamicVertexBuffer(uint32_t(vertexCount), layout, BGFX_BUFFER_ALLOW_RESIZE);
        if (!bgfx::isValid(geometryIndices))
            geometryIndices =
                bgfx::createDynamicIndexBuffer(uint32_t(indexCount), BGFX_BUFFER_INDEX32 | BGFX_BUFFER_ALLOW_RESIZE);
        if (bgfx::isValid(geometryVertices) && bgfx::isValid(geometryIndices))
        {
            bgfx::update(geometryVertices, 0,
                         bgfx::copy(vertices.data(), uint32_t(vertices.size() * sizeof(BlueUIVertex))));
            bgfx::update(geometryIndices, 0, bgfx::copy(indices.data(), uint32_t(indices.size() * sizeof(uint32_t))));
        }
    }
    // 每帧按唯一裁剪区域复用 bgfx 句柄，控制台每个字形不能重复消耗 rect cache。
    // Reuse per-frame scissor handles; individual console glyphs must not exhaust bgfx's rect cache.
    std::map<std::array<int32_t, 4>, uint16_t> scissors;
    uint32_t nextIndex = 0;
    for (const auto *command : frame)
    {
        const auto &d = *command;
        const auto firstIndex = nextIndex;
        nextIndex += uint32_t(d.indices.size());
        if (!bgfx::isValid(geometryVertices) || !bgfx::isValid(geometryIndices))
            break;
        auto clip = d.clip;
        clip.left = (std::clamp)(clip.left, 0, int32_t(width));
        clip.right = (std::clamp)(clip.right, 0, int32_t(width));
        clip.top = (std::clamp)(clip.top, 0, int32_t(height));
        clip.bottom = (std::clamp)(clip.bottom, 0, int32_t(height));
        if (clip.right <= clip.left || clip.bottom <= clip.top)
            continue;
        auto it = gpuTextures.find(d.texture->serial);
        if (it == gpuTextures.end())
        {
            const auto flags =
                BGFX_SAMPLER_U_CLAMP | BGFX_SAMPLER_V_CLAMP |
                (d.texture->linear ? 0 : BGFX_SAMPLER_MIN_POINT | BGFX_SAMPLER_MAG_POINT | BGFX_SAMPLER_MIP_POINT);
            auto handle = bgfx::createTexture2D(uint16_t(d.texture->width), uint16_t(d.texture->height), false, 1,
                                                bgfx::TextureFormat::RGBA8, flags,
                                                bgfx::copy(d.texture->bytes.data(), uint32_t(d.texture->bytes.size())));
            if (!bgfx::isValid(handle))
                continue;
            it = gpuTextures.emplace(d.texture->serial, GPUTexture{d.texture, handle}).first;
        }
        // 保持原始提交顺序以及每条命令的纹理/裁剪/混合；不按纹理重排 UI。
        // Preserve painter order and per-command texture/clip/blend; never texture-sort UI.
        const std::array<int32_t, 4> clipKey{clip.left, clip.top, clip.right, clip.bottom};
        auto scissor = scissors.find(clipKey);
        if (scissor == scissors.end())
        {
            const auto handle = bgfx::setScissor(uint16_t(clip.left), uint16_t(clip.top),
                                                 uint16_t(clip.right - clip.left), uint16_t(clip.bottom - clip.top));
            scissors.emplace(clipKey, handle);
        }
        else
            bgfx::setScissor(scissor->second);
        bgfx::setVertexBuffer(0, geometryVertices, 0, uint32_t(vertexCount));
        bgfx::setIndexBuffer(geometryIndices, firstIndex, uint32_t(d.indices.size()));
        bgfx::setTexture(0, sampler, it->second.handle);
        bgfx::setState(BGFX_STATE_WRITE_RGB | BGFX_STATE_WRITE_A |
                       (d.additive ? BGFX_STATE_BLEND_FUNC(BGFX_STATE_BLEND_SRC_ALPHA, BGFX_STATE_BLEND_ONE)
                                   : BGFX_STATE_BLEND_ALPHA));
        bgfx::submit(UIView, program);
    }
    frame.clear();
    snapshots.clear();
    for (auto it = gpuTextures.begin(); it != gpuTextures.end();)
        if (it->second.owner.expired())
        {
            bgfx::destroy(it->second.handle);
            it = gpuTextures.erase(it);
        }
        else
            ++it;
}
void BlueUIShutdownGPU()
{
    if (bgfx::isValid(geometryVertices))
        bgfx::destroy(geometryVertices);
    if (bgfx::isValid(geometryIndices))
        bgfx::destroy(geometryIndices);
    geometryVertices = BGFX_INVALID_HANDLE;
    geometryIndices = BGFX_INVALID_HANDLE;
    for (auto &[id, t] : gpuTextures)
        bgfx::destroy(t.handle);
    gpuTextures.clear();
    if (bgfx::isValid(sampler))
        bgfx::destroy(sampler);
    if (bgfx::isValid(program))
        bgfx::destroy(program);
    sampler = BGFX_INVALID_HANDLE;
    program = BGFX_INVALID_HANDLE;
    ready = false;
}
