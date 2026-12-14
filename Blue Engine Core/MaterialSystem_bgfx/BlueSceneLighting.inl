// Copyright (c) 2026 Error7E35 Studio
// See the repository LICENSE.txt for Blue Engine licensing terms.

// 通用 GPU 光照绑定：无文件格式、SDK 类型或游戏对象。
// Generic GPU light binding: no asset formats, SDK types or game objects.
namespace SceneLighting {
constexpr uint32_t MaxLights = 32;
bgfx::UniformHandle positions = BGFX_INVALID_HANDLE,
                    colors = BGFX_INVALID_HANDLE,
                    directions = BGFX_INVALID_HANDLE,
                    cones = BGFX_INVALID_HANDLE, meta = BGFX_INVALID_HANDLE,
                    eye = BGFX_INVALID_HANDLE;
void Initialize() {
  positions = bgfx::createUniform("u_sceneLightPosition",
                                  bgfx::UniformType::Vec4, MaxLights);
  colors = bgfx::createUniform("u_sceneLightColor", bgfx::UniformType::Vec4,
                               MaxLights);
  directions = bgfx::createUniform("u_sceneLightDirection",
                                   bgfx::UniformType::Vec4, MaxLights);
  cones = bgfx::createUniform("u_sceneLightCone", bgfx::UniformType::Vec4,
                              MaxLights);
  meta = bgfx::createUniform("u_sceneLightMeta", bgfx::UniformType::Vec4);
  eye = bgfx::createUniform("u_sceneLightEye", bgfx::UniformType::Vec4);
}
bool Bind(bool model, const float *mins, const float *maxs, const float *view,
          bool unlit) {
  BlueClientLight lights[MaxLights]{};
  const uint32_t count =
      unlit ? 0 : BlueGatherSceneLights(model, mins, maxs, lights, MaxLights);
  if(!count)return false;
  float position[MaxLights][4]{}, color[MaxLights][4]{},
      direction[MaxLights][4]{}, cone[MaxLights][4]{};
  for (uint32_t i = 0; i < count; ++i) {
    const auto &light = lights[i];
    std::copy_n(light.position, 3, position[i]);
    std::copy_n(light.color, 3, color[i]);
    position[i][3] = 1.f / (light.radius * light.radius);
    direction[i][3] = -2.f; // 无锥体的点光源 / Point light without a cone.
    if (light.outerAngle > 0) {
      float length = 0;
      for (float value : light.direction)
        length += value * value;
      if (length > 0) {
        length = std::sqrt(length);
        for (int axis = 0; axis < 3; ++axis)
          direction[i][axis] = light.direction[axis] / length;
        direction[i][3] = std::cos(light.outerAngle * .0174532925199433f);
        const float inner = std::cos(light.innerAngle * .0174532925199433f);
        cone[i][0] =
            inner > direction[i][3] ? 1.f / (inner - direction[i][3]) : 0.f;
      } else
        color[i][0] = color[i][1] = color[i][2] = 0;
    }
  }
  float camera[16];
  bx::mtxInverse(camera, view);
  const float values[]{float(count), model ? 1.f : 0.f, 0, 0};
  const float cameraPosition[]{camera[12], camera[13], camera[14], 1};
  bgfx::setUniform(positions, position, uint16_t(count));
  bgfx::setUniform(colors, color, uint16_t(count));
  bgfx::setUniform(directions, direction, uint16_t(count));
  bgfx::setUniform(cones, cone, uint16_t(count));
  bgfx::setUniform(meta, values);
  bgfx::setUniform(eye, cameraPosition);
  return true;
}
void Shutdown() {
  for (auto handle : {positions, colors, directions, cones, meta, eye})
    if (bgfx::isValid(handle))
      bgfx::destroy(handle);
  positions = colors = directions = cones = meta = eye = BGFX_INVALID_HANDLE;
}
} // namespace SceneLighting
