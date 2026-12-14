// Copyright (c) 2026 Error7E35 Studio (Blue Engine contributions).
// See the repository LICENSE.txt for Blue Engine licensing terms.

#pragma once
#include "../../Blue Engine Core/Engine/BlueModelQueryAPI.h"
#include "SourceMdlLoader.h"
#include "SourceVmtLoader.h"
#include "SourceVtfLoader.h"
#include <set>

namespace BlueSource::ModelDetails
{
inline void Need(bool value, const char *reason)
{
    if (!value)
        throw std::runtime_error(reason);
}
class Bytes
{
  public:
    const std::vector<uint8_t> &data;
    explicit Bytes(const std::vector<uint8_t> &value) : data(value) {}
    size_t Range(int64_t offset, uint64_t count) const
    {
        Need(offset >= 0 && uint64_t(offset) <= data.size() && count <= data.size() - size_t(offset),
             "Model metadata exceeds its file.");
        return size_t(offset);
    }
    template <class T> T Read(size_t offset) const
    {
        Range(offset, sizeof(T));
        T value;
        std::memcpy(&value, data.data() + offset, sizeof(T));
        return value;
    }
    int32_t I(size_t offset) const
    {
        return Read<int32_t>(offset);
    }
    float F(size_t offset) const
    {
        const auto value = Read<float>(offset);
        Need(std::isfinite(value), "Non-finite model metadata.");
        return value;
    }
    std::string String(int64_t offset, size_t limit = 1023) const
    {
        Range(offset, 1);
        const auto *first = reinterpret_cast<const char *>(data.data() + offset);
        const auto available = (std::min)(data.size() - size_t(offset), limit + 1);
        const auto *last = static_cast<const char *>(std::memchr(first, 0, available));
        Need(last != nullptr, "Unterminated model metadata string.");
        return {first, size_t(last - first)};
    }
};
inline std::vector<uint8_t> ReadFile(const ContentSystem &content, const std::string &name)
{
    std::vector<uint8_t> bytes;
    std::string source, error;
    if (!content.ReadFile(name, bytes, source, error))
        throw std::runtime_error(name + ": " + error);
    Need(bytes.size() <= 256u * 1024u * 1024u, "Model metadata file exceeds 256 MiB.");
    return bytes;
}
struct Decoded
{
    uint32_t kind = BLUE_MODEL_MESH, frames = 1, width = 0, height = 0, contents = 0, flags = 0;
    float illumination[3]{};
    std::string text;
    std::vector<BlueModelPlane> planes;
    std::vector<BlueModelMaterial> materials;
    std::vector<uint16_t> autoplay;
    std::vector<uint8_t> adapter, vertex, stream;
    BlueModelDetails Definition() const
    {
        BlueModelDetails output{};
        output.size = sizeof(output);
        output.kind = kind;
        output.frames = frames;
        output.width = width;
        output.height = height;
        output.collisionBits = contents;
        output.flags = flags;
        std::copy(illumination, illumination + 3, output.illumination);
        output.text = text.c_str();
        output.planes = planes.data();
        output.planeCount = uint32_t(planes.size());
        output.autoplay = autoplay.data();
        output.autoplayCount = uint32_t(autoplay.size());
        output.adapterImage = adapter.data();
        output.adapterBytes = uint32_t(adapter.size());
        output.vertexImage = vertex.data();
        output.vertexBytes = uint32_t(vertex.size());
        output.streamImage = stream.data();
        output.streamBytes = uint32_t(stream.size());
        return output;
    }
};

inline uint32_t MaterialFlags(const ContentSystem &content, const std::string &name)
{
    MaterialAsset material;
    std::string error;
    if (!LoadVmt(content, name, material, error))
    {
        // Like Source's error material: missing shading does not invalidate the
        // studio model or its precache index. The renderer owns the error texture.
        BlueTier0Binding::Get().WriteText(BlueTier0LogLevel::Warning, "ModelMaterial",
            ("Using error material for " + name + ": " + error).c_str());
        return 0;
    }
    uint32_t flags = 0;
    if (material.translucent || material.additive || material.alpha < 1)
        flags |= BLUE_MODEL_TRANSLUCENT;
    if (material.definition.Find("Proxies"))
        flags |= BLUE_MODEL_PROXY;
    if ((material.shaderName.size() >= 16 &&
         KeyValuesNameEquals(material.shaderName.substr(0, 16), "VertexLitGeneric")) ||
        KeyValuesNameEquals(material.shaderName, "Eyes") || KeyValuesNameEquals(material.shaderName, "Teeth"))
        flags |= BLUE_MODEL_VERTEX_LIT;
    for (const char *key : {"$basetexture", "$refracttexture", "$reflecttexture"})
        if (const auto *value = material.definition.Find(key))
            if (value->value.find("_rt_") != std::string::npos)
                flags |= BLUE_MODEL_FRAMEBUFFER;
    return flags;
}

// 在交给 SDK 内联访问之前检查表和字符串；不把未经验证的文件指针暴露出去。
// Validate table/string ranges before allowing SDK inline access to an image.
inline void ValidateStudio(const std::vector<uint8_t> &image)
{
    Bytes b(image);
    b.Range(0, sizeof(studiohdr_t));
    Need(b.I(offsetof(studiohdr_t, id)) == 0x54534449, "Invalid studio image magic.");
    Need(b.I(offsetof(studiohdr_t, version)) >= 44 && b.I(offsetof(studiohdr_t, version)) <= 48,
         "Unsupported studio image version.");
    Need(b.I(offsetof(studiohdr_t, length)) == int(image.size()),
         "Studio image length does not match its payload.");
    b.String(offsetof(studiohdr_t, name), 63);
    auto table = [&](size_t countField, size_t offsetField, size_t stride, uint32_t maximum) {
        const int count = b.I(countField), offset = b.I(offsetField);
        Need(count >= 0 && uint32_t(count) <= maximum, "Studio table count is invalid.");
        if (count)
            Need(offset >= int(sizeof(studiohdr_t)), "Studio table overlaps its header.");
        b.Range(offset, uint64_t(count) * stride);
        return std::make_pair(size_t(offset), count);
    };
    const auto animations = table(offsetof(studiohdr_t, numlocalanim), offsetof(studiohdr_t, localanimindex),
                                  sizeof(mstudioanimdesc_t), 65535);
    const auto sequences = table(offsetof(studiohdr_t, numlocalseq), offsetof(studiohdr_t, localseqindex),
                                 sizeof(mstudioseqdesc_t), 65535);
    const auto attachments =
        table(offsetof(studiohdr_t, numlocalattachments), offsetof(studiohdr_t, localattachmentindex),
              sizeof(mstudioattachment_t), 65535);
    const auto includes = table(offsetof(studiohdr_t, numincludemodels),
                                offsetof(studiohdr_t, includemodelindex), sizeof(mstudiomodelgroup_t), 65535);
    const auto poses =
        table(offsetof(studiohdr_t, numlocalposeparameters), offsetof(studiohdr_t, localposeparamindex),
              sizeof(mstudioposeparamdesc_t), 65535);
    const auto blocks = table(offsetof(studiohdr_t, numanimblocks), offsetof(studiohdr_t, animblockindex),
                              sizeof(mstudioanimblock_t), 65535);
    (void)blocks;
    for (int index = 0; index < animations.second; ++index)
    {
        const auto at = animations.first + size_t(index) * sizeof(mstudioanimdesc_t);
        Need(b.I(at + offsetof(mstudioanimdesc_t, baseptr)) == -int(at),
             "Animation header back-pointer is invalid.");
        b.String(int64_t(at) + b.I(at + offsetof(mstudioanimdesc_t, sznameindex)));
        Need(b.I(at + offsetof(mstudioanimdesc_t, numframes)) >= 0, "Negative animation frame count.");
    }
    for (int index = 0; index < sequences.second; ++index)
    {
        const auto at = sequences.first + size_t(index) * sizeof(mstudioseqdesc_t);
        Need(b.I(at + offsetof(mstudioseqdesc_t, baseptr)) == -int(at),
             "Sequence header back-pointer is invalid.");
        b.String(int64_t(at) + b.I(at + offsetof(mstudioseqdesc_t, szlabelindex)));
        b.String(int64_t(at) + b.I(at + offsetof(mstudioseqdesc_t, szactivitynameindex)));
        const int events = b.I(at + offsetof(mstudioseqdesc_t, numevents));
        Need(events >= 0 && events <= 65535, "Invalid sequence event count.");
        b.Range(int64_t(at) + b.I(at + offsetof(mstudioseqdesc_t, eventindex)),
                uint64_t(events) * sizeof(mstudioevent_t));
        const int gx = b.I(at + offsetof(mstudioseqdesc_t, groupsize)),
                  gy = b.I(at + offsetof(mstudioseqdesc_t, groupsize) + 4);
        Need(gx >= 0 && gy >= 0 && uint64_t(gx) * gy <= 1048576, "Invalid sequence blend table.");
        b.Range(int64_t(at) + b.I(at + offsetof(mstudioseqdesc_t, animindexindex)), uint64_t(gx) * gy * 2);
    }
    for (int index = 0; index < includes.second; ++index)
    {
        const auto at = includes.first + size_t(index) * sizeof(mstudiomodelgroup_t);
        b.String(int64_t(at) + b.I(at + offsetof(mstudiomodelgroup_t, sznameindex)));
    }
    for (int index = 0; index < attachments.second; ++index)
    {
        const auto at = attachments.first + size_t(index) * sizeof(mstudioattachment_t);
        b.String(int64_t(at) + b.I(at + offsetof(mstudioattachment_t, sznameindex)));
    }
    for (int index = 0; index < poses.second; ++index)
    {
        const auto at = poses.first + size_t(index) * sizeof(mstudioposeparamdesc_t);
        b.String(int64_t(at) + b.I(at + offsetof(mstudioposeparamdesc_t, sznameindex)));
    }
    const int second = b.I(offsetof(studiohdr_t, studiohdr2index));
    if (second)
    {
        b.Range(second, sizeof(studiohdr2_t));
        const int name = b.I(size_t(second) + offsetof(studiohdr2_t, sznameindex));
        if (name)
            b.String(int64_t(second) + name);
    }
}

inline Decoded Studio(const ContentSystem &content, const DecodedModel &model)
{
    Decoded result;
    result.adapter = ReadFile(content, model.name);
    Bytes original(result.adapter);
    const int length = original.I(offsetof(studiohdr_t, length));
    Need(length >= int(sizeof(studiohdr_t)) && size_t(length) <= result.adapter.size(),
         "Invalid studio declared size.");
    result.adapter.resize(size_t(length));
    ValidateStudio(result.adapter);
    Bytes bytes(result.adapter);
    result.contents = bytes.Read<uint32_t>(offsetof(studiohdr_t, contents));
    for (int axis = 0; axis < 3; ++axis)
        result.illumination[axis] =
            bytes.F(offsetof(studiohdr_t, illumposition) + axis * 4) * (axis == 1 ? -1.f : 1.f);
    const int size = bytes.I(offsetof(studiohdr_t, keyvaluesize));
    if (size)
    {
        Need(size > 0 && size <= 16 * 1024 * 1024, "Invalid model KeyValues size.");
        const int offset = bytes.I(offsetof(studiohdr_t, keyvalueindex));
        bytes.Range(offset, uint32_t(size));
        result.text = bytes.String(offset, size_t(size) - 1);
    }
    const int sequences = bytes.I(offsetof(studiohdr_t, numlocalseq));
    const int base = bytes.I(offsetof(studiohdr_t, localseqindex));
    for (int index = 0; index < sequences; ++index)
        if (bytes.I(size_t(base) + size_t(index) * sizeof(mstudioseqdesc_t) +
                    offsetof(mstudioseqdesc_t, flags)) &
            STUDIO_AUTOPLAY)
            result.autoplay.push_back(uint16_t(index));
    for (const auto &material : model.materials)
        result.flags |= MaterialFlags(content, material.name);
    const int flags = bytes.I(offsetof(studiohdr_t, flags));
    if (flags & STUDIOHDR_FLAGS_FORCE_OPAQUE)
        result.flags &= ~BLUE_MODEL_TRANSLUCENT;
    if (flags & STUDIOHDR_FLAGS_TRANSLUCENT_TWOPASS)
        result.flags |= BLUE_MODEL_TWO_PASS;
    if (flags & STUDIOHDR_FLAGS_USES_FB_TEXTURE)
        result.flags |= BLUE_MODEL_FRAMEBUFFER;
    const auto stem = model.name.substr(0, model.name.size() - 4);
    if (!model.vertices.empty())
        result.vertex = ReadFile(content, stem + ".vvd");
    const int blocks = bytes.I(offsetof(studiohdr_t, numanimblocks));
    if (blocks > 1)
    {
        const auto name = bytes.String(bytes.I(offsetof(studiohdr_t, szanimblocknameindex)));
        Need(name.find("..") == std::string::npos && name.find(':') == std::string::npos,
             "Unsafe animation stream name.");
        result.stream = ReadFile(content, name);
        const int at = bytes.I(offsetof(studiohdr_t, animblockindex));
        for (int block = 1; block < blocks; ++block)
        {
            const auto entry = size_t(at) + size_t(block) * sizeof(mstudioanimblock_t);
            const int first = bytes.I(entry), last = bytes.I(entry + 4);
            Need(first >= 0 && last >= first && uint64_t(last) <= result.stream.size(),
                 "Animation block exceeds its stream.");
        }
    }
    return result;
}

// BSP 子模型平面来自真实 face/texinfo/plane 表，不以 AABB 的六个面代替。
// Read actual BSP surfaces, not six substitute box planes.
inline std::vector<Decoded> Brush(const ContentSystem &content,const std::vector<uint8_t> &file)
{
    Bytes b(file);
    b.Range(0, 1036);
    Need(b.I(0) == 0x50534256 && b.I(4) == 20, "Model brush metadata requires BSP v20.");
    auto lump = [&](int id, size_t stride) {
        const int offset = b.I(8 + id * 16), length = b.I(12 + id * 16);
        Need(offset >= 0 && length >= 0 && size_t(length) % stride == 0 && b.I(20 + id * 16) == 0,
             "Invalid/compressed brush metadata lump.");
        b.Range(offset, uint32_t(length));
        return std::make_pair(size_t(offset), size_t(length) / stride);
    };
    const auto models = lump(14, 48), faces = lump(7, 56), planes = lump(1, 20), texinfo = lump(6, 72),
               nodes = lump(5, 32);
    const auto texdata = lump(2, 32), names = lump(44, 4), strings = lump(43, 1);
    Need(models.second && models.second <= 65535, "Invalid brush model count.");
    const int leafVersion = b.I(16 + 10 * 16);
    Need(leafVersion == 0 || leafVersion == 1, "Unsupported BSP leaf version.");
    const auto leaves = lump(10, leafVersion ? 32 : 56);
    std::vector<Decoded> output(models.second);
    for (size_t index = 0; index < models.second; ++index)
    {
        auto &model = output[index];
        model.kind = BLUE_MODEL_BRUSH;
        model.flags = 0;
        std::set<std::string> materialNames;
        const size_t at = models.first + index * 48;
        const int first = b.I(at + 40), count = b.I(at + 44);
        Need(first >= 0 && count >= 0 && uint64_t(first) + count <= faces.second,
             "Brush surface span exceeds the BSP.");
        for (int face = 0; face < count; ++face)
        {
            const auto surface = faces.first + size_t(first + face) * 56;
            const auto material = b.Read<int16_t>(surface + 10);
            Need(material >= 0 && size_t(material) < texinfo.second, "Invalid brush texinfo.");
            const int texture = b.I(texinfo.first + size_t(material) * 72 + 68);
            Need(texture >= 0 && size_t(texture) < texdata.second, "Invalid brush texture data index.");
            const int name = b.I(texdata.first + size_t(texture) * 32 + 12);
            Need(name >= 0 && size_t(name) < names.second, "Invalid brush material name index.");
            const int offset = b.I(names.first + size_t(name) * 4);
            Need(offset >= 0 && size_t(offset) < strings.second, "Invalid brush material name offset.");
            materialNames.insert(b.String(strings.first + size_t(offset),
                                          (std::min)(size_t(255), strings.second - size_t(offset) - 1)));
            if (b.I(texinfo.first + size_t(material) * 72 + 64) & 0x80)
                continue; // SURF_NODRAW
            const auto plane = b.Read<uint16_t>(surface);
            Need(plane < planes.second, "Invalid brush plane index.");
            const auto planeAt = planes.first + size_t(plane) * 20;
            const float sign = b.Read<uint8_t>(surface + 2) ? -1.f : 1.f;
            BlueModelPlane item{};
            item.distance = b.F(planeAt + 12) * sign;
            for (int axis = 0; axis < 3; ++axis)
            {
                const float basis = axis == 1 ? -1.f : 1.f;
                item.normal[axis] = b.F(planeAt + axis * 4) * sign * basis;
                item.origin[axis] = b.F(at + 24 + axis * 4) * basis;
            }
            model.planes.push_back(item);
        }
        std::vector<int> pending{b.I(at + 36)};
        std::set<int> visited;
        while (!pending.empty())
        {
            const int node = pending.back();
            pending.pop_back();
            if (node < 0)
            {
                const int64_t leaf = -1 - int64_t(node);
                Need(uint64_t(leaf) < leaves.second, "Brush tree references an invalid leaf.");
                model.contents |= b.Read<uint32_t>(leaves.first + size_t(leaf) * (leafVersion ? 32 : 56));
                continue;
            }
            Need(size_t(node) < nodes.second, "Brush tree references an invalid node.");
            Need(visited.insert(node).second, "Cyclic/shared BSP model node tree.");
            pending.push_back(b.I(nodes.first + size_t(node) * 32 + 4));
            pending.push_back(b.I(nodes.first + size_t(node) * 32 + 8));
        }
        for (const auto &name : materialNames)
        {
            model.flags |= MaterialFlags(content,name);
            BlueModelMaterial entry{};
            Need(name.size() < sizeof(entry.name), "Brush material name is too long.");
            std::memcpy(entry.name, name.c_str(), name.size() + 1);
            model.materials.push_back(entry);
        }
    }
    return output;
}

inline std::pair<DecodedModel, Decoded> Sprite(const ContentSystem &content, const std::string &name)
{
    MaterialAsset material;
    std::string error;
    TextureAsset texture;
    try
    {
        if (!LoadVmt(content, name, material, error))
            throw std::runtime_error(error);
        Need(!material.baseTexture.empty(), "Sprite material has no base texture.");
        const auto bytes = ReadFile(content, material.baseTexture);
        if (!LoadVtf(bytes.data(), bytes.size(), material.baseTexture, texture, error))
            throw std::runtime_error(error);
        Need(texture.width && texture.height && !texture.frames.empty(), "Sprite texture has no frames.");
    }
    catch (const std::runtime_error &failure)
    {
        BlueTier0Binding::Get().WriteText(BlueTier0LogLevel::Warning, "SpriteModel",
            ("Using error sprite for " + name + ": " + failure.what()).c_str());
        // Keep a valid billboard registration. Material/render adapters own the error texture.
        texture.width = texture.height = 32;
        texture.frames.resize(1);
    }
    DecodedModel model;
    model.name = name;
    model.hull.size = model.bounds.size = sizeof(BlueEntityBounds);
    for (int axis = 0; axis < 3; ++axis)
    {
        const float extent = .5f * float(axis == 2 ? texture.height : texture.width);
        model.hull.mins[axis] = model.bounds.mins[axis] = -extent;
        model.hull.maxs[axis] = model.bounds.maxs[axis] = extent;
    }
    Decoded result;
    result.kind = BLUE_MODEL_BILLBOARD;
    result.frames = uint32_t(texture.frames.size());
    result.width = texture.width;
    result.height = texture.height;
    result.flags = MaterialFlags(content, name);
    BlueModelMaterial slot{};
    Need(name.size() < sizeof(slot.name), "Sprite material name is too long.");
    std::memcpy(slot.name, name.c_str(), name.size() + 1);
    model.materials.push_back(slot);
    return {std::move(model), std::move(result)};
}
} // namespace BlueSource::ModelDetails
