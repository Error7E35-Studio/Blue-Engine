// Copyright (c) 2026 Error7E35 Studio (Blue Engine contributions).
// See the repository LICENSE.txt for Blue Engine licensing terms.

#pragma once
#include "eiface.h"
#include "PlayerState.h"
#include "iservernetworkable.h"
#include "SourceEdictStore.h"
#include "SourceServerVisibility.h"
#include "SourceGameHostBinding.h"
#include "../../Blue Engine Core/Engine/BlueTransmitAPI.h"
#include <map>
#include <memory>
#include <stdexcept>
#include <vector>

namespace BlueSource
{
    // SDK callback frames are ABI shadows only. Engine owns persistent selections/ACKs.
    class ServerTransmission final
    {
    public:
        bool Bind(HMODULE server,EdictStore& edicts)
        {
            if(m_context || !server || !edicts.Data())return false;
            auto factory=reinterpret_cast<CreateInterfaceFn>(GetProcAddress(server,"CreateInterface"));if(!factory)return false;
            auto* clients=static_cast<IServerGameClients*>(factory(INTERFACEVERSION_SERVERGAMECLIENTS,nullptr));
            auto* entities=static_cast<IServerGameEnts*>(factory(INTERFACEVERSION_SERVERGAMEENTS,nullptr));
            if(!clients || !entities)return false;uint64_t context=0;
            if(API().Create(BlueBridge_GetGameHost(),edicts.Capacity(),&context)!=BlueEntityResult::Ok)return false;
            m_context=context;m_edicts=&edicts;m_clients=clients;m_entities=entities;m_thread=BlueTier0Binding::Get().ThreadId();
            SyncEntities();return true;
        }
        void Unbind()
        {
            if(!m_context)return;Owner();Need(API().Destroy(m_context),"Destroy transmit context");m_context=0;
            m_edicts=nullptr;m_clients=nullptr;m_entities=nullptr;m_acks.clear();m_inCheck=false;m_capture=false;
        }
        void ResetLevel(){if(!m_context)return;Owner();Need(API().Reset(m_context),"Reset level transmit views");m_acks.clear();}
        void SyncEntities()
        {
            Owner();std::vector<BlueTransmitEntity> image;image.reserve(m_edicts->Capacity());
            for(int n=0;n<m_edicts->Capacity();++n)image.push_back(Record(n));
            Need(API().Update(m_context,image.data(),uint32_t(image.size())),"Update actual edict transmission policies");
        }
        void FlagsChanged(int slot)
        {
            Owner();if(!m_edicts->At(slot))throw std::runtime_error("NotifyEdictFlagsChange: invalid edict slot.");
            const auto record=Record(slot);Need(API().SetEntity(m_context,&record),"Publish changed edict flags");
        }
        void EntityChanged(int slot){if(m_context)FlagsChanged(slot);}
        void ResetOrigins(){if(m_capture)m_current.m_AreasNetworked=0;}
        void AddArea(int area)
        {
            if(!m_capture || area<0)return;
            for(int n=0;n<m_current.m_AreasNetworked;++n)if(m_current.m_Areas[n]==area)return;
            if(m_current.m_AreasNetworked>=MAX_WORLD_AREAS)throw std::runtime_error("Visibility origins exceed SDK networked-area capacity.");
            m_current.m_Areas[m_current.m_AreasNetworked++]=area;
        }
        void SelectFrame(ServerVisibility& visibility,uint64_t frame)
        {
            Owner();SyncEntities();
            uint32_t needed=0;Need(API().Candidates(m_context,nullptr,0,&needed),"Count transmit candidates");
            std::vector<uint32_t> native(needed);Need(API().Candidates(m_context,native.data(),needed,&needed),"Read transmit candidates");
            std::vector<unsigned short> indices;indices.reserve(native.size());
            for(auto n:native){if(n>65535)throw std::runtime_error("Edict index exceeds SDK CheckTransmit ABI.");indices.push_back(static_cast<unsigned short>(n));}
            const int pvsBytes=(visibility.ClusterCount()+7)/8;
            if(pvsBytes>int(sizeof(m_current.m_PVS)) || visibility.AreaCount()>MAX_MAP_AREAS)
                throw std::runtime_error("Map visibility exceeds SDK CCheckTransmitInfo capacity.");
            for(int slot=0;slot<m_edicts->MaxClients();++slot)
            {
                BlueHostClientInfo peer{};if(!Player(slot,peer))continue;
                auto* player=m_edicts->At(slot+1);m_current={};m_currentBits.ClearAll();m_alwaysBits.ClearAll();
                m_current.m_pClientEnt=player;m_current.m_pTransmitEdict=&m_currentBits;
                m_current.m_pTransmitAlways=peer.flags&(BLUE_HOST_CLIENT_RELAY|BLUE_HOST_CLIENT_REPLAY)?&m_alwaysBits:nullptr;
                m_current.m_nPVSSize=pvsBytes;
                m_current.m_nMapAreas=visibility.AreaCount();
                visibility.CopyFloodNumbers(m_current.m_AreaFloodNums,sizeof(m_current.m_AreaFloodNums));
                edict_t* view=player;
                if(peer.viewEntity)for(int n=0;n<m_edicts->Capacity();++n)
                    if(m_edicts->BlueHandleOf(m_edicts->At(n))==peer.viewEntity){view=m_edicts->At(n);break;}
                m_capture=true;
                try{m_clients->ClientSetupVisibility(view,player,m_current.m_PVS,pvsBytes);m_capture=false;}
                catch(...){m_capture=false;throw;}
                if(!m_current.m_AreasNetworked){Vector ear;Ear(player,ear);m_capture=true;AddArea(visibility.AreaForPoint(ear));m_capture=false;}
                m_previous={};m_previousBits.ClearAll();m_previous.m_pClientEnt=player;m_previous.m_pTransmitEdict=&m_previousBits;
                m_hasPrevious=Read(peer.client,0,m_previous,m_previousBits);
                m_checkPlayer=player;m_inCheck=true;
                try{m_entities->CheckTransmit(&m_current,indices.data(),int(indices.size()));m_inCheck=false;}
                catch(...){m_inCheck=false;throw;}
                for(int n=0;n<m_edicts->Capacity();++n)
                {
                    auto* entity=m_edicts->At(n);
                    if(entity->IsFree() || !entity->GetUnknown() || !entity->m_pNetworkable)m_currentBits.Clear(n);
                }
                // Record the actual game DLL result, not an all-visible approximation.
                BlueTransmitView output{};output.size=sizeof(output);output.frame=frame;
                output.entities=reinterpret_cast<const uint8_t*>(m_currentBits.Base());output.entityBytes=(m_edicts->Capacity()+7)/8;
                output.pvs=m_current.m_PVS;output.pvsBytes=m_current.m_nPVSSize;
                output.areas=reinterpret_cast<const uint32_t*>(m_current.m_Areas);output.areaCount=m_current.m_AreasNetworked;
                output.floods=m_current.m_AreaFloodNums;output.floodBytes=m_current.m_nMapAreas;
                const auto selected=API().Select(m_context,peer.client,&output);
                if(selected!=BlueEntityResult::InvalidHandle)Need(selected,"Store actual CheckTransmit result");
            }
        }
        const CCheckTransmitInfo* Previous(edict_t* player)
        {return BlueTier0Binding::Get().ThreadId()==m_thread && m_inCheck && m_hasPrevious && player==m_checkPlayer?&m_previous:nullptr;}
        const CBitVec<MAX_EDICTS>* Acknowledged(int slot)
        {
            if(!m_context)return nullptr;Owner();BlueHostClientInfo peer{};if(!Player(slot,peer))return nullptr;
            auto& value=m_acks[slot];if(!value || value->client!=peer.client){value=std::make_unique<AckShadow>();value->client=peer.client;}
            value->bits.ClearAll();CCheckTransmitInfo unused{};
            return Read(peer.client,1,unused,value->bits)?&value->bits:nullptr;
        }
        uint64_t BeginDelivery(int slot,uint64_t previousFrame=UINT64_MAX,uint64_t *preparedFrame=nullptr)
        {
            Owner();BlueHostClientInfo peer{};if(!Player(slot,peer))return 0;
            CCheckTransmitInfo info{};CBitVec<MAX_EDICTS> bits;bits.ClearAll();uint64_t frame=0;
            if(!Read(peer.client,0,info,bits,&frame))return 0;
            if(preparedFrame)*preparedFrame=frame;
            if(frame==previousFrame)return 0;
            uint64_t ticket=0;Need(API().Sent(m_context,peer.client,frame,&ticket),"Record actual local snapshot delivery");return ticket;
        }
        void FinishDelivery(int slot,uint64_t ticket)
        {
            if(!ticket)return;Owner();BlueHostClientInfo peer{};
            if(!Player(slot,peer))throw std::runtime_error("Snapshot recipient disconnected before acknowledgement");
            Need(API().Acknowledge(m_context,peer.client,ticket),"Acknowledge actual local snapshot delivery");
        }
        void Multicast(ServerVisibility& visibility,bool pas,const Vector& origin,CBitVec<ABSOLUTE_PLAYER_LIMIT>& bits)
        {
            Owner();bits.ClearAll();
            for(int slot=0;slot<m_edicts->MaxClients();++slot)
            {
                BlueHostClientInfo peer{};if(!Player(slot,peer))continue;
                Vector ear;Ear(m_edicts->At(slot+1),ear);
                if(visibility.Reachable(origin,ear,pas))bits.Set(slot);
            }
        }
        bool ListenerPose(int slot, BlueHostClientInfo& peer, Vector& ear, QAngle& angles)
        {
            if (!m_context) return false;
            Owner();
            if (!Player(slot, peer) || !(peer.flags & BLUE_HOST_CLIENT_LOCAL) || !Acknowledged(slot)) return false;
            auto* player = m_edicts->At(slot + 1);
            auto* state = m_clients->GetPlayerState(player);
            if (!state) return false;
            Ear(player, ear);
            angles = state->v_angle;
            return std::isfinite(angles.x) && std::isfinite(angles.y) && std::isfinite(angles.z);
        }
    private:
        struct AckShadow{uint64_t client=0;CBitVec<MAX_EDICTS> bits;};
        static const BlueTransmitAPI& API()
        {
            const auto& a=BlueWorldServiceBinding::Acquire<BlueTransmitAPI>("BlueEngine_GetTransmitAPI",1);
            if(!a.Create || !a.Destroy || !a.Update || !a.SetEntity || !a.Candidates || !a.Select || !a.Read || !a.Sent || !a.Acknowledge || !a.Reset)
                BlueTier0Binding::Fail("Incomplete Engine transmit-state API.");return a;
        }
        static void Need(BlueEntityResult r,const char* name)
        {if(r!=BlueEntityResult::Ok)throw std::runtime_error(std::string(name)+": Engine status="+std::to_string(uint32_t(r)));}
        void Owner()const
        {if(!m_context || !m_edicts || BlueTier0Binding::Get().ThreadId()!=m_thread)throw std::runtime_error("Transmission context is unbound or called on the wrong thread.");}
        BlueTransmitEntity Record(int slot)
        {
            auto* e=m_edicts->At(slot);BlueTransmitEntity value{};value.slot=slot;
            if(!e || e->IsFree())return value;value.entity=m_edicts->BlueHandleOf(e);value.serial=uint32_t(e->m_NetworkSerialNumber);
            if(!e->GetUnknown() || !e->m_pNetworkable){value.policy=BLUE_TRANSMIT_NEVER;return value;}
            if(e->m_fStateFlags&FL_EDICT_ALWAYS)value.policy|=BLUE_TRANSMIT_ALWAYS;
            if(e->m_fStateFlags&FL_EDICT_DONTSEND)value.policy|=BLUE_TRANSMIT_NEVER;
            if(e->m_fStateFlags&FL_EDICT_PVSCHECK)value.policy|=BLUE_TRANSMIT_VISIBILITY;return value;
        }
        bool Player(int slot,BlueHostClientInfo& peer)
        {
            if(slot<0 || slot>=m_edicts->MaxClients())return false;
            peer={};peer.size=sizeof(peer);auto r=BlueGameHostBinding::Get().ReadClient(BlueBridge_GetGameHost(),slot,&peer);
            if(r==BlueEntityResult::NotReady)return false;Need(r,"Read actual client for transmission");
            auto* player=m_edicts->At(slot+1);return !(peer.flags&BLUE_HOST_CLIENT_FAKE) && player && !player->IsFree() && player->GetUnknown();
        }
        void Ear(edict_t* player,Vector& output)
        {output.Init(NAN,NAN,NAN);m_clients->ClientEarPosition(player,&output);if(!std::isfinite(output.x)||!std::isfinite(output.y)||!std::isfinite(output.z))throw std::runtime_error("ClientEarPosition returned a non-finite position.");}
        bool Read(uint64_t client,uint32_t acknowledged,CCheckTransmitInfo& info,CBitVec<MAX_EDICTS>& bits,uint64_t* frame=nullptr)
        {
            BlueTransmitBuffers b{};b.size=sizeof(b);b.entities=reinterpret_cast<uint8_t*>(bits.Base());b.entityCapacity=bits.GetNumDWords()*4;
            b.pvs=info.m_PVS;b.pvsCapacity=sizeof(info.m_PVS);b.areas=reinterpret_cast<uint32_t*>(info.m_Areas);b.areaCapacity=MAX_WORLD_AREAS;
            b.floods=info.m_AreaFloodNums;b.floodCapacity=sizeof(info.m_AreaFloodNums);
            const auto r=API().Read(m_context,client,acknowledged,&b);
            if(r==BlueEntityResult::NotReady || r==BlueEntityResult::InvalidHandle)return false;
            Need(r,"Read prior/acknowledged transmit view");if(frame)*frame=b.frame;info.m_nPVSSize=b.pvsBytes;info.m_AreasNetworked=b.areaCount;info.m_nMapAreas=b.floodBytes;return true;
        }
        uint64_t m_context=0;uint32_t m_thread=0;EdictStore* m_edicts=nullptr;
        IServerGameClients* m_clients=nullptr;IServerGameEnts* m_entities=nullptr;
        bool m_capture=false,m_inCheck=false,m_hasPrevious=false;edict_t* m_checkPlayer=nullptr;
        CCheckTransmitInfo m_current{},m_previous{};CBitVec<MAX_EDICTS> m_currentBits,m_previousBits,m_alwaysBits;
        std::map<int,std::unique_ptr<AckShadow>> m_acks;
    };
}
