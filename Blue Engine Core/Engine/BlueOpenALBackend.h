// Copyright (c) 2026 Error7E35 Studio
// See the repository LICENSE.txt for Blue Engine licensing terms.

#pragma once
// Engine-internal playback backend. No Source SDK types or import-library coupling.
#include <Windows.h>
#include <AL/al.h>
#include <AL/alc.h>
#include <AL/alext.h>
#include <AL/efx.h>
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <map>
#include <string>
#include <vector>

namespace BlueAudioImpl
{
    struct OpenALError { uint32_t code; };
    class OpenALBackend final
    {
        HMODULE module=nullptr;
        ALCdevice* device=nullptr;
        ALCcontext* context=nullptr;
        std::map<std::pair<const void*,int>,ALuint> buffers;
#define BLUE_AL_PROC(name) decltype(&name) p_##name=nullptr
        BLUE_AL_PROC(alcOpenDevice); BLUE_AL_PROC(alcCloseDevice);
        BLUE_AL_PROC(alcCreateContext); BLUE_AL_PROC(alcDestroyContext);
        BLUE_AL_PROC(alcGetProcAddress); BLUE_AL_PROC(alcGetError);
        BLUE_AL_PROC(alGetError); BLUE_AL_PROC(alIsExtensionPresent);
        BLUE_AL_PROC(alGenBuffers); BLUE_AL_PROC(alDeleteBuffers); BLUE_AL_PROC(alBufferData); BLUE_AL_PROC(alBufferiv);
        BLUE_AL_PROC(alGenSources); BLUE_AL_PROC(alDeleteSources); BLUE_AL_PROC(alSourcei);
        BLUE_AL_PROC(alSourcef); BLUE_AL_PROC(alSource3f); BLUE_AL_PROC(alGetSourcei);
        BLUE_AL_PROC(alSourcePlay); BLUE_AL_PROC(alSourcePause); BLUE_AL_PROC(alSourceStop);
        BLUE_AL_PROC(alDistanceModel);
#undef BLUE_AL_PROC
        PFNALCSETTHREADCONTEXTPROC setThread=nullptr;
        PFNALCGETTHREADCONTEXTPROC getThread=nullptr;
        LPALGENFILTERS genFilters=nullptr;
        LPALDELETEFILTERS deleteFilters=nullptr;
        LPALFILTERI filteri=nullptr;
        LPALFILTERF filterf=nullptr;
        ALuint listenerFilter=0,toneBuffer=0,toneSource=0;
        float filterHF=1,toneFrequency=0;
        struct Current
        {
            OpenALBackend& a; ALCcontext* old=nullptr;
            explicit Current(OpenALBackend& value):a(value)
            {
                old=a.getThread();
                if(!a.setThread(a.context))throw OpenALError{uint32_t(a.p_alcGetError(a.device))};
            }
            ~Current(){a.setThread(old);}
        };
        void Check()
        { const auto error=p_alGetError(); if(error!=AL_NO_ERROR) throw OpenALError{uint32_t(error)}; }
        template<class T> T Symbol(const char* name)
        {
            auto value=reinterpret_cast<T>(GetProcAddress(module,name));
            if(!value)throw OpenALError{uint32_t(HRESULT_FROM_WIN32(ERROR_PROC_NOT_FOUND))};
            return value;
        }
        void Load()
        {
            if(module)return;
            HMODULE owner=nullptr;
            if(!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS|GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                reinterpret_cast<const wchar_t*>(&LocateModule),&owner)) throw OpenALError{uint32_t(HRESULT_FROM_WIN32(GetLastError()))};
            std::vector<wchar_t> path(32768);
            const DWORD n=GetModuleFileNameW(owner,path.data(),DWORD(path.size()));
            if(!n || n>=path.size())throw OpenALError{uint32_t(HRESULT_FROM_WIN32(ERROR_INSUFFICIENT_BUFFER))};
            std::wstring full(path.data(),n);const auto slash=full.find_last_of(L"\\/");
            if(slash==std::wstring::npos)throw OpenALError{uint32_t(E_FAIL)};
            full.resize(slash+1);full+=L"OpenAL32.dll";
            module=LoadLibraryExW(full.c_str(),nullptr,LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR|LOAD_LIBRARY_SEARCH_DEFAULT_DIRS);
            if(!module)throw OpenALError{uint32_t(HRESULT_FROM_WIN32(GetLastError()))};
            try
            {
#define BLUE_AL_BIND(name) p_##name=Symbol<decltype(p_##name)>(#name)
                BLUE_AL_BIND(alcOpenDevice); BLUE_AL_BIND(alcCloseDevice);
                BLUE_AL_BIND(alcCreateContext); BLUE_AL_BIND(alcDestroyContext);
                BLUE_AL_BIND(alcGetProcAddress); BLUE_AL_BIND(alcGetError);
                BLUE_AL_BIND(alGetError); BLUE_AL_BIND(alIsExtensionPresent);
                BLUE_AL_BIND(alGenBuffers); BLUE_AL_BIND(alDeleteBuffers); BLUE_AL_BIND(alBufferData); BLUE_AL_BIND(alBufferiv);
                BLUE_AL_BIND(alGenSources); BLUE_AL_BIND(alDeleteSources); BLUE_AL_BIND(alSourcei);
                BLUE_AL_BIND(alSourcef); BLUE_AL_BIND(alSource3f); BLUE_AL_BIND(alGetSourcei);
                BLUE_AL_BIND(alSourcePlay); BLUE_AL_BIND(alSourcePause); BLUE_AL_BIND(alSourceStop);
                BLUE_AL_BIND(alDistanceModel);
#undef BLUE_AL_BIND
            }
            catch(...){FreeLibrary(module);module=nullptr;throw;}
        }
        static void LocateModule() {}
    public:
        OpenALBackend()=default;
        OpenALBackend(const OpenALBackend&)=delete;
        OpenALBackend& operator=(const OpenALBackend&)=delete;
        ~OpenALBackend()
        {
            // All sources have already been released by the owning Engine context.
            if(context)
            {
                try{Current current(*this);if(toneSource){p_alSourceStop(toneSource);p_alDeleteSources(1,&toneSource);}if(toneBuffer)p_alDeleteBuffers(1,&toneBuffer);if(listenerFilter&&deleteFilters)deleteFilters(1,&listenerFilter);for(auto b:buffers)p_alDeleteBuffers(1,&b.second);}catch(...){}
                p_alcDestroyContext(context);
            }
            if(device)p_alcCloseDevice(device);
            if(module)FreeLibrary(module);
        }
        bool Ready() const noexcept { return context!=nullptr; }
        void Open()
        {
            if(context)return;
            Load();device=p_alcOpenDevice(nullptr);
            if(!device)throw OpenALError{uint32_t(ALC_INVALID_DEVICE)};
            context=p_alcCreateContext(device,nullptr);
            if(!context){const auto e=p_alcGetError(device);p_alcCloseDevice(device);device=nullptr;throw OpenALError{uint32_t(e?e:ALC_INVALID_CONTEXT)};}
            try
            {
                setThread=reinterpret_cast<PFNALCSETTHREADCONTEXTPROC>(p_alcGetProcAddress(device,"alcSetThreadContext"));
                getThread=reinterpret_cast<PFNALCGETTHREADCONTEXTPROC>(p_alcGetProcAddress(device,"alcGetThreadContext"));
                if(!setThread || !getThread)throw OpenALError{uint32_t(ALC_INVALID_VALUE)};
                Current current(*this);
                // Blue owns the attenuation curve. OpenAL performs actual 3D panning/mixing.
                p_alDistanceModel(AL_NONE);Check();
            }
            catch(...){p_alcDestroyContext(context);context=nullptr;p_alcCloseDevice(device);device=nullptr;throw;}
        }
        void Forget(const void* key)
        {
            if(!context||buffers.empty())return;
            Current current(*this);
            for(auto it=buffers.begin();it!=buffers.end();)if(it->first.first==key){p_alDeleteBuffers(1,&it->second);Check();it=buffers.erase(it);}else ++it;
        }
        void ClearBuffers()
        {
            if(!context){buffers.clear();return;}
            Current current(*this);for(auto b:buffers)p_alDeleteBuffers(1,&b.second);buffers.clear();Check();
        }
        ALuint Create(const void* key,const std::vector<uint8_t>& pcm,uint32_t channels,uint32_t rate,
            bool looped,uint64_t begin,uint64_t end,bool stopLoop,bool spatialStereo=false,int select=-1)
        {
            Current current(*this);
            const auto bufferKey=std::make_pair(key,select);
            ALuint buffer=0;auto found=buffers.find(bufferKey);
            if(found!=buffers.end())buffer=found->second;
            else
            {
                // Core OpenAL 1.1 accepts signed PCM16; float decoding is converted once per clip.
                if(select>=0&&(channels!=2||select>1))throw OpenALError{AL_INVALID_VALUE};
                const uint32_t outputChannels=select>=0?1:channels;
                std::vector<int16_t> converted(pcm.size()/4/(select>=0?channels:1));
                for(size_t n=0;n<converted.size();++n)
                {
                    const size_t input=select>=0?n*channels+size_t(select):n;
                    float f=0;std::memcpy(&f,pcm.data()+input*4,4);
                    if(!std::isfinite(f))throw OpenALError{uint32_t(AL_INVALID_VALUE)};
                    f=std::clamp(f,-1.f,1.f);
                    converted[n]=int16_t(f<0?std::lround(f*32768.f):std::lround(f*32767.f));
                }
                const uint64_t frames=converted.size()/outputChannels;
                const bool partial=looped && (begin!=0 || end!=frames);
                if(partial && !p_alIsExtensionPresent("AL_SOFT_loop_points"))throw OpenALError{uint32_t(AL_INVALID_OPERATION)};
                p_alGenBuffers(1,&buffer);Check();
                try
                {
                    p_alBufferData(buffer,outputChannels==1?AL_FORMAT_MONO16:AL_FORMAT_STEREO16,converted.data(),ALsizei(converted.size()*2),ALsizei(rate));Check();
                    if(partial){ALint points[2]{ALint(begin),ALint(end)};p_alBufferiv(buffer,AL_LOOP_POINTS_SOFT,points);Check();}
                    buffers.emplace(bufferKey,buffer);
                }
                catch(...){p_alDeleteBuffers(1,&buffer);throw;}
            }
            ALuint source=0;p_alGenSources(1,&source);Check();
            try
            {
                p_alSourcei(source,AL_BUFFER,ALint(buffer));p_alSourcei(source,AL_SOURCE_RELATIVE,AL_TRUE);
                if(spatialStereo){
                    if(!p_alIsExtensionPresent("AL_SOFT_source_spatialize"))throw OpenALError{AL_INVALID_OPERATION};
                    p_alSourcei(source,AL_SOURCE_SPATIALIZE_SOFT,AL_TRUE);
                }
                p_alSourcei(source,AL_LOOPING,looped&&!stopLoop?AL_TRUE:AL_FALSE);
                p_alSourcef(source,AL_GAIN,0);p_alSourcef(source,AL_ROLLOFF_FACTOR,0);Check();
                p_alSourcePlay(source);Check();return source;
            }
            catch(...){p_alDeleteSources(1,&source);throw;}
        }
        void Release(ALuint source) noexcept
        { if(!source || !context)return;try{Current current(*this);p_alSourceStop(source);p_alDeleteSources(1,&source);p_alGetError();}catch(...){} }
        int State(ALuint source)
        {Current current(*this);ALint value=0;p_alGetSourcei(source,AL_SOURCE_STATE,&value);Check();return value;}
        void Pause(ALuint source)
        {Current current(*this);p_alSourcePause(source);Check();}
        void Resume(ALuint source)
        {Current current(*this);p_alSourcePlay(source);Check();}
        void ExitLoop(ALuint source)
        {Current current(*this);p_alSourcei(source,AL_LOOPING,AL_FALSE);Check();}
        void Mix(ALuint source,float gain,float pitch,float x,float y,float z)
        {
            Current current(*this);p_alSourcef(source,AL_GAIN,gain);p_alSourcef(source,AL_PITCH,pitch);
            p_alSource3f(source,AL_POSITION,x,y,z);
            if(listenerFilter)p_alSourcei(source,AL_DIRECT_FILTER,filterHF<.999f?ALint(listenerFilter):AL_FILTER_NULL);
            Check();
        }
        void ListenerEffect(float highFrequencyGain,float hz,float toneGain,bool paused)
        {
            if(!context)return;
            Current current(*this);
            if(highFrequencyGain<.999f&&!listenerFilter){
                genFilters=reinterpret_cast<LPALGENFILTERS>(p_alcGetProcAddress(device,"alGenFilters"));
                deleteFilters=reinterpret_cast<LPALDELETEFILTERS>(p_alcGetProcAddress(device,"alDeleteFilters"));
                filteri=reinterpret_cast<LPALFILTERI>(p_alcGetProcAddress(device,"alFilteri"));
                filterf=reinterpret_cast<LPALFILTERF>(p_alcGetProcAddress(device,"alFilterf"));
                if(!genFilters||!deleteFilters||!filteri||!filterf)throw OpenALError{AL_INVALID_OPERATION};
                genFilters(1,&listenerFilter);filteri(listenerFilter,AL_FILTER_TYPE,AL_FILTER_LOWPASS);
                filterf(listenerFilter,AL_LOWPASS_GAIN,1);Check();
            }
            if(listenerFilter&&std::abs(highFrequencyGain-filterHF)>.0001f){filterf(listenerFilter,AL_LOWPASS_GAINHF,highFrequencyGain);Check();}
            filterHF=highFrequencyGain;
            if(hz<=0||toneGain<=.00001f){if(toneSource)p_alSourcef(toneSource,AL_GAIN,0);return;}
            if(!toneSource||toneFrequency!=hz){
                if(toneSource){p_alSourceStop(toneSource);p_alDeleteSources(1,&toneSource);toneSource=0;}
                if(toneBuffer){p_alDeleteBuffers(1,&toneBuffer);toneBuffer=0;}
                constexpr uint32_t rate=48000;std::vector<int16_t> pcm(rate);
                for(uint32_t i=0;i<rate;++i)pcm[i]=int16_t(std::sin(6.283185307179586*std::round(hz)*i/rate)*32767);
                p_alGenBuffers(1,&toneBuffer);p_alBufferData(toneBuffer,AL_FORMAT_MONO16,pcm.data(),ALsizei(pcm.size()*2),rate);
                p_alGenSources(1,&toneSource);p_alSourcei(toneSource,AL_BUFFER,ALint(toneBuffer));
                p_alSourcei(toneSource,AL_SOURCE_RELATIVE,AL_TRUE);p_alSourcei(toneSource,AL_LOOPING,AL_TRUE);
                p_alSourcef(toneSource,AL_ROLLOFF_FACTOR,0);p_alSourcef(toneSource,AL_GAIN,0);p_alSourcePlay(toneSource);toneFrequency=hz;Check();
            }
            ALint state=0;p_alGetSourcei(toneSource,AL_SOURCE_STATE,&state);
            if(paused&&state==AL_PLAYING)p_alSourcePause(toneSource);
            else if(!paused&&state!=AL_PLAYING)p_alSourcePlay(toneSource);
            p_alSourcef(toneSource,AL_GAIN,toneGain);Check();
        }
    };
}
