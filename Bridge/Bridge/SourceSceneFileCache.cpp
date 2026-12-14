// Copyright (c) 2026 Error7E35 Studio (Blue Engine contributions).
// See the repository LICENSE.txt for Blue Engine licensing terms.

// Source ABI is narrow-character, Release Windows x64.
#ifdef UNICODE
#undef UNICODE
#endif
#ifdef _UNICODE
#undef _UNICODE
#endif
#if !defined(_MSC_VER) || !defined(_M_X64) || defined(_DEBUG)
#error Build the Source scene provider as Release Windows x64.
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
#include <cassert>
#include "BridgeExport.h"
#include "ContentSystem.h"
#include "SourceSceneImage.h"
#include "scenefilecache/ISceneFileCache.h"
#include <algorithm>
#include <cstdio>
#include <map>
#include <memory>
#include <type_traits>

extern "C" BLUE_BRIDGE_API uint32_t __cdecl BlueBridge_RegisterSourceTestInterface(const char*,void*);
void BlueBridge_UnregisterSourceTestInterface(const char*,void*);

namespace
{
    using namespace BlueSource;
    void Report(const char* operation,const char* message)
    {BlueTier0Binding::Get().WriteText(BlueTier0LogLevel::Error,operation,message);}
    class SceneFileCache final:public ISceneFileCache
    {
    public:
        explicit SceneFileCache(std::wstring directory):m_directory(std::move(directory)),m_thread(BlueTier0Binding::Get().ThreadId()){}
        ~SceneFileCache(){Shutdown();}
        bool Connect(CreateInterfaceFn factory)override
        {Thread();if(!factory || (m_factory && m_factory!=factory))return false;m_factory=factory;return true;}
        void Disconnect()override{Thread();Shutdown();m_factory=nullptr;}
        void* QueryInterface(const char* name)override
        {Thread();return name && !std::strcmp(name,SCENE_FILE_CACHE_INTERFACE_VERSION)?static_cast<ISceneFileCache*>(this):nullptr;}
        InitReturnVal_t Init()override
        {Thread();if(m_catalog)return INIT_OK;if(!m_factory)return INIT_FAILED;return Load()?INIT_OK:INIT_FAILED;}
        void Shutdown()override
        {
            Thread();if(m_catalog)
            {
                const auto status=SceneAPI().Destroy(m_catalog);
                if(status!=BlueEntityResult::Ok && status!=BlueEntityResult::InvalidHandle)
                    BlueTier0Binding::Fail("Cannot release scene catalog.");
                m_catalog=0;
            }
            m_activeStrings.clear();m_strings.clear();m_content.reset();
        }
        size_t GetSceneBufferSize(const char* filename)override
        {
            return Protect("GetSceneBufferSize",size_t(0),[&]{BlueSequenceInfo info{};info.size=sizeof(info);
                return Lookup(filename,info)?size_t(info.decodedBytes):size_t(0);});
        }
        bool GetSceneData(const char* filename,byte* buffer,size_t capacity)override
        {
            if(!buffer)return false;
            return Protect("GetSceneData",false,[&]{
                BlueSequenceInfo info{};info.size=sizeof(info);
                if(!Lookup(filename,info) || capacity<info.decodedBytes)return false;
                std::vector<uint8_t> input(info.payloadBytes);uint32_t count=0;
                SceneCheck(SceneAPI().ReadPayload(m_catalog,info.index,input.data(),uint32_t(input.size()),&count),"Read scene bytes");
                auto decoded=DecodeSceneBytes(input);
                if(decoded.size()!=info.decodedBytes)throw std::runtime_error("Scene decoded size differs from catalog metadata.");
                // 解码完整成功后才写调用方缓冲，错误数据不会产生半份输出。
                // Copy only after complete decoding succeeds.
                std::memcpy(buffer,decoded.data(),decoded.size());return true;
            });
        }
        bool GetSceneCachedData(const char* filename,SceneCachedData_t* output)override
        {
            if(!output)return false;
            return Protect("GetSceneCachedData",false,[&]{BlueSequenceInfo info{};info.size=sizeof(info);
                if(!Lookup(filename,info) || !(info.userTag&SceneTagSummary))return false;
                SceneCachedData_t pending{info.milliseconds,int(info.stringCount),int(info.index)};*output=pending;return true;});
        }
        short GetSceneCachedSound(int scene,int sound)override
        {
            if(scene<0 || sound<0)return -1;
            return Protect("GetSceneCachedSound",short(-1),[&]()->short{
                if(!m_catalog)return -1;BlueSequenceInfo info{};info.size=sizeof(info);
                const auto status=SceneAPI().GetInfo(m_catalog,uint32_t(scene),&info);
                if(status==BlueEntityResult::InvalidArgument)return -1;SceneCheck(status,"Read scene metadata");
                if(uint32_t(sound)>=info.stringCount)return -1;
                std::vector<uint32_t> dependencies(info.stringCount);uint32_t count=0;
                SceneCheck(SceneAPI().ReadDependencies(m_catalog,info.index,dependencies.data(),uint32_t(dependencies.size()),&count),"Read scene sound IDs");
                if(dependencies[sound]>32767)throw std::runtime_error("Scene string ID cannot fit SDK short.");
                return short(dependencies[sound]);});
        }
        const char* GetSceneString(short id)override
        {
            if(id<0)return "";
            return Protect("GetSceneString",static_cast<const char*>(""),[&]()->const char*{
                if(!m_catalog)return "";auto existing=m_activeStrings.find(id);
                if(existing!=m_activeStrings.end())return existing->second;
                uint32_t count=0;const auto status=SceneAPI().ReadString(m_catalog,uint32_t(id),nullptr,0,&count);
                if(status==BlueEntityResult::InvalidArgument)return "";SceneCheck(status,"Read scene string size");
                std::vector<char> bytes(count);SceneCheck(SceneAPI().ReadString(m_catalog,uint32_t(id),bytes.data(),count,&count),"Read scene string");
                auto value=std::make_unique<std::string>(bytes.data());const char* pointer=value->c_str();
                m_strings.push_back(std::move(value));m_activeStrings.emplace(id,pointer);return pointer;});
        }
        void Reload()override{Thread();if(m_factory)Load();}
    private:
        void Thread()const
        {if(BlueTier0Binding::Get().ThreadId()!=m_thread)BlueTier0Binding::Fail("Scene cache requires the Source host thread.");}
        template<class T,class F>T Protect(const char* operation,T failure,F&& f)
        {
            Thread();try{return f();}catch(const std::exception& e){Report(operation,e.what());}
            catch(...){Report(operation,"Unexpected scene cache error.");}return failure;
        }
        std::unique_ptr<ContentSystem> Mount()
        {
            auto content=std::make_unique<ContentSystem>();std::wstring executable=L"BlueBridge",option=L"-game",directory=m_directory;
            wchar_t* arguments[]{executable.data(),option.data(),directory.data()};std::string error;
            if(!content->Initialize(3,arguments,error))throw std::runtime_error("Scene content mount failed: "+error);
            return content;
        }
        bool Load()
        {
            return Protect("SceneFileCache::Init/Reload",false,[&]{
                auto content=Mount();std::vector<uint8_t> image;std::string source,error;
                uint32_t scenes=0,strings=0;BlueSequenceCatalog pending=0;
                const auto listing=content->ListFiles("scenes",".image");
                bool exists=false;for(const auto& item:listing)
                    if(item=="scenes/scenes.image" || item=="scenes.image")exists=true;
                if(exists)
                {
                    if(!content->ReadFile("scenes/scenes.image",image,source,error))throw std::runtime_error(error);
                    if(image.size()>1024ull*1024*1024)throw std::runtime_error("Scene image exceeds 1 GiB.");
                    pending=SceneImageImport(image).Create(scenes,strings);
                }
                else
                {
                    // 原版早期资源可能只有独立 VCD。数据读取仍可用，不伪造 summary。
                    // Loose VCD files remain readable without fabricating compiled-image metadata.
                    BlueSequenceDefinition definition{};definition.size=sizeof(definition);
                    SceneCheck(SceneAPI().Create(&definition,&pending),"Create loose-scene catalog");
                }
                if(m_catalog)
                {
                    const auto status=SceneAPI().Destroy(m_catalog);
                    if(status!=BlueEntityResult::Ok && status!=BlueEntityResult::InvalidHandle)
                    {SceneAPI().Destroy(pending);SceneCheck(status,"Replace scene catalog");}
                }
                m_catalog=pending;m_content.swap(content);m_activeStrings.clear();
                // 旧借用字符串保留到服务关闭，Reload 不使已交给 SDK 的指针悬空。
                // Retain previously borrowed strings through Reload until Shutdown.
                char message[256]{};std::snprintf(message,sizeof(message),
                    "SceneFileCache002 ready: image=%s scenes=%u strings=%u; storage uses Engine sequence API.",exists?"loaded":"absent (loose VCD mode)",scenes,strings);
                BlueTier0Binding::Get().WriteText(BlueTier0LogLevel::Info,"SceneFileCache",message);return true;});
        }
        bool Lookup(const char* filename,BlueSequenceInfo& info)
        {
            if(!m_catalog || !m_content)return false;const auto path=ScenePath(filename);const auto key=SceneKey(path);
            const auto status=SceneAPI().Find(m_catalog,key,&info);
            if(status==BlueEntityResult::Ok)return true;
            if(status!=BlueEntityResult::NotReady)SceneCheck(status,"Find scene");
            std::vector<uint8_t> bytes;std::string source,error;if(!m_content->ReadFile(path,bytes,source,error) || bytes.empty())return false;
            if(bytes.size()>64u*1024*1024)throw std::runtime_error("Loose scene exceeds 64 MiB.");
            const bool compressed=SceneIsCompressed(bytes.data(),uint32_t(bytes.size()));
            const bool binary=bytes.size()>=4 && std::memcmp(bytes.data(),"bvcd",4)==0;
            if(!compressed && !binary && bytes.back()!=0)bytes.push_back(0);
            const auto decoded=SceneDecodedSize(bytes.data(),uint32_t(bytes.size()));
            BlueSequenceRecord record{sizeof(record),key,0,compressed?SceneTagCompressed:0u,decoded,bytes.data(),uint32_t(bytes.size()),nullptr,0};
            SceneCheck(SceneAPI().Add(m_catalog,&record,&info),"Cache loose scene");return true;
        }
        std::wstring m_directory;
        uint32_t m_thread;
        CreateInterfaceFn m_factory=nullptr;
        BlueSequenceCatalog m_catalog=0;
        std::unique_ptr<ContentSystem> m_content;
        std::map<int,const char*> m_activeStrings;
        std::vector<std::unique_ptr<std::string>> m_strings;
    };
    static_assert(!std::is_abstract_v<SceneFileCache>,"Complete the SDK SceneFileCache002 vtable.");
    std::unique_ptr<SceneFileCache> g_scene;
    std::wstring g_directory;
}

bool BlueBridge_InitializeSceneFileCache(const wchar_t* directory,CreateInterfaceFn factory)
{
    if(!directory || !*directory || !factory)return false;
    if(g_scene)return g_directory==directory && g_scene->Connect(factory) && g_scene->Init()==INIT_OK;
    try
    {
        // 旧 Engine 先明确失败，不让不匹配的函数表进入应用初始化。
        // Reject an outdated Engine before constructing the SDK provider.
        const auto module=GetModuleHandleW(L"Engine.dll");
        const auto query=module?reinterpret_cast<BlueSequenceAssetGetAPIFn>(
            GetProcAddress(module,"BlueEngine_GetSequenceAssetAPI")):nullptr;
        if(!query || !SceneAPICompatible(query(1,uint32_t(sizeof(BlueSequenceAssetAPI)))))
        {Report("SceneFileCache","Engine sequence API is missing/incompatible; rebuild and deploy the matching Engine.dll.");return false;}
        auto scene=std::make_unique<SceneFileCache>(directory);
        if(!scene->Connect(factory) || scene->Init()!=INIT_OK)return false;
        std::wstring saved(directory);
        if(BlueBridge_RegisterSourceTestInterface(SCENE_FILE_CACHE_INTERFACE_VERSION,scene.get())!=1)return false;
        g_directory.swap(saved);g_scene=std::move(scene);return true;
    }
    catch(const std::exception& e){Report("SceneFileCache",e.what());}
    catch(...){Report("SceneFileCache","Provider initialization failed.");}return false;
}
void BlueBridge_ShutdownSceneFileCache()
{
    if(!g_scene)return;
    BlueBridge_UnregisterSourceTestInterface(SCENE_FILE_CACHE_INTERFACE_VERSION,g_scene.get());
    g_scene->Shutdown();g_scene->Disconnect();g_scene.reset();g_directory.clear();
}
