// Copyright (c) 2026 Error7E35 Studio
// See the repository LICENSE.txt for Blue Engine licensing terms.

#include "BspMesh.h"
#include "BspLoader.h"

#include <cstdio>
#include <cstdint>
#include <vector>

// Legacy BSP-to-mesh conversion / 旧 BSP 到网格转换
//
// 中文：转换器仅生成可视化调试几何，不代表 Source 的碰撞、PVS、材质
// 或实体语义。正式启动路径使用 Bridge 转换，本实现仅用于内部调试。
// English: Conversion creates visualization geometry only; it does not model
// Source collision, PVS, materials, or entity semantics. The production launch
// path converts through Bridge, while this implementation remains for debugging.

namespace BspMesh
{

    // 用 golden ratio 给每个 face 哈希一个 ABGR 颜色
    // 相邻 face 颜色差异大,方便调试时区分
    static uint32_t HashFaceColor(uint32_t faceIndex)
    {
        uint32_t h = faceIndex * 2654435761u;
        uint8_t r = (uint8_t)(80 + ((h >> 16) & 0x7F));
        uint8_t g = (uint8_t)(80 + ((h >> 8) & 0x7F));
        uint8_t b = (uint8_t)(80 + (h & 0x7F));
        // bgfx vertex color 是 ABGR 字节序
        return 0xFF000000u | (uint32_t(b) << 16) | (uint32_t(g) << 8) | uint32_t(r);
    }

    BspMeshData BuildFromModel(const BspLevelData& data, int modelIndex)
    {
        BspMeshData mesh;

        if (modelIndex < 0 || modelIndex >= static_cast<int>(data.models.size()))
        {
            std::fprintf(stderr, "[BspMesh] invalid model index %d\n", modelIndex);
            return mesh;
        }

        const BspModel& model = data.models[modelIndex];
        const int firstFace = model.firstface;
        int numFaces = model.numfaces;

        // 异常数据 fallback:某些 Source 2013 BSP 的 worldspawn model.numfaces=0,
        // 但 BSP 里其它 lump 数据完整。这种情况下遍历所有非 displacement faces,
        // 不依赖 model.firstface/numfaces 范围
        const bool bspModelBroken = (numFaces <= 0);

        if (bspModelBroken)
        {
            std::fprintf(stdout,
                "[BspMesh] WARNING model %d has numfaces=%d, BSP model data looks broken; "
                "falling back to iterate ALL faces (skip displacement)\n",
                modelIndex, numFaces);
        }
        else
        {
            std::fprintf(stdout,
                "[BspMesh] building from model %d: %d faces in range [%d, %d)\n",
                modelIndex, numFaces, firstFace, firstFace + numFaces);
        }

        const int faceTotal = static_cast<int>(data.faces.size());
        const int faceStart = bspModelBroken ? 0 : firstFace;
        const int faceEndExclusive = bspModelBroken ? faceTotal : (firstFace + numFaces);

        int trisEmitted = 0;

        for (int faceIndex = faceStart; faceIndex < faceEndExclusive; ++faceIndex)
        {
            if (faceIndex < 0 || faceIndex >= faceTotal)
            {
                ++mesh.faceCountSkipped;
                continue;
            }

            const BspFace& face = data.faces[faceIndex];

            // 跳过 displacement(displacement 需要特殊 mesh,先不做)
            if (face.dispinfo != -1)
            {
                ++mesh.faceCountSkipped;
                continue;
            }

            // 跳过 degenerate face
            if (face.numedges < 3)
            {
                ++mesh.faceCountSkipped;
                continue;
            }

            // 每个 face 一种颜色
            const uint32_t abgr = HashFaceColor(static_cast<uint32_t>(faceIndex));

            // 收集 face 的所有顶点
            std::vector<BspMeshVertex> faceVerts;
            faceVerts.reserve(face.numedges);

            for (int e = 0; e < face.numedges; ++e)
            {
                const int surfedgeIdx = face.firstedge + e;
                if (surfedgeIdx < 0 ||
                    surfedgeIdx >= static_cast<int>(data.surfedges.size()))
                    continue;

                const int se = data.surfedges[surfedgeIdx];
                const int edgeIdx = se >= 0 ? se : -se;
                if (edgeIdx < 0 || edgeIdx >= static_cast<int>(data.edges.size()))
                    continue;

                const BspEdge& edge = data.edges[edgeIdx];
                // se >= 0: edge 方向 = edge.v[0] -> edge.v[1],取 v[0]
                // se <  0: edge 方向 = edge.v[1] -> edge.v[0],取 v[1]
                const int vIdx = se >= 0 ? (int)edge.v[0] : (int)edge.v[1];
                if (vIdx < 0 || vIdx >= static_cast<int>(data.vertices.size()))
                    continue;

                const float* p = data.vertices[vIdx].point;

                BspMeshVertex mv;
                mv.pos[0] = p[0];
                mv.pos[1] = p[1];
                mv.pos[2] = p[2];

                // bgfx Color0 (Uint8 normalized) byte layout = RGBA
                mv.color[0] = abgr & 0xFF;           // R
                mv.color[1] = (abgr >> 8) & 0xFF;    // G
                mv.color[2] = (abgr >> 16) & 0xFF;   // B
                mv.color[3] = (abgr >> 24) & 0xFF;   // A

                faceVerts.push_back(mv);
            }

            if (faceVerts.size() < 3)
            {
                ++mesh.faceCountSkipped;
                continue;
            }

            // 把 face 顶点加入 mesh(不跨 face 去重)
            const uint32_t baseIdx = (uint32_t)mesh.vertices.size();
            const uint32_t centerIdx = baseIdx; // fan 中心 = face 第 0 个顶点

            for (const BspMeshVertex& v : faceVerts)
                mesh.vertices.push_back(v);

            // 拆 triangle fan: (0,1,2)(0,2,3)(0,3,4)...
            for (size_t i = 1; i + 1 < faceVerts.size(); ++i)
            {
                mesh.indices.push_back(centerIdx);
                mesh.indices.push_back(baseIdx + (uint32_t)i);
                mesh.indices.push_back(baseIdx + (uint32_t)i + 1);
                ++trisEmitted;
            }

            ++mesh.faceCountEmitted;
        }

        mesh.triCount = trisEmitted;

        std::fprintf(stdout,
            "[BspMesh] done: %u faces emitted, %u skipped, %u triangles, %zu verts\n",
            mesh.faceCountEmitted, mesh.faceCountSkipped,
            mesh.triCount, mesh.vertices.size());

        return mesh;
    }

} // namespace BspMesh
