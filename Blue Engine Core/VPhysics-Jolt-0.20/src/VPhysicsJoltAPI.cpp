// Copyright (c) 2026 Error7E35 Studio (Blue Engine contributions).
// See the repository LICENSE.txt for Blue Engine licensing terms.

#include "VPhysicsJolt/VPhysicsJoltAPI.h"

#include "BluePhysics/StandaloneMovementBridge.h"

#include <new>

// DLL-private owner / DLL 私有所有者
//
// 中文：不透明句柄在模块内部还原为此类型。StandaloneMovementBridge 以及
// 它持有的全部 Jolt 对象都在同一个 DLL 中构造和销毁，避免跨 CRT 分配释放。
// English: The opaque handle resolves to this private type. The movement bridge
// and every Jolt object it owns are constructed and destroyed inside this DLL,
// preventing allocation/free pairs from crossing CRT module boundaries.
struct VPhysicsJoltWorld final
{
    StandaloneMovementBridge movement;
};

namespace
{
VPhysicsJoltWorld* Resolve(VPhysicsJoltWorldHandle world) noexcept
{
    return static_cast<VPhysicsJoltWorld*>(world);
}
}

uint32_t VPhysicsJolt_GetAbiVersion() noexcept
{
    return VPHYSICS_JOLT_ABI_VERSION;
}

VPhysicsJoltWorldHandle VPhysicsJolt_Create() noexcept
{
    // 使用 nothrow 保证分配失败通过 nullptr 表达，不让异常穿过 C ABI。
    // nothrow converts allocation failure to nullptr instead of crossing C ABI.
    return new (std::nothrow) VPhysicsJoltWorld();
}

void VPhysicsJolt_Destroy(VPhysicsJoltWorldHandle world) noexcept
{
    delete Resolve(world);
}

bool VPhysicsJolt_InitializeWorld(VPhysicsJoltWorldHandle world,
    const BlueWorldMeshData* mesh, const BluePlayerSpawnData* spawn,
    VPhysicsJoltGetInputFn getInput,
    VPhysicsJoltSetPlayerStateFn setPlayerState) noexcept
{
    VPhysicsJoltWorld* instance = Resolve(world);
    if (!instance || !mesh || mesh->size != sizeof(BlueWorldMeshData) ||
        !mesh->vertices || !mesh->indices || mesh->vertexCount == 0 ||
        mesh->indexCount < 3 || !getInput || !setPlayerState)
    {
        return false;
    }
    if (spawn && spawn->size != sizeof(BluePlayerSpawnData))
        return false;

    // Jolt 或 STL 内部失败不能逃出稳定 DLL 边界；失败时恢复为空世界。
    // Jolt/STL failures never escape the stable boundary; leave an empty world.
    try
    {
        return instance->movement.Initialize(
            *mesh, spawn, getInput, setPlayerState);
    }
    catch (...)
    {
        instance->movement.Shutdown();
        return false;
    }
}

void VPhysicsJolt_Tick(VPhysicsJoltWorldHandle world) noexcept
{
    VPhysicsJoltWorld* instance = Resolve(world);
    if (!instance) return;
    try
    {
        instance->movement.Tick();
    }
    catch (...)
    {
        // 帧边界吞掉异常并关闭损坏世界，Engine 可继续显示错误界面。
        // Contain frame failures and disable the damaged world safely.
        instance->movement.Shutdown();
    }
}

void VPhysicsJolt_ShutdownWorld(VPhysicsJoltWorldHandle world) noexcept
{
    VPhysicsJoltWorld* instance = Resolve(world);
    if (!instance) return;
    try
    {
        instance->movement.Shutdown();
    }
    catch (...)
    {
        // Shutdown 是幂等清理边界，任何内部异常都不得继续传播。
        // Shutdown is an idempotent cleanup boundary; never propagate failures.
    }
}

bool VPhysicsJolt_IsWorldReady(VPhysicsJoltWorldHandle world) noexcept
{
    const VPhysicsJoltWorld* instance = Resolve(world);
    return instance && instance->movement.IsInitialized();
}


BluePhysicsQueryResult VPhysicsJolt_TraceWorldRay(
    VPhysicsJoltWorldHandle world,
    const BlueWorldRay* ray,
    BlueWorldRayHit* output) noexcept
{
    VPhysicsJoltWorld* instance = Resolve(world);

    if (!instance)
        return BluePhysicsQueryResult::NotReady;

    try
    {
        return instance->movement.TraceWorldRay(ray, output);
    }
    catch (...)
    {
        return BluePhysicsQueryResult::Failed;
    }
}

BluePhysicsQueryResult VPhysicsJolt_TraceWorldBox(
    VPhysicsJoltWorldHandle world,
    const BlueWorldBoxCast* query,
    BlueWorldBoxHit* output) noexcept
{
    VPhysicsJoltWorld* instance = Resolve(world);

    if (!instance)
        return BluePhysicsQueryResult::NotReady;

    try
    {
        return instance->movement.TraceWorldBox(query, output);
    }
    catch (...)
    {
        return BluePhysicsQueryResult::Failed;
    }
}

BluePhysicsQueryResult VPhysicsJolt_OverlapWorldBox(
    VPhysicsJoltWorldHandle world,
    const BlueWorldBoxOverlap* query,
    BlueWorldBoxOverlapHit* output) noexcept
{
    VPhysicsJoltWorld* instance = Resolve(world);

    if (!instance)
        return BluePhysicsQueryResult::NotReady;

    try
    {
        return instance->movement.OverlapWorldBox(query, output);
    }
    catch (...)
    {
        return BluePhysicsQueryResult::Failed;
    }
}

BluePhysicsQueryResult VPhysicsJolt_QueryWorldPoint(
    VPhysicsJoltWorldHandle world,
    const BlueWorldPointQuery* query,
    BlueWorldPointHit* output) noexcept
{
    VPhysicsJoltWorld* instance = Resolve(world);

    if (!instance)
        return BluePhysicsQueryResult::NotReady;

    try
    {
        return instance->movement.QueryWorldPoint(query, output);
    }
    catch (...)
    {
        return BluePhysicsQueryResult::Failed;
    }
}