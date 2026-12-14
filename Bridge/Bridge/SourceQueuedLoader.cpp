// Copyright (c) 2026 Error7E35 Studio (Blue Engine contributions).
// See the repository LICENSE.txt for Blue Engine licensing terms.

// Source resource formats/callback ABI remain in Bridge. Engine owns I/O and buffers.
#ifdef UNICODE
#undef UNICODE
#endif
#ifdef _UNICODE
#undef _UNICODE
#endif
#ifndef COMPILER_MSVC
#define COMPILER_MSVC 1
#endif
#if defined(_M_X64)
#ifndef COMPILER_MSVC64
#define COMPILER_MSVC64 1
#endif
#ifndef PLATFORM_64BITS
#define PLATFORM_64BITS 1
#endif
#endif
#include <cassert>
#include "BridgeExport.h"
#include "BlueWorldServiceBinding.h"
#include "BlueMemoryAPI.h"
#include "ContentSystem.h"
#include "../../Blue Engine Core/Engine/BlueResourceQueueAPI.h"
#include "filesystem/IQueuedLoader.h"
#include "tier1/functors.h"
#include <algorithm>
#include <array>
#include <cstdio>
#include <cstring>
#include <map>
#include <memory>
#include <mutex>
#include <shared_mutex>
#include <stdexcept>
#include <string>
#include <thread>
#include <type_traits>
#include <vector>

extern "C" BLUE_BRIDGE_API uint32_t __cdecl BlueBridge_RegisterSourceTestInterface(const char*,void*);
void BlueBridge_UnregisterSourceTestInterface(const char*,void*);
namespace
{
    using R=BlueEntityResult;
    const BlueResourceQueueAPI& API()
    {
        const auto& a=BlueWorldServiceBinding::Acquire<BlueResourceQueueAPI>("BlueEngine_GetResourceQueueAPI",1);
        if(!a.Create||!a.Destroy||!a.Submit||!a.Wait||!a.Take||!a.Read||!a.Complete||!a.Find||!a.Replay||!a.Cancel||!a.Purge||!a.Status||!a.BeginScope||!a.EndScope||!a.Batch||!a.Dynamic)
            BlueTier0Binding::Fail("Incomplete Engine resource queue API.");return a;
    }
    const BlueMemoryAPI& Memory()
    {
        static const BlueMemoryAPI* api=[]
        {
            HMODULE module=nullptr;if(!GetModuleHandleExW(0,L"tier0.dll",&module))BlueTier0Binding::Fail("Resource queue needs Blue tier0.dll.");
            const auto q=reinterpret_cast<BlueMemoryGetAPIFn>(GetProcAddress(module,"BlueMemory_GetAPI"));
            const auto* a=q?q(1,sizeof(BlueMemoryAPI)):nullptr;
            if(!a||a->version!=1||a->size!=sizeof(BlueMemoryAPI)||!a->Allocate||!a->Release)BlueTier0Binding::Fail("Resource queue needs the matching Blue memory API.");return a;
        }();return *api;
    }
    void Need(R r,const char* name)
    {if(r!=R::Ok)throw std::runtime_error(std::string(name)+": Engine resource status="+std::to_string(uint32_t(r)));}
    void Log(BlueTier0LogLevel level,const char* text)
    {BlueTier0Binding::Get().WriteText(level,"SourceQueuedLoader",text);}
    std::string Path(const char* value)
    {
        if(!value)throw std::runtime_error("Resource path is missing.");size_t n=0;while(n<=1023&&value[n])++n;
        if(!n||n>1023)throw std::runtime_error("Resource path is empty or too long.");std::string result(value,n);
        for(char& c:result){if(static_cast<unsigned char>(c)<32||c==':'||c=='"')throw std::runtime_error("Resource path must be relative.");if(c=='\\')c='/';if(c>='A'&&c<='Z')c=c-'A'+'a';}
        size_t start=0;while(start<=result.size()){auto end=result.find('/',start);auto part=result.substr(start,end==std::string::npos?end:end-start);
            if(part.empty()||part=="."||part=="..")throw std::runtime_error("Unsafe resource path component.");if(end==std::string::npos)break;start=end+1;}return result;
    }
    class QueuedLoader final:public IQueuedLoader
    {
        struct Envelope{LoaderJob_t sdk;std::string name,tag;};
        struct DynamicNotice{std::string name;DynamicResourceCallback_t callback=nullptr;void* first=nullptr;void* second=nullptr;};
        struct FunctorRef
        {
            CFunctor* value=nullptr;
            explicit FunctorRef(CFunctor* p):value(p){if(value)value->AddRef();}
            FunctorRef(FunctorRef&& other)noexcept:value(other.value){other.value=nullptr;}
            FunctorRef(const FunctorRef&)=delete;
            ~FunctorRef(){if(value)value->Release();}
        };
    public:
        explicit QueuedLoader(std::wstring root):m_directory(std::move(root)){}
        ~QueuedLoader(){if(m_queue)try{Shutdown();}catch(...){BlueTier0Binding::Fail("Cannot release queued resource callbacks safely.");}}
        bool Connect(CreateInterfaceFn factory)override
        {Owner();if(!factory||(m_factory&&m_factory!=factory))return false;m_factory=factory;return true;}
        void Disconnect()override{Owner();Shutdown();m_factory=nullptr;}
        void* QueryInterface(const char* name)override
        {Owner();return name&&!std::strcmp(name,QUEUEDLOADER_INTERFACE_VERSION)?static_cast<IQueuedLoader*>(this):nullptr;}
        InitReturnVal_t Init()override
        {
            Owner();if(m_queue)return INIT_OK;if(!m_factory)return INIT_FAILED;
            try
            {
                auto content=std::make_unique<ContentSystem>();std::wstring executable=L"BlueBridge",option=L"-game",directory=m_directory;
                wchar_t* arguments[]{executable.data(),option.data(),directory.data()};std::string error;
                if(!content->Initialize(3,arguments,error))throw std::runtime_error(error);
                m_content=std::move(content);BlueResourceReader reader{sizeof(reader),this,&ReadResource,&ReleaseResource};
                Need(API().Create(&reader,&m_queue),"Create Engine resource queue");m_frozen=false;return INIT_OK;
            }
            catch(const std::exception& error){Log(BlueTier0LogLevel::Error,error.what());m_content.reset();return INIT_FAILED;}
        }
        void Shutdown()override
        {
            Owner();if(!m_queue)return;PrepareUnload();Need(API().Destroy(m_queue),"Destroy Engine resource queue");
            m_queue=0;m_content.reset();m_envelopes.clear();
        }
        void InstallLoader(ResourcePreload_t type,IResourcePreload* loader)override
        {Ready();if(unsigned(type)>=RESOURCEPRELOAD_COUNT)throw std::runtime_error("Invalid resource preloader type.");m_loaders[type]=loader;}
        void InstallProgress(ILoaderProgress* progress)override
        {
            Ready();if(m_progressActive&&m_progress)m_progress->EndProgress();m_progress=progress;m_progressActive=false;
            if(State().loading&&m_progress){m_progress->BeginProgress();m_progressActive=true;}
        }
        bool BeginMapLoading(const char* map,bool hdr,bool optimize)override
        {
            Ready();if(m_frozen||m_dispatch||State().loading)return false;
            try
            {
                if(State().dynamic&&!CompleteDynamicLoad())return false;
                Drain(0);std::string name=Path(map);if(name.rfind("maps/",0)==0)name.erase(0,5);
                if(name.size()>4&&name.substr(name.size()-4)==".bsp")name.resize(name.size()-4);
                if(name.empty())return false;
                std::vector<uint8_t> bsp;std::string source,error;
                {std::unique_lock<std::shared_mutex> lock(m_contentMutex);
                    if(!m_content->ReadFile("maps/"+name+".bsp",bsp,source,error))throw std::runtime_error(error);
                    if(!m_content->MountMapPak(bsp.data(),bsp.size(),"maps/"+name+".bsp",error))throw std::runtime_error(error);}
                uint64_t revision=14695981039346656037ull;for(auto byte:bsp){revision^=byte;revision*=1099511628211ull;}
                // A lighting-mode switch must invalidate retained data even for the same BSP.
                revision^=hdr?0x484452ull:0x4c4452ull;
                Need(API().BeginScope(m_queue,name.c_str(),revision,optimize?1u:0u),"Begin native resource scope");
                m_start=State();m_dynamicRejected=false;
                if(m_progress){m_progress->BeginProgress();m_progressActive=true;}
                // Optional text reslist: quoted or unquoted logical paths, one per line.
                std::vector<uint8_t> manifest;
                {std::shared_lock<std::shared_mutex> lock(m_contentMutex);m_content->ReadFile("reslists/"+name+".lst",manifest,source,error);}
                if(!manifest.empty())ReadManifest(manifest);
                // BSP AI graph is a real anonymous preload used by SDK ai_networkmanager.cpp.
                uint64_t timestamp=0;
                {std::shared_lock<std::shared_mutex> lock(m_contentMutex);if(m_content->GetFileTimestamp("maps/graphs/"+name+".ain",timestamp,error))
                    AddAnonymous("maps/graphs/"+name+".ain");}
                for(auto* loader:m_loaders)if(loader)loader->PurgeUnreferencedResources();
                Need(API().Batch(m_queue,0),"Start gathered preload I/O");Drain(LOADERPRIORITY_DURINGPRELOAD);return true;
            }
            catch(const std::exception& error)
            {
                Log(BlueTier0LogLevel::Error,error.what());
                if(m_queue&&State().loading)EndMapLoading(true);return false;
            }
        }
        void EndMapLoading(bool abort)override
        {
            Ready();if(!State().loading)return;if(m_dispatch)throw std::runtime_error("Cannot end map loading inside a resource callback.");
            Need(API().Batch(m_queue,0),"Release resource batch");if(abort)Need(API().Cancel(m_queue),"Cancel map resource I/O");
            Drain(abort?0:LOADERPRIORITY_BEFOREPLAY);Need(API().EndScope(m_queue,abort?1u:0u),"End native resource scope");
            for(auto* loader:m_loaders)if(loader)loader->OnEndMapLoading(abort);
            EndProgress();
        }
        bool AddJob(const LoaderJob_t* input)override
        {
            Ready();if(m_frozen||!input||!input->m_pFilename||input->m_nBytesToRead<0||
                unsigned(input->m_Priority)>LOADERPRIORITY_DURINGPRELOAD)return false;
            try
            {
                auto envelope=std::make_unique<Envelope>();envelope->sdk=*input;envelope->name=Path(input->m_pFilename);
                envelope->tag=input->m_pPathID&&*input->m_pPathID?input->m_pPathID:"GAME";
                envelope->sdk.m_pFilename=envelope->name.c_str();envelope->sdk.m_pPathID=envelope->tag.c_str();
                if(_stricmp(envelope->tag.c_str(),"GAME"))throw std::runtime_error("Queued resource reader currently supports the GAME search path only.");
                BlueResourceRequest request{};request.size=sizeof(request);request.name=envelope->name.c_str();request.pathTag="GAME";
                request.priority=input->m_Priority;request.offset=input->m_nStartOffset;request.limit=input->m_nBytesToRead;
                request.flags=!input->m_pCallback&&!input->m_pTargetData?BLUE_RESOURCE_RETAIN:0u;
                // Allocate callback metadata before submitting I/O, so an allocation failure cannot orphan a job.
                auto pending=m_envelopes.emplace(0,std::move(envelope));if(!pending.second)throw std::runtime_error("Reentrant queue submission.");
                uint64_t id=0;const auto result=API().Submit(m_queue,&request,&id);
                auto node=m_envelopes.extract(pending.first);
                if(result!=R::Ok){Need(result,"Submit actual resource I/O");return false;}
                node.key()=id;m_envelopes.insert(std::move(node));return true;
            }
            catch(const std::exception& error){Log(BlueTier0LogLevel::Error,error.what());return false;}
        }
        void AddMapResource(const char* path)override
        {Ready();if(!CreateResource(path))throw std::runtime_error("A map resource was rejected by its actual preloader.");}
        void DynamicLoadMapResource(const char* path,DynamicResourceCallback_t callback,void* first,void* second)override
        {
            Ready();if(m_frozen||State().loading)throw std::runtime_error("Dynamic resource loading is unavailable in this lifecycle phase.");
            if(!State().dynamic)m_dynamicRejected=false;
            Need(API().Dynamic(m_queue,1),"Begin dynamic resource loading");
            const auto name=Path(path);if(!CreateResource(name.c_str())){m_dynamicRejected=true;Log(BlueTier0LogLevel::Error,"Dynamic resource preloader rejected the requested resource.");return;}
            m_dynamic.push_back({name,callback,first,second});
        }
        void QueueDynamicLoadFunctor(CFunctor* functor)override
        {Ready();if(m_frozen||!functor)throw std::runtime_error("Invalid dynamic resource functor.");if(!State().dynamic)m_dynamicRejected=false;Need(API().Dynamic(m_queue,1),"Begin dynamic functor phase");m_functors.emplace_back(functor);}
        bool CompleteDynamicLoad()override
        {
            Ready();if(m_dispatch)return false;Drain(0);
            auto notices=std::move(m_dynamic);m_dynamic.clear();auto functors=std::move(m_functors);m_functors.clear();
            Dispatch guard(*this);for(const auto& item:notices)if(item.callback)item.callback(item.name.c_str(),item.first,item.second);
            for(auto& f:functors)(*f.value)();
            if(m_dynamic.empty()&&m_functors.empty()&&FinishedIO())Need(API().Dynamic(m_queue,0),"End dynamic resource loading");
            return !m_dynamicRejected&&m_dynamic.empty()&&m_functors.empty()&&FinishedIO();
        }
        void QueueCleanupDynamicLoadFunctor(CFunctor* functor)override
        {Ready();if(!functor)throw std::runtime_error("Invalid resource cleanup functor.");if(m_frozen){FunctorRef owned(functor);(*owned.value)();return;}m_cleanup.emplace_back(functor);}
        bool CleanupDynamicLoad()override
        {
            Ready();if(m_dispatch)return false;const bool complete=CompleteDynamicLoad();if(!complete&&!FinishedIO())return false;
            auto functors=std::move(m_cleanup);m_cleanup.clear();Dispatch guard(*this);for(auto& f:functors)(*f.value)();return complete&&m_cleanup.empty();
        }
        bool ClaimAnonymousJob(const char* path,QueuedLoaderCallback_t callback,void* first,void* second=nullptr)override
        {
            Ready();if(m_frozen||!callback)return false;Pump();uint64_t retained=0;
            if(API().Find(m_queue,path,"GAME",&retained)!=R::Ok)return false;
            auto envelope=std::make_unique<Envelope>();envelope->name=Path(path);envelope->tag="GAME";
            envelope->sdk.m_pCallback=callback;envelope->sdk.m_pContext=first;envelope->sdk.m_pContext2=second;
            auto pending=m_envelopes.emplace(0,std::move(envelope));if(!pending.second)return false;
            uint64_t token=0;const auto result=API().Replay(m_queue,retained,&token);auto node=m_envelopes.extract(pending.first);
            if(result!=R::Ok)return false;node.key()=token;m_envelopes.insert(std::move(node));return true;
        }
        bool ClaimAnonymousJob(const char* path,void** output,int* size,LoaderError_t* error=nullptr)override
        {
            Ready();if(!output||!size)return false;*output=nullptr;*size=0;if(error)*error=LOADERERROR_FILEOPEN;Pump();uint64_t token=0;
            if(API().Find(m_queue,path,"GAME",&token)!=R::Ok)return false;
            uint64_t bytes=0;auto r=API().Read(m_queue,token,nullptr,0,&bytes);if(r!=R::BufferTooSmall&&r!=R::Ok)return false;
            void* memory=bytes?Memory().Allocate(bytes):nullptr;if(bytes&&!memory){if(error)*error=LOADERERROR_READING;return false;}
            r=API().Read(m_queue,token,static_cast<uint8_t*>(memory),bytes,&bytes);
            if(r!=R::Ok){if(memory)Memory().Release(memory);if(error)*error=LOADERERROR_READING;return false;}
            *output=memory;*size=int(bytes);if(error)*error=LOADERERROR_NONE;return true;
        }
        bool IsMapLoading()const override{return State().loading!=0;}
        bool IsSameMapLoading()const override{return State().sameScope!=0;}
        bool IsFinished()const override
        {auto& self=*const_cast<QueuedLoader*>(this);self.Pump();return self.FinishedIO()&&m_dynamic.empty()&&m_functors.empty()&&m_cleanup.empty();}
        bool IsBatching()const override{return State().batching!=0;}
        bool IsDynamic()const override{return State().dynamic!=0;}
        int GetSpewDetail()const override{Owner();return LOADER_DETAIL_NONE;}
        void PurgeAll()override
        {
            Ready();if(m_dispatch)throw std::runtime_error("Cannot purge resources inside their callbacks.");
            if(State().loading)EndMapLoading(true);else{Need(API().Cancel(m_queue),"Cancel pending resources");Drain(0);}
            m_dynamic.clear();m_functors.clear();m_cleanup.clear();Need(API().Dynamic(m_queue,0),"Clear dynamic scope");
            for(auto* loader:m_loaders)if(loader)loader->PurgeAll();
            // A preloader may have submitted cleanup reads. Finish them before releasing buffers.
            Drain(0);Need(API().Purge(m_queue),"Purge native resource buffers");m_dynamicRejected=false;
        }
        void Pump()
        {
            Ready();if(m_dispatch)return;Dispatch guard(*this);
            for(unsigned budget=0;budget<1024;++budget)if(!DeliverOne(0))break;
            Progress();
        }
        void PrepareUnload()
        {
            Ready();if(m_frozen)return;if(m_dispatch)throw std::runtime_error("Cannot unload resource callbacks from inside a callback.");
            // Run while the game DLL and its callback objects are still alive.
            // Reentrant callbacks cannot start fresh I/O during teardown.
            m_frozen=true;
            if(State().loading)EndMapLoading(true);
            Need(API().Cancel(m_queue),"Cancel resources before game shutdown");Drain(0);
            if(State().dynamic)CompleteDynamicLoad();CleanupDynamicLoad();
            Need(API().Cancel(m_queue),"Finish callback I/O before unload");Drain(0);EndProgress();
            m_loaders.fill(nullptr);m_progress=nullptr;m_progressActive=false;
            m_dynamic.clear();m_functors.clear();m_cleanup.clear();
        }
    private:
        struct Dispatch{QueuedLoader& owner;explicit Dispatch(QueuedLoader& o):owner(o){++owner.m_dispatch;}~Dispatch(){--owner.m_dispatch;}};
        void Owner()const{if(std::this_thread::get_id()!=m_owner)throw std::runtime_error("QueuedLoader SDK calls require the Source host thread.");}
        void Ready()const{Owner();if(!m_queue)throw std::runtime_error("QueuedLoader is not initialized.");}
        BlueResourceQueueStatus State()const
        {Ready();BlueResourceQueueStatus s{};s.size=sizeof(s);Need(API().Status(m_queue,&s),"Read native resource queue state");return s;}
        bool FinishedIO()const{const auto s=State();return !s.queued&&!s.running&&!s.ready;}
        static R __cdecl ReadResource(void* user,const char* path,const char* tag,BlueResourceView* output)
        {
            *output={};auto& self=*static_cast<QueuedLoader*>(user);
            try
            {
                if(tag&&*tag&&_stricmp(tag,"GAME"))return R::NotReady;
                auto bytes=std::make_unique<std::vector<uint8_t>>();std::string source,error;
                std::shared_lock<std::shared_mutex> lock(self.m_contentMutex);
                if(!self.m_content||!self.m_content->ReadFile(path,*bytes,source,error))return R::NotReady;
                output->data=bytes->data();output->bytes=bytes->size();output->lease=bytes.release();return R::Ok;
            }
            catch(const std::bad_alloc&){return R::AllocationFailed;}catch(...){return R::InternalError;}
        }
        static void __cdecl ReleaseResource(void*,BlueResourceView* view)
        {delete static_cast<std::vector<uint8_t>*>(view->lease);*view={};}
        void AddAnonymous(const std::string& name)
        {LoaderJob_t job;job.m_pFilename=name.c_str();job.m_pPathID="GAME";job.m_Priority=LOADERPRIORITY_DURINGPRELOAD;if(!AddJob(&job))throw std::runtime_error("Cannot submit anonymous map resource.");}
        bool CreateResource(const char* path)
        {
            if(m_frozen)return false;const auto name=Path(path);auto dot=name.find_last_of('.');const auto ext=dot==std::string::npos?std::string{}:name.substr(dot);
            ResourcePreload_t type=RESOURCEPRELOAD_UNKNOWN;
            if(ext==".mdl")type=RESOURCEPRELOAD_MODEL;else if(ext==".vmt")type=RESOURCEPRELOAD_MATERIAL;
            else if(ext==".wav"||ext==".mp3")type=RESOURCEPRELOAD_SOUND;else if(ext==".vhv")type=RESOURCEPRELOAD_STATICPROPLIGHTING;
            else if(ext==".vtf")type=RESOURCEPRELOAD_CUBEMAP;
            if(type!=RESOURCEPRELOAD_UNKNOWN)
            {
                if(!m_loaders[type]){Log(BlueTier0LogLevel::Error,("No real preloader installed for "+name).c_str());return false;}
                return m_loaders[type]->CreateResource(name.c_str());
            }
            if(m_loaders[RESOURCEPRELOAD_ANONYMOUS])return m_loaders[RESOURCEPRELOAD_ANONYMOUS]->CreateResource(name.c_str());
            if(ext==".ain"||ext==".vcd"||ext==".txt"||ext==".dat"||ext==".bsp"){AddAnonymous(name);return true;}
            Log(BlueTier0LogLevel::Warning,("Unrecognized map resource: "+name).c_str());return false;
        }
        void ReadManifest(const std::vector<uint8_t>& data)
        {
            if(data.size()>16u*1024*1024)throw std::runtime_error("Resource list exceeds 16 MiB.");
            for(auto c:data)if(!c)throw std::runtime_error("Resource list contains NUL.");std::string text(data.begin(),data.end());
            size_t start=text.compare(0,3,"\xEF\xBB\xBF")==0?3:0;
            while(start<text.size())
            {
                auto end=text.find_first_of("\r\n",start);auto row=text.substr(start,end==std::string::npos?end:end-start);start=end==std::string::npos?text.size():end+1;
                const auto first=row.find_first_not_of(" \t");if(first==std::string::npos||row.compare(first,2,"//")==0)continue;
                std::string name;if(row[first]=='"'){auto close=row.find('"',first+1);if(close==std::string::npos)throw std::runtime_error("Unclosed reslist quote.");name=row.substr(first+1,close-first-1);}
                else{auto last=row.find_first_of(" \t",first);name=row.substr(first,last==std::string::npos?last:last-first);}
                AddMapResource(name.c_str());
            }
        }
        bool DeliverOne(uint32_t priority)
        {
            BlueResourceCompletion info{};info.size=sizeof(info);const auto r=API().Take(m_queue,priority,&info);if(r==R::NotReady)return false;Need(r,"Take completed resource I/O");
            auto entry=m_envelopes.find(info.job);if(entry==m_envelopes.end())throw std::runtime_error("Native I/O completion has no SDK callback envelope.");
            auto envelope=std::move(entry->second);m_envelopes.erase(entry);
            struct Complete{uint64_t queue,job;~Complete(){if(API().Complete(queue,job)!=R::Ok)BlueTier0Binding::Fail("Cannot complete native resource delivery.");}}complete{m_queue,info.job};
            LoaderError_t error=info.result==R::Ok?LOADERERROR_NONE:(!info.cancelled&&info.result==R::NotReady?LOADERERROR_FILEOPEN:LOADERERROR_READING);
            auto& sdk=envelope->sdk;void* buffer=sdk.m_pTargetData;bool owned=false;uint64_t bytes=info.bytes;
            if(!sdk.m_pCallback&&!sdk.m_pTargetData)
            {if(error!=LOADERERROR_NONE)Log(BlueTier0LogLevel::Warning,("Anonymous resource I/O failed: "+envelope->name).c_str());return true;}
            if(info.result==R::Ok&&bytes)
            {
                if(!buffer){buffer=Memory().Allocate(bytes);if(!buffer)throw std::bad_alloc();owned=true;}
                const auto read=API().Read(m_queue,info.job,static_cast<uint8_t*>(buffer),bytes,&bytes);if(read!=R::Ok){error=LOADERERROR_READING;bytes=0;}
            }
            struct Buffer{void* value;bool release;~Buffer(){if(release&&value&&!Memory().Release(value))BlueTier0Binding::Fail("Resource transfer buffer ownership mismatch.");}}temporary{buffer,owned};
            if(error!=LOADERERROR_NONE)Log(BlueTier0LogLevel::Warning,("Resource I/O failed: "+envelope->name).c_str());
            if(sdk.m_pCallback)
            {
                if(owned&&sdk.m_bPersistTargetData&&error==LOADERERROR_NONE)temporary.release=false;
                sdk.m_pCallback(sdk.m_pContext,sdk.m_pContext2,error==LOADERERROR_NONE?buffer:nullptr,int(bytes),error);
            }
            return true;
        }
        void Drain(uint32_t priority)
        {
            if(m_dispatch)throw std::runtime_error("Cannot synchronously drain resources inside a resource callback.");
            Need(API().Batch(m_queue,0),"Start queued I/O before wait");
            for(unsigned round=0;round<65536;++round)
            {
                const auto wait=API().Wait(m_queue,priority,5);if(wait!=R::NotReady)Need(wait,"Wait for actual resource reads");
                bool delivered=false;{Dispatch guard(*this);for(unsigned budget=0;budget<2048&&DeliverOne(priority);++budget)delivered=true;}
                Progress();
                if(wait==R::Ok&&!delivered)break;
                if(round==65535)throw std::runtime_error("Resource callbacks submitted an unbounded I/O chain.");
            }
            Progress();
        }
        void Progress()
        {if(m_progressActive&&m_progress){const auto s=State();const auto total=s.submitted-m_start.submitted;const auto done=s.completed-m_start.completed;m_progress->UpdateProgress(total?std::clamp(float(double(done)/double(total)),0.f,1.f):1.f);}}
        void EndProgress(){if(m_progressActive&&m_progress)m_progress->EndProgress();m_progressActive=false;}
        std::thread::id m_owner=std::this_thread::get_id();std::wstring m_directory;CreateInterfaceFn m_factory=nullptr;
        BlueResourceQueue m_queue=0;std::unique_ptr<ContentSystem> m_content;std::shared_mutex m_contentMutex;
        std::array<IResourcePreload*,RESOURCEPRELOAD_COUNT> m_loaders{};ILoaderProgress* m_progress=nullptr;
        std::map<uint64_t,std::unique_ptr<Envelope>> m_envelopes;
        std::vector<DynamicNotice> m_dynamic;std::vector<FunctorRef> m_functors,m_cleanup;
        BlueResourceQueueStatus m_start{};uint32_t m_dispatch=0;bool m_progressActive=false,m_frozen=false,m_dynamicRejected=false;
    };
    static_assert(!std::is_abstract_v<QueuedLoader>,"Implement the entire SDK QueuedLoader interface.");
    std::unique_ptr<QueuedLoader> g_loader;std::wstring g_directory;
}
bool BlueBridge_InitializeQueuedLoader(const wchar_t* directory,CreateInterfaceFn factory)
{
    if(!directory||!*directory||!factory)return false;if(g_loader)return g_directory==directory;
    try
    {
        std::wstring saved(directory);auto loader=std::make_unique<QueuedLoader>(directory);
        if(!loader->Connect(factory)||loader->Init()!=INIT_OK)return false;
        if(BlueBridge_RegisterSourceTestInterface(QUEUEDLOADER_INTERFACE_VERSION,loader.get())!=1u){loader->Disconnect();return false;}
        g_directory.swap(saved);g_loader=std::move(loader);
        Log(BlueTier0LogLevel::Info,"QueuedLoaderVersion004 registered; actual Engine asynchronous reads and SDK completion delivery are connected.");return true;
    }
    catch(const std::exception& error){Log(BlueTier0LogLevel::Error,error.what());return false;}
}
void BlueBridge_PumpQueuedLoader(){if(g_loader)g_loader->Pump();}
void BlueBridge_PrepareQueuedLoaderUnload(){if(g_loader)g_loader->PrepareUnload();}
void BlueBridge_ShutdownQueuedLoader()
{
    if(!g_loader)return;BlueBridge_UnregisterSourceTestInterface(QUEUEDLOADER_INTERFACE_VERSION,g_loader.get());
    g_loader->Disconnect();g_loader.reset();g_directory.clear();
}
bool BlueBridge_BeginQueuedMap(const char* map){return g_loader&&g_loader->BeginMapLoading(map,false,true);}
void BlueBridge_EndQueuedMap(bool aborted){if(g_loader)g_loader->EndMapLoading(aborted);}
