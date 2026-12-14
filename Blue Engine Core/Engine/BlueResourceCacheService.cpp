// Copyright (c) 2026 Error7E35 Studio
// See the repository LICENSE.txt for Blue Engine licensing terms.

#include "BlueResourceCacheAPI.h"
#include "BlueWorldServicesInternal.h"
#include <algorithm>
#include <climits>
#include <cstring>
#include <limits>
#include <map>
#include <memory>
#include <mutex>
#include <new>
#include <string>
#include <unordered_map>
#include <vector>

namespace
{
    using R=BlueEntityResult;
    struct Item { uint64_t id=0,key=0,bytes=0,age=0;const void* data=nullptr;uint32_t locks=0;bool frame=false,busy=false,resizing=false; };
    constexpr uint64_t AgeMiddle=uint64_t(1)<<63;
    struct Section
    {
        std::string name;BlueResourceLimits limits{};uint32_t options=0,frameDepth=0;
        uint64_t frameCounter=0,requests=0,hits=0;
        BlueResourceNotifyFn notify=nullptr;void* context=nullptr;
        std::map<uint64_t,Item> items;
        std::unordered_map<uint64_t,uint64_t> keys;
    };
    struct Cache
    {
        BlueResourceLimits limits{};uint32_t options=0,callbacks=0;uint64_t clock=0;
        bool draining=false;
        std::map<uint64_t,Section> sections;
    };
    struct Storage
    {
        std::recursive_mutex mutex;uint64_t nextCache=1,nextSection=1,nextItem=1;
        std::map<uint64_t,Cache> caches;
    };
    Storage& Store(){static Storage s;return s;}
    thread_local std::unordered_map<uint64_t,uint32_t> explicitLocks;
    bool Limits(const BlueResourceLimits& v){return v.minBytes<=v.maxBytes && v.minItems<=v.maxItems;}
    bool Valid(const Cache& c)
    {
        for(const auto& pair:c.sections)
        {
            const auto& s=pair.second;if(s.items.size()!=s.keys.size() || !Limits(s.limits))return false;
            for(const auto& p:s.items)
            {
                const auto k=s.keys.find(p.second.key);
                if(k==s.keys.end() || k->second!=p.first || p.first!=p.second.id || (p.second.frame && !s.frameDepth))return false;
            }
        }
        return true;
    }
    template<class F>R Call(F&& f)noexcept
    {
        try
        {
            std::lock_guard<std::recursive_mutex> lock(Store().mutex);
            const R status=f();
            for(const auto& p:Store().caches)
            {
                bool validate=(p.second.options&BLUE_CACHE_VALIDATE)!=0;
                for(const auto& s:p.second.sections)validate=validate || (s.second.options&BLUE_CACHE_VALIDATE);
                if(!p.second.callbacks && validate && !Valid(p.second))return R::InternalError;
            }
            return status;
        }
        catch(const std::bad_alloc&){return R::AllocationFailed;}
        catch(...){return R::InternalError;}
    }
    Cache* C(uint64_t id){auto i=Store().caches.find(id);return i==Store().caches.end()?nullptr:&i->second;}
    Section* S(Cache& c,uint64_t id){auto i=c.sections.find(id);return i==c.sections.end()?nullptr:&i->second;}
    Item* I(Section& s,uint64_t id){auto i=s.items.find(id);return i==s.items.end()?nullptr:&i->second;}
    bool Locked(const Item& i){return i.locks || i.frame || i.busy || i.resizing;}
    BlueResourceInfo Info(uint64_t section,const Item& i)
    {return {sizeof(BlueResourceInfo),i.locks,i.frame?1u:0u,0,section,i.id,i.key,i.bytes,i.age,i.data};}
    BlueResourceStatus Status(const Cache& c,uint64_t section)
    {
        BlueResourceStatus v{};v.size=sizeof(v);v.limits=section?c.sections.at(section).limits:c.limits;
        v.options=section?(c.options|c.sections.at(section).options):c.options;
        for(const auto& p:c.sections)
        {
            if(section && section!=p.first)continue;
            const auto& s=p.second;v.findRequests+=s.requests;v.findHits+=s.hits;
            if(section){v.frameDepth=s.frameDepth;v.frameCounter=s.frameCounter;}
            for(const auto& p:s.items)
            {
                const auto& i=p.second;v.bytes+=i.bytes;++v.items;
                if(Locked(i)){v.lockedBytes+=i.bytes;++v.lockedItems;}
            }
        }
        return v;
    }
    struct CallbackGuard{Cache& c;explicit CallbackGuard(Cache& value):c(value){++c.callbacks;}~CallbackGuard(){--c.callbacks;}};
    bool Notify(Cache& c,Section& s,uint64_t section,Item& item,uint32_t reason)
    {
        if(!s.notify)return true;
        const BlueResourceEvent event{sizeof(BlueResourceEvent),reason,Info(section,item)};
        CallbackGuard guard(c);return s.notify(s.context,&event)!=0;
    }
    R Erase(Cache& c,uint64_t section,uint64_t item,uint32_t reason,bool notify,bool force,bool* removed=nullptr)
    {
        if(removed)*removed=false;
        auto* s=S(c,section);if(!s)return R::InvalidHandle;
        auto* i=I(*s,item);if(!i)return R::InvalidHandle;
        if(i->busy || (!force && Locked(*i)))return R::NotReady;
        // Invalidate cached frame pointers before an owner can destroy their data.
        if(i->frame && force)++s->frameCounter;
        i->busy=true;bool allow=true;
        try {if(notify)allow=Notify(c,*s,section,*i,reason);}
        catch(...)
        {
            // A throwing owner might already have destroyed its resource. Never restore a dangling item.
            s->keys.erase(i->key);s->items.erase(item);throw;
        }
        i->busy=false;
        if(!allow && reason!=BLUE_CACHE_REMOVED)return R::NotReady;
        s->keys.erase(i->key);s->items.erase(item);if(removed)*removed=true;return R::Ok;
    }
    struct Candidate{uint64_t section,item,age,bytes;};
    std::vector<Candidate> Candidates(const Cache& c,uint64_t only)
    {
        std::vector<Candidate> result;
        for(const auto& p:c.sections)
        {
            if(only && p.first!=only)continue;
            for(const auto& e:p.second.items)
                if(!Locked(e.second))result.push_back({p.first,e.first,e.second.age,e.second.bytes});
        }
        std::sort(result.begin(),result.end(),[](const Candidate& a,const Candidate& b){return a.age==b.age?a.item<b.item:a.age<b.age;});
        return result;
    }
    R PurgeInternal(Cache& c,uint64_t only,uint64_t requested,bool respectFloors,uint64_t& freed,uint64_t skip=0)
    {
        freed=0;
        for(const auto& p:Candidates(c,only))
        {
            if(freed>=requested)break;
            if(p.item==skip)continue;
            auto& s=c.sections.at(p.section);const auto state=Status(c,p.section);
            if(respectFloors && (state.items<=s.limits.minItems || state.bytes-p.bytes<s.limits.minBytes))continue;
            bool erased=false;const auto r=Erase(c,p.section,p.item,BLUE_CACHE_AGE,true,false,&erased);
            if(r!=R::Ok && r!=R::NotReady)return r;
            if(erased)freed+=p.bytes;
        }
        return R::Ok;
    }
    R Capacity(Cache& c,uint64_t section,uint64_t bytes,uint64_t items,uint64_t skip=0)
    {
        auto* s=S(c,section);if(!s)return R::InvalidHandle;
        if(bytes>s->limits.maxBytes || items>s->limits.maxItems || bytes>c.limits.maxBytes || items>c.limits.maxItems)return R::NotReady;
        // Sections may evict their own unpinned items to satisfy an incoming allocation.
        for(const auto& p:Candidates(c,section))
        {
            auto status=Status(c,section);
            if(status.bytes<=s->limits.maxBytes-bytes && status.items<=s->limits.maxItems-items)break;
            if(p.item==skip)continue;
            const auto r=Erase(c,section,p.item,BLUE_CACHE_AGE,true,false);
            if(r!=R::Ok && r!=R::NotReady)return r;
        }
        auto own=Status(c,section);
        if(own.bytes>s->limits.maxBytes-bytes || own.items>s->limits.maxItems-items)return R::NotReady;
        // A global steal respects each section's reserved minimum.
        for(const auto& p:Candidates(c,0))
        {
            auto total=Status(c,0);
            if(total.bytes<=c.limits.maxBytes-bytes && total.items<=c.limits.maxItems-items)break;
            if(p.item==skip)continue;
            auto& owner=c.sections.at(p.section);const auto status=Status(c,p.section);
            if(p.section!=section && (status.items<=owner.limits.minItems || status.bytes-p.bytes<owner.limits.minBytes))continue;
            const auto r=Erase(c,p.section,p.item,BLUE_CACHE_AGE,true,false);
            if(r!=R::Ok && r!=R::NotReady)return r;
        }
        auto total=Status(c,0);
        return total.bytes<=c.limits.maxBytes-bytes && total.items<=c.limits.maxItems-items?R::Ok:R::NotReady;
    }
    R __cdecl Create(uint64_t bytes,uint64_t* output)
    {
        if(!output)return R::InvalidArgument;*output=0;
        return Call([&]{if(!Store().nextCache)return R::InternalError;Cache c;c.limits={bytes,UINT64_MAX,0,0};
            const auto id=Store().nextCache;Store().caches.emplace(id,std::move(c));++Store().nextCache;*output=id;return R::Ok;});
    }
    R DrainInternal(Cache& c,bool notify)
    {
        if(c.callbacks)return R::NotReady;c.draining=true;
        for(auto& section:c.sections)
            while(!section.second.items.empty())
            {
                auto r=Erase(c,section.first,section.second.items.begin()->first,BLUE_CACHE_REMOVED,notify,true);
                if(r!=R::Ok)return r;
            }
        return R::Ok;
    }
    R __cdecl Destroy(uint64_t id,uint32_t notify)
    {
        if(notify>1)return R::InvalidArgument;
        return Call([&]{auto* c=C(id);if(!c)return R::InvalidHandle;auto r=DrainInternal(*c,notify!=0);
            if(r==R::Ok)Store().caches.erase(id);return r;});
    }
    R __cdecl Configure(uint64_t id,uint64_t section,const BlueResourceLimits* limits,const uint32_t* options)
    {
        if((!limits && !options) || (limits && !Limits(*limits)) || (options && (*options&~7u)))return R::InvalidArgument;
        return Call([&]{auto* c=C(id);if(!c)return R::InvalidHandle;if(c->callbacks || c->draining)return R::NotReady;
            auto* s=section?S(*c,section):nullptr;if(section && !s)return R::InvalidHandle;
            if(limits){if(s)s->limits=*limits;else c->limits=*limits;}if(options){if(s)s->options=*options;else c->options=*options;}
            // Lowering budgets retains pinned/vetoed resources, but immediately purges eligible overage.
            if(section){const auto r=Capacity(*c,section,0,0);return r==R::NotReady?R::Ok:r;}
            for(const auto& p:Candidates(*c,0))
            {
                const auto total=Status(*c,0);
                if(total.bytes<=c->limits.maxBytes && total.items<=c->limits.maxItems)break;
                const auto own=Status(*c,p.section);const auto& floor=c->sections.at(p.section).limits;
                if(own.items<=floor.minItems || own.bytes-p.bytes<floor.minBytes)continue;
                const auto r=Erase(*c,p.section,p.item,BLUE_CACHE_AGE,true,false);
                if(r!=R::Ok && r!=R::NotReady)return r;
            }
            return R::Ok;});
    }
    R __cdecl AddSection(uint64_t id,const char* name,const BlueResourceLimits* limits,BlueResourceNotifyFn notify,void* context,uint64_t* output)
    {
        if(!name || !*name || !limits || !Limits(*limits) || !output)return R::InvalidArgument;*output=0;
        size_t length=0;while(length<128 && name[length])++length;if(length==128)return R::InvalidArgument;
        return Call([&]{auto* c=C(id);if(!c)return R::InvalidHandle;if(c->callbacks || c->draining)return R::NotReady;
            for(const auto& p:c->sections)if(p.second.name==name)return R::InvalidArgument;
            if(!Store().nextSection)return R::InternalError;Section s;s.name=name;s.limits=*limits;s.notify=notify;s.context=context;
            const auto token=Store().nextSection;c->sections.emplace(token,std::move(s));++Store().nextSection;*output=token;return R::Ok;});
    }
    R __cdecl RemoveSection(uint64_t id,uint64_t section,uint32_t notify)
    {
        if(notify>1)return R::InvalidArgument;
        return Call([&]{auto* c=C(id);if(!c)return R::InvalidHandle;if(c->callbacks)return R::NotReady;
            auto* s=S(*c,section);if(!s)return R::InvalidHandle;
            while(!s->items.empty()){auto r=Erase(*c,section,s->items.begin()->first,BLUE_CACHE_REMOVED,notify!=0,true);if(r!=R::Ok)return r;}
            c->sections.erase(section);return R::Ok;});
    }
    R __cdecl ReadStatus(uint64_t id,uint64_t section,BlueResourceStatus* output)
    {if(!output || output->size!=sizeof(*output))return R::InvalidArgument;return Call([&]{auto* c=C(id);if(!c || (section&&!S(*c,section)))return R::InvalidHandle;*output=Status(*c,section);return R::Ok;});}
    R __cdecl Ensure(uint64_t id,uint64_t section,uint64_t bytes,uint64_t items)
    {return Call([&]{auto* c=C(id);if(!c)return R::InvalidHandle;if(c->callbacks || c->draining)return R::NotReady;return Capacity(*c,section,bytes,items);});}
    R __cdecl Add(uint64_t id,uint64_t section,uint64_t key,const void* data,uint64_t bytes,uint32_t locked,uint64_t* output)
    {
        if(!output || !data || locked>1)return R::InvalidArgument;*output=0;
        return Call([&]{auto* c=C(id);if(!c)return R::InvalidHandle;if(c->callbacks || c->draining)return R::NotReady;
            auto* s=S(*c,section);if(!s)return R::InvalidHandle;if(s->keys.count(key))return R::InvalidArgument;
            if(!Store().nextItem || c->clock==INT64_MAX)return R::InternalError;
            auto r=Capacity(*c,section,bytes,1);if(r!=R::Ok)return r;
            const auto token=Store().nextItem;Item item;item.id=token;item.key=key;item.data=data;item.bytes=bytes;item.age=AgeMiddle+c->clock+1;item.locks=locked;
            s->items.emplace(token,item);
            try{s->keys.emplace(key,token);}catch(...){s->items.erase(token);throw;}
            ++Store().nextItem;++c->clock;*output=token;
            if((s->options|c->options)&BLUE_CACHE_TRACE)
            {try{Notify(*c,*s,section,s->items.at(token),BLUE_CACHE_ACTIVITY);}catch(...){/* Diagnostics cannot invalidate an already committed insertion. */}}
            return R::Ok;});
    }
    R __cdecl Find(uint64_t id,uint64_t section,uint64_t key,uint64_t* output)
    {
        if(!output)return R::InvalidArgument;*output=0;
        return Call([&]{auto* c=C(id);if(!c)return R::InvalidHandle;auto* s=S(*c,section);if(!s)return R::InvalidHandle;
            ++s->requests;if((s->options|c->options)&BLUE_CACHE_ALWAYS_MISS)return R::NotReady;
            auto k=s->keys.find(key);if(k==s->keys.end() || s->items.at(k->second).busy)return R::NotReady;
            ++s->hits;*output=k->second;return R::Ok;});
    }
    R __cdecl Remove(uint64_t id,uint64_t section,uint64_t item,uint32_t notify,BlueResourceInfo* output)
    {
        if(notify>1 || (output&&output->size!=sizeof(*output)))return R::InvalidArgument;
        return Call([&]{auto* c=C(id);if(!c)return R::InvalidHandle;if(c->callbacks)return R::NotReady;
            auto* s=S(*c,section);auto* i=s?I(*s,item):nullptr;if(!i)return R::InvalidHandle;if(Locked(*i))return R::NotReady;
            const auto info=Info(section,*i);auto r=Erase(*c,section,item,BLUE_CACHE_REMOVED,notify!=0,false);
            if(r==R::Ok && output)*output=info;return r;});
    }
    R __cdecl Access(uint64_t id,uint64_t section,uint64_t item,uint32_t mode,BlueResourceInfo* output)
    {
        if(mode>BLUE_CACHE_FRAME_NO_TOUCH || !output || output->size!=sizeof(*output))return R::InvalidArgument;
        return Call([&]{auto* c=C(id);if(!c)return R::InvalidHandle;auto* s=S(*c,section);auto* i=s?I(*s,item):nullptr;
            if(!i)return R::InvalidHandle;if(i->busy)return R::NotReady;
            if(mode && ((s->options|c->options)&BLUE_CACHE_ALWAYS_MISS))return R::NotReady;
            const bool touch=mode && mode!=BLUE_CACHE_GET_NO_TOUCH && mode!=BLUE_CACHE_FRAME_NO_TOUCH;
            if((mode==BLUE_CACHE_LOCK && i->locks==UINT32_MAX) || (touch && c->clock==INT64_MAX))return R::InternalError;
            if(touch)i->age=AgeMiddle+(++c->clock);
            if(mode==BLUE_CACHE_LOCK)++i->locks;
            if((mode==BLUE_CACHE_FRAME || mode==BLUE_CACHE_FRAME_NO_TOUCH) && s->frameDepth)i->frame=true;
            *output=Info(section,*i);return R::Ok;});
    }
    R __cdecl Release(uint64_t id,uint64_t section,uint64_t item,uint32_t all,uint32_t* output)
    {
        if(all>1 || !output)return R::InvalidArgument;
        return Call([&]{auto* c=C(id);if(!c)return R::InvalidHandle;auto* s=S(*c,section);auto* i=s?I(*s,item):nullptr;
            if(!i)return R::InvalidHandle;if(i->busy)return R::NotReady;
            if(!all && !i->locks)return R::InvalidArgument;
            const auto old=i->locks;
            if(old && (all || old==1) && c->clock==INT64_MAX)return R::InternalError;
            if(all)i->locks=0;else --i->locks;
            if(old && !i->locks)i->age=AgeMiddle+(++c->clock);
            *output=all?old:i->locks;return R::Ok;});
    }
    R __cdecl Touch(uint64_t id,uint64_t section,uint64_t item,uint32_t oldest)
    {
        if(oldest>1)return R::InvalidArgument;
        return Call([&]{auto* c=C(id);if(!c)return R::InvalidHandle;auto* s=S(*c,section);auto* i=s?I(*s,item):nullptr;
            if(!i)return R::InvalidHandle;if(i->busy)return R::NotReady;
            if(c->clock==INT64_MAX)return R::InternalError;
            const auto stamp=++c->clock;i->age=oldest?AgeMiddle-stamp:AgeMiddle+stamp;return R::Ok;});
    }
    R __cdecl Resize(uint64_t id,uint64_t section,uint64_t item,uint64_t bytes)
    {
        return Call([&]{auto* c=C(id);if(!c)return R::InvalidHandle;if(c->callbacks || c->draining)return R::NotReady;
            auto* s=S(*c,section);auto* i=s?I(*s,item):nullptr;if(!i)return R::InvalidHandle;if(i->busy)return R::NotReady;
            if(bytes<=i->bytes){i->bytes=bytes;return R::Ok;}
            i->resizing=true;struct Pin{Item& item;~Pin(){item.resizing=false;}}guard{*i};
            auto r=Capacity(*c,section,bytes-i->bytes,0,item);if(r==R::Ok)i->bytes=bytes;return r;});
    }
    R __cdecl Frame(uint64_t id,uint64_t section,uint32_t action,BlueResourceStatus* output)
    {
        if(action>1 || !output || output->size!=sizeof(*output))return R::InvalidArgument;
        return Call([&]{auto* c=C(id);if(!c)return R::InvalidHandle;auto* s=S(*c,section);if(!s)return R::InvalidHandle;
            if(c->callbacks)return R::NotReady;
            if(!action){if(s->frameDepth==INT_MAX)return R::NotReady;++s->frameDepth;}
            else
            {
                if(!s->frameDepth)return R::InvalidArgument;
                if(!--s->frameDepth){for(auto& p:s->items)p.second.frame=false;++s->frameCounter;}
            }
            *output=Status(*c,section);return R::Ok;});
    }
    R __cdecl Flush(uint64_t id,uint64_t section,uint32_t unlockedOnly,uint32_t notify,uint64_t* output)
    {
        if(unlockedOnly>1 || notify>1 || !output)return R::InvalidArgument;*output=0;
        return Call([&]{auto* c=C(id);if(!c || (section&&!S(*c,section)))return R::InvalidHandle;if(c->callbacks)return R::NotReady;
            std::vector<Candidate> targets;
            for(const auto& p:c->sections)if(!section || p.first==section)
                for(const auto& e:p.second.items)targets.push_back({p.first,e.first,e.second.age,e.second.bytes});
            for(const auto& p:targets)
            {
                bool removed=false;auto r=Erase(*c,p.section,p.item,BLUE_CACHE_FLUSH,notify!=0,!unlockedOnly,&removed);
                if(r!=R::Ok && r!=R::NotReady)return r;if(removed)*output+=p.bytes;
            }
            return R::Ok;});
    }
    R __cdecl Purge(uint64_t id,uint64_t section,uint64_t bytes,uint64_t* output)
    {
        if(!output)return R::InvalidArgument;*output=0;
        return Call([&]{auto* c=C(id);if(!c || (section&&!S(*c,section)))return R::InvalidHandle;
            if(c->callbacks)return R::NotReady;return PurgeInternal(*c,section,bytes,true,*output);});
    }
    R __cdecl Visit(uint64_t id,uint64_t section,uint32_t oldest,BlueResourceVisitFn visitor,void* context)
    {
        if(!visitor || oldest>1)return R::InvalidArgument;
        return Call([&]{auto* c=C(id);if(!c || (section&&!S(*c,section)))return R::InvalidHandle;
            std::vector<BlueResourceInfo> items;for(const auto& p:c->sections)if(!section || p.first==section)
                for(const auto& e:p.second.items)if(!e.second.busy)items.push_back(Info(p.first,e.second));
            if(oldest)std::sort(items.begin(),items.end(),[](const auto& a,const auto& b){return a.age==b.age?a.item<b.item:a.age<b.age;});
            CallbackGuard guard(*c);for(const auto& i:items)visitor(context,&i);return R::Ok;});
    }
    R __cdecl Mutex(uint64_t id,uint32_t enter)
    {
        if(enter>1)return R::InvalidArgument;
        if(!enter)
        {
            auto i=explicitLocks.find(id);if(i==explicitLocks.end() || !i->second)return R::WrongThread;
            if(!--i->second)explicitLocks.erase(i);Store().mutex.unlock();return R::Ok;
        }
        Store().mutex.lock();
        try
        {
            if(!C(id)){Store().mutex.unlock();return R::InvalidHandle;}
            auto& depth=explicitLocks[id];if(depth==UINT32_MAX){Store().mutex.unlock();return R::NotReady;}
            ++depth;return R::Ok;
        }
        catch(...){Store().mutex.unlock();return R::AllocationFailed;}
    }
    R __cdecl Drain(uint64_t id){return Call([&]{auto* c=C(id);return c?DrainInternal(*c,true):R::InvalidHandle;});}
    const BlueResourceCacheAPI api{sizeof(BlueResourceCacheAPI),1,&Create,&Destroy,&Configure,&AddSection,&RemoveSection,
        &ReadStatus,&Ensure,&Add,&Find,&Remove,&Access,&Release,&Touch,&Resize,&Frame,&Flush,&Purge,&Visit,&Mutex,&Drain};
}
BLUE_WORLD_SERVICE_EXPORT const BlueResourceCacheAPI* __cdecl BlueEngine_GetResourceCacheAPI(uint32_t version,uint32_t size)
{return version==api.version && size==api.size?&api:nullptr;}
// Normal Bridge shutdown already called owner notifications while its game DLLs were loaded.
void BlueResetResourceCaches(){std::lock_guard<std::recursive_mutex> lock(Store().mutex);Store().caches.clear();}
