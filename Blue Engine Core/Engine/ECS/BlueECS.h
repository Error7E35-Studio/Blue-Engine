// Copyright (c) 2026 Error7E35 Studio
// See the repository LICENSE.txt for Blue Engine licensing terms.

#pragma once

// Blue Engine ECS core / Blue Engine ECS 核心
//
// Sparse-set component storage keeps each component type densely packed while
// generation-checked entity IDs reject stale handles. The registry owns no
// platform or renderer state and can therefore be reused by tools and servers.

#include <cstdint>
#include <deque>
#include <functional>
#include <limits>
#include <memory>
#include <stdexcept>
#include <typeindex>
#include <type_traits>
#include <unordered_map>
#include <utility>
#include <vector>

namespace Blue::ECS
{
    struct Entity
    {
        static constexpr uint32_t InvalidIndex = std::numeric_limits<uint32_t>::max();

        uint32_t index = InvalidIndex;
        uint32_t generation = 0;

        explicit operator bool() const noexcept { return index != InvalidIndex; }
        friend bool operator==(Entity left, Entity right) noexcept
        {
            return left.index == right.index && left.generation == right.generation;
        }
        friend bool operator!=(Entity left, Entity right) noexcept { return !(left == right); }
    };

    class Registry final
    {
        class IComponentPool
        {
        public:
            virtual ~IComponentPool() = default;
            virtual void Remove(uint32_t entityIndex) = 0;
            virtual bool Contains(uint32_t entityIndex) const = 0;
            virtual void Clear() = 0;
        };

        template <typename Component>
        class ComponentPool final : public IComponentPool
        {
        public:
            template <typename... Args>
            Component& Emplace(uint32_t entityIndex, Args&&... args)
            {
                EnsureSparse(entityIndex);
                const uint32_t sparseValue = m_sparse[entityIndex];
                if (sparseValue != 0)
                {
                    Component& existing = m_dense[sparseValue - 1];
                    existing = Component(std::forward<Args>(args)...);
                    return existing;
                }

                const uint32_t denseIndex = static_cast<uint32_t>(m_dense.size());
                // 实体索引数组先扩容；dense 改用 deque，追加不会搬移已有组件。
                // Reserve the index array; deque growth never relocates live components.
                const size_t required = m_dense.size() + 1;

                if (m_entities.capacity() < required)
                {
                    const size_t current = m_entities.capacity();

                    const size_t grown =
                        current != 0 &&
                        current <= (std::numeric_limits<size_t>::max)() / 2
                        ? current * 2
                        : required;

                    m_entities.reserve(grown > required ? grown : required);
                }
                m_dense.emplace_back(std::forward<Args>(args)...);
                m_entities.push_back(entityIndex);
                m_sparse[entityIndex] = denseIndex + 1;
                return m_dense.back();
            }

            Component* TryGet(uint32_t entityIndex)
            {
                if (!Contains(entityIndex)) return nullptr;
                return &m_dense[m_sparse[entityIndex] - 1];
            }

            const Component* TryGet(uint32_t entityIndex) const
            {
                if (!Contains(entityIndex)) return nullptr;
                return &m_dense[m_sparse[entityIndex] - 1];
            }

            bool Contains(uint32_t entityIndex) const override
            {
                return entityIndex < m_sparse.size() && m_sparse[entityIndex] != 0;
            }

            void Remove(uint32_t entityIndex) override
            {
                if (!Contains(entityIndex)) return;

                const uint32_t denseIndex = m_sparse[entityIndex] - 1;
                const uint32_t lastIndex = static_cast<uint32_t>(m_dense.size() - 1);
                if (denseIndex != lastIndex)
                {
                    m_dense[denseIndex] = std::move(m_dense[lastIndex]);
                    const uint32_t movedEntity = m_entities[lastIndex];
                    m_entities[denseIndex] = movedEntity;
                    m_sparse[movedEntity] = denseIndex + 1;
                }
                m_dense.pop_back();
                m_entities.pop_back();
                m_sparse[entityIndex] = 0;
            }

            void Clear() override
            {
                m_dense.clear();
                m_entities.clear();
                m_sparse.clear();
            }

            const std::vector<uint32_t>& Entities() const noexcept { return m_entities; }

        private:
            void EnsureSparse(uint32_t entityIndex)
            {
                if (entityIndex >= m_sparse.size()) m_sparse.resize(entityIndex + 1, 0);
            }

            // deque：容量增长不搬移元素，回调持有的组件引用在追加时仍然有效。
            // deque: growth does not relocate elements, so live component references survive appends.
            std::deque<Component> m_dense;
            std::vector<uint32_t> m_entities;
            std::vector<uint32_t> m_sparse; // dense index + 1; zero means absent
        };

        struct EntitySlot
        {
            uint32_t generation = 1;
            bool alive = false;
        };

    public:
        Entity Create()
        {
            uint32_t index = Entity::InvalidIndex;

            if (!m_free.empty())
            {
                index = m_free.back();
                m_free.pop_back();
            }
            else
            {
                if (m_entities.size() >=
                    static_cast<size_t>(Entity::InvalidIndex))
                {
                    throw std::length_error("ECS entity capacity exceeded");
                }

                const size_t required = m_entities.size() + 1;

                // 预留回收空间，避免 Destroy 时因空闲表扩容失败。
                // Reserve recycling capacity before publishing a new entity.
                if (m_free.capacity() < required)
                {
                    const size_t previous = m_free.capacity();

                    const size_t next =
                        previous != 0 &&
                        previous <=
                        (std::numeric_limits<size_t>::max)() / 2
                        ? previous * 2
                        : required;

                    m_free.reserve(next > required ? next : required);
                }

                index = static_cast<uint32_t>(m_entities.size());
                m_entities.push_back({});
            }

            m_entities[index].alive = true;
            ++m_aliveCount;

            return { index, m_entities[index].generation };
        }

        bool IsAlive(Entity entity) const noexcept
        {
            return entity.index < m_entities.size() && m_entities[entity.index].alive &&
                m_entities[entity.index].generation == entity.generation;
        }

        bool Destroy(Entity entity)
        {
            if (!IsAlive(entity)) return false;
            EntitySlot& slot = m_entities[entity.index];
            slot.alive = false;
            ++slot.generation;
            if (slot.generation == 0) slot.generation = 1;
            --m_aliveCount;
            // 迭代期间延迟回收，避免 swap-remove 把回调正在使用的组件搬走。
            // Defer recycling during iteration so swap-remove cannot move a live reference.
            if (m_iterationDepth != 0)
                m_pendingDestroy.push_back(entity.index);
            else
                Recycle(entity.index);
            return true;
        }

        void Clear()
        {
            m_pendingDestroy.clear();
            m_pendingRemove.clear();
            m_pools.clear();
            m_free.clear();
            // Retain generations so handles from before Clear cannot revive.
            for (uint32_t index = 0; index < m_entities.size(); ++index)
            {
                auto& slot = m_entities[index];
                if (slot.alive && ++slot.generation == 0) slot.generation = 1;
                slot.alive = false;
                m_free.push_back(index);
            }
            m_aliveCount = 0;
        }

        size_t EntityCount() const noexcept { return m_aliveCount; }

        template <typename Component, typename... Args>
        Component& Emplace(Entity entity, Args&&... args)
        {
            if (!IsAlive(entity)) throw std::invalid_argument("ECS entity is not alive");
            return Pool<Component>().Emplace(entity.index, std::forward<Args>(args)...);
        }

        template <typename Component>
        Component* TryGet(Entity entity)
        {
            if (!IsAlive(entity)) return nullptr;
            auto* pool = FindPool<Component>();
            return pool ? pool->TryGet(entity.index) : nullptr;
        }

        template <typename Component>
        const Component* TryGet(Entity entity) const
        {
            if (!IsAlive(entity)) return nullptr;
            const auto* pool = FindPool<Component>();
            return pool ? pool->TryGet(entity.index) : nullptr;
        }

        template <typename Component>
        Component& Get(Entity entity)
        {
            Component* component = TryGet<Component>(entity);
            if (!component) throw std::out_of_range("ECS component is absent");
            return *component;
        }

        template <typename Component>
        const Component& Get(Entity entity) const
        {
            const Component* component = TryGet<Component>(entity);
            if (!component) throw std::out_of_range("ECS component is absent");
            return *component;
        }

        template <typename Component>
        bool Has(Entity entity) const
        {
            return TryGet<Component>(entity) != nullptr;
        }

        template <typename Component>
        void Remove(Entity entity)
        {
            if (!IsAlive(entity)) return;
            // 迭代期间延迟移除：swap-remove 会让回调手里的组件引用改指向别的实体。
            // Defer removal during iteration; swap-remove would repoint live references.
            if (m_iterationDepth != 0)
            {
                const uint32_t index = entity.index;
                m_pendingRemove.emplace_back([this, index] {
                    if (auto* pool = FindPool<Component>()) pool->Remove(index);
                });
                return;
            }
            if (auto* pool = FindPool<Component>()) pool->Remove(entity.index);
        }

        template <typename First, typename... Rest, typename Function>
        void Each(Function&& function)
        {
            auto* pool = FindPool<First>();
            if (!pool) return;
            std::vector<Entity> entities;
            for (uint32_t index : pool->Entities())
                entities.push_back({ index, m_entities[index].generation });
            // 迭代作用域：期间的 Destroy/Remove 全部延迟到退出时统一回收。
            // Iteration scope: Destroy/Remove are queued and applied once it unwinds.
            struct IterationScope
            {
                Registry& owner;
                explicit IterationScope(Registry& value) : owner(value)
                {
                    ++owner.m_iterationDepth;
                }
                ~IterationScope()
                {
                    if (--owner.m_iterationDepth == 0)
                    {
                        try { owner.FlushPending(); }
                        catch (...) { /* 回收失败不得从析构抛出；下一次 Flush 会重试。 */ }
                    }
                }
            } scope(*this);
            for (Entity entity : entities)
            {
                if (!IsAlive(entity)) continue;
                if constexpr (sizeof...(Rest) > 0)
                {
                    if (!((TryGet<Rest>(entity) != nullptr) && ...)) continue;
                }
                First* first = TryGet<First>(entity);
                if (!first) continue;
                function(entity, *first, (*TryGet<Rest>(entity))...);
            }
        }

        template <typename Component>
        size_t ComponentCount() const
        {
            const auto* pool = FindPool<Component>();
            return pool ? pool->Entities().size() : 0;
        }

    private:
        // 组件回收与空闲表入列必须成对：索引一旦可复用，旧组件就不能再残留。
        // Component removal and free-list insertion are paired; an index must never be
        // reusable while stale components still point at it.
        void Recycle(uint32_t index)
        {
            for (auto& entry : m_pools) entry.second->Remove(index);
            m_free.push_back(index);
        }

        void FlushPending()
        {
            if (m_iterationDepth != 0) return;
            // 逐条出队：某一条回收抛异常时保留剩余项，下一次 Flush 仍可继续。
            // Pop per entry so a throwing recycle keeps the remaining queue for the next flush.
            while (!m_pendingDestroy.empty())
            {
                const uint32_t index = m_pendingDestroy.back();
                Recycle(index);
                m_pendingDestroy.pop_back();
            }
            while (!m_pendingRemove.empty())
            {
                std::function<void()> remove = std::move(m_pendingRemove.back());
                m_pendingRemove.pop_back();
                remove();
            }
        }

        template <typename Component>
        ComponentPool<Component>& Pool()
        {
            const std::type_index key(typeid(Component));
            auto found = m_pools.find(key);
            if (found == m_pools.end())
            {
                auto pool = std::make_unique<ComponentPool<Component>>();
                auto* result = pool.get();
                m_pools.emplace(key, std::move(pool));
                return *result;
            }
            return *static_cast<ComponentPool<Component>*>(found->second.get());
        }

        template <typename Component>
        ComponentPool<Component>* FindPool()
        {
            const auto found = m_pools.find(std::type_index(typeid(Component)));
            return found == m_pools.end()
                ? nullptr : static_cast<ComponentPool<Component>*>(found->second.get());
        }

        template <typename Component>
        const ComponentPool<Component>* FindPool() const
        {
            const auto found = m_pools.find(std::type_index(typeid(Component)));
            return found == m_pools.end()
                ? nullptr : static_cast<const ComponentPool<Component>*>(found->second.get());
        }

        std::vector<EntitySlot> m_entities;
        std::vector<uint32_t> m_free;
        std::unordered_map<std::type_index, std::unique_ptr<IComponentPool>> m_pools;
        size_t m_aliveCount = 0;
        uint32_t m_iterationDepth = 0;
        std::vector<uint32_t> m_pendingDestroy;
        std::vector<std::function<void()>> m_pendingRemove;
    };
}
