// Copyright (c) 2026 Error7E35 Studio (Blue Engine contributions).
// See the repository LICENSE.txt for Blue Engine licensing terms.

#pragma once

// 只供 Bridge 内部使用。
// Bridge-internal Source adapter.
#include <cmath>
#include <cstdint>
#include <cstring>
#include <limits>
#include <string>
#include <unordered_map>
#include <vector>
#include <memory>

#include "BlueTier0Binding.h"
#include "BlueMemoryAPI.h"

#include "eiface.h"
#include "SourceEdictStore.h"
#include "SourceServerClientQueries.h"
#include "SourceServerMapState.h"
#include "SourceServerVisibility.h"
#include "SourceServerCommandQueue.h" 
#include "SourceServerResourceCache.h"
#include "SourceSentenceCatalog.h"
#include "SourceModelPrecache.h"
#include "SourceServerFileIO.h"
#include "SourceScreenNotice.h"
#include "SourceSimulationClock.h"
#include "SourceTitles.h"
#include "SourceServerMessages.h"
#include "SourceServerTransmission.h"
#include "SourceServerCommandContext.h"
#include "SourceEntityTransformSync.h"
#include "BlueSourceEntityPose.h"
#include <cstdio>

#include "BlueEntitySpatialBoundsBinding.h"
#include "engine/ICollideable.h"
#include "iserverunknown.h"

// 实现在 SourceServerStringTables.cpp。
// Implemented by the concrete server string-table provider.
bool BlueBridge_LockServerStringTables(bool locked);
ISpatialPartition* BlueBridge_CreateSpatialPartition(const Vector& mins, const Vector& maxs);
void BlueBridge_DestroySpatialPartition(ISpatialPartition* partition);

bool __cdecl BlueBridge_ExecuteServerConsoleCommand(
    void* context,
    const char* command);

namespace BlueSource
{
    namespace ServerMemory
    {
        inline const BlueMemoryAPI& Get()
        {
            static const BlueMemoryAPI* api = []()
                -> const BlueMemoryAPI*
                {
                    HMODULE module = nullptr;

                    if (!GetModuleHandleExW(
                        0, L"tier0.dll", &module))
                    {
                        BlueTier0Binding::Fail(
                            "Server memory: Blue tier0.dll is not loaded.");
                    }

                    const auto query =
                        reinterpret_cast<BlueMemoryGetAPIFn>(
                            GetProcAddress(module, "BlueMemory_GetAPI"));

                    if (!query)
                    {
                        FreeLibrary(module);
                        BlueTier0Binding::Fail(
                            "Server memory: BlueMemory_GetAPI is missing.");
                    }

                    const BlueMemoryAPI* result = query(
                        1u,
                        static_cast<uint32_t>(sizeof(BlueMemoryAPI)));

                    if (!result ||
                        result->version != 1u ||
                        result->size != sizeof(BlueMemoryAPI) ||
                        !result->Allocate ||
                        !result->Release)
                    {
                        FreeLibrary(module);
                        BlueTier0Binding::Fail(
                            "Server memory: incompatible Blue memory API.");
                    }

                    // 保留模块引用，保证函数表生命期。
                    // Retain the module for the API table lifetime.
                    return result;
                }();

            return *api;
        }

        inline void* AllocateZeroed(size_t bytes)
        {
            void* memory = Get().Allocate(
                static_cast<uint64_t>(bytes));

            if (memory && bytes != 0)
                std::memset(memory, 0, bytes);

            return memory;
        }

        inline void Release(void* memory)
        {
            if (!memory)
                return;

            if (Get().Release(memory) == 0)
            {
                BlueTier0Binding::Fail(
                    "Server memory: invalid or foreign allocation.");
            }
        }
    }

    // 完整服务端适配器的基础部分。
    // Remaining IVEngineServer methods stay abstract.
    class EngineServerBase : public IVEngineServer
    {
    public:
        struct EntitySyncReport
        {
            uint32_t scanned = 0;
            uint32_t skipped = 0;
            uint32_t synchronized = 0;
            uint32_t failed = 0;

            int firstFailedIndex = -1;
            BlueEntityResult firstError = BlueEntityResult::Ok;
        };

        EngineServerBase() = default;

        EngineServerBase(const EngineServerBase&) = delete;
        EngineServerBase& operator=(const EngineServerBase&) = delete;

        // gameDirectory 必须是宿主已经发现的游戏目录 UTF-8 路径。
        // globals 在本对象使用期间必须一直有效。
        // Pass the discovered UTF-8 game directory and persistent globals.
        bool Configure(
            CGlobalVars* globals,
            const char* gameDirectory,
            int entityCapacity,
            int maxClients,
            int appId,
            bool dedicated)
        {
            if (m_globals ||
                !globals ||
                !gameDirectory ||
                !*gameDirectory ||
                appId < 0)
            {
                return false;
            }

            // 先完成可能抛异常的字符串分配。
            // Complete string allocation before creating the entity store.
            std::string directory;

            try
            {
                directory = gameDirectory;
            }
            catch (...)
            {
                return false;
            }

            if (!m_entities.Initialize(entityCapacity, maxClients))
                return false;

            m_gameDirectory.swap(directory);
            m_globals = globals;
            m_ownerThread = BlueTier0Binding::Get().ThreadId();
            m_appId = appId;
            m_dedicated = dedicated;

            m_globals->maxClients = maxClients;
            m_globals->maxEntities = entityCapacity;

            return true;
        }

        SentenceCatalog* Sentences() noexcept { return m_sentences.get(); }

        bool BindCommandExecutor(
            ServerCommandQueue::ExecuteFn execute,
            void* context)
        {
            return m_commands.Bind(execute, context);
        }

        // 从文本中解析一个令牌，返回下次解析的位置。
        // 输入必须是有效的 NUL 结尾文本。
        // Parse one token from valid NUL-terminated text.
        const char* ParseFile(
            const char* data,
            char* token,
            int capacity) override
        {
            if (!token || capacity <= 0)
                return nullptr;

            token[0] = '\0';

            if (!data)
                return nullptr;

            const char* cursor = data;

            // 跳过空白和行注释。
            // Skip whitespace and line comments.
            for (;;)
            {
                while (*cursor &&
                    static_cast<unsigned char>(*cursor) <= ' ')
                {
                    ++cursor;
                }

                if (!*cursor)
                    return nullptr;

                if (cursor[0] == '/' && cursor[1] == '/')
                {
                    cursor += 2;

                    while (*cursor &&
                        *cursor != '\n' &&
                        *cursor != '\r')
                    {
                        ++cursor;
                    }

                    continue;
                }

                break;
            }

            auto isBreak = [](char ch) -> bool
                {
                    return ch == '{' ||
                        ch == '}' ||
                        ch == '(' ||
                        ch == ')' ||
                        ch == '\'' ||
                        ch == ':';
                };

            size_t written = 0;
            bool overflow = false;

            auto append = [&](char ch)
                {
                    if (written < static_cast<size_t>(capacity - 1))
                    {
                        token[written++] = ch;
                    }
                    else
                    {
                        overflow = true;
                    }
                };

            if (*cursor == '"')
            {
                ++cursor;

                while (*cursor && *cursor != '"')
                    append(*cursor++);

                if (*cursor != '"')
                {
                    token[0] = '\0';

                    BlueTier0Binding::Get().WriteText(
                        BlueTier0LogLevel::Warning,
                        "ParseFile",
                        "Unterminated quoted token.");

                    return nullptr;
                }

                ++cursor;
            }
            else if (isBreak(*cursor))
            {
                append(*cursor++);
            }
            else
            {
                while (*cursor &&
                    static_cast<unsigned char>(*cursor) > ' ' &&
                    !isBreak(*cursor))
                {
                    append(*cursor++);
                }
            }

            if (overflow)
            {
                // 不返回截断令牌，防止调用方把截断路径当成有效资源。
                // Reject truncated tokens instead of accepting partial paths.
                token[0] = '\0';

                BlueTier0Binding::Get().WriteText(
                    BlueTier0LogLevel::Warning,
                    "ParseFile",
                    "Token exceeds the supplied output buffer.");

                return nullptr;
            }

            token[written] = '\0';
            return cursor;
        }

        void ServerCommand(const char* text) override
        {
            if (!m_commands.Append(text))
            {
                BlueTier0Binding::Get().WriteText(
                    BlueTier0LogLevel::Error,
                    "EngineServer",
                    "Unable to append server command text.");
            }
        }

        void InsertServerCommand(const char* text) override
        {
            if (!m_commands.Insert(text))
            {
                BlueTier0Binding::Get().WriteText(
                    BlueTier0LogLevel::Error,
                    "EngineServer",
                    "Unable to insert server command text.");
            }
        }

        void ServerExecute() override
        {
            m_commands.Execute();
        }


        BlueEntityResult SyncEntitySpatialBounds(const edict_t* edict)
        {
            if (!m_globals)
                return BlueEntityResult::NotReady;

            // 边界读取不依赖可选的姿态导出函数。
            // Bounds do not depend on the optional pose-reader export.
            if (BlueTier0Binding::Get().ThreadId() != m_ownerThread)
                return BlueEntityResult::WrongThread;

            const int index = m_entities.IndexOf(edict);
            edict_t* owned = m_entities.At(index);

            if (!owned || owned->IsFree())
                return BlueEntityResult::InvalidHandle;

            const BlueEntityHandle handle = m_entities.BlueHandleOf(owned);
            const int serial = owned->m_NetworkSerialNumber;
            IServerUnknown* unknown = owned->GetUnknown();

            if (handle == 0)
                return BlueEntityResult::InvalidHandle;

            const auto sameIdentity = [&]() -> bool
                {
                    edict_t* current = m_entities.At(index);
                    return current == owned &&
                        !current->IsFree() &&
                        current->m_NetworkSerialNumber == serial &&
                        current->GetUnknown() == unknown &&
                        m_entities.BlueHandleOf(current) == handle;
                };

            if (!unknown)
                return BlueEntitySpatialBoundsBinding::Get().ClearWorld(handle);

            ICollideable* collideable = unknown->GetCollideable();

            if (!sameIdentity())
                return BlueEntityResult::InvalidHandle;

            if (!collideable)
                return BlueEntitySpatialBoundsBinding::Get().ClearWorld(handle);

            Vector sourceMins;
            Vector sourceMaxs;
            collideable->WorldSpaceSurroundingBounds(&sourceMins, &sourceMaxs);

            if (!sameIdentity())
                return BlueEntityResult::InvalidHandle;

            for (int axis = 0; axis < 3; ++axis)
            {
                if (!std::isfinite(sourceMins[axis]) ||
                    !std::isfinite(sourceMaxs[axis]) ||
                    sourceMins[axis] > sourceMaxs[axis])
                {
                    BlueEntitySpatialBoundsBinding::Get().ClearWorld(handle);
                    return BlueEntityResult::InvalidArgument;
                }
            }

            BlueEntityBounds bounds{};
            bounds.size = static_cast<uint32_t>(sizeof(bounds));
            bounds.mins[0] = sourceMins.x;
            bounds.mins[1] = -sourceMaxs.y;
            bounds.mins[2] = sourceMins.z;
            bounds.maxs[0] = sourceMaxs.x;
            bounds.maxs[1] = -sourceMins.y;
            bounds.maxs[2] = sourceMaxs.z;

            return BlueEntitySpatialBoundsBinding::Get().SetWorld(handle, &bounds);
        }

        // 必须在 LevelInit/ServerActivate 成功后，
        // 于服务端 GameFrame 完成后调用。
        // Call after successful level activation and after server GameFrame.
        BlueEntityResult SyncAllEntityWorldTransforms(
            EntitySyncReport* output)
        {
            if (!output)
                return BlueEntityResult::InvalidArgument;

            *output = {};

            if (!m_readServerPose)
                return BlueEntityResult::NotReady;

            if (BlueTier0Binding::Get().ThreadId() != m_poseReaderThread)
                return BlueEntityResult::WrongThread;

            EntitySyncReport report{};

            for (int index = 0; index < m_entities.Capacity(); ++index)
            {
                ++report.scanned;

                edict_t* edict = m_entities.At(index);

                if (!edict ||
                    edict->IsFree() ||
                    !edict->GetUnknown() ||
                    m_entities.BlueHandleOf(edict) == 0)
                {
                    ++report.skipped;
                    continue;
                }

                BlueEntityResult result =
                    SyncEntityWorldTransform(edict);

                if (result == BlueEntityResult::Ok)
                    result = SyncEntitySpatialBounds(edict);

                if (result == BlueEntityResult::Ok)
                {
                    ++report.synchronized;
                    continue;
                }

                ++report.failed;

                if (report.firstFailedIndex < 0)
                {
                    report.firstFailedIndex = index;
                    report.firstError = result;
                }

                // 整体服务不可用时停止，避免重复调用全部实体。
                // Stop immediately when the shared service is unavailable.
                if (result == BlueEntityResult::NotReady ||
                    result == BlueEntityResult::WrongThread)
                {
                    *output = report;
                    return result;
                }
            }

            *output = report;

            return report.failed == 0
                ? BlueEntityResult::Ok
                : report.firstError;
        }

        void LogEntitySyncReport(const EntitySyncReport& report)
        {
            char message[512]{};

            std::snprintf(
                message,
                sizeof(message),
                "Entity sync: scanned=%u skipped=%u synced=%u failed=%u "
                "firstFailedIndex=%d firstError=%u",
                static_cast<unsigned>(report.scanned),
                static_cast<unsigned>(report.skipped),
                static_cast<unsigned>(report.synchronized),
                static_cast<unsigned>(report.failed),
                report.firstFailedIndex,
                static_cast<unsigned>(report.firstError));

            BlueTier0Binding::Get().WriteText(
                report.failed == 0
                ? BlueTier0LogLevel::Info
                : BlueTier0LogLevel::Warning,
                "EntitySync",
                message);
        }


        // serverModule 必须由宿主持有，解绑前不得卸载。
        // The host must retain serverModule until this reader is unbound.
        bool BindServerPoseReader(HMODULE serverModule)
        {
            if (!serverModule || m_readServerPose)
                return false;

            const auto reader =
                reinterpret_cast<BlueSourceReadEntityPoseFn>(
                    GetProcAddress(
                        serverModule,
                        "BlueSourceServer_ReadEntityPose"));

            if (!reader)
            {
                BlueTier0Binding::Get().WriteText(
                    BlueTier0LogLevel::Error,
                    "EntitySync",
                    "server.dll is missing BlueSourceServer_ReadEntityPose.");

                return false;
            }

            m_readServerPose = reader;
            m_poseReaderThread = BlueTier0Binding::Get().ThreadId();
            return true;
        }

        void UnbindServerPoseReader() noexcept
        {
            m_readServerPose = nullptr;
            m_poseReaderThread = 0;
        }

        // 游戏初始化完成后，在服务端模拟线程调用。
        // Call after game initialization on the server simulation thread.
        BlueEntityResult SyncEntityWorldTransform(const edict_t* edict)
        {
            if (!m_readServerPose)
                return BlueEntityResult::NotReady;

            if (BlueTier0Binding::Get().ThreadId() != m_poseReaderThread)
                return BlueEntityResult::WrongThread;

            const int index = m_entities.IndexOf(edict);

            if (index < 0 || edict->IsFree())
                return BlueEntityResult::InvalidHandle;

            const uint32_t serial =
                static_cast<unsigned short>(
                    edict->m_NetworkSerialNumber);

            const BlueEntityHandle handle =
                m_entities.BlueHandleOf(edict);

            if (handle == 0)
                return BlueEntityResult::InvalidHandle;

            BlueSourceEntityPose pose{};
            pose.size = static_cast<uint32_t>(sizeof(pose));

            const BlueSourcePoseResult result =
                m_readServerPose(index, serial, &pose);

            if (result == BlueSourcePoseResult::NotReady)
                return BlueEntityResult::NotReady;

            if (result != BlueSourcePoseResult::Ok)
                return BlueEntityResult::InvalidHandle;

            if (pose.size != sizeof(pose) ||
                pose.entityIndex != static_cast<uint32_t>(index) ||
                pose.serialNumber != serial)
            {
                return BlueEntityResult::InvalidHandle;
            }

            // 游戏代码读取期间可能触发其他实体操作，写入前复查身份。
            // Revalidate identity after calling into game code.
            const edict_t* current = m_entities.At(index);

            if (current != edict ||
                current->IsFree() ||
                static_cast<unsigned short>(
                    current->m_NetworkSerialNumber) != serial ||
                m_entities.BlueHandleOf(current) != handle)
            {
                return BlueEntityResult::InvalidHandle;
            }

            return PublishSourceWorldTransform(
                m_entities,
                current,
                pose.origin,
                pose.angles,
                pose.modelScale);
        }

        // 输入必须是 Source 坐标中的世界位置和世界角度。
        // Pass Source world-space position and angles, not parent-local values.
        BlueEntityResult PublishEntityTransform(
            const edict_t* edict,
            const Vector& worldOrigin,
            const QAngle& worldAngles,
            float modelScale = 1.0f)
        {
            const float origin[3]{
                worldOrigin.x,
                worldOrigin.y,
                worldOrigin.z
            };

            const float angles[3]{
                worldAngles.x,
                worldAngles.y,
                worldAngles.z
            };

            return PublishSourceWorldTransform(
                m_entities,
                edict,
                origin,
                angles,
                modelScale);
        }

        BlueEntityResult ReadEntityTransform(
            const edict_t* edict,
            BlueEntityTransform* output)
        {
            return ReadBlueWorldTransform(
                m_entities,
                edict,
                output);
        }

        // content 必须比服务端适配器活得更久。
        // The content system must outlive this adapter.
        bool BindContent(const ContentSystem& content)
        {
            if (m_mapState || m_resources || m_commandContext || m_sentences || m_models || m_titles)
                return false;

            try
            {
                auto mapState =
                    std::make_unique<ServerMapState>(content);

                auto resources =
                    std::make_unique<ServerResourceCache>(content);

                auto commandContext =
                    std::make_unique<ServerCommandContext>(
                        content, m_commands);

                auto sentences = std::make_unique<SentenceCatalog>(content);
                auto models = std::make_unique<ModelPrecache>(content);
                auto titles = std::make_unique<Titles>(content);
                m_titles = std::move(titles);

                m_models = std::move(models);
                m_sentences = std::move(sentences);
                m_mapState = std::move(mapState);
                m_resources = std::move(resources);
                m_commandContext = std::move(commandContext);
                m_boundContent = &content;

                return true;
            }
            catch (...)
            {
                return false;
            }
        }

        int IsMapValid(const char* name) override
        {
            if (!m_mapState)
                return 0;

            try
            {
                return m_mapState->IsValid(name) ? 1 : 0;
            }
            catch (...)
            {
                return 0;
            }
        }

        eFindMapResult FindMap(char* name, int capacity) override
        {
            if (!name || capacity <= 0)
                return eFindMap_NotFound;

            // 验证输入缓冲区范围内确实存在终止符。
            // Require a terminator within the supplied buffer.
            if (!std::memchr(name, '\0', static_cast<size_t>(capacity)))
                return eFindMap_NotFound;

            if (!m_mapState)
                return eFindMap_NotFound;

            try
            {
                std::string normalized;

                if (!ServerMapState::NormalizeName(name, normalized) ||
                    !m_mapState->IsValid(normalized.c_str()))
                {
                    return eFindMap_NotFound;
                }

                if (normalized.size() + 1 > static_cast<size_t>(capacity))
                    return eFindMap_NotFound;

                const bool unchanged = normalized == name;

                std::memcpy(
                    name, normalized.c_str(), normalized.size() + 1);

                return unchanged
                    ? eFindMap_Found
                    : eFindMap_NonCanonical;
            }
            catch (...)
            {
                return eFindMap_NotFound;
            }
        }

        const char* GetMapEntitiesString() override
        {
            return m_mapState ? m_mapState->EntityText() : "";
        }

        // 这里只准备地图文本；尚不调用游戏 DLL 的 LevelInit。
        // Prepare map text without invoking the game DLL's LevelInit.
        bool PrepareMapEntities(const char* name, std::string& error)
        {
            if (!m_boundContent || !m_mapState)
            {
                error = "Server content system is not bound.";
                return false;
            }

            try
            {
                // 地图文本和可见性数据必须一起提交。
                // Commit entity text and visibility metadata together.
                auto map = std::make_unique<ServerMapState>(*m_boundContent);
                if (!map->LoadEntityText(name, error))
                    return false;

                std::vector<uint8_t> bytes;
                std::string source;
                const std::string path = "maps/" + map->Name() + ".bsp";
                if (!m_boundContent->ReadFile(path, bytes, source, error))
                    return false;

                auto visibility = std::make_unique<ServerVisibility>();
                if (!visibility->Load(bytes, error))
                    return false;

                // 新关卡的模型编号从 world=1 开始；旧目录只在全部导入成功后释放。
                // Publish new-level model indices only after the complete import succeeds.
                auto models = std::make_unique<ModelPrecache>(*m_boundContent);
                models->RegisterBrushModels(bytes, path);

                m_models.swap(models);
                m_mapState.swap(map);
                m_visibility.swap(visibility);
                m_accumulatedPVS = nullptr;
                m_accumulatedPVSBytes = 0;

                if (m_globals)
                    m_globals->mapversion = m_mapState->Revision();

                error.clear();
                return true;
            }
            catch (const std::exception& exception)
            {
                error = exception.what();
                return false;
            }
            catch (...)
            {
                error = "Exception while preparing BSP entity/visibility data.";
                return false;
            }
        }

        // 供宿主后续关卡生命周期使用。
        // Expose storage to the host's level lifecycle.
        EdictStore& Entities() noexcept
        {
            return m_entities;
        }

        CGlobalVars* Globals() const noexcept
        {
            return m_globals;
        }

        bool IsDedicatedServer() override
        {
            return m_dedicated;
        }

        int IsInEditMode() override
        {
            return m_editMode ? 1 : 0;
        }

        void SetEditMode(bool enabled) noexcept
        {
            m_editMode = enabled;
        }

        int GetEntityCount() override
        {
            return m_entities.Count();
        }

        int IndexOfEdict(const edict_t* edict) override
        {
            return m_entities.IndexOf(edict);
        }

        edict_t* PEntityOfEntIndex(int index) override
        {
            return m_entities.At(index);
        }

        edict_t* CreateEdict(int forcedIndex = -1) override
        {
            if (!m_globals)
                return nullptr;

            edict_t* created = m_entities.Create(
                forcedIndex,
                static_cast<double>(m_globals->curtime));
            if (created) m_transmission.EntityChanged(m_entities.IndexOf(created));
            return created;
        }

        void RemoveEdict(edict_t* edict) override
        {
            if (!m_globals ||
                !m_entities.Remove(
                    edict,
                    static_cast<double>(m_globals->curtime)))
            {
                BlueTier0Binding::Get().WriteText(
                    BlueTier0LogLevel::Error,
                    "EngineServer",
                    "RemoveEdict rejected: invalid slot, worldspawn, "
                    "or game object still attached.");
                return;
            }
            m_transmission.EntityChanged(m_entities.IndexOf(edict));
        }

        IChangeInfoAccessor* GetChangeAccessor(
            const edict_t* edict) override
        {
            return m_entities.ChangeAccessor(edict);
        }

        CSharedEdictChangeInfo* GetSharedEdictChangeInfo() override
        {
            return m_entities.SharedChanges();
        }

        void AllowImmediateEdictReuse() override
        {
            m_entities.AllowImmediateReuse();
        }

        void* PvAllocEntPrivateData(long bytes) override
        {
            if (bytes < 0)
                return nullptr;

            return ServerMemory::AllocateZeroed(
                static_cast<size_t>(bytes));
        }

        void FreeEntPrivateData(void* entityMemory) override
        {
            ServerMemory::Release(entityMemory);
        }

        void* SaveAllocMemory(size_t count, size_t elementSize) override
        {
            const size_t maximum =
                (std::numeric_limits<size_t>::max)();

            if (elementSize != 0 &&
                count > maximum / elementSize)
            {
                return nullptr;
            }

            return ServerMemory::AllocateZeroed(count * elementSize);
        }

        void SaveFreeMemory(void* memory) override
        {
            ServerMemory::Release(memory);
        }

        float Time() override
        {
            return static_cast<float>(
                BlueTier0Binding::Get().ElapsedSeconds());
        }

        float GetServerTime() const override
        {
            return m_globals ? m_globals->curtime : 0.0f;
        }

        void GetGameDir(char* output, int capacity) override
        {
            if (!output || capacity <= 0)
                return;

            const size_t available =
                static_cast<size_t>(capacity - 1);

            const size_t count =
                m_gameDirectory.size() < available
                ? m_gameDirectory.size()
                : available;

            if (count != 0)
                std::memcpy(output, m_gameDirectory.data(), count);

            output[count] = '\0';
        }

        void LogPrint(const char* message) override
        {
            BlueTier0Binding::Get().WriteText(
                BlueTier0LogLevel::Info,
                "SourceServer",
                message ? message : "");
        }

        int GetAppID() override
        {
            return m_appId;
        }

        int IsInCommentaryMode() override
        {
            return m_commentaryMode ? 1 : 0;
        }

        bool IsInternalBuild() override
        {
            return m_internalBuild;
        }

        bool IsLowViolence() override
        {
            return m_lowViolence;
        }

        int GetServerVersion() const override
        {
            return m_serverVersion;
        }

        // 由宿主读取游戏配置后设置；不根据窗口标题猜测。
        // Set from host/game configuration, not the window title.
        bool ConfigureServerPolicy(
            int serverVersion,
            bool commentaryMode,
            bool internalBuild,
            bool lowViolence)
        {
            if (serverVersion < 0)
                return false;

            m_serverVersion = serverVersion;
            m_commentaryMode = commentaryMode;
            m_internalBuild = internalBuild;
            m_lowViolence = lowViolence;

            return true;
        }

        // 成就管理器由游戏/宿主拥有，此处只保存借用指针。
        // The game/host owns the achievement manager.
        void SetAchievementMgr(IAchievementMgr* manager) override
        {
            m_achievementManager = manager;
        }

        IAchievementMgr* GetAchievementMgr() override
        {
            return m_achievementManager;
        }

        // 统计数据容器的所有权不在服务端接口中。
        // This adapter does not own the game statistics container.
        void SetGamestatsData(CGamestatsData* data) override
        {
            m_gameStats = data;
        }

        CGamestatsData* GetGamestatsData() override
        {
            return m_gameStats;
        }

        // SDK benchmark 模式由实际帧调度消费：每个宿主帧精确模拟一个 tick。
        // Engine owns this policy and all simulation clock state.
        void SetDedicatedServerBenchmarkMode(bool enabled) override
        {
            BlueWorldServiceBinding::Require(
                SimulationClockAPI().SetBenchmark(enabled ? 1u : 0u),
                "SetDedicatedServerBenchmarkMode");
        }

        // 完整消息构建/提交入口；Engine 持有队列，Bridge 负责 SDK ABI。
        bf_write* UserMessageBegin(IRecipientFilter* filter, int type) override
        { return m_messages.BeginUser(filter, type); }
        bf_write* EntityMessageBegin(int entity, ServerClass* type, bool reliable) override
        { return m_messages.BeginEntity(entity, type, reliable); }
        void MessageEnd() override { m_messages.End(); }
        void ClientPrintf(edict_t* player, const char* text) override
        { m_messages.PrintTo(player, text); }
        void ClientCommand(edict_t* player, const char* format, ...) override
        {
            va_list args; va_start(args, format);
            try { m_messages.CommandTo(player, format, args); }
            catch (...) { va_end(args); throw; }
            va_end(args);
        }
        QueryCvarCookie_t StartQueryCvarValue(edict_t* player, const char* name) override
        { return m_messages.QueryValue(player, name); }
        ServerMessages& Messages() noexcept { return m_messages; }

        ServerTransmission& Transmission() noexcept { return m_transmission; }
        void NotifyEdictFlagsChange(int index) override { m_transmission.FlagsChanged(index); }
        const CBitVec<MAX_EDICTS>* GetEntityTransmitBitsForClient(int index) override
        { return m_transmission.Acknowledged(index); }
        const CCheckTransmitInfo* GetPrevCheckTransmitInfo(edict_t* player) override
        { return m_transmission.Previous(player); }
        void Message_DetermineMulticastRecipients(bool audible, const Vector& origin,
            CBitVec<ABSOLUTE_PLAYER_LIMIT>& output) override
        {
            output.ClearAll();
            if (m_visibility) m_transmission.Multicast(*m_visibility, audible, origin, output);
        }
        void PrepareClientTransmission(uint64_t frame)
        {
            if (!m_visibility) BlueTier0Binding::Fail("Transmission requires the actual map visibility data.");
            m_transmission.SelectFrame(*m_visibility, frame);
        }

        bool IsPaused() override
        {
            if (m_paused &&
                m_pauseDeadline >= 0.0 &&
                BlueTier0Binding::Get().ElapsedSeconds() >=
                m_pauseDeadline)
            {
                m_paused = false;
                m_pauseDeadline = -1.0;
            }

            return m_paused;
        }

        void SetPausedForced(
            bool paused,
            float duration = -1.0f) override
        {
            if (!std::isfinite(duration))
            {
                BlueTier0Binding::Get().WriteText(
                    BlueTier0LogLevel::Warning,
                    "EngineServer",
                    "Invalid pause duration rejected.");
                return;
            }

            m_paused = paused;

            // 使用墙钟单调时间，暂停期间不依赖停止增长的 curtime。
            // Use monotonic host time while simulation time is paused.
            m_pauseDeadline =
                paused && duration >= 0.0f
                ? BlueTier0Binding::Get().ElapsedSeconds() +
                static_cast<double>(duration)
                : -1.0;
        }

        client_textmessage_t* TextMessageGet(const char* name) override
        { return m_titles ? m_titles->Find(name) : nullptr; }

        // 失败时保留旧目录及已借出地址；在宿主线程调用。
        bool ReloadTextMessages(std::string& error)
        {
            if (!m_titles) { error = "Server content is not bound."; return false; }
            return m_titles->Reload(error);
        }

        int CompareFileTime(const char* first, const char* second, int* output) override
        {
            return m_boundContent ? CompareServerFileTimes(*m_boundContent, first, second, output) : 0;
        }
        bool CopyFile(const char* source, const char* destination) override
        {
            return m_boundContent && !m_gameDirectory.empty() &&
                CopyServerFile(*m_boundContent, m_gameDirectory, source, destination);
        }
        void Con_NPrintf(int line, const char* format, ...) override
        {
            con_nprint_t options{}; options.index = line; options.time_to_live = 1.0f;
            options.color[0] = options.color[1] = options.color[2] = 1.0f;
            options.fixed_width_font = true;
            va_list arguments; va_start(arguments, format);
            PostSourceScreenNotice(options, format, arguments);
            va_end(arguments);
        }
        void Con_NXPrintf(const con_nprint_t* options, const char* format, ...) override
        {
            if (!options) return;
            va_list arguments; va_start(arguments, format);
            PostSourceScreenNotice(*options, format, arguments);
            va_end(arguments);
        }

        int PrecacheModel(const char* name, bool preload = false) override
        {
            // 两种模式都提前完成 CPU 数据加载；GPU 上传由模型绘制服务负责。
            // Eager CPU loading in both modes; GPU upload belongs to the draw service.
            (void)preload;
            return m_models ? m_models->Precache(name) : 0;
        }
        bool IsModelPrecached(const char* name) const override
        { return m_models && m_models->IsPrecached(name); }
        BlueModelCatalog ModelCatalog() const noexcept
        { return m_models ? m_models->Handle() : 0; }

        int PrecacheGeneric(
            const char* name,
            bool preload = false) override
        {
            // 当前实现始终读取并缓存文件；preload=false 也允许提前加载。
            // This implementation eagerly caches files in either mode.
            (void)preload;

            if (!m_resources)
                return -1;

            try
            {
                std::string error;
                const int index =
                    m_resources->PrecacheGeneric(name, error);

                if (index < 0)
                {
                    BlueTier0Binding::Get().WriteText(
                        BlueTier0LogLevel::Error,
                        "PrecacheGeneric",
                        error.c_str());
                }

                return index;
            }
            catch (...)
            {
                BlueTier0Binding::Get().WriteText(
                    BlueTier0LogLevel::Error,
                    "PrecacheGeneric",
                    "Exception while caching a generic resource.");

                return -1;
            }
        }

        bool IsGenericPrecached(const char* name) const override
        {
            if (!m_resources)
                return false;

            try
            {
                return m_resources->IsGenericPrecached(name);
            }
            catch (...)
            {
                return false;
            }
        }

        int PrecacheDecal(const char* name, bool preload = false) override
        {
            (void)preload;

            if (!m_resources)
                return -1;

            try
            {
                std::string error;
                const int index =
                    m_resources->PrecacheDecal(name, error);

                if (index < 0)
                {
                    BlueTier0Binding::Get().WriteText(
                        BlueTier0LogLevel::Error,
                        "PrecacheDecal",
                        error.c_str());
                }

                return index;
            }
            catch (...)
            {
                BlueTier0Binding::Get().WriteText(
                    BlueTier0LogLevel::Error,
                    "PrecacheDecal",
                    "Exception while caching a decal material.");

                return -1;
            }
        }

        bool IsDecalPrecached(const char* name) const override
        {
            if (!m_resources)
                return false;

            try
            {
                return m_resources->IsDecalPrecached(name);
            }
            catch (...)
            {
                return false;
            }
        }

        const ServerResourceCache* Resources() const noexcept
        {
            return m_resources.get();
        }

        bool BindDefaultCommandExecutor()
        {
            if (!m_commandContext)
                return false;

            return BindCommandExecutor(
                &BlueBridge_ExecuteServerConsoleCommand,
                m_commandContext.get());
        }


        // 与已注册的服务器字符串表共用锁定状态，返回旧状态。
        // Share the registered server table lock and return its previous state.
        bool LockNetworkStringTables(bool locked) override
        {
            return BlueBridge_LockServerStringTables(locked);
        }

        // 从所属 edict 重新读取碰撞对象并发布 Core 世界边界。
        // Resolve collision data from the owned edict and publish Core bounds.
        void SolidMoved(
            edict_t* edict,
            ICollideable* /*collideable*/,
            const Vector* /*previousOrigin*/,
            bool /*surroundingBoundsOnly*/) override
        {
            RefreshMovedEntity(edict, "SolidMoved");
        }

        void TriggerMoved(
            edict_t* edict,
            bool /*surroundingBoundsOnly*/) override
        {
            RefreshMovedEntity(edict, "TriggerMoved");
        }

        // 以下方法使用已加载 BSP 的真实 PVS、cluster 和 area 数据。
        // These methods use actual BSP PVS, cluster and area metadata.
        int GetClusterForOrigin(const Vector& origin) override
        {
            return m_visibility ? m_visibility->ClusterForPoint(origin) : -1;
        }

        int GetPVSForCluster(int cluster, int capacity, unsigned char* output) override
        {
            if (!m_visibility || cluster < -1 ||
                (cluster >= 0 && cluster >= m_visibility->ClusterCount()))
                return 0;

            return VisibilityCall("GetPVSForCluster", [&]()
                {
                    return m_visibility->CopyPVS(cluster, capacity, output);
                });
        }

        bool CheckOriginInPVS(
            const Vector& origin, const unsigned char* pvs, int bytes) override
        {
            return m_visibility && m_visibility->OriginVisible(origin, pvs, bytes);
        }

        bool CheckBoxInPVS(
            const Vector& mins, const Vector& maxs,
            const unsigned char* pvs, int bytes) override
        {
            return m_visibility && VisibilityCall("CheckBoxInPVS", [&]()
                {
                    return m_visibility->BoxVisible(mins, maxs, pvs, bytes);
                });
        }

        void ResetPVS(byte* pvs, int bytes) override
        {
            if (bytes < 0 || (bytes > 0 && !pvs))
                BlueTier0Binding::Fail("ResetPVS: invalid output buffer.");

            // 按 SDK 约定借用缓冲区，直到本轮 AddOriginToPVS 完成。
            // Borrow the buffer for the following AddOriginToPVS calls.
            m_transmission.ResetOrigins();
            m_accumulatedPVS = pvs;
            m_accumulatedPVSBytes = bytes;
            if (bytes > 0)
                std::memset(pvs, 0, static_cast<size_t>(bytes));
        }

        void AddOriginToPVS(const Vector& origin) override
        {
            if (!m_visibility)
                BlueTier0Binding::Fail("AddOriginToPVS: BSP metadata is not loaded.");
            m_transmission.AddArea(m_visibility->AreaForPoint(origin));
            if (m_accumulatedPVSBytes == 0)
                return;
            if (!m_accumulatedPVS)
                BlueTier0Binding::Fail("AddOriginToPVS: ResetPVS buffer is missing.");

            VisibilityCall("AddOriginToPVS", [&]()
                {
                    m_visibility->AddOrigin(
                        origin, m_accumulatedPVS, m_accumulatedPVSBytes);
                });
        }

        int CheckHeadnodeVisible(int node, const byte* pvs, int bytes) override
        {
            return m_visibility && VisibilityCall("CheckHeadnodeVisible", [&]()
                {
                    return m_visibility->HeadnodeVisible(node, pvs, bytes);
                }) ? 1 : 0;
        }

        int CheckAreasConnected(int first, int second) override
        {
            return m_visibility && VisibilityCall("CheckAreasConnected", [&]()
                {
                    return m_visibility->AreasConnected(first, second);
                }) ? 1 : 0;
        }

        int GetArea(const Vector& origin) override
        {
            return m_visibility ? m_visibility->AreaForPoint(origin) : -1;
        }

        void GetAreaBits(int area, unsigned char* output, int bytes) override
        {
            if (!m_visibility)
            {
                if (output && bytes > 0)
                    std::memset(output, 0, static_cast<size_t>(bytes));
                return;
            }

            VisibilityCall("GetAreaBits", [&]()
                {
                    m_visibility->CopyAreaBits(area, output, bytes);
                });
        }

        bool GetAreaPortalPlane(
            const Vector& origin, int key, VPlane* output) override
        {
            return m_visibility && m_visibility->PortalPlane(origin, key, output);
        }

        void SetAreaPortalState(int key, int open) override
        {
            SetAreaPortalStates(&key, &open, 1);
        }

        void SetAreaPortalStates(
            const int* keys, const int* states, int count) override
        {
            if (count == 0)
                return;
            if (!m_visibility || !m_visibility->SetPortals(keys, states, count))
            {
                BlueTier0Binding::Get().WriteText(
                    BlueTier0LogLevel::Warning, "AreaPortals",
                    "Portal state batch rejected: map not loaded or invalid portal keys.");
            }
        }

        int GetClusterCount() override
        {
            return m_visibility ? m_visibility->ClusterCount() : 0;
        }

        int GetAllClusterBounds(bbox_t* output, int capacity) override
        {
            return m_visibility
                ? m_visibility->CopyClusterBounds(output, capacity) : 0;
        }

        // SDK 入口仅转换索引/对象布局，宿主与客户端状态在 Engine。
        // ABI forwarding only; Engine owns the host/client records.
        int GetPlayerUserId(const edict_t* player) override
        { return m_clientQueries.UserId(m_entities, player); }
        const char* GetPlayerNetworkIDString(const edict_t* player) override
        { return m_clientQueries.NetworkId(m_entities, player); }
        bool GetPlayerInfo(int index, player_info_t* info) override
        { return m_clientQueries.PlayerInfo(m_entities, index, info); }
        const char* GetClientConVarValue(int index, const char* name) override
        { return m_clientQueries.UserValue(m_entities, index, name); }
        void SetFakeClientConVarValue(edict_t* player, const char* name, const char* value) override
        { m_clientQueries.FakeValue(m_entities, player, name, value); }
        bool IsClientFullyAuthenticated(edict_t* player) override
        { return m_clientQueries.Authenticated(m_entities, player); }
        const CSteamID* GetClientSteamID(edict_t* player) override
        { return m_clientQueries.SteamId(m_entities, m_entities.IndexOf(player)); }
        const CSteamID* GetClientSteamIDByPlayerIndex(int index) override
        { return m_clientQueries.SteamId(m_entities, index); }
        const CSteamID* GetGameServerSteamID() override
        { return m_clientQueries.ServerId(); }
        bool IsPlayerNameLocked(const edict_t* player) override
        { return m_clientQueries.NameLocked(m_entities, player); }
        bool CanPlayerChangeName(const edict_t* player) override
        { return m_clientQueries.CanChangeName(m_entities, player); }
        void SetView(const edict_t* player, const edict_t* view) override
        { m_clientQueries.View(m_entities, player, view); }
        void CrosshairAngle(const edict_t* player, float pitch, float yaw) override
        { m_clientQueries.Crosshair(m_entities, player, pitch, yaw); }
        const char* GetSaveFileName() override
        { return m_clientQueries.SaveName(false); }
        const char* GetMostRecentlyLoadedFileName() override
        { return m_clientQueries.SaveName(true); }

        // Source 语音目录的具体入口；存储和分组选择由 Engine 执行。
        // Concrete sentence catalog entry points backed by Engine storage/selection.
        int PrecacheSentenceFile(const char* name, bool preload = false) override
        {
            // 目录必须在查询前导入；preload 的波形预热留给音频后端。
            // Import metadata now; waveform preloading belongs to the audio backend.
            (void)preload;
            return m_sentences ? m_sentences->Precache(name) : 0;
        }
        int SentenceIndexFromName(const char* name) override
        { return m_sentences ? m_sentences->FindSentence(name) : -1; }
        const char* SentenceNameFromIndex(int index) override
        { return m_sentences ? m_sentences->SentenceName(index) : ""; }
        int SentenceGroupIndexFromName(const char* name) override
        { return m_sentences ? m_sentences->FindGroup(name) : -1; }
        const char* SentenceGroupNameFromIndex(int index) override
        { return m_sentences ? m_sentences->GroupName(index) : ""; }
        int SentenceGroupPick(int group, char* name, int capacity) override
        {
            if (!m_sentences)
            { if (name && capacity > 0) name[0] = '\0'; return -1; }
            return m_sentences->Pick(group, name, capacity);
        }
        int SentenceGroupPickSequential(int group, char* name, int capacity,
            int position, int reset) override
        {
            if (!m_sentences || position < 0)
            { if (name && capacity > 0) name[0] = '\0'; return -1; }
            return m_sentences->Pick(group, name, capacity, position, reset != 0);
        }

        void BuildEntityClusterList(edict_t* edict, PVSInfo_t* info) override
        {
            if (!info || !m_globals || BlueTier0Binding::Get().ThreadId() != m_ownerThread)
                BlueTier0Binding::Fail("BuildEntityClusterList requires valid output and the Source host thread.");
            if (!m_visibility)
                BlueTier0Binding::Fail("BuildEntityClusterList requires loaded BSP visibility metadata.");
            const int index = m_entities.IndexOf(edict);
            edict_t* owned = m_entities.At(index);
            if (!owned || owned->IsFree())
                BlueTier0Binding::Fail("BuildEntityClusterList received a foreign or free edict.");
            const int serial = owned->m_NetworkSerialNumber;
            IServerUnknown* unknown = owned->GetUnknown();
            if (!unknown)
                BlueTier0Binding::Fail("BuildEntityClusterList requires an attached game entity.");
            const auto unchanged = [&]()
            {
                edict_t* current = m_entities.At(index);
                return current == owned && !current->IsFree() &&
                    current->m_NetworkSerialNumber == serial && current->GetUnknown() == unknown;
            };
            ICollideable* collideable = unknown->GetCollideable();
            if (!unchanged() || !collideable)
                BlueTier0Binding::Fail("PVS entity changed or has no collision bounds.");
            Vector mins, maxs;
            collideable->WorldSpaceSurroundingBounds(&mins, &maxs);
            // 游戏虚函数可能删除实体；此检查之后才访问输出对象。
            // Revalidate after game callbacks before writing the caller's PVS object.
            if (!unchanged())
                BlueTier0Binding::Fail("PVS entity was removed during its bounds callback.");

            VisibilityCall("BuildEntityClusterList", [&]()
            {
                auto leaves = m_visibility->CollectEntityLeaves(mins, maxs);
                // SDK 只能表达两个 area；超过时明确失败，避免错误门户剔除。
                // Do not silently drop areas that cannot fit the SDK structure.
                if (leaves.areas.size() > 2)
                    throw std::runtime_error("Entity overlaps more than two BSP areas; multi-area representation is not implemented.");
                for (int area : leaves.areas)
                    if (area > (std::numeric_limits<short>::max)())
                        throw std::runtime_error("Entity area cannot fit SDK PVSInfo_t.");

                // 不访问 SDK 私有的 inline 数组，也不读取尚未初始化的 m_pClusters。
                // Own cluster storage separately; never inspect uninitialized SDK pointers.
                auto pending = std::make_unique<std::vector<unsigned short>>(std::move(leaves.clusters));
                auto entry = m_entityClusters.find(info);
                if (entry == m_entityClusters.end())
                    entry = m_entityClusters.emplace(info, std::move(pending)).first;
                else entry->second = std::move(pending);
                const auto& clusters = *entry->second;
                info->m_pClusters = clusters.empty() ? nullptr : entry->second->data();
                info->m_nClusterCount = leaves.clusterOverflow ? -1 : static_cast<short>(clusters.size());
                info->m_nHeadNode = leaves.clusterOverflow ? static_cast<short>(leaves.headNode) : 0;
                info->m_nAreaNum = leaves.areas.empty() ? 0 : static_cast<short>(leaves.areas[0]);
                info->m_nAreaNum2 = leaves.areas.size() < 2 ? 0 : static_cast<short>(leaves.areas[1]);
                for (int axis = 0; axis < 3; ++axis)
                    info->m_vCenter[axis] = static_cast<float>((static_cast<double>(mins[axis]) + maxs[axis]) * 0.5);
            });
        }

        void CleanUpEntityClusterList(PVSInfo_t* info) override
        {
            if (!info) return;
            if (m_ownerThread != 0 && BlueTier0Binding::Get().ThreadId() != m_ownerThread)
                BlueTier0Binding::Fail("CleanUpEntityClusterList called from the wrong thread.");
            // SDK 构造阶段可能只初始化 count；仅释放本对象登记过的分配。
            // SDK construction may initialize only count. Free only our tracked storage.
            m_entityClusters.erase(info);
            info->m_pClusters = nullptr;
            info->m_nClusterCount = 0;
            info->m_nHeadNode = 0;
            info->m_nAreaNum = 0;
            info->m_nAreaNum2 = 0;
            for (float& value : info->m_vCenter) value = 0.0f;
        }

        ISpatialPartition* CreateSpatialPartition(const Vector& mins, const Vector& maxs) override
        {
            if (!m_globals || BlueTier0Binding::Get().ThreadId() != m_ownerThread)
                BlueTier0Binding::Fail("CreateSpatialPartition requires the configured Source host thread.");
            return BlueBridge_CreateSpatialPartition(mins, maxs);
        }

        void DestroySpatialPartition(ISpatialPartition* partition) override
        {
            if (!m_globals || BlueTier0Binding::Get().ThreadId() != m_ownerThread)
                BlueTier0Binding::Fail("DestroySpatialPartition requires the configured Source host thread.");
            BlueBridge_DestroySpatialPartition(partition);
        }

    private:
        template<class Function>
        static auto VisibilityCall(const char* operation, const Function& function)
            -> decltype(function())
        {
            try
            {
                return function();
            }
            catch (const std::exception& exception)
            {
                BlueTier0Binding::Get().WriteText(
                    BlueTier0LogLevel::Error, operation, exception.what());
            }
            catch (...)
            {
                BlueTier0Binding::Get().WriteText(
                    BlueTier0LogLevel::Error, operation,
                    "Unexpected BSP visibility query failure.");
            }
            // 不能把查询异常伪装为不可见，否则可能隐藏实体。
            // Never turn query exceptions into false visibility results.
            BlueTier0Binding::Fail(operation);
        }

        void RefreshMovedEntity(const edict_t* edict, const char* operation)
        {
            const BlueEntityResult status = SyncEntitySpatialBounds(edict);
            if (status == BlueEntityResult::Ok)
                return;

            char message[256]{};
            std::snprintf(
                message, sizeof(message),
                "%s failed: edict=%d CoreStatus=%u",
                operation, m_entities.IndexOf(edict),
                static_cast<unsigned>(status));

            BlueTier0Binding::Get().WriteText(
                BlueTier0LogLevel::Error, "EngineServer", message);
        }

        ServerClientQueries m_clientQueries;
        ServerMessages m_messages;
        ServerTransmission m_transmission;
        std::unordered_map<PVSInfo_t*, std::unique_ptr<std::vector<unsigned short>>> m_entityClusters;
        std::unique_ptr<SentenceCatalog> m_sentences;
        std::unique_ptr<ModelPrecache> m_models;
        std::unique_ptr<Titles> m_titles;
        EdictStore m_entities;
        CGlobalVars* m_globals = nullptr;
        uint32_t m_ownerThread = 0;

        std::string m_gameDirectory;

        int m_appId = 0;
        bool m_dedicated = false;
        bool m_editMode = false;

        bool m_paused = false;
        double m_pauseDeadline = -1.0;
        const ContentSystem* m_boundContent = nullptr;
        std::unique_ptr<ServerMapState> m_mapState;
        std::unique_ptr<ServerVisibility> m_visibility;
        byte* m_accumulatedPVS = nullptr;
        int m_accumulatedPVSBytes = 0;
        ServerCommandQueue m_commands;
        std::unique_ptr<ServerCommandContext> m_commandContext;
        std::unique_ptr<ServerResourceCache> m_resources;
        // 0 表示宿主尚未配置服务器版本。
        // Zero means the host has not configured a server version.
        int m_serverVersion = 0;

        bool m_commentaryMode = false;
        bool m_internalBuild = false;
        bool m_lowViolence = false;

        IAchievementMgr* m_achievementManager = nullptr;
        CGamestatsData* m_gameStats = nullptr;
        BlueSourceReadEntityPoseFn m_readServerPose = nullptr;
        uint32_t m_poseReaderThread = 0;
    };
}