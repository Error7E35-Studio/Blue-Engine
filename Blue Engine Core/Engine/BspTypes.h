// Copyright (c) 2026 Error7E35 Studio
// See the repository LICENSE.txt for Blue Engine licensing terms.

#pragma once

// Blue Engine 自有 BSP 磁盘类型；不引入 Source SDK 头文件。
// Blue Engine-owned BSP disk types; no Source SDK header is included.
// 所有磁盘结构用 static_assert 验证，禁止随意增加成员或改变对齐。
// Disk structures are guarded by static_assert; never add fields or change alignment casually.

#include <stdint.h>
#include <vector>
#include <string>

namespace Bsp
{
    // 文件 magic:"VBSP" little-endian
    static constexpr uint32_t kHeaderIdent = 0x50534256;
    // Source 2013 BSP version
    static constexpr uint32_t kBspVersion = 20;

    // 64 个 lumps(Source 标准)
    enum LumpId
    {
        LUMP_ENTITIES              = 0,
        LUMP_PLANES                = 1,
        LUMP_TEXDATA               = 2,
        LUMP_VERTICES              = 3,
        LUMP_VISIBILITY            = 4,
        LUMP_NODES                 = 5,
        LUMP_TEXINFO               = 6,
        LUMP_FACES                 = 7,
        LUMP_LIGHTING              = 8,
        LUMP_OCCLUSION             = 9,
        LUMP_LEAFS                 = 10,
        LUMP_FACEIDS               = 11,
        LUMP_EDGES                 = 12,
        LUMP_SURFEDGES             = 13,
        LUMP_MODELS                = 14,
        LUMP_WORLDLIGHTS           = 16,
        LUMP_LEAFFACES             = 17,
        LUMP_LEAFBRUSHES           = 18,
        LUMP_BRUSHES               = 19,
        LUMP_BRUSHSIDES            = 20,
        LUMP_AREAS                 = 21,
        LUMP_AREAPORTALS           = 22,
        LUMP_PROPCOLLISION         = 23,
        LUMP_PROPHULLS             = 24,
        LUMP_PROPHULLTRIS          = 25,
        LUMP_PROPTRIS              = 26,
        LUMP_DISPINFO              = 27,
        LUMP_ORIGINALFACES         = 28,
        LUMP_PHYSDISP              = 29,
        LUMP_PHYSCOLLIDE           = 30,
        LUMP_VERTNORMALS           = 31,
        LUMP_VERTNORMALINDICES     = 32,
        LUMP_DISP_LIGHTMAP_ALPHAS  = 33,
        LUMP_DISP_VERTS            = 34,
        LUMP_DISP_LIGHTMAP_SAMPLE_POSITIONS = 35,
        LUMP_GAME_LUMP             = 36,
        LUMP_LEAFWATERDATA         = 37,
        LUMP_PRIMITIVES            = 38,
        LUMP_PRIMVERTS             = 39,
        LUMP_PRIMINDICES           = 40,
        LUMP_PAKFILE               = 41,
        LUMP_CLIPPORTALVERTS       = 42,
        LUMP_CUBEMAPS              = 43,
        LUMP_TEXDATA_STRING_DATA   = 44,
        LUMP_TEXDATA_STRING_TABLE  = 45,
        LUMP_LIGHTMAPS             = 46,
        // 注:Source SDK 2013 mp bspfile.h 里 LUMP_FACEIDS 在 enum 出现两次
        // (一次旧表 11,一次 HDR / L4D2 新表 46)。C++ enum 不允许重复 enum 名,
        // 这里只保留旧表 11,新表位置改成 LUMP_FACEIDS_HDR = 47
        LUMP_FACEIDS_HDR           = 47,
        LUMP_OVERLAYS              = 48,
        LUMP_OVERLAY_FADES         = 49,
        LUMP_OVERLAY_SYSTEMLEVELS  = 50,
        LUMP_PHYSLEVELS            = 51,
        LUMP_DISP_MULTIBLEND       = 52,
        LUMP_PHYSCOLLIDESURFACE    = 53,
        LUMP_PROP_BLOB             = 54,
        LUMP_PHYS_COLLISION_TERRAIN = 55,
        LUMP_LEAF_AMBIENT_LIGHTING = 56,
        LUMP_XZIPPAKFILE           = 57,
        LUMP_FACES_HDR_2           = 58,
        LUMP_MAP_FLAGS             = 59,
        LUMP_OVERLAY_FADES_2       = 60,
        LUMP_COUNT                 = 64,
    };
}

// 在文件中的布局直接对应 BSP 字节序,不需要字节交换(都是 little-endian on disk)
#pragma pack(push, 1)

struct BspLumpEntry
{
    int32_t fileofs;
    int32_t filelen;
    int32_t version;
    int32_t uncompressedSize;
};
static_assert(sizeof(BspLumpEntry) == 16, "BspLumpEntry must be 16 bytes");

struct BspHeader
{
    int32_t ident;             // 'VBSP' = 0x50534256
    int32_t version;           // 20 for Source 2013
    BspLumpEntry lumps[64];
    int32_t mapRevision;
};
static_assert(sizeof(BspHeader) == 1036, "BspHeader must be 1036 bytes");

// 注意:BspVertex 的定义已搬到 Bridge (BspBridge.h) — 那里是 16 字节
// (pos[3] + color[4]),直接对应 bgfx m_posColorLayout
// 这里不要重复定义,避免 ODR 冲突

struct BspPlane
{
    float normal[3];
    float dist;
    int32_t type;
};
static_assert(sizeof(BspPlane) == 20, "BspPlane must be 20 bytes");

struct BspEdge
{
    uint16_t v[2];
};
static_assert(sizeof(BspEdge) == 4, "BspEdge must be 4 bytes");

// Source 2013 dface_t 完整布局 — 必须严格 56 bytes
struct BspFace
{
    uint16_t planenum;
    uint8_t  side;
    uint8_t  onNode;
    int32_t  firstedge;
    int16_t  numedges;            // signed short (Source 用 short 不是 uint16)
    int16_t  texinfo;
    int16_t  dispinfo;
    int16_t  surfaceFogVolumeID;  // signed short (Source 用 short 不是 byte)
    uint8_t  styles[4];           // 4 个 lightmap styles
    int32_t  lightofs;
    float    area;
    int32_t  lightmapMins[2];
    int32_t  lightmapSize[2];
    int32_t  origFace;
    uint16_t numPrims;            // Source 用 unsigned short
    uint16_t firstPrimID;
    uint32_t smoothingGroups;
};
static_assert(sizeof(BspFace) == 56, "BspFace must be 56 bytes (Source 2013 dface_t)");

struct BspTexInfo
{
    float textureVecsTexelsPerWorldUnits[2][4];
    float lightmapVecsLuxelsPerWorldUnits[2][4];
    int32_t flags;
    int32_t texdata;
};
static_assert(sizeof(BspTexInfo) == 72, "BspTexInfo must be 72 bytes");

struct BspTexData
{
    float reflectivity[3];
    int32_t nameStringTableID;
    int32_t width;
    int32_t height;
    int32_t view_width;
    int32_t view_height;
};
static_assert(sizeof(BspTexData) == 32, "BspTexData must be 32 bytes");

struct BspModel
{
    float mins[3];
    float maxs[3];
    float origin[3];
    int32_t headnode;
    int32_t firstface;
    int32_t numfaces;
};
static_assert(sizeof(BspModel) == 48, "BspModel must be 48 bytes");

#pragma pack(pop)

// 加载后的内存数据结构(从原始 BSP 数据转换过来)
struct BspLevelData
{
    bool valid = false;

    // 我们要解析的 9 个 lumps
    std::vector<BspVertex> vertices;
    std::vector<BspPlane> planes;
    std::vector<BspEdge> edges;
    std::vector<int32_t> surfedges;        // signed — -ve 表示反向
    std::vector<BspFace> faces;
    std::vector<BspTexInfo> texinfos;
    std::vector<BspTexData> texdatas;

    // 字符串表(LUMP_TEXDATA_STRING_DATA + LUMP_TEXDATA_STRING_TABLE)
    std::vector<int32_t> stringTable;
    std::string stringData;

    // entity lump 原文(UTF-8 key-value 文本)
    std::string entityData;

    // 所有 model(0 = worldspawn, 1+ = submodels/brush entities)
    std::vector<BspModel> models;
};

// info_player_start 解析结果
struct BspPlayerStart
{
    bool found = false;
    float origin[3] = { 0, 0, 0 };
    float angles[3] = { 0, 0, 0 };          // pitch / yaw / roll
};
