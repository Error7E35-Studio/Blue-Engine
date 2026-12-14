// Copyright (c) 2026 Error7E35 Studio
// See the repository LICENSE.txt for Blue Engine licensing terms.

#include "VPhysicsJoltClient.h"

#include "VPhysicsJolt/VPhysicsJoltAPI.h"

#include <mutex>

VPhysicsJoltClient::~VPhysicsJoltClient()
{
    Shutdown();
}

bool VPhysicsJoltClient::Initialize(const BlueWorldMeshData* mesh,
    const BluePlayerSpawnData* spawn, GetInputFn getInput,
    SetPlayerStateFn setPlayerState)
{
    // 初始化持有独占锁。Tick 使用 try_lock，因此长时间 BSP 烘焙不会冻结窗口泵。
    // Initialization owns the lock; Tick uses try_lock so BSP cooking cannot
    // stall the main window pump.
    std::lock_guard<std::mutex> lock(m_lifecycleMutex);
    m_ready = false;

    if (VPhysicsJolt_GetAbiVersion() != VPHYSICS_JOLT_ABI_VERSION)
        return false;

    if (!m_world)
        m_world = VPhysicsJolt_Create();
    else
        VPhysicsJolt_ShutdownWorld(m_world);

    if (!m_world || !VPhysicsJolt_InitializeWorld(
        m_world, mesh, spawn, getInput, setPlayerState))
    {
        if (m_world)
        {
            VPhysicsJolt_Destroy(m_world);
            m_world = nullptr;
        }
        return false;
    }

    m_ready = true;
    return true;
}

void VPhysicsJoltClient::Tick()
{
    // 烘焙线程占用锁时直接跳过本帧；下一帧会在 ready 后自然接管。
    // Skip while the cooking worker owns the lock; a later ready frame resumes.
    std::unique_lock<std::mutex> lock(m_lifecycleMutex, std::try_to_lock);
    if (!lock.owns_lock() || !m_ready || !m_world)
        return;
    VPhysicsJolt_Tick(m_world);
    if (!VPhysicsJolt_IsWorldReady(m_world))
        m_ready = false;
}

void VPhysicsJoltClient::Shutdown()
{
    std::lock_guard<std::mutex> lock(m_lifecycleMutex);
    m_ready = false;
    if (!m_world) return;
    VPhysicsJolt_Destroy(m_world);
    m_world = nullptr;
}

bool VPhysicsJoltClient::IsReady() const
{
    std::lock_guard<std::mutex> lock(m_lifecycleMutex);
    return m_ready && m_world && VPhysicsJolt_IsWorldReady(m_world);
}

BluePhysicsQueryResult VPhysicsJoltClient::TraceWorldRay(
    const BlueWorldRay* ray,
    BlueWorldRayHit* output) const
{
    if (!ray ||
        ray->size != sizeof(BlueWorldRay) ||
        !output ||
        output->size != sizeof(BlueWorldRayHit))
    {
        return BluePhysicsQueryResult::InvalidArgument;
    }

    // 切图或物理更新占锁时明确返回 Busy，不阻塞窗口线程。
    // Report Busy while cooking/updating rather than blocking the host.
    std::unique_lock<std::mutex> lock(
        m_lifecycleMutex,
        std::try_to_lock);

    if (!lock.owns_lock())
        return BluePhysicsQueryResult::Busy;

    if (!m_ready || !m_world)
        return BluePhysicsQueryResult::NotReady;

    return VPhysicsJolt_TraceWorldRay(
        m_world, ray, output);
}

BluePhysicsQueryResult VPhysicsJoltClient::TraceWorldBox(
    const BlueWorldBoxCast* query,
    BlueWorldBoxHit* output) const
{
    if (!query ||
        query->size != sizeof(BlueWorldBoxCast) ||
        !output ||
        output->size != sizeof(BlueWorldBoxHit))
    {
        return BluePhysicsQueryResult::InvalidArgument;
    }

    std::unique_lock<std::mutex> lock(
        m_lifecycleMutex,
        std::try_to_lock);

    if (!lock.owns_lock())
        return BluePhysicsQueryResult::Busy;

    if (!m_ready || !m_world)
        return BluePhysicsQueryResult::NotReady;

    return VPhysicsJolt_TraceWorldBox(
        m_world, query, output);
}

BluePhysicsQueryResult VPhysicsJoltClient::OverlapWorldBox(
    const BlueWorldBoxOverlap* query,
    BlueWorldBoxOverlapHit* output) const
{
    if (!query ||
        query->size != sizeof(BlueWorldBoxOverlap) ||
        !output ||
        output->size != sizeof(BlueWorldBoxOverlapHit))
    {
        return BluePhysicsQueryResult::InvalidArgument;
    }

    std::unique_lock<std::mutex> lock(
        m_lifecycleMutex,
        std::try_to_lock);

    if (!lock.owns_lock())
        return BluePhysicsQueryResult::Busy;

    if (!m_ready || !m_world)
        return BluePhysicsQueryResult::NotReady;

    return VPhysicsJolt_OverlapWorldBox(
        m_world, query, output);
}

BluePhysicsQueryResult VPhysicsJoltClient::QueryWorldPoint(
    const BlueWorldPointQuery* query,
    BlueWorldPointHit* output) const
{
    if (!query ||
        query->size != sizeof(BlueWorldPointQuery) ||
        !output ||
        output->size != sizeof(BlueWorldPointHit))
    {
        return BluePhysicsQueryResult::InvalidArgument;
    }

    std::unique_lock<std::mutex> lock(
        m_lifecycleMutex,
        std::try_to_lock);

    if (!lock.owns_lock())
        return BluePhysicsQueryResult::Busy;

    if (!m_ready || !m_world)
        return BluePhysicsQueryResult::NotReady;

    return VPhysicsJolt_QueryWorldPoint(
        m_world, query, output);
}