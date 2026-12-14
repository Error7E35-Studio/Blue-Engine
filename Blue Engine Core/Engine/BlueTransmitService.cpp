// Copyright (c) 2026 Error7E35 Studio
// See the repository LICENSE.txt for Blue Engine licensing terms.

#include "BlueTransmitAPI.h"
#include "BlueWorldServicesInternal.h"
#include <algorithm>
#include <cstring>
#include <map>
#include <memory>
#include <mutex>
#include <new>
#include <set>
#include <vector>
extern "C" const BlueGameHostAPI* __cdecl BlueEngine_GetGameHostAPI(uint32_t,uint32_t);
extern "C" const BlueEntityAPI* __cdecl BlueEngine_GetEntityAPI(uint32_t,uint32_t);
namespace
{
    using R=BlueEntityResult;
    struct View
    {
        uint64_t frame=0;std::vector<uint8_t> bits,pvs,floods;std::vector<uint32_t> areas;
        std::vector<BlueTransmitEntity> identities;
    };
    struct Peer
    {
        std::shared_ptr<const View> selected,acknowledged;
        uint64_t lastAck=0;std::map<uint64_t,std::shared_ptr<const View>> sent;
    };
    struct Context
    {
        BlueGameHost host=0;uint64_t nextTicket=1;
        std::vector<BlueTransmitEntity> entities;
        std::map<uint64_t,Peer> peers;
    };
    struct Storage{std::mutex mutex;uint64_t next=1;std::map<uint64_t,Context> contexts;};
    Storage& Store(){static Storage s;return s;}
    const BlueGameHostAPI& Hosts(){return *BlueEngine_GetGameHostAPI(1,sizeof(BlueGameHostAPI));}
    template<class F>R Call(F&& f)noexcept
    {try{std::lock_guard<std::mutex> lock(Store().mutex);return f();}catch(const std::bad_alloc&){return R::AllocationFailed;}catch(...){return R::InternalError;}}
    Context* Get(uint64_t id){auto i=Store().contexts.find(id);return i==Store().contexts.end()?nullptr:&i->second;}
    R HostAlive(const Context& c)
    {BlueGameHostInfo i{};i.size=sizeof(i);return Hosts().ReadHost(c.host,&i);}
    R Client(const Context& c,uint64_t peer)
    {
        BlueGameHostInfo info{};info.size=sizeof(info);auto r=Hosts().ReadHost(c.host,&info);if(r!=R::Ok)return r;
        for(uint32_t n=0;n<info.maxClients;++n)
        {
            BlueHostClientInfo p{};p.size=sizeof(p);r=Hosts().ReadClient(c.host,n,&p);
            if(r==R::NotReady)continue;if(r!=R::Ok)return r;
            if(p.client==peer)return p.flags&BLUE_HOST_CLIENT_FAKE?R::NotReady:R::Ok;
        }
        return R::InvalidHandle;
    }
    void Prune(Context& c)
    {for(auto i=c.peers.begin();i!=c.peers.end();)if(Client(c,i->first)!=R::Ok)i=c.peers.erase(i);else ++i;}
    uint64_t Charge(const View& v)
    {return v.bits.size()+v.pvs.size()+v.floods.size()+v.areas.size()*4+v.identities.size()*sizeof(BlueTransmitEntity);}
    uint64_t Used(const Context& c,uint64_t replacing=0)
    {
        uint64_t bytes=0;std::set<const View*> unique;
        for(const auto& p:c.peers)
        {
            if(p.first!=replacing && p.second.selected)unique.insert(p.second.selected.get());
            if(p.second.acknowledged)unique.insert(p.second.acknowledged.get());
            for(const auto& s:p.second.sent)unique.insert(s.second.get());
        }
        for(auto p:unique)bytes+=Charge(*p);return bytes;
    }
    R __cdecl Create(uint64_t host,uint32_t slots,uint64_t* output)
    {
        if(!output || !slots || slots>65536)return R::InvalidArgument;*output=0;
        return Call([&]{Context c;c.host=host;auto r=HostAlive(c);if(r!=R::Ok)return r;
            c.entities.resize(slots);for(uint32_t n=0;n<slots;++n)c.entities[n].slot=n;
            if(!Store().next)return R::InternalError;auto id=Store().next;Store().contexts.emplace(id,std::move(c));++Store().next;*output=id;return R::Ok;});
    }
    R __cdecl Destroy(uint64_t id){return Call([&]{return Store().contexts.erase(id)?R::Ok:R::InvalidHandle;});}
    R __cdecl Update(uint64_t id,const BlueTransmitEntity* input,uint32_t count)
    {
        if(count && !input)return R::InvalidArgument;
        return Call([&]{auto* c=Get(id);if(!c)return R::InvalidHandle;auto r=HostAlive(*c);if(r!=R::Ok)return r;
            if(count!=c->entities.size())return R::InvalidArgument;
            std::vector<BlueTransmitEntity> pending(count);std::vector<bool> seen(count,false);
            const auto* api=BlueEngine_GetEntityAPI(1,sizeof(BlueEntityAPI));
            for(uint32_t n=0;n<count;++n)
            {
                const auto& e=input[n];if(e.slot>=count || seen[e.slot] || e.policy&~7u || e.reserved || (!e.entity && e.policy))return R::InvalidArgument;
                if(e.entity){uint32_t alive=0;r=api->IsAlive(e.entity,&alive);if(r!=R::Ok)return r;if(!alive)return R::InvalidHandle;}
                pending[e.slot]=e;seen[e.slot]=true;
            }
            c->entities.swap(pending);Prune(*c);return R::Ok;});
    }
    R __cdecl Candidates(uint64_t id,uint32_t* output,uint32_t capacity,uint32_t* count)
    {
        if(!count || (capacity && !output))return R::InvalidArgument;
        return Call([&]{auto* c=Get(id);if(!c)return R::InvalidHandle;auto r=HostAlive(*c);if(r!=R::Ok)return r;uint32_t needed=0;
            for(const auto& e:c->entities)if(e.entity && !(e.policy&BLUE_TRANSMIT_NEVER))++needed;
            *count=needed;if(!output && !capacity)return R::Ok;if(capacity<needed)return R::BufferTooSmall;
            uint32_t n=0;for(const auto& e:c->entities)if(e.entity && !(e.policy&BLUE_TRANSMIT_NEVER))output[n++]=e.slot;return R::Ok;});
    }
    R __cdecl SetEntity(uint64_t id,const BlueTransmitEntity* e)
    {
        if(!e || (e->policy&~7u) || e->reserved || (!e->entity && e->policy))return R::InvalidArgument;
        return Call([&]{auto* c=Get(id);if(!c)return R::InvalidHandle;auto r=HostAlive(*c);if(r!=R::Ok)return r;
            if(e->slot>=c->entities.size())return R::InvalidArgument;
            if(e->entity){uint32_t alive=0;r=BlueEngine_GetEntityAPI(1,sizeof(BlueEntityAPI))->IsAlive(e->entity,&alive);if(r!=R::Ok)return r;if(!alive)return R::InvalidHandle;}
            c->entities[e->slot]=*e;return R::Ok;});
    }
    R __cdecl Select(uint64_t id,uint64_t peer,const BlueTransmitView* input)
    {
        if(!input || input->size!=sizeof(*input) || (input->entityBytes && !input->entities) ||
            (input->pvsBytes && !input->pvs) || (input->areaCount && !input->areas) || (input->floodBytes && !input->floods) ||
            input->pvsBytes>1024*1024 || input->areaCount>4096 || input->floodBytes>65536)return R::InvalidArgument;
        return Call([&]{auto* c=Get(id);if(!c)return R::InvalidHandle;auto r=Client(*c,peer);if(r!=R::Ok)return r;
            if(input->entityBytes!=(c->entities.size()+7)/8)return R::InvalidArgument;
            auto old=c->peers.find(peer);if(old!=c->peers.end() && old->second.selected && input->frame<=old->second.selected->frame)return R::InvalidArgument;
            auto v=std::make_shared<View>();v->frame=input->frame;v->bits.assign(input->entities,input->entities+input->entityBytes);
            for(size_t n=0;n<c->entities.size();++n)if((v->bits[n/8]&(1u<<(n%8))) && !c->entities[n].entity)return R::InvalidArgument;
            if(c->entities.size()%8)v->bits.back()&=uint8_t((1u<<(c->entities.size()%8))-1);
            if(input->pvsBytes)v->pvs.assign(input->pvs,input->pvs+input->pvsBytes);
            if(input->areaCount)v->areas.assign(input->areas,input->areas+input->areaCount);
            if(input->floodBytes)v->floods.assign(input->floods,input->floods+input->floodBytes);
            v->identities=c->entities;Prune(*c);
            if(Used(*c,peer)+Charge(*v)>16ull*1024*1024)return R::NotReady;
            c->peers[peer].selected=std::move(v);return R::Ok;});
    }
    R __cdecl Read(uint64_t id,uint64_t peer,uint32_t acknowledged,BlueTransmitBuffers* output)
    {
        if(acknowledged>1 || !output || output->size!=sizeof(*output) || (output->entityCapacity&&!output->entities) ||
            (output->pvsCapacity&&!output->pvs) || (output->areaCapacity&&!output->areas) || (output->floodCapacity&&!output->floods))return R::InvalidArgument;
        return Call([&]{auto* c=Get(id);if(!c)return R::InvalidHandle;auto r=Client(*c,peer);if(r!=R::Ok)return r;
            auto p=c->peers.find(peer);if(p==c->peers.end())return R::NotReady;
            const auto& value=acknowledged?p->second.acknowledged:p->second.selected;if(!value)return R::NotReady;
            const auto& v=*value;output->frame=v.frame;output->entityBytes=uint32_t(v.bits.size());output->pvsBytes=uint32_t(v.pvs.size());
            output->areaCount=uint32_t(v.areas.size());output->floodBytes=uint32_t(v.floods.size());
            if(output->entityCapacity<v.bits.size() || output->pvsCapacity<v.pvs.size() || output->areaCapacity<v.areas.size() || output->floodCapacity<v.floods.size())return R::BufferTooSmall;
            auto bits=v.bits;
            for(size_t n=0;n<c->entities.size();++n)
                if(!c->entities[n].entity || c->entities[n].entity!=v.identities[n].entity || c->entities[n].serial!=v.identities[n].serial)
                    bits[n/8]&=uint8_t(~(1u<<(n%8)));
            if(!bits.empty())std::memcpy(output->entities,bits.data(),bits.size());
            if(!v.pvs.empty())std::memcpy(output->pvs,v.pvs.data(),v.pvs.size());
            if(!v.areas.empty())std::memcpy(output->areas,v.areas.data(),v.areas.size()*4);
            if(!v.floods.empty())std::memcpy(output->floods,v.floods.data(),v.floods.size());return R::Ok;});
    }
    R __cdecl Sent(uint64_t id,uint64_t peer,uint64_t frame,uint64_t* output)
    {
        if(!output)return R::InvalidArgument;*output=0;
        return Call([&]{auto* c=Get(id);if(!c)return R::InvalidHandle;auto r=Client(*c,peer);if(r!=R::Ok)return r;
            auto i=c->peers.find(peer);if(i==c->peers.end() || !i->second.selected || i->second.selected->frame!=frame)return R::NotReady;
            if(i->second.sent.size()>=8 || !c->nextTicket)return R::NotReady;
            auto ticket=c->nextTicket;i->second.sent.emplace(ticket,i->second.selected);++c->nextTicket;*output=ticket;return R::Ok;});
    }
    R __cdecl Ack(uint64_t id,uint64_t peer,uint64_t ticket)
    {
        return Call([&]{auto* c=Get(id);if(!c)return R::InvalidHandle;auto r=Client(*c,peer);if(r!=R::Ok)return r;
            auto i=c->peers.find(peer);if(i==c->peers.end())return R::NotReady;auto& p=i->second;
            auto s=p.sent.find(ticket);if(ticket<=p.lastAck || s==p.sent.end())return R::InvalidArgument;
            p.acknowledged=s->second;p.lastAck=ticket;p.sent.erase(p.sent.begin(),p.sent.upper_bound(ticket));return R::Ok;});
    }
    R __cdecl Reset(uint64_t id){return Call([&]{auto* c=Get(id);if(!c)return R::InvalidHandle;c->peers.clear();return R::Ok;});}
    const BlueTransmitAPI api{sizeof(BlueTransmitAPI),1,&Create,&Destroy,&Update,&SetEntity,&Candidates,&Select,&Read,&Sent,&Ack,&Reset};
}
BLUE_WORLD_SERVICE_EXPORT const BlueTransmitAPI* __cdecl BlueEngine_GetTransmitAPI(uint32_t v,uint32_t s)
{return v==api.version && s==api.size?&api:nullptr;}
void BlueResetTransmitContexts(){std::lock_guard<std::mutex> lock(Store().mutex);Store().contexts.clear();}
