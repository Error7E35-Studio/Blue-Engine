// Copyright (c) 2026 Error7E35 Studio
// See the repository LICENSE.txt for Blue Engine licensing terms.

// 包含在渲染器实现中；资源和 CPU 蒙皮由 Engine 持有。
// Included in renderer implementation; Engine owns resources and CPU skinning.
namespace ModelGPU {
#include "BlueSkinningMath.inl"
struct Resource {
  Scene gpu;
  std::vector<BlueModelVertex> vertices;
  std::vector<uint32_t> indices;
  std::vector<BlueModelBone> bones;
  std::vector<BlueModelMesh> meshes;
  SkinPlan skinPlan;
  std::vector<uint32_t> skins, materialMap;
  uint32_t skinSlots = 0, skinFamilies = 0;
};
struct Instance {
  uint64_t resource = 0, seen = 0;
  bgfx::DynamicVertexBufferHandle buffer = BGFX_INVALID_HANDLE;
  std::vector<RenderVertex> vertices;
  std::vector<std::array<float, 3>> normals;
  std::vector<std::array<float, 12>> skinMatrices;
  std::vector<std::array<float, 9>> normalMatrices;
  std::vector<float> bones;
  float mins[3]{}, maxs[3]{};
  BlueModelRenderPose pose{};
  ~Instance() {
    if (bgfx::isValid(buffer))
      bgfx::destroy(buffer);
  }
};
std::map<uint64_t, std::unique_ptr<Resource>> resources;
std::map<uint64_t, std::unique_ptr<Instance>> instances;
std::vector<Instance *> draws;
void ClearMarks(uint64_t);
void DrawMarks(uint16_t,const Instance *,const float *);
uint64_t nextResource = 1, frame = 0, renderedFrames = 0;
uint32_t submittedViewModels = 0;
bool Owner() {
  return std::this_thread::get_id() == owner && bgfx::isValid(program);
}
void __cdecl Clear() {
  if (std::this_thread::get_id() == owner) {
    draws.clear();
    ClearMarks(UINT64_MAX);
    instances.clear();
    resources.clear();
    submittedViewModels = 0;
  }
}
uint32_t __cdecl Create(const BlueModelRenderDefinition *definition,
                        uint64_t *output) {
  if (!Owner() || !definition || definition->size != sizeof(*definition) ||
      !output || !definition->geometry)
    return 0;
  *output = 0;
  const auto &model = *definition->geometry;
  if (model.size != sizeof(model) || !model.vertices || !model.indices ||
      !model.meshes || !model.vertexCount || model.vertexCount > 4000000 ||
      model.indexCount > 12000000 || model.boneCount > 256 ||
      !model.meshCount || !definition->textures || !definition->textureCount ||
      !definition->materials || !definition->materialCount ||
      !definition->materialMap ||
      definition->materialMapCount != model.materialCount ||
      (model.boneCount && !model.bones))
    return 0;
  try {
    auto resource = std::make_unique<Resource>();
    if (!model.materialCount || model.skinSlotCount > 4096 ||
        model.skinFamilyCount > 4096 ||
        uint64_t(model.skinSlotCount) * model.skinFamilyCount > 1000000)
      return 0;
    for (uint32_t i = 0; i < model.vertexCount; ++i) {
      const auto &v = model.vertices[i];
      if (v.influenceCount > 4)
        return 0;
      for (float n : v.position)
        if (!std::isfinite(n))
          return 0;
      for (float n : v.uv)
        if (!std::isfinite(n))
          return 0;
      for (uint32_t w = 0; w < v.influenceCount; ++w)
        if (v.bones[w] >= model.boneCount || !std::isfinite(v.weights[w]) ||
            v.weights[w] < 0 || v.weights[w] > 1)
          return 0;
    }
    for (uint32_t b = 0; b < model.boneCount; ++b)
      for (float n : model.bones[b].inverseBind)
        if (!std::isfinite(n))
          return 0;
    if (model.skinFamilyCount && model.skinSlotCount) {
      if (!model.skins)
        return 0;
      for (uint64_t i = 0;
           i < uint64_t(model.skinFamilyCount) * model.skinSlotCount; ++i)
        if (model.skins[i] >= model.materialCount)
          return 0;
    }
    for (uint32_t i = 0; i < model.indexCount; ++i)
      if (model.indices[i] >= model.vertexCount)
        return 0;
    for (uint32_t i = 0; i < definition->materialMapCount; ++i)
      if (definition->materialMap[i] >= definition->materialCount)
        return 0;
    for (uint32_t i = 0; i < model.meshCount; ++i) {
      const auto &mesh = model.meshes[i];
      if (mesh.firstIndex > model.indexCount ||
          mesh.indexCount > model.indexCount - mesh.firstIndex ||
          mesh.indexCount % 3 || mesh.materialSlot >= model.skinSlotCount)
        return 0;
    }
    resource->vertices.assign(model.vertices,
                              model.vertices + model.vertexCount);
    resource->skinPlan = PlanSkinning(resource->vertices,model.boneCount);
    if (model.boneCount)
      resource->bones.assign(model.bones, model.bones + model.boneCount);
    resource->meshes.assign(model.meshes, model.meshes + model.meshCount);
    resource->materialMap.assign(definition->materialMap,
                                 definition->materialMap +
                                     definition->materialMapCount);
    resource->skinSlots = model.skinSlotCount;
    resource->skinFamilies = model.skinFamilyCount;
    if (model.skinFamilyCount && model.skinSlotCount) {
      if (!model.skins)
        return 0;
      resource->skins.assign(model.skins,
                             model.skins + uint64_t(model.skinFamilyCount) *
                                               model.skinSlotCount);
    }
    resource->gpu.materials.assign(definition->materials,
                                   definition->materials +
                                       definition->materialCount);
    const bgfx::TextureFormat::Enum formats[]{
        bgfx::TextureFormat::RGBA8, bgfx::TextureFormat::BC1,
        bgfx::TextureFormat::BC2, bgfx::TextureFormat::BC3};
    for (uint32_t i = 0; i < definition->textureCount; ++i) {
      const auto &t = definition->textures[i];
      if (!t.data || !t.bytes || !t.width || !t.height || t.width > 8192 ||
          t.height > 8192 || t.format > 3 || !t.mips || t.mips > 14)
        return 0;
      uint64_t bytes = 0;
      uint32_t w = t.width, h = t.height;
      for (uint32_t m = 0; m < t.mips; ++m) {
        bytes += t.format ? uint64_t((w + 3) / 4) * ((h + 3) / 4) *
                                (t.format == BlueWorldBC1 ? 8 : 16)
                          : uint64_t(w) * h * 4;
        w = (std::max)(1u, w / 2);
        h = (std::max)(1u, h / 2);
      }
      if (bytes != t.bytes ||
          (t.mips != 1 &&
           t.mips != uint32_t(std::log2((std::max)(t.width, t.height))) + 1))
        return 0;
      resource->gpu.samples.push_back({t.width,t.height,t.format,t.flags,std::vector<uint8_t>(t.data,t.data+t.bytes)});
      uint64_t flags = 0;
      if (t.flags & 1)
        flags |= BGFX_SAMPLER_MIN_POINT | BGFX_SAMPLER_MAG_POINT |
                 BGFX_SAMPLER_MIP_POINT;
      if (t.flags & 4)
        flags |= BGFX_SAMPLER_U_CLAMP;
      if (t.flags & 8)
        flags |= BGFX_SAMPLER_V_CLAMP;
      if (!bgfx::isTextureValid(0, false, 1, formats[t.format], flags))
        return 0;
      const auto texture = bgfx::createTexture2D(
          uint16_t(t.width), uint16_t(t.height), t.mips > 1, 1,
          formats[t.format], flags, bgfx::copy(t.data, t.bytes));
      if (!bgfx::isValid(texture))
        return 0;
      resource->gpu.textures.push_back(texture);
    }
    for (const auto &m : resource->gpu.materials)
      if (m.texture >= resource->gpu.textures.size())
        return 0;
    resource->indices.assign(model.indices,model.indices+model.indexCount);
    resource->gpu.indices = bgfx::createIndexBuffer(
        bgfx::copy(model.indices, model.indexCount * 4), BGFX_BUFFER_INDEX32);
    if (!bgfx::isValid(resource->gpu.indices) || !nextResource)
      return 0;
    const auto id = nextResource++;
    resources.emplace(id, std::move(resource));
    *output = id;
    return 1;
  } catch (...) {
    return 0;
  }
}
uint32_t __cdecl Begin() {
  if (!Owner())
    return 0;
  ++frame;
  draws.clear();
  submittedViewModels = 0;
  for (auto i = instances.begin(); i != instances.end();)
    if (i->second->seen + 2 < frame)
      i = instances.erase(i);
    else
      ++i;
  return 1;
}
void Transform(const float *matrix, const float *input, float *output) {
  for (int row = 0; row < 3; ++row)
    output[row] = matrix[row * 4 + 3] + matrix[row * 4] * input[0] +
                  matrix[row * 4 + 1] * input[1] +
                  matrix[row * 4 + 2] * input[2];
}
uint32_t __cdecl Submit(const BlueModelRenderPose *pose) {
  if (!Owner() || !pose || pose->size != sizeof(*pose) || !pose->instance ||
      pose->boneCount > 256 || (pose->boneCount && !pose->bones) ||
      pose->viewModel > 1 || !std::isfinite(pose->viewModelFov))
    return 0;
  const auto found = resources.find(pose->resource);
  if (found == resources.end())
    return 0;
  auto &resource = *found->second;
  if (pose->boneCount && pose->boneCount < resource.bones.size())
    return 0;
  for (int n = 0; n < 12; ++n)
    if (!std::isfinite(pose->transform[n]))
      return 0;
  for (uint32_t n = 0; n < pose->boneCount * 12; ++n)
    if (!std::isfinite(pose->bones[n]))
      return 0;
  for (float n : pose->color)
    if (!std::isfinite(n))
      return 0;
  try {
    auto &owned = instances[pose->instance];
    if (!owned || owned->resource != pose->resource) {
      auto pending = std::make_unique<Instance>();
      pending->resource = pose->resource;
      pending->vertices.resize(resource.vertices.size());
      pending->normals.resize(resource.vertices.size());
      pending->buffer = bgfx::createDynamicVertexBuffer(
          uint32_t(resource.vertices.size()), layout);
      if (!bgfx::isValid(pending->buffer))
        return 0;
      owned = std::move(pending);
    }
    auto &instance = *owned;
    if (instance.seen == frame)
      return 1;
    const bool changed =
        !instance.seen ||
        std::memcmp(instance.pose.transform, pose->transform,
                    sizeof(pose->transform)) != 0 ||
        instance.bones.size() != size_t(pose->boneCount) * 12 ||
        (!instance.bones.empty() &&
         std::memcmp(instance.bones.data(), pose->bones,
                     instance.bones.size() * sizeof(float)) != 0);
    instance.pose = *pose;
    instance.pose.bones = nullptr;
    // 真正的骨骼世界矩阵乘逆绑定矩阵；不以包围盒或静态占位模型代替。
    // Skin with actual bone-to-world times inverse bind, never a
    // box/placeholder mesh.
    if (changed) {
      float poseNormal[9];
      if (!PrepareSkinning(resource.skinPlan,resource.bones,*pose,instance.skinMatrices,
                           instance.normalMatrices,poseNormal)) return 0;
      BatchSkinning(resource.skinPlan,resource.vertices,*pose,instance.skinMatrices,
                    instance.normalMatrices,instance.vertices,instance.normals);
      for (size_t n = 0; n < resource.vertices.size(); ++n) {
        const auto &input = resource.vertices[n];
        auto &output = instance.vertices[n];
        output.lightUV[0]=output.lightUV[1]=0.f;
        auto &normal = instance.normals[n];
        if (pose->boneCount && !resource.skinPlan.batched[n] && input.influenceCount) {
          std::fill_n(output.position,3,0.f);
          normal = {};
          for (uint32_t weight = 0; weight < input.influenceCount; ++weight) {
            const auto bone = input.bones[weight];
            float world[3], direction[3];
            Transform(instance.skinMatrices[bone].data(), input.position,
                      world);
            TransformNormal(instance.normalMatrices[bone].data(), input.normal,
                            direction);
            for (int axis = 0; axis < 3; ++axis) {
              output.position[axis] += world[axis] * input.weights[weight];
              normal[axis] += direction[axis] * input.weights[weight];
            }
          }
        } else if (pose->boneCount && !input.influenceCount) {
          Transform(pose->transform, input.position, output.position);
          TransformNormal(poseNormal,input.normal,normal.data());
        }
        const float length =
            std::sqrt(normal[0] * normal[0] + normal[1] * normal[1] +
                      normal[2] * normal[2]);
        if (!std::isfinite(length) || length < 1e-12f)
          return 0;
        for (float &component : normal)
          component /= length;
        std::copy_n(normal.data(),3,output.normal);
        std::copy_n(input.uv, 2, output.uv);
        for (int axis = 0; axis < 3; ++axis) {
          if (!n)
            instance.mins[axis] = instance.maxs[axis] = output.position[axis];
          else {
            instance.mins[axis] =
                (std::min)(instance.mins[axis], output.position[axis]);
            instance.maxs[axis] =
                (std::max)(instance.maxs[axis], output.position[axis]);
          }
        }
      }
      bgfx::update(instance.buffer, 0,
                   bgfx::copy(instance.vertices.data(),
                              uint32_t(instance.vertices.size() *
                                       sizeof(RenderVertex))));
      if (pose->boneCount)
        instance.bones.assign(pose->bones, pose->bones + pose->boneCount * 12);
      else
        instance.bones.clear();
    }
    instance.seen = frame;
    draws.push_back(&instance);
    submittedViewModels += pose->viewModel;
    return 1;
  } catch (...) {
    return 0;
  }
}
uint32_t __cdecl Read(BlueModelRenderStatus *output) {
  if (std::this_thread::get_id() != owner || !output ||
      output->size != sizeof(*output))
    return 0;
  *output = {sizeof(*output),
             uint32_t(resources.size()),
             uint32_t(instances.size()),
             uint32_t(draws.size()),
             submittedViewModels,
             renderedFrames};
  return 1;
}
#include "BlueModelDecals.inl"
void Render(const float *view, const float *projection, uint16_t baseView = 101,
            bool worldModels = true, bool viewModels = true,
            const float *clip = nullptr, uint16_t width = 0,
            uint16_t height = 0) {
  if (draws.empty() && marks.empty())
    return;
  const auto *stats = bgfx::getStats();
  float viewProjection[16];
  bx::mtxMul(viewProjection, view, projection);
  for (int pass = 0; pass < 2; ++pass) {
    if ((!pass && !worldModels) || (pass && !viewModels))
      continue;
    const uint16_t viewID = uint16_t(baseView + pass);
    bgfx::setViewRect(viewID, 0, 0, width ? width : stats->width,
                      height ? height : stats->height);
    bgfx::setViewMode(viewID, bgfx::ViewMode::Sequential);
    bgfx::setViewClear(viewID, BGFX_CLEAR_NONE);
    if (pass)
      bgfx::setViewClear(viewID, BGFX_CLEAR_DEPTH, uint32_t(0), 1.f, 0);
    if(!pass) {
      bgfx::setViewTransform(viewID,view,projection);
      DrawMarks(viewID,nullptr,clip);
    }
    for (auto *instance : draws) {
      const auto &pose = instance->pose;
      if (bool(pose.viewModel) != bool(pass))
        continue;
      // 用真实蒙皮后的包围盒剔除屏外模型；跨近裁面的模型仍交给 GPU 正常裁剪。
      // Cull against actual skinned bounds; let the GPU clip objects crossing
      // the near plane.
      if (!pass) {
        unsigned outside = 63;
        for (unsigned corner = 0; corner < 8; ++corner) {
          float point[4];
          const float x = (corner & 1) ? instance->maxs[0] : instance->mins[0];
          const float y = (corner & 2) ? instance->maxs[1] : instance->mins[1];
          const float z = (corner & 4) ? instance->maxs[2] : instance->mins[2];
          for (int axis = 0; axis < 4; ++axis)
            point[axis] =
                x * viewProjection[axis] + y * viewProjection[4 + axis] +
                z * viewProjection[8 + axis] + viewProjection[12 + axis];
          const float nearDepth =
              bgfx::getCaps()->homogeneousDepth ? -point[3] : 0.f;
          outside &= (point[0] < -point[3] ? 1u : 0u) |
                     (point[0] > point[3] ? 2u : 0u) |
                     (point[1] < -point[3] ? 4u : 0u) |
                     (point[1] > point[3] ? 8u : 0u) |
                     (point[2] < nearDepth ? 16u : 0u) |
                     (point[2] > point[3] ? 32u : 0u);
        }
        if (outside)
          continue;
      }
      const auto &resource = *resources.at(instance->resource);
      float modelProjection[16];
      const float *activeProjection = projection;
      if (pass) {
        // SDK 的 FOV 是水平方向；bx::mtxProj 接收垂直角度，必须先转换。
        // SDK FOV is horizontal, while bx::mtxProj takes a vertical angle.
        const float aspect =
            float(stats->width) / (std::max)(uint16_t(1), stats->height);
        const float horizontal = (std::clamp)(pose.viewModelFov, 1.f, 179.f) *
                                 3.14159265358979323846f / 180.f;
        const float vertical = 2.f *
                               std::atan(std::tan(horizontal * .5f) / aspect) *
                               180.f / 3.14159265358979323846f;
        bx::mtxProj(modelProjection, vertical, aspect, .05f, 16384.f,
                    bgfx::getCaps()->homogeneousDepth, bx::Handedness::Left);
        activeProjection = modelProjection;
      }
      bgfx::setViewTransform(viewID, view, activeProjection);
      for (const auto &mesh : resource.meshes) {
        uint32_t variants = 1;
        for (const auto &other : resource.meshes)
          if (other.bodyPart == mesh.bodyPart)
            variants = (std::max)(variants, other.variant + 1);
        if (mesh.bodyBase &&
            uint32_t((std::max)(0, pose.body)) / mesh.bodyBase % variants !=
                mesh.variant)
          continue;
        uint32_t material = mesh.materialSlot;
        if (!resource.skins.empty()) {
          const uint32_t skin =
              uint32_t((std::max)(0, pose.skin)) % resource.skinFamilies;
          material =
              resource.skins[skin * resource.skinSlots + mesh.materialSlot];
        }
        if (material >= resource.materialMap.size())
          continue;
        const auto &m = resource.gpu.materials[resource.materialMap[material]];
        bgfx::setVertexBuffer(0, instance->buffer);
        bgfx::setIndexBuffer(resource.gpu.indices, mesh.firstIndex,
                             mesh.indexCount);
        float identity[16];
        bx::mtxIdentity(identity);
        bgfx::setTransform(identity);
        bgfx::setTexture(0, baseSampler, resource.gpu.textures[m.texture]);
        bgfx::setTexture(1, lightSampler, modelWhite);
        const float values[]{
            m.alpha * pose.color[3],
            (m.flags & BlueWorldAlphaTest) ? m.alphaReference : -1.f, 0,
            float((m.flags & BlueWorldHalfLambert ? 1 : 0) |
                  (m.flags & BlueWorldSelfIllum ? 2 : 0))};
        bgfx::setUniform(parameters, values);
        const bool lit = SceneLighting::Bind(true, instance->mins, instance->maxs, view,
                            (m.flags & BlueWorldUnlit) != 0);
        bgfx::setUniform(tint, pose.color);
        const float noClip[]{0, 0, 0, 0};
        bgfx::setUniform(clipPlane, clip ? clip : noClip);
        uint64_t state = BGFX_STATE_WRITE_RGB | BGFX_STATE_WRITE_A |
                         BGFX_STATE_DEPTH_TEST_LESS | BGFX_STATE_MSAA;
        if (m.flags & (BlueWorldTranslucent | BlueWorldAdditive | BlueWorldModulate))
          state |= (m.flags & BlueWorldModulate) ? BGFX_STATE_BLEND_FUNC(BGFX_STATE_BLEND_DST_COLOR,BGFX_STATE_BLEND_SRC_COLOR) :
                   (m.flags & BlueWorldAdditive) ? BGFX_STATE_BLEND_ADD
                                                 : BGFX_STATE_BLEND_ALPHA;
        else
          state |= BGFX_STATE_WRITE_Z;
        bgfx::setState(state);
        bgfx::submit(viewID, lit ? litProgram : program);
      }
      DrawMarks(viewID,instance,clip);
    }
  }
  if (viewModels)
    ++renderedFrames;
}
const BlueModelRenderAPI api{sizeof(api), 1,     Create, Begin,
                             Submit,      Clear, Read};
} // namespace ModelGPU
