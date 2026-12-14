// Copyright (c) 2026 Error7E35 Studio
// See the repository LICENSE.txt for Blue Engine licensing terms.

#include "BlueJobSystem.h"

#include "include/Tier0.h"

#include <algorithm>
#include <chrono>
#include <cstdlib>

namespace Blue::Jobs
{
    JobSystem::~JobSystem() { Shutdown(); }

    bool JobSystem::Initialize(const HAL::NumaTopology& topology, uint32_t requestedWorkers)
    {
        if (m_initialized) return true;

        HAL::NumaTopology normalized = topology;
        if (normalized.nodes.empty())
        {
            HAL::NumaNodeInfo fallback{};
            fallback.id = 0;
            fallback.processors.push_back({ 0, 0, 0 });
            normalized.nodes.push_back(std::move(fallback));
            normalized.logicalProcessorCount = 1;
        }

        for (const HAL::NumaNodeInfo& node : normalized.nodes)
        {
            auto queue = std::make_unique<Queue>();
            queue->numaNodeId = node.id;
            m_queues.push_back(std::move(queue));
        }

        std::vector<std::pair<size_t, HAL::ProcessorLocation>> placements;
        size_t processorOffset = 0;
        bool added = true;
        while (added)
        {
            added = false;
            for (size_t nodeIndex = 0; nodeIndex < normalized.nodes.size(); ++nodeIndex)
            {
                const auto& processors = normalized.nodes[nodeIndex].processors;
                if (processorOffset < processors.size())
                {
                    placements.emplace_back(nodeIndex, processors[processorOffset]);
                    added = true;
                }
            }
            ++processorOffset;
        }
        if (placements.empty()) placements.emplace_back(0, HAL::ProcessorLocation{});

        uint32_t workerCount = requestedWorkers;
        if (workerCount == 0)
        {
#if defined(_MSC_VER)
            char* overrideValue = nullptr;
            size_t overrideLength = 0;
            if (_dupenv_s(&overrideValue, &overrideLength, "BLUE_ENGINE_WORKERS") == 0 &&
                overrideValue && overrideValue[0])
            {
                workerCount = static_cast<uint32_t>(
                    std::max(0, std::atoi(overrideValue)));
            }
            std::free(overrideValue);
#else
            if (const char* overrideValue = std::getenv("BLUE_ENGINE_WORKERS"))
                workerCount = static_cast<uint32_t>(
                    std::max(0, std::atoi(overrideValue)));
#endif
        }
        if (workerCount == 0)
        {
            const uint32_t total = static_cast<uint32_t>(placements.size());
            workerCount = total > 1 ? total - 1 : 1;
            workerCount = std::min(workerCount, 64u);
            workerCount = std::max(workerCount,
                static_cast<uint32_t>(normalized.nodes.size()));
        }
        workerCount = std::clamp(workerCount, 1u,
            static_cast<uint32_t>(placements.size()));

        m_stopping.store(false, std::memory_order_release);
        m_pending.store(0, std::memory_order_release);
        m_startedWorkers.store(0, std::memory_order_release);
        m_boundWorkers.store(0, std::memory_order_release);
        try
        {
            for (uint32_t worker = 0; worker < workerCount; ++worker)
            {
                const auto placement = placements[worker % placements.size()];
                m_workers.emplace_back([this, placement]
                {
                    WorkerLoop(placement.first, placement.second);
                });
            }
        }
        catch (...)
        {
            Shutdown();
            return false;
        }

        {
            std::unique_lock<std::mutex> startLock(m_startMutex);
            const bool allWorkersStarted = m_startCondition.wait_for(startLock,
                std::chrono::seconds(5), [this, workerCount]
                {
                    return m_startedWorkers.load(std::memory_order_acquire) == workerCount;
                });
            if (!allWorkersStarted)
            {
                BLUE_LOG_ERROR("Jobs", "Worker startup barrier timed out (%u/%u)",
                    m_startedWorkers.load(std::memory_order_acquire), workerCount);
                Shutdown();
                return false;
            }
        }

        m_initialized = true;

        // Exercise every node queue before publishing a successful startup.
        // This validates queue wakeups and worker execution without requiring a
        // graphics device, physics world, or content package.
        std::atomic<uint32_t> completed{ 0 };
        bool submittedAll = true;
        for (const HAL::NumaNodeInfo& node : normalized.nodes)
        {
            submittedAll = Submit([&completed]
            {
                HAL::MemoryBarrier();
                completed.fetch_add(1, std::memory_order_release);
            }, static_cast<int32_t>(node.id)) && submittedAll;
        }
        WaitIdle();
        const size_t parallelProbeCount = std::max<size_t>(4, m_workers.size() * 2);
        std::atomic<size_t> parallelCompleted{ 0 };
        ParallelFor(parallelProbeCount, 1,
            [&parallelCompleted](size_t begin, size_t end)
            {
                parallelCompleted.fetch_add(end - begin, std::memory_order_release);
            });
        if (!submittedAll || completed.load(std::memory_order_acquire) != normalized.nodes.size() ||
            parallelCompleted.load(std::memory_order_acquire) != parallelProbeCount)
        {
            BLUE_LOG_ERROR("Jobs", "NUMA worker self-test failed");
            Shutdown();
            return false;
        }

        BLUE_LOG_INFO("Jobs", "NUMA-aware scheduler ready: nodes=%u workers=%u bound=%u logicalProcessors=%u",
            static_cast<unsigned>(m_queues.size()), static_cast<unsigned>(m_workers.size()),
            m_boundWorkers.load(std::memory_order_acquire), normalized.logicalProcessorCount);
        return true;
    }

    void JobSystem::Shutdown()
    {
        if (m_workers.empty() && m_queues.empty())
        {
            m_initialized = false;
            return;
        }
        WaitIdle();
        m_stopping.store(true, std::memory_order_release);
        m_wakeCondition.notify_all();
        for (std::thread& worker : m_workers)
            if (worker.joinable()) worker.join();
        m_workers.clear();
        m_queues.clear();
        m_pending.store(0, std::memory_order_release);
        m_startedWorkers.store(0, std::memory_order_release);
        m_boundWorkers.store(0, std::memory_order_release);
        m_initialized = false;
    }

    bool JobSystem::Submit(Task task, int32_t preferredNumaNode)
    {
        if (!m_initialized || !task || m_stopping.load(std::memory_order_acquire))
            return false;

        size_t queueIndex = m_nextQueue.fetch_add(1, std::memory_order_relaxed) % m_queues.size();
        if (preferredNumaNode != AnyNumaNode)
        {
            for (size_t index = 0; index < m_queues.size(); ++index)
            {
                if (m_queues[index]->numaNodeId == static_cast<uint32_t>(preferredNumaNode))
                {
                    queueIndex = index;
                    break;
                }
            }
        }

        m_pending.fetch_add(1, std::memory_order_acq_rel);
        {
            std::lock_guard<std::mutex> lock(m_queues[queueIndex]->mutex);
            m_queues[queueIndex]->tasks.push_back(std::move(task));
        }
        m_wakeCondition.notify_one();
        return true;
    }

    bool JobSystem::Submit(TaskGroup& group, Task task, int32_t preferredNumaNode)
    {
        if (!task) return false;
        const auto state = group.state;
        state->remaining.fetch_add(1, std::memory_order_acq_rel);
        const bool submitted = Submit([state, task = std::move(task)]() mutable
        {
            try { task(); }
            catch (...)
            {
                std::lock_guard<std::mutex> lock(state->mutex);
                if (!state->exception) state->exception = std::current_exception();
            }
            if (state->remaining.fetch_sub(1, std::memory_order_acq_rel) == 1)
            {
                std::lock_guard<std::mutex> lock(state->mutex);
                state->condition.notify_all();
            }
        }, preferredNumaNode);
        if (!submitted)
        {
            state->remaining.fetch_sub(1, std::memory_order_acq_rel);
            return false;
        }
        return true;
    }

    void JobSystem::Wait(TaskGroup& group)
    {
        const auto state = group.state;
        std::unique_lock<std::mutex> lock(state->mutex);
        state->condition.wait(lock, [state]
        {
            return state->remaining.load(std::memory_order_acquire) == 0;
        });
        const std::exception_ptr exception = state->exception;
        state->exception = nullptr;
        lock.unlock();
        if (exception) std::rethrow_exception(exception);
    }

    void JobSystem::ParallelFor(size_t count, size_t minimumGrain, RangeTask task,
        int32_t preferredNumaNode)
    {
        if (count == 0 || !task) return;
        minimumGrain = std::max<size_t>(1, minimumGrain);
        if (!m_initialized || count <= minimumGrain || m_workers.size() <= 1)
        {
            task(0, count);
            return;
        }

        const size_t maximumChunks = std::max<size_t>(1, m_workers.size() * 2);
        const size_t requestedChunks = (count + minimumGrain - 1) / minimumGrain;
        const size_t chunkCount = std::min(maximumChunks, requestedChunks);
        const size_t chunkSize = (count + chunkCount - 1) / chunkCount;
        TaskGroup group;
        for (size_t begin = 0; begin < count; begin += chunkSize)
        {
            const size_t end = std::min(count, begin + chunkSize);
            if (!Submit(group, [task, begin, end] { task(begin, end); }, preferredNumaNode))
            {
                // Submission can fail only during shutdown. Complete this chunk
                // synchronously and still wait for already queued chunks.
                task(begin, end);
            }
        }
        Wait(group);
    }

    void JobSystem::WaitIdle()
    {
        if (m_pending.load(std::memory_order_acquire) == 0) return;
        std::unique_lock<std::mutex> lock(m_idleMutex);
        m_idleCondition.wait(lock, [this]
        {
            return m_pending.load(std::memory_order_acquire) == 0;
        });
    }

    bool JobSystem::TryPop(size_t queueIndex, Task& task)
    {
        Queue& queue = *m_queues[queueIndex];
        std::lock_guard<std::mutex> lock(queue.mutex);
        if (queue.tasks.empty()) return false;
        task = std::move(queue.tasks.front());
        queue.tasks.pop_front();
        return true;
    }

    bool JobSystem::TrySteal(size_t localQueue, Task& task)
    {
        for (size_t offset = 1; offset < m_queues.size(); ++offset)
        {
            const size_t index = (localQueue + offset) % m_queues.size();
            Queue& queue = *m_queues[index];
            std::lock_guard<std::mutex> lock(queue.mutex);
            if (queue.tasks.empty()) continue;
            task = std::move(queue.tasks.back());
            queue.tasks.pop_back();
            return true;
        }
        return false;
    }

    void JobSystem::WorkerLoop(size_t queueIndex, HAL::ProcessorLocation processor)
    {
        if (HAL::BindCurrentThreadToProcessor(processor))
            m_boundWorkers.fetch_add(1, std::memory_order_release);
        m_startedWorkers.fetch_add(1, std::memory_order_release);
        m_startCondition.notify_all();
        while (!m_stopping.load(std::memory_order_acquire))
        {
            Task task;
            if (!TryPop(queueIndex, task) && !TrySteal(queueIndex, task))
            {
                std::unique_lock<std::mutex> lock(m_wakeMutex);
                m_wakeCondition.wait(lock, [this]
                {
                    return m_stopping.load(std::memory_order_acquire) ||
                        m_pending.load(std::memory_order_acquire) != 0;
                });
                continue;
            }

            try { task(); }
            catch (...) { BLUE_LOG_ERROR("Jobs", "Unhandled exception in worker task"); }
            if (m_pending.fetch_sub(1, std::memory_order_acq_rel) == 1)
            {
                std::lock_guard<std::mutex> lock(m_idleMutex);
                m_idleCondition.notify_all();
            }
        }
    }
}
