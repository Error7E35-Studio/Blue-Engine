// Copyright (c) 2026 Error7E35 Studio (Blue Engine contributions).
// See the repository LICENSE.txt for Blue Engine licensing terms.

// Source ABI 仅在 Bridge 内使用；预算、句柄、锁和 LRU 状态由 Engine 持有。
// SDK layouts stay in Bridge; Engine owns budget, handle, lock and eviction state.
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
#include <cassert>
#include "BridgeExport.h"
#include "BlueWorldServiceBinding.h"
#include "../../Blue Engine Core/Engine/BlueResourceCacheAPI.h"
#include "datacache/idatacache.h"
#include <algorithm>
#include <climits>
#include <cstdio>
#include <cstring>
#include <map>
#include <memory>
#include <string>
#include <type_traits>

extern "C" BLUE_BRIDGE_API uint32_t __cdecl BlueBridge_RegisterSourceTestInterface(const char*,void*);
void BlueBridge_UnregisterSourceTestInterface(const char*,void*);
namespace
{
    using R=BlueEntityResult;
    const BlueResourceCacheAPI& API()
    {
        const auto& a=BlueWorldServiceBinding::Acquire<BlueResourceCacheAPI>("BlueEngine_GetResourceCacheAPI",1);
        if(!a.Create || !a.Destroy || !a.Configure || !a.AddSection || !a.RemoveSection || !a.ReadStatus ||
            !a.EnsureCapacity || !a.Add || !a.Find || !a.Remove || !a.Access || !a.Release || !a.Touch ||
            !a.Resize || !a.Frame || !a.Flush || !a.Purge || !a.Visit || !a.Mutex || !a.Drain)
            BlueTier0Binding::Fail("Incomplete Engine resource-cache API.");
        return a;
    }
    void Log(BlueTier0LogLevel level,const char* text)
    {BlueTier0Binding::Get().WriteText(level,"SourceDataCache",text);}
    void Need(R status,const char* operation)
    {
        if(status==R::Ok)return;
        char text[256]{};std::snprintf(text,sizeof(text),"%s failed: Engine status=%u",operation,uint32_t(status));
        Log(BlueTier0LogLevel::Error,text);BlueTier0Binding::Fail(text);
    }
    unsigned Small(uint64_t n){return static_cast<unsigned>((std::min)(n,uint64_t(UINT_MAX)));}
    BlueResourceLimits Limits(const DataCacheLimits_t& v){return{v.nMaxBytes,v.nMaxItems,v.nMinBytes,v.nMinItems};}
    void Convert(const BlueResourceStatus& value,DataCacheStatus_t* status,DataCacheLimits_t* limits)
    {
        if(status)*status={Small(value.bytes),Small(value.items),Small(value.lockedBytes),Small(value.lockedItems),Small(value.findRequests),Small(value.findHits)};
        if(limits)*limits=DataCacheLimits_t(Small(value.limits.maxBytes),Small(value.limits.maxItems),Small(value.limits.minBytes),Small(value.limits.minItems));
    }
    uint32_t Options(unsigned value)
    {
        // 调试用强制搬移不适用于含虚表/内部指针的借用资源，不伪造重定位成功。
        if(value&~unsigned(DC_TRACE_ACTIVITY|DC_ALWAYS_MISS|DC_VALIDATE))
            BlueTier0Binding::Fail("DataCache options: forced opaque-object relocation is not supported.");
        return (value&DC_TRACE_ACTIVITY?BLUE_CACHE_TRACE:0u)|(value&DC_ALWAYS_MISS?BLUE_CACHE_ALWAYS_MISS:0u)|(value&DC_VALIDATE?BLUE_CACHE_VALIDATE:0u);
    }
    uint64_t Token(DataCacheHandle_t handle){return static_cast<uint64_t>(reinterpret_cast<uintptr_t>(handle));}
    DataCacheHandle_t Handle(uint64_t token){return reinterpret_cast<DataCacheHandle_t>(static_cast<uintptr_t>(token));}
    std::string Key(const char* name)
    {
        if(!name || !*name)return{};size_t n=0;while(n<=DC_MAX_CLIENT_NAME && name[n])++n;
        if(n>DC_MAX_CLIENT_NAME)return{};std::string key(name,n);
        for(char& c:key)if(c>='A'&&c<='Z')c=char(c-'A'+'a');return key;
    }
    struct Transaction
    {
        uint64_t cache;
        explicit Transaction(uint64_t id):cache(id){Need(API().Mutex(cache,1),"Lock data cache");}
        ~Transaction(){Need(API().Mutex(cache,0),"Unlock data cache");}
    };
    class SharedCache;
    class Section final:public IDataCacheSection
    {
    public:
        Section(SharedCache* owner,uint64_t cache,IDataCacheClient* client,const char* name)
            :m_owner(owner),m_cache(cache),m_client(client),m_name(name){}
        IDataCache* GetSharedCache() override;
        const char* GetName() override{return m_name.c_str();}
        void SetLimits(const DataCacheLimits_t& limits) override
        {Transaction lock(m_cache);auto value=Limits(limits);Need(API().Configure(m_cache,m_section,&value,nullptr),"Set section limits");}
        void SetOptions(unsigned options) override
        {Transaction lock(m_cache);auto value=Options(options);Need(API().Configure(m_cache,m_section,nullptr,&value),"Set section options");}
        void GetStatus(DataCacheStatus_t* status,DataCacheLimits_t* limits=nullptr) override
        {Transaction lock(m_cache);Convert(State(),status,limits);}
        void EnsureCapacity(unsigned bytes,unsigned items=1) override
        {
            Transaction lock(m_cache);const auto r=API().EnsureCapacity(m_cache,m_section,bytes,items);
            if(r==R::NotReady)Log(BlueTier0LogLevel::Warning,"EnsureCapacity could not evict pinned/vetoed resources; Add may fail.");
            else Need(r,"Ensure section capacity");
        }
        bool Add(DataCacheClientID_t key,const void* data,unsigned bytes,DataCacheHandle_t* output) override
        {return AddEx(key,data,bytes,DCAF_DEFAULT,output);}
        bool AddEx(DataCacheClientID_t key,const void* data,unsigned bytes,unsigned flags,DataCacheHandle_t* output) override
        {
            Transaction lock(m_cache);if(!output)return false;*output=DC_INVALID_HANDLE;
            if(flags&~unsigned(DCAF_LOCK))return false;uint64_t item=0;
            const auto r=API().Add(m_cache,m_section,static_cast<uint64_t>(key),data,bytes,flags&DCAF_LOCK?1u:0u,&item);
            if(r==R::NotReady || r==R::InvalidArgument || r==R::AllocationFailed)return false;
            Need(r,"Add cache resource");*output=Handle(item);return true;
        }
        DataCacheHandle_t Find(DataCacheClientID_t key) override
        {
            Transaction lock(m_cache);uint64_t item=0;const auto r=API().Find(m_cache,m_section,static_cast<uint64_t>(key),&item);
            if(r==R::NotReady)return DC_INVALID_HANDLE;Need(r,"Find cache resource");return Handle(item);
        }
        DataCacheRemoveResult_t Remove(DataCacheHandle_t item,const void** data,unsigned* bytes=nullptr,bool notify=false) override
        {
            Transaction lock(m_cache);BlueResourceInfo info{};info.size=sizeof(info);
            const auto r=API().Remove(m_cache,m_section,Token(item),notify?1u:0u,&info);
            if(r==R::InvalidHandle)return DC_NOT_FOUND;if(r==R::NotReady)return DC_LOCKED;
            Need(r,"Remove cache resource");if(data)*data=info.data;if(bytes)*bytes=Small(info.bytes);return DC_OK;
        }
        bool IsPresent(DataCacheHandle_t item) override
        {Transaction lock(m_cache);BlueResourceInfo info{};return Read(item,BLUE_CACHE_INFO,info);}
        void* Lock(DataCacheHandle_t item) override{return GetItem(item,BLUE_CACHE_LOCK);}
        int Unlock(DataCacheHandle_t item) override{return Release(item,false);}
        void* Get(DataCacheHandle_t item,bool frame=false) override
        {return GetItem(item,frame?BLUE_CACHE_FRAME:BLUE_CACHE_GET);}
        void* GetNoTouch(DataCacheHandle_t item,bool frame=false) override
        {return GetItem(item,frame?BLUE_CACHE_FRAME_NO_TOUCH:BLUE_CACHE_GET_NO_TOUCH);}
        int BeginFrameLocking() override{return Frame(0);}
        bool IsFrameLocking() override{Transaction lock(m_cache);return State().frameDepth!=0;}
        void* FrameLock(DataCacheHandle_t item) override{return GetItem(item,BLUE_CACHE_FRAME);}
        int EndFrameLocking() override{return Frame(1);}
        int* GetFrameUnlockCounterPtr() override{Transaction lock(m_cache);Sync();return &m_frameCounter;}
        int GetLockCount(DataCacheHandle_t item) override
        {Transaction lock(m_cache);BlueResourceInfo info{};return Read(item,BLUE_CACHE_INFO,info)?int((std::min)(info.manualLocks,uint32_t(INT_MAX))):0;}
        int BreakLock(DataCacheHandle_t item) override{return Release(item,true);}
        bool Touch(DataCacheHandle_t item) override{return TouchItem(item,0);}
        bool Age(DataCacheHandle_t item) override{return TouchItem(item,1);}
        unsigned Flush(bool unlockedOnly=true,bool notify=true) override
        {Transaction lock(m_cache);uint64_t bytes=0;Need(API().Flush(m_cache,m_section,unlockedOnly?1u:0u,notify?1u:0u,&bytes),"Flush section");Sync();return Small(bytes);}
        unsigned Purge(unsigned bytes) override
        {Transaction lock(m_cache);uint64_t freed=0;Need(API().Purge(m_cache,m_section,bytes,&freed),"Purge section");return Small(freed);}
        void OutputReport(DataCacheReportType_t type=DC_SUMMARY_REPORT) override;
        void UpdateSize(DataCacheHandle_t item,unsigned bytes) override
        {Transaction lock(m_cache);Need(API().Resize(m_cache,m_section,Token(item),bytes),"Update resource size");}
        void LockMutex() override{Need(API().Mutex(m_cache,1),"Explicit section mutex lock");}
        void UnlockMutex() override{Need(API().Mutex(m_cache,0),"Explicit section mutex unlock");}
        void Sync(){const auto v=State();const auto bits=uint32_t(v.frameCounter);static_assert(sizeof(bits)==sizeof(m_frameCounter));std::memcpy(&m_frameCounter,&bits,sizeof(bits));}
        uint64_t Id()const{return m_section;}
        void SetId(uint64_t value){m_section=value;}
        IDataCacheClient* Client()const{return m_client;}
        static uint32_t __cdecl Notify(void* context,const BlueResourceEvent* event)
        {
            auto& self=*static_cast<Section*>(context);
            if(event->reason==BLUE_CACHE_ACTIVITY)
            {
                char text[192]{};std::snprintf(text,sizeof(text),"Cache activity: section=%s key=%llu bytes=%llu",self.m_name.c_str(),
                    static_cast<unsigned long long>(event->resource.key),static_cast<unsigned long long>(event->resource.bytes));
                Log(BlueTier0LogLevel::Debug,text);return 1;
            }
            DataCacheNotificationType_t type;
            switch(event->reason)
            {case BLUE_CACHE_AGE:type=DC_AGE_DISCARD;break;case BLUE_CACHE_FLUSH:type=DC_FLUSH_DISCARD;break;
             case BLUE_CACHE_REMOVED:type=DC_REMOVED;break;default:return 0;}
            if(event->resource.frameLocked)self.Sync();
            const DataCacheNotification_t notification{type,self.m_name.c_str(),static_cast<DataCacheClientID_t>(event->resource.key),event->resource.data,Small(event->resource.bytes)};
            return self.m_client->HandleCacheNotification(notification)?1u:0u;
        }
    private:
        BlueResourceStatus State(){BlueResourceStatus v{};v.size=sizeof(v);Need(API().ReadStatus(m_cache,m_section,&v),"Read section state");return v;}
        bool Read(DataCacheHandle_t item,uint32_t mode,BlueResourceInfo& info)
        {info={};info.size=sizeof(info);const auto r=API().Access(m_cache,m_section,Token(item),mode,&info);if(r==R::NotReady || r==R::InvalidHandle)return false;Need(r,"Access cache resource");return true;}
        void* GetItem(DataCacheHandle_t item,uint32_t mode)
        {Transaction lock(m_cache);BlueResourceInfo info{};return Read(item,mode,info)?const_cast<void*>(info.data):nullptr;}
        int Release(DataCacheHandle_t item,bool all)
        {
            Transaction lock(m_cache);uint32_t count=0;const auto r=API().Release(m_cache,m_section,Token(item),all?1u:0u,&count);
            if(r==R::InvalidHandle)return 0;Need(r,"Release cache lock");return int((std::min)(count,uint32_t(INT_MAX)));
        }
        int Frame(uint32_t action)
        {Transaction lock(m_cache);BlueResourceStatus status{};status.size=sizeof(status);Need(API().Frame(m_cache,m_section,action,&status),"Change frame-lock group");Sync();return int(status.frameDepth);}
        bool TouchItem(DataCacheHandle_t item,uint32_t oldest)
        {Transaction lock(m_cache);const auto r=API().Touch(m_cache,m_section,Token(item),oldest);if(r==R::InvalidHandle || r==R::NotReady)return false;Need(r,"Touch/age cache resource");return true;}
        SharedCache* m_owner;uint64_t m_cache,m_section=0;IDataCacheClient* m_client;
        std::string m_name;int m_frameCounter=0;
    };

    class SharedCache final:public IDataCache
    {
    public:
        bool Connect(CreateInterfaceFn factory) override
        {if(!factory || (m_factory && m_factory!=factory))return false;m_factory=factory;return true;}
        void Disconnect() override{m_factory=nullptr;}
        void* QueryInterface(const char* version) override
        {return version && std::strcmp(version,DATACACHE_INTERFACE_VERSION)==0?static_cast<IDataCache*>(this):nullptr;}
        InitReturnVal_t Init() override
        {if(!m_factory)return INIT_FAILED;if(!m_cache && API().Create(256ull*1024*1024,&m_cache)!=R::Ok)return INIT_FAILED;return INIT_OK;}
        void Shutdown() override
        {if(!m_cache)return;Need(API().Destroy(m_cache,1),"Destroy shared cache");m_sections.clear();m_cache=0;}
        void SetSize(int bytes) override
        {
            Transaction lock(m_cache);if(bytes< -1)BlueTier0Binding::Fail("Invalid DataCache byte budget.");
            auto limits=State().limits;limits.maxBytes=bytes==-1?UINT_MAX:uint64_t(bytes);
            Need(API().Configure(m_cache,0,&limits,nullptr),"Set shared-cache budget");Sync();
        }
        void SetOptions(unsigned options) override
        {Transaction lock(m_cache);const auto value=Options(options);Need(API().Configure(m_cache,0,nullptr,&value),"Set cache options");}
        void SetSectionLimits(const char* name,const DataCacheLimits_t& limits) override
        {Transaction lock(m_cache);auto i=m_sections.find(Key(name));if(i!=m_sections.end())i->second->SetLimits(limits);}
        void GetStatus(DataCacheStatus_t* status,DataCacheLimits_t* limits=nullptr) override
        {Transaction lock(m_cache);Convert(State(),status,limits);}
        IDataCacheSection* AddSection(IDataCacheClient* client,const char* name,const DataCacheLimits_t& limits=DataCacheLimits_t(),bool fastFind=false) override
        {
            Transaction lock(m_cache);const auto key=Key(name);if(!client || key.empty() || m_sections.count(key))return nullptr;
            auto section=std::make_unique<Section>(this,m_cache,client,name);auto value=Limits(limits);uint64_t token=0;
            const auto r=API().AddSection(m_cache,name,&value,&Section::Notify,section.get(),&token);
            if(r==R::NotReady || r==R::InvalidArgument || r==R::AllocationFailed)return nullptr;
            Need(r,"Add cache section");section->SetId(token);auto* result=section.get();
            try{m_sections.emplace(key,std::move(section));}
            catch(...){Need(API().RemoveSection(m_cache,token,0),"Rollback cache section");throw;}
            // Engine always supplies an indexed key lookup; fastFind does not alter semantics.
            (void)fastFind;return result;
        }
        void RemoveSection(const char* name,bool notify=true) override
        {
            Transaction lock(m_cache);auto i=m_sections.find(Key(name));if(i==m_sections.end())return;
            Need(API().RemoveSection(m_cache,i->second->Id(),notify?1u:0u),"Remove cache section");m_sections.erase(i);
        }
        IDataCacheSection* FindSection(const char* name) override
        {Transaction lock(m_cache);auto i=m_sections.find(Key(name));return i==m_sections.end()?nullptr:i->second.get();}
        unsigned Purge(unsigned bytes) override
        {Transaction lock(m_cache);uint64_t freed=0;Need(API().Purge(m_cache,0,bytes,&freed),"Purge shared cache");return Small(freed);}
        unsigned Flush(bool unlockedOnly=true,bool notify=true) override
        {Transaction lock(m_cache);uint64_t freed=0;Need(API().Flush(m_cache,0,unlockedOnly?1u:0u,notify?1u:0u,&freed),"Flush shared cache");Sync();return Small(freed);}
        void OutputReport(DataCacheReportType_t type=DC_SUMMARY_REPORT,const char* name=nullptr) override
        {
            Transaction lock(m_cache);
            if(type<DC_SUMMARY_REPORT || type>DC_DETAIL_REPORT_LRU){Log(BlueTier0LogLevel::Warning,"Invalid cache report type.");return;}
            if(name){auto i=m_sections.find(Key(name));if(i!=m_sections.end())Report(*i->second,type);return;}
            const auto s=State();char text[256]{};std::snprintf(text,sizeof(text),"Shared cache: bytes=%llu items=%llu lockedBytes=%llu sections=%zu",
                static_cast<unsigned long long>(s.bytes),static_cast<unsigned long long>(s.items),static_cast<unsigned long long>(s.lockedBytes),m_sections.size());
            Log(BlueTier0LogLevel::Info,text);
            if(type!=DC_SUMMARY_REPORT)for(auto& p:m_sections)Report(*p.second,type);
        }
        void PrepareUnload(){if(!m_cache)return;Transaction lock(m_cache);Need(API().Drain(m_cache),"Release cache resources before game DLL unload");Sync();}
    private:
        BlueResourceStatus State(){BlueResourceStatus s{};s.size=sizeof(s);Need(API().ReadStatus(m_cache,0,&s),"Read shared cache state");return s;}
        void Sync(){for(auto& p:m_sections)p.second->Sync();}
        static void __cdecl PrintItem(void* context,const BlueResourceInfo* item)
        {
            auto& section=*static_cast<Section*>(context);char name[DC_MAX_ITEM_NAME+1]{};
            const DataCacheNotification_t notification{DC_PRINT_INF0,section.GetName(),static_cast<DataCacheClientID_t>(item->key),item->data,Small(item->bytes)};
            if(section.Client()->HandleCacheNotification(notification))return;
            const bool named=section.Client()->GetItemName(static_cast<DataCacheClientID_t>(item->key),item->data,name,sizeof(name));
            name[sizeof(name)-1]=0;char text[1024]{};
            std::snprintf(text,sizeof(text),"  %s key=%llu bytes=%llu locks=%u frame=%u name=%s",section.GetName(),
                static_cast<unsigned long long>(item->key),static_cast<unsigned long long>(item->bytes),item->manualLocks,item->frameLocked,named?name:"<unnamed>");
            Log(BlueTier0LogLevel::Info,text);
        }
        void Report(Section& section,DataCacheReportType_t type)
        {
            DataCacheStatus_t status{};DataCacheLimits_t limits;section.GetStatus(&status,&limits);char text[256]{};
            std::snprintf(text,sizeof(text),"Section %s: bytes=%u/%u items=%u/%u locked=%u hits=%u/%u",section.GetName(),status.nBytes,limits.nMaxBytes,
                status.nItems,limits.nMaxItems,status.nItemsLocked,status.nFindHits,status.nFindRequests);Log(BlueTier0LogLevel::Info,text);
            if(type!=DC_SUMMARY_REPORT)Need(API().Visit(m_cache,section.Id(),type==DC_DETAIL_REPORT_LRU?1u:0u,&PrintItem,&section),"Report cache items");
        }
        uint64_t m_cache=0;CreateInterfaceFn m_factory=nullptr;
        std::map<std::string,std::unique_ptr<Section>> m_sections;
    };
    IDataCache* Section::GetSharedCache(){return m_owner;}
    void Section::OutputReport(DataCacheReportType_t type){m_owner->OutputReport(type,m_name.c_str());}
    static_assert(!std::is_abstract_v<SharedCache>,"Implement the complete VDataCache003 vtable.");
    static_assert(!std::is_abstract_v<Section>,"Implement the complete IDataCacheSection vtable.");
    std::unique_ptr<SharedCache> g_cache;
}

bool BlueBridge_InitializeDataCache(CreateInterfaceFn factory)
{
    if(!factory)return false;if(g_cache)return g_cache->Connect(factory) && g_cache->Init()==INIT_OK;
    try
    {
        const auto module=GetModuleHandleW(L"Engine.dll");
        const auto query=module?reinterpret_cast<BlueResourceCacheGetAPIFn>(GetProcAddress(module,"BlueEngine_GetResourceCacheAPI")):nullptr;
        if(!query || !query(1,sizeof(BlueResourceCacheAPI)))
        {Log(BlueTier0LogLevel::Error,"Engine resource-cache API missing/incompatible; deploy the matching Engine.dll.");return false;}
        auto cache=std::make_unique<SharedCache>();if(!cache->Connect(factory) || cache->Init()!=INIT_OK)return false;
        if(BlueBridge_RegisterSourceTestInterface(DATACACHE_INTERFACE_VERSION,cache.get())!=1){cache->Shutdown();return false;}
        g_cache=std::move(cache);Log(BlueTier0LogLevel::Info,"VDataCache003 registered; real shared/section caches use Engine-owned LRU and lock state.");return true;
    }
    catch(...){Log(BlueTier0LogLevel::Error,"Data-cache provider initialization failed.");return false;}
}
void BlueBridge_PrepareDataCacheUnload(){if(g_cache)g_cache->PrepareUnload();}
void BlueBridge_ShutdownDataCache()
{
    if(!g_cache)return;
    // Owner callbacks may still query the factory during resource teardown.
    g_cache->Shutdown();
    BlueBridge_UnregisterSourceTestInterface(DATACACHE_INTERFACE_VERSION,g_cache.get());
    g_cache->Disconnect();g_cache.reset();
}
