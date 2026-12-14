// Copyright (c) 2026 Error7E35 Studio (Blue Engine contributions).
// See the repository LICENSE.txt for Blue Engine licensing terms.

#ifdef UNICODE
#undef UNICODE
#endif
#ifdef _UNICODE
#undef _UNICODE
#endif
#define COMPILER_MSVC 1
#define COMPILER_MSVC64 1
#define PLATFORM_64BITS 1
#include "SourceWorldRender.h"
#include "../../Blue Engine Core/Engine/BlueModelRenderAPI.h"
#include "../../Blue Engine Core/Engine/BlueWaterRenderAPI.h"
#include "BlueSourceModelPacket.h"
#include "BlueSourceSpritePacket.h"
#include "BlueMaterialCatalogAPI.h"
#include "BlueModelDecalAPI.h"
#include "BlueWorldServiceBinding.h"
#include "BridgeCrashCapture.h"
#include "ContentSystem.h"
#include "SourceAssetLoader.h"
#include "SourceMdlLoader.h"
#include "SourceVmtLoader.h"
#include "SourceVtfLoader.h"
#include "tier0/icommandline.h"
#include <algorithm>
#include <array>
#include <cassert>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <map>
#include <sstream>
#include <stdexcept>
#include <string>
#include <vector>

namespace {
struct GameLump {
  int version = 0;
  std::vector<uint8_t> bytes;
};
std::map<int, GameLump> gameLumps;
std::vector<int> leafAreas;
std::array<float, 3> worldAmbient{};
std::vector<std::string> worldMaterialPaths;
struct AmbientSample {
  float position[3], color[3];
};
std::vector<std::vector<AmbientSample>> leafAmbient;
constexpr uint32_t AtlasSide = 2048;
#pragma pack(push, 1)
struct Lump {
  int32_t offset, length, version;
  char compression[4];
};
struct Header {
  int32_t magic, version;
  Lump lumps[64];
  int32_t revision;
};
struct Point {
  float x, y, z;
};
struct Edge {
  uint16_t vertex[2];
};
struct Model {
  Point mins, maxs, origin;
  int32_t node, firstFace, faceCount;
};
struct TexInfo {
  float texture[2][4], light[2][4];
  int32_t flags, texdata;
};
struct TexData {
  float reflectivity[3];
  int32_t name, width, height, viewWidth, viewHeight;
};
struct Face {
  uint16_t plane;
  uint8_t side, onNode;
  int32_t firstEdge;
  int16_t edges, texinfo, displacement, fog;
  uint8_t styles[4];
  int32_t lightOffset;
  float area;
  int32_t lightMin[2], lightSize[2], original;
  uint16_t primitiveCount, firstPrimitive;
  uint32_t smoothing;
};
struct Light {
  uint8_t r, g, b;
  int8_t exponent;
};
#pragma pack(pop)
static_assert(sizeof(Header) == 1036 && sizeof(Face) == 56 &&
              sizeof(TexInfo) == 72 && sizeof(TexData) == 32);
template <class T>
std::vector<T> Read(const uint8_t *data, size_t count, const Header &h,
                    int id) {
  const auto &l = h.lumps[id];
  if (l.offset < 0 || l.length < 0 || size_t(l.offset) > count ||
      size_t(l.length) > count - size_t(l.offset) ||
      size_t(l.length) % sizeof(T) || l.compression[0] || l.compression[1] ||
      l.compression[2] || l.compression[3])
    throw std::runtime_error("Invalid or compressed render lump " +
                             std::to_string(id));
  std::vector<T> result(size_t(l.length) / sizeof(T));
  if (l.length)
    std::memcpy(result.data(), data + l.offset, l.length);
  return result;
}
std::string EntityValue(const std::string &text, const char *key) {
  const std::string needle = "\"" + std::string(key) + "\"";
  const auto a = text.find(needle);
  if (a == std::string::npos)
    return {};
  const auto b = text.find('"', a + needle.size());
  if (b == std::string::npos)
    return {};
  const auto c = text.find('"', b + 1);
  return c == std::string::npos ? std::string() : text.substr(b + 1, c - b - 1);
}
struct Image {
  BlueWorldRenderTexture info{};
  std::vector<uint8_t> bytes;
};
struct Atlas {
  uint32_t texture = 0, x = 1, y = 1, row = 0;
  bool Place(uint32_t w, uint32_t h, uint32_t &left, uint32_t &top) {
    if (w + 2 > AtlasSide || h + 2 > AtlasSide)
      return false;
    if (x + w + 1 > AtlasSide) {
      x = 1;
      y += row + 2;
      row = 0;
    }
    if (y + h + 1 > AtlasSide)
      return false;
    left = x;
    top = y;
    x += w + 2;
    row = (std::max)(row, h);
    return true;
  }
};
// VMT/代理参数在桥接内解释，原生 API 只收到有限的通用数值。
// Interpret material/proxy parameters inside Bridge; the native API receives
// finite values only.
float MaterialFloat(const BlueSource::KeyValuesNode &node, const char *key,
                    float fallback) {
  const auto *value = node.Find(key);
  if (!value || value->isBlock)
    return fallback;
  size_t used = 0;
  const float result = std::stof(value->value, &used);
  if (!std::isfinite(result) ||
      value->value.find_first_not_of(" \t\r\n", used) != std::string::npos)
    throw std::runtime_error(std::string("Invalid water parameter: ") + key);
  return result;
}
void MaterialVector(const BlueSource::KeyValuesNode &node, const char *key,
                    float *output, int count) {
  const auto *value = node.Find(key);
  if (!value || value->isBlock)
    return;
  std::string text = value->value;
  const bool bytes = text.find('{') != std::string::npos;
  for (char &c : text)
    if (c == '[' || c == ']' || c == '{' || c == '}')
      c = ' ';
  std::istringstream stream(text);
  for (int c = 0; c < count; ++c) {
    if (!(stream >> output[c]) || !std::isfinite(output[c]))
      throw std::runtime_error(std::string("Invalid water vector: ") + key);
    if (bytes)
      output[c] /= 255.f;
  }
}
const BlueWaterRenderAPI &WaterRenderer() {
  return BlueWorldServiceBinding::Acquire<BlueWaterRenderAPI>(
      "BlueEngine_GetWaterRenderAPI", 1);
}
struct Builder {
  const ContentSystem &content;
  BlueSource::SourceAssetLoader loader;
  std::vector<Image> images;
  std::vector<BlueWorldRenderMaterial> materials;
  std::vector<BlueWaterMaterial> water;
  std::vector<BlueWorldRenderVertex> vertices;
  std::vector<uint32_t> indices;
  std::vector<BlueWorldRenderDraw> draws;
  std::vector<Atlas> atlases;
  std::map<std::string, uint32_t> textureCache, materialCache;
  std::vector<std::array<float, 6>> transforms;
  uint32_t missing = 0, skyFaces = 0, litFaces = 0;
  explicit Builder(const ContentSystem &c) : content(c), loader(c) {
    Image white;
    white.info = {1, 1, BlueWorldRGBA8, 1, 0};
    white.bytes = {255, 255, 255, 255};
    images.push_back(std::move(white));
    Image error;
    error.info = {16, 16, BlueWorldRGBA8, 1, 1};
    error.bytes.resize(16 * 16 * 4);
    for (int y = 0; y < 16; ++y)
      for (int x = 0; x < 16; ++x) {
        const auto p = (y * 16 + x) * 4;
        const bool pink = ((x / 4) ^ (y / 4)) & 1;
        error.bytes[p] = pink ? 255 : 16;
        error.bytes[p + 1] = 0;
        error.bytes[p + 2] = pink ? 255 : 16;
        error.bytes[p + 3] = 255;
      }
    images.push_back(std::move(error));
  }
  uint32_t
  Texture(const std::shared_ptr<const BlueSource::TextureAsset> &source,
          int frame) {
    const auto name = source->sourceName + ":" + std::to_string(frame);
    if (auto it = textureCache.find(name); it != textureCache.end())
      return it->second;
    if (frame < 0 || size_t(frame) >= source->frames.size())
      throw std::runtime_error("VMT texture frame out of range");
    const auto &mips = source->frames[frame].mips;
    if (mips.empty())
      throw std::runtime_error("VTF has no image");
    Image image;
    image.info = {source->width, source->height, uint32_t(source->format),
                  uint32_t(mips.size()), // 只转换通用采样标志；VTF 的 streaming 高位不是原生 cube 标志。
                  // Convert sampler flags only; VTF streaming bits must not become cube flags.
                  source->sourceFlags & (1u | 4u | 8u)};
    // 有些 VTF 只包含部分 mip。上传最高层，不能让后端读取不存在的小层。
    // Some VTF files have partial chains; upload only the highest level in that
    // case.
    const auto full =
        uint32_t(
            std::floor(std::log2((std::max)(source->width, source->height)))) +
        1;
    if (image.info.mips != 1 && image.info.mips != full)
      image.info.mips = 1;
    for (uint32_t i = 0; i < image.info.mips; ++i)
      image.bytes.insert(image.bytes.end(), mips[i].pixels.begin(),
                         mips[i].pixels.end());
    const uint32_t id = uint32_t(images.size());
    images.push_back(std::move(image));
    textureCache[name] = id;
    return id;
  }
  uint32_t CubeTexture(const std::string &name)
  {
    const auto key = "cube:" + name;
    if (auto found = textureCache.find(key); found != textureCache.end()) return found->second;
    std::string path, location, error;
    std::vector<uint8_t> bytes;
    BlueSource::TextureAsset source;
    if (!BlueSource::NormalizeMaterialPath(name, ".vtf", path, error) ||
        !content.ReadFile(path, bytes, location, error) ||
        !BlueSource::LoadVtf(bytes.data(), bytes.size(), path, source, error, true))
      throw std::runtime_error("Water environment: " + error);
    if (source.faceCount < 6 || source.frames.size() != source.faceCount)
      throw std::runtime_error("Water environment must contain one cube frame");
    Image image;
    const auto &mips = source.frames[0].mips;
    const auto full = uint32_t(std::floor(std::log2(source.width))) + 1;
    const uint32_t mipCount = mips.size() == full ? full : 1u;
    image.info = {source.width, source.height, uint32_t(source.format), mipCount,
                  (source.sourceFlags & (1u | 4u | 8u)) | BlueWorldCubeTexture};
    for (uint32_t face = 0; face < 6; ++face)
      for (uint32_t mip = 0; mip < mipCount; ++mip)
      {
        const auto &pixels = source.frames[face].mips[mip].pixels;
        image.bytes.insert(image.bytes.end(), pixels.begin(), pixels.end());
      }
    const uint32_t id = uint32_t(images.size());
    images.push_back(std::move(image)); textureCache[key] = id;
    return id;
  }
  uint32_t Material(const std::string &name, bool sky = false) {
    const auto key = name + (sky ? "#sky" : "");
    if (auto it = materialCache.find(key); it != materialCache.end())
      return it->second;
    BlueSource::MaterialAsset source;
    std::string error;
    std::shared_ptr<const BlueSource::TextureAsset> base;
    BlueWorldRenderMaterial m{1, sky ? BlueWorldSky : 0u, 1, 0.5f};
    std::array<float, 6> transform{1, 0, 0, 0, 1, 0};
    if (BlueSource::LoadVmt(content, name, source, error)) {
      m.alpha = source.alpha;
      m.alphaReference =
          source.alphaTestReference < 0 ? 0.5f : source.alphaTestReference;
      if (source.alphaTest)
        m.flags |= BlueWorldAlphaTest;
      if (source.translucent)
        m.flags |= BlueWorldTranslucent;
      if (source.additive)
        m.flags |= BlueWorldAdditive;
      if (BlueSource::KeyValuesNameEquals(source.shaderName, "Sprite")) {
        // Source Sprite shaders encode blending in $spriterendermode rather
        // than $additive/$translucent. Translate it before native submission.
        m.flags |= BlueWorldUnlit;
        const int mode = int(MaterialFloat(source.definition, "$spriterendermode", 0));
        if (mode == 1 || mode == 2 || mode == 4)
          m.flags |= BlueWorldTranslucent;
        else if (mode == 3 || mode == 5 || mode == 7 || mode == 9)
          m.flags |= BlueWorldAdditive;
      }
      if (BlueSource::KeyValuesNameEquals(source.shaderName, "DecalModulate"))
        m.flags |= BlueWorldModulate | BlueWorldUnlit;
      if (source.noCull)
        m.flags |= BlueWorldNoCull;
      if (BlueSource::KeyValuesNameEquals(source.shaderName, "UnlitGeneric") || sky)
        m.flags |= BlueWorldUnlit;
      if (BlueSource::KeyValuesNameEquals(source.shaderName, "Water") ||
          BlueSource::KeyValuesNameEquals(source.shaderName, "Water_DX90") ||
          BlueSource::KeyValuesNameEquals(source.shaderName, "Water_DX9_HDR")) {
        const auto &definition = source.definition;
        BlueWaterMaterial surface{};
        surface.material = uint32_t(materials.size());
        surface.frameRate = 30.f;
        surface.environmentTexture = UINT32_MAX;
        surface.forceCheap = MaterialFloat(definition, "$forcecheap", 0) != 0;
        surface.environmentDirectionY = -1.f; // Bridge 坐标转换 / Bridge coordinate conversion.
        surface.noFresnel = MaterialFloat(definition, "$nofresnel", 0);
        surface.reflectBlend = MaterialFloat(definition, "$reflectblendfactor", 1);
        surface.normalScale[0] = surface.normalScale[1] = 1.f;
        MaterialVector(definition, "$scale", surface.normalScale, 2);
        if (const auto *environment = definition.Find("$envmap"))
            if (!BlueSource::KeyValuesNameEquals(environment->value, "env_cubemap"))
                surface.environmentTexture = CubeTexture(environment->value);
        if (surface.forceCheap && surface.environmentTexture == UINT32_MAX)
            throw std::runtime_error("Cheap water has no resolved map cubemap: " + name);
        surface.aboveWater = MaterialFloat(definition, "$abovewater", 1);
        surface.refractAmount = MaterialFloat(definition, "$refractamount", 0);
        surface.reflectAmount =
            MaterialFloat(definition, "$reflectamount", .8f);
        surface.reflectEntities =
            MaterialFloat(definition, "$reflectentities", 0) != 0;
        surface.fogStart = MaterialFloat(definition, "$fogstart", 0);
        surface.fogEnd = MaterialFloat(definition, "$fogend", 1000);
        std::fill_n(surface.refractTint, 3, 1.f);
        std::fill_n(surface.reflectTint, 3, 1.f);
        std::fill_n(surface.fogColor, 3, 1.f);
        MaterialVector(definition, "$refracttint", surface.refractTint, 3);
        MaterialVector(definition, "$reflecttint", surface.reflectTint, 3);
        MaterialVector(definition, "$fogcolor", surface.fogColor, 3);
        MaterialVector(definition, "$scroll1", surface.scroll, 2);
        MaterialVector(definition, "$scroll2", surface.scroll + 2, 2);
        const auto *normalName = definition.Find("$normalmap");
        std::shared_ptr<const BlueSource::TextureAsset> normal;
        if (!loader.LoadTexture(normalName ? normalName->value
                                           : "dev/water_normal",
                                normal, error))
          throw std::runtime_error("Water normal texture: " + error);
        surface.normalFrames = uint32_t(normal->frames.size());
        // 相邻帧使用自己的缓存键，确保 GPU 编号连续且可按模拟时间播放。
        // Dedicated frame keys keep this animation contiguous in the uploaded
        // texture list.
        const auto savedCache = std::move(textureCache);
        textureCache.clear();
        surface.normalTexture = uint32_t(images.size());
        for (uint32_t frame = 0; frame < surface.normalFrames; ++frame)
          Texture(normal, int(frame));
        textureCache = savedCache;
        if (const auto *proxies = definition.Find("Proxies"))
          for (const auto &proxy : proxies->children)
            if (BlueSource::KeyValuesNameEquals(proxy.key, "AnimatedTexture"))
              if (const auto *target = proxy.Find("animatedTextureVar"))
                if (BlueSource::KeyValuesNameEquals(target->value,
                                                    "$normalmap"))
                  surface.frameRate =
                      MaterialFloat(proxy, "animatedTextureFrameRate", 30);
        water.push_back(surface);
        m.flags |= BlueWorldWater | BlueWorldUnlit;
      }
      if (source.selfIllum) m.flags |= BlueWorldSelfIllum;
      if (MaterialFloat(source.definition,"$halflambert",0)!=0) m.flags |= BlueWorldHalfLambert;
      if (!source.baseTexture.empty() &&
          loader.LoadTexture(source.baseTexture, base, error))
        m.texture = Texture(base, source.baseTextureFrame);
      else if (source.baseTexture.empty()) {
        m.texture = 0;
        error.clear();
      }
      if (!source.baseTextureTransform.empty()) {
        float cx = .5f, cy = .5f, sx = 1, sy = 1, degrees = 0, tx = 0, ty = 0;
        std::istringstream values(source.baseTextureTransform);
        std::string word;
        while (values >> word) {
          if (word == "center")
            values >> cx >> cy;
          else if (word == "scale")
            values >> sx >> sy;
          else if (word == "rotate")
            values >> degrees;
          else if (word == "translate")
            values >> tx >> ty;
        }
        const float a = degrees * 0.01745329252f, c = std::cos(a),
                    s = std::sin(a);
        transform = {c * sx, -s * sy, cx + tx - c * sx * cx + s * sy * cy,
                     s * sx, c * sy,  cy + ty - s * sx * cx - c * sy * cy};
      }
    }
    if (!error.empty()) {
      ++missing;
      std::printf("[WorldMaterials] missing %s: %s\n", name.c_str(),
                  error.c_str());
    }
    const auto id = uint32_t(materials.size());
    materials.push_back(m);
    transforms.push_back(transform);
    materialCache[key] = id;
    return id;
  }
  uint32_t Lightmap(const Face &face, const std::vector<Light> &lighting,
                    uint32_t &x, uint32_t &y) {
    x = y = 0;
    if (face.lightOffset < 0 || face.styles[0] == 255)
      return 0;
    const int w = face.lightSize[0] + 1, h = face.lightSize[1] + 1;
    if (w <= 0 || h <= 0 || w > int(AtlasSide) - 2 || h > int(AtlasSide) - 2 ||
        face.lightOffset % 4 ||
        size_t(face.lightOffset) / 4 > lighting.size() ||
        size_t(w) * h > lighting.size() - size_t(face.lightOffset) / 4)
      throw std::runtime_error("Invalid face lightmap bounds");
    if (atlases.empty() || !atlases.back().Place(w, h, x, y)) {
      Image page;
      page.info = {AtlasSide, AtlasSide, BlueWorldRGBA8, 1, 12};
      page.bytes.resize(size_t(AtlasSide) * AtlasSide * 4, 255);
      Atlas atlas;
      atlas.texture = uint32_t(images.size());
      images.push_back(std::move(page));
      if (!atlas.Place(w, h, x, y))
        throw std::runtime_error("Lightmap does not fit atlas");
      atlases.push_back(atlas);
    }
    auto &pixels = images[atlases.back().texture].bytes;
    for (int row = -1; row <= h; ++row)
      for (int col = -1; col <= w; ++col) {
        const auto &light = lighting[size_t(face.lightOffset) / 4 +
                                     size_t((std::clamp)(row, 0, h - 1)) * w +
                                     (std::clamp)(col, 0, w - 1)];
        const size_t target = ((size_t(y + row) * AtlasSide) + x + col) * 4;
        const uint8_t rgb[]{light.r, light.g, light.b};
        for (int c = 0; c < 3; ++c) {
          const float linear =
              std::ldexp(float(rgb[c]), light.exponent) * 2 / 255.f;
          pixels[target + c] = uint8_t(
              std::pow((std::clamp)(linear, 0.f, 1.f), 1 / 2.2f) * 255 + .5f);
        }
      }
    ++litFaces;
    return atlases.back().texture;
  }
  void AddSky(const std::string &name) {
    if (name.empty())
      return;
    static const char *suffix[]{"rt", "lf", "bk", "ft", "up", "dn"};
    const float corners[6][4][3] = {
        {{1, 1, -1}, {1, -1, -1}, {1, -1, 1}, {1, 1, 1}},
        {{-1, -1, -1}, {-1, 1, -1}, {-1, 1, 1}, {-1, -1, 1}},
        {{-1, 1, -1}, {1, 1, -1}, {1, 1, 1}, {-1, 1, 1}},
        {{1, -1, -1}, {-1, -1, -1}, {-1, -1, 1}, {1, -1, 1}},
        {{-1, 1, 1}, {1, 1, 1}, {1, -1, 1}, {-1, -1, 1}},
        {{-1, -1, -1}, {1, -1, -1}, {1, 1, -1}, {-1, 1, -1}}};
    const float uv[4][2]{{0, 1}, {1, 1}, {1, 0}, {0, 0}};
    for (int side = 0; side < 6; ++side) {
      const auto material = Material("skybox/" + name + suffix[side], true);
      const auto base = uint32_t(vertices.size());
      for (int n = 0; n < 4; ++n) {
        BlueWorldRenderVertex v{};
        v.position[0] = corners[side][n][0] * 12000;
        v.position[1] = -corners[side][n][1] * 12000;
        v.position[2] = corners[side][n][2] * 12000;
        std::copy(uv[n], uv[n] + 2, v.uv);
        vertices.push_back(v);
      }
      const uint32_t start = uint32_t(indices.size());
      for (auto index : {0u, 1u, 2u, 0u, 2u, 3u})
        indices.push_back(base + index);
      draws.push_back({start, 6, material, 0});
      ++skyFaces;
    }
  }
};
} // namespace
bool BlueBridge_LoadWorldRender(const void *bytes, size_t count,
                                const ContentSystem *content,
                                const BlueWorldRenderAPI *render) {
  try {
    if (!bytes || count < sizeof(Header) || !content || !render ||
        render->version != 1 || render->size != sizeof(*render))
      return false;
    Header h;
    std::memcpy(&h, bytes, sizeof(h));
    if (h.magic != 0x50534256 || h.version != 20)
      throw std::runtime_error("Unsupported BSP render version");
    auto *data = static_cast<const uint8_t *>(bytes);
    auto points = Read<Point>(data, count, h, 3);
    auto edges = Read<Edge>(data, count, h, 12);
    auto surf = Read<int32_t>(data, count, h, 13);
    auto models = Read<Model>(data, count, h, 14);
    auto info = Read<TexInfo>(data, count, h, 6);
    auto textures = Read<TexData>(data, count, h, 2);
    auto names = Read<char>(data, count, h, 43);
    auto offsets = Read<int32_t>(data, count, h, 44);
    auto faces = Read<Face>(data, count, h, 7);
    bool hdr = false;
    if (faces.empty()) {
      faces = Read<Face>(data, count, h, 58);
      hdr = true;
    }
    auto lights = Read<Light>(data, count, h, hdr ? 53 : 8);
    auto entityBytes = Read<char>(data, count, h, 0);
    if (models.empty())
      throw std::runtime_error("Missing world model");
    Builder b(*content);
    std::string entities(entityBytes.begin(), entityBytes.end());
    b.AddSky(EntityValue(entities, "skyname"));
    std::map<int, GameLump> nextLumps;
    const auto directory = Read<uint8_t>(data, count, h, 35);
    if (directory.size() >= 4) {
      int32_t entries = 0;
      std::memcpy(&entries, directory.data(), 4);
      if (entries < 0 || size_t(entries) > (directory.size() - 4) / 16)
        throw std::runtime_error("Invalid game-lump directory");
      for (int i = 0; i < entries; ++i) {
        const auto *entry = directory.data() + 4 + i * 16;
        int32_t id, offset, length;
        uint16_t flags, version;
        std::memcpy(&id, entry, 4);
        std::memcpy(&flags, entry + 4, 2);
        std::memcpy(&version, entry + 6, 2);
        std::memcpy(&offset, entry + 8, 4);
        std::memcpy(&length, entry + 12, 4);
        if (offset < 0 || length < 0 || size_t(offset) > count ||
            size_t(length) > count - size_t(offset))
          throw std::runtime_error("Invalid game-lump bounds");
        if (flags & 1)
          throw std::runtime_error(
              "Compressed game-lump requires decompression");
        nextLumps[id] = {
            int(version),
            std::vector<uint8_t>(data + offset, data + offset + length)};
      }
    }
    const auto leaves = Read<uint8_t>(data, count, h, 10);
    const size_t stride = h.lumps[10].version == 0 ? 56 : 32;
    if (leaves.size() % stride)
      throw std::runtime_error("Invalid leaf area records");
    std::vector<int> nextAreas;
    for (size_t i = 0; i < leaves.size(); i += stride) {
      uint16_t area = 0;
      std::memcpy(&area, leaves.data() + i + 6, 2);
      nextAreas.push_back(area & 0x1ff);
    }
    std::vector<std::vector<AmbientSample>> nextAmbient(nextAreas.size());
    const auto ambientIndex = Read<uint8_t>(data, count, h, hdr ? 51 : 52);
    const auto ambientData = Read<uint8_t>(data, count, h, hdr ? 55 : 56);
    if (ambientData.size() % 28 ||
        (!ambientIndex.empty() && ambientIndex.size() != nextAreas.size() * 4))
      throw std::runtime_error("Invalid ambient sample index");
    std::array<double, 3> ambientTotal{};
    uint64_t ambientCount = 0;
    for (size_t leaf = 0; leaf < nextAreas.size(); ++leaf) {
      uint16_t samples = 0, first = 0;
      if (!ambientIndex.empty()) {
        std::memcpy(&samples, ambientIndex.data() + leaf * 4, 2);
        std::memcpy(&first, ambientIndex.data() + leaf * 4 + 2, 2);
      }
      if (size_t(first) + samples > ambientData.size() / 28)
        throw std::runtime_error("Ambient sample outside lighting lump");
      const auto *record = leaves.data() + leaf * stride;
      auto append = [&](const uint8_t *colors, const uint8_t *point) {
        AmbientSample sample{};
        for (int axis = 0; axis < 3; ++axis) {
          int16_t minimum, maximum;
          std::memcpy(&minimum, record + 8 + axis * 2, 2);
          std::memcpy(&maximum, record + 14 + axis * 2, 2);
          sample.position[axis] =
              minimum +
              (maximum - minimum) * (point ? point[axis] / 255.f : .5f);
        }
        for (int side = 0; side < 6; ++side)
          for (int c = 0; c < 3; ++c)
            sample.color[c] += std::ldexp(float(colors[side * 4 + c]),
                                          int8_t(colors[side * 4 + 3])) /
                               255.f / 6;
        for (int c = 0; c < 3; ++c)
          ambientTotal[c] += sample.color[c];
        ++ambientCount;
        nextAmbient[leaf].push_back(sample);
      };
      for (uint32_t n = 0; n < samples; ++n) {
        const auto *sample = ambientData.data() + (size_t(first) + n) * 28;
        append(sample, sample + 24);
      }
      if (stride == 56 && !samples)
        append(record + 32, nullptr);
    }
    const auto &world = models[0];
    if (world.firstFace < 0 || world.faceCount < 0 ||
        size_t(world.firstFace) > faces.size() ||
        size_t(world.faceCount) > faces.size() - world.firstFace)
      throw std::runtime_error("Invalid world face range");
    for (int f = world.firstFace; f < world.firstFace + world.faceCount; ++f) {
      const auto &face = faces[f];
      if (face.edges < 3 || face.texinfo < 0)
        continue;
      if (size_t(face.texinfo) >= info.size())
        throw std::runtime_error("Bad face texinfo");
      const auto &t = info[face.texinfo];
      // SURF_NOLIGHT 不等于 SURF_NODRAW；水面仍要提交，使用白光照图。
      // SURF_NOLIGHT is not SURF_NODRAW: submit the surface with a white
      // lightmap.
      if (t.flags & (2 | 4 | 128 | 512))
        continue;
      if (t.texdata < 0 || size_t(t.texdata) >= textures.size())
        throw std::runtime_error("Bad texdata");
      const auto &texture = textures[t.texdata];
      if (texture.name < 0 || size_t(texture.name) >= offsets.size() ||
          offsets[texture.name] < 0 ||
          size_t(offsets[texture.name]) >= names.size() || texture.width <= 0 ||
          texture.height <= 0)
        throw std::runtime_error("Invalid material name/dimensions");
      const char *name = names.data() + offsets[texture.name];
      const auto max = names.size() - offsets[texture.name];
      const auto end = static_cast<const char *>(std::memchr(name, 0, max));
      if (!end)
        throw std::runtime_error("Unterminated material name");
      const auto material = b.Material(std::string(name, end));
      const auto transform = b.transforms[material];
      uint32_t left = 0, top = 0;
      const auto light =
          ((t.flags & 1024) || (b.materials[material].flags & BlueWorldUnlit))
              ? 0
              : b.Lightmap(face, lights, left, top);
      const auto base = uint32_t(b.vertices.size());
      if (face.firstEdge < 0 || size_t(face.firstEdge) > surf.size() ||
          size_t(face.edges) > surf.size() - face.firstEdge)
        throw std::runtime_error("Bad surfedge range");
      for (int e = 0; e < face.edges; ++e) {
        const int64_t signedEdge = surf[face.firstEdge + e];
        const auto edge = size_t(signedEdge < 0 ? -signedEdge : signedEdge);
        if (edge >= edges.size())
          throw std::runtime_error("Bad edge index");
        const auto point = edges[edge].vertex[signedEdge < 0 ? 1 : 0];
        if (point >= points.size())
          throw std::runtime_error("Bad vertex index");
        const auto p = points[point];
        BlueWorldRenderVertex v{};
        v.position[0] = p.x;
        v.position[1] = -p.y;
        v.position[2] = p.z;
        const float u = (p.x * t.texture[0][0] + p.y * t.texture[0][1] +
                         p.z * t.texture[0][2] + t.texture[0][3]) /
                        texture.width;
        const float w = (p.x * t.texture[1][0] + p.y * t.texture[1][1] +
                         p.z * t.texture[1][2] + t.texture[1][3]) /
                        texture.height;
        v.uv[0] = transform[0] * u + transform[1] * w + transform[2];
        v.uv[1] = transform[3] * u + transform[4] * w + transform[5];
        if (light)
          for (int axis = 0; axis < 2; ++axis)
            v.lightUV[axis] =
                (float(axis ? top : left) + .5f + p.x * t.light[axis][0] +
                 p.y * t.light[axis][1] + p.z * t.light[axis][2] +
                 t.light[axis][3] - face.lightMin[axis]) /
                AtlasSide;
        b.vertices.push_back(v);
      }
      const auto start = uint32_t(b.indices.size());
      for (uint32_t n = 1; n + 1 < uint32_t(face.edges); ++n) {
        b.indices.push_back(base);
        b.indices.push_back(base + n);
        b.indices.push_back(base + n + 1);
      }
      b.draws.push_back(
          {start, uint32_t(b.indices.size()) - start, material, light});
    }
    // 相同不透明材质/光照图合并提交，避免每个 BSP 面产生一次 GPU draw call。
    // Batch opaque faces by material/lightmap instead of one GPU submission per
    // BSP face.
    const auto surfaceCount = b.draws.size();
    std::map<std::pair<uint32_t, uint32_t>, std::vector<uint32_t>> opaque;
    std::vector<BlueWorldRenderDraw> blended;
    for (const auto &draw : b.draws) {
      if (b.materials[draw.material].flags &
          (BlueWorldTranslucent | BlueWorldAdditive | BlueWorldWater))
        blended.push_back(draw);
      else {
        auto &group = opaque[{draw.material, draw.lightmap}];
        group.insert(group.end(), b.indices.begin() + draw.firstIndex,
                     b.indices.begin() + draw.firstIndex + draw.indexCount);
      }
    }
    std::vector<uint32_t> indices;
    indices.reserve(b.indices.size());
    std::vector<BlueWorldRenderDraw> draws;
    for (const auto &group : opaque) {
      const auto first = uint32_t(indices.size());
      indices.insert(indices.end(), group.second.begin(), group.second.end());
      draws.push_back({first, uint32_t(group.second.size()), group.first.first,
                       group.first.second});
    }
    for (auto draw : blended) {
      const auto first = uint32_t(indices.size());
      indices.insert(indices.end(), b.indices.begin() + draw.firstIndex,
                     b.indices.begin() + draw.firstIndex + draw.indexCount);
      draw.firstIndex = first;
      draws.push_back(draw);
    }
    b.indices.swap(indices);
    b.draws.swap(draws);
    std::vector<BlueWorldRenderTexture> descriptors;
    for (auto &image : b.images) {
      image.info.data = image.bytes.data();
      image.info.bytes = uint32_t(image.bytes.size());
      descriptors.push_back(image.info);
    }
    BlueWorldRenderPacket packet{sizeof(packet),
                                 b.vertices.data(),
                                 uint32_t(b.vertices.size()),
                                 b.indices.data(),
                                 uint32_t(b.indices.size()),
                                 descriptors.data(),
                                 uint32_t(descriptors.size()),
                                 b.materials.data(),
                                 uint32_t(b.materials.size()),
                                 b.draws.data(),
                                 uint32_t(b.draws.size())};
    const bool accepted = render->Replace(&packet) == 1;
    if (accepted &&
        !WaterRenderer().Configure(b.water.data(), uint32_t(b.water.size())))
      throw std::runtime_error("Native water material configuration rejected");
    if (accepted) {
      gameLumps.swap(nextLumps);
      leafAreas.swap(nextAreas);
      leafAmbient.swap(nextAmbient);
      worldMaterialPaths.assign(b.materials.size(),{});
      for(const auto &[path,index]:b.materialCache)worldMaterialPaths.at(index)=path.substr(0,path.find("#sky"));
      for (int c = 0; c < 3; ++c)
        worldAmbient[c] =
            ambientCount ? float(ambientTotal[c] / ambientCount) : 0.f;
    }
    std::printf(
        "[WorldMaterials] BSP surfaces=%zu sky=%u lightmapped=%u materials=%zu "
        "missing=%u GPU=%s\n",
        surfaceCount, b.skyFaces, b.litFaces, b.materials.size(), b.missing,
        accepted ? "accepted" : "rejected");
    return accepted;
  } catch (const std::exception &error) {
    std::fprintf(stderr, "[WorldMaterials] %s\n", error.what());
    return false;
  }
}
int BlueBridge_WorldGameLumpVersion(int id) {
  const auto i = gameLumps.find(id);
  return i == gameLumps.end() ? 0 : i->second.version;
}
int BlueBridge_WorldGameLumpSize(int id) {
  const auto i = gameLumps.find(id);
  return i == gameLumps.end() ? 0 : int(i->second.bytes.size());
}
bool BlueBridge_WorldGameLumpRead(int id, void *output, int size) {
  const auto i = gameLumps.find(id);
  if (i == gameLumps.end() || size < 0 ||
      size_t(size) < i->second.bytes.size() ||
      (!output && !i->second.bytes.empty()))
    return false;
  if (!i->second.bytes.empty())
    std::memcpy(output, i->second.bytes.data(), i->second.bytes.size());
  return true;
}
int BlueBridge_WorldLeafArea(int leaf) {
  return leaf >= 0 && size_t(leaf) < leafAreas.size() ? leafAreas[leaf] : -1;
}
void BlueBridge_WorldAmbient(float *output) {
  std::copy(worldAmbient.begin(), worldAmbient.end(), output);
}
void BlueBridge_WorldPointLight(int leaf, const float *point, float *output) {
  BlueBridge_WorldAmbient(output);
  if (leaf < 0 || size_t(leaf) >= leafAmbient.size())
    return;
  float best = std::numeric_limits<float>::max();
  for (const auto &sample : leafAmbient[leaf]) {
    float distance = 0;
    for (int c = 0; c < 3; ++c) {
      const float delta = sample.position[c] - point[c];
      distance += delta * delta;
    }
    if (distance < best) {
      best = distance;
      std::copy(sample.color, sample.color + 3, output);
    }
  }
}

const ContentSystem *BlueBridge_GetConfiguredServerContent();
namespace {
const BlueModelRenderAPI &ModelRenderer() {
  return BlueWorldServiceBinding::Acquire<BlueModelRenderAPI>(
      "BlueEngine_GetModelRenderAPI", 1);
}
std::map<std::string, uint64_t> modelResources;
std::map<uint64_t,std::vector<std::string>> modelMaterialPaths;
std::map<std::string, uint64_t> spriteResources;
std::map<std::string, std::array<float,2>> effectDimensions;
std::map<std::string, std::array<float,4>> effectRegions;
std::vector<BlueSurfaceMark> pendingMarks;
struct PendingSprite {
  BlueSourceSpritePacket packet;
  uint64_t material;
  uint32_t viewModel;
  float fov;
};
std::vector<PendingSprite> pendingSprites;
uint32_t spriteViewModel = 0;
float spriteFov = 0;
uint64_t LoadModelResource(const char *name) {
  if (!name || !*name)
    throw std::invalid_argument("Empty drawable model name");
  if (auto i = modelResources.find(name); i != modelResources.end())
    return i->second;
  const auto *content = BlueBridge_GetConfiguredServerContent();
  if (!content)
    throw std::runtime_error("No mounted content for model rendering");
  BlueSource::DecodedModel decoded;
  try {
    decoded = BlueSource::MdlLoader::Load(*content, name);
  } catch (const std::runtime_error &error) {
    if (BlueSource::MdlLoader::Normalize(name) == "models/error.mdl")
      throw;
    BlueTier0Binding::Get().WriteText(BlueTier0LogLevel::Warning, "ModelRender",
        (std::string("Using error geometry for ") + name + ": " + error.what()).c_str());
    decoded = BlueSource::MdlLoader::Load(*content, "models/error.mdl");
    decoded.name = name;
  }
  Builder builder(*content);
  std::vector<uint32_t> map;
  for (const auto &material : decoded.materials)
    map.push_back(builder.Material(material.name));
  std::vector<BlueWorldRenderTexture> textures;
  for (auto &image : builder.images) {
    image.info.data = image.bytes.data();
    image.info.bytes = uint32_t(image.bytes.size());
    textures.push_back(image.info);
  }
  const auto geometry = decoded.Definition();
  BlueModelRenderDefinition definition{sizeof(definition),
                                       &geometry,
                                       textures.data(),
                                       uint32_t(textures.size()),
                                       builder.materials.data(),
                                       uint32_t(builder.materials.size()),
                                       map.data(),
                                       uint32_t(map.size())};
  uint64_t resource = 0;
  if (!ModelRenderer().Create(&definition, &resource))
    throw std::runtime_error(std::string("Native model upload rejected: ") +
                             name);
  modelResources.emplace(name, resource);
  for(const auto &material:decoded.materials)modelMaterialPaths[resource].push_back(material.name);
  char message[1024];
  std::snprintf(message, sizeof(message),
                "Actual model uploaded: %s, vertices=%zu triangles=%zu "
                "materials=%zu missing=%u",
                name, decoded.vertices.size(), decoded.indices.size() / 3,
                builder.materials.size(), builder.missing);
  BlueTier0Binding::Get().WriteText(BlueTier0LogLevel::Info, "ModelRender",
                                    message);
  return resource;
}
} // namespace
void BlueBridge_BeginModelFrame(float simulationTime) {
  spriteViewModel = 0;
  spriteFov = 0;
  if (!WaterRenderer().SetTime(simulationTime))
    throw std::runtime_error("Cannot publish water simulation time");
  if (!ModelRenderer().Begin())
    throw std::runtime_error("Cannot begin native model frame");
}
void BlueBridge_ResetModelRendering() {
  modelResources.clear();
  modelMaterialPaths.clear();
  spriteResources.clear();
  effectDimensions.clear();
  effectRegions.clear();
  pendingMarks.clear();
  pendingSprites.clear();
  ModelRenderer().Clear();
}
uint32_t __cdecl BlueBridge_SubmitModelPacket(
    const BlueSourceModelPacket *source) {
  if (!source || source->size != sizeof(*source) || !source->name ||
      source->boneCount > 256 || (source->boneCount && !source->bones))
    return 0;
  // 快速失败没有栈可看，最后一次模型提交要先落盘。
  // Fastfail leaves no stack; the last model submission is flushed to disk.
  BlueSource::Crash::SetOperation(source->name);
  BlueModelRenderPose pose{};
  pose.size = sizeof(pose);
  pose.resource = LoadModelResource(source->name);
  pose.instance = source->instance;
  std::vector<float> bones(source->boneCount * 12);
  // 位置和骨骼都作 S*M*S 变换，保持蒙皮、模型原点和世界坐标一致。
  // Reflect both sides of each affine matrix so skinning and world coordinates
  // agree.
  for (int r = 0; r < 3; ++r)
    for (int c = 0; c < 4; ++c) {
      const float sign = (r == 1 ? -1.f : 1.f) * (c == 1 ? -1.f : 1.f);
      pose.transform[r * 4 + c] = source->transform[r * 4 + c] * sign;
      for (uint32_t b = 0; b < source->boneCount; ++b)
        bones[b * 12 + r * 4 + c] = source->bones[b * 12 + r * 4 + c] * sign;
    }
  pose.bones = bones.data();
  pose.boneCount = source->boneCount;
  pose.skin = source->skin;
  pose.body = source->body;
  pose.viewModel = source->viewModel;
  pose.viewModelFov = source->viewModelFov;
  std::copy_n(source->color, 4, pose.color);
  if (!ModelRenderer().Submit(&pose))
    throw std::runtime_error(std::string("Actual model pose rejected: ") +
                             source->name);
  spriteViewModel = source->viewModel;
  spriteFov = source->viewModelFov;
  return 1;
}

uint64_t BlueBridge_GetEffectMaterialResource(const char *name) {
    auto resource = spriteResources.find(name);
    if (resource == spriteResources.end()) {
      const auto *content = BlueBridge_GetConfiguredServerContent();
      if (!content) throw std::runtime_error("No content for sprite rendering");
      Builder builder(*content);
      BlueSource::MaterialAsset source;std::string error;
      float scale=1;std::string baseMaterial=name;float regionPosition[2]{},regionSize[2]{};bool region=false;
      if(BlueSource::LoadVmt(*content,name,source,error)){
        scale=MaterialFloat(source.definition,"$decalscale",1);
        if(BlueSource::KeyValuesNameEquals(source.shaderName,"Subrect")){
            const auto *material=source.definition.Find("$material");
            if(!material||material->value.empty())throw std::runtime_error("Subrect material has no atlas material");
            baseMaterial=material->value;MaterialVector(source.definition,"$pos",regionPosition,2);
            MaterialVector(source.definition,"$size",regionSize,2);region=true;
        }
        if(CommandLine()->CheckParm("-blue_surface_trace"))for(const auto &key:source.definition.children){
            const auto text=std::string("[SurfaceMaterial] ")+name+" shader="+source.shaderName+" "+key.key+"="+key.value;
            BlueTier0Binding::Get().WriteText(BlueTier0LogLevel::Info,"Surface",text.c_str());
        }
      }
      const uint32_t materialMap = builder.Material(baseMaterial);
      builder.materials[materialMap].flags |= BlueWorldNoCull;
      const auto &texture=builder.images.at(builder.materials[materialMap].texture).info;
      effectDimensions[name]={float(region?regionSize[0]:texture.width)*scale,float(region?regionSize[1]:texture.height)*scale};
      if(region){
          if(regionPosition[0]<0||regionPosition[1]<0||regionSize[0]<=0||regionSize[1]<=0||
             regionPosition[0]+regionSize[0]>texture.width||regionPosition[1]+regionSize[1]>texture.height)
              throw std::runtime_error("Subrect exceeds its material atlas");
          effectRegions[name]={regionPosition[0]/texture.width,regionPosition[1]/texture.height,
              (regionPosition[0]+regionSize[0])/texture.width,(regionPosition[1]+regionSize[1])/texture.height};
      }
      std::vector<BlueWorldRenderTexture> textures;
      for (auto &image : builder.images) {
        image.info.data = image.bytes.data();
        image.info.bytes = uint32_t(image.bytes.size());
        textures.push_back(image.info);
      }
      BlueModelVertex vertices[4]{};
      const float points[4][4]{{-.5f,-.5f,0,1},{-.5f,.5f,0,0},
                               {.5f,.5f,1,0},{.5f,-.5f,1,1}};
      for (int i = 0; i < 4; ++i) {
        vertices[i].position[0] = points[i][0];
        vertices[i].position[1] = points[i][1];
        vertices[i].normal[2] = 1;
        vertices[i].uv[0] = points[i][2]; vertices[i].uv[1] = points[i][3];
      }
      const uint32_t indices[]{0,1,2,0,2,3}, skin = 0;
      const BlueModelMesh mesh{0,0,1,0,0,6};
      BlueModelMaterial material{};
      std::snprintf(material.name, sizeof(material.name), "%s", name);
      BlueModelDefinition geometry{}; geometry.size = sizeof(geometry);
      geometry.name = name; geometry.vertices = vertices; geometry.vertexCount = 4;
      geometry.indices = indices; geometry.indexCount = 6;
      geometry.meshes = &mesh; geometry.meshCount = 1;
      geometry.materials = &material; geometry.materialCount = 1;
      geometry.skins = &skin; geometry.skinSlotCount = geometry.skinFamilyCount = 1;
      const BlueModelRenderDefinition definition{sizeof(definition), &geometry,
          textures.data(), uint32_t(textures.size()), builder.materials.data(),
          uint32_t(builder.materials.size()), &materialMap, 1};
      uint64_t handle = 0;
      if (!ModelRenderer().Create(&definition, &handle))
        throw std::runtime_error("Native sprite geometry upload failed");
      resource = spriteResources.emplace(name, handle).first;
    }
    return resource->second;
}

bool BlueBridge_SampleSurface(const char *model,const float *origin,const float *angles,
    const float *start,const float *end,float *rgb,char *material,uint32_t capacity){
  float nativeStart[3],delta[3],transform[12]{};
  for(int i=0;i<3;++i){const float sign=i==1?-1.f:1.f;nativeStart[i]=start[i]*sign;delta[i]=(end[i]-start[i])*sign;rgb[i]=1;}
  if(material&&capacity)material[0]=0;
  uint64_t resource=0;
  if(model&&*model){
    resource=LoadModelResource(model);
    constexpr float radians=3.14159265358979323846f/180.f;
    const float sp=std::sin(angles[0]*radians),cp=std::cos(angles[0]*radians),sy=std::sin(angles[1]*radians),cy=std::cos(angles[1]*radians),sr=std::sin(angles[2]*radians),cr=std::cos(angles[2]*radians);
    const float rotation[3][3]{{cp*cy,sr*sp*cy-cr*sy,cr*sp*cy+sr*sy},
      {cp*sy,sr*sp*sy+cr*cy,cr*sp*sy-sr*cy},{-sp,sr*cp,cr*cp}};
    for(int r=0;r<3;++r){for(int c=0;c<3;++c)transform[r*4+c]=rotation[r][c]*(r==1?-1.f:1.f)*(c==1?-1.f:1.f);
      transform[r*4+3]=origin[r]*(r==1?-1.f:1.f);}
  }
  uint32_t slot=0;
  const auto result=BlueWorldServiceBinding::Acquire<BlueModelDecalAPI>("BlueEngine_GetModelDecalAPI",1).Sample(
      resource,transform,nativeStart,delta,rgb,&slot);
  if(result==BlueEntityResult::NotReady)return false;
  if(result!=BlueEntityResult::Ok)throw std::runtime_error("Native surface sample rejected: "+std::to_string(uint32_t(result)));
  const auto &paths=resource?modelMaterialPaths.at(resource):worldMaterialPaths;
  if(material&&capacity&&slot<paths.size())std::snprintf(material,capacity,"%s",paths[slot].c_str());
  return true;
}

void BlueBridge_ProjectSurfaceDecal(uint64_t target,const char *name,const float *start,
    const float *delta,const float *up,uint32_t point,uint32_t front,const float *color){
  if(!name||!*name)return;
  if(pendingMarks.size()>=4096)throw std::runtime_error("Surface mark queue overflow");
  std::string selected=name;
  if(target){const auto *content=BlueBridge_GetConfiguredServerContent();BlueSource::MaterialAsset material;std::string error;
    if(content&&BlueSource::LoadVmt(*content,name,material,error))
      if(const auto *model=material.definition.Find("$modelmaterial");model&&!model->value.empty())selected=model->value;
  }
  BlueSurfaceMark mark{};mark.size=sizeof(mark);mark.target=target;
  mark.appearance=BlueBridge_GetEffectMaterialResource(selected.c_str());
  const auto dimensions=effectDimensions.at(selected);mark.width=dimensions[0];mark.height=dimensions[1];
  if(auto region=effectRegions.find(selected);region!=effectRegions.end()){mark.useUVRegion=1;std::copy_n(region->second.data(),4,mark.uvRegion);}
  mark.pointProjection=point;mark.frontSurfaceOnly=front;
  for(int axis=0;axis<3;++axis){const float sign=axis==1?-1.f:1.f;
    mark.start[axis]=start[axis]*sign;mark.delta[axis]=delta[axis]*sign;mark.up[axis]=up[axis]*sign;}
  // Source's hitbox-accurate decal ray can encode a unit surface normal rather
  // than a shot segment. Expand that projector around the impact before calling
  // the generic finite-ray API, then restrict projection to the front surface.
  if(!point&&front){float length=0;for(float v:mark.delta)length+=v*v;
    if(length>1e-8f&&length<=4){length=std::sqrt(length);const float reach=(std::max)(mark.width,mark.height);
      for(int i=0;i<3;++i){const float axis=mark.delta[i]/length;mark.start[i]-=axis*reach;mark.delta[i]=axis*reach*2;}}}
  std::copy_n(color,4,mark.color);pendingMarks.push_back(mark);
  if(CommandLine()->CheckParm("-blue_surface_trace")) {
    char message[512];std::snprintf(message,sizeof(message),"[SurfaceTimeline] target=%llu name=%s start=(%.3f %.3f %.3f) delta=(%.3f %.3f %.3f) extent=(%.3f %.3f) point=%u front=%u",
      static_cast<unsigned long long>(target),name,mark.start[0],mark.start[1],mark.start[2],mark.delta[0],mark.delta[1],mark.delta[2],mark.width,mark.height,point,front);
    BlueTier0Binding::Get().WriteText(BlueTier0LogLevel::Info,"Surface",message);
  }
}
void BlueBridge_RemoveSurfaceDecals(uint64_t target){
  std::erase_if(pendingMarks,[&](const auto&m){return target==UINT64_MAX||m.target==target||(target==UINT64_MAX-1&&m.target!=0);});
  BlueWorldServiceBinding::Acquire<BlueModelDecalAPI>("BlueEngine_GetModelDecalAPI",1).Remove(target);
}
void BlueBridge_FlushSurfaceDecals(){
  const auto &api=BlueWorldServiceBinding::Acquire<BlueModelDecalAPI>("BlueEngine_GetModelDecalAPI",1);
  for(auto mark=pendingMarks.begin();mark!=pendingMarks.end();){const auto result=api.Project(&*mark);
    if(result==BlueEntityResult::NotReady){++mark;continue;}
    if(result!=BlueEntityResult::Ok)throw std::runtime_error("Native surface projection rejected: "+std::to_string(uint32_t(result)));
    mark=pendingMarks.erase(mark);
  }
}

extern uint64_t BlueBridge_GetBoundMaterialHandle();
extern "C" BLUE_BRIDGE_API uint32_t __cdecl BlueBridge_SubmitSpritePacket(
    const BlueSourceSpritePacket *packet) {
  if (!packet || packet->size != sizeof(*packet) ||
      !std::isfinite(packet->width) || !std::isfinite(packet->height) ||
      packet->width < 0 || packet->height < 0)
    return 0;
  for (int axis = 0; axis < 3; ++axis)
    if (!std::isfinite(packet->origin[axis]) || !std::isfinite(packet->right[axis]) ||
        !std::isfinite(packet->up[axis]))
      return 0;
  if (!packet->width || !packet->height || !packet->color[3])
    return 1;
  const auto material = BlueBridge_GetBoundMaterialHandle();
  if (!material || pendingSprites.size() >= 4096)
    return 0;
  pendingSprites.push_back({*packet, material, spriteViewModel, spriteFov});
  return 1;
}

void BlueBridge_FlushSpritePackets() {
  if (pendingSprites.empty()) return;
  const auto &catalog = BlueWorldServiceBinding::Acquire<BlueMaterialCatalogAPI>(
      "BlueEngine_GetMaterialCatalogAPI", 1);
  uint64_t instance = uint64_t(1) << 63;
  for (const auto &sprite : pendingSprites) {
    BlueMaterialInfo info{}; info.size = sizeof(info);
    if (catalog.Read(sprite.material, &info) != BlueEntityResult::Ok)
      throw std::runtime_error("Cannot read the bound sprite material");
    const auto resource = BlueBridge_GetEffectMaterialResource(info.name);
    BlueModelRenderPose pose{}; pose.size = sizeof(pose);
    pose.resource = resource; pose.instance = ++instance;
    for (int axis = 0; axis < 3; ++axis) {
      const float sign = axis == 1 ? -1.f : 1.f;
      pose.transform[axis*4] = sprite.packet.right[axis] * sprite.packet.width * sign;
      pose.transform[axis*4+1] = sprite.packet.up[axis] * sprite.packet.height * sign;
      // A perpendicular basis keeps normal transforms nonsingular.
      const int a = (axis+1)%3, b = (axis+2)%3;
      pose.transform[axis*4+2] = (sprite.packet.right[a]*sprite.packet.up[b] -
                                 sprite.packet.right[b]*sprite.packet.up[a]) * sign;
      pose.transform[axis*4+3] = sprite.packet.origin[axis] * sign;
      pose.color[axis] = float(sprite.packet.color[axis]) / 255.f * info.color[axis];
    }
    pose.color[3] = float(sprite.packet.color[3]) / 255.f;
    pose.viewModel = sprite.viewModel; pose.viewModelFov = sprite.fov;
    if (!ModelRenderer().Submit(&pose))
      throw std::runtime_error("Native sprite pose rejected");
  }
  pendingSprites.clear();
}
