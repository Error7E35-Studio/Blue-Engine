// Copyright (c) 2026 Error7E35 Studio (Blue Engine contributions).
// See the repository LICENSE.txt for Blue Engine licensing terms.

// SDK 使用窄字符 ABI；Source 类型只在 Bridge 中出现。
// The SDK uses narrow characters; Source types remain inside Bridge.
#ifdef UNICODE
#undef UNICODE
#endif
#ifdef _UNICODE
#undef _UNICODE
#endif
#ifndef COMPILER_MSVC
#define COMPILER_MSVC 1
#endif
#ifndef COMPILER_MSVC64
#define COMPILER_MSVC64 1
#endif
#ifndef PLATFORM_64BITS
#define PLATFORM_64BITS 1
#endif
#include "BridgeExport.h"
#include "BridgeCrashCapture.h"
#include "SourceEngineServerBase.h"
#include "SourceVoxLoader.h"
#include "BlueClientHostAPI.h"
#include "BlueAudioEffectAPI.h"
#include "BlueAudioLayerAPI.h"
#include "engine/ICollideable.h"
#include "engine/IEngineSound.h"
#include "tier0/icommandline.h"
#include "networkstringtabledefs.h"
#include <algorithm>
#include <cassert>
#include <limits>
#include <map>
#include <memory>
#include <set>
#include <type_traits>

extern "C" uint32_t __cdecl BlueBridge_RegisterSourceTestInterface(const char *, void *);
void BlueBridge_UnregisterSourceTestInterface(const char *, void *);
BlueSource::EngineServerBase *BlueBridge_GetConfiguredEngineServer();
const ContentSystem *BlueBridge_GetConfiguredServerContent();
BlueAudioContext BlueBridge_GetServerAudioContext();
INetworkStringTableContainer *BlueBridge_GetServerStringTables();
bool BlueBridge_LockServerStringTables(bool locked);
BlueClientHost BlueBridge_GetNativeClientHost();
// 实现在 SourceSoundEmitterProvider.cpp：把 soundscript 名解析成波形与参数。
// Implemented in SourceSoundEmitterProvider.cpp: resolve a soundscript name.
bool BlueBridge_SelectSoundScript(const char *name, char *wave, size_t capacity, float *volume,
                                  int *pitch, int *level, int *channel);

namespace
{
using Result = BlueEntityResult;
void Require(Result result, const char *operation)
{
    if (result != Result::Ok)
        throw std::runtime_error(std::string(operation) +
                                 ": Engine status=" + std::to_string(uint32_t(result)));
}
void SoundLog(const char *message, BlueTier0LogLevel level = BlueTier0LogLevel::Error)
{
    BlueTier0Binding::Get().WriteText(level, "EngineSoundServer", message);
}

const BlueAudioAPI &Audio()
{
    return BlueWorldServiceBinding::Acquire<BlueAudioAPI>("BlueEngine_GetAudioAPI", 1);
}
const BlueAudioChannelAPI &Channels()
{
    return BlueWorldServiceBinding::Acquire<BlueAudioChannelAPI>("BlueEngine_GetAudioChannelAPI", 1);
}

class EngineSoundServer final : public IEngineSound
{
  public:
    EngineSoundServer(BlueSource::EngineServerBase &server, const ContentSystem &content,
                      BlueAudioContext context, bool client=false)
        : m_server(server), m_content(content), m_context(context), m_thread(GetCurrentThreadId()), m_client(client)
    {
    }

    void CheckThread() const
    {
        if (GetCurrentThreadId() != m_thread)
            throw std::runtime_error("EngineSoundServer requires the Source host thread.");
    }

    BlueAudioClipInfo Load(const std::string &name)
    {
        CheckThread();
        // 崩溃报告记录最后尝试的声音资源。
        // The crash report records the last sound resource attempted.
        BlueSource::Crash::SetOperation(name.c_str());
        BlueAudioClipInfo info{};
        info.size = sizeof(info);
        const auto found = Audio().Find(m_context, name.c_str(), &info);
        if (found == Result::Ok)
            return info;
        Require(found == Result::NotReady ? Result::Ok : found, "Find sound clip");
        std::vector<uint8_t> encoded;
        std::string source, error;
        if (!m_content.ReadFile("sound/" + name, encoded, source, error))
            throw std::runtime_error("Cannot read sound/" + name + ": " + error);
        if (encoded.empty() || encoded.size() > 64u * 1024u * 1024u)
            throw std::runtime_error("Encoded sound size is invalid.");
        BlueSource::SoundFile::Loop loop;
        try { loop=BlueSource::SoundFile::ReadLoop(encoded); }
        catch(const std::exception& failure)
        {
            throw std::runtime_error("sound/"+name+": "+failure.what()+"; bytes="+std::to_string(encoded.size())+
                "; RIFF="+std::to_string(encoded.size()>=8?BlueSource::SoundFile::U32(encoded.data()+4):0));
        }
        Require(Audio().Load(m_context, name.c_str(), encoded.data(), uint32_t(encoded.size()),
                             loop.enabled ? 1u : 0u, loop.begin, loop.end, &info),
                "Decode sound into Engine PCM");
        return info;
    }

    std::string SentenceKey(int index)
    {
        return "$sentence/" + std::to_string(index);
    }

    int SentenceIndex(const char *sample)
    {
        if (!sample || sample[0] != '!')
            return -1;
        if (!sample[1])
            throw std::runtime_error("Empty sentence reference.");
        char *end = nullptr;
        const long numeric = std::strtol(sample + 1, &end, 10);
        if (end != sample + 1 && !*end)
        {
            if (numeric < 0 || numeric > INT_MAX)
                throw std::runtime_error("Sentence index exceeds range.");
            return int(numeric);
        }
        const int index = m_server.SentenceIndexFromName(sample + 1);
        if (index < 0)
            throw std::runtime_error("Unknown sentence name.");
        return index;
    }

    BlueAudioClipInfo BuildSentence(int index)
    {
        CheckThread();
        if (index < 0 || !m_server.Sentences())
            throw std::runtime_error("Sentence catalog is not available.");
        const auto key = SentenceKey(index);
        BlueAudioClipInfo info{};
        info.size = sizeof(info);
        const auto found = Audio().Find(m_context, key.c_str(), &info);
        if (found == Result::Ok)
            return info;
        Require(found == Result::NotReady ? Result::Ok : found, "Find sentence PCM");
        const auto words = BlueSource::Vox::Decode(m_server.Sentences()->Payload(index));
        std::vector<BlueAudioSegment> segments;
        for (const auto &word : words)
        {
            Load(word.clip);
            segments.push_back({word.clip.c_str(), word.begin, word.end, word.volume, word.speed});
        }
        Require(
            Channels().Sequence(m_context, key.c_str(), segments.data(), uint32_t(segments.size()), &info),
            "Build actual sentence PCM");
        return info;
    }

    bool PrecacheSound(const char *sample, bool preload, bool ui) override
    {
        try
        {
            CheckThread();
            const int sentence = SentenceIndex(sample);
            std::string key;
            if (sentence >= 0)
            {
                BuildSentence(sentence);
                key = SentenceKey(sentence);
            }
            else
            {
                key = BlueSource::SoundFile::ParseName(sample).key;
                Load(key);
            }
            uint32_t pinned = 0;
            if (sentence >= 0)
            {
                Require(Channels().Cache(m_context, key.c_str(), 1, &pinned), "Pin precached sentence");
                return pinned != 0;
            }
            auto *tables = BlueBridge_GetServerStringTables();
            if (!tables)
                throw std::runtime_error("Server string tables are not initialized.");
            // 保留样本控制前缀；它们也是 Source 传输名称的一部分。
            // Preserve control prefixes in the SDK-visible precache table.
            const bool locked = BlueBridge_LockServerStringTables(false);
            struct Guard
            {
                bool value;
                ~Guard()
                {
                    BlueBridge_LockServerStringTables(value);
                }
            } guard{locked};
            auto *table = tables->FindTable("soundprecache");
            if (!table)
                table = tables->CreateStringTableEx("soundprecache", MAX_SOUNDS, 0, 0, true);
            if (!table)
                throw std::runtime_error("Cannot create soundprecache table.");
            if (!table->GetNumStrings())
                table->AddString(true, "");
            const uint8_t flags = preload ? 1u : 0u;
            const int index = table->AddString(true, sample, sizeof(flags), &flags);
            if (index <= 0)
                throw std::runtime_error("Sound precache table is full or rejected its entry.");
            Require(Channels().Cache(m_context, key.c_str(), 1, &pinned), "Pin precached sound");
            (void)ui; // Server-side hint; spatialization is selected by each emission.
            return index > 0 && pinned != 0;
        }
        catch (const std::exception &error)
        {
            SoundLog(error.what());
            return false;
        }
    }

    bool IsSoundPrecached(const char *sample) override
    {
        try
        {
            CheckThread();
            const int sentence = SentenceIndex(sample);
            const auto key =
                sentence >= 0 ? SentenceKey(sentence) : BlueSource::SoundFile::ParseName(sample).key;
            uint32_t pinned = 0;
            const auto result = Channels().Cache(m_context, key.c_str(), 0, &pinned);
            if (result == Result::NotReady)
                return false;
            Require(result, "Query sound precache");
            return pinned != 0;
        }
        catch (const std::exception &error)
        {
            SoundLog(error.what());
            return false;
        }
    }

    void PrefetchSound(const char *sample) override
    {
        // 同步预热是有效的预取实现；失败会记录实际资源/解码错误。
        // Synchronous warmup is valid prefetching; do not pin or claim precaching.
        CheckThread();
        const int sentence = SentenceIndex(sample);
        if (sentence >= 0)
            BuildSentence(sentence);
        else
            Load(BlueSource::SoundFile::ParseName(sample).key);
    }

    float GetSoundDuration(const char *sample) override
    {
        try
        {
            const int sentence = SentenceIndex(sample);
            const auto info =
                sentence >= 0 ? BuildSentence(sentence) : Load(BlueSource::SoundFile::ParseName(sample).key);
            return float(info.seconds);
        }
        catch (const std::exception &error)
        {
            SoundLog(error.what());
            return 0;
        }
    }

    Vector OwnerPosition(int entity)
    {
        auto *edict = m_server.Entities().At(entity);
        if (!edict || edict->IsFree())
            throw std::runtime_error("Sound emitter edict is invalid.");
        auto *unknown = edict->GetUnknown();
        auto *collision = unknown ? unknown->GetCollideable() : nullptr;
        if (collision)
            return collision->GetCollisionOrigin();
        if (entity == 0)
            return Vector(0, 0, 0);
        throw std::runtime_error("Sound emitter has no real collideable transform.");
    }

    std::vector<BlueHostClient> Recipients(IRecipientFilter &filter)
    {
        const int count = filter.GetRecipientCount();
        if (count < 0 || count > m_server.Entities().MaxClients())
            throw std::runtime_error("Invalid sound recipient count.");
        std::vector<BlueHostClient> recipients;
        for (int index = 0; index < count; ++index)
        {
            const int entity = filter.GetRecipientIndex(index);
            if (entity < 1 || entity > m_server.Entities().MaxClients())
                throw std::runtime_error("Sound recipient is not a player index.");
            BlueHostClientInfo peer{};
            peer.size = sizeof(peer);
            Require(BlueGameHostBinding::Get().ReadClient(BlueBridge_GetGameHost(), entity - 1, &peer),
                    "Read actual sound recipient");
            if (!(peer.flags & BLUE_HOST_CLIENT_FAKE))
            {
                if (!(peer.flags & BLUE_HOST_CLIENT_LOCAL))
                    throw std::runtime_error(
                        "Remote sound recipient requires a real sound packet transport.");
                recipients.push_back(peer.client);
            }
        }
        return recipients;
    }

    void Play(IRecipientFilter &filter, int entity, int channel, const std::string &clip, bool omni,
              float volume, float attenuation, int flags, int pitch, int dsp, const Vector *origin,
              const Vector *direction, CUtlVector<Vector> *origins, bool update, float time, int speaker, bool spatialStereo=false,uint32_t stereoLayers=0)
    {
        CheckThread();
        constexpr int allowed = SND_CHANGE_VOL | SND_CHANGE_PITCH | SND_STOP | SND_SPAWNING | SND_DELAY |
                                SND_STOP_LOOPING | SND_SHOULDPAUSE | SND_IGNORE_PHONEMES | SND_IGNORE_NAME |
                                SND_DO_NOT_OVERWRITE_EXISTING_ON_CHANNEL;
        if (flags & ~allowed || dsp != 0 || speaker >= 0)
            throw std::runtime_error("Speaker/phoneme DSP sound processing is not connected.");
        if (channel < CHAN_REPLACE || channel > 255)
            throw std::runtime_error("Sound channel exceeds the SDK encoding range.");
        // SDK 使用负数表示客户端本地玩家/UI，并非无效 edict 索引。
        // Negative SDK sound sources identify local-player/UI emitters, not invalid edicts.
        if (entity == SOUND_FROM_UI_PANEL)
        {
            entity = SOUND_FROM_WORLD;
            omni = true;
            update = false;
        }
        else if (entity == SOUND_FROM_LOCAL_PLAYER)
        {
            const auto& clients = BlueWorldServiceBinding::Acquire<BlueClientHostAPI>(
                "BlueEngine_GetClientHostAPI", 1);
            BlueClientStatus local{sizeof(local)};
            Require(clients.Read(BlueBridge_GetNativeClientHost(), &local), "Resolve local sound player");
            entity = int(local.localPlayer);
        }
        auto *edict = m_server.Entities().At(entity);
        if (!edict || edict->IsFree())
            throw std::runtime_error("Sound references an invalid entity.");
        const auto owner = m_server.Entities().BlueHandleOf(edict);
        auto recipients = Recipients(filter);
        // An empty SDK filter is authoritative: prediction rules deliberately
        // remove the local player during replay and on the server echo path.
        // Reintroducing that player here duplicates already predicted sounds.
        if (recipients.empty() && !filter.IsInitMessage() && !(flags & SND_SPAWNING))
        {
            if (CommandLine()->CheckParm("-blue_sound_trace"))
                SoundLog((std::string("[SoundTimeline] filtered clip=") + clip +
                          " role=" + (m_client?"client":"server") + " entity=" + std::to_string(entity) +
                          " channel=" + std::to_string(channel)).c_str(), BlueTier0LogLevel::Info);
            return;
        }
        if (flags & (SND_STOP | SND_STOP_LOOPING | SND_CHANGE_VOL | SND_CHANGE_PITCH))
        {
            BlueAudioChannelControl control{};
            control.size = sizeof(control);
            control.owner = owner;
            control.channel = channel;
            control.clip = flags & SND_IGNORE_NAME ? nullptr : clip.c_str();
            if (flags & SND_STOP)
                control.flags |= BLUE_AUDIO_STOP;
            else if (flags & SND_STOP_LOOPING)
                control.flags |= BLUE_AUDIO_EXIT_LOOP;
            else
            {
                if (flags & SND_CHANGE_VOL)
                    control.flags |= BLUE_AUDIO_VOLUME;
                if (flags & SND_CHANGE_PITCH)
                    control.flags |= BLUE_AUDIO_PITCH;
            }
            control.volume = volume;
            control.pitch = pitch / 100.f;
            const auto result=Channels().Control(m_context,&control);
            // SDK 的 void 控制调用允许目标声道已结束或尚未开始；不把它报告成播放成功。
            // SDK void controls may target an absent/finished voice; this does not imply playback.
            if(result!=Result::NotReady)Require(result,"Control actual sound channel");
            return;
        }
        const Vector ownerOrigin = OwnerPosition(entity);
        const Vector position = origin ? *origin : ownerOrigin;
        if (!std::isfinite(time))
            throw std::runtime_error("Sound time is not finite.");
        BlueAudioChannelEmission emission{};
        emission.size = sizeof(emission);
        if(spatialStereo) emission.flags |= BLUE_AUDIO_SPATIAL_STEREO;
        emission.owner = owner;
        emission.channel = channel == CHAN_REPLACE ? 0 : channel;
        emission.clip = clip.c_str();
        emission.recipients = recipients.data();
        emission.recipientCount = uint32_t(recipients.size());
        emission.volume = volume;
        emission.pitch = pitch / 100.f;
        emission.attenuation = omni ? 0.f : attenuation;
        emission.delay = time > 0 ? (std::max)(0.f, time - m_server.Globals()->curtime) : 0.f;
        if (filter.IsInitMessage() || flags & SND_SPAWNING)
            emission.flags |= BLUE_AUDIO_INITIAL;
        if (flags & SND_SHOULDPAUSE)
            emission.flags |= BLUE_AUDIO_PAUSABLE;
        if (flags & SND_DO_NOT_OVERWRITE_EXISTING_ON_CHANNEL)
            emission.flags |= BLUE_AUDIO_KEEP_CHANNEL;
        if (update && entity != 0)
            emission.flags |= BLUE_AUDIO_FOLLOW_OWNER;
        if (channel == CHAN_REPLACE)
            emission.flags |= BLUE_AUDIO_REPLACE_SAMPLE;
        for (int axis = 0; axis < 3; ++axis)
        {
            const float sign = axis == 1 ? -1.f : 1.f;
            emission.position[axis] = position[axis] * sign;
            emission.ownerPosition[axis] = ownerOrigin[axis] * sign;
        }
        // pUtlVecOrigins 是输出集合，追加实际发射位置，不把它当作多声源输入。
        // The SDK origins vector is an output accumulator, not input emitters.
        uint64_t voice = 0;
        if(stereoLayers){
            BlueAudioLayerEmission layers{};layers.size=sizeof(layers);layers.sound=&emission;
            layers.mode=BlueAudioLayerMode(stereoLayers);layers.farDistance=attenuation>0?1000.f/attenuation:1024.f;
            Vector facing(1,0,0);
            if(direction)facing=*direction;
            else if(auto *unknown=edict->GetUnknown())if(auto *collision=unknown->GetCollideable()){
                const auto a=collision->GetCollisionAngles();constexpr float r=3.14159265358979323846f/180;
                facing.Init(std::cos(a.x*r)*std::cos(a.y*r),std::cos(a.x*r)*std::sin(a.y*r),-std::sin(a.x*r));
            }
            const float length=facing.Length();if(length>1e-6f)facing/=length;
            for(int i=0;i<3;++i)layers.direction[i]=facing[i]*(i==1?-1.f:1.f);
            Require(BlueWorldServiceBinding::Acquire<BlueAudioLayerAPI>("BlueEngine_GetAudioLayerAPI",1).Emit(m_context,&layers,&voice),"Emit encoded stereo layers");
        }else Require(Channels().Emit(m_context, &emission, &voice), "Emit actual recipient-filtered sound");
        if (CommandLine()->CheckParm("-blue_sound_trace"))
            SoundLog((std::string("[SoundTimeline] played clip=") + clip +
                      " role=" + (m_client?"client":"server") + " entity=" + std::to_string(entity) +
                      " channel=" + std::to_string(channel) +
                      " voice=" + std::to_string(voice)).c_str(), BlueTier0LogLevel::Info);
        if (origins && voice)
            origins->AddToTail(position);
        // 当前普通样本为全向声源；方向不用于无锥体样本。
        // Ordinary samples are omnidirectional sources without a cone model.
        (void)direction;
    }

    void EmitSound(IRecipientFilter &filter, int entity, int channel, const char *sample, float volume,
                   float attenuation, int flags, int pitch, int dsp, const Vector *origin,
                   const Vector *direction, CUtlVector<Vector> *origins, bool update, float time,
                   int speaker) override
    {
        // 声音资源缺失不能让调用栈崩溃：记一次日志并静默跳过本次播放。
        // A missing sound must never unwind through SDK frames: log once and skip.
        BlueSource::Crash::SetOperation(sample ? sample : "(null sound)");

        // 诊断：记录前 200 个不同的声音请求，确认游戏到底在请求什么名字。
        // Diagnostic: record the first 200 distinct sound requests so the actual
        // names the game asks for are visible.
        {
            static std::set<std::string> loggedRequests;

            if (sample && loggedRequests.size() < 200 && loggedRequests.insert(sample).second)
                SoundLog((std::string("Sound request: ") + sample).c_str(),
                         BlueTier0LogLevel::Info);
        }

        try
        {
            EmitSoundChecked(filter, entity, channel, sample, volume, attenuation, flags, pitch, dsp,
                             origin, direction, origins, update, time, speaker);
        }
        catch (const std::exception &error)
        {
            SoundLog(error.what(), BlueTier0LogLevel::Warning);
        }
        catch (...)
        {
            SoundLog("Sound emission failed with a non-standard exception.",
                     BlueTier0LogLevel::Warning);
        }
    }

  private:
    void EmitSoundChecked(IRecipientFilter &filter, int entity, int channel, const char *sample,
                          float volume, float attenuation, int flags, int pitch, int dsp,
                          const Vector *origin, const Vector *direction, CUtlVector<Vector> *origins,
                          bool update, float time, int speaker)
    {
        if ((flags & SND_IGNORE_NAME) &&
            (flags & (SND_STOP | SND_STOP_LOOPING | SND_CHANGE_VOL | SND_CHANGE_PITCH)))
        {
            Play(filter, entity, channel, "", false, volume, attenuation, flags, pitch, dsp, origin,
                 direction, origins, update, time, speaker);
            return;
        }
        const int sentence = SentenceIndex(sample);
        std::string key;
        bool omni = false, spatialStereo = false;uint32_t stereoLayers=0;
        if (sentence >= 0)
        {
            BuildSentence(sentence);
            key = SentenceKey(sentence);
        }
        else
        {
            // 先按 soundscript 解析：武器/脚步/撞击都用脚本名，直接当路径会静默失败。
            // Resolve soundscript names first: weapons, footsteps and impacts use
            // script names; treating them as paths fails silently.
            char scriptWave[1024] = {};
            float scriptVolume = 0;
            int scriptPitch = 0, scriptLevel = 0, scriptChannel = 0;

            const bool scripted =
                sample && !std::strchr(sample, '/') && !std::strstr(sample, ".wav") &&
                BlueBridge_SelectSoundScript(sample, scriptWave, sizeof(scriptWave), &scriptVolume,
                                             &scriptPitch, &scriptLevel, &scriptChannel);

            if (scripted)
            {
                static std::set<std::string> loggedResolved;

                if (loggedResolved.size() < 200 && loggedResolved.insert(sample).second)
                    SoundLog((std::string("Resolved soundscript ") + sample + " -> " + scriptWave)
                                 .c_str(),
                             BlueTier0LogLevel::Info);

                const auto name = BlueSource::SoundFile::ParseName(scriptWave);
                key = name.key;
                omni = name.omni;
                spatialStereo = name.spatialStereo;
                stereoLayers = name.stereoLayers;
                if (scriptVolume > 0)
                    volume = scriptVolume;
                if (scriptPitch > 0)
                    pitch = scriptPitch;
                if (scriptChannel > 0)
                    channel = scriptChannel;
                if (scriptLevel > 0)
                    attenuation = Attenuation(soundlevel_t(scriptLevel));
                if (!(flags & (SND_STOP | SND_STOP_LOOPING | SND_CHANGE_VOL | SND_CHANGE_PITCH)))
                    Load(key);
            }
            else
            {
                static std::set<std::string> loggedUnresolved;

                if (sample && loggedUnresolved.size() < 100 && loggedUnresolved.insert(sample).second)
                    SoundLog((std::string("Sound file request: ") + sample).c_str(),
                             BlueTier0LogLevel::Info);

                const auto name = BlueSource::SoundFile::ParseName(sample);
                key = name.key;
                omni = name.omni;
                spatialStereo = name.spatialStereo;
                stereoLayers = name.stereoLayers;
                if (!(flags & (SND_STOP | SND_STOP_LOOPING | SND_CHANGE_VOL | SND_CHANGE_PITCH)))
                    Load(key);
            }
        }
        Play(filter, entity, channel, key, omni, volume, attenuation, flags, pitch, dsp, origin, direction,
             origins, update, time, speaker, spatialStereo,stereoLayers);
    }

  public:

    void EmitSound(IRecipientFilter &filter, int entity, int channel, const char *sample, float volume,
                   soundlevel_t level, int flags, int pitch, int dsp, const Vector *origin,
                   const Vector *direction, CUtlVector<Vector> *origins, bool update, float time,
                   int speaker) override
    {
        EmitSound(filter, entity, channel, sample, volume, Attenuation(level), flags, pitch, dsp, origin,
                  direction, origins, update, time, speaker);
    }
    void EmitSentenceByIndex(IRecipientFilter &filter, int entity, int channel, int sentence, float volume,
                             soundlevel_t level, int flags, int pitch, int dsp, const Vector *origin,
                             const Vector *direction, CUtlVector<Vector> *origins, bool update, float time,
                             int speaker) override
    {
        BuildSentence(sentence);
        Play(filter, entity, channel, SentenceKey(sentence), false, volume, Attenuation(level), flags, pitch,
             dsp, origin, direction, origins, update, time, speaker);
    }
    void StopSound(int entity, int channel, const char *sample) override
    {
        CheckThread();
        auto *edict = m_server.Entities().At(entity);
        if (!edict || edict->IsFree())
            return; // Entity already gone / 实体已销毁。
        const int sentence = sample ? SentenceIndex(sample) : -1;
        const auto key =
            sample ? (sentence >= 0 ? SentenceKey(sentence) : BlueSource::SoundFile::ParseName(sample).key)
                   : std::string{};
        BlueAudioChannelControl control{};
        control.size = sizeof(control);
        control.owner = m_server.Entities().BlueHandleOf(edict);
        control.channel = channel;
        control.clip = sample ? key.c_str() : nullptr;
        control.flags = BLUE_AUDIO_STOP;
        Require(Channels().Control(m_context, &control), "Stop entity sound channel");
    }

    static float Attenuation(soundlevel_t input)
    {
        int level = int(input);
        if (level < 0 || level > 511)
            throw std::runtime_error("Invalid sound level.");
        if (level >= 256)
            throw std::runtime_error("GoldSrc compatibility attenuation is not connected.");
        return level == 0 ? 0.f : level > 50 ? 20.f / (level - 50) : 4.f;
    }
    float GetDistGainFromSoundLevel(soundlevel_t level, float distance) override
    {
        if (!std::isfinite(distance) || distance < 0)
            throw std::runtime_error("Invalid sound distance.");
        return 1.f / (1.f + distance * Attenuation(level) / 1000.f);
    }

    void PrecacheSentenceGroup(const char *name) override
    {
        CheckThread();
        if (!m_server.Sentences())
            throw std::runtime_error("Sentence catalog is not bound.");
        for (const int index : m_server.Sentences()->GroupMembers(name))
        {
            try
            {
                BuildSentence(index);
                uint32_t pinned = 0;
                Require(Channels().Cache(m_context, SentenceKey(index).c_str(), 1, &pinned),
                        "Pin sentence group PCM");
            }
            catch(const std::exception& error)
            {
                // 单个可选语音资源损坏不应中断整个关卡；记录真实失败并继续预热其余资源。
                // One failed optional voice must not abort the level or prevent other clips loading.
                const auto message=std::string("Sentence ")+m_server.Sentences()->SentenceName(index)+": "+error.what();
                SoundLog(message.c_str(),BlueTier0LogLevel::Warning);
            }
        }
    }

    // 以下是 SDK 标为客户端专用的入口，不能把服务端对象伪装成客户端音频。
    // Client-only SDK operations are explicitly rejected on this server object.
    [[noreturn]] static void ClientOnly()
    {
        throw std::runtime_error("Client-only audio operation called on IEngineSoundServer003.");
    }
    void StopAllSounds(bool) override
    {
        ClientOnly();
    }
    void EmitAmbientSound(const char *, float, int, int, float) override
    {
        ClientOnly();
    }
    int GetGuidForLastSoundEmitted() override
    {
        ClientOnly();
    }
    bool IsSoundStillPlaying(int) override
    {
        ClientOnly();
    }
    void StopSoundByGuid(int) override
    {
        ClientOnly();
    }
    void SetVolumeByGuid(int, float) override
    {
        ClientOnly();
    }
    void GetActiveSounds(CUtlVector<SndInfo_t> &) override
    {
        ClientOnly();
    }
    void NotifyBeginMoviePlayback() override
    {
        ClientOnly();
    }
    void NotifyEndMoviePlayback() override
    {
        ClientOnly();
    }
    IAudioOutputStream *CreateOutputStream(uint, uint, uint) override
    {
        ClientOnly();
    }
    void DestroyOutputStream(IAudioOutputStream *) override
    {
        ClientOnly();
    }
    void ManualUpdate(const AudioState_t *) override
    {
        ClientOnly();
    }
    void ExtraUpdate() override
    {
        CheckThread();
        Require(Channels().Update(m_context), "Update server audio");
    }
    void SetRoomType(IRecipientFilter &, int room) override
    {
        if (room != 0)
            throw std::runtime_error("Source room DSP requires a preset/EFX adapter.");
    }
    void SetPlayerDSP(IRecipientFilter &filter, int dsp, bool) override
    {
        CheckThread();
        if(dsp!=0&&(dsp<32||dsp>37)){
            SoundLog(("Unsupported listener DSP preset: "+std::to_string(dsp)).c_str(),BlueTier0LogLevel::Warning);return;
        }
        // SDK dsp_presets.txt: 32..37 have a 1.6-second duration and a
        // one-second exponential recovery. 32..34 use a 1000 Hz LP filter;
        // 35..37 add the 3000 Hz shock oscillator. Only numeric Blue controls
        // cross into the native playback service.
        BlueAudioListenerEffect effect{sizeof(effect),1,1,1,0,0,0,0};
        if(dsp){effect.duration=1.6f;effect.fadeSeconds=1;
            if(dsp<=34){effect.gain=.475f;effect.highFrequencyGain=.328f;}
            else{effect.toneHz=3000;effect.toneGain=.175f;}}
        const auto &api=BlueWorldServiceBinding::Acquire<BlueAudioEffectAPI>("BlueEngine_GetAudioEffectAPI",1);
        for(auto client:Recipients(filter))Require(api.Set(m_context,client,&effect),"Set native listener hearing effect");
        if(dsp)SoundLog(("[ListenerDSP] applied preset="+std::to_string(dsp)+" duration=1.6 recovery=1.0").c_str(),BlueTier0LogLevel::Info);
    }

    void Pump()
    {
        CheckThread();
        Require(Audio().Pause(m_context,m_server.IsPaused()?1u:0u),"Synchronize gameplay audio pause");
        uint32_t count = 0;
        const auto result = Channels().Read(m_context, nullptr, 0, &count);
        if (result != Result::Ok && result != Result::BufferTooSmall)
            Require(result, "Count actual sound voices");
        std::vector<BlueAudioChannelVoice> voices(count);
        Require(Channels().Read(m_context, voices.data(), count, &count), "Read actual sound voices");
        std::set<BlueEntityHandle> owners;
        for (uint32_t index = 0; index < count; ++index)
            if (voices[index].flags & BLUE_AUDIO_FOLLOW_OWNER)
                owners.insert(voices[index].owner);
        for (const auto owner : owners)
        {
            int entity = -1;
            for (int index = 0; index < m_server.Entities().Capacity(); ++index)
            {
                const auto *edict = m_server.Entities().At(index);
                if (!edict->IsFree() && m_server.Entities().BlueHandleOf(edict) == owner)
                {
                    entity = index;
                    break;
                }
            }
            if (entity < 0)
            {
                BlueAudioChannelControl stop{};
                stop.size = sizeof(stop);
                stop.owner = owner;
                stop.channel = -1;
                stop.flags = BLUE_AUDIO_STOP;
                Require(Channels().Control(m_context, &stop), "Stop sound owned by removed entity");
                continue;
            }
            const auto origin = OwnerPosition(entity);
            const float converted[]{origin.x, -origin.y, origin.z};
            Require(Channels().Move(m_context, owner, converted), "Follow actual sound emitter transform");
        }
    }

  private:
    BlueSource::EngineServerBase &m_server;
    const ContentSystem &m_content;
    BlueAudioContext m_context;
    DWORD m_thread;
    bool m_client;
};
static_assert(!std::is_abstract_v<EngineSoundServer>);
std::unique_ptr<EngineSoundServer> g_sound, g_clientSound;
} // namespace

bool BlueBridge_InitializeEngineSound()
{
    if (g_sound)
        return true;
    try
    {
        const auto engine = GetModuleHandleW(L"Engine.dll");
        const auto query = engine ? reinterpret_cast<BlueAudioChannelGetAPIFn>(
                                        GetProcAddress(engine, "BlueEngine_GetAudioChannelAPI"))
                                  : nullptr;
        const auto *api = query ? query(1, sizeof(BlueAudioChannelAPI)) : nullptr;
        if (!api || !api->Cache || !api->Emit || !api->Control || !api->Move || !api->Read ||
            !api->Sequence || !api->Update)
            throw std::runtime_error(
                "Rebuild/copy Engine.dll: audio channel API v1 is missing or incomplete.");
        auto *server = BlueBridge_GetConfiguredEngineServer();
        const auto *content = BlueBridge_GetConfiguredServerContent();
        const auto context = BlueBridge_GetServerAudioContext();
        if (!server || !content || !context)
            throw std::runtime_error("Initialize the actual server/audio context first.");
        auto sound = std::make_unique<EngineSoundServer>(*server, *content, context);
        if (BlueBridge_RegisterSourceTestInterface(IENGINESOUND_SERVER_INTERFACE_VERSION, sound.get()) != 1u)
            throw std::runtime_error("Cannot register IEngineSoundServer003 before factory freeze.");
        auto clientSound = std::make_unique<EngineSoundServer>(*server, *content, context, true);
        if (BlueBridge_RegisterSourceTestInterface(IENGINESOUND_CLIENT_INTERFACE_VERSION,
                                                   static_cast<IEngineSound *>(clientSound.get())) != 1u)
        {
            BlueBridge_UnregisterSourceTestInterface(IENGINESOUND_SERVER_INTERFACE_VERSION, sound.get());
            throw std::runtime_error("Cannot register local client audio facade.");
        }
        g_sound = std::move(sound);
        g_clientSound = std::move(clientSound);
        SoundLog(
            "IEngineSoundServer003 registered; actual PCM/channels use the shared Engine OpenAL context.",
            BlueTier0LogLevel::Info);
        return true;
    }
    catch (const std::exception &error)
    {
        SoundLog(error.what());
        return false;
    }
    catch (...)
    {
        SoundLog("Unexpected EngineSoundServer initialization failure.");
        return false;
    }
}
void BlueBridge_ShutdownEngineSound()
{
    if (!g_sound)
        return;
    BlueBridge_UnregisterSourceTestInterface(IENGINESOUND_SERVER_INTERFACE_VERSION, g_sound.get());
    BlueBridge_UnregisterSourceTestInterface(IENGINESOUND_CLIENT_INTERFACE_VERSION,
                                             static_cast<IEngineSound *>(g_clientSound.get()));
    g_clientSound.reset();
    g_sound.reset();
}
void BlueBridge_PumpEngineSound()
{
    if (g_sound)
        g_sound->Pump();
}
