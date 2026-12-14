// Copyright (c) 2026 Error7E35 Studio (Blue Engine contributions).
// See the repository LICENSE.txt for Blue Engine licensing terms.

#pragma once

#include "BridgeExport.h"

#include <cstdint>

#if !defined(_M_X64) || defined(_DEBUG) || defined(_RETAIL)
#error This adapter currently supports non-retail Release x64 only.
#endif

class CThreadMutex
{
public:
    BLUE_BRIDGE_API CThreadMutex();
    BLUE_BRIDGE_API ~CThreadMutex();
    BLUE_BRIDGE_API bool TryLock();

    BLUE_BRIDGE_API void Lock();
    BLUE_BRIDGE_API void Unlock();
    BLUE_BRIDGE_API bool Check();

private:
    CThreadMutex(const CThreadMutex&) = delete;
    CThreadMutex& operator=(const CThreadMutex&) = delete;

    unsigned char m_CriticalSection[40];
    uint64_t m_currentOwnerID;
    uint16_t m_lockCount;
    bool m_bTrace;
};

class CThreadSyncObject
{
public:
    BLUE_BRIDGE_API ~CThreadSyncObject();

protected:
    BLUE_BRIDGE_API CThreadSyncObject();

    void* m_hSyncObject;
    bool m_bCreatedHandle;
};

class CThreadEvent : public CThreadSyncObject
{
public:
    BLUE_BRIDGE_API explicit CThreadEvent(
        bool manualReset = false);

    BLUE_BRIDGE_API bool Set();
    BLUE_BRIDGE_API bool Reset();

    // 非阻塞检查事件状态。
    // Check event state without blocking.
    BLUE_BRIDGE_API bool Check();

    BLUE_BRIDGE_API bool Wait(
        uint32_t timeout = UINT32_MAX);

    void* GetHandle() const
    {
        return m_hSyncObject;
    }
};

class CThread
{
public:
    BLUE_BRIDGE_API CThread();
    BLUE_BRIDGE_API virtual ~CThread();

    BLUE_BRIDGE_API const char* GetName();
    BLUE_BRIDGE_API void SetName(const char* name);

    // 虚函数次序必须与 SDK 保持一致。
    // Virtual function order must match the SDK.
    BLUE_BRIDGE_API virtual bool Start(unsigned stackBytes = 0);

    BLUE_BRIDGE_API bool IsAlive();
    BLUE_BRIDGE_API bool Join(unsigned timeout = UINT32_MAX);
    BLUE_BRIDGE_API void* GetThreadHandle();
    BLUE_BRIDGE_API int GetResult();
    // 协作挂起只能由工作线程自身进入。
// Cooperative suspension must be entered by the worker itself.
    BLUE_BRIDGE_API void SuspendCooperative();
    BLUE_BRIDGE_API void ResumeCooperative();

    // 已部署的 vstdlib 需要 bool 返回版本。
    // The deployed vstdlib imports the bool-returning version.
    BLUE_BRIDGE_API bool BWaitForThreadSuspendCooperative();

protected:
    BLUE_BRIDGE_API virtual bool Init();
    virtual int Run() = 0;
    BLUE_BRIDGE_API virtual void OnExit();

    using ThreadProc_t = unsigned(__stdcall*)(void*);

    BLUE_BRIDGE_API virtual ThreadProc_t GetThreadProc();
    BLUE_BRIDGE_API virtual bool IsThreadRunning();

    CThreadMutex m_Lock;

private:
    struct StartPacket
    {
        CThread* thread;
        CThreadEvent* initialized;
        bool* success;

        // 后面的字段仅供 Blue 适配实现使用。
        // Additional fields are private to the Blue adapter.
        void* gate;
        ThreadProc_t procedure;
    };

    static uintptr_t __cdecl Launch(void* context);
    static unsigned __stdcall ThreadProc(void* context);

    CThread(const CThread&) = delete;
    CThread& operator=(const CThread&) = delete;

    void* m_hThread;
    uint64_t m_threadId;
    int32_t m_nSuspendCount;
    CThreadEvent m_SuspendEvent;
    CThreadEvent m_SuspendEventSignal;
    int m_result;
    char m_szName[32];
    void* m_pStackBase;
    unsigned m_flags;
};

class CFunctor;

class CWorkerThread : public CThread
{
public:
    BLUE_BRIDGE_API CWorkerThread();

    BLUE_BRIDGE_API int CallWorker(
        unsigned parameter,
        unsigned timeout = UINT32_MAX,
        bool boostPriority = true,
        CFunctor* functor = nullptr);

    BLUE_BRIDGE_API bool WaitForCall(unsigned* parameter = nullptr);
    BLUE_BRIDGE_API bool WaitForCall(
        unsigned timeout, unsigned* parameter);

    BLUE_BRIDGE_API void Reply(unsigned result);
    BLUE_BRIDGE_API int WaitForReply(unsigned timeout = UINT32_MAX);

    BLUE_BRIDGE_API bool PeekCall(
        unsigned* parameter = nullptr,
        CFunctor** functor = nullptr);

    BLUE_BRIDGE_API unsigned GetCallParam(
        CFunctor** functor = nullptr) const;

    BLUE_BRIDGE_API CThreadEvent& GetCallHandle();

private:
    CThreadEvent m_EventSend;
    CThreadEvent m_EventComplete;
    unsigned m_Param;
    CFunctor* m_pParamFunctor;
    int m_ReturnVal;
};

static_assert(sizeof(CThreadMutex) == 56);
static_assert(sizeof(CThreadSyncObject) == 16);
static_assert(sizeof(CThreadEvent) == 16);
static_assert(sizeof(CThread) == 176);
static_assert(sizeof(CWorkerThread) == 232);