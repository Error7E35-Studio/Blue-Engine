// Copyright (c) 2026 Error7E35 Studio (Blue Engine contributions).
// See the repository LICENSE.txt for Blue Engine licensing terms.

// Source 兼容层使用窄字符 ABI。
// Source compatibility interfaces use the narrow-character ABI.
#ifdef UNICODE
#undef UNICODE
#endif

#ifdef _UNICODE
#undef _UNICODE
#endif

// 根据真实编译器及目标架构补齐 SDK 标记。
// Derive SDK compiler markers from the actual compiler and target.
#if defined(_MSC_VER)

#ifndef COMPILER_MSVC
#define COMPILER_MSVC 1
#endif

#if defined(_M_X64)

#ifndef COMPILER_MSVC64
#define COMPILER_MSVC64 1
#endif

#ifndef PLATFORM_64BITS
#define PLATFORM_64BITS 1
#endif

#elif defined(_M_IX86)

#ifndef COMPILER_MSVC32
#define COMPILER_MSVC32 1
#endif

#endif
#endif

#include "BlueTier0Binding.h"
#include "BlueWorldVolumeAPI.h"
#include "BridgeExport.h"

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <limits>
#include <stdexcept>
#include <vector>

#include "BlueWorldVolumeTraceAPI.h"
#include "SourceWorldTrace.h"

#include "SourceEngineTraceBase.h"
#include "SourceWorldBrushInfo.h"
#include <algorithm>
#include <cmath>
#include <new>

namespace
{
std::vector<uint32_t> g_brushContents;

// 保留 Bridge 需要的 brush 几何元数据。
// Retain brush geometry metadata needed by Source adapters.
std::vector<BlueVolumePlane> g_brushPlanes;
std::vector<BlueWorldVolume> g_brushVolumes;

// BSP 分割树属于 Source 格式解析数据，留在 Bridge。
// Source-format BSP traversal metadata remains in Bridge.
struct SourceWorldNode
{
    float normal[3]{};
    float distance = 0.0f;
    int32_t children[2]{};
    bool valid = false;
};

std::vector<SourceWorldNode> g_worldNodes;
std::vector<int32_t> g_worldLeafContents;
int32_t g_worldHeadNode = -1;

bool g_ready = false;

const BlueWorldVolumeAPI &Core()
{
    static const BlueWorldVolumeAPI *api = []() -> const BlueWorldVolumeAPI * {
        HMODULE module = nullptr;

        if (!GetModuleHandleExW(0, L"Engine.dll", &module))
            BlueTier0Binding::Fail("Engine.dll is not loaded.");

        const auto query =
            reinterpret_cast<BlueWorldVolumeGetAPIFn>(GetProcAddress(module, "BlueEngine_GetWorldVolumeAPI"));

        if (!query)
        {
            FreeLibrary(module);
            BlueTier0Binding::Fail("BlueEngine_GetWorldVolumeAPI is missing.");
        }

        // 普通世界体积接口仍使用版本 1。
        // The ordinary world-volume API remains at version 1.
        const auto *result = query(1u, static_cast<uint32_t>(sizeof(BlueWorldVolumeAPI)));

        if (!result || result->version != 1u || result->size != sizeof(BlueWorldVolumeAPI) ||
            !result->Replace || !result->Clear || !result->QueryPoint)
        {
            FreeLibrary(module);
            BlueTier0Binding::Fail("Incompatible Core world-volume API.");
        }

        return result;
    }();

    return *api;
}

void Require(bool condition, const char *message)
{
    if (!condition)
        throw std::runtime_error(message);
}

void Report(const char *message)
{
    BlueTier0Binding::Get().WriteText(BlueTier0LogLevel::Error, "WorldBrushVolumes", message);
}

uint16_t U16(const uint8_t *p)
{
    return static_cast<uint16_t>(static_cast<uint16_t>(p[0]) | (static_cast<uint16_t>(p[1]) << 8));
}

uint32_t U32(const uint8_t *p)
{
    return static_cast<uint32_t>(p[0]) | (static_cast<uint32_t>(p[1]) << 8) |
           (static_cast<uint32_t>(p[2]) << 16) | (static_cast<uint32_t>(p[3]) << 24);
}

int32_t I32(const uint8_t *p)
{
    const uint32_t bits = U32(p);
    int32_t value;
    std::memcpy(&value, &bits, sizeof(value));
    return value;
}

float F32(const uint8_t *p)
{
    const uint32_t bits = U32(p);
    float value;
    std::memcpy(&value, &bits, sizeof(value));
    return value;
}

struct Lump
{
    const uint8_t *bytes = nullptr;
    size_t length = 0;
    uint32_t version = 0;
};

Lump ReadLump(const uint8_t *bsp, size_t byteCount, int index, size_t stride)
{
    const uint8_t *entry = bsp + 8 + index * 16;

    const int32_t offset = I32(entry);
    const int32_t length = I32(entry + 4);

    Require(offset >= 0 && length >= 0, "Negative BSP lump offset/length.");

    Require(static_cast<uint64_t>(offset) + static_cast<uint64_t>(length) <= byteCount,
            "BSP lump extends outside the file.");

    Require(length == 0 || offset >= 1036, "BSP lump overlaps its header.");

    Require(U32(entry + 12) == 0, "Compressed collision lumps are not supported.");

    Require(stride == 0 || static_cast<size_t>(length) % stride == 0,
            "BSP collision lump has an invalid record size.");

    return {bsp + offset, static_cast<size_t>(length), U32(entry + 8)};
}

struct ParsedWorld
{
    std::vector<BlueVolumePlane> planes;
    std::vector<BlueWorldVolume> volumes;
    std::vector<uint32_t> contents;

    std::vector<SourceWorldNode> nodes;
    std::vector<int32_t> leafContents;
    int32_t headNode = -1;
};

ParsedWorld ParseWorld(const void *input, size_t byteCount)
{
    Require(input && byteCount >= 1036, "BSP header is missing or truncated.");

    const auto *bsp = static_cast<const uint8_t *>(input);

    Require(std::memcmp(bsp, "VBSP", 4) == 0, "Invalid BSP signature.");

    Require(U32(bsp + 4) == 20, "World brush loader currently requires BSP version 20.");

    const Lump planes = ReadLump(bsp, byteCount, 1, 20);
    const Lump nodes = ReadLump(bsp, byteCount, 5, 32);
    const Lump leaves = ReadLump(bsp, byteCount, 10, 0);
    const Lump models = ReadLump(bsp, byteCount, 14, 48);
    const Lump leafBrushes = ReadLump(bsp, byteCount, 17, 2);
    const Lump brushes = ReadLump(bsp, byteCount, 18, 12);
    const Lump sides = ReadLump(bsp, byteCount, 19, 8);

    Require(models.length >= 48, "BSP world model is missing.");

    Require(leaves.version <= 1, "Unsupported BSP leaf version.");

    const size_t leafStride = leaves.version == 0 ? 56u : 32u;

    Require(leaves.length % leafStride == 0, "Invalid BSP leaf record size.");

    const size_t planeCount = planes.length / 20;
    const size_t nodeCount = nodes.length / 32;
    const size_t leafCount = leaves.length / leafStride;
    const size_t brushCount = brushes.length / 12;
    const size_t sideCount = sides.length / 8;
    const size_t leafBrushCount = leafBrushes.length / 2;

    Require(leafCount != 0, "BSP has no collision leaves.");

    std::vector<unsigned char> visitedNodes(nodeCount, 0);
    std::vector<unsigned char> visitedLeaves(leafCount, 0);
    std::vector<unsigned char> worldBrushes(brushCount, 0);

    // dmodel_t::headnode 位于记录内偏移 36。
    // Traverse only model zero's BSP tree.
    std::vector<int32_t> pending;
    pending.push_back(I32(models.bytes + 36));

    while (!pending.empty())
    {
        const int32_t item = pending.back();
        pending.pop_back();

        if (item >= 0)
        {
            const size_t index = static_cast<size_t>(item);

            Require(index < nodeCount, "World BSP node index is invalid.");

            Require(!visitedNodes[index], "World BSP tree contains a repeated node or cycle.");

            visitedNodes[index] = 1;

            const uint8_t *node = nodes.bytes + index * 32;
            const int32_t planeIndex = I32(node);

            Require(planeIndex >= 0 && static_cast<size_t>(planeIndex) < planeCount,
                    "World BSP node has an invalid plane.");

            pending.push_back(I32(node + 4));
            pending.push_back(I32(node + 8));
            continue;
        }

        const int64_t decodedLeaf = -static_cast<int64_t>(item) - 1;

        Require(decodedLeaf >= 0 && static_cast<uint64_t>(decodedLeaf) < leafCount,
                "World BSP leaf index is invalid.");

        const size_t index = static_cast<size_t>(decodedLeaf);

        if (visitedLeaves[index])
            continue;

        visitedLeaves[index] = 1;

        const uint8_t *leaf = leaves.bytes + index * leafStride;

        const size_t first = U16(leaf + 24);
        const size_t count = U16(leaf + 26);

        Require(first + count <= leafBrushCount, "World leaf brush range is invalid.");

        for (size_t i = 0; i < count; ++i)
        {
            const uint32_t brushIndex = U16(leafBrushes.bytes + (first + i) * 2);

            Require(brushIndex < brushCount, "World leaf references an invalid brush.");

            worldBrushes[brushIndex] = 1;
        }
    }

    ParsedWorld result;
    result.contents.resize(brushCount, 0);
    result.headNode = I32(models.bytes + 36);
    result.nodes.resize(nodeCount);
    result.leafContents.resize(leafCount);

    // 保留原始 leaf 索引，包括未被当前 world 树引用的记录。
    // Preserve original BSP leaf indices.
    for (size_t index = 0; index < leafCount; ++index)
    {
        const uint8_t *leaf = leaves.bytes + index * leafStride;

        result.leafContents[index] = I32(leaf);
    }

    for (size_t index = 0; index < nodeCount; ++index)
    {
        // 只构建此前已经遍历、验证过的 world 节点。
        // Build only world nodes validated by the preceding traversal.
        if (!visitedNodes[index])
            continue;

        const uint8_t *sourceNode = nodes.bytes + index * 32;

        const int32_t planeIndex = I32(sourceNode);

        Require(planeIndex >= 0 && static_cast<size_t>(planeIndex) < planeCount,
                "Invalid world-node plane index.");

        const uint8_t *sourcePlane = planes.bytes + static_cast<size_t>(planeIndex) * 20;

        SourceWorldNode &destination = result.nodes[index];

        double lengthSquared = 0.0;

        for (int axis = 0; axis < 3; ++axis)
        {
            // 此处保留 Source 坐标，不进行 Y 翻转。
            // Retain Source coordinates for BSP traversal.
            const float value = F32(sourcePlane + axis * 4);

            Require(std::isfinite(value), "Non-finite BSP node plane normal.");

            destination.normal[axis] = value;
            lengthSquared += static_cast<double>(value) * value;
        }

        destination.distance = F32(sourcePlane + 12);

        Require(std::isfinite(destination.distance) && lengthSquared > 1e-24, "Invalid BSP node plane.");

        destination.children[0] = I32(sourceNode + 4);
        destination.children[1] = I32(sourceNode + 8);
        destination.valid = true;
    }

    for (size_t index = 0; index < brushCount; ++index)
    {
        if (!worldBrushes[index])
            continue;

        const uint8_t *brush = brushes.bytes + index * 12;

        const int32_t firstSide = I32(brush);
        const int32_t numberOfSides = I32(brush + 4);

        Require(firstSide >= 0 && numberOfSides >= 4, "World brush has an invalid side range.");

        Require(static_cast<uint64_t>(firstSide) + static_cast<uint64_t>(numberOfSides) <= sideCount,
                "World brush sides extend outside the side lump.");

        Require(result.planes.size() + static_cast<size_t>(numberOfSides) <=
                    (std::numeric_limits<uint32_t>::max)(),
                "Too many flattened brush planes.");

        BlueWorldVolume volume{};
        volume.id = static_cast<uint32_t>(index);
        volume.firstPlane = static_cast<uint32_t>(result.planes.size());
        volume.planeCount = static_cast<uint32_t>(numberOfSides);

        for (int32_t i = 0; i < numberOfSides; ++i)
        {
            const uint8_t *side = sides.bytes + (static_cast<size_t>(firstSide) + i) * 8;

            const uint32_t planeIndex = U16(side);

            Require(planeIndex < planeCount, "World brush references an invalid plane.");

            const uint8_t *source = planes.bytes + static_cast<size_t>(planeIndex) * 20;

            BlueVolumePlane plane{};

            // Source → Blue：反射 Y；平面距离保持不变。
            // Reflect the plane normal consistently with position.
            plane.normal[0] = F32(source);
            plane.normal[1] = -F32(source + 4);
            plane.normal[2] = F32(source + 8);
            plane.distance = F32(source + 12);

            result.planes.push_back(plane);
        }

        result.contents[index] = U32(brush + 8);
        result.volumes.push_back(volume);
    }

    return result;
}
} // namespace

extern "C" BLUE_BRIDGE_API uint32_t __cdecl BlueBridge_InstallWorldBrushVolumes(const void *bspBytes,
                                                                                size_t byteCount)
{
    try
    {
        ParsedWorld parsed = ParseWorld(bspBytes, byteCount);

        const BlueEntityResult result =
            Core().Replace(parsed.planes.empty() ? nullptr : parsed.planes.data(),
                           static_cast<uint32_t>(parsed.planes.size()),
                           parsed.volumes.empty() ? nullptr : parsed.volumes.data(),
                           static_cast<uint32_t>(parsed.volumes.size()));

        if (result != BlueEntityResult::Ok)
        {
            Report("Core rejected BSP world brush volumes.");
            return 0;
        }

        // Core 已复制几何数据，Bridge 保留自己的元数据。
        // Core owns its copy; Bridge retains its metadata.
        g_brushContents.swap(parsed.contents);
        g_brushPlanes.swap(parsed.planes);
        g_brushVolumes.swap(parsed.volumes);
        // 凸体与 BSP 遍历数据必须一起提交，否则叶查询仍使用空树。
        // Commit traversal metadata with geometry; leaf queries must not see an empty tree.
        g_worldNodes.swap(parsed.nodes);
        g_worldLeafContents.swap(parsed.leafContents);
        g_worldHeadNode = parsed.headNode;

        g_ready = true;

        BlueTier0Binding::Get().WriteText(BlueTier0LogLevel::Info, "WorldBrushVolumes",
                                          "Static world brush volumes installed in Core.");

        return 1;
    }
    catch (const std::exception &error)
    {
        Report(error.what());
        return 0;
    }
    catch (...)
    {
        Report("Unknown error while installing world brush volumes.");
        return 0;
    }
}

// 输入为 Source 世界坐标；输出保留 Source contents 位。
// Input uses Source coordinates; output contains Source contents bits.
extern "C" BLUE_BRIDGE_API uint32_t __cdecl BlueBridge_GetWorldPointContents(const float *sourcePosition,
                                                                             uint32_t *outputContents)
{
    if (!sourcePosition || !outputContents)
        return 0;

    *outputContents = 0;

    if (!g_ready)
        return 0;

    const float bluePosition[3]{sourcePosition[0], -sourcePosition[1], sourcePosition[2]};

    try
    {
        uint32_t required = 0;

        BlueEntityResult status = Core().QueryPoint(bluePosition, 0.0f, nullptr, 0, &required);

        if (status != BlueEntityResult::Ok)
            return 0;

        if (required == 0)
            return 1;

        std::vector<uint32_t> ids(required);
        uint32_t copied = 0;

        status = Core().QueryPoint(bluePosition, 0.0f, ids.data(), required, &copied);

        if (status != BlueEntityResult::Ok)
            return 0;

        uint32_t contents = 0;

        for (uint32_t i = 0; i < copied; ++i)
        {
            if (ids[i] >= g_brushContents.size())
                return 0;

            contents |= g_brushContents[ids[i]];
        }

        *outputContents = contents;
        return 1;
    }
    catch (...)
    {
        return 0;
    }
}

extern "C" BLUE_BRIDGE_API uint32_t __cdecl BlueBridge_ClearWorldBrushVolumes()
{
    if (!g_ready)
        return 1;

    if (Core().Clear() != BlueEntityResult::Ok)
        return 0;

    g_brushContents.clear();
    g_brushPlanes.clear();
    g_brushVolumes.clear();

    g_worldNodes.clear();
    g_worldLeafContents.clear();
    g_worldHeadNode = -1;

    g_ready = false;
    return 1;
}

namespace
{
const BlueWorldVolumeTraceAPI &TraceCore()
{
    static const BlueWorldVolumeTraceAPI *api = []() -> const BlueWorldVolumeTraceAPI * {
        HMODULE module = nullptr;

        if (!GetModuleHandleExW(0, L"Engine.dll", &module))
            BlueTier0Binding::Fail("Engine.dll is not loaded.");

        const auto query = reinterpret_cast<BlueWorldVolumeTraceGetAPIFn>(
            GetProcAddress(module, "BlueEngine_GetWorldVolumeTraceAPI"));

        if (!query)
        {
            FreeLibrary(module);
            BlueTier0Binding::Fail("BlueEngine_GetWorldVolumeTraceAPI is missing.");
        }

        // 碰撞查询接口使用带原始平面距离的版本 2。
        // Trace API version 2 includes the original plane distance.
        const auto *result = query(2u, static_cast<uint32_t>(sizeof(BlueWorldVolumeTraceAPI)));

        if (!result || result->version != 2u || result->size != sizeof(BlueWorldVolumeTraceAPI) ||
            !result->Cast)
        {
            FreeLibrary(module);
            BlueTier0Binding::Fail("Incompatible Core volume trace API; version 2 required.");
        }

        return result;
    }();

    return *api;
}
} // namespace

BlueEntityResult __cdecl BlueBridge_TraceWorldBrushes(const BlueSourceWorldTraceQuery *input,
                                                      BlueSourceWorldTraceResult *output)
{
    if (!input || input->size != sizeof(BlueSourceWorldTraceQuery) || !output ||
        output->size != sizeof(BlueSourceWorldTraceResult))
    {
        return BlueEntityResult::InvalidArgument;
    }

    const BlueSourceWorldTraceQuery query = *input;

    BlueVolumeCast cast{};
    cast.size = static_cast<uint32_t>(sizeof(cast));

    const double maximum = static_cast<double>((std::numeric_limits<float>::max)());

    for (int axis = 0; axis < 3; ++axis)
    {
        if (!std::isfinite(query.start[axis]) || !std::isfinite(query.end[axis]) ||
            !std::isfinite(query.mins[axis]) || !std::isfinite(query.maxs[axis]) ||
            query.mins[axis] > query.maxs[axis])
        {
            return BlueEntityResult::InvalidArgument;
        }

        // 非对称 hull 转为中心线段与半尺寸。
        // Convert an asymmetric hull into a center cast.
        const double offset =
            (static_cast<double>(query.mins[axis]) + static_cast<double>(query.maxs[axis])) * 0.5;

        const double extent =
            (static_cast<double>(query.maxs[axis]) - static_cast<double>(query.mins[axis])) * 0.5;

        double start = static_cast<double>(query.start[axis]) + offset;

        double end = static_cast<double>(query.end[axis]) + offset;

        if (axis == 1)
        {
            start = -start;
            end = -end;
        }

        if (start < -maximum || start > maximum || end < -maximum || end > maximum || extent > maximum)
        {
            return BlueEntityResult::InvalidArgument;
        }

        cast.start[axis] = static_cast<float>(start);
        cast.end[axis] = static_cast<float>(end);
        cast.halfExtents[axis] = static_cast<float>(extent);
    }

    if (!g_ready)
        return BlueEntityResult::NotReady;

    try
    {
        uint32_t required = 0;

        BlueEntityResult status = TraceCore().Cast(&cast, nullptr, 0, &required);

        if (status != BlueEntityResult::Ok)
            return status;

        std::vector<BlueVolumeInterval> intervals(required);

        uint32_t copied = 0;

        if (required != 0)
        {
            status = TraceCore().Cast(&cast, intervals.data(), required, &copied);

            if (status != BlueEntityResult::Ok)
                return status;
        }

        std::vector<const BlueVolumeInterval *> matching;
        matching.reserve(copied);

        BlueSourceWorldTraceResult result{};
        result.size = static_cast<uint32_t>(sizeof(result));
        result.brushId = (std::numeric_limits<uint32_t>::max)();
        result.fraction = 1.0f;

        for (uint32_t i = 0; i < copied; ++i)
        {
            const BlueVolumeInterval &interval = intervals[i];

            if (interval.volumeId >= g_brushContents.size())
                return BlueEntityResult::InternalError;

            const uint32_t contents = g_brushContents[interval.volumeId];

            if ((contents & query.contentsMask) == 0)
                continue;

            matching.push_back(&interval);

            if (interval.flags & BLUE_VOLUME_START_STRICTLY_INSIDE)
            {
                result.startSolid = 1;
                result.contents |= contents;

                if (result.brushId == (std::numeric_limits<uint32_t>::max)())
                {
                    result.brushId = interval.volumeId;
                }
            }
        }

        // Core 已按进入比例排序；过滤不改变顺序。
        // Filtering preserves Core's interval ordering.
        float coveredUntil = 0.0f;

        if (result.startSolid)
        {
            for (const BlueVolumeInterval *interval : matching)
            {
                if (interval->enterFraction > coveredUntil)
                    break;

                coveredUntil = (std::max)(coveredUntil, interval->exitFraction);

                if (coveredUntil >= 1.0f)
                    break;
            }

            result.fractionLeftSolid = coveredUntil;

            if (coveredUntil >= 1.0f)
            {
                result.allSolid = 1;
                result.fraction = 0.0f;
            }
        }

        const BlueVolumeInterval *selected = nullptr;

        if (!result.allSolid)
        {
            for (const BlueVolumeInterval *interval : matching)
            {
                // 起始重叠区域内的进入面不是之后的阻挡。
                // Skip entry events within the initial overlapping region.
                if (result.startSolid && interval->enterFraction <= coveredUntil)
                {
                    continue;
                }

                // 从边界向外或沿边界移动，没有进入面就不报告阻挡。
                // Ignore boundary-only intervals without an entry plane.
                if (!(interval->flags & BLUE_VOLUME_HAS_ENTRY_NORMAL))
                    continue;

                selected = interval;
                break;
            }

            if (selected)
            {
                result.fraction = selected->enterFraction;
                result.brushId = selected->volumeId;
                result.contents = g_brushContents[selected->volumeId];
                result.hasNormal = 1;

                result.normal[0] = selected->entryNormal[0];
                result.normal[1] = -selected->entryNormal[1];
                result.normal[2] = selected->entryNormal[2];
                // Y 反射同时作用于位置与法线，平面距离保持不变。
                // Reflecting both position and normal preserves plane distance.
                result.planeDistance = selected->entryPlaneDistance;
            }
        }

        result.hit = result.startSolid || result.allSolid || selected ? 1u : 0u;

        for (int axis = 0; axis < 3; ++axis)
        {
            const double start = query.start[axis];
            const double delta = static_cast<double>(query.end[axis]) - start;

            result.endPosition[axis] = static_cast<float>(start + delta * result.fraction);
        }

        *output = result;
        return BlueEntityResult::Ok;
    }
    catch (const std::bad_alloc &)
    {
        return BlueEntityResult::AllocationFailed;
    }
    catch (...)
    {
        return BlueEntityResult::InternalError;
    }
}

namespace BlueSource
{
bool GetWorldBrushInfo(int brushIndex, CUtlVector<Vector4D> *planesOutput, int *contentsOutput)
{
    if (!g_ready || brushIndex < 0)
        return false;

    const uint32_t id = static_cast<uint32_t>(brushIndex);

    if (id >= g_brushContents.size())
        return false;

    const BlueWorldVolume *found = nullptr;

    for (const BlueWorldVolume &volume : g_brushVolumes)
    {
        if (volume.id == id)
        {
            found = &volume;
            break;
        }
    }

    // 当前只公开已安装的 world model brushes。
    // Only installed world-model brushes are available here.
    if (!found)
        return false;

    const size_t first = found->firstPlane;
    const size_t count = found->planeCount;

    if (first > g_brushPlanes.size() || count > g_brushPlanes.size() - first ||
        count > static_cast<size_t>((std::numeric_limits<int>::max)()))
    {
        return false;
    }

    int contents = 0;

    static_assert(sizeof(contents) == sizeof(g_brushContents[id]), "Source contents must be 32-bit.");

    std::memcpy(&contents, &g_brushContents[id], sizeof(contents));

    try
    {
        CUtlVector<Vector4D> planes;

        if (planesOutput)
        {
            planes.EnsureCapacity(static_cast<int>(count));

            for (size_t i = 0; i < count; ++i)
            {
                const BlueVolumePlane &source = g_brushPlanes[first + i];

                // Bridge 缓存的是解析时的平面；
                // 与 Core 一样归一化法线和距离。
                // Normalize cached planes consistently with Core.
                const double x = source.normal[0];
                const double y = source.normal[1];
                const double z = source.normal[2];

                const double length = std::sqrt(x * x + y * y + z * z);

                if (!std::isfinite(length) || length <= 1e-12 || !std::isfinite(source.distance))
                {
                    return false;
                }

                const double distance = static_cast<double>(source.distance) / length;

                const double limit = static_cast<double>((std::numeric_limits<float>::max)());

                if (!std::isfinite(distance) || distance < -limit || distance > limit)
                {
                    return false;
                }

                Vector4D plane;

                // 从 Blue 平面恢复 Source 坐标。
                // Convert the Blue plane back to Source coordinates.
                plane.Init(static_cast<float>(x / length), static_cast<float>(-y / length),
                           static_cast<float>(z / length), static_cast<float>(distance));

                planes.AddToTail(plane);
            }
        }

        // 验证、构建完成后再提交。
        // Commit after validation and construction.
        if (planesOutput)
            planesOutput->Swap(planes);

        if (contentsOutput)
            *contentsOutput = contents;

        return true;
    }
    catch (...)
    {
        return false;
    }
}
} // namespace BlueSource

namespace BlueSource
{
bool QueryWorldLeaf(const Vector &position, int *leafIndexOutput, int *contentsOutput)
{
    if (!g_ready)
        return false;

    for (int axis = 0; axis < 3; ++axis)
    {
        if (!std::isfinite(position[axis]))
            return false;
    }

    int32_t current = g_worldHeadNode;
    size_t visitedCount = 0;

    while (current >= 0)
    {
        // 防止损坏数据造成无限循环。
        // Guard against cycles in corrupted data.
        if (visitedCount >= g_worldNodes.size())
            return false;

        ++visitedCount;

        const size_t index = static_cast<size_t>(current);

        if (index >= g_worldNodes.size())
            return false;

        const SourceWorldNode &node = g_worldNodes[index];

        if (!node.valid)
            return false;

        double distance = -static_cast<double>(node.distance);

        for (int axis = 0; axis < 3; ++axis)
        {
            distance += static_cast<double>(node.normal[axis]) * static_cast<double>(position[axis]);
        }

        // 与 SDK 的 PointLeafnum_r 分支规则一致：
        // 平面上及正面走 children[0]，背面走 children[1]。
        // On-plane/front uses child zero; back uses child one.
        current = node.children[distance < 0.0 ? 1 : 0];
    }

    // 先扩展至 64 位，避免 INT32_MIN 取负溢出。
    // Decode negative leaf references without signed overflow.
    const int64_t decoded = -static_cast<int64_t>(current) - 1;

    if (decoded < 0 || static_cast<uint64_t>(decoded) >= g_worldLeafContents.size() ||
        decoded > (std::numeric_limits<int>::max)())
    {
        return false;
    }

    const size_t leafIndex = static_cast<size_t>(decoded);

    // 所有检查成功后再写输出。
    // Commit outputs after validation.
    if (leafIndexOutput)
        *leafIndexOutput = static_cast<int>(decoded);

    if (contentsOutput)
    {
        static_assert(sizeof(int) == sizeof(int32_t), "Source contents must be 32-bit.");

        const int32_t contents = g_worldLeafContents[leafIndex];

        std::memcpy(contentsOutput, &contents, sizeof(contents));
    }

    return true;
}
} // namespace BlueSource

namespace BlueSource
{
bool GetWorldBrushesInAABB(const Vector &mins, const Vector &maxs, CUtlVector<int> *output,
                           unsigned int contentsMask)
{
    if (!output || !g_ready)
        return false;

    BlueVolumeCast query{};
    query.size = static_cast<uint32_t>(sizeof(query));

    const double floatLimit = static_cast<double>((std::numeric_limits<float>::max)());

    for (int axis = 0; axis < 3; ++axis)
    {
        if (!std::isfinite(mins[axis]) || !std::isfinite(maxs[axis]) || mins[axis] > maxs[axis])
        {
            return false;
        }

        double lower = mins[axis];
        double upper = maxs[axis];

        // Source -> Blue：Y 反射时同时交换上下界。
        // Reflect Y and exchange the corresponding bounds.
        if (axis == 1)
        {
            lower = -static_cast<double>(maxs[axis]);
            upper = -static_cast<double>(mins[axis]);
        }

        const double midpoint = (lower + upper) * 0.5;
        const float center = static_cast<float>(midpoint);

        // 将中心舍入误差计入半尺寸，避免缩小查询范围。
        // Include center rounding error in the half extent.
        const double requiredExtent =
            (std::max)(static_cast<double>(center) - lower, upper - static_cast<double>(center));

        if (!std::isfinite(requiredExtent) || requiredExtent < 0.0 || requiredExtent > floatLimit)
        {
            return false;
        }

        float extent = static_cast<float>(requiredExtent);

        if (static_cast<double>(extent) < requiredExtent)
        {
            extent = std::nextafter(extent, (std::numeric_limits<float>::infinity)());
        }

        if (!std::isfinite(extent))
            return false;

        // 静止盒体查询：起点和终点相同。
        // A stationary box query uses identical endpoints.
        query.start[axis] = center;
        query.end[axis] = center;
        query.halfExtents[axis] = extent;
    }

    try
    {
        uint32_t required = 0;

        BlueEntityResult status = TraceCore().Cast(&query, nullptr, 0, &required);

        if (status != BlueEntityResult::Ok)
            return false;

        std::vector<BlueVolumeInterval> intervals(required);
        uint32_t copied = 0;

        if (required != 0)
        {
            status = TraceCore().Cast(&query, intervals.data(), required, &copied);

            if (status != BlueEntityResult::Ok || copied > required)
            {
                return false;
            }
        }

        std::vector<int> ids;
        ids.reserve(copied);

        for (uint32_t i = 0; i < copied; ++i)
        {
            const uint32_t id = intervals[i].volumeId;

            if (id >= g_brushContents.size() || id > static_cast<uint32_t>((std::numeric_limits<int>::max)()))
            {
                return false;
            }

            if ((g_brushContents[id] & static_cast<uint32_t>(contentsMask)) == 0)
            {
                continue;
            }

            ids.push_back(static_cast<int>(id));
        }

        // 稳定输出顺序，并避免重复 brush。
        // Produce deterministic ordering without duplicate brushes.
        std::sort(ids.begin(), ids.end());
        ids.erase(std::unique(ids.begin(), ids.end()), ids.end());

        if (ids.size() > static_cast<size_t>((std::numeric_limits<int>::max)()))
        {
            return false;
        }

        CUtlVector<int> result;
        result.EnsureCapacity(static_cast<int>(ids.size()));

        for (int id : ids)
            result.AddToTail(id);

        // 空结果也会成功替换旧列表。
        // An empty successful result also replaces the old list.
        output->Swap(result);
        return true;
    }
    catch (...)
    {
        return false;
    }
}
} // namespace BlueSource

namespace BlueSource
{
}

namespace BlueSource
{
bool GetWorldLeavesInAABB(const Vector &mins, const Vector &maxs, CUtlVector<int> *output)
{
    if (!g_ready || !output)
        return false;

    double center[3]{};
    double extent[3]{};

    for (int axis = 0; axis < 3; ++axis)
    {
        if (!std::isfinite(mins[axis]) || !std::isfinite(maxs[axis]) || mins[axis] > maxs[axis])
        {
            return false;
        }

        center[axis] = (static_cast<double>(mins[axis]) + maxs[axis]) * 0.5;

        extent[axis] = (static_cast<double>(maxs[axis]) - mins[axis]) * 0.5;
    }

    try
    {
        std::vector<int32_t> pending;
        std::vector<int> leaves;

        pending.push_back(g_worldHeadNode);

        size_t visited = 0;
        const size_t visitLimit = g_worldNodes.size() * 2u + 1u;

        while (!pending.empty())
        {
            if (visited++ >= visitLimit)
                return false;

            const int32_t current = pending.back();
            pending.pop_back();

            if (current < 0)
            {
                const int64_t leaf = -static_cast<int64_t>(current) - 1;

                if (leaf < 0 || static_cast<uint64_t>(leaf) >= g_worldLeafContents.size() ||
                    leaf > (std::numeric_limits<int>::max)())
                {
                    return false;
                }

                leaves.push_back(static_cast<int>(leaf));
                continue;
            }

            const size_t index = static_cast<size_t>(current);

            if (index >= g_worldNodes.size())
                return false;

            const SourceWorldNode &node = g_worldNodes[index];

            if (!node.valid)
                return false;

            double distance = -node.distance;
            double radius = 0.0;

            for (int axis = 0; axis < 3; ++axis)
            {
                const double normal = node.normal[axis];

                distance += normal * center[axis];
                radius += std::fabs(normal) * extent[axis];
            }

            // 接触分割平面时保留两侧，避免漏掉候选。
            // Include both sides when touching the split plane.
            if (distance - radius > 0.0)
            {
                pending.push_back(node.children[0]);
            }
            else if (distance + radius < 0.0)
            {
                pending.push_back(node.children[1]);
            }
            else
            {
                pending.push_back(node.children[1]);
                pending.push_back(node.children[0]);
            }
        }

        std::sort(leaves.begin(), leaves.end());
        leaves.erase(std::unique(leaves.begin(), leaves.end()), leaves.end());

        if (leaves.size() > static_cast<size_t>((std::numeric_limits<int>::max)()))
        {
            return false;
        }

        CUtlVector<int> result;
        result.EnsureCapacity(static_cast<int>(leaves.size()));

        for (int leaf : leaves)
            result.AddToTail(leaf);

        output->Swap(result);
        return true;
    }
    catch (...)
    {
        return false;
    }
}
} // namespace BlueSource

// Count the installed BSP leaves, including solid leaves.
namespace BlueSource
{
int WorldLeafCount() { return static_cast<int>(g_worldLeafContents.size()); }
// 球体和扫掠盒按 BSP 分割平面遍历，不以整条射线的 AABB 冒充实际叶子集合。
// Traverse BSP split planes for spheres/swept boxes instead of substituting a ray's whole AABB.
bool WorldLeavesForSphere(const Vector& center,float radius,CUtlVector<int>* output)
{
    if(!g_ready || !output || !std::isfinite(radius) || radius<0 || !center.IsValid())return false;
    std::vector<int32_t> pending{g_worldHeadNode};std::vector<int> result;
    while(!pending.empty())
    {
        const auto index=pending.back();pending.pop_back();
        if(index<0){const int64_t leaf=-int64_t(index)-1;if(size_t(leaf)>=g_worldLeafContents.size())return false;result.push_back(int(leaf));continue;}
        if(size_t(index)>=g_worldNodes.size() || !g_worldNodes[index].valid)return false;
        const auto& node=g_worldNodes[index];double distance=-node.distance;
        for(int c=0;c<3;++c)distance+=node.normal[c]*center[c];
        if(distance>=-radius)pending.push_back(node.children[0]);
        if(distance<=radius)pending.push_back(node.children[1]);
    }
    std::sort(result.begin(),result.end());result.erase(std::unique(result.begin(),result.end()),result.end());
    CUtlVector<int> next;for(int leaf:result)next.AddToTail(leaf);output->Swap(next);return true;
}
bool WorldLeavesForRay(const Ray_t& ray,CUtlVector<int>* output)
{
    if(!g_ready || !output)return false;
    for(int i=0;i<3;++i)if(!std::isfinite(ray.m_Start[i]) || !std::isfinite(ray.m_Delta[i]) ||
        !std::isfinite(ray.m_Extents[i]) || ray.m_Extents[i]<0)return false;
    struct Span {int32_t node;double start,end;};std::vector<Span> pending{{g_worldHeadNode,0,1}};std::vector<int> result;
    while(!pending.empty())
    {
        const auto item=pending.back();pending.pop_back();
        if(item.node<0){const int64_t leaf=-int64_t(item.node)-1;if(size_t(leaf)>=g_worldLeafContents.size())return false;result.push_back(int(leaf));continue;}
        if(size_t(item.node)>=g_worldNodes.size() || !g_worldNodes[item.node].valid)return false;
        const auto& node=g_worldNodes[item.node];double origin=-node.distance,delta=0,radius=0;
        for(int c=0;c<3;++c){origin+=node.normal[c]*ray.m_Start[c];delta+=node.normal[c]*ray.m_Delta[c];radius+=std::abs(node.normal[c])*ray.m_Extents[c];}
        for(int side=0;side<2;++side)
        {
            double low=item.start,high=item.end;
            // Front: d(t)>=-radius. Back: d(t)<=radius.
            const double a=side?-delta:delta,b=side?radius-origin:origin+radius;
            if(std::abs(a)<1e-15){if(b<0)continue;}
            else if(a>0)low=(std::max)(low,-b/a);else high=(std::min)(high,-b/a);
            if(low<=high)pending.push_back({node.children[side],low,high});
        }
    }
    std::sort(result.begin(),result.end());result.erase(std::unique(result.begin(),result.end()),result.end());
    CUtlVector<int> next;for(int leaf:result)next.AddToTail(leaf);output->Swap(next);return true;
}
}
