// Copyright (c) 2026 Error7E35 Studio (Blue Engine contributions).
// See the repository LICENSE.txt for Blue Engine licensing terms.

#include "BlueEngineAPI.h"
#include "BlueEngineRuntime.h"
#include "BlueEntityAPI.h"
#include "BlueEntityBoundsAPI.h"
#include "BlueEntitySnapshotAPI.h"
#include "BlueEntitySpatialBoundsAPI.h"
#include "BlueEntityTransformAPI.h"
#include "BlueLOD/LODSystem.h"
#include "BlueRayQueryAPI.h"
#include "BlueSpatialQueryAPI.h"
#include "BlueWorldVolumeAPI.h"
#include "VPhysicsJoltClient.h"
#include <cmath>

#include "BlueWorldVolumeTraceAPI.h"

#include "BlueHullQueryAPI.h"
#include "BluePhysicsTraceAPI.h"
#include "BlueWorldServicesInternal.h"

// Stable C ABI forwarding layer / 稳定 C ABI 转发层
//
// 中文：这些导出函数是 Engine.dll 的公共边界，只转发到单例运行时。
// 边界上只出现定宽整数、POD 结构和明确的借用指针，避免 C++ ABI、
// STL 容器或 Source SDK 类型跨越模块。
// English: These exports form the public Engine.dll boundary and only forward
// to the singleton runtime. The boundary uses fixed-width integers, POD data,
// and explicitly borrowed pointers; C++ ABI, STL, and Source SDK types stay out.

// 进程内唯一运行时；它的生命期由 Init/Shutdown 显式控制。
// One process-wide runtime; Init/Shutdown explicitly control its resources.
void BlueResetMaterialCatalog();
static BlueEngineRuntime g_Runtime;
// LOD 状态与运行时分离：查询不要求窗口或渲染器已初始化，便于资产预览工具
// 和未来 ECS 在提交 draw packet 前先选择 meshSlot。调用方使用 objectId 管理生命期。
// LOD state is independent of the window/runtime so tools and future ECS code can
// choose a mesh slot before draw submission. Callers own object-id lifetimes.
static BlueLOD::System g_LODSystem;
// 物理句柄由 Engine 拥有；Launcher 与 Source 桥接层从不直接链接 Jolt。
// Engine owns the physics handle; Launcher and Source Bridge never link Jolt.
static VPhysicsJoltClient g_Physics;

namespace
{
// 回调在 Engine 内部直接访问运行时，VPhysics-Jolt 只看到稳定 POD ABI。
// Callbacks access the runtime inside Engine; VPhysics-Jolt sees stable POD only.
bool ReadPhysicsInput(BlueInputSnapshot *snapshot)
{
    return g_Runtime.GetInputSnapshot(snapshot);
}

void PublishPhysicsPlayerState(const BluePlayerStateData *state)
{
    g_Runtime.SetPlayerState(state);
}
} // namespace

void *BlueGetInputHostWindow()
{
    return g_Runtime.NativeInputWindow();
}

bool BlueEngine_Init(const BlueEngineConfig *config)
{
    return g_Runtime.Init(config);
}

void BlueEngine_Tick()
{
    g_Runtime.Tick();
    // 保持旧帧序：先处理窗口/渲染，再模拟并发布下一帧玩家状态。
    // Preserve the previous frame order: pump/render, then publish next state.
    g_Physics.Tick();
    BlueTickAudio();
}

void BlueEngine_RunStandalone()
{
    g_Runtime.RunStandalone();
}

void BlueEngine_Shutdown()
{
    // 先销毁可能回调运行时的物理世界，再关闭窗口、输入和 ECS。
    // Destroy callback-capable physics before window, input, and ECS teardown.
    // Detach native input hooks while the real window is still alive.
    BlueResetPlatformInput();
    g_Physics.Shutdown();
    BlueResetSimulationClocks();
    BlueResetResourceQueues();
    BlueResetResourceCaches();
    BlueResetClientMessages();
    BlueResetTransmitContexts();
    // Destroy audio voices before their host/client identities.
    BlueResetAudio();
    // 清理 Core 持有的静态道具场景。
    // Release Engine-owned static-prop scenes.
    BlueResetStaticProps();
    BlueResetServerControls();
    BlueResetGameHosts();
    BlueResetCueCatalogs();
    BlueResetModelCatalogs();
    BlueResetSequenceCatalogs();
    BlueResetScreenNotices();
    BlueResetCaptionCatalogs();
    // 通用世界服务由 Engine 拥有；先使外部句柄失效，再释放 ECS 和窗口。
    // Invalidate Engine-owned world-service handles before ECS/window teardown.
    BlueResetMaterialCatalog();
    BlueResetSpatialPartitions();
    BlueResetVisibilityWorlds();
    g_Runtime.Shutdown();
}

bool BlueEngine_IsRunning()
{
    return g_Runtime.IsRunning();
}

void BlueEngine_SetCamera(const BlueCameraData *camera)
{
    g_Runtime.SetCamera(camera);
}

bool BlueEngine_GetInputSnapshot(BlueInputSnapshot *snapshot)
{
    return g_Runtime.GetInputSnapshot(snapshot);
}

void BlueEngine_SetPlayerState(const BluePlayerStateData *state)
{
    g_Runtime.SetPlayerState(state);
}

void BlueEngine_SetPlayerSpawn(const BluePlayerSpawnData *spawn)
{
    g_Runtime.SetPlayerSpawn(spawn);
}

bool BlueEngine_InitializePhysicsWorld(const BlueWorldMeshData *mesh, const BluePlayerSpawnData *spawn)
{
    return g_Physics.Initialize(mesh, spawn, ReadPhysicsInput, PublishPhysicsPlayerState);
}

bool BlueEngine_SetWorldMesh(const BlueWorldMeshData *mesh)
{
    return g_Runtime.SetWorldMesh(mesh);
}

void BlueEngine_ClearWorldMesh()
{
    // 切图时先清除旧碰撞，防止渲染世界与碰撞世界短暂指向不同地图。
    // Clear old collision first so render and physics never represent two maps.
    // Detach native input hooks while the real window is still alive.
    BlueResetPlatformInput();
    g_Physics.Shutdown();
    g_Runtime.ClearWorldMesh();
}

bool BlueEngine_ConfigureLOD(uint64_t objectId, const BlueLODProfile *profile)
{
    // DLL 边界首先验证 size 与固定容量，再逐字段复制到内部 C++ Profile；绝不
    // 让 std::array/unordered_map 或异常跨越稳定 C ABI。
    // Validate POD size/capacity at the DLL boundary and copy field-by-field;
    // C++ containers and exceptions never cross the stable C ABI.
    if (!profile || profile->size != sizeof(BlueLODProfile) || profile->levelCount > BlueLOD::MaxLevels)
    {
        return false;
    }

    BlueLOD::Profile internal{};
    internal.levelCount = profile->levelCount;
    internal.cullBelowProjectedPixels = profile->cullBelowProjectedPixels;
    internal.hysteresisRatio = profile->hysteresisRatio;
    for (uint32_t index = 0; index < profile->levelCount; ++index)
    {
        internal.levels[index].minimumProjectedPixels = profile->levels[index].minimumProjectedPixels;
        internal.levels[index].meshSlot = profile->levels[index].meshSlot;
    }
    return g_LODSystem.Configure(objectId, internal);
}

bool BlueEngine_SelectLOD(const BlueLODQuery *query, BlueLODResult *result)
{
    // 输出结构的 size 也由调用方预置，使旧启动器不会被新版 DLL 越界写入。
    // Caller initializes output size too, preventing a newer DLL overrunning old storage.
    if (!query || !result || query->size != sizeof(BlueLODQuery) || result->size != sizeof(BlueLODResult) ||
        query->objectId == 0 || query->viewportHeight == 0 || !std::isfinite(query->objectRadius) ||
        query->objectRadius <= 0.0f || !std::isfinite(query->verticalFovDegrees) ||
        query->verticalFovDegrees <= 1.0f || query->verticalFovDegrees >= 179.0f)
    {
        return false;
    }

    for (int axis = 0; axis < 3; ++axis)
    {
        if (!std::isfinite(query->cameraPosition[axis]) || !std::isfinite(query->objectCenter[axis]))
        {
            return false;
        }
    }

    BlueLOD::View view{};
    BlueLOD::Bounds bounds{};
    for (int axis = 0; axis < 3; ++axis)
    {
        view.cameraPosition[axis] = query->cameraPosition[axis];
        bounds.center[axis] = query->objectCenter[axis];
    }
    view.verticalFovDegrees = query->verticalFovDegrees;
    view.viewportHeight = query->viewportHeight;
    bounds.radius = query->objectRadius;

    // 未显式 Configure 的 objectId 自动采用默认四层 Profile；这让简单对象只需
    // 一次查询即可工作，而资产系统仍可覆盖每层像素阈值与 meshSlot。
    // Unconfigured objects receive the default four-level profile; asset systems
    // may override every pixel threshold and mesh slot explicitly.
    const BlueLOD::Decision decision = g_LODSystem.Evaluate(query->objectId, view, bounds);
    result->levelIndex = decision.levelIndex;
    result->meshSlot = decision.meshSlot;
    result->distance = decision.distance;
    result->projectedDiameterPixels = decision.projectedDiameterPixels;
    result->visible = decision.visible ? 1 : 0;
    result->changed = decision.changed ? 1 : 0;
    return true;
}

void BlueEngine_RemoveLOD(uint64_t objectId)
{
    // ECS 销毁实体时调用，避免 objectId 复用后继承旧层级的滞回历史。
    // ECS destruction removes hysteresis history before an object id is reused.
    g_LODSystem.Remove(objectId);
}

namespace
{
BlueEntityResult __cdecl CreateBlueEntity(BlueEntityHandle *output)
{
    return g_Runtime.CreateExternalEntity(output);
}

BlueEntityResult __cdecl DestroyBlueEntity(BlueEntityHandle entity)
{
    return g_Runtime.DestroyExternalEntity(entity);
}

BlueEntityResult __cdecl IsBlueEntityAlive(BlueEntityHandle entity, uint32_t *output)
{
    return g_Runtime.IsExternalEntityAlive(entity, output);
}

const BlueEntityAPI g_entityAPI{static_cast<uint32_t>(sizeof(BlueEntityAPI)), 1u, &CreateBlueEntity,
                                &DestroyBlueEntity, &IsBlueEntityAlive};
} // namespace

BLUE_API const BlueEntityAPI *__cdecl BlueEngine_GetEntityAPI(uint32_t version, uint32_t size)
{
    if (version != g_entityAPI.version || size != g_entityAPI.size)
    {
        return nullptr;
    }

    return &g_entityAPI;
}

namespace
{
BlueEntityResult __cdecl SetBlueEntityTransform(BlueEntityHandle entity, const BlueEntityTransform *transform)
{
    return g_Runtime.SetExternalEntityTransform(entity, transform);
}

BlueEntityResult __cdecl GetBlueEntityTransform(BlueEntityHandle entity, BlueEntityTransform *transform)
{
    return g_Runtime.GetExternalEntityTransform(entity, transform);
}

const BlueEntityTransformAPI g_entityTransformAPI{static_cast<uint32_t>(sizeof(BlueEntityTransformAPI)), 1u,
                                                  &SetBlueEntityTransform, &GetBlueEntityTransform};
} // namespace

BLUE_API const BlueEntityTransformAPI *__cdecl BlueEngine_GetEntityTransformAPI(uint32_t version,
                                                                                uint32_t size)
{
    if (version != g_entityTransformAPI.version || size != g_entityTransformAPI.size)
    {
        return nullptr;
    }

    return &g_entityTransformAPI;
}
namespace
{
BlueEntityResult __cdecl CopyBlueEntitySnapshots(BlueEntitySnapshot *records, uint32_t capacity,
                                                 uint32_t *count)
{
    return g_Runtime.CopyExternalEntitySnapshots(records, capacity, count);
}

const BlueEntitySnapshotAPI g_entitySnapshotAPI{static_cast<uint32_t>(sizeof(BlueEntitySnapshotAPI)), 1u,
                                                &CopyBlueEntitySnapshots};
} // namespace

BLUE_API const BlueEntitySnapshotAPI *__cdecl BlueEngine_GetEntitySnapshotAPI(uint32_t version, uint32_t size)
{
    if (version != g_entitySnapshotAPI.version || size != g_entitySnapshotAPI.size)
    {
        return nullptr;
    }

    return &g_entitySnapshotAPI;
}

namespace
{
BlueEntityResult __cdecl SetBlueEntityLocalBounds(BlueEntityHandle entity, const BlueEntityBounds *bounds)
{
    return g_Runtime.SetExternalEntityLocalBounds(entity, bounds);
}

BlueEntityResult __cdecl GetBlueEntityWorldBounds(BlueEntityHandle entity, BlueEntityBounds *bounds)
{
    return g_Runtime.GetExternalEntityWorldBounds(entity, bounds);
}

const BlueEntityBoundsAPI g_entityBoundsAPI{static_cast<uint32_t>(sizeof(BlueEntityBoundsAPI)), 1u,
                                            &SetBlueEntityLocalBounds, &GetBlueEntityWorldBounds};
} // namespace

BLUE_API const BlueEntityBoundsAPI *__cdecl BlueEngine_GetEntityBoundsAPI(uint32_t version, uint32_t size)
{
    if (version != g_entityBoundsAPI.version || size != g_entityBoundsAPI.size)
    {
        return nullptr;
    }

    return &g_entityBoundsAPI;
}

namespace
{
BlueEntityResult __cdecl QueryBlueEntitiesAABB(const BlueEntityBounds *query, BlueEntityHandle ignoreEntity,
                                               BlueEntityOverlap *output, uint32_t capacity, uint32_t *count)
{
    return g_Runtime.QueryExternalEntitiesAABB(query, ignoreEntity, output, capacity, count);
}

const BlueSpatialQueryAPI g_spatialQueryAPI{static_cast<uint32_t>(sizeof(BlueSpatialQueryAPI)), 1u,
                                            &QueryBlueEntitiesAABB};
} // namespace

BLUE_API const BlueSpatialQueryAPI *__cdecl BlueEngine_GetSpatialQueryAPI(uint32_t version, uint32_t size)
{
    if (version != g_spatialQueryAPI.version || size != g_spatialQueryAPI.size)
    {
        return nullptr;
    }

    return &g_spatialQueryAPI;
}

namespace
{
BlueEntityResult __cdecl SetBlueSpatialBounds(BlueEntityHandle entity, const BlueEntityBounds *bounds)
{
    return g_Runtime.SetExternalEntitySpatialBounds(entity, bounds);
}

BlueEntityResult __cdecl ClearBlueSpatialBounds(BlueEntityHandle entity)
{
    return g_Runtime.ClearExternalEntitySpatialBounds(entity);
}

const BlueEntitySpatialBoundsAPI g_spatialBoundsAPI{static_cast<uint32_t>(sizeof(BlueEntitySpatialBoundsAPI)),
                                                    1u, &SetBlueSpatialBounds, &ClearBlueSpatialBounds};
} // namespace

BLUE_API const BlueEntitySpatialBoundsAPI *__cdecl BlueEngine_GetEntitySpatialBoundsAPI(uint32_t version,
                                                                                        uint32_t size)
{
    if (version != g_spatialBoundsAPI.version || size != g_spatialBoundsAPI.size)
    {
        return nullptr;
    }

    return &g_spatialBoundsAPI;
}

namespace
{
BlueEntityResult __cdecl QueryBlueRayCandidates(const BlueRayQuery *query, BlueRayCandidate *output,
                                                uint32_t capacity, uint32_t *count)
{
    return g_Runtime.QueryExternalEntityRayCandidates(query, output, capacity, count);
}

const BlueRayQueryAPI g_rayQueryAPI{static_cast<uint32_t>(sizeof(BlueRayQueryAPI)), 1u,
                                    &QueryBlueRayCandidates};
} // namespace

BLUE_API const BlueRayQueryAPI *__cdecl BlueEngine_GetRayQueryAPI(uint32_t version, uint32_t size)
{
    if (version != g_rayQueryAPI.version || size != g_rayQueryAPI.size)
    {
        return nullptr;
    }

    return &g_rayQueryAPI;
}

namespace
{
BlueEntityResult __cdecl QueryBlueHullCandidates(const BlueHullQuery *query, BlueHullCandidate *output,
                                                 uint32_t capacity, uint32_t *count)
{
    return g_Runtime.QueryExternalEntityHullCandidates(query, output, capacity, count);
}

const BlueHullQueryAPI g_hullQueryAPI{static_cast<uint32_t>(sizeof(BlueHullQueryAPI)), 1u,
                                      &QueryBlueHullCandidates};
} // namespace

BLUE_API const BlueHullQueryAPI *__cdecl BlueEngine_GetHullQueryAPI(uint32_t version, uint32_t size)
{
    if (version != g_hullQueryAPI.version || size != g_hullQueryAPI.size)
    {
        return nullptr;
    }

    return &g_hullQueryAPI;
}

BLUE_API BluePhysicsQueryResult __cdecl BlueEngine_TraceWorldRay(const BlueWorldRay *ray,
                                                                 BlueWorldRayHit *output)
{
    return g_Physics.TraceWorldRay(ray, output);
}

BLUE_API BluePhysicsQueryResult __cdecl BlueEngine_TraceWorldBox(const BlueWorldBoxCast *query,
                                                                 BlueWorldBoxHit *output)
{
    return g_Physics.TraceWorldBox(query, output);
}

BLUE_API BluePhysicsQueryResult __cdecl BlueEngine_OverlapWorldBox(const BlueWorldBoxOverlap *query,
                                                                   BlueWorldBoxOverlapHit *output)
{
    return g_Physics.OverlapWorldBox(query, output);
}

BLUE_API BluePhysicsQueryResult __cdecl BlueEngine_QueryWorldPoint(const BlueWorldPointQuery *query,
                                                                   BlueWorldPointHit *output)
{
    return g_Physics.QueryWorldPoint(query, output);
}

namespace
{
BlueEntityResult __cdecl ReplaceBlueWorldVolumes(const BlueVolumePlane *planes, uint32_t planeCount,
                                                 const BlueWorldVolume *volumes, uint32_t volumeCount)
{
    return g_Runtime.ReplaceWorldVolumes(planes, planeCount, volumes, volumeCount);
}

BlueEntityResult __cdecl ClearBlueWorldVolumes()
{
    return g_Runtime.ClearWorldVolumes();
}

BlueEntityResult __cdecl QueryBlueWorldVolumePoint(const float *position, float tolerance, uint32_t *ids,
                                                   uint32_t capacity, uint32_t *count)
{
    return g_Runtime.QueryWorldVolumePoint(position, tolerance, ids, capacity, count);
}

const BlueWorldVolumeAPI g_worldVolumeAPI{static_cast<uint32_t>(sizeof(BlueWorldVolumeAPI)), 1u,
                                          &ReplaceBlueWorldVolumes, &ClearBlueWorldVolumes,
                                          &QueryBlueWorldVolumePoint};
} // namespace

BLUE_API const BlueWorldVolumeAPI *__cdecl BlueEngine_GetWorldVolumeAPI(uint32_t version, uint32_t size)
{
    if (version != g_worldVolumeAPI.version || size != g_worldVolumeAPI.size)
    {
        return nullptr;
    }

    return &g_worldVolumeAPI;
}

namespace
{
BlueEntityResult __cdecl CastBlueWorldVolumes(const BlueVolumeCast *query, BlueVolumeInterval *output,
                                              uint32_t capacity, uint32_t *count)
{
    return g_Runtime.CastWorldVolumes(query, output, capacity, count);
}

const BlueWorldVolumeTraceAPI g_worldVolumeTraceAPI{static_cast<uint32_t>(sizeof(BlueWorldVolumeTraceAPI)),
                                                    2u, &CastBlueWorldVolumes};
} // namespace

BLUE_API const BlueWorldVolumeTraceAPI *__cdecl BlueEngine_GetWorldVolumeTraceAPI(uint32_t version,
                                                                                  uint32_t size)
{
    if (version != g_worldVolumeTraceAPI.version || size != g_worldVolumeTraceAPI.size)
    {
        return nullptr;
    }

    return &g_worldVolumeTraceAPI;
}

#include "BlueMaterialCatalogAPI.h"
#include <Windows.h>
#include <bgfx/bgfx.h>
BlueEntityResult BlueReadRenderDevice(BlueRenderDeviceInfo *output)
{
    if (!output || output->size != sizeof(*output))
        return BlueEntityResult::InvalidArgument;
    *output = {};
    output->size = sizeof(*output);
    if (!g_Runtime.IsRunning())
        return BlueEntityResult::NotReady;
    const auto *caps = bgfx::getCaps();
    if (!caps)
        return BlueEntityResult::NotReady;
    RECT bounds{};
    if (!GetClientRect(static_cast<HWND>(g_Runtime.NativeInputWindow()), &bounds))
        return BlueEntityResult::NotReady;
    output->ready = 1;
    output->width = uint32_t(bounds.right - bounds.left);
    output->height = uint32_t(bounds.bottom - bounds.top);
    switch (caps->rendererType)
    {
    case bgfx::RendererType::Direct3D11:
        output->backend = BLUE_RENDER_D3D11;
        break;
    case bgfx::RendererType::Direct3D12:
        output->backend = BLUE_RENDER_D3D12;
        break;
    case bgfx::RendererType::Vulkan:
        output->backend = BLUE_RENDER_VULKAN;
        break;
    case bgfx::RendererType::OpenGL:
    case bgfx::RendererType::OpenGLES:
        output->backend = BLUE_RENDER_OPENGL;
        break;
    case bgfx::RendererType::Metal:
        output->backend = BLUE_RENDER_METAL;
        break;
    default:
        output->backend = BLUE_RENDER_AUTO;
        break;
    }
    output->textureLimit = caps->limits.maxTextureSize;
    output->samplerLimit = caps->limits.maxTextureSamplers;
    output->colorAttachments = caps->limits.maxFBAttachments;
    output->vertexStreams = caps->limits.maxVertexStreams;
    output->homogeneousDepth = caps->homogeneousDepth;
    output->texture3D = !!(caps->supported & BGFX_CAPS_TEXTURE_3D);
    output->textureBlit = !!(caps->supported & BGFX_CAPS_TEXTURE_BLIT);
    output->textureReadback = !!(caps->supported & BGFX_CAPS_TEXTURE_READ_BACK);
    output->bc1 = !!(caps->formats[bgfx::TextureFormat::BC1] & BGFX_CAPS_FORMAT_TEXTURE_2D);
    output->bc3 = !!(caps->formats[bgfx::TextureFormat::BC3] & BGFX_CAPS_FORMAT_TEXTURE_2D);
    output->bc5 = !!(caps->formats[bgfx::TextureFormat::BC5] & BGFX_CAPS_FORMAT_TEXTURE_2D);
    output->srgb = !!(caps->formats[bgfx::TextureFormat::RGBA8] & BGFX_CAPS_FORMAT_TEXTURE_2D_SRGB);
    output->depthTexture = !!(caps->formats[bgfx::TextureFormat::D24S8] & BGFX_CAPS_FORMAT_TEXTURE_2D);
    output->vertexTexture = 0; // 当前没有开放顶点采样路径。 / No exposed vertex-sampling path yet.
    // BGFX 没有公开当前设备的最大各向异性；0 表示未获知，而非编造上限。
    // BGFX exposes no maximum anisotropy query; zero explicitly means unknown.
    output->maxAnisotropy = 0;
    strncpy_s(output->name, bgfx::getRendererName(caps->rendererType), _TRUNCATE);
    return BlueEntityResult::Ok;
}
