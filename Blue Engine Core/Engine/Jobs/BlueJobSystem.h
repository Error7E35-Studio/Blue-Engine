// Copyright (c) 2026 Error7E35 Studio
// See the repository LICENSE.txt for Blue Engine licensing terms.

#pragma once

#include "include/OS.h"

#include <atomic>
#include <condition_variable>
#include <cstdint>
#include <deque>
#include <exception>
#include <functional>
#include <memory>
#include <mutex>
#include <thread>
#include <vector>

namespace Blue::Jobs
{
    class JobSystem final
    {
    public:
        using Task = std::function<void()>;
        using RangeTask = std::function<void(size_t begin, size_t end)>;
        static constexpr int32_t AnyNumaNode = -1;

        class TaskGroup final
        {
            friend class JobSystem;
            struct State
            {
                std::atomic<uint32_t> remaining{ 0 };
                std::mutex mutex;
                std::condition_variable condition;
                std::exception_ptr exception;
            };
            std::shared_ptr<State> state = std::make_shared<State>();
        };

        JobSystem() = default;
        ~JobSystem();
        JobSystem(const JobSystem&) = delete;
        JobSystem& operator=(const JobSystem&) = delete;

        bool Initialize(const HAL::NumaTopology& topology, uint32_t requestedWorkers = 0);
        void Shutdown();
        bool Submit(Task task, int32_t preferredNumaNode = AnyNumaNode);
        bool Submit(TaskGroup& group, Task task,
            int32_t preferredNumaNode = AnyNumaNode);
        void Wait(TaskGroup& group);
        void WaitIdle();

        // Splits [0,count) into independent chunks. Callers must not invoke this
        // blocking helper from one of this JobSystem's own worker threads.
        void ParallelFor(size_t count, size_t minimumGrain, RangeTask task,
            int32_t preferredNumaNode = AnyNumaNode);

        bool IsInitialized() const noexcept { return m_initialized; }
        uint32_t WorkerCount() const noexcept { return static_cast<uint32_t>(m_workers.size()); }
        uint32_t NumaNodeCount() const noexcept { return static_cast<uint32_t>(m_queues.size()); }

    private:
        struct Queue
        {
            uint32_t numaNodeId = 0;
            std::mutex mutex;
            std::deque<Task> tasks;
        };

        bool TryPop(size_t queueIndex, Task& task);
        bool TrySteal(size_t localQueue, Task& task);
        void WorkerLoop(size_t queueIndex, HAL::ProcessorLocation processor);

        std::vector<std::unique_ptr<Queue>> m_queues;
        std::vector<std::thread> m_workers;
        std::atomic<bool> m_stopping{ false };
        std::atomic<uint64_t> m_pending{ 0 };
        std::atomic<uint32_t> m_nextQueue{ 0 };
        std::atomic<uint32_t> m_startedWorkers{ 0 };
        std::atomic<uint32_t> m_boundWorkers{ 0 };
        std::mutex m_startMutex;
        std::condition_variable m_startCondition;
        std::mutex m_wakeMutex;
        std::condition_variable m_wakeCondition;
        std::mutex m_idleMutex;
        std::condition_variable m_idleCondition;
        bool m_initialized = false;
    };
}
