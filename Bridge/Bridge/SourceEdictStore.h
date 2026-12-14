// Copyright (c) 2026 Error7E35 Studio (Blue Engine contributions).
// See the repository LICENSE.txt for Blue Engine licensing terms.

#pragma once

// 本文件只供 Bridge 的 Source 适配代码使用。
// Include this only from Bridge's Source adapter translation units.
#include <cstdint>
#include <cmath>
#include <memory>
#include <limits>

#include "edict.h"
#include "BlueEntityBinding.h"

namespace BlueSource
{
    // Source edict 地址在整个关卡期间保持稳定。
    // Edict addresses remain stable throughout the level.
    class EdictStore final
    {
    public:
        EdictStore() = default;

        EdictStore(const EdictStore&) = delete;
        EdictStore& operator=(const EdictStore&) = delete;

        // 必须在创建地图实体之前调用。
        // Call before creating map entities.
        bool Initialize(int capacity, int maxClients)
        {
            if (m_edicts)
                return false;

            if (capacity < 2 ||
                capacity > MAX_EDICTS ||
                maxClients < 1 ||
                maxClients >= capacity)
            {
                return false;
            }

            try
            {
                // 使用 SDK 原始类型，避免自行猜测对象布局。
                // Use the SDK types instead of guessing their layouts.
                auto edicts =
                    std::make_unique<edict_t[]>(capacity);

                auto accessors =
                    std::make_unique<IChangeInfoAccessor[]>(capacity);

                auto retired =
                    std::make_unique<unsigned char[]>(capacity);

                auto releaseTimes =
                    std::make_unique<double[]>(capacity);

                auto blueHandles =
                    std::make_unique<BlueEntityHandle[]>(capacity);

                auto changes =
                    std::make_unique<CSharedEdictChangeInfo>();

                changes->m_nChangeInfos = 0;
                changes->m_iSerialNumber = 1;

                for (int i = 0; i < capacity; ++i)
                {
                    edict_t& edict = edicts[i];

                    edict.SetEdict(nullptr, false);
                    edict.m_pNetworkable = nullptr;
                    edict.m_fStateFlags = FL_EDICT_FREE;
                    edict.m_EdictIndex = static_cast<short>(i);
                    edict.m_NetworkSerialNumber = 0;
                    edict.freetime = 0.0f;

                    accessors[i].SetChangeInfo(0);
                    accessors[i].SetChangeInfoSerialNumber(0);
                }

                m_capacity = capacity;
                m_maxClients = maxClients;

                m_edicts = std::move(edicts);
                m_accessors = std::move(accessors);
                m_retired = std::move(retired);
                m_releaseTimes = std::move(releaseTimes);
                m_blueHandles = std::move(blueHandles);
                m_resetInProgress = false;
                m_changes = std::move(changes);

                // worldspawn 槽位也对应一个真实的 Core 实体。
                // Worldspawn also receives a real Core entity.
                if (!Activate(0))
                {
                    Reset();
                    return false;
                }

                return true;
            }
            catch (...)
            {
                return false;
            }
        }

        // 返回借用句柄；使用者仍需通过 Core API 检查其有效性。
        // Return a borrowed handle; validate it through the Core API before use.
        BlueEntityHandle BlueHandleOf(const edict_t* edict) const noexcept
        {
            if (m_resetInProgress || !m_blueHandles)
                return 0;

            const int index = IndexOf(edict);

            if (index < 0 || m_edicts[index].IsFree())
                return 0;

            return m_blueHandles[index];
        }

        // 调用前必须先销毁所有游戏实体，并停止游戏线程。
        // Destroy game entities and stop game threads before resetting.
        bool Reset()
        {
            if (!m_edicts)
                return true;

            // 先检查全部游戏对象，避免清理到一半才发现尚未解绑。
            // Validate detachment before destroying any Core entities.
            for (int i = 0; i < m_capacity; ++i)
            {
                if (m_edicts[i].GetUnknown() ||
                    m_edicts[i].m_pNetworkable)
                {
                    return false;
                }
            }

            m_resetInProgress = true;

            // 若某次销毁失败，保留存储，允许宿主处理原因后重试 Reset。
            // Retain storage on failure so the host can retry teardown.
            for (int i = 0; i < m_capacity; ++i)
            {
                if (!m_blueHandles || m_blueHandles[i] == 0)
                    continue;

                const BlueEntityResult result =
                    BlueEntityBinding::Get().Destroy(m_blueHandles[i]);

                // An entity that is already gone counts as destroyed; a retry must
                // not stall forever on the same handle.
                if (result != BlueEntityResult::Ok &&
                    result != BlueEntityResult::InvalidHandle)
                {
                    BlueTier0Binding::Get().WriteText(
                        BlueTier0LogLevel::Error,
                        "EdictStore",
                        "Core entity teardown failed; "
                        "edict storage retained and allocation disabled.");

                    // Leave the store retryable: the host may call Reset again.
                    m_resetInProgress = false;
                    return false;
                }

                m_blueHandles[i] = 0;

                if (!m_edicts[i].IsFree())
                {
                    m_edicts[i].SetFree();
                    --m_used;
                }
            }

            m_changes.reset();
            m_releaseTimes.reset();
            m_retired.reset();
            m_accessors.reset();
            m_blueHandles.reset();
            m_edicts.reset();

            m_capacity = 0;
            m_maxClients = 0;
            m_used = 0;
            m_immediateReuse = false;
            m_resetInProgress = false;

            return true;
        }

        edict_t* Data() noexcept
        {
            return m_edicts.get();
        }

        int Capacity() const noexcept
        {
            return m_capacity;
        }

        int Count() const noexcept
        {
            return m_used;
        }

        int MaxClients() const noexcept
        {
            return m_maxClients;
        }

        // 不对无关指针做 C++ 指针相减，先按整数地址验证归属。
        // Validate ownership before deriving an index.
        int IndexOf(const edict_t* edict) const noexcept
        {
            if (!m_edicts || !edict)
                return -1;

            const uintptr_t begin =
                reinterpret_cast<uintptr_t>(m_edicts.get());

            const uintptr_t address =
                reinterpret_cast<uintptr_t>(edict);

            if (address < begin)
                return -1;

            const uintptr_t offset = address - begin;
            const uintptr_t bytes =
                static_cast<uintptr_t>(m_capacity) * sizeof(edict_t);

            if (offset >= bytes || offset % sizeof(edict_t) != 0)
                return -1;

            return static_cast<int>(offset / sizeof(edict_t));
        }

        edict_t* At(int index) noexcept
        {
            if (!m_edicts || index < 0 || index >= m_capacity)
                return nullptr;

            return &m_edicts[index];
        }

        const edict_t* At(int index) const noexcept
        {
            if (!m_edicts || index < 0 || index >= m_capacity)
                return nullptr;

            return &m_edicts[index];
        }

        edict_t* Create(int forcedIndex, double serverTime)
        {
            if (m_resetInProgress ||
                !m_edicts ||
                !m_blueHandles ||
                !std::isfinite(serverTime) ||
                serverTime < 0.0)
            {
                return nullptr;
            }

            if (forcedIndex != -1)
            {
                // worldspawn 已经占用，不能重复创建。
                // Worldspawn is already allocated.
                if (forcedIndex <= 0 || forcedIndex >= m_capacity)
                    return nullptr;

                if (!Available(forcedIndex, serverTime))
                    return nullptr;

                return Activate(forcedIndex);
            }

            // 1..maxClients 留给玩家；普通实体从后面分配。
            // Reserve player slots; allocate ordinary entities afterward.
            for (int i = m_maxClients + 1; i < m_capacity; ++i)
            {
                if (Available(i, serverTime))
                    return Activate(i);
            }

            return nullptr;
        }

        bool Remove(edict_t* edict, double serverTime)
        {
            const int index = IndexOf(edict);

            if (m_resetInProgress ||
                !m_blueHandles ||
                index < 0 ||
                !std::isfinite(serverTime) ||
                serverTime < 0.0 ||
                edict->IsFree())
            {
                return false;
            }

            // 游戏对象必须先完成自己的销毁和解绑。
            // Source DetachEdict clears GetUnknown first; m_pNetworkable is a stale borrowed pointer until this slot is freed.
            if (edict->GetUnknown())
                return false;

            const BlueEntityHandle handle = m_blueHandles[index];

            if (handle == 0)
                return false;

            const BlueEntityResult result =
                BlueEntityBinding::Get().Destroy(handle);

            // Already-gone entities count as destroyed; keep the Source slot cleanup.
            if (result != BlueEntityResult::Ok &&
                result != BlueEntityResult::InvalidHandle)
            {
                BlueTier0Binding::Get().WriteText(
                    BlueTier0LogLevel::Error,
                    "EdictStore",
                    "Engine Core rejected destruction of a mapped entity.");

                // Core 未确认销毁，不释放 Source 槽位。
                // Keep the Source slot if Core destruction failed.
                return false;
            }

            m_blueHandles[index] = 0;

            edict->SetEdict(nullptr, false);
            edict->m_pNetworkable = nullptr;
            edict->m_fStateFlags = FL_EDICT_FREE;
            edict->freetime = static_cast<float>(serverTime);

            m_accessors[index].SetChangeInfo(0);
            m_accessors[index].SetChangeInfoSerialNumber(0);

            m_retired[index] = 1;
            m_releaseTimes[index] = serverTime;

            --m_used;
            return true;
        }

        IChangeInfoAccessor* ChangeAccessor(
            const edict_t* edict) noexcept
        {
            const int index = IndexOf(edict);

            if (index < 0)
                return nullptr;

            return &m_accessors[index];
        }

        CSharedEdictChangeInfo* SharedChanges() noexcept
        {
            return m_changes.get();
        }

        // 必须在上一帧的变更数据消费完毕后调用。
        // Call after the previous frame's change data has been consumed.
        void BeginChangeFrame()
        {
            if (!m_changes)
                return;

            // 每帧使旧访问器失效，避免序列号回绕匹配旧记录。
            // Invalidate accessors to prevent stale matches after wrapping.
            for (int i = 0; i < m_capacity; ++i)
            {
                m_accessors[i].SetChangeInfo(0);
                m_accessors[i].SetChangeInfoSerialNumber(0);

                m_edicts[i].m_fStateFlags &=
                    ~(FL_EDICT_CHANGED | FL_FULL_EDICT_CHANGED);
            }

            unsigned short next = static_cast<unsigned short>(
                m_changes->m_iSerialNumber + 1u);

            if (next == 0)
                next = 1;

            m_changes->m_iSerialNumber = next;
            m_changes->m_nChangeInfos = 0;
        }

        // 只有确认旧网络引用不再有效时，才允许立即复用。
        // Enable only after old network references are no longer relevant.
        void AllowImmediateReuse() noexcept
        {
            m_immediateReuse = true;
        }

    private:
        bool Available(int index, double serverTime) const noexcept
        {
            if (!m_edicts[index].IsFree())
                return false;

            if (!m_retired[index] || m_immediateReuse)
                return true;

            // 暂用 0.5 秒复用隔离；后续还需接入快照确认机制。
            // A temporary reuse delay; snapshot acknowledgements come later.
            return serverTime >= m_releaseTimes[index] + 0.5;
        }

        std::unique_ptr<BlueEntityHandle[]> m_blueHandles;

        // 清理过程中禁止继续分配实体。
        // Prevent allocation while teardown is in progress.
        bool m_resetInProgress = false;

        edict_t* Activate(int index)
        {
            if (m_resetInProgress ||
                !m_edicts ||
                !m_blueHandles ||
                index < 0 ||
                index >= m_capacity ||
                !m_edicts[index].IsFree() ||
                m_blueHandles[index] != 0)
            {
                return nullptr;
            }

            BlueEntityHandle handle = 0;

            const BlueEntityResult result =
                BlueEntityBinding::Get().Create(&handle);

            if (result != BlueEntityResult::Ok || handle == 0)
            {
                BlueTier0Binding::Get().WriteText(
                    BlueTier0LogLevel::Error,
                    "EdictStore",
                    "Engine Core could not create the mapped ECS entity.");

                return nullptr;
            }

            // Core 创建成功后，剩余操作不再分配内存。
            // After Core creation, publishing the slot does not allocate memory.
            edict_t& edict = m_edicts[index];

            const unsigned short previous =
                static_cast<unsigned short>(
                    edict.m_NetworkSerialNumber);

            unsigned short serial = static_cast<unsigned short>(
                (previous + 1u) & 0x7FFFu);

            if (serial == 0)
                serial = 1;

            edict.SetEdict(nullptr, false);
            edict.m_pNetworkable = nullptr;
            edict.m_fStateFlags = 0;
            edict.m_EdictIndex = static_cast<short>(index);
            edict.m_NetworkSerialNumber = static_cast<short>(serial);
            edict.freetime = 0.0f;

            m_accessors[index].SetChangeInfo(0);
            m_accessors[index].SetChangeInfoSerialNumber(0);

            m_blueHandles[index] = handle;
            ++m_used;

            return &edict;
        }

        std::unique_ptr<edict_t[]> m_edicts;
        std::unique_ptr<IChangeInfoAccessor[]> m_accessors;
        std::unique_ptr<unsigned char[]> m_retired;
        std::unique_ptr<double[]> m_releaseTimes;
        std::unique_ptr<CSharedEdictChangeInfo> m_changes;

        int m_capacity = 0;
        int m_maxClients = 0;
        int m_used = 0;

        bool m_immediateReuse = false;
    };
}