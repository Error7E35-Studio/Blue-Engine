// Copyright (c) 2026 Error7E35 Studio (Blue Engine contributions).
// See the repository LICENSE.txt for Blue Engine licensing terms.

#include "BridgeExport.h"
#include "BlueTier0Binding.h"
#include "BlueSyncAPI.h"
#include "SourceThreadABI.h"

#include <atomic>
#include <cstdint>
#include <limits>

#if !defined(_M_X64) || defined(_DEBUG) || defined(_RETAIL)
#error This adapter currently supports non-retail Release x64 only.
#endif

namespace
{
    const BlueSyncAPI& Sync()
    {
        static const BlueSyncAPI* api = []() -> const BlueSyncAPI*
            {
                HMODULE module = nullptr;

                if (!GetModuleHandleExW(0, L"tier0.dll", &module))
                {
                    BlueTier0Binding::Fail(
                        "Blue tier0.dll is not loaded for synchronization.");
                }

                const auto query = reinterpret_cast<BlueSyncGetAPIFn>(
                    GetProcAddress(module, "BlueSync_GetAPI"));

                if (!query)
                    BlueTier0Binding::Fail("BlueSync_GetAPI is missing.");

                const BlueSyncAPI* result = query(
                    1u, static_cast<uint32_t>(sizeof(BlueSyncAPI)));

                if (!result ||
                    result->version != 1u ||
                    result->size != sizeof(BlueSyncAPI) ||
                    !result->EnterCritical ||
                    !result->SignalEvent ||
                    !result->CloseObject ||
                    !result->CompareExchange64 ||
                    !result->Add32)
                {
                    BlueTier0Binding::Fail(
                        "Blue synchronization API is incompatible.");
                }

                // 保留模块引用，保证缓存的函数指针有效。
                // Retain the module reference to keep function pointers valid.
                return result;
            }();

        return *api;
    }

    uint64_t Read64(volatile uint64_t* address)
    {
        return Sync().CompareExchange64(address, 0, 0);
    }

    int32_t Read32(volatile int32_t* address)
    {
        return Sync().Add32(address, 0);
    }

    void YieldThread(unsigned milliseconds = 0)
    {
        BlueTier0Binding::Get().SleepMilliseconds(milliseconds);
    }

    uint32_t CurrentThread()
    {
        return BlueTier0Binding::Get().ThreadId();
    }

    std::atomic<uint32_t> g_mainThreadId{ 0 };
}

// -----------------------------------------------------------------------------
// CThreadMutex 的声明统一放在 SourceThreadABI.h。
// CThreadMutex is declared in SourceThreadABI.h only.
// -----------------------------------------------------------------------------

static_assert(sizeof(CThreadMutex) == 56);
static_assert(alignof(CThreadMutex) == 8);

void CThreadMutex::Lock()
{
    // 构造函数负责初始化临界区，这里只进入临界区。
    // The constructor initializes the critical section; only enter it here.
    Sync().EnterCritical(m_CriticalSection);
}

// -----------------------------------------------------------------------------
// 快速锁仍在本文件声明，字段与 SDK 内联解锁代码一致。
// Declare the fast mutex here, matching the SDK inline unlock layout.
// -----------------------------------------------------------------------------

class CThreadFastMutex
{
private:
    BLUE_BRIDGE_API void Lock(
        uint64_t threadId,
        unsigned spinSleepTime) volatile;

    volatile uint64_t m_ownerID;
    int32_t m_depth;
};

static_assert(sizeof(CThreadFastMutex) == 16);
static_assert(alignof(CThreadFastMutex) == 8);

void CThreadFastMutex::Lock(
    uint64_t threadId,
    unsigned spinSleepTime) volatile
{
    if (threadId == 0 || threadId != CurrentThread())
    {
        BlueTier0Binding::Fail(
            "CThreadFastMutex received an invalid owner thread.");
    }

    for (;;)
    {
        const uint64_t owner = Read64(&m_ownerID);

        if (owner == threadId ||
            (owner == 0 &&
                Sync().CompareExchange64(
                    &m_ownerID, threadId, 0) == 0))
        {
            if (m_depth < 0 ||
                m_depth == (std::numeric_limits<int32_t>::max)())
            {
                BlueTier0Binding::Fail(
                    "CThreadFastMutex recursion depth is invalid.");
            }

            m_depth = m_depth + 1;
            return;
        }

        YieldThread(spinSleepTime);
    }
}

// -----------------------------------------------------------------------------
// 读写锁：低 32 位保存写者 ID，高 32 位保存读者数量。
// RW lock: low 32 bits hold writer ID; high 32 bits hold reader count.
// -----------------------------------------------------------------------------

class alignas(8) CThreadSpinRWLock
{
public:
    BLUE_BRIDGE_API CThreadSpinRWLock();
    BLUE_BRIDGE_API void LockForRead();
    BLUE_BRIDGE_API void UnlockRead();
    BLUE_BRIDGE_API void LockForWrite();
    BLUE_BRIDGE_API void UnlockWrite();

private:
    volatile uint64_t m_lockInfo;
    volatile int32_t m_nWriters;
};

static_assert(sizeof(CThreadSpinRWLock) == 16);
static_assert(alignof(CThreadSpinRWLock) == 8);

CThreadSpinRWLock::CThreadSpinRWLock()
    : m_lockInfo(0),
    m_nWriters(0)
{
}

void CThreadSpinRWLock::LockForRead()
{
    constexpr uint64_t oneReader = uint64_t{ 1 } << 32;

    for (;;)
    {
        // 有等待中的写者时，暂不接纳新的读者。
        // Give pending writers priority over new readers.
        if (Read32(&m_nWriters) == 0)
        {
            const uint64_t oldState = Read64(&m_lockInfo);
            const uint32_t writer = static_cast<uint32_t>(oldState);
            const uint32_t readers =
                static_cast<uint32_t>(oldState >> 32);

            if (readers >= 0x7fffffffu)
                BlueTier0Binding::Fail("Reader count overflow.");

            if (writer == 0 &&
                Sync().CompareExchange64(
                    &m_lockInfo,
                    oldState + oneReader,
                    oldState) == oldState)
            {
                return;
            }
        }

        YieldThread();
    }
}

void CThreadSpinRWLock::UnlockRead()
{
    constexpr uint64_t oneReader = uint64_t{ 1 } << 32;

    for (;;)
    {
        const uint64_t oldState = Read64(&m_lockInfo);
        const uint32_t writer = static_cast<uint32_t>(oldState);
        const uint32_t readers =
            static_cast<uint32_t>(oldState >> 32);

        if (writer != 0 || readers == 0)
        {
            BlueTier0Binding::Fail(
                "UnlockRead called without a matching read lock.");
        }

        if (Sync().CompareExchange64(
            &m_lockInfo,
            oldState - oneReader,
            oldState) == oldState)
        {
            return;
        }
    }
}

void CThreadSpinRWLock::LockForWrite()
{
    const uint32_t threadId = CurrentThread();

    if (threadId == 0)
        BlueTier0Binding::Fail("Invalid writer thread ID.");

    // 写者计数包含等待中的写者和当前持锁写者。
    // Count both pending writers and the active writer.
    Sync().Add32(&m_nWriters, 1);

    while (Sync().CompareExchange64(
        &m_lockInfo,
        static_cast<uint64_t>(threadId),
        0) != 0)
    {
        YieldThread();
    }
}

void CThreadSpinRWLock::UnlockWrite()
{
    const uint64_t threadId = CurrentThread();

    if (threadId == 0 ||
        Sync().CompareExchange64(
            &m_lockInfo, 0, threadId) != threadId)
    {
        BlueTier0Binding::Fail(
            "UnlockWrite called by a thread that does not own the lock.");
    }

    const int32_t previousWriters =
        Sync().Add32(&m_nWriters, -1);

    if (previousWriters <= 0)
        BlueTier0Binding::Fail("Invalid pending writer count.");
}

// -----------------------------------------------------------------------------
// 同步对象和事件的声明来自 SourceThreadABI.h，不能再次定义类。
// Sync object and event declarations come from SourceThreadABI.h.
// -----------------------------------------------------------------------------

static_assert(sizeof(CThreadSyncObject) == 16);
static_assert(alignof(CThreadSyncObject) == 8);

CThreadSyncObject::~CThreadSyncObject()
{
    // 只关闭自己创建并拥有的句柄。
    // Close only an owned handle.
    if (m_bCreatedHandle && m_hSyncObject)
    {
        if (!Sync().CloseObject(m_hSyncObject))
        {
            BlueTier0Binding::Fail(
                "Unable to close an owned synchronization handle.");
        }
    }

    m_hSyncObject = nullptr;
    m_bCreatedHandle = false;
}

static_assert(sizeof(CThreadEvent) == 16);

bool CThreadEvent::Set()
{
    return Sync().SignalEvent(m_hSyncObject) != 0;
}

// -----------------------------------------------------------------------------
// 由 Launcher 初始化桥接时登记主线程。
// Register the main thread during Launcher-driven initialization.
// -----------------------------------------------------------------------------

void BlueBridge_RegisterMainThread()
{
    const uint32_t current = CurrentThread();

    if (current == 0)
        BlueTier0Binding::Fail("Unable to register the main thread.");

    g_mainThreadId.store(current, std::memory_order_release);
}

void BlueBridge_ResetMainThread()
{
    g_mainThreadId.store(0, std::memory_order_release);
}

extern "C" BLUE_BRIDGE_API bool __cdecl ThreadInMainThread()
{
    const uint32_t mainThread =
        g_mainThreadId.load(std::memory_order_acquire);

    return mainThread != 0 && mainThread == CurrentThread();
}