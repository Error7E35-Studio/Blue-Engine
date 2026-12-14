// Copyright (c) 2026 Error7E35 Studio
// See the repository LICENSE.txt for Blue Engine licensing terms.

#include "BlueResourceQueueAPI.h"
#include "BlueWorldServicesInternal.h"
#include <algorithm>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstring>
#include <map>
#include <memory>
#include <mutex>
#include <new>
#include <string>
#include <thread>
#include <vector>
namespace
{
    using R=BlueEntityResult;constexpr uint64_t Limit=256ull*1024*1024;
    struct Invalid{};
    std::string Text(const char* input,bool path)
    {
        if(!input)throw Invalid{};size_t n=0;while(n<=1023&&input[n])++n;if(!n||n>1023)throw Invalid{};
        std::string key(input,n);
        for(char& c:key){if(static_cast<unsigned char>(c)<32||c==':'||c=='"')throw Invalid{};if(c=='\\')c='/';if(c>='A'&&c<='Z')c=c-'A'+'a';}
        if(path){size_t start=0;while(start<=key.size()){const auto end=key.find('/',start);const auto part=key.substr(start,end==std::string::npos?end:end-start);if(part.empty()||part=="."||part=="..")throw Invalid{};if(end==std::string::npos)break;start=end+1;}}
        return key;
    }
    struct Budget{std::atomic<uint64_t> bytes{0};};
    struct Blob
    {
        std::shared_ptr<Budget> budget;uint64_t charged=0;std::vector<uint8_t> bytes;
        ~Blob(){if(charged)budget->bytes.fetch_sub(charged);}
    };
    struct Job
    {
        uint64_t id=0,offset=0,limit=0;uint32_t priority=0,flags=0,state=0;bool cancelled=false;
        std::string name,tag;R result=R::NotReady;std::shared_ptr<Blob> data;
        // state: 0 queued, 1 reading, 2 ready, 3 borrowed for dispatch, 4 retained/delivered.
    };
    struct Context
    {
        std::thread::id owner=std::this_thread::get_id();std::mutex mutex;std::condition_variable wake,done;
        BlueResourceReader reader{};bool stop=false,batch=false,loading=false,same=false,dynamic=false;
        uint64_t next=1,submitted=0,completed=0,failed=0,lastRevision=0,currentRevision=0;
        std::string lastScope,currentScope;
        std::shared_ptr<Budget> budget=std::make_shared<Budget>();
        std::map<uint64_t,std::shared_ptr<Job>> jobs;std::map<std::pair<std::string,std::string>,uint64_t> cache;
        std::vector<std::thread> workers;
        bool Idle(uint32_t priority)const
        {for(const auto& p:jobs)if(p.second->priority>=priority&&p.second->state<2)return false;return true;}
        bool Delivered(uint32_t priority)const
        {for(const auto& p:jobs)if(p.second->priority>=priority&&p.second->state<4)return false;return true;}
        std::shared_ptr<Job> Pick()
        {
            std::shared_ptr<Job> best;
            if(batch)return best;
            for(auto& p:jobs)if(p.second->state==0&&(!best||p.second->priority>best->priority))best=p.second;
            return best;
        }
        void Run()noexcept
        {
            for(;;)
            {
                std::shared_ptr<Job> job;
                {std::unique_lock<std::mutex> lock(mutex);wake.wait(lock,[&]{return stop||bool(Pick());});if(stop)return;job=Pick();job->state=1;}
                R result=R::InternalError;std::shared_ptr<Blob> blob;
                try
                {
                    BlueResourceView view{};
                    struct Release{BlueResourceReader& reader;BlueResourceView& view;~Release(){if(view.lease||view.data)try{reader.Release(reader.user,&view);}catch(...){}}}release{reader,view};
                    result=reader.Read(reader.user,job->name.c_str(),job->tag.c_str(),&view);
                    if(result==R::Ok)
                    {
                        if((!view.data&&view.bytes)||job->offset>view.bytes)result=R::InvalidArgument;
                        else
                        {
                            uint64_t count=view.bytes-job->offset;if(job->limit)count=(std::min)(count,job->limit);
                            if(count>Limit)result=R::AllocationFailed;
                            else
                            {
                                blob=std::make_shared<Blob>();blob->budget=budget;
                                uint64_t current=budget->bytes.load();
                                while(current<=Limit-count&&!budget->bytes.compare_exchange_weak(current,current+count)){}
                                if(current>Limit-count){blob.reset();result=R::AllocationFailed;}
                                else{blob->charged=count;if(count)blob->bytes.assign(view.data+job->offset,view.data+job->offset+count);}
                            }
                        }
                    }
                }
                catch(const std::bad_alloc&){result=R::AllocationFailed;blob.reset();}catch(...){result=R::InternalError;blob.reset();}
                {std::lock_guard<std::mutex> lock(mutex);if(job->cancelled){result=R::NotReady;blob.reset();}
                    job->result=result;job->data=result==R::Ok?std::move(blob):nullptr;job->state=2;++completed;if(result!=R::Ok)++failed;done.notify_all();}
            }
        }
        void Start()
        {try{for(int n=0;n<2;++n)workers.emplace_back([this]{Run();});}catch(...){Close();throw;}}
        void Close()
        {{std::lock_guard<std::mutex> lock(mutex);stop=true;wake.notify_all();}for(auto& worker:workers)if(worker.joinable())worker.join();workers.clear();}
        ~Context(){Close();}
    };
    struct StoreType{std::mutex mutex;uint64_t next=1;std::map<uint64_t,std::shared_ptr<Context>> contexts;};
    StoreType& Store(){static StoreType s;return s;}
    std::shared_ptr<Context> Get(uint64_t id)
    {std::lock_guard<std::mutex> lock(Store().mutex);auto i=Store().contexts.find(id);return i==Store().contexts.end()?nullptr:i->second;}
    template<class F>R Call(uint64_t id,F&& f)noexcept
    {
        try{auto c=Get(id);if(!c)return R::InvalidHandle;if(c->owner!=std::this_thread::get_id())return R::NotReady;
            std::lock_guard<std::mutex> lock(c->mutex);return f(*c);}
        catch(const Invalid&){return R::InvalidArgument;}catch(const std::bad_alloc&){return R::AllocationFailed;}catch(...){return R::InternalError;}
    }
    R __cdecl Create(const BlueResourceReader* reader,uint64_t* output)
    {
        if(!reader||reader->size!=sizeof(*reader)||!reader->Read||!reader->Release||!output)return R::InvalidArgument;*output=0;
        try{auto c=std::make_shared<Context>();c->reader=*reader;c->Start();std::lock_guard<std::mutex> lock(Store().mutex);if(!Store().next)return R::InternalError;
            const auto id=Store().next;Store().contexts.emplace(id,std::move(c));++Store().next;*output=id;return R::Ok;}
        catch(const std::bad_alloc&){return R::AllocationFailed;}catch(...){return R::InternalError;}
    }
    R __cdecl Destroy(uint64_t id)
    {
        auto c=Get(id);if(!c)return R::InvalidHandle;if(c->owner!=std::this_thread::get_id())return R::NotReady;
        c->Close();std::lock_guard<std::mutex> lock(Store().mutex);Store().contexts.erase(id);return R::Ok;
    }
    R __cdecl Submit(uint64_t id,const BlueResourceRequest* r,uint64_t* output)
    {
        if(!r||r->size!=sizeof(*r)||r->priority>2||r->flags&~BLUE_RESOURCE_RETAIN||!output)return R::InvalidArgument;*output=0;
        return Call(id,[&](Context& c){if(c.stop||c.jobs.size()>=65536||!c.next)return R::NotReady;
            auto job=std::make_shared<Job>();job->name=Text(r->name,true);job->tag=r->pathTag&&*r->pathTag?Text(r->pathTag,false):std::string{};
            job->id=c.next;job->offset=r->offset;job->limit=r->limit;job->priority=r->priority;job->flags=r->flags;
            c.jobs.emplace(job->id,job);++c.next;++c.submitted;*output=job->id;c.wake.notify_one();return R::Ok;});
    }
    R __cdecl Wait(uint64_t id,uint32_t priority,int32_t milliseconds)
    {
        if(priority>2||milliseconds<-1)return R::InvalidArgument;
        auto c=Get(id);if(!c)return R::InvalidHandle;if(c->owner!=std::this_thread::get_id())return R::NotReady;
        std::unique_lock<std::mutex> lock(c->mutex);if(c->batch&&!c->Idle(priority))return R::NotReady;
        if(milliseconds<0)c->done.wait(lock,[&]{return c->Idle(priority);});
        else if(!c->done.wait_for(lock,std::chrono::milliseconds(milliseconds),[&]{return c->Idle(priority);}))return R::NotReady;
        return R::Ok;
    }
    R __cdecl Take(uint64_t id,uint32_t priority,BlueResourceCompletion* output)
    {
        if(priority>2||!output||output->size!=sizeof(*output))return R::InvalidArgument;
        return Call(id,[&](Context& c){std::shared_ptr<Job> best;for(auto& p:c.jobs)if(p.second->state==2&&p.second->priority>=priority&&(!best||p.second->priority>best->priority))best=p.second;
            if(!best)return R::NotReady;best->state=3;*output={sizeof(*output),best->priority,best->id,best->result,best->cancelled?1u:0u,best->data?best->data->bytes.size():0};return R::Ok;});
    }
    R __cdecl Read(uint64_t id,uint64_t token,uint8_t* output,uint64_t capacity,uint64_t* bytes)
    {
        if(!bytes||(!output&&capacity))return R::InvalidArgument;
        return Call(id,[&](Context& c){auto i=c.jobs.find(token);if(i==c.jobs.end())return R::InvalidHandle;auto& j=*i->second;if(j.state<2)return R::NotReady;
            *bytes=j.data?j.data->bytes.size():0;if(j.result!=R::Ok)return j.result;if(capacity<*bytes)return R::BufferTooSmall;
            if(*bytes)std::memcpy(output,j.data->bytes.data(),size_t(*bytes));return R::Ok;});
    }
    R __cdecl Complete(uint64_t id,uint64_t token)
    {
        return Call(id,[&](Context& c){auto i=c.jobs.find(token);if(i==c.jobs.end())return R::InvalidHandle;auto& j=*i->second;if(j.state!=3)return R::NotReady;
            if((j.flags&BLUE_RESOURCE_RETAIN)&&j.result==R::Ok){const auto key=std::make_pair(j.name,j.tag);auto old=c.cache.find(key);const uint64_t oldToken=old==c.cache.end()?0:old->second;c.cache[key]=token;
                if(oldToken&&oldToken!=token)c.jobs.erase(oldToken);j.state=4;}else c.jobs.erase(i);return R::Ok;});
    }
    R __cdecl Find(uint64_t id,const char* name,const char* tag,uint64_t* output)
    {
        if(!output)return R::InvalidArgument;*output=0;
        return Call(id,[&](Context& c){auto key=std::make_pair(Text(name,true),tag&&*tag?Text(tag,false):std::string{});auto i=c.cache.find(key);
            if(i==c.cache.end())return R::NotReady;*output=i->second;return R::Ok;});
    }
    R __cdecl Replay(uint64_t id,uint64_t token,uint64_t* output)
    {
        if(!output)return R::InvalidArgument;*output=0;
        return Call(id,[&](Context& c){auto i=c.jobs.find(token);if(i==c.jobs.end())return R::InvalidHandle;if(i->second->state!=4)return R::NotReady;
            if(c.jobs.size()>=65536||!c.next)return R::NotReady;auto job=std::make_shared<Job>(*i->second);job->id=c.next;job->flags=0;job->state=2;
            c.jobs.emplace(job->id,job);++c.next;++c.submitted;++c.completed;*output=job->id;return R::Ok;});
    }
    R __cdecl Cancel(uint64_t id)
    {
        return Call(id,[&](Context& c){c.batch=false;for(auto& p:c.jobs)if(p.second->state<2){p.second->cancelled=true;if(p.second->state==0){p.second->state=2;p.second->result=R::NotReady;++c.completed;++c.failed;}}
            c.wake.notify_all();c.done.notify_all();return R::Ok;});
    }
    R __cdecl Purge(uint64_t id)
    {return Call(id,[&](Context& c){if(!c.Delivered(0))return R::NotReady;c.cache.clear();c.jobs.clear();return R::Ok;});}
    R __cdecl Status(uint64_t id,BlueResourceQueueStatus* out)
    {
        if(!out||out->size!=sizeof(*out))return R::InvalidArgument;
        return Call(id,[&](Context& c){BlueResourceQueueStatus s{};s.size=sizeof(s);s.loading=c.loading;s.batching=c.batch;s.sameScope=c.same;s.dynamic=c.dynamic;
            s.submitted=c.submitted;s.completed=c.completed;s.failed=c.failed;s.residentBytes=c.budget->bytes.load();
            for(auto& p:c.jobs){if(p.second->state==0)++s.queued;else if(p.second->state==1)++s.running;else if(p.second->state<4)++s.ready;else ++s.retained;}*out=s;return R::Ok;});
    }
    R __cdecl BeginScope(uint64_t id,const char* label,uint64_t revision,uint32_t optimize)
    {
        if(optimize>1)return R::InvalidArgument;
        return Call(id,[&](Context& c){if(c.loading||c.dynamic||!c.Delivered(0))return R::NotReady;auto name=Text(label,true);
            c.same=c.lastScope==name&&c.lastRevision==revision;if(!optimize||!c.same){c.cache.clear();c.jobs.clear();}
            c.currentScope=name;c.currentRevision=revision;c.loading=true;c.batch=true;return R::Ok;});
    }
    R __cdecl EndScope(uint64_t id,uint32_t abort)
    {
        if(abort>1)return R::InvalidArgument;
        return Call(id,[&](Context& c){if(!c.loading||!c.Delivered(abort?0:1))return R::NotReady;
            if(abort){c.cache.clear();c.jobs.clear();c.lastScope.clear();c.lastRevision=0;}else{c.lastScope=c.currentScope;c.lastRevision=c.currentRevision;}
            c.loading=false;c.batch=false;return R::Ok;});
    }
    R __cdecl Batch(uint64_t id,uint32_t enabled)
    {if(enabled>1)return R::InvalidArgument;return Call(id,[&](Context& c){c.batch=enabled!=0;c.wake.notify_all();return R::Ok;});}
    R __cdecl Dynamic(uint64_t id,uint32_t enabled)
    {if(enabled>1)return R::InvalidArgument;return Call(id,[&](Context& c){if(c.loading||(enabled==0&&!c.Delivered(0)))return R::NotReady;c.dynamic=enabled!=0;return R::Ok;});}
    const BlueResourceQueueAPI api{sizeof(BlueResourceQueueAPI),1,&Create,&Destroy,&Submit,&Wait,&Take,&Read,&Complete,&Find,&Replay,&Cancel,&Purge,&Status,&BeginScope,&EndScope,&Batch,&Dynamic};
}
BLUE_WORLD_SERVICE_EXPORT const BlueResourceQueueAPI* __cdecl BlueEngine_GetResourceQueueAPI(uint32_t v,uint32_t s)
{return v==api.version&&s==api.size?&api:nullptr;}
void BlueResetResourceQueues()
{
    std::map<uint64_t,std::shared_ptr<Context>> queues;
    {std::lock_guard<std::mutex> lock(Store().mutex);queues.swap(Store().contexts);}
    for(auto& p:queues)p.second->Close();
}
