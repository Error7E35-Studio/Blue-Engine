// Copyright (c) 2026 Error7E35 Studio
// See the repository LICENSE.txt for Blue Engine licensing terms.

#include "BlueModelRenderAPI.h"
#include "BlueModelDecalAPI.h"
#include "BlueSceneLightingInternal.h"
#include "BlueWaterRenderAPI.h"
#include "BlueWorldRenderAPI.h"
#include "BlueWorldRenderInternal.h"
#include "../Math/Affine.h"
#include <algorithm>
#include <array>
#include <bx/math.h>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <map>
#include <memory>
#include <thread>
#include <vector>

namespace {
bgfx::ProgramHandle program = BGFX_INVALID_HANDLE, litProgram = BGFX_INVALID_HANDLE;
bgfx::TextureHandle modelWhite = BGFX_INVALID_HANDLE;
bgfx::UniformHandle baseSampler = BGFX_INVALID_HANDLE,
                    lightSampler = BGFX_INVALID_HANDLE,
                    parameters = BGFX_INVALID_HANDLE,
                    tint = BGFX_INVALID_HANDLE, clipPlane = BGFX_INVALID_HANDLE;
// 交错布局让位置、UV 和法线共用一个 GPU stream，避免每次绘制切换额外顶点流。
// Interleave position, UV and normals in one GPU stream instead of binding a second stream per draw.
struct RenderVertex { float position[3],uv[2],lightUV[2],normal[3]; };
bgfx::VertexLayout layout;
struct SampleTexture { uint32_t width,height,format,flags;std::vector<uint8_t> bytes; };
const std::thread::id owner = std::this_thread::get_id();
struct Scene {
  std::vector<SampleTexture> samples;
  std::vector<RenderVertex> cpuVertices;
  std::vector<uint32_t> cpuIndices;
  bgfx::VertexBufferHandle vertices = BGFX_INVALID_HANDLE;
  bgfx::IndexBufferHandle indices = BGFX_INVALID_HANDLE;
  std::vector<bgfx::TextureHandle> textures;
  std::vector<bool> textureCubes;
  std::vector<BlueWorldRenderMaterial> materials;
  std::vector<BlueWorldRenderDraw> draws;
  std::vector<float> drawHeights;
  std::vector<std::array<float, 6>> drawBounds;
  uint64_t frames = 0;
  ~Scene() {
    if (bgfx::isValid(vertices))
      bgfx::destroy(vertices);
    if (bgfx::isValid(indices))
      bgfx::destroy(indices);
    for (auto texture : textures)
      if (bgfx::isValid(texture))
        bgfx::destroy(texture);
  }
};
std::unique_ptr<Scene> scene;
// clang-format off
#include "BlueSceneLighting.inl"
#include "BlueModelRender.inl"
// clang-format on
void DrawWorldPass(const float *view, const float *projection,
                   uint16_t worldView, const float *clip, uint16_t width,
                   uint16_t height, bool drawSky);
#include "BlueWaterRender.inl"
uint32_t __cdecl Replace(const BlueWorldRenderPacket *p) {
  if (std::this_thread::get_id() != owner || !bgfx::isValid(program) || !p ||
      p->size != sizeof(*p) || !p->vertices || !p->indices || !p->textures ||
      !p->materials || !p->draws || !p->vertexCount || !p->indexCount ||
      !p->drawCount || p->vertexCount > 10000000 || p->indexCount > 30000000 ||
      p->textureCount > 3000 || !p->textureCount)
    return 0;
  try {
    for (uint32_t i = 0; i < p->vertexCount; ++i) {
      const auto &v = p->vertices[i];
      for (float n : v.position)
        if (!std::isfinite(n))
          return 0;
      for (float n : v.uv)
        if (!std::isfinite(n))
          return 0;
      for (float n : v.lightUV)
        if (!std::isfinite(n))
          return 0;
    }
    for (uint32_t i = 0; i < p->indexCount; ++i)
      if (p->indices[i] >= p->vertexCount)
        return 0;
    for (uint32_t i = 0; i < p->materialCount; ++i)
      if (p->materials[i].texture >= p->textureCount ||
          !std::isfinite(p->materials[i].alpha) ||
          !std::isfinite(p->materials[i].alphaReference))
        return 0;
    for (uint32_t i = 0; i < p->drawCount; ++i) {
      const auto &d = p->draws[i];
      if (!d.indexCount || d.firstIndex > p->indexCount ||
          d.indexCount > p->indexCount - d.firstIndex || d.indexCount % 3 ||
          d.material >= p->materialCount || d.lightmap >= p->textureCount)
        return 0;
    }
    auto next = std::make_unique<Scene>();
    const bgfx::TextureFormat::Enum formats[]{
        bgfx::TextureFormat::RGBA8, bgfx::TextureFormat::BC1,
        bgfx::TextureFormat::BC2, bgfx::TextureFormat::BC3};
    for (uint32_t i = 0; i < p->textureCount; ++i) {
      const auto &t = p->textures[i];
      if (!t.data || !t.bytes || !t.width || !t.height || t.width > 8192 ||
          t.height > 8192 || t.format > 3 || !t.mips || t.mips > 14)
        return 0;
      const bool cube = (t.flags & BlueWorldCubeTexture) != 0;
      if (cube && t.width != t.height)
        return 0;
      uint64_t expected = 0;
      uint32_t w = t.width, h = t.height;
      for (uint32_t mip = 0; mip < t.mips; ++mip) {
        expected += t.format ? uint64_t((w + 3) / 4) * ((h + 3) / 4) *
                                   (t.format == BlueWorldBC1 ? 8 : 16)
                             : uint64_t(w) * h * 4;
        w = (std::max)(1u, w / 2);
        h = (std::max)(1u, h / 2);
      }
      // bgfx 接受完整 mip 链或单层，不把不完整链当成完整纹理读取。
      // bgfx accepts a full chain or one level; never read a partial chain as
      // complete.
      const uint32_t full =
          uint32_t(std::floor(std::log2((std::max)(t.width, t.height)))) + 1;
      if (cube)
        expected *= 6;
      if (expected != t.bytes || (t.mips != 1 && t.mips != full))
        return 0;
      next->samples.push_back({t.width,t.height,t.format,t.flags,std::vector<uint8_t>(t.data,t.data+t.bytes)});
      uint64_t flags = 0;
      if (t.flags & 1)
        flags |= BGFX_SAMPLER_MIN_POINT | BGFX_SAMPLER_MAG_POINT |
                 BGFX_SAMPLER_MIP_POINT;
      if (t.flags & 4)
        flags |= BGFX_SAMPLER_U_CLAMP;
      if (t.flags & 8)
        flags |= BGFX_SAMPLER_V_CLAMP;
      if (!bgfx::isTextureValid(0, cube, 1, formats[t.format], flags))
        return 0;
      auto handle =
          cube ? bgfx::createTextureCube(uint16_t(t.width), t.mips > 1, 1,
                                         formats[t.format], flags,
                                         bgfx::copy(t.data, t.bytes))
               : bgfx::createTexture2D(uint16_t(t.width), uint16_t(t.height),
                                       t.mips > 1, 1, formats[t.format], flags,
                                       bgfx::copy(t.data, t.bytes));
      if (!bgfx::isValid(handle))
        return 0;
      next->textures.push_back(handle);
      next->textureCubes.push_back(cube);
    }
    next->indices = bgfx::createIndexBuffer(bgfx::copy(p->indices,p->indexCount*4),BGFX_BUFFER_INDEX32);
    if(!bgfx::isValid(next->indices))return 0;
    // 世界顶点在 BSP 面之间不共享，因此面积加权三角法线不会跨硬边平滑。
    // BSP faces do not share imported vertices; area weighting preserves hard
    // face edges.
    std::vector<float> normals(size_t(p->vertexCount) * 3, 0.f);
    for (uint32_t triangle = 0; triangle < p->indexCount; triangle += 3) {
      const auto *a = p->vertices[p->indices[triangle]].position;
      const auto *b = p->vertices[p->indices[triangle + 1]].position;
      const auto *c = p->vertices[p->indices[triangle + 2]].position;
      const float u[]{b[0] - a[0], b[1] - a[1], b[2] - a[2]},
          v[]{c[0] - a[0], c[1] - a[1], c[2] - a[2]};
      const float n[]{u[1] * v[2] - u[2] * v[1], u[2] * v[0] - u[0] * v[2],
                      u[0] * v[1] - u[1] * v[0]};
      for (uint32_t corner = 0; corner < 3; ++corner)
        for (int axis = 0; axis < 3; ++axis)
          normals[size_t(p->indices[triangle + corner]) * 3 + axis] += n[axis];
    }
    for (uint32_t vertex = 0; vertex < p->vertexCount; ++vertex) {
      float *n = normals.data() + size_t(vertex) * 3;
      const float length = std::sqrt(n[0] * n[0] + n[1] * n[1] + n[2] * n[2]);
      if (length > 0)
        for (int axis = 0; axis < 3; ++axis)
          n[axis] /= length;
      else
        n[2] = 1;
    }
    std::vector<RenderVertex> vertexData(p->vertexCount);
    for(uint32_t i=0;i<p->vertexCount;++i)
    {
      std::copy_n(p->vertices[i].position,3,vertexData[i].position);
      std::copy_n(p->vertices[i].uv,2,vertexData[i].uv);
      std::copy_n(p->vertices[i].lightUV,2,vertexData[i].lightUV);
      std::copy_n(normals.data()+size_t(i)*3,3,vertexData[i].normal);
    }
    next->cpuVertices=vertexData;
    next->cpuIndices.assign(p->indices,p->indices+p->indexCount);
    next->vertices=bgfx::createVertexBuffer(bgfx::copy(vertexData.data(),uint32_t(vertexData.size()*sizeof(RenderVertex))),layout);
    if(!bgfx::isValid(next->vertices))return 0;
    next->materials.assign(p->materials, p->materials + p->materialCount);
    next->draws.assign(p->draws, p->draws + p->drawCount);
    for (const auto &draw : next->draws) {
      const float z = p->vertices[p->indices[draw.firstIndex]].position[2];
      next->drawHeights.push_back(z);
      const auto *first = p->vertices[p->indices[draw.firstIndex]].position;
      std::array<float, 6> bounds{first[0], first[1], first[2],
                                  first[0], first[1], first[2]};
      for (uint32_t i = draw.firstIndex; i < draw.firstIndex + draw.indexCount;
           ++i)
        for (int axis = 0; axis < 3; ++axis) {
          const float value = p->vertices[p->indices[i]].position[axis];
          bounds[axis] = (std::min)(bounds[axis], value);
          bounds[axis + 3] = (std::max)(bounds[axis + 3], value);
        }
      next->drawBounds.push_back(bounds);
      if (next->materials[draw.material].flags & BlueWorldWater)
        for (uint32_t index = draw.firstIndex;
             index < draw.firstIndex + draw.indexCount; ++index)
          if (std::abs(p->vertices[p->indices[index]].position[2] - z) > .01f)
            return 0; // 倾斜水面需要独立平面实现 / Sloped water requires a
                      // separate plane path.
    }
    WaterGPU::Clear();
    scene.swap(next);
    std::printf("[WorldMaterials] GPU scene uploaded: %u textures, %u "
                "materials, %u batches, "
                "%u vertices\n",
                p->textureCount, p->materialCount, p->drawCount,
                p->vertexCount);
    return 1;
  } catch (...) {
    return 0;
  }
}
uint32_t __cdecl Read(BlueWorldRenderStatus *output) {
  if (std::this_thread::get_id() != owner || !output ||
      output->size != sizeof(*output))
    return 0;
  *output = {sizeof(*output)};
  if (scene) {
    output->ready = 1;
    output->textures = uint32_t(scene->textures.size());
    output->materials = uint32_t(scene->materials.size());
    output->draws = uint32_t(scene->draws.size());
    output->presentedFrames = scene->frames;
  }
  return 1;
}
uint32_t __cdecl Capture(const char *path) {
  if (std::this_thread::get_id() != owner || !bgfx::isValid(program) || !path ||
      !*path)
    return 0;
  bgfx::requestScreenShot(BGFX_INVALID_HANDLE, path);
  return 1;
}
const BlueWorldRenderAPI api{sizeof(api),          1,    Replace,
                             BlueWorldRenderClear, Read, Capture};
} // namespace
extern "C" __declspec(dllexport)
const BlueWorldRenderAPI *__cdecl BlueEngine_GetWorldRenderAPI(uint32_t version,
                                                               uint32_t size) {
  return version == 1 && size == sizeof(api) ? &api : nullptr;
}
extern "C" __declspec(dllexport)
const BlueModelRenderAPI *__cdecl BlueEngine_GetModelRenderAPI(uint32_t version,
                                                               uint32_t size) {
  return version == 1 && size == sizeof(ModelGPU::api) ? &ModelGPU::api
                                                       : nullptr;
}
extern "C" __declspec(dllexport)
const BlueModelDecalAPI *__cdecl BlueEngine_GetModelDecalAPI(uint32_t version,uint32_t size){
  return version==1&&size==sizeof(ModelGPU::decalAPI)?&ModelGPU::decalAPI:nullptr;
}
extern "C" __declspec(dllexport)
const BlueWaterRenderAPI *__cdecl BlueEngine_GetWaterRenderAPI(uint32_t version,
                                                               uint32_t size) {
  return version == 1 && size == sizeof(WaterGPU::api) ? &WaterGPU::api
                                                       : nullptr;
}
void BlueWorldRenderInitialize(bgfx::ProgramHandle shader,
                               bgfx::ProgramHandle waterProgram, bgfx::ProgramHandle lightProgram) {
  program = shader;
  litProgram = lightProgram;
  WaterGPU::Initialize(waterProgram);
  SceneLighting::Initialize();
  const uint8_t white[]{255, 255, 255, 255};
  modelWhite = bgfx::createTexture2D(1, 1, false, 1, bgfx::TextureFormat::RGBA8,
                                     0, bgfx::copy(white, 4));
  layout.begin()
      .add(bgfx::Attrib::Position, 3, bgfx::AttribType::Float)
      .add(bgfx::Attrib::TexCoord0, 2, bgfx::AttribType::Float)
      .add(bgfx::Attrib::TexCoord1, 2, bgfx::AttribType::Float)
      .add(bgfx::Attrib::Normal, 3, bgfx::AttribType::Float)
      .end();
  baseSampler = bgfx::createUniform("s_worldBase", bgfx::UniformType::Sampler);
  lightSampler =
      bgfx::createUniform("s_worldLight", bgfx::UniformType::Sampler);
  parameters = bgfx::createUniform("u_worldMaterial", bgfx::UniformType::Vec4);
  tint = bgfx::createUniform("u_worldTint", bgfx::UniformType::Vec4);
  clipPlane = bgfx::createUniform("u_worldClip", bgfx::UniformType::Vec4);
}
namespace {
void DrawWorldPass(const float *view, const float *projection,
                   uint16_t worldView, const float *clip, uint16_t width,
                   uint16_t height, bool drawSky) {
  // 独立顺序 view：天空先画，实体几何随后，不让排序把天空盖到世界上。
  // A sequential view draws sky first, then geometry without backend state
  // sorting.

  bgfx::setViewRect(worldView, 0, 0, width, height);
  bgfx::setViewMode(worldView, bgfx::ViewMode::Sequential);
  for (int pass = 0; pass < 3; ++pass)
    for (const auto &d : scene->draws) {
      const auto &m = scene->materials[d.material];
      if (m.flags & BlueWorldWater)
        continue;
      const bool sky = (m.flags & BlueWorldSky) != 0;
      if (sky && !drawSky)
        continue;
      const bool blend =
          (m.flags & (BlueWorldTranslucent | BlueWorldAdditive | BlueWorldModulate)) != 0;
      if ((pass == 0 && !sky) || (pass == 1 && (sky || blend)) ||
          (pass == 2 && (sky || !blend)))
        continue;
      // 天空用相机旋转，不用相机平移；不写深度，世界仍由真实深度缓冲遮挡。
      // Sky follows camera rotation without translation and never writes world
      // depth. view 矩阵在整帧统一应用；天空通过模型平移抵消相机平移。 View
      // transforms apply to the whole view; cancel camera motion in the sky
      // model matrix.
      bgfx::setViewTransform(worldView, view, projection);
      float model[16];
      bx::mtxIdentity(model);
      if (sky) {
        float inverse[16];
        bx::mtxInverse(inverse, view);
        model[12] = inverse[12];
        model[13] = inverse[13];
        model[14] = inverse[14];
      }
      bgfx::setTransform(model);
      bgfx::setVertexBuffer(0, scene->vertices);
      bgfx::setIndexBuffer(scene->indices, d.firstIndex, d.indexCount);
      bgfx::setTexture(0, baseSampler, scene->textures[m.texture]);
      bgfx::setTexture(1, lightSampler, scene->textures[d.lightmap]);
      const float values[]{
          m.alpha, (m.flags & BlueWorldAlphaTest) ? m.alphaReference : -1.f, 0,
          float((m.flags & BlueWorldHalfLambert ? 1 : 0) |
                (m.flags & BlueWorldSelfIllum ? 2 : 0))};
      bgfx::setUniform(parameters, values);
      const bool lit = SceneLighting::Bind(
          false, scene->drawBounds[&d - scene->draws.data()].data(),
          scene->drawBounds[&d - scene->draws.data()].data() + 3, view,
          (m.flags & BlueWorldUnlit) != 0);
      const float white[]{1, 1, 1, 1};
      bgfx::setUniform(tint, white);
      const float noClip[]{0, 0, 0, 0};
      bgfx::setUniform(clipPlane, sky || !clip ? noClip : clip);
      uint64_t state =
          BGFX_STATE_WRITE_RGB | BGFX_STATE_WRITE_A | BGFX_STATE_MSAA;
      if (!sky) {
        state |= BGFX_STATE_DEPTH_TEST_LESS;
        if (!blend)
          state |= BGFX_STATE_WRITE_Z;
      }
      if (blend)
        state |= (m.flags & BlueWorldModulate) ? BGFX_STATE_BLEND_FUNC(BGFX_STATE_BLEND_DST_COLOR,BGFX_STATE_BLEND_SRC_COLOR) :
                   (m.flags & BlueWorldAdditive) ? BGFX_STATE_BLEND_ADD
                                               : BGFX_STATE_BLEND_ALPHA;
      // 导入时已统一手性；当前双面显示保留薄片材质，稍后独立处理背面剔除。
      // Import already converts handedness; preserve thin surfaces with
      // two-sided submission.
      bgfx::setState(state);
      const auto query = BlueActiveOcclusionQuery();
      if (worldView == 100 && bgfx::isValid(query))
        bgfx::submit(worldView, lit ? litProgram : program, query);
      else
        bgfx::submit(worldView, lit ? litProgram : program);
    }
}
} // namespace
bool BlueDrawWorldMaterials(const float *view, const float *projection) {
  if (!scene || !bgfx::isValid(program))
    return false;
  const auto *stats = bgfx::getStats();
  const bool captured = WaterGPU::Capture(view, projection);
  bgfx::setViewFrameBuffer(100, BGFX_INVALID_HANDLE);
  bgfx::setViewFrameBuffer(101, BGFX_INVALID_HANDLE);
  bgfx::setViewFrameBuffer(103, BGFX_INVALID_HANDLE);
  DrawWorldPass(view, projection, 100, nullptr, stats->width, stats->height,
                true);
  ModelGPU::Render(view, projection, 101, true, false);
  if (captured)
    WaterGPU::Render(view, projection);
  ModelGPU::Render(view, projection, 102, false, true);
  ++scene->frames;
  return true;
}
void BlueWorldRenderClear() {
  if (std::this_thread::get_id() == owner) {
    WaterGPU::Clear();
    BlueResetSceneLights();
    ModelGPU::Clear();
    scene.reset();
  }
}
void BlueWorldRenderShutdown() {
  WaterGPU::Shutdown();
  SceneLighting::Shutdown();
  if (bgfx::isValid(modelWhite))
    bgfx::destroy(modelWhite);
  modelWhite = BGFX_INVALID_HANDLE;
  BlueResetSceneLights();
  ModelGPU::Clear();
  scene.reset();
  for (auto handle : {baseSampler, lightSampler, parameters, tint, clipPlane})
    if (bgfx::isValid(handle))
      bgfx::destroy(handle);
  baseSampler = lightSampler = parameters = tint = clipPlane =
      BGFX_INVALID_HANDLE;
  program = litProgram = BGFX_INVALID_HANDLE;
}
