// Copyright (c) 2026 Error7E35 Studio (Blue Engine contributions).
// See the repository LICENSE.txt for Blue Engine licensing terms.

#pragma once

// 仅负责 SDK 生命周期和数据转换；固定步长的计时状态由 Engine 持有。
// SDK lifecycle dispatch only; Engine owns the fixed-step clock.
#include "SourceEngineServerBase.h"
#include "../../Blue Engine Core/tier0/DebugPolicy.h"
#include "SourceSimulationClock.h"
#include "string_t.h"
#include <climits>
#include <stdexcept>
#include <chrono>

// Server string-table timestamps must follow the actual simulation tick.
void BlueBridge_SetServerStringTableTick(int tick);
void BlueBridge_SetServerPhase(uint32_t phase);
void BlueBridge_ResetServerLevelState();
bool BlueBridge_PrepareServerMapContent(const char*,std::string&);
bool BlueBridge_BeginQueuedMap(const char* map);
void BlueBridge_EndQueuedMap(bool aborted);
void BlueBridge_BeforeServerTick(float interval);

namespace BlueSource
{
    class ServerLifecycle final
    {
    public:
        ServerLifecycle() = default;
        ServerLifecycle(const ServerLifecycle&) = delete;
        ServerLifecycle& operator=(const ServerLifecycle&) = delete;

        bool Start(IServerGameDLL* server, EngineServerBase* engine,
            HMODULE serverModule, const char* requestedMap, std::string& error)
        {
            error.clear();
            BlueBridge_ResetServerLevelState();
            BlueBridge_SetServerPhase(2);
            m_hadErrors = false;
            if (m_server || m_dispatching || !server || !engine || !serverModule)
                if (!ContinueAfterFailure(error, "Server lifecycle is already started or its providers are absent.")) return false;
            auto* globals = engine->Globals();
            auto& entities = engine->Entities();
            if (!globals || !entities.Data() || entities.MaxClients() != globals->maxClients ||
                entities.Capacity() != globals->maxEntities)
                if (!ContinueAfterFailure(error, "Server globals and stable edict storage do not match.")) return false;

            std::string name;
            if (!ServerMapState::NormalizeName(requestedMap, name))
                if (!ContinueAfterFailure(error, "Invalid Source map name.")) return false;
            const float interval = server->GetTickInterval();
            if (!std::isfinite(interval) || interval < .001f || interval > 1.f)
                if (!ContinueAfterFailure(error, "The actual server DLL returned an invalid tick interval.")) return false;
            if (!BlueBridge_PrepareServerMapContent(name.c_str(),error) &&
                !ContinueAfterFailure(error,error.c_str())) return false;
            if (!engine->PrepareMapEntities(name.c_str(), error) &&
                !ContinueAfterFailure(error, error.c_str()))
                return false;
            if (!engine->BindServerPoseReader(serverModule))
                if (!ContinueAfterFailure(error, "The loaded server DLL has no compatible entity-pose export.")) return false;

            BlueSimulationClock clock = 0;
            const auto created = SimulationClockAPI().Create(interval, &clock);
            if (created != BlueEntityResult::Ok)
            {
                if (!Blue::Debug::NoCoreDebug()) engine->UnbindServerPoseReader();
                if (!ContinueAfterFailure(error, "Engine could not create the server simulation clock.")) return false;
            }

            m_mapName.swap(name); // 持久保存 MAKE_STRING 指向的字符，不使用临时字符串。
            m_server = server;
            m_engine = engine;
            m_globals = globals;
            m_clock = clock;
            m_owner = BlueTier0Binding::Get().ThreadId();
            Dispatch guard(*this);
            globals->mapname = MAKE_STRING(m_mapName.c_str());
            globals->startspot = NULL_STRING;
            globals->interval_per_tick = interval;
            globals->curtime = globals->frametime = 0;
            globals->tickcount = globals->framecount = globals->simTicksThisFrame = 0;
            globals->eLoadType = MapLoad_NewGame;
            globals->bMapLoadFailed = false;
            if (globals->serverCount == INT_MAX)
                Fault("Source server generation range exhausted.");
            ++globals->serverCount;
            BlueBridge_SetServerStringTableTick(0);

            // 下列都是从真实 server.dll 取得的虚函数；没有占位的返回成功。
            // Dispatch through the actual server.dll vtable.
            engine->Messages().ResetLevel();
            engine->Transmission().ResetLevel();
            Note("Calling IServerGameDLL::GameInit.");
            m_gameStarted = server->GameInit();
            if (!m_gameStarted)
                Fault("Actual server GameInit returned false.");
            {
                // CreateNetworkStringTables 的表创建期间解锁，随后恢复原状态。
                struct TableLock
                {
                    bool previous = BlueBridge_LockServerStringTables(false);
                    ~TableLock() { BlueBridge_LockServerStringTables(previous); }
                } tableLock;
                Note("Calling IServerGameDLL::CreateNetworkStringTables.");
                server->CreateNetworkStringTables();
                Note("Actual server network string tables created.");
            }
            if (!BlueBridge_BeginQueuedMap(m_mapName.c_str()))
                Fault("Queued resource map loading could not start.");
            struct QueuedScope
            {
                ServerLifecycle& owner;
                bool ended = false;
                ~QueuedScope() { if (!ended) try { BlueBridge_EndQueuedMap(true); }
                    catch (...) {
                        if (!Blue::Debug::NoCoreDebug())
                            BlueTier0Binding::Fail("Could not abort queued map resources safely.");
                        owner.Fault("Could not abort queued map resources safely.");
                    } }
            } queuedScope{*this};
            Note("Calling IServerGameDLL::LevelInit with the mounted BSP entity lump.");
            m_levelStarted = server->LevelInit(m_mapName.c_str(), engine->GetMapEntitiesString(),
                nullptr, nullptr, false, false);
            if (!m_levelStarted)
            {
                globals->bMapLoadFailed = true;
                Fault("Actual server LevelInit returned false.");
            }
            BlueBridge_EndQueuedMap(false);
            queuedScope.ended = true;

            edict_t* world = entities.At(0);
            if (!world || world->IsFree() || !world->GetUnknown())
                Fault("LevelInit did not attach the actual worldspawn to edict zero.");
            // edictCount 是有效索引的上界，不是可能带空洞的已用槽位数量。
            int highWater = 1;
            for (int i = 1; i < entities.Capacity(); ++i)
                if (!entities.At(i)->IsFree()) highWater = i + 1;
            Note("Calling IServerGameDLL::ServerActivate with the real edict array.");
            server->ServerActivate(entities.Data(), highWater, globals->maxClients);
            SynchronizeEntities();
            m_lastTime = BlueTier0Binding::Get().ElapsedSeconds();
            if (!std::isfinite(m_lastTime))
                Fault("Native elapsed-time service returned an invalid value.");
            m_active = true;
            BlueBridge_SetServerPhase(3);
            const bool succeeded = m_gameStarted && m_levelStarted && error.empty() && !globals->bMapLoadFailed && !m_hadErrors;
            Note(succeeded
                ? "Server level activated; real fixed-step GameFrame dispatch enabled."
                : "-nocoredebug 1: level activation has errors; continuing real GameFrame dispatch without reporting success.");
            return succeeded;
        }

        float RenderTime() const
        {
            return m_globals ? m_globals->curtime + static_cast<float>(m_renderRemainder) : 0.f;
        }
        float InterpolationFraction() const
        {
            return m_globals && m_globals->interval_per_tick > 0
                ? static_cast<float>(m_renderRemainder / m_globals->interval_per_tick) : 0.f;
        }

        bool RunFrame()
        {
            if (!m_active)
            {
                if (!Blue::Debug::NoCoreDebug()) return false;
                Fault("Source lifecycle is not active; forced frame dispatch requested.");
            }
            Dispatch guard(*this);
            const double now = BlueTier0Binding::Get().ElapsedSeconds();
            const double elapsed = now - m_lastTime;
            const bool simulating = !m_engine->IsPaused();
            BlueSimulationStep step{};
            step.size = sizeof(step);
            if (SimulationClockAPI().Advance(m_clock, elapsed, simulating ? 1u : 0u, &step)
                != BlueEntityResult::Ok)
                Fault("Engine simulation-clock advance failed.");
            if (step.frame > INT_MAX || step.totalTicks > INT_MAX)
                Fault("Source SDK integer clock range exhausted.");
            // 帧时间过长时不要用多个 tick 追帧：那会让渲染帧越来越慢，
            // 形成“越卡越补、越补越卡”的正反馈。丢弃超出部分的时间。
            // Never chase a long frame with many ticks: that makes the next frame
            // slower and creates a feedback loop. Drop the excess time instead.
            if (step.count > 4)
            {
                step.count = 4;
                step.remainingSeconds = 0;
            }
            m_lastTime = now;
            m_renderRemainder = simulating ? (std::min)(step.remainingSeconds, step.interval) : 0;
            m_globals->realtime = static_cast<float>(step.realSeconds);
            m_globals->framecount = static_cast<int>(step.frame);
            m_globals->absoluteframetime = simulating ? static_cast<float>(elapsed) : 0.f;
            m_globals->simTicksThisFrame = static_cast<int>(step.count);
            m_globals->frametime = 0;

            if (!step.count)
            {
                // Think 每个宿主帧调用。未累积到一个 tick 不推进模拟时间。
                m_server->Think(true);
                if (!simulating)
                {
                    m_server->GameFrame(false);
                    m_server->PreClientUpdate(false);
                    SynchronizeEntities();
                    m_engine->PrepareClientTransmission(step.frame);
                }
                return !m_hadErrors;
            }
            using ProfileClock=std::chrono::steady_clock;double inputMS=0,gameMS=0,syncMS=0,transmitMS=0;
            for (uint32_t i = 0; i < step.count; ++i)
            {
                const bool finalTick = i + 1 == step.count;
                m_globals->tickcount = static_cast<int>(step.firstTick + i);
                m_globals->curtime = static_cast<float>((step.firstTick + i) * step.interval);
                m_globals->frametime = static_cast<float>(step.interval);
                BlueBridge_SetServerStringTableTick(m_globals->tickcount);
                // 先投递真实客户端 CUserCmd，再由服务端 GameFrame 执行玩家逻辑。
                // Deliver the actual client's CUserCmd before server player simulation.
                const auto inputStart=ProfileClock::now();
                BlueBridge_BeforeServerTick(m_globals->frametime);
                const auto inputEnd=ProfileClock::now();
                m_server->Think(finalTick);
                m_server->GameFrame(true);
                if (finalTick) m_server->PreClientUpdate(true);
                const auto gameEnd=ProfileClock::now();
                // 一帧只需把最终姿态同步给渲染；逐 tick 同步是重复工作。
                // Only the final tick's pose is rendered; per-tick sync is redundant.
                if (finalTick) SynchronizeEntities();
                const auto syncEnd=ProfileClock::now();
                if (finalTick) m_engine->PrepareClientTransmission(step.frame);
                const auto transmitEnd=ProfileClock::now();
                inputMS+=std::chrono::duration<double,std::milli>(inputEnd-inputStart).count();
                gameMS+=std::chrono::duration<double,std::milli>(gameEnd-inputEnd).count();
                syncMS+=std::chrono::duration<double,std::milli>(syncEnd-gameEnd).count();
                transmitMS+=std::chrono::duration<double,std::milli>(transmitEnd-syncEnd).count();
            }
            if(step.frame%60==0){char text[256];std::snprintf(text,sizeof(text),"[ServerProfile] ticks=%u input=%.3f game=%.3f sync=%.3f transmit=%.3f ms",step.count,inputMS,gameMS,syncMS,transmitMS);BlueTier0Binding::Get().WriteText(BlueTier0LogLevel::Debug,"ServerProfile",text);}
            // 网络快照尚未消费，不能在这里清除 edict 的 dirty/change-info。
            // No fabricated client connection or client NET_UPDATE stages.
            return !m_hadErrors;
        }

        void Stop()
        {
            if (!m_server) return;
            BlueBridge_SetServerPhase(4);
            Dispatch guard(*this);
            m_active = false;
            if (m_levelStarted)
            {
                m_levelStarted = false;
                Note("Calling IServerGameDLL::LevelShutdown.");
                m_server->LevelShutdown();
            }
            if (m_gameStarted)
            {
                m_gameStarted = false;
                Note("Calling IServerGameDLL::GameShutdown.");
                m_server->GameShutdown();
            }
            m_engine->Messages().ResetLevel();
            m_engine->Transmission().ResetLevel();
            m_engine->UnbindServerPoseReader();
            if (SimulationClockAPI().Destroy(m_clock) != BlueEntityResult::Ok)
                Fault("Engine simulation-clock destruction failed.");
            m_clock = 0;
            m_server = nullptr;
            m_engine = nullptr;
            m_globals = nullptr;
            BlueBridge_ResetServerLevelState();
            // mapname 的字符保留到游戏 DLL Shutdown/静态析构全部完成。
        }

    private:
        struct Dispatch
        {
            ServerLifecycle& owner;
            explicit Dispatch(ServerLifecycle& value) : owner(value)
            {
                if (owner.m_dispatching || owner.m_owner != BlueTier0Binding::Get().ThreadId())
                    owner.Fault("Source lifecycle reentry or wrong simulation thread.");
                owner.m_dispatching = true;
            }
            ~Dispatch() { owner.m_dispatching = false; }
        };
        static bool ContinueAfterFailure(std::string& error, const char* reason)
        {
            const std::string copy = reason ? reason : "Source lifecycle failure.";
            error = copy;
            BlueTier0Binding::Get().WriteText(BlueTier0LogLevel::Error, "SourceLifecycle", copy.c_str());
            return Blue::Debug::NoCoreDebug();
        }
        void Fault(const char* reason)
        {
            m_hadErrors = true;
            BlueTier0Binding::Get().WriteText(BlueTier0LogLevel::Error, "SourceLifecycle", reason);
            if (!Blue::Debug::NoCoreDebug()) throw std::runtime_error(reason);
        }
        static void Note(const char* text)
        { BlueTier0Binding::Get().WriteText(BlueTier0LogLevel::Info, "SourceLifecycle", text); }
        void SynchronizeEntities()
        {
            EngineServerBase::EntitySyncReport report{};
            if (m_engine->SyncAllEntityWorldTransforms(&report) != BlueEntityResult::Ok)
            {
                m_engine->LogEntitySyncReport(report);
                Fault("Actual server entity transform/bounds synchronization failed.");
            }
        }
        IServerGameDLL* m_server = nullptr;
        EngineServerBase* m_engine = nullptr;
        CGlobalVars* m_globals = nullptr;
        BlueSimulationClock m_clock = 0;
        std::string m_mapName;
        uint32_t m_owner = 0;
        double m_lastTime = 0;
        double m_renderRemainder = 0;
        bool m_hadErrors = false;
        bool m_active = false, m_gameStarted = false, m_levelStarted = false, m_dispatching = false;
    };
}
