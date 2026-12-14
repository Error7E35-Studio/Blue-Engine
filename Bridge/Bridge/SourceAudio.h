// Copyright (c) 2026 Error7E35 Studio (Blue Engine contributions).
// See the repository LICENSE.txt for Blue Engine licensing terms.

#pragma once
#include "../../Blue Engine Core/Engine/BlueAudioAPI.h"
#include "ContentSystem.h"
#include "SourceGameHostBinding.h"
#include "SourceServerTransmission.h"
#include "SourceSoundFile.h"
#include "soundflags.h"
#include <cmath>
#include <string>
#include <vector>

namespace BlueSource
{
// ABI/content conversion only. Engine owns decoded PCM, voices, envelopes and playback.
class ServerAudio final
{
  public:
    // 返回共享的 Blue 上下文，不暴露后端对象或 SDK 类型。
    // Share the native context without exposing backend objects or SDK types.
    BlueAudioContext Context() const noexcept
    {
        return m_context;
    }
    bool Bind()
    {
        if (m_context)
            return false;
        const auto r = API().Create(BlueBridge_GetGameHost(), &m_context);
        return r == BlueEntityResult::Ok;
    }
    void Unbind()
    {
        if (m_context)
        {
            Need(API().Destroy(m_context), "Destroy audio context");
            m_context = 0;
        }
    }
    void ResetLevel()
    {
        if (m_context)
            Need(API().ResetLevel(m_context), "Reset level audio");
    }
    void Emit(const ContentSystem &content, EdictStore &edicts, int entity, const Vector &position,
              const char *sample, float volume, soundlevel_t level, int flags, int pitch, float delay)
    {
        try
        {
            if (!m_context)
                throw std::runtime_error("Ambient audio is not bound.");
            auto *source = edicts.At(entity);
            if (!source || source->IsFree())
                throw std::runtime_error("Ambient sound references an invalid edict.");
            const auto emitter = edicts.BlueHandleOf(source);
            const auto name = SoundFile::ParseName(sample);
            if (flags & SND_STOP)
            {
                Need(API().Stop(m_context, emitter, name.key.c_str(), 0), "Stop ambient sound");
                return;
            }
            if (flags & SND_STOP_LOOPING)
            {
                Need(API().Stop(m_context, emitter, name.key.c_str(), 1), "Finish ambient loop");
                return;
            }
            constexpr int supported = SND_CHANGE_VOL | SND_CHANGE_PITCH | SND_SPAWNING | SND_DELAY |
                                      SND_SHOULDPAUSE | SND_IGNORE_PHONEMES;
            if (flags & ~supported)
                throw std::runtime_error("Unsupported ambient sound flags.");
            if (int(level) < 0 || int(level) > 255)
                throw std::runtime_error(
                    "Legacy encoded sound levels need a separate attenuation conversion.");
            BlueAudioClipInfo clip{};
            clip.size = sizeof(clip);
            const auto found = API().Find(m_context, name.key.c_str(), &clip);
            if (found == BlueEntityResult::NotReady)
            {
                std::vector<uint8_t> encoded;
                std::string sourcePath, error;
                if (!content.ReadFile("sound/" + name.key, encoded, sourcePath, error))
                    throw std::runtime_error("Cannot read sound/" + name.key + ": " + error);
                if (encoded.empty() || encoded.size() > 64u * 1024 * 1024)
                    throw std::runtime_error("Ambient sound exceeds the encoded-file limit.");
                const auto loop = SoundFile::ReadLoop(encoded);
                Need(API().Load(m_context, name.key.c_str(), encoded.data(), uint32_t(encoded.size()),
                                loop.enabled ? 1u : 0u, loop.begin, loop.end, &clip),
                     "Decode ambient sound");
            }
            else
                Need(found, "Find decoded ambient sound");
            BlueAudioEmission e{};
            e.size = sizeof(e);
            e.emitter = emitter;
            e.clip = name.key.c_str();
            e.changeVolume = (flags & SND_CHANGE_VOL) ? 1u : 0u;
            e.changePitch = (flags & SND_CHANGE_PITCH) ? 1u : 0u;
            e.initial = (flags & SND_SPAWNING) ? 1u : 0u;
            e.shouldPause = (flags & SND_SHOULDPAUSE) ? 1u : 0u;
            // Source Z-up -> Blue Z-up: reflect Y at the API boundary.
            e.position[0] = position.x;
            e.position[1] = -position.y;
            e.position[2] = position.z;
            e.volume = volume;
            e.pitch = float(pitch) / 100.f;
            e.delay = delay;
            e.attenuation = (name.omni || level == SNDLVL_NONE)
                                ? 0.f
                                : (int(level) > 50 ? 20.f / (int(level) - 50) : 4.f);
            Need(API().Emit(m_context, &e), "Queue ambient sound");
        }
        catch (const std::exception &error)
        {
            Warn(error.what());
        }
    }
    void Fade(EdictStore &edicts, const edict_t *player, float percent, float out, float hold, float in)
    {
        try
        {
            const int index = edicts.IndexOf(player);
            if (!m_context || index < 1 || index > edicts.MaxClients())
                throw std::runtime_error("FadeClientVolume requires an actual player edict.");
            BlueHostClientInfo peer{};
            peer.size = sizeof(peer);
            Need(BlueGameHostBinding::Get().ReadClient(BlueBridge_GetGameHost(), index - 1, &peer),
                 "Read fade recipient");
            Need(API().Fade(m_context, peer.client, percent, out, hold, in), "Fade client volume");
        }
        catch (const std::exception &error)
        {
            Warn(error.what());
        }
    }
    void Update(ServerTransmission &transmission, int maxClients, bool paused)
    {
        if (!m_context)
            return;
        BlueAudioListener listener{};
        listener.size = sizeof(listener);
        for (int slot = 0; slot < maxClients; ++slot)
        {
            BlueHostClientInfo peer{};
            Vector ear;
            QAngle angles;
            if (!transmission.ListenerPose(slot, peer, ear, angles))
                continue;
            listener.active = 1;
            listener.client = peer.client;
            listener.position[0] = ear.x;
            listener.position[1] = -ear.y;
            listener.position[2] = ear.z;
            const float k = 0.017453292519943295f;
            const float sy = std::sin(angles.y * k), cy = std::cos(angles.y * k);
            const float sp = std::sin(angles.x * k), cp = std::cos(angles.x * k);
            const float sr = std::sin(angles.z * k), cr = std::cos(angles.z * k);
            listener.right[0] = -sr * sp * cy + cr * sy;
            listener.right[1] = sr * sp * sy + cr * cy;
            listener.right[2] = -sr * cp;
            listener.forward[0] = cp * cy;
            listener.forward[1] = -cp * sy;
            listener.forward[2] = -sp;
            listener.up[0] = cr * sp * cy + sr * sy;
            listener.up[1] = -cr * sp * sy + sr * cy;
            listener.up[2] = cr * cp;
            break; // The current Engine output represents one local listener.
        }
        Need(API().Listener(m_context, &listener), "Update actual audio listener");
        Need(API().Pause(m_context, paused ? 1u : 0u), "Update audio pause state");
    }
    // Actual decoded clip duration; complex VOX control parameters are rejected.
    float SentenceDuration(const ContentSystem &content, const char *definition)
    {
        if (!definition || !*definition)
            return 0.f;
        std::string text(definition);
        double seconds = 0;
        std::string folder = "vox/";
        size_t offset = 0;
        while (offset < text.size())
        {
            while (offset < text.size() && uint8_t(text[offset]) <= 32)
                ++offset;
            if (offset == text.size())
                break;
            if (text[offset] == '(')
                throw std::runtime_error(
                    "SentenceLength requires the VOX parameter mixer for this definition.");
            auto end = text.find_first_of(" \t\r\n", offset);
            if (end == std::string::npos)
                end = text.size();
            auto word = text.substr(offset, end - offset);
            offset = end;
            if (word.find_first_of("()") != std::string::npos)
                throw std::runtime_error("Parameterized VOX duration is not available.");
            const auto slash = word.find_last_of('/');
            if (slash != std::string::npos)
            {
                folder = word.substr(0, slash + 1);
                word = word.substr(slash + 1);
            }
            if (word.empty())
                continue;
            std::string key = folder + word;
            if (key.find_last_of('.') == std::string::npos)
                key += ".wav";
            const auto name = SoundFile::ParseName(key.c_str());
            BlueAudioClipInfo clip{};
            clip.size = sizeof(clip);
            auto status = API().Find(m_context, name.key.c_str(), &clip);
            if (status == BlueEntityResult::NotReady)
            {
                std::vector<uint8_t> bytes;
                std::string source, error;
                if (!content.ReadFile("sound/" + name.key, bytes, source, error))
                    throw std::runtime_error(error);
                if (bytes.empty() || bytes.size() > 64u * 1024 * 1024)
                    throw std::runtime_error("Sentence clip size is invalid.");
                const auto loop = SoundFile::ReadLoop(bytes);
                Need(API().Load(m_context, name.key.c_str(), bytes.data(), uint32_t(bytes.size()),
                                loop.enabled ? 1 : 0, loop.begin, loop.end, &clip),
                     "Decode sentence clip");
            }
            else
                Need(status, "Find sentence clip");
            seconds += clip.seconds;
        }
        return float(seconds);
    }

  private:
    static const BlueAudioAPI &API()
    {
        const auto &a = BlueWorldServiceBinding::Acquire<BlueAudioAPI>("BlueEngine_GetAudioAPI", 1);
        if (!a.Create || !a.Destroy || !a.Load || !a.Find || !a.Emit || !a.Stop || !a.Listener || !a.Fade ||
            !a.Pause || !a.ResetLevel || !a.ReadStatus)
            BlueTier0Binding::Fail("Incomplete Engine audio API.");
        return a;
    }
    static void Need(BlueEntityResult r, const char *operation)
    {
        if (r != BlueEntityResult::Ok)
            throw std::runtime_error(std::string(operation) +
                                     ": Engine status=" + std::to_string(uint32_t(r)));
    }
    static void Warn(const char *text)
    {
        BlueTier0Binding::Get().WriteText(BlueTier0LogLevel::Warning, "SourceAudio", text);
    }
    BlueAudioContext m_context = 0;
};
} // namespace BlueSource
