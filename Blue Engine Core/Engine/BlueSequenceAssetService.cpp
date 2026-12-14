// Copyright (c) 2026 Error7E35 Studio
// See the repository LICENSE.txt for Blue Engine licensing terms.

#include "BlueSequenceAssetAPI.h"
#include "BlueWorldServicesInternal.h"
#include <cstring>
#include <limits>
#include <memory>
#include <mutex>
#include <string>
#include <unordered_map>
#include <vector>
#include <algorithm>

namespace
{
    using R=BlueEntityResult;
    struct Invalid{};void Need(bool ok){if(!ok)throw Invalid{};}
    struct Record{BlueSequenceInfo info{};std::vector<uint8_t> payload;std::vector<uint32_t> strings;};
    struct Catalog
    {
        std::vector<std::string>strings;
        std::vector<std::unique_ptr<Record>> records;
        std::unordered_map<uint64_t,uint32_t> keys;
        uint64_t bytes=0;
    };
    struct Registry{std::mutex mutex;uint64_t next=1;std::unordered_map<uint64_t,std::unique_ptr<Catalog>> catalogs;};
    Registry& Store(){static Registry r;return r;}
    Catalog* Find(uint64_t h){auto i=Store().catalogs.find(h);return i==Store().catalogs.end()?nullptr:i->second.get();}
    template<class F>R Call(F&& f)
    {
        try{std::lock_guard<std::mutex> lock(Store().mutex);return f();}
        catch(const Invalid&){return R::InvalidArgument;}
        catch(const std::bad_alloc&){return R::AllocationFailed;}
        catch(...){return R::InternalError;}
    }
    std::unique_ptr<Record> Build(const Catalog& c,const BlueSequenceRecord& input,uint32_t index)
    {
        Need(input.size==sizeof(input) && input.payloadBytes && input.payload && input.decodedBytes &&
            input.payloadBytes<=64u*1024*1024 && input.decodedBytes<=64u*1024*1024 &&
            input.stringCount<=65536 && (!input.stringCount || input.strings));
        Need(c.bytes+input.payloadBytes+uint64_t(input.stringCount)*4<=1024ull*1024*1024);
        auto r=std::make_unique<Record>();r->payload.assign(input.payload,input.payload+input.payloadBytes);
        if(input.stringCount)r->strings.assign(input.strings,input.strings+input.stringCount);
        for(auto string:r->strings)Need(string<c.strings.size());
        r->info={sizeof(BlueSequenceInfo),index,input.key,input.milliseconds,input.userTag,
            input.decodedBytes,input.payloadBytes,input.stringCount};return r;
    }
    void Append(Catalog& c,const BlueSequenceRecord& input,BlueSequenceInfo* output)
    {
        Need(c.records.size()<1000000);auto r=Build(c,input,uint32_t(c.records.size()));
        c.records.reserve(c.records.size()+1);
        const auto inserted=c.keys.emplace(input.key,r->info.index);Need(inserted.second);
        const auto info=r->info;c.records.push_back(std::move(r));
        c.bytes+=input.payloadBytes+uint64_t(input.stringCount)*4;if(output)*output=info;
    }
    R __cdecl Create(const BlueSequenceDefinition* input,uint64_t* output)
    {
        if(!input || !output)return R::InvalidArgument;*output=0;
        return Call([&]{Need(input->size==sizeof(*input) && input->stringCount<=1000000 &&
            input->recordCount<=1000000 && (!input->stringCount || input->strings) && (!input->recordCount || input->records));
            auto pending=std::make_unique<Catalog>();pending->strings.reserve(input->stringCount);
            for(uint32_t i=0;i<input->stringCount;++i)
            {
                const char* p=input->strings[i];Need(p);size_t length=0;while(length<=16384 && p[length])++length;
                Need(length<=16384);pending->bytes+=length+1;Need(pending->bytes<=1024ull*1024*1024);
                pending->strings.emplace_back(p,length);
            }
            pending->records.reserve(input->recordCount);pending->keys.reserve(input->recordCount);
            for(uint32_t i=0;i<input->recordCount;++i)Append(*pending,input->records[i],nullptr);
            Need(Store().next!=(std::numeric_limits<uint64_t>::max)());const auto id=Store().next;
            Store().catalogs.emplace(id,std::move(pending));++Store().next;*output=id;return R::Ok;});
    }
    R __cdecl Destroy(uint64_t h){return Call([&]{return Store().catalogs.erase(h)?R::Ok:R::InvalidHandle;});}
    R __cdecl Lookup(uint64_t h,uint64_t key,BlueSequenceInfo* output)
    {
        if(!output || output->size!=sizeof(*output))return R::InvalidArgument;
        return Call([&]{auto* c=Find(h);if(!c)return R::InvalidHandle;auto i=c->keys.find(key);
            if(i==c->keys.end())return R::NotReady;*output=c->records[i->second]->info;return R::Ok;});
    }
    R __cdecl Info(uint64_t h,uint32_t index,BlueSequenceInfo* output)
    {
        if(!output || output->size!=sizeof(*output))return R::InvalidArgument;
        return Call([&]{auto* c=Find(h);if(!c)return R::InvalidHandle;if(index>=c->records.size())return R::InvalidArgument;
            *output=c->records[index]->info;return R::Ok;});
    }
    template<class T,class M>R Read(uint64_t h,uint32_t index,T* out,uint32_t cap,uint32_t* count,M member)
    {
        if(!count || (cap && !out))return R::InvalidArgument;*count=0;
        return Call([&]{auto* c=Find(h);if(!c)return R::InvalidHandle;if(index>=c->records.size())return R::InvalidArgument;
            const auto& v=c->records[index].get()->*member;*count=uint32_t(v.size());
            if(!out && !cap)return R::Ok;if(cap<v.size())return R::BufferTooSmall;
            if(!v.empty())std::copy(v.begin(),v.end(),out);return R::Ok;});
    }
    R __cdecl Payload(uint64_t h,uint32_t i,uint8_t* out,uint32_t cap,uint32_t* n){return Read(h,i,out,cap,n,&Record::payload);}
    R __cdecl Dependencies(uint64_t h,uint32_t i,uint32_t* out,uint32_t cap,uint32_t* n){return Read(h,i,out,cap,n,&Record::strings);}
    R __cdecl String(uint64_t h,uint32_t index,char* out,uint32_t cap,uint32_t* count)
    {
        if(!count || (cap && !out))return R::InvalidArgument;*count=0;
        return Call([&]{auto* c=Find(h);if(!c)return R::InvalidHandle;if(index>=c->strings.size())return R::InvalidArgument;
            const auto& s=c->strings[index];*count=uint32_t(s.size()+1);
            if(!out && !cap)return R::Ok;if(cap<*count)return R::BufferTooSmall;
            std::memcpy(out,s.c_str(),*count);return R::Ok;});
    }
    R __cdecl Add(uint64_t h,const BlueSequenceRecord* input,BlueSequenceInfo* output)
    {
        if(!input || !output || output->size!=sizeof(*output))return R::InvalidArgument;
        return Call([&]{auto* c=Find(h);if(!c)return R::InvalidHandle;Need(input->size==sizeof(*input));
            auto i=c->keys.find(input->key);if(i!=c->keys.end()){*output=c->records[i->second]->info;return R::Ok;}
            Append(*c,*input,output);return R::Ok;});
    }
    const BlueSequenceAssetAPI api{sizeof(BlueSequenceAssetAPI),1,&Create,&Destroy,&Lookup,&Info,&Payload,&Dependencies,&String,&Add};
}
BLUE_WORLD_SERVICE_EXPORT const BlueSequenceAssetAPI* __cdecl BlueEngine_GetSequenceAssetAPI(uint32_t version,uint32_t size)
{return version==api.version && size==api.size?&api:nullptr;}
void BlueResetSequenceCatalogs(){std::lock_guard<std::mutex> lock(Store().mutex);Store().catalogs.clear();}
