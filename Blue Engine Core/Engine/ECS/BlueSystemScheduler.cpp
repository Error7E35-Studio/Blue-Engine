// Copyright (c) 2026 Error7E35 Studio
// See the repository LICENSE.txt for Blue Engine licensing terms.

#include "BlueSystemScheduler.h"

#include <algorithm>
#include <exception>
#include <mutex>
#include <stdexcept>

namespace Blue::ECS
{
    void SystemScheduler::Add(SystemDescriptor descriptor)
    {
        if (!descriptor.execute) throw std::invalid_argument("ECS system has no function");
        m_systems.push_back(std::move(descriptor));
        std::stable_sort(m_systems.begin(), m_systems.end(),
            [](const SystemDescriptor& left, const SystemDescriptor& right)
            {
                return left.phase < right.phase;
            });
    }

    void SystemScheduler::Clear() { m_systems.clear(); }

    void SystemScheduler::Run(Registry& world, Jobs::JobSystem& jobs,
        double deltaSeconds, uint64_t frameIndex)
    {
        SystemContext context{ world, deltaSeconds, frameIndex };
        std::vector<SystemDescriptor*> batch;
        SystemPhase currentPhase = SystemPhase::Platform;

        const auto flush = [&]
        {
            if (!batch.empty()) RunWorkerBatch(batch, context, jobs);
            batch.clear();
        };

        for (SystemDescriptor& system : m_systems)
        {
            if (system.phase != currentPhase)
            {
                flush();
                currentPhase = system.phase;
            }
            if (system.shouldRun && !system.shouldRun(context)) continue;
            if (system.domain == ExecutionDomain::MainThread || !jobs.IsInitialized())
            {
                flush();
                system.execute(context);
                continue;
            }

            bool conflict = false;
            for (const SystemDescriptor* queued : batch)
                conflict = conflict || Conflicts(*queued, system);
            if (conflict) flush();
            batch.push_back(&system);
        }
        flush();
    }

    bool SystemScheduler::Conflicts(const SystemDescriptor& left,
        const SystemDescriptor& right)
    {
        const auto overlaps = [](const auto& first, const auto& second)
        {
            for (const std::type_index& a : first)
                for (const std::type_index& b : second)
                    if (a == b) return true;
            return false;
        };
        return overlaps(left.writes, right.writes) ||
            overlaps(left.writes, right.reads) || overlaps(left.reads, right.writes);
    }

    void SystemScheduler::RunWorkerBatch(std::vector<SystemDescriptor*>& batch,
        SystemContext& context, Jobs::JobSystem& jobs)
    {
        std::mutex exceptionMutex;
        std::exception_ptr exception;
        for (SystemDescriptor* system : batch)
        {
            const bool submitted = jobs.Submit([system, &context, &exceptionMutex, &exception]
            {
                try { system->execute(context); }
                catch (...)
                {
                    std::lock_guard<std::mutex> lock(exceptionMutex);
                    if (!exception) exception = std::current_exception();
                }
            }, system->preferredNumaNode);
            if (!submitted)
                system->execute(context);
        }
        jobs.WaitIdle();
        if (exception) std::rethrow_exception(exception);
    }
}
