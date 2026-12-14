// Copyright (c) 2026 Error7E35 Studio
// See the repository LICENSE.txt for Blue Engine licensing terms.

#include "BlueCaptionAPI.h"
#include "BlueWorldServicesInternal.h"
#include <cmath>
#include <cstring>
#include <limits>
#include <memory>
#include <mutex>
#include <string>
#include <unordered_map>
#include <vector>

namespace
{
    using R=BlueEntityResult;struct Invalid{};
    void Need(bool ok){if(!ok)throw Invalid{};}
    std::string Text(const char* p,size_t max,bool empty=true)
    {
        Need(p);size_t n=0;while(n<=max && p[n])++n;Need(n<=max && (empty || n));return std::string(p,n);
    }
    std::string Key(const char* p)
    {
        auto text=Text(p,255,false);for(char& c:text)
        {Need(uint8_t(c)>=33 && uint8_t(c)<=126);if(c>='A' && c<='Z')c=char(c-'A'+'a');}return text;
    }
    void Style(const BlueCaptionStyle& s)
    {
        Need(s.size==sizeof(s) && uint32_t(s.effect)<=2 && s.roundedBackdrop<=1);
        Need(std::isfinite(s.x) && std::isfinite(s.y) && s.x>=-1 && s.x<=1 && s.y>=-1 && s.y<=1);
        for(float v:{s.fadeIn,s.fadeOut,s.hold,s.highlightDelay})Need(std::isfinite(v) && v>=0 && v<=86400);
        Need(std::isfinite(s.backdropScale) && s.backdropScale>=0 && s.backdropScale<=100);
    }
    struct Caption{std::string name,text,font,clear;BlueCaptionStyle style;};
    struct Catalog{std::vector<Caption> captions;std::unordered_map<std::string,uint32_t>names;};
    struct Registry{std::mutex mutex;uint64_t next=1;std::unordered_map<uint64_t,std::unique_ptr<Catalog>>catalogs;};
    Registry& Store(){static Registry value;return value;}
    Catalog* Find(uint64_t h){auto i=Store().catalogs.find(h);return i==Store().catalogs.end()?nullptr:i->second.get();}
    template<class F>R Call(F&& f)
    {
        try{std::lock_guard<std::mutex> lock(Store().mutex);return f();}
        catch(const Invalid&){return R::InvalidArgument;}
        catch(const std::bad_alloc&){return R::AllocationFailed;}
        catch(...){return R::InternalError;}
    }
    R __cdecl Create(const BlueCaptionDefinition* input,uint32_t count,uint64_t* output)
    {
        if(!output || (count && !input))return R::InvalidArgument;*output=0;
        return Call([&]{Need(count<=65536);auto c=std::make_unique<Catalog>();c->captions.reserve(count);uint64_t bytes=0;
            for(uint32_t i=0;i<count;++i)
            {
                const auto& d=input[i];Need(d.size==sizeof(d));Style(d.style);const auto key=Key(d.name);
                Need(c->names.find(key)==c->names.end());
                Caption pending{Text(d.name,255,false),Text(d.text,65535),Text(d.font,255),Text(d.clearName,255),d.style};
                if(!pending.clear.empty())Key(pending.clear.c_str());
                bytes+=pending.name.size()+pending.text.size()+pending.font.size()+pending.clear.size();Need(bytes<=64u*1024*1024);
                c->names.emplace(key,i);c->captions.push_back(std::move(pending));
            }
            Need(Store().next!=(std::numeric_limits<uint64_t>::max)());const auto id=Store().next;
            Store().catalogs.emplace(id,std::move(c));++Store().next;*output=id;return R::Ok;});
    }
    R __cdecl Destroy(uint64_t h){return Call([&]{return Store().catalogs.erase(h)?R::Ok:R::InvalidHandle;});}
    R __cdecl Lookup(uint64_t h,const char* name,uint32_t* output)
    {
        if(!output)return R::InvalidArgument;*output=UINT32_MAX;
        return Call([&]{auto* c=Find(h);if(!c)return R::InvalidHandle;auto i=c->names.find(Key(name));
            if(i==c->names.end())return R::NotReady;*output=i->second;return R::Ok;});
    }
    R __cdecl GetStyle(uint64_t h,uint32_t index,BlueCaptionStyle* output)
    {
        if(!output || output->size!=sizeof(*output))return R::InvalidArgument;
        return Call([&]{auto* c=Find(h);if(!c)return R::InvalidHandle;if(index>=c->captions.size())return R::InvalidArgument;
            *output=c->captions[index].style;return R::Ok;});
    }
    R __cdecl Read(uint64_t h,uint32_t index,BlueCaptionField field,char* out,uint32_t capacity,uint32_t* count)
    {
        if(!count || (capacity && !out) || uint32_t(field)>3)return R::InvalidArgument;*count=0;
        return Call([&]{auto* c=Find(h);if(!c)return R::InvalidHandle;if(index>=c->captions.size())return R::InvalidArgument;
            const auto& d=c->captions[index];const auto& text=field==BlueCaptionField::Name?d.name:
                field==BlueCaptionField::Text?d.text:field==BlueCaptionField::Font?d.font:d.clear;
            *count=uint32_t(text.size()+1);if(!out && !capacity)return R::Ok;if(capacity<*count)return R::BufferTooSmall;
            std::memcpy(out,text.c_str(),*count);return R::Ok;});
    }
    const BlueCaptionAPI api{sizeof(BlueCaptionAPI),1,&Create,&Destroy,&Lookup,&GetStyle,&Read};
}
BLUE_WORLD_SERVICE_EXPORT const BlueCaptionAPI* __cdecl BlueEngine_GetCaptionAPI(uint32_t v,uint32_t s)
{return v==api.version && s==api.size?&api:nullptr;}
void BlueResetCaptionCatalogs(){std::lock_guard<std::mutex> lock(Store().mutex);Store().catalogs.clear();}
