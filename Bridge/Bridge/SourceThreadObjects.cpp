// Copyright (c) 2026 Error7E35 Studio (Blue Engine contributions).
// See the repository LICENSE.txt for Blue Engine licensing terms.

#include "SourceThreadABI.h"
#include "BlueTier0Binding.h"

#include "BlueThreadAPI.h"
#include "BlueWaitAPI.h"
#include "BlueThreadHostAPI.h"
#include "BlueThreadCompatBinding.h"
#include <atomic>
#include <cstring>
#include <memory>
#include <mutex>
#include <unordered_map>

namespace
{
    // 每种 API 只查询一次，并保留 tier0 的模块引用。
    // Resolve each API once and retain its module reference.
    template<class API>
    const API& Query(const char* exportName)
    {
        static const API* api = [exportName]() -> const API*
            {
                HMODULE module = nullptr;

                if (!GetModuleHandleExW(0, L"tier0.dll", &module))
                    BlueTier0Binding::Fail("Blue tier0.dll is not loaded.");

                using QueryFn = const API* (__cdecl*)(uint32_t, uint32_t);

                const auto query = reinterpret_cast<QueryFn>(
                    GetProcAddress(module, exportName));

                if (!query)
                    BlueTier0Binding::Fail(exportName);

                const API* result = query(
                    1u, static_cast<uint32_t>(sizeof(API)));

                if (!result ||
                    result->version != 1u ||
                    result->size != sizeof(API))
                {
                    BlueTier0Binding::Fail("Incompatible Blue thread service.");
                }

                return result;
            }();

        return *api;
    }

    const BlueThreadAPI& Threads()
    {
        const auto& api = Query<BlueThreadAPI>("BlueThread_GetAPI");

        if (!api.Create || !api.Release)
            BlueTier0Binding::Fail("Incomplete Blue thread API.");

        return api;
    }

    const BlueWaitAPI& Waits()
    {
        const auto& api = Query<BlueWaitAPI>("BlueWait_GetAPI");

        if (!api.Wait)
            BlueTier0Binding::Fail("Incomplete Blue wait API.");

        return api;
    }

    const BlueThreadHostAPI& Host()
    {
        const auto& api =
            Query<BlueThreadHostAPI>("BlueThreadHost_GetAPI");

        if (!api.CreateEventObject ||
            !api.ResetEventObject ||
            !api.SignalEventObject ||
            !api.CloseObject ||
            !api.DuplicateObject ||
            !api.InitializeCritical ||
            !api.DeleteCritical ||
            !api.EnterCritical ||
            !api.LeaveCritical ||
            !api.GetPriority ||
            !api.SetPriority)
        {
            BlueTier0Binding::Fail("Incomplete Blue thread host API.");
        }

        return api;
    }

    struct OwnedHandle
    {
        void* value = nullptr;

        explicit OwnedHandle(void* handle = nullptr) : value(handle) {}

        ~OwnedHandle()
        {
            if (value)
                Host().CloseObject(value);
        }

        OwnedHandle(const OwnedHandle&) = delete;
        OwnedHandle& operator=(const OwnedHandle&) = delete;
    };

    struct MutexGuard
    {
        CThreadMutex& mutex;

        explicit MutexGuard(CThreadMutex& value) : mutex(value)
        {
            mutex.Lock();
        }

        ~MutexGuard()
        {
            mutex.Unlock();
        }
    };

    bool WaitOne(void* handle, unsigned timeout)
    {
        if (!handle)
            return false;

        void* handles[] = { handle };
        uint32_t index = 0;

        return Waits().Wait(
            1, handles, 0, timeout, &index) == BlueWaitStatus::Signaled;
    }

    // 返回 0/1 表示被触发的句柄，-2 表示超时，-1 表示失败。
    // Return a signaled index, -2 for timeout, or -1 for failure.
    int WaitTwo(void* first, void* second, unsigned timeout)
    {
        void* handles[] = { first, second };
        uint32_t index = 0;

        const auto status = Waits().Wait(
            2, handles, 0, timeout, &index);

        if (status == BlueWaitStatus::Signaled)
            return static_cast<int>(index);

        if (status == BlueWaitStatus::Timeout)
            return -2;

        return -1;
    }

    struct WorkerState
    {
        std::recursive_mutex callerMutex;
        std::atomic<bool> pending{ false };
    };

    struct WorkerRegistry
    {
        std::mutex mutex;
        std::unordered_map<const CThread*, std::shared_ptr<WorkerState>> states;
    };

    WorkerRegistry& Registry()
    {
        static WorkerRegistry registry;
        return registry;
    }

    std::shared_ptr<WorkerState> State(const CThread* thread)
    {
        auto& registry = Registry();
        std::lock_guard<std::mutex> lock(registry.mutex);

        auto& state = registry.states[thread];

        if (!state)
            state = std::make_shared<WorkerState>();

        return state;
    }

    void ForgetState(const CThread* thread)
    {
        auto& registry = Registry();
        std::lock_guard<std::mutex> lock(registry.mutex);
        registry.states.erase(thread);
    }

    void Require(bool condition, const char* message)
    {
        if (!condition)
            BlueTier0Binding::Fail(message);
    }
}

// -----------------------------------------------------------------------------
// 同步对象的构造与辅助操作。
// Construction and supporting operations for synchronization objects.
// -----------------------------------------------------------------------------

CThreadMutex::CThreadMutex()
    : m_currentOwnerID(0),
    m_lockCount(0),
    m_bTrace(false)
{
    Require(
        Host().InitializeCritical(m_CriticalSection) != 0,
        "Unable to initialize Source critical section.");
}

CThreadMutex::~CThreadMutex()
{
    Host().DeleteCritical(m_CriticalSection);
}

void CThreadMutex::Unlock()
{
    Host().LeaveCritical(m_CriticalSection);
}

CThreadSyncObject::CThreadSyncObject()
    : m_hSyncObject(nullptr),
    m_bCreatedHandle(false)
{
}

CThreadEvent::CThreadEvent(bool manualReset)
{
    m_hSyncObject = Host().CreateEventObject(manualReset ? 1u : 0u);
    m_bCreatedHandle = m_hSyncObject != nullptr;

    Require(m_bCreatedHandle, "Unable to create Source event.");
}

bool CThreadEvent::Reset()
{
    return Host().ResetEventObject(m_hSyncObject) != 0;
}

bool CThreadEvent::Wait(uint32_t timeout)
{
    return WaitOne(m_hSyncObject, timeout);
}

// -----------------------------------------------------------------------------
// CThread：启动握手与实际线程生命周期。
// CThread: startup handshake and real thread lifetime.
// -----------------------------------------------------------------------------

CThread::CThread()
    : m_hThread(nullptr),
    m_threadId(0),
    m_nSuspendCount(0),
    m_SuspendEvent(true),
    m_SuspendEventSignal(true),
    m_result(0),
    m_szName{},
    m_pStackBase(nullptr),
    m_flags(0)
{
}

CThread::~CThread()
{
    // 调用方必须先让 Run 返回；这里等待退出，不强制杀死线程。
    // The caller must request Run to return; wait here rather than kill it.
    Require(Join(), "Unable to join Source thread during destruction.");

    {
        MutexGuard lock(m_Lock);

        if (m_hThread)
        {
            Threads().Release(m_hThread);
            m_hThread = nullptr;
        }
    }

    ForgetState(this);
}

const char* CThread::GetName()
{
    return m_szName;
}

void CThread::SetName(const char* name)
{
    MutexGuard lock(m_Lock);

    strncpy_s(
        m_szName,
        sizeof(m_szName),
        name ? name : "",
        _TRUNCATE);
}

bool CThread::Init()
{
    // 默认初始化成功，派生类可以覆盖并返回失败。
    // Default initialization succeeds; derived classes may override it.
    return true;
}

void CThread::OnExit()
{
    // 默认没有额外清理，派生类可覆盖。
    // Default exit hook has no additional cleanup.
}

CThread::ThreadProc_t CThread::GetThreadProc()
{
    return &CThread::ThreadProc;
}

uintptr_t __cdecl CThread::Launch(void* context)
{
    auto* packet = static_cast<StartPacket*>(context);

    const ThreadProc_t procedure = packet->procedure;
    void* gate = packet->gate;

    // 等待创建者发布句柄和线程 ID，再进入 Init。
    // Wait until the creator publishes the handle and thread ID.
    Require(
        WaitOne(gate, UINT32_MAX),
        "Source thread startup gate failed.");

    return procedure(context);
}

unsigned __stdcall CThread::ThreadProc(void* context)
{
    // 发出初始化完成信号后，不能再访问创建者栈上的 packet。
    // Do not access the creator's stack packet after signaling initialization.
    const StartPacket packet = *static_cast<StartPacket*>(context);
    CThread* self = packet.thread;

    int stackMarker = 0;
    self->m_pStackBase = &stackMarker;

    bool initialized = false;

    try
    {
        initialized = self->Init();
    }
    catch (...)
    {
        initialized = false;
    }

    *packet.success = initialized;

    Require(
        packet.initialized->Set(),
        "Unable to signal Source thread initialization.");

    if (!initialized)
    {
        self->m_result = -1;
        self->m_pStackBase = nullptr;
        return static_cast<unsigned>(-1);
    }

    try
    {
        self->m_result = self->Run();
        self->OnExit();
    }
    catch (...)
    {
        // 不允许异常逃出 CRT 线程入口。
        // Do not let exceptions escape the CRT thread entry.
        BlueTier0Binding::Fail(
            "Unhandled exception in Source thread Run/OnExit.");
    }

    self->m_pStackBase = nullptr;
    return static_cast<unsigned>(self->m_result);
}

bool CThread::Start(unsigned stackBytes)
{
    CThreadEvent initialized(true);
    bool success = false;

    OwnedHandle gate(Host().CreateEventObject(1));
    Require(gate.value != nullptr, "Unable to create thread startup gate.");

    StartPacket packet
    {
        this,
        &initialized,
        &success,
        gate.value,
        GetThreadProc()
    };

    if (!packet.procedure)
        return false;

    void* created = nullptr;
    void* duplicate = nullptr;

    {
        MutexGuard lock(m_Lock);

        if (m_hThread)
        {
            if (!WaitOne(m_hThread, 0))
                return false;

            Threads().Release(m_hThread);
            m_hThread = nullptr;
        }

        m_result = 0;

        created = Threads().Create(
            &CThread::Launch,
            &packet,
            stackBytes,
            &m_threadId);

        if (!created)
            return false;

        m_hThread = created;
        duplicate = Host().DuplicateObject(created);

        Require(
            duplicate != nullptr,
            "Unable to retain newly created Source thread.");

        Require(
            Host().SignalEventObject(gate.value) != 0,
            "Unable to open Source thread startup gate.");
    }

    OwnedHandle retainedThread(duplicate);

    // 初始化期间不持有 m_Lock，允许 Init 调用 SetName 等方法。
    // Do not hold m_Lock while Init calls methods such as SetName.
    const int ready = WaitTwo(
        initialized.GetHandle(),
        retainedThread.value,
        UINT32_MAX);

    if (ready == 0 && success)
        return true;

    Require(
        WaitOne(retainedThread.value, UINT32_MAX),
        "Unable to wait for failed Source thread initialization.");

    {
        MutexGuard lock(m_Lock);

        if (m_hThread == created)
        {
            Threads().Release(m_hThread);
            m_hThread = nullptr;
            m_threadId = 0;
        }
    }

    return false;
}

bool CThread::IsAlive()
{
    MutexGuard lock(m_Lock);
    return m_hThread != nullptr && !WaitOne(m_hThread, 0);
}

bool CThread::IsThreadRunning()
{
    return IsAlive();
}

bool CThread::Join(unsigned timeout)
{
    void* duplicate = nullptr;

    {
        MutexGuard lock(m_Lock);

        if (!m_hThread)
            return true;

        if (m_threadId == BlueTier0Binding::Get().ThreadId())
            return false;

        duplicate = Host().DuplicateObject(m_hThread);
    }

    if (!duplicate)
        return false;

    OwnedHandle retained(duplicate);
    return WaitOne(retained.value, timeout);
}

void* CThread::GetThreadHandle()
{
    MutexGuard lock(m_Lock);
    return m_hThread;
}

int CThread::GetResult()
{
    Require(Join(), "Unable to retrieve Source thread result.");
    return m_result;
}

// -----------------------------------------------------------------------------
// CWorkerThread：请求、回复、超时和在途请求保护。
// CWorkerThread: requests, replies, timeouts, and outstanding-call protection.
// -----------------------------------------------------------------------------

CWorkerThread::CWorkerThread()
    : m_EventSend(true),
    m_EventComplete(true),
    m_Param(0),
    m_pParamFunctor(nullptr),
    m_ReturnVal(0)
{
    State(this);
}

int CWorkerThread::CallWorker(
    unsigned parameter,
    unsigned timeout,
    bool boostPriority,
    CFunctor* functor)
{
    const auto state = State(this);
    std::lock_guard<std::recursive_mutex> callLock(state->callerMutex);

    if (!IsAlive())
        return -3; // WTCR_THREAD_GONE

    // 上一次超时请求尚未收取回复，不能覆盖请求数据。
    // Do not overwrite a timed-out request whose reply is still outstanding.
    if (state->pending.load(std::memory_order_acquire))
        return -1; // WTCR_FAIL

    Require(m_EventComplete.Reset(), "Unable to reset worker reply event.");

    m_Param = parameter;
    m_pParamFunctor = functor;

    state->pending.store(true, std::memory_order_release);

    // 优先级提升只持续到本次等待结束。
    // Keep any priority boost limited to this wait.
    OwnedHandle worker(Host().DuplicateObject(GetThreadHandle()));

    if (!worker.value)
    {
        state->pending.store(false, std::memory_order_release);
        return -3;
    }

    const int oldPriority = Host().GetPriority(worker.value);
    const int callerPriority = Host().GetPriority(GetCurrentThread());
    bool boosted = false;

    if (boostPriority &&
        oldPriority != THREAD_PRIORITY_ERROR_RETURN &&
        callerPriority != THREAD_PRIORITY_ERROR_RETURN &&
        oldPriority < callerPriority)
    {
        boosted = Host().SetPriority(worker.value, callerPriority) != 0;
    }

    if (!m_EventSend.Set())
    {
        state->pending.store(false, std::memory_order_release);

        if (boosted)
            Host().SetPriority(worker.value, oldPriority);

        return -1;
    }

    const int result = WaitForReply(timeout);

    if (boosted)
        Host().SetPriority(worker.value, oldPriority);

    return result;
}

bool CWorkerThread::WaitForCall(unsigned* parameter)
{
    return WaitForCall(UINT32_MAX, parameter);
}

bool CWorkerThread::WaitForCall(
    unsigned timeout,
    unsigned* parameter)
{
    if (!m_EventSend.Wait(timeout))
        return false;

    const auto state = State(this);

    if (!state->pending.load(std::memory_order_acquire))
        return false;

    if (parameter)
        *parameter = m_Param;

    return true;
}

void CWorkerThread::Reply(unsigned result)
{
    const auto state = State(this);

    Require(
        state->pending.load(std::memory_order_acquire),
        "Worker Reply called without an outstanding request.");

    m_ReturnVal = static_cast<int>(result);

    Require(m_EventSend.Reset(), "Unable to reset worker request event.");
    Require(m_EventComplete.Set(), "Unable to signal worker reply.");
}

int CWorkerThread::WaitForReply(unsigned timeout)
{
    const auto state = State(this);
    std::lock_guard<std::recursive_mutex> callLock(state->callerMutex);

    if (!state->pending.load(std::memory_order_acquire))
        return -1;

    OwnedHandle worker(Host().DuplicateObject(GetThreadHandle()));

    if (!worker.value)
    {
        state->pending.store(false, std::memory_order_release);
        return -3;
    }

    // 回复排在第一个：回复和线程退出同时发生时，优先收取回复。
    // Put the reply first so a final reply wins over simultaneous thread exit.
    const int result = WaitTwo(
        m_EventComplete.GetHandle(),
        worker.value,
        timeout);

    if (result == -2)
    {
        // 保留请求，调用方可再次 WaitForReply 收取迟到回复。
        // Preserve the request so the caller can collect a late reply.
        return -2;
    }

    if (result == 0)
    {
        const int reply = m_ReturnVal;
        m_pParamFunctor = nullptr;

        state->pending.store(false, std::memory_order_release);
        return reply;
    }

    m_pParamFunctor = nullptr;
    state->pending.store(false, std::memory_order_release);

    return result == 1 ? -3 : -1;
}

bool CWorkerThread::PeekCall(
    unsigned* parameter,
    CFunctor** functor)
{
    const auto state = State(this);

    if (!state->pending.load(std::memory_order_acquire) ||
        !m_EventSend.Wait(0))
    {
        return false;
    }

    if (parameter)
        *parameter = m_Param;

    if (functor)
        *functor = m_pParamFunctor;

    return true;
}

unsigned CWorkerThread::GetCallParam(CFunctor** functor) const
{
    if (functor)
        *functor = m_pParamFunctor;

    return m_Param;
}

CThreadEvent& CWorkerThread::GetCallHandle()
{
    return m_EventSend;
}

// -----------------------------------------------------------------------------
// 非阻塞同步操作。
// Non-blocking synchronization operations.
// -----------------------------------------------------------------------------

bool CThreadMutex::TryLock()
{
    return BlueThreadCompatBinding::Get().TryEnterCritical(
        m_CriticalSection) != 0;
}

bool CThreadEvent::Check()
{
    // 自动重置事件若成功，会与 SDK 的零超时 Wait 一样消耗信号。
    // A successful zero-time wait consumes an auto-reset event.
    return Wait(0);
}

// -----------------------------------------------------------------------------
// 协作挂起：使用现有事件和锁，不改变 CThread 的对象布局。
// Cooperative suspension using existing events without changing object layout.
// -----------------------------------------------------------------------------

void CThread::SuspendCooperative()
{
    {
        MutexGuard lock(m_Lock);

        Require(
            m_threadId == BlueTier0Binding::Get().ThreadId(),
            "SuspendCooperative must be called by the worker itself.");

        Require(
            m_nSuspendCount == 0,
            "Nested cooperative suspension is not supported.");

        Require(
            m_SuspendEvent.Reset(),
            "Unable to reset cooperative resume event.");

        Require(
            m_SuspendEventSignal.Reset(),
            "Unable to reset cooperative acknowledgement.");

        m_nSuspendCount = 1;

        // 在锁保护下发布“已到达挂起点”的状态。
        // Publish arrival at the suspension point while holding the lock.
        Require(
            m_SuspendEventSignal.Set(),
            "Unable to signal cooperative suspension.");
    }

    // 等待时不能持有 m_Lock，否则恢复线程无法进入。
    // Release m_Lock before waiting so another thread can resume us.
    Require(
        m_SuspendEvent.Wait(UINT32_MAX),
        "Cooperative resume wait failed.");

    {
        MutexGuard lock(m_Lock);

        Require(
            m_nSuspendCount == 0,
            "Cooperative resume state is inconsistent.");

        Require(
            m_SuspendEventSignal.Reset(),
            "Unable to clear cooperative acknowledgement.");

        Require(
            m_SuspendEvent.Reset(),
            "Unable to clear cooperative resume event.");
    }
}

void CThread::ResumeCooperative()
{
    MutexGuard lock(m_Lock);

    if (m_nSuspendCount == 0)
        return;

    Require(
        m_nSuspendCount == 1,
        "Invalid cooperative suspension count.");

    m_nSuspendCount = 0;

    Require(
        m_SuspendEvent.Set(),
        "Unable to signal cooperative resume.");
}

bool CThread::BWaitForThreadSuspendCooperative()
{
    void* duplicate = nullptr;

    {
        MutexGuard lock(m_Lock);

        // 防止工作线程等待自身进入挂起点。
        // A worker cannot wait for its own future suspension.
        if (!m_hThread ||
            m_threadId == BlueTier0Binding::Get().ThreadId())
        {
            return false;
        }

        duplicate = Host().DuplicateObject(m_hThread);
    }

    if (!duplicate)
        return false;

    OwnedHandle retained(duplicate);

    for (;;)
    {
        // 线程退出放在前面，退出与挂起信号同时发生时判为失败。
        // Prefer thread exit if both handles are signaled.
        const int result = WaitTwo(
            retained.value,
            m_SuspendEventSignal.GetHandle(),
            UINT32_MAX);

        if (result != 1)
            return false;

        {
            MutexGuard lock(m_Lock);

            if (m_nSuspendCount == 1)
                return true;

            // 恢复已经发生，但工作线程还没清除确认事件。
            // Resume occurred before the worker cleared acknowledgement.
            Require(
                m_SuspendEventSignal.Reset(),
                "Unable to clear stale suspension acknowledgement.");
        }
    }
}

// 同时兼容本地 SDK 的 void 返回导入名。
// x64 下 void 调用方忽略 bool 返回值，参数及 this 调用约定相同。
// Also expose the local SDK's void-returning name.
// On x64, void callers ignore the bool result; arguments are identical.
#if defined(_M_X64) && !defined(BLUE_BRIDGE_STATIC)
#pragma comment(linker, "/EXPORT:?BWaitForThreadSuspendCooperative@CThread@@QEAAXXZ=?BWaitForThreadSuspendCooperative@CThread@@QEAA_NXZ")
#endif