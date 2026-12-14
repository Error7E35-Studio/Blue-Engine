// Copyright (c) 2026 Error7E35 Studio (Blue Engine contributions).
// See the repository LICENSE.txt for Blue Engine licensing terms.

#pragma once

#include "ContentSystem.h"
#include "SourceSceneCodec.h"
#include "SourceMdlLoader.h"
#include "../../Blue Engine Core/Engine/BlueStaticPropAPI.h"

#include <array>
#include <cmath>
#include <cstring>
#include <map>
#include <set>
#include <stdexcept>
#include <string>
#include <vector>

namespace BlueSource::StaticProps
{
    // 所有文件内偏移都按整数校验，不直接解引用序列化指针。
    // Validate serialized offsets as integers; never treat them as live pointers.
    class Bytes
    {
    public:
        explicit Bytes(const std::vector<uint8_t>& bytes) : m_bytes(bytes) {}

        size_t Range(int64_t offset, uint64_t count) const
        {
            if (offset < 0 || uint64_t(offset) > m_bytes.size() ||
                count > m_bytes.size() - size_t(offset))
            {
                throw std::runtime_error("Static-prop data range exceeds its file.");
            }
            return size_t(offset);
        }

        template<class T> T Read(size_t offset) const
        {
            Range(int64_t(offset), sizeof(T));
            T value;
            std::memcpy(&value, m_bytes.data() + offset, sizeof(T));
            return value;
        }

        float Float(size_t offset) const
        {
            const float value = Read<float>(offset);
            if (!std::isfinite(value)) throw std::runtime_error("Non-finite static-prop value.");
            return value;
        }

        std::string Name(size_t offset, size_t capacity) const
        {
            Range(int64_t(offset), capacity);
            const char* first = reinterpret_cast<const char*>(m_bytes.data() + offset);
            const auto* end = static_cast<const char*>(std::memchr(first, 0, capacity));
            if (!end || first == end) throw std::runtime_error("Invalid static-prop model name.");
            return {first, size_t(end - first)};
        }

    private:
        const std::vector<uint8_t>& m_bytes;
    };

    struct Instance
    {
        std::string model;
        BlueStaticProp prop{};
    };

    struct DecodedScene
    {
        std::vector<BlueStaticProp> props;
        std::vector<BlueStaticHull> hulls;
        std::vector<BlueStaticVertex> vertices;
        std::vector<uint32_t> indices;

        BlueStaticSceneDefinition Definition() const
        {
            return {sizeof(BlueStaticSceneDefinition), props.data(), uint32_t(props.size()),
                hulls.data(), uint32_t(hulls.size()), vertices.data(), uint32_t(vertices.size()),
                indices.data(), uint32_t(indices.size())};
        }
    };

    inline void Require(bool condition, const char* reason)
    {
        if (!condition) throw std::runtime_error(reason);
    }

    inline std::vector<uint8_t> ReadFile(const ContentSystem& content, const std::string& path)
    {
        std::vector<uint8_t> bytes;
        std::string backing, error;
        if (!content.ReadFile(path, bytes, backing, error))
            throw std::runtime_error(path + ": " + error);
        Require(bytes.size() <= 256u*1024u*1024u, "Static-prop asset exceeds 256 MiB.");
        return bytes;
    }

    inline void ReadTransform(const Bytes& bytes, size_t offset, BlueStaticProp& prop)
    {
        constexpr double radians = 0.017453292519943295;
        const double pitch = bytes.Float(offset + 12) * radians;
        const double yaw = bytes.Float(offset + 16) * radians;
        const double roll = bytes.Float(offset + 20) * radians;
        const double sp = std::sin(pitch), cp = std::cos(pitch);
        const double sy = std::sin(yaw), cy = std::cos(yaw);
        const double sr = std::sin(roll), cr = std::cos(roll);
        const double matrix[12]{
            cp*cy, sr*sp*cy-cr*sy, cr*sp*cy+sr*sy, bytes.Float(offset),
            cp*sy, sr*sp*sy+cr*cy, cr*sp*sy-sr*cy, bytes.Float(offset+4),
            -sp, sr*cp, cr*cp, bytes.Float(offset+8)
        };

        // 对局部和世界坐标同时反射 Y：BlueMatrix = S * SourceMatrix * S。
        // Reflect both coordinate bases, not just the translation column.
        for (int row = 0; row < 3; ++row)
            for (int column = 0; column < 4; ++column)
                prop.localToWorld[row*4+column] = float(matrix[row*4+column] *
                    (row == 1 ? -1.0 : 1.0) * (column == 1 ? -1.0 : 1.0));
        prop.angles[0] = bytes.Float(offset+12);
        prop.angles[1] = -bytes.Float(offset+16);
        prop.angles[2] = -bytes.Float(offset+20);
    }

    inline std::vector<Instance> ReadInstances(const std::vector<uint8_t>& bsp)
    {
        Require(bsp.size() <= 512u*1024u*1024u, "Static-prop BSP exceeds 512 MiB.");
        Bytes file(bsp);
        file.Range(0, 1036);
        Require(file.Read<uint32_t>(0) == 0x50534256 && file.Read<int32_t>(4) == 20,
            "Static props require a supported VBSP v20 file.");
        const int32_t gameOffset = file.Read<int32_t>(8 + 35*16);
        const int32_t gameLength = file.Read<int32_t>(12 + 35*16);
        Require(gameLength >= 0, "Negative BSP game-lump length.");
        if (!gameLength) return {};
        file.Range(gameOffset, uint32_t(gameLength));
        const int32_t entryCount = file.Read<int32_t>(size_t(gameOffset));
        Require(entryCount >= 0 && entryCount <= 4096 &&
            uint64_t(entryCount)*16+4 <= uint32_t(gameLength), "Invalid BSP game-lump directory.");

        std::vector<uint8_t> payload;
        uint16_t version = 0;
        bool found = false;
        for (int32_t index = 0; index < entryCount; ++index)
        {
            const size_t entry = size_t(gameOffset) + 4 + size_t(index)*16;
            if (file.Read<uint32_t>(entry) != 0x73707270) continue;
            Require(!found, "Duplicate sprp game lump.");
            found = true;
            version = file.Read<uint16_t>(entry+6);
            const int32_t offset = file.Read<int32_t>(entry+8);
            const int32_t length = file.Read<int32_t>(entry+12);
            Require(length > 0 && length <= 64*1024*1024, "Invalid sprp payload length.");
            file.Range(offset, uint32_t(length));
            payload.assign(bsp.begin()+offset, bsp.begin()+offset+length);
            if (SceneIsCompressed(payload.data(), uint32_t(payload.size())))
                payload = DecodeSceneBytes(payload);
            else
                Require((file.Read<uint16_t>(entry+4) & 1u) == 0,
                    "Compressed sprp payload has no Source LZMA header.");
        }
        if (!found) return {};

        // 记录尺寸来自本地 SDK gamebspfile.h；未知版本不猜布局。
        // Support the SDK's explicit v4/v5/v6/v10 layouts; reject unknown layouts.
        size_t stride = 0;
        switch (version)
        {
        case 4: stride = 56; break;
        case 5: stride = 60; break;
        case 6: stride = 64; break;
        case 10: stride = 72; break;
        default: throw std::runtime_error("Unsupported static-prop lump version " + std::to_string(version));
        }

        Bytes bytes(payload);
        const int32_t modelCount = bytes.Read<int32_t>(0);
        Require(modelCount >= 0 && modelCount <= 65535, "Invalid static-prop model dictionary.");
        bytes.Range(4, uint64_t(modelCount)*128);
        std::vector<std::string> models;
        for (int32_t index = 0; index < modelCount; ++index)
            models.push_back(MdlLoader::Normalize(bytes.Name(4+size_t(index)*128,128).c_str()));

        size_t cursor = 4 + size_t(modelCount)*128;
        const int32_t leafCount = bytes.Read<int32_t>(cursor);
        Require(leafCount >= 0 && leafCount <= 4*1024*1024, "Invalid static-prop leaf table.");
        cursor += 4;
        bytes.Range(int64_t(cursor), uint64_t(leafCount)*2);
        cursor += size_t(leafCount)*2;
        const int32_t propCount = bytes.Read<int32_t>(cursor);
        Require(propCount >= 0 && propCount <= 65534, "Too many static props.");
        cursor += 4;
        bytes.Range(int64_t(cursor), uint64_t(propCount)*stride);
        Require(cursor + size_t(propCount)*stride == payload.size(), "Unexpected sprp trailing data/layout.");

        std::vector<Instance> instances;
        for (int32_t index = 0; index < propCount; ++index)
        {
            const size_t at = cursor + size_t(index)*stride;
            const uint16_t model = bytes.Read<uint16_t>(at+24);
            const uint16_t firstLeaf = bytes.Read<uint16_t>(at+26);
            const uint16_t leaves = bytes.Read<uint16_t>(at+28);
            Require(model < models.size(), "Static prop references an invalid model.");
            Require(firstLeaf <= leafCount && leaves <= leafCount-firstLeaf, "Static prop leaf span is invalid.");
            Instance instance;
            instance.model = models[model];
            instance.prop.size = sizeof(BlueStaticProp);
            instance.prop.solid = bytes.Read<uint8_t>(at+30);
            instance.prop.flags = version == 10 ? bytes.Read<uint32_t>(at+64) : bytes.Read<uint8_t>(at+31);
            instance.prop.skin = bytes.Read<int32_t>(at+32);
            instance.prop.collisionBits = instance.prop.solid ? 1u : 0u;
            Require(instance.prop.solid == 0 || instance.prop.solid == 2 || instance.prop.solid == 6,
                "Unsupported static-prop solid type.");
            ReadTransform(bytes, at, instance.prop);
            instances.push_back(std::move(instance));
        }
        return instances;
    }

    inline void AddBoxHull(const BlueStaticProp& prop, DecodedScene& scene)
    {
        BlueStaticHull hull{};
        hull.firstVertex = uint32_t(scene.vertices.size());
        hull.vertexCount = 8;
        hull.firstIndex = uint32_t(scene.indices.size());
        for (int corner = 0; corner < 8; ++corner)
        {
            BlueStaticVertex vertex{};
            for (int axis = 0; axis < 3; ++axis)
                vertex.position[axis] = corner & (1 << axis) ? prop.localMaxs[axis] : prop.localMins[axis];
            scene.vertices.push_back(vertex);
        }
        constexpr uint32_t triangles[]{
            0,2,3, 0,3,1, 4,5,7, 4,7,6,
            0,1,5, 0,5,4, 2,6,7, 2,7,3,
            0,4,6, 0,6,2, 1,3,7, 1,7,5
        };
        for (uint32_t vertex : triangles) scene.indices.push_back(hull.firstVertex+vertex);
        hull.indexCount = uint32_t(std::size(triangles));
        scene.hulls.push_back(hull);
    }

    inline void ReadLedge(const Bytes& bytes, size_t ledge, size_t solidBegin,
        size_t solidEnd, DecodedScene& scene)
    {
        Require(scene.hulls.size() < 65536, "Static scene exceeds the convex-piece limit.");
        bytes.Range(int64_t(ledge),16);
        const int32_t pointOffset = bytes.Read<int32_t>(ledge);
        const int16_t triangleCount = bytes.Read<int16_t>(ledge+12);
        Require(triangleCount >= 4 && triangleCount <= 16384, "Invalid PHY convex triangle count.");
        Require(ledge <= solidEnd && uint64_t(triangleCount)*16+16 <= solidEnd-ledge,
            "PHY triangles exceed their solid.");

        BlueStaticHull hull{};
        hull.firstVertex = uint32_t(scene.vertices.size());
        hull.firstIndex = uint32_t(scene.indices.size());
        std::map<uint16_t,uint32_t> vertices;
        for (int triangle = 0; triangle < triangleCount; ++triangle)
            for (int edge = 0; edge < 3; ++edge)
            {
                const uint16_t index = bytes.Read<uint16_t>(ledge+16+size_t(triangle)*16+4+edge*4);
                auto found = vertices.find(index);
                if (found == vertices.end())
                {
                    const int64_t position = int64_t(ledge)+pointOffset+int64_t(index)*16;
                    Require(position >= int64_t(solidBegin) && uint64_t(position)+16 <= solidEnd,
                        "PHY vertex exceeds its solid.");
                    bytes.Range(position,16);

                    // IVP 文件顶点为米制 Y-up；转为 Source 英寸，再反射到 Blue Y。
                    // IVP (x,y,z) -> Blue inches (x,-z,-y), with 1 inch = 0.0254 m.
                    constexpr double inchesPerMeter = 1.0/0.0254;
                    BlueStaticVertex vertex{{
                        float(bytes.Float(size_t(position))*inchesPerMeter),
                        float(-bytes.Float(size_t(position)+8)*inchesPerMeter),
                        float(-bytes.Float(size_t(position)+4)*inchesPerMeter)
                    }};
                    const uint32_t nativeIndex = uint32_t(scene.vertices.size());
                    Require(nativeIndex < 4u*1024u*1024u, "Static scene exceeds the vertex limit.");
                    scene.vertices.push_back(vertex);
                    found = vertices.emplace(index,nativeIndex).first;
                }
                Require(scene.indices.size() < 12u*1024u*1024u, "Static scene exceeds the index limit.");
                scene.indices.push_back(found->second);
            }
        hull.vertexCount = uint32_t(scene.vertices.size())-hull.firstVertex;
        hull.indexCount = uint32_t(scene.indices.size())-hull.firstIndex;
        Require(hull.vertexCount <= 8192, "PHY convex has too many unique vertices.");
        scene.hulls.push_back(hull);
    }

    inline void ReadPhysics(
        const std::vector<uint8_t>& file,
        uint32_t modelChecksum,
        DecodedScene& scene)
    {
        Bytes bytes(file);
        bytes.Range(0,16);
        const int32_t headerSize = bytes.Read<int32_t>(0);
        const int32_t solidCount = bytes.Read<int32_t>(8);
        Require(headerSize >= 16 && size_t(headerSize) <= file.size(), "Invalid PHY header size.");
        Require(solidCount > 0 && solidCount <= 1024, "Invalid PHY solid count.");
        Require(bytes.Read<uint32_t>(12) == modelChecksum, "MDL/PHY checksum mismatch.");

        size_t cursor = size_t(headerSize);
        for (int32_t solid = 0; solid < solidCount; ++solid)
        {
            const int32_t length = bytes.Read<int32_t>(cursor);
            Require(length >= 48, "Truncated PHY solid.");
            cursor += 4;
            bytes.Range(int64_t(cursor),uint32_t(length));
            const size_t solidEnd = cursor+size_t(length);
            size_t surface = cursor;
            if (bytes.Read<uint32_t>(cursor) == 0x59485056) // VPHY
            {
                Require(bytes.Read<uint16_t>(cursor+4) == 0x0100,
                    "Unsupported VPHY collision version.");
                Require(bytes.Read<uint16_t>(cursor+6) == 0,
                    "Only polygonal PHY solids are supported.");
                surface += 28; // collide header (8) + compact-surface header (20)
            }
            else
            {
                const uint32_t legacyType = bytes.Read<uint32_t>(surface+44);
                Require(legacyType == 0 || legacyType == 0x53505649 || legacyType == 0x49565053,
                    "Unsupported legacy PHY surface type.");
            }
            Require(surface <= solidEnd && solidEnd-surface >= 48, "Truncated PHY compact surface.");
            const int32_t rootOffset = bytes.Read<int32_t>(surface+32);
            const int64_t first = int64_t(surface)+rootOffset;
            Require(first >= int64_t(cursor) && first+28 <= int64_t(solidEnd), "Invalid PHY ledge tree root.");

            std::vector<size_t> nodes{size_t(first)};
            std::set<size_t> visited;
            while (!nodes.empty())
            {
                const size_t node = nodes.back();
                nodes.pop_back();
                Require(node >= cursor && node <= solidEnd && solidEnd-node >= 28,
                    "PHY tree node exceeds its solid.");
                Require(visited.insert(node).second && visited.size() <= 65536,
                    "Cyclic or oversized PHY ledge tree.");
                const int32_t right = bytes.Read<int32_t>(node);
                if (right)
                {
                    const int64_t target = int64_t(node)+right;
                    Require(target >= int64_t(cursor) && target+28 <= int64_t(solidEnd),
                        "Invalid PHY right child.");
                    nodes.push_back(node+28);
                    nodes.push_back(size_t(target));
                }
                else
                {
                    const int64_t ledge = int64_t(node)+bytes.Read<int32_t>(node+4);
                    Require(ledge >= int64_t(cursor) && ledge+16 <= int64_t(solidEnd), "Invalid PHY compact ledge.");
                    ReadLedge(bytes, size_t(ledge), cursor, solidEnd, scene);
                }
            }
            cursor = solidEnd;
        }
    }
}
