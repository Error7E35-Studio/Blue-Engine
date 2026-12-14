// Copyright (c) 2026 Error7E35 Studio
// See the repository LICENSE.txt for Blue Engine licensing terms.

#include "BlueAudioAPI.h"
#include "BlueUIAudioAPI.h"
#include "BlueAudioChannelAPI.h"
#include "BlueAudioEffectAPI.h"
#include "BlueAudioLayerAPI.h"
#include "BlueWorldServicesInternal.h"
#ifndef NOMINMAX
#define NOMINMAX
#endif
#define WIN32_LEAN_AND_MEAN
#include "BlueOpenALBackend.h"
#include <Windows.h>
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstring>
#include <map>
#include <memory>
#include <mfapi.h>
#include <mfidl.h>
#include <mfreadwrite.h>
#include <mutex>
#include <new>
#include <shlwapi.h>
#include <string>
#include <vector>
#include <wrl/client.h>
#pragma comment(lib, "ole32.lib")
#pragma comment(lib, "shlwapi.lib")
#pragma comment(lib, "mfuuid.lib")
extern "C" const BlueGameHostAPI *__cdecl BlueEngine_GetGameHostAPI(uint32_t, uint32_t);
namespace
{
using R = BlueEntityResult;
using Microsoft::WRL::ComPtr;
constexpr uint64_t Budget = 256ull * 1024 * 1024;
constexpr uint64_t EncodedBudget = 256ull * 1024 * 1024;
struct Failure
{
    HRESULT value;
};
void HR(HRESULT hr)
{
    if (FAILED(hr))
        throw Failure{hr};
}
struct COM
{
    HRESULT result = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    COM()
    {
        if (FAILED(result) && result != RPC_E_CHANGED_MODE)
            throw Failure{result};
    }
    ~COM()
    {
        if (SUCCEEDED(result))
            CoUninitialize();
    }
};
// Load media libraries after COM initialization, never as Engine.dll dependencies.
// Missing Windows media components therefore report an audio service failure.
struct Media
{
    HMODULE platform = nullptr, reader = nullptr;
    decltype(&MFStartup) Startup = nullptr;
    decltype(&MFShutdown) Shutdown = nullptr;
    decltype(&MFCreateMFByteStreamOnStream) ByteStream = nullptr;
    decltype(&MFCreateMediaType) MediaType = nullptr;
    decltype(&MFCreateSourceReaderFromByteStream) SourceReader = nullptr;
    bool started = false;
    template <class T> static T Symbol(HMODULE module, const char *name)
    {
        auto p = reinterpret_cast<T>(GetProcAddress(module, name));
        if (!p)
            throw Failure{HRESULT_FROM_WIN32(ERROR_PROC_NOT_FOUND)};
        return p;
    }
    void Open()
    {
        if (started)
            return;
        try
        {
            platform = LoadLibraryExW(L"mfplat.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
            if (!platform)
                throw Failure{HRESULT_FROM_WIN32(GetLastError())};
            reader = LoadLibraryExW(L"mfreadwrite.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
            if (!reader)
                throw Failure{HRESULT_FROM_WIN32(GetLastError())};
            Startup = Symbol<decltype(Startup)>(platform, "MFStartup");
            Shutdown = Symbol<decltype(Shutdown)>(platform, "MFShutdown");
            ByteStream = Symbol<decltype(ByteStream)>(platform, "MFCreateMFByteStreamOnStream");
            MediaType = Symbol<decltype(MediaType)>(platform, "MFCreateMediaType");
            SourceReader = Symbol<decltype(SourceReader)>(reader, "MFCreateSourceReaderFromByteStream");
            HR(Startup(MF_VERSION, MFSTARTUP_FULL));
            started = true;
        }
        catch (...)
        {
            Close();
            throw;
        }
    }
    void Close()
    {
        if (started)
            Shutdown();
        started = false;
        if (reader)
            FreeLibrary(reader);
        if (platform)
            FreeLibrary(platform);
        reader = platform = nullptr;
    }
};
double Now()
{
    return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count();
}
std::string Key(const char *input)
{
    if (!input)
        throw Failure{E_INVALIDARG};
    size_t n = 0;
    while (n <= 1023 && input[n])
        ++n;
    if (!n || n > 1023)
        throw Failure{E_INVALIDARG};
    return {input, n};
}
bool Finite3(const float *v)
{
    return std::isfinite(v[0]) && std::isfinite(v[1]) && std::isfinite(v[2]);
}
struct Clip
{
    uint32_t rate = 0, channels = 0;
    uint64_t frames = 0, loopBegin = 0, loopEnd = 0, age = 0;
    bool looped = false, pinned = false;
    std::vector<uint8_t> pcm;
    std::vector<uint8_t> encoded;
};
struct Emission
{
    // 普通环境音与声道音效共用实际 voice 容器。
    // Ambient and channel playback share the same real voice container.
    bool managed = false;
    uint64_t owner = 0;
    int32_t channel = 0;
    uint32_t channelFlags = 0;
    float offset[3]{};
    std::vector<BlueHostClient> recipients;
    uint64_t emitter = 0;
    std::string name;
    std::shared_ptr<Clip> clip;
    float position[3]{}, volume = 1, pitch = 1, attenuation = 0;
    double start = 0;
    bool initial = false, started = false, shouldPause = false, stopLoop = false;
    ALuint voice = 0,secondVoice=0;
    uint32_t layerMode=0;
    float layerDirection[3]{},nearDistance=0,farDistance=1024,lastDistance=0;
    bool distanceReady=false;
    BlueAudioImpl::OpenALBackend *backend = nullptr;
    ~Emission()
    {
        ReleaseVoice();
    }
    void ReleaseVoice()
    {
        if(secondVoice){backend->Release(secondVoice);secondVoice=0;}
        if (voice)
        {
            backend->Release(voice);
            voice = 0;
        }
    }
};
struct Envelope
{
    float from = 1, target = 1, out = 0, hold = 0, in = 0;
    double start = 0;
    bool armed = false;
    float Value(double now) const
    {
        if (!armed)
            return 1;
        double t = (std::max)(0.0, now - start);
        if (out > 0 && t < out)
            return from + (target - from) * float(t / out);
        t -= out;
        if (t < hold)
            return target;
        t -= hold;
        if (in > 0 && t < in)
            return target + (1 - target) * float(t / in);
        return 1;
    }
};
struct Context
{
    uint64_t host = 0, age = 0, nextVoice = 1;
    double lastTick = Now();
    uint32_t lastError = 0;
    bool paused = false;
    bool ui = false; // 非空间菜单上下文。 / Non-spatial menu context.
    BlueAudioListener listener{};
    BlueAudioListenerEffect effect{sizeof(BlueAudioListenerEffect),0,1,1,0,0,0,0};
    BlueHostClient effectClient=0;
    float effectElapsed=0;
    std::map<uint64_t, Envelope> fades;
    BlueAudioImpl::OpenALBackend backend;
    std::map<std::string, std::shared_ptr<Clip>> clips;
    std::map<std::pair<uint64_t, std::string>, std::unique_ptr<Emission>> emitters;
    double retry = 0;
    ~Context()
    {
        emitters.clear();
    }
};
struct StoreType
{
    std::mutex mutex;
    float masterGain = 1, musicGain = 1;
    uint64_t next = 1;
    Media media;
    std::map<uint64_t, std::unique_ptr<Context>> contexts;
};
StoreType &Store()
{
    static StoreType s;
    return s;
}
const BlueGameHostAPI &Hosts()
{
    return *BlueEngine_GetGameHostAPI(1, sizeof(BlueGameHostAPI));
}
Context *Get(uint64_t id)
{
    auto i = Store().contexts.find(id);
    return i == Store().contexts.end() ? nullptr : i->second.get();
}
template <class F> R Call(uint64_t id, F &&f) noexcept
{
    try
    {
        std::lock_guard<std::mutex> lock(Store().mutex);
        return f();
    }
    catch (const Failure &e)
    {
        std::lock_guard<std::mutex> lock(Store().mutex);
        if (auto *c = Get(id))
            c->lastError = uint32_t(e.value);
        return e.value == E_INVALIDARG ? R::InvalidArgument
                                       : (e.value == E_OUTOFMEMORY ? R::AllocationFailed : R::InternalError);
    }
    catch (const BlueAudioImpl::OpenALError &e)
    {
        std::lock_guard<std::mutex> lock(Store().mutex);
        if (auto *c = Get(id))
            c->lastError = e.code;
        return R::InternalError;
    }
    catch (const std::bad_alloc &)
    {
        return R::AllocationFailed;
    }
    catch (...)
    {
        return R::InternalError;
    }
}
R Client(const Context &c, uint64_t id)
{
    BlueGameHostInfo h{};
    h.size = sizeof(h);
    auto r = Hosts().ReadHost(c.host, &h);
    if (r != R::Ok)
        return r;
    for (uint32_t n = 0; n < h.maxClients; ++n)
    {
        BlueHostClientInfo p{};
        p.size = sizeof(p);
        r = Hosts().ReadClient(c.host, n, &p);
        if (r == R::NotReady)
            continue;
        if (r != R::Ok)
            return r;
        if (p.client == id)
            return (p.flags & BLUE_HOST_CLIENT_LOCAL) && !(p.flags & BLUE_HOST_CLIENT_FAKE) ? R::Ok
                                                                                            : R::NotReady;
    }
    return R::InvalidHandle;
}
BlueAudioClipInfo Info(const Clip &c)
{
    return {sizeof(BlueAudioClipInfo), c.rate, c.channels, c.looped ? 1u : 0u, c.frames, c.frames*c.channels*4,
            double(c.frames) / c.rate};
}
std::shared_ptr<Clip> Decode(const uint8_t *bytes, uint32_t count, uint32_t looped, uint64_t begin,
                             uint64_t end)
{
    COM apartment;
    ComPtr<IStream> stream;
    stream.Attach(SHCreateMemStream(bytes, count));
    if (!stream)
        throw Failure{E_OUTOFMEMORY};
    auto &media = Store().media;
    ComPtr<IMFByteStream> byteStream;
    HR(media.ByteStream(stream.Get(), &byteStream));
    ComPtr<IMFSourceReader> reader;
    HR(media.SourceReader(byteStream.Get(), nullptr, &reader));
    HR(reader->SetStreamSelection(MF_SOURCE_READER_ALL_STREAMS, FALSE));
    HR(reader->SetStreamSelection(MF_SOURCE_READER_FIRST_AUDIO_STREAM, TRUE));
    ComPtr<IMFMediaType> desired;
    HR(media.MediaType(&desired));
    HR(desired->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Audio));
    HR(desired->SetGUID(MF_MT_SUBTYPE, MFAudioFormat_Float));
    HR(reader->SetCurrentMediaType(MF_SOURCE_READER_FIRST_AUDIO_STREAM, nullptr, desired.Get()));
    ComPtr<IMFMediaType> format;
    HR(reader->GetCurrentMediaType(MF_SOURCE_READER_FIRST_AUDIO_STREAM, &format));
    auto clip = std::make_shared<Clip>();
    HR(format->GetUINT32(MF_MT_AUDIO_SAMPLES_PER_SECOND, &clip->rate));
    HR(format->GetUINT32(MF_MT_AUDIO_NUM_CHANNELS, &clip->channels));
    if (clip->rate < 8000 || clip->rate > 192000 || !clip->channels || clip->channels > 2)
        throw Failure{E_INVALIDARG};
    for (uint32_t calls = 0;; ++calls)
    {
        if (calls > 100000)
            throw Failure{E_INVALIDARG};
        DWORD flags = 0;
        ComPtr<IMFSample> sample;
        LONGLONG timestamp = 0;
        HR(reader->ReadSample(MF_SOURCE_READER_FIRST_AUDIO_STREAM, 0, nullptr, &flags, &timestamp, &sample));
        if (flags & (MF_SOURCE_READERF_ERROR | MF_SOURCE_READERF_CURRENTMEDIATYPECHANGED))
            throw Failure{E_INVALIDARG};
        if (sample)
        {
            ComPtr<IMFMediaBuffer> buffer;
            HR(sample->ConvertToContiguousBuffer(&buffer));
            BYTE *data = nullptr;
            DWORD size = 0;
            HR(buffer->Lock(&data, nullptr, &size));
            struct Unlock
            {
                IMFMediaBuffer *p;
                ~Unlock()
                {
                    p->Unlock();
                }
            } unlock{buffer.Get()};
            if (size > Budget - clip->pcm.size())
                throw Failure{E_OUTOFMEMORY};
            clip->pcm.insert(clip->pcm.end(), data, data + size);
        }
        if (flags & MF_SOURCE_READERF_ENDOFSTREAM)
            break;
    }
    if (clip->pcm.empty() || clip->pcm.size() % (clip->channels * 4))
        throw Failure{E_INVALIDARG};
    clip->frames = clip->pcm.size() / (clip->channels * 4);
    clip->looped = looped != 0;
    clip->loopBegin = begin;
    clip->loopEnd = end == UINT64_MAX ? clip->frames : end;
    if (clip->looped && (clip->loopBegin >= clip->loopEnd || clip->loopEnd > clip->frames))
        throw Failure{E_INVALIDARG};
    return clip;
}
uint64_t Bytes(const Context &c)
{
    uint64_t total = 0;
    for (const auto &p : c.clips)
        total += p.second->pcm.size();
    return total;
}
// 预缓存保留资源登记；解码 PCM 与压缩源分别使用有界 LRU，活动声源始终保留。
// Precache retains registration; decoded PCM/encoded sources have bounded LRUs, preserving active voices.
bool Room(Context& c,uint64_t needed,bool encoded,const Clip* keep=nullptr)
{
    const uint64_t limit=encoded?EncodedBudget:Budget;
    if(needed>limit)return false;
    for(;;)
    {
        uint64_t used=0;for(const auto& item:c.clips)used+=(encoded?item.second->encoded:item.second->pcm).size();
        if(used<=limit-needed)return true;
        auto oldest=c.clips.end();
        for(auto i=c.clips.begin();i!=c.clips.end();++i)
            if(i->second.get()!=keep && i->second.use_count()==1 && !(encoded?i->second->encoded:i->second->pcm).empty() &&
                (oldest==c.clips.end() || i->second->age<oldest->second->age))oldest=i;
        if(oldest==c.clips.end())return false;
        auto& clip=*oldest->second;
        if(encoded)std::vector<uint8_t>().swap(clip.encoded);
        else{c.backend.Forget(&clip);std::vector<uint8_t>().swap(clip.pcm);}
    }
}
bool Resident(Context& c,const std::shared_ptr<Clip>& clip)
{
    if(!clip->pcm.empty())return true;
    if(clip->encoded.empty())return false;
    auto decoded=Decode(clip->encoded.data(),uint32_t(clip->encoded.size()),clip->looped?1:0,clip->loopBegin,clip->loopEnd);
    if(!Room(c,decoded->pcm.size(),false,clip.get()))return false;
    clip->pcm.swap(decoded->pcm);return true;
}
bool Device(Context &c, double now)
{
    if (c.backend.Ready())
        return true;
    if (now < c.retry)
        return false;
    c.retry = now + 1;
    try
    {
        c.backend.Open();
        c.lastError = 0;
        return true;
    }
    catch (const BlueAudioImpl::OpenALError &e)
    {
        c.lastError = e.code;
        return false;
    }
}
bool Start(Context &c, Emission &e)
{
    try
    {
        e.backend = &c.backend;
        const bool layers=e.layerMode&&e.clip->channels==2;
        e.voice = c.backend.Create(e.clip.get(), e.clip->pcm, e.clip->channels, e.clip->rate, e.clip->looped,
                                   e.clip->loopBegin, e.clip->loopEnd, e.stopLoop, !layers&&(e.channelFlags & BLUE_AUDIO_SPATIAL_STEREO)!=0,layers?0:-1);
        if(layers)e.secondVoice=c.backend.Create(e.clip.get(),e.clip->pcm,2,e.clip->rate,e.clip->looped,e.clip->loopBegin,e.clip->loopEnd,e.stopLoop,false,1);
        e.started = true;
        return true;
    }
    catch (const BlueAudioImpl::OpenALError &error)
    {
        c.lastError = error.code;
        e.ReleaseVoice();
        return false;
    }
}
void Tick(Context &c, double now)
{
    const double elapsed = (std::max)(0.0, now - c.lastTick);
    c.lastTick = now;
    if (!c.ui && c.listener.active && Client(c, c.listener.client) != R::Ok)
        c.listener.active = 0;
    const bool active = c.listener.active != 0;
    if(!c.paused)c.effectElapsed+=float(elapsed);
    float effectAmount=0;
    if(c.effectClient==c.listener.client&&active){
        if(c.effectElapsed<c.effect.duration)effectAmount=1;
        else if(c.effect.fadeSeconds>0&&c.effectElapsed<c.effect.duration+c.effect.fadeSeconds){
            const float t=(c.effectElapsed-c.effect.duration)/c.effect.fadeSeconds;
            effectAmount=c.effect.exponentialFade?std::exp(-4.605170186f*t):1-t;
        }
    }
    const float hearingGain=1+(c.effect.gain-1)*effectAmount;
    if(effectAmount>0)Device(c,now);
    if(c.backend.Ready())c.backend.ListenerEffect(1+(c.effect.highFrequencyGain-1)*effectAmount,
        c.effect.toneHz,c.effect.toneGain*effectAmount*Store().masterGain,c.paused);
    float envelope = 1;
    auto fade = c.fades.find(c.listener.client);
    if (fade != c.fades.end())
        envelope = fade->second.Value(now);
    for (auto i = c.emitters.begin(); i != c.emitters.end();)
    {
        auto &e = *i->second;
        // 暂停期间冻结尚未开始的可暂停声音的等待时间。
        // Freeze the delay clock for pausable sounds while paused.
        if (c.paused && e.shouldPause && !e.started)
            e.start += elapsed;
        if (active && e.managed && !e.initial &&
            std::find(e.recipients.begin(), e.recipients.end(), c.listener.client) == e.recipients.end())
        {
            i = c.emitters.erase(i);
            continue;
        }
        if (!active)
        {
            const bool wasStarted = e.started;
            e.ReleaseVoice();
            e.started = false;
            if (e.stopLoop || (!e.clip->looped && (!e.initial || wasStarted)))
            {
                i = c.emitters.erase(i);
                continue;
            }
            ++i;
            continue;
        }
        if (c.paused && e.shouldPause)
        {
            if (e.voice && c.backend.State(e.voice) == AL_PLAYING)
                c.backend.Pause(e.voice);
            if(e.secondVoice&&c.backend.State(e.secondVoice)==AL_PLAYING)c.backend.Pause(e.secondVoice);
            ++i;
            continue;
        }
        if (now < e.start)
        {
            ++i;
            continue;
        }
        if (!e.voice)
        {
            if (!Device(c, now) || !Start(c, e))
            {
                ++i;
                continue;
            }
        }
        const int state = c.backend.State(e.voice);
        if (e.started && state == AL_STOPPED)
        {
            i = c.emitters.erase(i);
            continue;
        }
        if (state == AL_PAUSED)
            c.backend.Resume(e.voice);
        if(e.secondVoice&&c.backend.State(e.secondVoice)==AL_PAUSED)c.backend.Resume(e.secondVoice);
        float delta[3]{e.position[0] - c.listener.position[0], e.position[1] - c.listener.position[1],
                       e.position[2] - c.listener.position[2]};
        const float distance = std::sqrt(delta[0] * delta[0] + delta[1] * delta[1] + delta[2] * delta[2]);
        const float gain = e.attenuation > 0 ? 1.f / (1.f + distance * e.attenuation / 1000.f) : 1.f;
        // Transform the Blue listener basis to OpenAL's right/up/back local axes.
        float x = 0, y = 0, z = 0;
        if (e.attenuation > 0 && (e.clip->channels == 1 || e.secondVoice || (e.channelFlags & BLUE_AUDIO_SPATIAL_STEREO)))
            for (unsigned n = 0; n < 3; ++n)
            {
                x += delta[n] * c.listener.right[n];
                y += delta[n] * c.listener.up[n];
                z -= delta[n] * c.listener.forward[n];
            }
        // 音量设置在最终混音应用，已播放的声音也立即生效，不改写样本音量。
        // Apply settings at the final mix, including existing voices, without changing sample volume.
        const bool music = e.name.rfind("music/", 0) == 0;
        const float settingsGain = Store().masterGain * (music ? Store().musicGain : 1.f);
        const float finalGain=e.volume*gain*envelope*settingsGain*hearingGain;
        float secondWeight=0;
        if(e.secondVoice){
            if(e.layerMode==uint32_t(BlueAudioLayerMode::Distance))secondWeight=std::clamp((distance-e.nearDistance)/(e.farDistance-e.nearDistance),0.f,1.f);
            else if(e.layerMode==uint32_t(BlueAudioLayerMode::Facing)){
                float facing=0;for(int n=0;n<3;++n)facing-=e.layerDirection[n]*delta[n];
                secondWeight=distance>1e-6f?std::clamp((1-facing/distance)*.5f,0.f,1.f):0;
            }else if(e.layerMode==uint32_t(BlueAudioLayerMode::RadialMotion)){
                const float speed=e.distanceReady&&elapsed>1e-6?(distance-e.lastDistance)/float(elapsed):0;
                secondWeight=std::clamp(.5f+speed/400.f,0.f,1.f);
            }
            e.lastDistance=distance;e.distanceReady=true;
            c.backend.Mix(e.secondVoice,finalGain*secondWeight,e.pitch,x,y,z);
        }
        c.backend.Mix(e.voice,finalGain*(1-secondWeight),e.pitch,x,y,z);
        ++i;
    }
}
R __cdecl Create(uint64_t host, uint64_t *output)
{
    if (!output)
        return R::InvalidArgument;
    *output = 0;
    return Call(0, [&] {
        BlueGameHostInfo h{};
        h.size = sizeof(h);
        auto r = Hosts().ReadHost(host, &h);
        if (r != R::Ok)
            return r;
        {
            COM apartment;
            Store().media.Open();
        }
        if (!Store().next)
            return R::InternalError;
        auto c = std::make_unique<Context>();
        c->host = host;
        auto id = Store().next;
        Store().contexts.emplace(id, std::move(c));
        ++Store().next;
        *output = id;
        return R::Ok;
    });
}
R __cdecl Destroy(uint64_t id)
{
    return Call(id, [&] { return Store().contexts.erase(id) ? R::Ok : R::InvalidHandle; });
}
R __cdecl Load(uint64_t id, const char *name, const uint8_t *bytes, uint32_t count, uint32_t looped,
               uint64_t begin, uint64_t end, BlueAudioClipInfo *output)
{
    if (!output || output->size != sizeof(*output) || !bytes || !count || count > 64u * 1024 * 1024 ||
        looped > 1)
        return R::InvalidArgument;
    return Call(id, [&] {
        auto *c = Get(id);
        if (!c)
            return R::InvalidHandle;
        auto key = Key(name);
        auto old = c->clips.find(key);
        if (old != c->clips.end() && (!old->second->encoded.empty() || !old->second->pcm.empty()))
        {
            old->second->age = ++c->age;
            *output = Info(*old->second);
            return R::Ok;
        }
        auto clip = Decode(bytes, count, looped, begin, end);
        if(!Room(*c,clip->pcm.size(),false) || !Room(*c,count,true))return R::NotReady;
        clip->encoded.assign(bytes,bytes+count);
        clip->age = ++c->age;
        if(old!=c->clips.end())clip->pinned=old->second->pinned;
        c->clips[key]=clip;
        *output = Info(*clip);
        return R::Ok;
    });
}
R __cdecl Find(uint64_t id, const char *name, BlueAudioClipInfo *output)
{
    if (!output || output->size != sizeof(*output))
        return R::InvalidArgument;
    return Call(id, [&] {
        auto *c = Get(id);
        if (!c)
            return R::InvalidHandle;
        auto i = c->clips.find(Key(name));
        if (i == c->clips.end() || (i->second->pcm.empty() && i->second->encoded.empty()))
            return R::NotReady;
        i->second->age = ++c->age;
        *output = Info(*i->second);
        return R::Ok;
    });
}
R __cdecl Emit(uint64_t id, const BlueAudioEmission *input)
{
    if (!input || input->size != sizeof(*input) || !Finite3(input->position) ||
        !std::isfinite(input->volume) || input->volume < 0 || input->volume > 1 ||
        !std::isfinite(input->pitch) || input->pitch < .01f || input->pitch > 2.55f ||
        !std::isfinite(input->attenuation) || input->attenuation < 0 || !std::isfinite(input->delay) ||
        input->delay < 0 || input->delay > 3600 || input->changeVolume > 1 || input->changePitch > 1 ||
        input->initial > 1 || input->shouldPause > 1)
        return R::InvalidArgument;
    return Call(id, [&] {
        auto *c = Get(id);
        if (!c)
            return R::InvalidHandle;
        const auto name = Key(input->clip);
        auto clip = c->clips.find(name);
        if (clip == c->clips.end())
            return R::NotReady;
        if(!Resident(*c,clip->second))return R::NotReady;
        const auto key = std::make_pair(input->emitter, name);
        auto old = c->emitters.find(key);
        if (input->changeVolume || input->changePitch)
        {
            if (old == c->emitters.end())
                return R::NotReady;
            if (input->changeVolume)
                old->second->volume = input->volume;
            if (input->changePitch)
                old->second->pitch = input->pitch;
            return R::Ok;
        }
        if (!c->listener.active && !clip->second->looped && !input->initial)
            return R::Ok;
        if (c->emitters.size() >= 128 && old == c->emitters.end())
            return R::NotReady;
        auto e = std::make_unique<Emission>();
        e->emitter = input->emitter;
        e->name = name;
        e->clip = clip->second;
        e->volume = input->volume;
        e->pitch = input->pitch;
        std::memcpy(e->position, input->position, sizeof(e->position));
        e->attenuation = input->attenuation;
        e->start = Now() + input->delay;
        e->initial = input->initial != 0;
        e->shouldPause = input->shouldPause != 0;
        c->emitters[key] = std::move(e);
        return R::Ok;
    });
}
R __cdecl Stop(uint64_t id, uint64_t emitter, const char *clip, uint32_t loops)
{
    if (loops > 1)
        return R::InvalidArgument;
    return Call(id, [&] {
        auto *c = Get(id);
        if (!c)
            return R::InvalidHandle;
        const auto name = clip ? Key(clip) : std::string{};
        for (auto i = c->emitters.begin(); i != c->emitters.end();)
        {
            auto &e = *i->second;
            if (i->first.first != emitter || (clip && i->first.second != name))
            {
                ++i;
                continue;
            }
            if (!loops)
            {
                i = c->emitters.erase(i);
                continue;
            }
            // STOP_LOOPING finishes the current pass rather than cutting playback.
            if (e.clip->looped)
            {
                e.stopLoop = true;
                if (e.voice)
                    c->backend.ExitLoop(e.voice);
            }
            ++i;
        }
        return R::Ok;
    });
}
R __cdecl Listener(uint64_t id, const BlueAudioListener *input)
{
    if (!input || input->size != sizeof(*input) || input->active > 1 || !Finite3(input->position) ||
        !Finite3(input->right) || !Finite3(input->forward) || !Finite3(input->up))
        return R::InvalidArgument;
    return Call(id, [&] {
        auto *c = Get(id);
        if (!c)
            return R::InvalidHandle;
        if (input->active)
        {
            auto r = Client(*c, input->client);
            if (r != R::Ok)
                return r;
            const float *axes[3]{input->right, input->up, input->forward};
            for (unsigned n = 0; n < 3; ++n)
            {
                float length = 0;
                for (unsigned k = 0; k < 3; ++k)
                    length += axes[n][k] * axes[n][k];
                if (std::fabs(length - 1) > 1e-3)
                    return R::InvalidArgument;
                for (unsigned j = 0; j < n; ++j)
                {
                    float dot = 0;
                    for (unsigned k = 0; k < 3; ++k)
                        dot += axes[n][k] * axes[j][k];
                    if (std::fabs(dot) > 1e-3)
                        return R::InvalidArgument;
                }
            }
        }
        c->listener = *input;
        auto f = c->fades.find(input->client);
        if (input->active && f != c->fades.end() && !f->second.armed)
        {
            f->second.armed = true;
            f->second.start = Now();
        }
        return R::Ok;
    });
}
R __cdecl Fade(uint64_t id, uint64_t peer, float percent, float out, float hold, float in)
{
    if (!std::isfinite(percent) || percent < 0 || percent > 100 || !std::isfinite(out) ||
        !std::isfinite(hold) || !std::isfinite(in) || out < 0 || hold < 0 || in < 0 || out > 3600 ||
        hold > 3600 || in > 3600)
        return R::InvalidArgument;
    return Call(id, [&] {
        auto *c = Get(id);
        if (!c)
            return R::InvalidHandle;
        auto r = Client(*c, peer);
        if (r != R::Ok)
            return r;
        const double now = Now();
        Envelope e;
        e.from = c->fades.count(peer) ? c->fades.at(peer).Value(now) : 1;
        e.target = 1 - percent * .01f;
        e.out = out;
        e.hold = hold;
        e.in = in;
        e.start = now;
        e.armed = c->listener.active && c->listener.client == peer;
        c->fades[peer] = e;
        return R::Ok;
    });
}
R __cdecl Pause(uint64_t id, uint32_t paused)
{
    if (paused > 1)
        return R::InvalidArgument;
    return Call(id, [&] {
        auto *c = Get(id);
        if (!c)
            return R::InvalidHandle;
        c->paused = paused != 0;
        return R::Ok;
    });
}
R __cdecl Reset(uint64_t id)
{
    return Call(id, [&] {
        auto *c = Get(id);
        if (!c)
            return R::InvalidHandle;
        c->emitters.clear();
        c->backend.ClearBuffers();
        c->clips.clear();
        c->fades.clear();
        c->listener = {};
        c->paused = false;
        c->effectClient=0;c->effectElapsed=0;
        if(c->backend.Ready())c->backend.ListenerEffect(1,0,0,false);
        return R::Ok;
    });
}
R __cdecl Status(uint64_t id, BlueAudioStatus *output)
{
    if (!output || output->size != sizeof(*output))
        return R::InvalidArgument;
    return Call(id, [&] {
        auto *c = Get(id);
        if (!c)
            return R::InvalidHandle;
        BlueAudioStatus s{};
        s.size = sizeof(s);
        s.clips = uint32_t(c->clips.size());
        s.emitters = uint32_t(c->emitters.size());
        for (const auto &e : c->emitters)
            if (e.second->voice)
                ++s.voices;
        s.deviceReady = c->backend.Ready() ? 1u : 0u;
        s.lastError = c->lastError;
        s.pcmBytes = Bytes(*c);
        s.gain = Store().masterGain;
        auto fade = c->fades.find(c->listener.client);
        if (fade != c->fades.end())
            s.gain *= fade->second.Value(Now());
        *output = s;
        return R::Ok;
    });
}
#include "BlueAudioChannels.inl"

const BlueAudioAPI api{sizeof(BlueAudioAPI),
                       1,
                       &Create,
                       &Destroy,
                       &Load,
                       &Find,
                       &Emit,
                       &Stop,
                       &Listener,
                       &Fade,
                       &Pause,
                       &Reset,
                       &Status};
} // namespace
namespace {
R __cdecl SetListenerEffect(BlueAudioContext id,BlueHostClient client,const BlueAudioListenerEffect *effect){
    if(!effect||effect->size!=sizeof(*effect)||effect->exponentialFade>1)return R::InvalidArgument;
    const float values[]{effect->gain,effect->highFrequencyGain,effect->toneHz,effect->toneGain,effect->duration,effect->fadeSeconds};
    for(float value:values)if(!std::isfinite(value)||value<0)return R::InvalidArgument;
    if(effect->gain>1||effect->highFrequencyGain>1||effect->toneGain>1||effect->toneHz>12000||effect->duration>600||effect->fadeSeconds>600)return R::InvalidArgument;
    return Call(id,[&]{auto *c=Get(id);if(!c)return R::InvalidHandle;
        auto result=Client(*c,client);if(result!=R::Ok)return result;
        c->effect=*effect;c->effectClient=client;c->effectElapsed=0;return R::Ok;});
}
R __cdecl ReadListenerEffect(BlueAudioContext id,BlueAudioEffectState *output){
    if(!output||output->size!=sizeof(*output))return R::InvalidArgument;
    return Call(id,[&]{auto *c=Get(id);if(!c)return R::InvalidHandle;
        output->client=c->effectClient;output->elapsed=c->effectElapsed;
        output->active=c->effectClient&&c->effectElapsed<c->effect.duration+c->effect.fadeSeconds;
        const float fade=c->effect.fadeSeconds>0?(c->effectElapsed-c->effect.duration)/c->effect.fadeSeconds:1;
        output->amount=!output->active?0:c->effectElapsed<c->effect.duration?1:c->effect.exponentialFade?std::exp(-4.605170186f*fade):1-fade;
        return R::Ok;});
}
const BlueAudioEffectAPI effectAPI{sizeof(BlueAudioEffectAPI),1,SetListenerEffect,ReadListenerEffect};
}
BLUE_WORLD_SERVICE_EXPORT const BlueAudioEffectAPI *__cdecl BlueEngine_GetAudioEffectAPI(uint32_t version,uint32_t size){
    return version==1&&size==sizeof(effectAPI)?&effectAPI:nullptr;
}
BLUE_WORLD_SERVICE_EXPORT const BlueAudioAPI *__cdecl BlueEngine_GetAudioAPI(uint32_t v, uint32_t s)
{
    return v == api.version && s == api.size ? &api : nullptr;
}
void BlueTickAudio()
{
    std::lock_guard<std::mutex> lock(Store().mutex);
    const auto now = Now();
    for (auto &c : Store().contexts)
        try
        {
            Tick(*c.second, now);
        }
        catch (const BlueAudioImpl::OpenALError &e)
        {
            c.second->lastError = e.code;
        }
        catch (...)
        {
            c.second->lastError = uint32_t(E_FAIL);
        }
}
void BlueResetAudio()
{
    std::lock_guard<std::mutex> lock(Store().mutex);
    Store().contexts.clear();
    Store().masterGain = Store().musicGain = 1;
    Store().media.Close();
}

namespace
{
R __cdecl ReadMix(BlueAudioMixSettings* output)
{
    if (!output || output->size != sizeof(*output)) return R::InvalidArgument;
    std::lock_guard<std::mutex> lock(Store().mutex);
    output->master = Store().masterGain;
    output->music = Store().musicGain;
    return R::Ok;
}
R __cdecl SetMix(const BlueAudioMixSettings* settings)
{
    if (!settings || settings->size != sizeof(*settings) || !std::isfinite(settings->master) ||
        !std::isfinite(settings->music) || settings->master < 0 || settings->master > 1 ||
        settings->music < 0 || settings->music > 1) return R::InvalidArgument;
    std::lock_guard<std::mutex> lock(Store().mutex);
    Store().masterGain = settings->master;
    Store().musicGain = settings->music;
    return R::Ok;
}
const BlueAudioMixAPI mixAPI{sizeof(BlueAudioMixAPI), 1, ReadMix, SetMix};
}
BLUE_WORLD_SERVICE_EXPORT const BlueAudioMixAPI* __cdecl BlueEngine_GetAudioMixAPI(uint32_t version, uint32_t size)
{
    return version == mixAPI.version && size == mixAPI.size ? &mixAPI : nullptr;
}

// 新增函数表不改变已有 BlueAudioAPI v1 的大小或顺序。
// The extension preserves the size and layout of the existing v1 audio ABI.
BLUE_WORLD_SERVICE_EXPORT const BlueAudioChannelAPI *__cdecl BlueEngine_GetAudioChannelAPI(uint32_t version,
                                                                                           uint32_t size)
{
    return version == channelAPI.version && size == channelAPI.size ? &channelAPI : nullptr;
}

namespace
{
// 原生菜单上下文有独立听者，关卡暂停/无本地玩家不会使 UI 静音。
// A native menu context has its own listener, independent of level pause/local players.
R __cdecl CreateUIAudio(BlueAudioContext* output)
{
    if (!output)
        return R::InvalidArgument;
    *output = 0;
    return Call(0, [&] {
        COM apartment;
        Store().media.Open();
        if (!Store().next)
            return R::InternalError;
        auto context = std::make_unique<Context>();
        context->ui = true;
        context->listener.size = sizeof(BlueAudioListener);
        context->listener.active = 1;
        context->listener.right[0] = 1;
        context->listener.forward[1] = 1;
        context->listener.up[2] = 1;
        const auto id = Store().next;
        Store().contexts.emplace(id, std::move(context));
        ++Store().next;
        *output = id;
        return R::Ok;
    });
}
const BlueUIAudioAPI uiAudioAPI{sizeof(BlueUIAudioAPI), 1, CreateUIAudio};
}
BLUE_WORLD_SERVICE_EXPORT const BlueUIAudioAPI* __cdecl BlueEngine_GetUIAudioAPI(uint32_t version, uint32_t size)
{
    return version == 1 && size == sizeof(uiAudioAPI) ? &uiAudioAPI : nullptr;
}

BLUE_WORLD_SERVICE_EXPORT const BlueAudioLayerAPI *__cdecl BlueEngine_GetAudioLayerAPI(uint32_t version,uint32_t size)
{
    static const BlueAudioLayerAPI api{sizeof(BlueAudioLayerAPI),1,LayerEmit};
    return version==1&&size==sizeof(api)?&api:nullptr;
}
