// Copyright (c) 2026 Error7E35 Studio
// See the repository LICENSE.txt for Blue Engine licensing terms.

#pragma once

#include "BlueECS.h"
#include "../Jobs/BlueJobSystem.h"

#include <cstdint>
#include <functional>
#include <string>
#include <typeindex>
#include <vector>

namespace Blue::ECS
{
    enum class SystemPhase : uint8_t
    {
        Platform = 0,
        Input,
        Simulation,
        Presentation
    };

    enum class ExecutionDomain : uint8_t
    {
        MainThread = 0,
        Worker
    };

    struct SystemContext
    {
        Registry& world;
        double deltaSeconds = 0.0;
        uint64_t frameIndex = 0;
    };

    struct SystemDescriptor
    {
        std::string name;
        SystemPhase phase = SystemPhase::Simulation;
        ExecutionDomain domain = ExecutionDomain::MainThread;
        int32_t preferredNumaNode = Jobs::JobSystem::AnyNumaNode;
        std::vector<std::type_index> reads;
        std::vector<std::type_index> writes;
        std::function<void(SystemContext&)> execute;
        std::function<bool(const SystemContext&)> shouldRun;
    };

    class SystemScheduler final
    {
    public:
        void Add(SystemDescriptor descriptor);
        void Clear();
        void Run(Registry& world, Jobs::JobSystem& jobs,
            double deltaSeconds, uint64_t frameIndex);
        size_t SystemCount() const noexcept { return m_systems.size(); }

        template <typename... Components>
        static std::vector<std::type_index> Components()
        {
            return { std::type_index(typeid(Components))... };
        }

    private:
        static bool Conflicts(const SystemDescriptor& left, const SystemDescriptor& right);
        static void RunWorkerBatch(std::vector<SystemDescriptor*>& batch,
            SystemContext& context, Jobs::JobSystem& jobs);

        std::vector<SystemDescriptor> m_systems;
    };
}
