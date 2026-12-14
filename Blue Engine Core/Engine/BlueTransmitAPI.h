// Copyright (c) 2026 Error7E35 Studio
// See the repository LICENSE.txt for Blue Engine licensing terms.

#pragma once
#include "BlueGameHostAPI.h"
using BlueTransmitContext=uint64_t;
enum:uint32_t{BLUE_TRANSMIT_ALWAYS=1,BLUE_TRANSMIT_NEVER=2,BLUE_TRANSMIT_VISIBILITY=4};
struct BlueTransmitEntity{uint32_t slot,serial,policy,reserved;BlueEntityHandle entity;};
struct BlueTransmitView
{
    uint32_t size;uint64_t frame;
    const uint8_t* entities;uint32_t entityBytes;
    const uint8_t* pvs;uint32_t pvsBytes;
    const uint32_t* areas;uint32_t areaCount;
    const uint8_t* floods;uint32_t floodBytes;
};
struct BlueTransmitBuffers
{
    uint32_t size;uint64_t frame;
    uint8_t* entities;uint32_t entityCapacity,entityBytes;
    uint8_t* pvs;uint32_t pvsCapacity,pvsBytes;
    uint32_t* areas;uint32_t areaCapacity,areaCount;
    uint8_t* floods;uint32_t floodCapacity,floodBytes;
};
struct BlueTransmitAPI
{
    uint32_t size,version;
    BlueEntityResult(__cdecl* Create)(BlueGameHost,uint32_t entitySlots,BlueTransmitContext*);
    BlueEntityResult(__cdecl* Destroy)(BlueTransmitContext);
    // A whole entity-slot image; generations make stale selections safe after reuse.
    BlueEntityResult(__cdecl* Update)(BlueTransmitContext,const BlueTransmitEntity*,uint32_t count);
    BlueEntityResult(__cdecl* SetEntity)(BlueTransmitContext,const BlueTransmitEntity*);
    BlueEntityResult(__cdecl* Candidates)(BlueTransmitContext,uint32_t* slots,uint32_t capacity,uint32_t* count);
    // Selection is not delivery: only the explicit Send -> Ack path changes acknowledged state.
    BlueEntityResult(__cdecl* Select)(BlueTransmitContext,BlueHostClient,const BlueTransmitView*);
    // acknowledged=0 reads previous selection, 1 reads actual acknowledged state.
    BlueEntityResult(__cdecl* Read)(BlueTransmitContext,BlueHostClient,uint32_t acknowledged,BlueTransmitBuffers*);
    BlueEntityResult(__cdecl* Sent)(BlueTransmitContext,BlueHostClient,uint64_t frame,uint64_t* ticket);
    BlueEntityResult(__cdecl* Acknowledge)(BlueTransmitContext,BlueHostClient,uint64_t ticket);
    BlueEntityResult(__cdecl* Reset)(BlueTransmitContext);
};
using BlueTransmitGetAPIFn=const BlueTransmitAPI*(__cdecl*)(uint32_t,uint32_t);
