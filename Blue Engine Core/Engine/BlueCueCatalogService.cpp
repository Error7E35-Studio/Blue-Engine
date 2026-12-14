// Copyright (c) 2026 Error7E35 Studio
// See the repository LICENSE.txt for Blue Engine licensing terms.

#include "BlueCueCatalogAPI.h"
#include "BlueWorldServicesInternal.h"
#include <algorithm>
#include <cstring>
#include <limits>
#include <memory>
#include <mutex>
#include <random>
#include <stdexcept>
#include <string>
#include <unordered_map>
#include <vector>

namespace
{
    using R = BlueEntityResult;
    struct Invalid {};
    void Need(bool valid) { if (!valid) throw Invalid{}; }
    std::string Text(const char* p, size_t maximum, bool empty=false)
    {
        Need(p != nullptr);
        size_t n=0; while(n<=maximum && p[n]) ++n;
        Need(n<=maximum && (empty || n));
        return std::string(p,n);
    }
    std::string Key(const char* p, size_t maximum=255, bool empty=false)
    {
        auto s=Text(p,maximum,empty);
        for(auto& c:s)
        {
            const auto u=static_cast<unsigned char>(c);
            Need(u>=33 && u<=126);
            if(c>='A' && c<='Z') c=static_cast<char>(c-'A'+'a');
        }
        return s;
    }
    struct Record { std::string name, payload; uint32_t order=0; };
    struct Group
    {
        std::string name;
        std::vector<uint32_t> members,bag;
        size_t cursor=0;
    };
    struct Catalog
    {
        std::vector<Record> records;
        std::vector<Group> groups;
        std::unordered_map<std::string,uint32_t> sources,byName,byGroup;
        std::mt19937_64 rng;
    };
    struct Registry
    {
        std::mutex mutex;
        uint64_t next=1;
        std::unordered_map<uint64_t,std::unique_ptr<Catalog>> catalogs;
    };
    Registry& Store() { static Registry value; return value; }
    Catalog* Find(uint64_t h)
    { auto i=Store().catalogs.find(h); return i==Store().catalogs.end()?nullptr:i->second.get(); }
    template<class F> R Call(F&& f)
    {
        try { std::lock_guard<std::mutex> lock(Store().mutex); return f(); }
        catch(const Invalid&) { return R::InvalidArgument; }
        catch(const std::bad_alloc&) { return R::AllocationFailed; }
        catch(...) { return R::InternalError; }
    }
    R __cdecl Create(uint64_t seed,uint64_t* output)
    {
        if(!output) return R::InvalidArgument;
        *output=0;
        return Call([&] {
            Need(Store().next != (std::numeric_limits<uint64_t>::max)());
            auto pending=std::make_unique<Catalog>();
            if(!seed) { std::random_device random; seed=(uint64_t(random())<<32)^random(); }
            pending->rng.seed(seed);
            const auto id=Store().next;
            Store().catalogs.emplace(id,std::move(pending));
            ++Store().next; *output=id; return R::Ok;
        });
    }
    R __cdecl Destroy(uint64_t h)
    { return Call([&] { return Store().catalogs.erase(h)?R::Ok:R::InvalidHandle; }); }
    R __cdecl Import(uint64_t h,const char* source,const BlueCueDefinition* records,
        uint32_t count,uint32_t* output)
    {
        if(!output || (count && !records)) return R::InvalidArgument;
        *output=0;
        return Call([&] {
            auto* catalog=Find(h); if(!catalog) return R::InvalidHandle;
            const auto sourceKey=Key(source,1023);
            auto existing=catalog->sources.find(sourceKey);
            if(existing!=catalog->sources.end()) { *output=existing->second; return R::Ok; }
            Need(count && count<=65536 && catalog->records.size()+count<=65536 && catalog->sources.size()<4096);
            // 复制后提交，任何分配/校验失败都不暴露半个文件。
            // Stage the complete catalog before publishing a batch.
            Catalog pending=*catalog;
            std::vector<uint32_t> changedGroups;
            for(uint32_t i=0;i<count;++i)
            {
                Need(records[i].size==sizeof(BlueCueDefinition));
                const auto key=Key(records[i].name);
                const auto groupKey=Key(records[i].group,255,true);
                Need(pending.byName.find(key)==pending.byName.end());
                const auto index=static_cast<uint32_t>(pending.records.size());
                pending.records.push_back({Text(records[i].name,255),Text(records[i].payload,8192,true),records[i].order});
                pending.byName.emplace(key,index);
                if(groupKey.empty()) continue;
                auto group=pending.byGroup.find(groupKey);
                uint32_t gi=0;
                if(group==pending.byGroup.end())
                {
                    gi=static_cast<uint32_t>(pending.groups.size());
                    pending.groups.push_back({Text(records[i].group,255)});
                    pending.byGroup.emplace(groupKey,gi);
                }
                else gi=group->second;
                pending.groups[gi].members.push_back(index);
                changedGroups.push_back(gi);
            }
            std::sort(changedGroups.begin(),changedGroups.end());
            changedGroups.erase(std::unique(changedGroups.begin(),changedGroups.end()),changedGroups.end());
            for(auto gi:changedGroups)
            {
                auto& g=pending.groups[gi];
                std::stable_sort(g.members.begin(),g.members.end(),[&](uint32_t a,uint32_t b) {
                    return pending.records[a].order<pending.records[b].order;
                });
                g.bag.clear();g.cursor=0;
            }
            const auto sourceId=static_cast<uint32_t>(pending.sources.size()+1);
            pending.sources.emplace(sourceKey,sourceId);
            // unique_ptr swap 为不抛异常的提交点。
            // Swap the staged object at a nonthrowing commit point.
            auto committed=std::make_unique<Catalog>(std::move(pending));
            Store().catalogs.at(h).swap(committed);
            *output=sourceId;return R::Ok;
        });
    }
    R Lookup(uint64_t h,const char* name,uint32_t* output,bool group)
    {
        if(!output) return R::InvalidArgument;
        *output=UINT32_MAX;
        return Call([&] {
            auto* c=Find(h);if(!c) return R::InvalidHandle;
            const auto key=Key(name);
            const auto& names=group?c->byGroup:c->byName;
            auto i=names.find(key);if(i==names.end()) return R::NotReady;
            *output=i->second;return R::Ok;
        });
    }
    R __cdecl FindRecord(uint64_t h,const char* p,uint32_t* out) { return Lookup(h,p,out,false); }
    R __cdecl FindGroup(uint64_t h,const char* p,uint32_t* out) { return Lookup(h,p,out,true); }
    R Read(uint64_t h,uint32_t index,char* out,uint32_t cap,uint32_t* count,int kind)
    {
        if(!count || (cap && !out)) return R::InvalidArgument;
        *count=0;
        return Call([&] {
            auto* c=Find(h);if(!c) return R::InvalidHandle;
            if(kind==1 ? index>=c->groups.size():index>=c->records.size()) return R::InvalidArgument;
            const auto& value=kind==1?c->groups[index].name:(kind==2?c->records[index].payload:c->records[index].name);
            *count=static_cast<uint32_t>(value.size()+1);
            if(!cap && !out) return R::Ok;
            if(cap<*count) return R::BufferTooSmall;
            std::memcpy(out,value.c_str(),*count);return R::Ok;
        });
    }
    R __cdecl RecordName(uint64_t h,uint32_t i,char* o,uint32_t n,uint32_t* c) { return Read(h,i,o,n,c,0); }
    R __cdecl GroupName(uint64_t h,uint32_t i,char* o,uint32_t n,uint32_t* c) { return Read(h,i,o,n,c,1); }
    R __cdecl Payload(uint64_t h,uint32_t i,char* o,uint32_t n,uint32_t* c) { return Read(h,i,o,n,c,2); }
    R __cdecl Select(uint64_t h,uint32_t index,uint32_t mode,uint32_t cursor,uint32_t reset,
        uint32_t capacity,BlueCueSelection* output)
    {
        if(!output || output->size!=sizeof(*output) || mode>1 || reset>1) return R::InvalidArgument;
        return Call([&] {
            auto* c=Find(h);if(!c) return R::InvalidHandle;
            if(index>=c->groups.size()) return R::InvalidArgument;
            auto& g=c->groups[index];
            Need(!g.members.empty());
            auto rng=c->rng;
            std::vector<uint32_t> bag;
            const bool shuffle=mode==0 && g.cursor>=g.bag.size();
            uint32_t ordinal=0;
            if(mode==0)
            {
                if(shuffle)
                {
                    bag.resize(g.members.size());
                    for(uint32_t i=0;i<bag.size();++i) bag[i]=i;
                    std::shuffle(bag.begin(),bag.end(),rng);
                    ordinal=bag[0];
                }
                else ordinal=g.bag[g.cursor];
            }
            else ordinal=cursor>=g.members.size()?(reset?0u:static_cast<uint32_t>(g.members.size()-1)):cursor;
            const auto ri=g.members[ordinal];const auto& record=c->records[ri];
            if(capacity<record.name.size()+1) return R::BufferTooSmall;
            BlueCueSelection result{};result.size=sizeof(result);
            result.recordIndex=ri;result.ordinal=ordinal;result.nextOrdinal=ordinal+1;
            std::memcpy(result.name,record.name.c_str(),record.name.size()+1);
            if(mode==0)
            {
                if(shuffle) { g.bag.swap(bag);g.cursor=0;c->rng=rng; }
                ++g.cursor;
            }
            *output=result;return R::Ok;
        });
    }
    const BlueCueCatalogAPI api{sizeof(BlueCueCatalogAPI),1,&Create,&Destroy,&Import,&FindRecord,
        &FindGroup,&RecordName,&GroupName,&Payload,&Select};
}
BLUE_WORLD_SERVICE_EXPORT const BlueCueCatalogAPI* __cdecl BlueEngine_GetCueCatalogAPI(uint32_t version,uint32_t size)
{ return version==api.version && size==api.size?&api:nullptr; }
void BlueResetCueCatalogs()
{ std::lock_guard<std::mutex> lock(Store().mutex);Store().catalogs.clear(); }
