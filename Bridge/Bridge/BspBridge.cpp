// Copyright (c) 2026 Error7E35 Studio (Blue Engine contributions).
// See the repository LICENSE.txt for Blue Engine licensing terms.

// Blue Engine BSP loader — Source SDK 2013 格式实现
//
// 这是开源实现(我们自己的代码),不是 Source SDK runtime.
// 字段布局照抄 Source SDK 2013 public/bspfile.h,确保格式兼容.
// 当前不依赖 tier0/vstdlib/mathlib — 整个 .bsp 解析只用 fread + memcpy.
//
// Source SDK 2013 bspfile.h 字段定义参照:
//   https://github.com/ValveSoftware/SourceSDK2013/blob/master/mp/src/public/bspfile.h
//
// 只关心 worldspawn 几何(模型 0),不解析 entity / leaf / PVS / lightmap
// (collision / physics / AI / PVS / streaming / LOD 留给 Source 客户端和服务端).

#include "BspBridge.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <cstdint>
#include <vector>
#include <string>
#include <unordered_map>
#include <algorithm>

#include <windows.h>

// ============================================================================
//  Source SDK 2013 BSP layout mirror
//  字段顺序和大小严格对齐 bspfile.h,只是不链 tier0
// ============================================================================
namespace ssdk
{
    // Disk-format constants and packed mirrors only. These are not Source runtime
    // objects and must never gain constructors, virtual functions, or native pointers.
    // 仅包含磁盘格式常量与紧凑镜像，并非 Source 运行时对象；严禁加入
    // 构造函数、虚函数或本机指针，static_assert 用于尽早发现布局漂移。
    static constexpr int IDBSPHEADER = (('P' << 24) + ('S' << 16) + ('B' << 8) + 'V');
    static constexpr int BSPVERSION  = 20;
    static constexpr int HEADER_LUMPS = 64;

    enum LumpId
    {
        LUMP_ENTITIES       = 0,
        LUMP_PLANES         = 1,
        LUMP_TEXDATA        = 2,
        LUMP_VERTICES       = 3,
        LUMP_VISIBILITY     = 4,
        LUMP_NODES          = 5,
        LUMP_TEXINFO        = 6,
        LUMP_FACES          = 7,
        LUMP_LIGHTING       = 8,
        LUMP_OCCLUSION      = 9,
        LUMP_LEAFS          = 10,
        LUMP_FACEIDS        = 11,
        LUMP_EDGES          = 12,
        LUMP_SURFEDGES      = 13,
        LUMP_MODELS         = 14,
    };

#pragma pack(push, 1)
    struct LumpEntry
    {
        int fileofs;
        int filelen;
        int version;
        int fourCC;
    };
    static_assert(sizeof(LumpEntry) == 16, "LumpEntry size");

    struct Header
    {
        int        magic;
        int        version;
        LumpEntry  lumps[HEADER_LUMPS];
        int        mapRevision;
    };
    static_assert(sizeof(Header) == 8 + HEADER_LUMPS * 16 + 4, "Header size");

    struct Vector
    {
        float x, y, z;
    };

    struct dmodel_t
    {
        Vector mins;     // AABB min
        Vector maxs;     // AABB max
        Vector origin;
        int    headnode;
        int    firstface;
        int    numfaces;
    };
    static_assert(sizeof(dmodel_t) == 48, "dmodel_t size");

    struct dvertex_t
    {
        Vector point;
    };
    static_assert(sizeof(dvertex_t) == 12, "dvertex_t size");

    struct dedge_t
    {
        uint16_t v[2];
    };
    static_assert(sizeof(dedge_t) == 4, "dedge_t size");

    // Source 2013 dface_t — 56 bytes
    struct dface_t
    {
        uint16_t planenum;
        uint8_t  side;
        uint8_t  onNode;
        int32_t  firstedge;
        int16_t  numedges;
        int16_t  texinfo;
        int16_t  dispinfo;
        int16_t  surfaceFogVolumeID;
        uint8_t  styles[4];
        int32_t  lightofs;
        float    area;
        int32_t  lightmapMins[2];
        int32_t  lightmapSize[2];
        int32_t  origFace;
        uint16_t numPrims;
        uint16_t firstPrimID;
        uint32_t smoothingGroups;
    };
    static_assert(sizeof(dface_t) == 56, "dface_t size");
#pragma pack(pop)
}

// ============================================================================
//  内部缓存
// ============================================================================
struct BspCache
{
    // Input lumps are copied from untrusted file bytes into typed bridge-owned
    // vectors. Output vectors own the converted render stream exposed by a handle.
    // 输入 lump 从外部文件字节复制进 Bridge 拥有的强类型 vector；输出 vector
    // 拥有经转换的渲染流，并通过 handle 对外提供借用视图。
    std::vector<ssdk::dvertex_t> vertices;
    std::vector<ssdk::dedge_t>   edges;
    std::vector<int32_t>          surfedges;
    std::vector<ssdk::dface_t>   faces;
    std::vector<ssdk::dmodel_t>  models;
    std::string                  entityData;

    std::vector<BspVertex>       outVerts;
    std::vector<uint32_t>        outIndices;

    float worldspawnMins[3] = { 0, 0, 0 };
    float worldspawnMaxs[3] = { 0, 0, 0 };

    int numFacesEmitted = 0;
    int numFacesSkipped = 0;
    int hasPlayerStart = 0;
    int playerStartUsedTypo = 0;
    float playerStartOrigin[3] = { 0, 0, 0 };
    float playerStartAngles[3] = { 0, 0, 0 };
    int valid = 0;
};

static std::unordered_map<int, BspCache> g_cache;
static int g_nextHandle = 0;

// ============================================================================
//  Helpers
// ============================================================================
static void Log(const char* msg)
{
    OutputDebugStringA(msg);
    OutputDebugStringA("\n");
    std::printf("%s\n", msg);
}

static bool ReadFile(const char* path, std::vector<uint8_t>& out)
{
    // File I/O is kept inside the format bridge. The complete byte image is owned
    // by out, allowing all later range checks to use a single stable extent.
    // 文件 I/O 限定在格式桥内。out 拥有完整字节镜像，后续所有越界检查
    // 都可以依据同一个稳定的 file.size()。
    out.clear();

    FILE* fp = nullptr;
    fopen_s(&fp, path, "rb");
    if (!fp)
    {
        char buf[512];
        std::snprintf(buf, sizeof(buf), "[BspBridge] cannot open: %s", path);
        Log(buf);
        return false;
    }

    fseek(fp, 0, SEEK_END);
    long sz = ftell(fp);
    fseek(fp, 0, SEEK_SET);

    if (sz <= 0)
    {
        fclose(fp);
        Log("[BspBridge] file empty");
        return false;
    }

    out.resize((size_t)sz);
    size_t got = fread(out.data(), 1, (size_t)sz, fp);
    fclose(fp);

    if (got != (size_t)sz)
    {
        char buf[128];
        std::snprintf(buf, sizeof(buf), "[BspBridge] short read: got=%zu expected=%ld", got, sz);
        Log(buf);
        out.clear();
        return false;
    }
    return true;
}

static size_t ReadLumpRaw(
    const std::vector<uint8_t>& file,
    const ssdk::LumpEntry& lump,
    void* dst,
    size_t elemSize)
{
    // Copy only whole elements and reject a range extending past the byte image.
    // 只复制完整元素，且任何超出字节镜像的 lump 范围都会被拒绝。
    if (lump.filelen <= 0) return 0;

    size_t count = (size_t)lump.filelen / elemSize;
    if (count == 0) return 0;

    size_t bytes = count * elemSize;
    if ((size_t)lump.fileofs + bytes > file.size())
    {
        Log("[BspBridge] lump out of range");
        return 0;
    }
    std::memcpy(dst, file.data() + lump.fileofs, bytes);
    return count;
}

template <typename T>
static size_t ReadLumpVec(
    const std::vector<uint8_t>& file,
    const ssdk::LumpEntry& lump,
    std::vector<T>& out)
{
    // Typed counterpart to ReadLumpRaw. out owns its copy, so no pointers into
    // temporary file/VPK memory survive parsing. / ReadLumpRaw 的强类型版；out 自持拷贝，
    // 因此解析后不会残留指向临时文件/VPK 内存的指针。
    out.clear();
    if (lump.filelen <= 0) return 0;

    size_t count = (size_t)lump.filelen / sizeof(T);
    if (count == 0) return 0;

    size_t bytes = count * sizeof(T);
    if ((size_t)lump.fileofs + bytes > file.size())
    {
        Log("[BspBridge] lump out of range");
        return 0;
    }
    out.resize(count);
    std::memcpy(out.data(), file.data() + lump.fileofs, bytes);
    return count;
}

static bool FindEntityKeyValue(const std::string& block,
    const char* key, std::string& value)
{
    // Minimal quoted key/value extraction is sufficient for spawn metadata. It
    // intentionally does not attempt to become Source's full entity parser.
    // 仅为出生点元数据做最小引号键值提取，故意不复制 Source 完整实体解析器。
    const std::string quotedKey = std::string("\"") + key + "\"";
    const size_t keyPosition = block.find(quotedKey);
    if (keyPosition == std::string::npos)
        return false;

    const size_t valueQuote = block.find('"', keyPosition + quotedKey.size());
    if (valueQuote == std::string::npos)
        return false;
    const size_t valueEnd = block.find('"', valueQuote + 1);
    if (valueEnd == std::string::npos)
        return false;

    value.assign(block, valueQuote + 1, valueEnd - valueQuote - 1);
    return true;
}

static bool ParseVector3(const std::string& text, float value[3])
{
    return sscanf_s(text.c_str(), "%f %f %f",
        &value[0], &value[1], &value[2]) == 3;
}

static bool FindPlayerStartClass(const std::string& entities,
    const char* requestedClass, BspCache& cache)
{
    // Scan brace-delimited entity blocks and stop at the first exact classname.
    // origin and angles are optional and retain zero defaults when absent/malformed;
    // singular "angle" maps to Source yaw (component 1).
    // 逐个扫描大括号实体块，在第一个 classname 精确匹配处停止。origin/angles
    // 是可选的，缺失或格式错误时保留零值；单值 "angle" 映射到 Source yaw(分量 1)。
    size_t position = 0;
    while (position < entities.size())
    {
        const size_t blockStart = entities.find('{', position);
        if (blockStart == std::string::npos)
            break;
        const size_t blockEnd = entities.find('}', blockStart + 1);
        if (blockEnd == std::string::npos)
            break;

        const std::string block = entities.substr(blockStart, blockEnd - blockStart + 1);
        std::string classname;
        if (FindEntityKeyValue(block, "classname", classname) &&
            classname == requestedClass)
        {
            std::string origin;
            std::string angles;
            std::string angle;
            if (FindEntityKeyValue(block, "origin", origin))
                ParseVector3(origin, cache.playerStartOrigin);
            if (FindEntityKeyValue(block, "angles", angles))
            {
                ParseVector3(angles, cache.playerStartAngles);
            }
            else if (FindEntityKeyValue(block, "angle", angle))
            {
                sscanf_s(angle.c_str(), "%f", &cache.playerStartAngles[1]);
            }
            cache.hasPlayerStart = 1;
            return true;
        }
        position = blockEnd + 1;
    }
    return false;
}

static void ParsePlayerStart(BspCache& cache)
{
    // Prefer Source's canonical classname. The historical info_player_strat typo
    // is consulted only when no canonical start exists, so compatibility can never
    // override a correctly authored map. No player object is instantiated here.
    // 优先识别 Source 正式类名。只有没有正式出生点时才尝试历史拼写
    // info_player_strat，因此兼容逻辑不会覆盖正确地图。此处不实例化玩家对象。
    if (FindPlayerStartClass(cache.entityData, "info_player_start", cache))
    {
        Log("[BspBridge] found info_player_start");
        return;
    }
    if (FindPlayerStartClass(cache.entityData, "info_player_strat", cache))
    {
        cache.playerStartUsedTypo = 1;
        Log("[BspBridge] found compatibility entity info_player_strat");
        return;
    }
    Log("[BspBridge] no info_player_start entity found");
}

// hash face -> debug RGBA color (0..255)
// golden-ratio hash makes adjacent faces visually distinct.
//
// Coordinate handedness fix:
//   Source BSP uses left-handed coordinates where +Y = player's left hand.
//   bgfx default bx::mtxLookAt (Handedness::Left) projects world +Y to
//   screen RIGHT, which would make Source "left" appear on the wrong
//   side.  We flip Y here so that:
//     Source vertex.y > 0 (left of player)
//       -> vertex.y < 0 in mesh
//         -> screen LEFT under Handedness::Left view matrix
//   Combined with TickInput's right = (-sy, +cy, 0) and mouse yaw += mdx,
//   this gives the player WASD = right/left and mouse-drag = look-right/left.
static BspVertex MakeVertex(const ssdk::Vector& p, uint32_t faceIndex)
{
    // Deterministic Knuth multiplicative hash provides stable, contrasting debug
    // colors. Y reflection is the only semantic conversion performed per vertex.
    // Knuth 乘法哈希生成稳定且易区分的调试色；每顶点唯一语义转换是 Y 轴反射。
    uint32_t h = faceIndex * 2654435761u;
    uint8_t r = (uint8_t)(80 + ((h >> 16) & 0x7F));
    uint8_t g = (uint8_t)(80 + ((h >> 8) & 0x7F));
    uint8_t b = (uint8_t)(80 + (h & 0x7F));

    BspVertex v;
    v.pos[0] = p.x;
    v.pos[1] = -p.y;
    v.pos[2] = p.z;
    v.color[0] = r;
    v.color[1] = g;
    v.color[2] = b;
    v.color[3] = 255;
    return v;
}

// ============================================================================
//  Build mesh from worldspawn (model 0)
// ============================================================================
static void BuildWorldspawnMesh(BspCache& c)
{
    // Model 0 is worldspawn by BSP convention. The converter emits only static
    // render geometry; it does not transfer collision, visibility, materials,
    // lightmaps, displacement tessellation, or entity ownership to Engine.
    // 按 BSP 约定 model 0 是 worldspawn。转换器只输出静态渲染几何，不向 Engine
    // 转移碰撞、可见性、材质、光照贴图、displacement 细分或实体所有权。
    if (c.models.empty())
    {
        Log("[BspBridge] no models");
        return;
    }

    const ssdk::dmodel_t& world = c.models[0];
    c.worldspawnMins[0] = world.mins.x;
    c.worldspawnMins[1] = world.mins.y;
    c.worldspawnMins[2] = world.mins.z;
    c.worldspawnMaxs[0] = world.maxs.x;
    c.worldspawnMaxs[1] = world.maxs.y;
    c.worldspawnMaxs[2] = world.maxs.z;

    // Source 2013 里部分 BSP 的 worldspawn.numfaces=0(BSP 编译工具 bug),
    // 但所有 worldspawn face 仍按顺序排在前面. 这里两种情况都处理:
    //   1) numfaces > 0 && firstface+numfaces <= faces.size()  → 按 model 范围
    //   2) 否则                                              → 遍历 faces[0..) 直到 first non-worldspawn 标记
    //
    // 简化:直接遍历 [firstface, firstface+numfaces),如果 numfaces<=0
    //       就 fallback 到 [0, faces.size()) 跳过有 dispinfo 的 face
    const int faceTotal = (int)c.faces.size();
    int faceStart = world.firstface;
    int faceEnd   = world.firstface + world.numfaces;
    bool fallback = (world.numfaces <= 0) ||
                    (faceStart < 0) ||
                    (faceEnd > faceTotal);
    if (fallback)
    {
        char buf[256];
        std::snprintf(buf, sizeof(buf),
            "[BspBridge] WARNING worldspawn numfaces=%d firstface=%d (fallback to scan all %d faces)",
            world.numfaces, world.firstface, faceTotal);
        Log(buf);
        faceStart = 0;
        faceEnd = faceTotal;
    }
    else
    {
        char buf[256];
        std::snprintf(buf, sizeof(buf),
            "[BspBridge] worldspawn faces [%d, %d) of %d",
            faceStart, faceEnd, faceTotal);
        Log(buf);
    }

    for (int faceIndex = faceStart; faceIndex < faceEnd; ++faceIndex)
    {
        if (faceIndex < 0 || faceIndex >= faceTotal)
        {
            ++c.numFacesSkipped;
            continue;
        }
        const ssdk::dface_t& face = c.faces[faceIndex];

        // 跳过 displacement(displacement 需要细分,先不做)
        if (face.dispinfo != -1)
        {
            ++c.numFacesSkipped;
            continue;
        }

        if (face.numedges < 3)
        {
            ++c.numFacesSkipped;
            continue;
        }
        if (face.firstedge < 0 ||
            face.firstedge + face.numedges > (int)c.surfedges.size())
        {
            ++c.numFacesSkipped;
            continue;
        }

        // 收集 face 的顶点(按 surfedge 顺序)
        std::vector<BspVertex> faceVerts;
        faceVerts.reserve(face.numedges);

        for (int e = 0; e < face.numedges; ++e)
        {
            int se = c.surfedges[face.firstedge + e];
            int edgeIdx = se >= 0 ? se : -se;
            if (edgeIdx < 0 || edgeIdx >= (int)c.edges.size())
                continue;

            const ssdk::dedge_t& edge = c.edges[edgeIdx];
            // se >= 0: 边方向 v[0]->v[1],取 v[0]
            // se <  0: 边方向 v[1]->v[0],取 v[1]
            int vIdx = (se >= 0) ? (int)edge.v[0] : (int)edge.v[1];
            if (vIdx < 0 || vIdx >= (int)c.vertices.size())
                continue;

            faceVerts.push_back(MakeVertex(c.vertices[vIdx].point, (uint32_t)faceIndex));
        }

        if (faceVerts.size() < 3)
        {
            ++c.numFacesSkipped;
            continue;
        }

        // Expand the ordered convex face loop to a triangle list fan. Vertices
        // are intentionally duplicated per face, simplifying debug coloring and
        // avoiding cross-face lifetime/index remapping in this MVP bridge.
        // 将有序凸 face 边界展开为三角扇列表 (0,1,2)(0,2,3)...。顶点故意
        // 按 face 复制，以简化调试着色，并避免 MVP Bridge 中的跨 face 索引重映射。
        uint32_t base = (uint32_t)c.outVerts.size();
        for (const BspVertex& v : faceVerts)
            c.outVerts.push_back(v);

        for (size_t i = 1; i + 1 < faceVerts.size(); ++i)
        {
            c.outIndices.push_back(base);
            c.outIndices.push_back(base + (uint32_t)i);
            c.outIndices.push_back(base + (uint32_t)i + 1);
        }

        ++c.numFacesEmitted;
    }

    c.valid = 1;

    char buf[256];
    std::snprintf(buf, sizeof(buf),
        "[BspBridge] mesh built: %d faces emitted, %d skipped, %zu verts, %zu indices",
        c.numFacesEmitted, c.numFacesSkipped,
        c.outVerts.size(), c.outIndices.size());
    Log(buf);
}

// ============================================================================
//  C API
// ============================================================================
static int ParseBspBytes(const std::vector<uint8_t>& file, const char* debugName)
{
    // Shared parser for loose files and VPK-provided memory. The source buffer is
    // read-only and temporary; every retained lump/entity/output is copied into
    // BspCache before this function returns.
    // 散文件与 VPK 内存共用的解析入口。源缓冲只读且可以是临时的；在返回前，
    // 所有需保留的 lump、实体文本和输出网格都已复制进 BspCache。
    if (file.size() < sizeof(ssdk::Header))
    {
        Log("[BspBridge] file too small for header");
        return -1;
    }

    ssdk::Header hdr{};
    std::memcpy(&hdr, file.data(), sizeof(hdr));

    if (hdr.magic != ssdk::IDBSPHEADER)
    {
        char buf[128];
        std::snprintf(buf, sizeof(buf), "[BspBridge] bad magic 0x%08X", hdr.magic);
        Log(buf);
        return -1;
    }
    if (hdr.version != ssdk::BSPVERSION)
    {
        char buf[128];
        std::snprintf(buf, sizeof(buf), "[BspBridge] unsupported version %d (expected %d)",
                      hdr.version, ssdk::BSPVERSION);
        Log(buf);
        return -1;
    }

    char buf[256];
    std::snprintf(buf, sizeof(buf),
        "[BspBridge] %s loaded, %zu bytes, %d lumps, mapRev %d",
        debugName ? debugName : "<memory>", file.size(), ssdk::HEADER_LUMPS, hdr.mapRevision);
    Log(buf);

    BspCache cache;

    const ssdk::LumpEntry& entityLump = hdr.lumps[ssdk::LUMP_ENTITIES];
    if (entityLump.filelen > 0 && entityLump.fileofs >= 0 &&
        static_cast<size_t>(entityLump.fileofs) + static_cast<size_t>(entityLump.filelen) <= file.size())
    {
        cache.entityData.assign(
            reinterpret_cast<const char*>(file.data() + entityLump.fileofs),
            static_cast<size_t>(entityLump.filelen));
        while (!cache.entityData.empty() && cache.entityData.back() == '\0')
            cache.entityData.pop_back();
        ParsePlayerStart(cache);
    }

    // 读 5 个 lump
    ReadLumpVec(file, hdr.lumps[ssdk::LUMP_VERTICES],  cache.vertices);
    ReadLumpVec(file, hdr.lumps[ssdk::LUMP_EDGES],     cache.edges);
    ReadLumpVec(file, hdr.lumps[ssdk::LUMP_SURFEDGES], cache.surfedges);
    ReadLumpVec(file, hdr.lumps[ssdk::LUMP_FACES],     cache.faces);
    ReadLumpVec(file, hdr.lumps[ssdk::LUMP_MODELS],    cache.models);

    std::snprintf(buf, sizeof(buf),
        "[BspBridge] vertices=%zu edges=%zu surfedges=%zu faces=%zu models=%zu",
        cache.vertices.size(), cache.edges.size(), cache.surfedges.size(),
        cache.faces.size(), cache.models.size());
    Log(buf);

    if (cache.models.empty())
    {
        Log("[BspBridge] no models lump data");
        return -1;
    }

    BuildWorldspawnMesh(cache);

    int handle = g_nextHandle++;
    g_cache[handle] = std::move(cache);
    return handle;
}

extern "C" int Bsp_Load(const char* bspPath)
{
    if (!bspPath) return -1;
    std::vector<uint8_t> file;
    if (!ReadFile(bspPath, file)) return -1;
    return ParseBspBytes(file, bspPath);
}

extern "C" int Bsp_LoadMemory(const void* data, size_t size, const char* debugName)
{
    // Copy caller bytes first: no VPK/content-system allocation crosses the ABI
    // or outlives this call. / 先复制调用者字节，VPK/内容系统分配物不跨 ABI，
    // 也不会被 Bridge 延长生命周期。
    if (!data || size == 0) return -1;
    const auto* bytes = static_cast<const uint8_t*>(data);
    std::vector<uint8_t> owned(bytes, bytes + size);
    return ParseBspBytes(owned, debugName);
}

extern "C" int Bsp_GetMesh(int handle, BspMeshSlice* out)
{
    // Publish a non-owning snapshot. Any successful erase/clear of g_cache can
    // invalidate its pointers, so callers must synchronously copy/consume them.
    // 发布非拥有快照。g_cache 的 erase/clear 会使其指针失效，调用者必须同步复制/消费。
    if (!out) return -1;
    out->valid = 0;

    auto it = g_cache.find(handle);
    if (it == g_cache.end()) return -1;

    const BspCache& c = it->second;
    if (!c.valid) return -1;

    out->valid = 1;
    out->vertices = c.outVerts.empty() ? nullptr : c.outVerts.data();
    out->vertexCount = (int)c.outVerts.size();
    out->indices = c.outIndices.empty() ? nullptr : c.outIndices.data();
    out->indexCount = (int)c.outIndices.size();
    out->worldspawnMins[0] = c.worldspawnMins[0];
    out->worldspawnMins[1] = c.worldspawnMins[1];
    out->worldspawnMins[2] = c.worldspawnMins[2];
    out->worldspawnMaxs[0] = c.worldspawnMaxs[0];
    out->worldspawnMaxs[1] = c.worldspawnMaxs[1];
    out->worldspawnMaxs[2] = c.worldspawnMaxs[2];
    out->numFaces = c.numFacesEmitted;
    out->numFacesSkipped = c.numFacesSkipped;
    out->hasPlayerStart = c.hasPlayerStart;
    out->playerStartUsedTypo = c.playerStartUsedTypo;
    for (int index = 0; index < 3; ++index)
    {
        out->playerStartOrigin[index] = c.playerStartOrigin[index];
        out->playerStartAngles[index] = c.playerStartAngles[index];
    }
    return 0;
}

extern "C" void Bsp_Free(int handle)
{
    g_cache.erase(handle);
}

extern "C" void Bsp_FreeAll(void)
{
    g_cache.clear();
}
