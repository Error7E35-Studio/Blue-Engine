// Copyright (c) 2026 Error7E35 Studio
// See the repository LICENSE.txt for Blue Engine licensing terms.

// 包含于 BlueWorldRender.cpp；只依赖通用材质、矩阵和 bgfx。
// Included by BlueWorldRender.cpp; depends only on numeric materials, matrices
// and bgfx.
namespace WaterGPU {
bgfx::ProgramHandle shader = BGFX_INVALID_HANDLE;
bgfx::UniformHandle normalSampler = BGFX_INVALID_HANDLE,
                    reflectionSampler = BGFX_INVALID_HANDLE,
                    refractionSampler = BGFX_INVALID_HANDLE,
                    depthSampler = BGFX_INVALID_HANDLE;
bgfx::UniformHandle inverseVP = BGFX_INVALID_HANDLE, eye = BGFX_INVALID_HANDLE,
                    frame = BGFX_INVALID_HANDLE, amounts = BGFX_INVALID_HANDLE,
                    refractTint = BGFX_INVALID_HANDLE,
                    reflectTint = BGFX_INVALID_HANDLE,
                    fog = BGFX_INVALID_HANDLE, scroll = BGFX_INVALID_HANDLE;
bgfx::UniformHandle environmentSampler = BGFX_INVALID_HANDLE, environment = BGFX_INVALID_HANDLE,
                    scale = BGFX_INVALID_HANDLE;
bgfx::TextureHandle emptyCube = BGFX_INVALID_HANDLE;
std::vector<BlueWaterMaterial> materials;
float simulationTime = 0;
uint64_t frames = 0;
uint32_t submitted = 0;
struct Plane {
  float z = 0;
  uint16_t width = 0, height = 0;
  bool reflectEntities = false, visible = false, captureNeeded = false;
  bgfx::FrameBufferHandle reflection = BGFX_INVALID_HANDLE,
                          refraction = BGFX_INVALID_HANDLE;
  ~Plane() {
    if (bgfx::isValid(reflection))
      bgfx::destroy(reflection);
    if (bgfx::isValid(refraction))
      bgfx::destroy(refraction);
  }
};
std::vector<std::unique_ptr<Plane>> planes;
void Clear() {
  planes.clear();
  materials.clear();
  submitted = 0;
  frames = 0;
  simulationTime = 0;
}
uint32_t __cdecl Configure(const BlueWaterMaterial *input, uint32_t count) {
  if (std::this_thread::get_id() != owner || !scene || count > 128 ||
      (count && !input) || (count && !bgfx::isValid(shader)))
    return 0;
  std::vector<BlueWaterMaterial> next;
  std::vector<std::unique_ptr<Plane>> nextPlanes;
  for (uint32_t i = 0; i < count; ++i) {
    const auto &m = input[i];
    if (m.material >= scene->materials.size() || !m.normalFrames ||
        m.normalFrames > 256 || m.normalTexture >= scene->textures.size() ||
        m.normalFrames > scene->textures.size() - m.normalTexture ||
        !(scene->materials[m.material].flags & BlueWorldWater) ||
        !std::isfinite(m.fogStart) || !std::isfinite(m.fogEnd) ||
        m.fogEnd <= m.fogStart || !std::isfinite(m.frameRate) ||
        m.frameRate < 0 || m.frameRate > 1000 || !std::isfinite(m.aboveWater) ||
        !std::isfinite(m.refractAmount) || !std::isfinite(m.reflectAmount))
      return 0;
    if (m.forceCheap && (m.environmentTexture >= scene->textures.size() ||
                         !scene->textureCubes[m.environmentTexture])) return 0;
    if (!std::isfinite(m.environmentDirectionY) || !std::isfinite(m.noFresnel) ||
        !std::isfinite(m.reflectBlend) || !std::isfinite(m.normalScale[0]) ||
        !std::isfinite(m.normalScale[1])) return 0;
    for (int c = 0; c < 3; ++c)
      if (!std::isfinite(m.refractTint[c]) ||
          !std::isfinite(m.reflectTint[c]) || !std::isfinite(m.fogColor[c]))
        return 0;
    for (float value : m.scroll)
      if (!std::isfinite(value))
        return 0;
    for (const auto &existing : next)
      if (existing.material == m.material)
        return 0;
    next.push_back(m);
    for (size_t draw = 0; draw < scene->draws.size(); ++draw) {
      if (scene->draws[draw].material != m.material)
        continue;
      const float z = scene->drawHeights[draw];
      auto found = std::find_if(
          nextPlanes.begin(), nextPlanes.end(),
          [z](const auto &p) { return std::abs(p->z - z) < .01f; });
      if (found == nextPlanes.end()) {
        // 预留 view 编号，不能让大量水面覆盖主场景或 UI 的 view。
        // Reserve view IDs explicitly; never overlap the main scene or UI
        // views.
        if (nextPlanes.size() >= 16)
          return 0;
        auto plane = std::make_unique<Plane>();
        plane->z = z;
        plane->reflectEntities = m.reflectEntities != 0;
        nextPlanes.push_back(std::move(plane));
      } else
        (*found)->reflectEntities |= m.reflectEntities != 0;
    }
  }
  materials.swap(next);
  planes.swap(nextPlanes);
  std::printf(
      "[WaterRender] configured: %zu materials, %zu horizontal planes\n",
      materials.size(), planes.size());
  return 1;
}
uint32_t __cdecl SetTime(float time) {
  if (std::this_thread::get_id() != owner || !std::isfinite(time) || time < 0)
    return 0;
  simulationTime = time;
  return 1;
}
uint32_t __cdecl Read(BlueWaterRenderStatus *output) {
  if (std::this_thread::get_id() != owner || !output ||
      output->size != sizeof(*output))
    return 0;
  *output = {sizeof(*output), uint32_t(materials.size()),
             uint32_t(planes.size()), submitted, frames};
  return 1;
}
const BlueWaterRenderAPI api{sizeof(api), 1, Configure, SetTime, Read};
bgfx::FrameBufferHandle CreateTarget(uint16_t width, uint16_t height) {
  constexpr uint64_t flags =
      BGFX_TEXTURE_RT | BGFX_SAMPLER_U_CLAMP | BGFX_SAMPLER_V_CLAMP;
  if (!bgfx::isTextureValid(0, false, 1, bgfx::TextureFormat::RGBA8, flags) ||
      !bgfx::isTextureValid(0, false, 1, bgfx::TextureFormat::D32F, flags))
    return BGFX_INVALID_HANDLE;
  bgfx::TextureHandle textures[]{
      bgfx::createTexture2D(width, height, false, 1, bgfx::TextureFormat::RGBA8,
                            flags),
      bgfx::createTexture2D(width, height, false, 1, bgfx::TextureFormat::D32F,
                            flags | BGFX_SAMPLER_MIN_POINT |
                                BGFX_SAMPLER_MAG_POINT)};
  if (!bgfx::isValid(textures[0]) || !bgfx::isValid(textures[1])) {
    for (auto texture : textures)
      if (bgfx::isValid(texture))
        bgfx::destroy(texture);
    return BGFX_INVALID_HANDLE;
  }
  const auto result = bgfx::createFrameBuffer(2, textures, true);
  if (!bgfx::isValid(result))
    for (auto texture : textures)
      bgfx::destroy(texture);
  return result;
}
bool Targets(Plane &plane, uint16_t width, uint16_t height) {
  if (plane.width == width && plane.height == height &&
      bgfx::isValid(plane.reflection) && bgfx::isValid(plane.refraction))
    return true;
  const auto reflection = CreateTarget(width, height);
  const auto refraction = CreateTarget(width, height);
  if (!bgfx::isValid(reflection) || !bgfx::isValid(refraction)) {
    if (bgfx::isValid(reflection))
      bgfx::destroy(reflection);
    if (bgfx::isValid(refraction))
      bgfx::destroy(refraction);
    std::fprintf(
        stderr,
        "[WaterRender] Cannot create sampleable color/depth targets (%ux%u).\n",
        width, height);
    return false;
  }
  if (bgfx::isValid(plane.reflection))
    bgfx::destroy(plane.reflection);
  if (bgfx::isValid(plane.refraction))
    bgfx::destroy(plane.refraction);
  plane.reflection = reflection;
  plane.refraction = refraction;
  plane.width = width;
  plane.height = height;
  return true;
}
bool Visible(size_t draw, const float *viewProjection) {
  const auto &bounds = scene->drawBounds[draw];
  unsigned outside = 63;
  for (unsigned corner = 0; corner < 8; ++corner) {
    const float x = bounds[(corner & 1) ? 3 : 0];
    const float y = bounds[(corner & 2) ? 4 : 1];
    const float z = bounds[(corner & 4) ? 5 : 2];
    float point[4];
    for (int axis = 0; axis < 4; ++axis)
      point[axis] = x * viewProjection[axis] + y * viewProjection[4 + axis] +
                    z * viewProjection[8 + axis] + viewProjection[12 + axis];
    const float nearDepth = bgfx::getCaps()->homogeneousDepth ? -point[3] : 0.f;
    outside &=
        (point[0] < -point[3] ? 1u : 0u) | (point[0] > point[3] ? 2u : 0u) |
        (point[1] < -point[3] ? 4u : 0u) | (point[1] > point[3] ? 8u : 0u) |
        (point[2] < nearDepth ? 16u : 0u) | (point[2] > point[3] ? 32u : 0u);
  }
  return outside == 0;
}
bool Capture(const float *view, const float *projection) {
  if (planes.empty())
    return true;
  const auto *stats = bgfx::getStats();
  const uint16_t width = (std::max)(uint16_t(1), uint16_t(stats->width / 2));
  const uint16_t height = (std::max)(uint16_t(1), uint16_t(stats->height / 2));
  float camera[16], viewProjection[16];
  bx::mtxInverse(camera, view);
  bx::mtxMul(viewProjection, view, projection);
  for (size_t i = 0; i < planes.size(); ++i) {
    auto &plane = *planes[i];
    plane.visible = plane.captureNeeded = false;
    const float side = camera[14] >= plane.z ? 1.f : -1.f;
    for (size_t d = 0; d < scene->draws.size(); ++d)
      if ((scene->materials[scene->draws[d].material].flags & BlueWorldWater) &&
          std::abs(scene->drawHeights[d] - plane.z) < .01f && Visible(d, viewProjection))
        for (const auto &material : materials)
          if (material.material == scene->draws[d].material &&
              ((material.aboveWater > .5f) == (side > 0)))
          {
            plane.visible = true;
            plane.captureNeeded |= !material.forceCheap;
          }
    if (!plane.visible || !plane.captureNeeded) continue;
    if (!Targets(plane, width, height)) return false;
    float mirror[16], reflectedView[16];
    bx::mtxIdentity(mirror);
    mirror[10] = -1.f;
    mirror[14] = 2.f * plane.z;
    bx::mtxMul(reflectedView, mirror, view);
    const float reflectionClip[]{0, 0, side, -plane.z * side + .05f};
    const float refractionClip[]{0, 0, -side, plane.z * side + .05f};
    const uint16_t reflectionView = uint16_t(10 + i * 4),
                   refractionView = reflectionView + 2;
    for (int pass = 0; pass < 2; ++pass) {
      const uint16_t id = pass ? refractionView : reflectionView;
      const auto target = pass ? plane.refraction : plane.reflection;
      const float *captureView = pass ? view : reflectedView;
      const float *clip = pass ? refractionClip : reflectionClip;
      bgfx::setViewFrameBuffer(id, target);
      bgfx::setViewFrameBuffer(id + 1, target);
      bgfx::setViewClear(id, BGFX_CLEAR_COLOR | BGFX_CLEAR_DEPTH, 0x000000ff,
                         1.f, 0);
      bgfx::setViewRect(id, 0, 0, width, height);
      bgfx::touch(id);
      DrawWorldPass(captureView, projection, id, clip, width, height,
                    pass == 0 ? side > 0 : side < 0);
      if (pass || plane.reflectEntities)
        ModelGPU::Render(captureView, projection, id + 1, true, false, clip,
                         width, height);
    }
  }
  return true;
}
void Render(const float *view, const float *projection) {
  submitted = 0;
  if (planes.empty())
    return;
  float camera[16], viewProjection[16], inverse[16], identity[16];
  bx::mtxInverse(camera, view);
  bx::mtxMul(viewProjection, view, projection);
  bx::mtxInverse(inverse, viewProjection);
  bx::mtxIdentity(identity);
  constexpr uint16_t id = 102;
  const auto *stats = bgfx::getStats();
  bgfx::setViewFrameBuffer(id, BGFX_INVALID_HANDLE);
  bgfx::setViewRect(id, 0, 0, stats->width, stats->height);
  bgfx::setViewMode(id, bgfx::ViewMode::Sequential);
  bgfx::setViewTransform(id, view, projection);
  for (size_t d = 0; d < scene->draws.size(); ++d) {
    const auto &draw = scene->draws[d];
    if (!(scene->materials[draw.material].flags & BlueWorldWater))
      continue;
    const auto found =
        std::find_if(materials.begin(), materials.end(), [&](const auto &m) {
          return m.material == draw.material;
        });
    if (found == materials.end())
      continue;
    const auto &m = *found;
    const auto plane =
        std::find_if(planes.begin(), planes.end(), [&](const auto &p) {
          return std::abs(p->z - scene->drawHeights[d]) < .01f;
        });
    if (plane == planes.end() || !(*plane)->visible)
      continue;
    const float side = camera[14] >= (*plane)->z ? 1.f : -1.f;
    if ((m.aboveWater > .5f) != (side > 0))
      continue;
    const float eyeValues[]{camera[12], camera[13], camera[14], side};
    const float frameValues[]{simulationTime,
                              float(bgfx::getCaps()->originBottomLeft),
                              float(bgfx::getCaps()->homogeneousDepth), 0};
    const float amountValues[]{m.refractAmount, m.reflectAmount, m.fogEnd, 0};
    const float fogValues[]{m.fogColor[0], m.fogColor[1], m.fogColor[2],
                            m.fogStart};
    const float refractValues[]{m.refractTint[0], m.refractTint[1],
                                m.refractTint[2], 1};
    const float reflectValues[]{m.reflectTint[0], m.reflectTint[1],
                                m.reflectTint[2], 1};
    const uint32_t animation = uint32_t(
        std::fmod(double(simulationTime) * m.frameRate, m.normalFrames));
    bgfx::setTransform(identity);
    bgfx::setVertexBuffer(0, scene->vertices);
    bgfx::setIndexBuffer(scene->indices, draw.firstIndex, draw.indexCount);
    bgfx::setTexture(0, normalSampler,
                     scene->textures[m.normalTexture + animation]);
    bgfx::setTexture(1, reflectionSampler,
                     m.forceCheap ? scene->textures[0] : bgfx::getTexture((*plane)->reflection));
    bgfx::setTexture(2, refractionSampler,
                     m.forceCheap ? scene->textures[0] : bgfx::getTexture((*plane)->refraction));
    bgfx::setTexture(3, depthSampler,
                     m.forceCheap ? scene->textures[0] : bgfx::getTexture((*plane)->refraction, 1));
    bgfx::setTexture(4, environmentSampler, m.environmentTexture < scene->textures.size() ?
                       scene->textures[m.environmentTexture] : emptyCube);
    const float environmentValues[]{float(m.forceCheap), m.noFresnel, m.reflectBlend, m.environmentDirectionY};
    const float scaleValues[]{m.normalScale[0],m.normalScale[1],0,0};
    bgfx::setUniform(environment, environmentValues);
    bgfx::setUniform(scale, scaleValues);
    bgfx::setUniform(inverseVP, inverse);
    bgfx::setUniform(eye, eyeValues);
    bgfx::setUniform(frame, frameValues);
    bgfx::setUniform(amounts, amountValues);
    bgfx::setUniform(fog, fogValues);
    bgfx::setUniform(scroll, m.scroll);
    bgfx::setUniform(refractTint, refractValues);
    bgfx::setUniform(reflectTint, reflectValues);
    bgfx::setState(BGFX_STATE_WRITE_RGB | BGFX_STATE_WRITE_A |
                   BGFX_STATE_WRITE_Z | BGFX_STATE_DEPTH_TEST_LESS);
    bgfx::submit(id, shader);
    ++submitted;
  }
  ++frames;
}
void Initialize(bgfx::ProgramHandle input) {
  shader = input;
  const uint8_t black[24]{};
  emptyCube = bgfx::createTextureCube(1, false, 1, bgfx::TextureFormat::RGBA8,
                 BGFX_SAMPLER_U_CLAMP | BGFX_SAMPLER_V_CLAMP | BGFX_SAMPLER_W_CLAMP,
                 bgfx::copy(black, sizeof(black)));
  environmentSampler = bgfx::createUniform("s_waterEnvironment", bgfx::UniformType::Sampler);
  environment = bgfx::createUniform("u_waterEnvironment", bgfx::UniformType::Vec4);
  scale = bgfx::createUniform("u_waterScale", bgfx::UniformType::Vec4);
  normalSampler =
      bgfx::createUniform("s_waterNormal", bgfx::UniformType::Sampler);
  reflectionSampler =
      bgfx::createUniform("s_waterReflection", bgfx::UniformType::Sampler);
  refractionSampler =
      bgfx::createUniform("s_waterRefraction", bgfx::UniformType::Sampler);
  depthSampler =
      bgfx::createUniform("s_waterDepth", bgfx::UniformType::Sampler);
  inverseVP = bgfx::createUniform("u_waterInverseVP", bgfx::UniformType::Mat4);
  eye = bgfx::createUniform("u_waterEye", bgfx::UniformType::Vec4);
  frame = bgfx::createUniform("u_waterFrame", bgfx::UniformType::Vec4);
  amounts = bgfx::createUniform("u_waterAmounts", bgfx::UniformType::Vec4);
  refractTint =
      bgfx::createUniform("u_waterRefractTint", bgfx::UniformType::Vec4);
  reflectTint =
      bgfx::createUniform("u_waterReflectTint", bgfx::UniformType::Vec4);
  fog = bgfx::createUniform("u_waterFog", bgfx::UniformType::Vec4);
  scroll = bgfx::createUniform("u_waterScroll", bgfx::UniformType::Vec4);
}
void Shutdown() {
  Clear();
  if (bgfx::isValid(emptyCube)) bgfx::destroy(emptyCube);
  emptyCube = BGFX_INVALID_HANDLE;
  for (auto handle :
       {normalSampler, reflectionSampler, refractionSampler, depthSampler,
        inverseVP, eye, frame, amounts, refractTint, reflectTint, fog, scroll,
        environmentSampler, environment, scale})
    if (bgfx::isValid(handle))
      bgfx::destroy(handle);
  normalSampler = reflectionSampler = refractionSampler = depthSampler =
      inverseVP = eye = frame = amounts = refractTint = reflectTint = fog =
          scroll = BGFX_INVALID_HANDLE;
  environmentSampler = environment = scale = BGFX_INVALID_HANDLE;
  shader = BGFX_INVALID_HANDLE;
}
} // namespace WaterGPU
