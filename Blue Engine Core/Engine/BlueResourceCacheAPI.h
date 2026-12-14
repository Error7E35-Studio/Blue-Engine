// Copyright (c) 2026 Error7E35 Studio
// See the repository LICENSE.txt for Blue Engine licensing terms.

#pragma once
#include "BlueEntityAPI.h"

using BlueResourceCache = uint64_t;
using BlueResourceSection = uint64_t;
using BlueResourceItem = uint64_t;
enum : uint32_t { BLUE_CACHE_TRACE=1, BLUE_CACHE_ALWAYS_MISS=2, BLUE_CACHE_VALIDATE=4 };
enum : uint32_t { BLUE_CACHE_AGE=1, BLUE_CACHE_FLUSH=2, BLUE_CACHE_REMOVED=3, BLUE_CACHE_ACTIVITY=4 };
enum : uint32_t { BLUE_CACHE_INFO=0, BLUE_CACHE_GET=1, BLUE_CACHE_GET_NO_TOUCH=2, BLUE_CACHE_LOCK=3, BLUE_CACHE_FRAME=4, BLUE_CACHE_FRAME_NO_TOUCH=5 };
struct BlueResourceLimits { uint64_t maxBytes,maxItems,minBytes,minItems; };
struct BlueResourceInfo
{
    uint32_t size, manualLocks, frameLocked, reserved;
    BlueResourceSection section;
    BlueResourceItem item;
    uint64_t key,bytes,age;
    const void* data; // Borrowed opaque resource. Engine never dereferences or frees it.
};
struct BlueResourceStatus
{
    uint32_t size, options, frameDepth, reserved;
    uint64_t bytes,items,lockedBytes,lockedItems,findRequests,findHits,frameCounter;
    BlueResourceLimits limits;
};
struct BlueResourceEvent { uint32_t size,reason; BlueResourceInfo resource; };
using BlueResourceNotifyFn=uint32_t(__cdecl*)(void*,const BlueResourceEvent*);
using BlueResourceVisitFn=void(__cdecl*)(void*,const BlueResourceInfo*);
struct BlueResourceCacheAPI
{
    uint32_t size,version;
    BlueEntityResult(__cdecl* Create)(uint64_t maxBytes,BlueResourceCache*);
    BlueEntityResult(__cdecl* Destroy)(BlueResourceCache,uint32_t notify);
    // section=0 addresses global budget/options. Other fields preserve their values.
    BlueEntityResult(__cdecl* Configure)(BlueResourceCache,BlueResourceSection,const BlueResourceLimits*,const uint32_t* options);
    BlueEntityResult(__cdecl* AddSection)(BlueResourceCache,const char*,const BlueResourceLimits*,BlueResourceNotifyFn,void*,BlueResourceSection*);
    BlueEntityResult(__cdecl* RemoveSection)(BlueResourceCache,BlueResourceSection,uint32_t notify);
    BlueEntityResult(__cdecl* ReadStatus)(BlueResourceCache,BlueResourceSection,BlueResourceStatus*);
    BlueEntityResult(__cdecl* EnsureCapacity)(BlueResourceCache,BlueResourceSection,uint64_t bytes,uint64_t items);
    BlueEntityResult(__cdecl* Add)(BlueResourceCache,BlueResourceSection,uint64_t key,const void*,uint64_t bytes,uint32_t locked,BlueResourceItem*);
    BlueEntityResult(__cdecl* Find)(BlueResourceCache,BlueResourceSection,uint64_t key,BlueResourceItem*);
    BlueEntityResult(__cdecl* Remove)(BlueResourceCache,BlueResourceSection,BlueResourceItem,uint32_t notify,BlueResourceInfo*);
    BlueEntityResult(__cdecl* Access)(BlueResourceCache,BlueResourceSection,BlueResourceItem,uint32_t mode,BlueResourceInfo*);
    // breakAll=0 decrements a normal lock and returns the new count; 1 returns the old count and clears normal locks.
    BlueEntityResult(__cdecl* Release)(BlueResourceCache,BlueResourceSection,BlueResourceItem,uint32_t breakAll,uint32_t* count);
    BlueEntityResult(__cdecl* Touch)(BlueResourceCache,BlueResourceSection,BlueResourceItem,uint32_t oldest);
    BlueEntityResult(__cdecl* Resize)(BlueResourceCache,BlueResourceSection,BlueResourceItem,uint64_t bytes);
    // action=0 begin, 1 end. Nested groups release frame pins only at the outer end.
    BlueEntityResult(__cdecl* Frame)(BlueResourceCache,BlueResourceSection,uint32_t action,BlueResourceStatus*);
    BlueEntityResult(__cdecl* Flush)(BlueResourceCache,BlueResourceSection,uint32_t unlockedOnly,uint32_t notify,uint64_t* freed);
    BlueEntityResult(__cdecl* Purge)(BlueResourceCache,BlueResourceSection,uint64_t requested,uint64_t* freed);
    BlueEntityResult(__cdecl* Visit)(BlueResourceCache,BlueResourceSection,uint32_t oldestFirst,BlueResourceVisitFn,void*);
    // Recursive cache transaction lock. Unlock on another thread returns WrongThread.
    BlueEntityResult(__cdecl* Mutex)(BlueResourceCache,uint32_t enter);
    // Release resources while owners are still loaded; reject future additions.
    BlueEntityResult(__cdecl* Drain)(BlueResourceCache);
};
using BlueResourceCacheGetAPIFn=const BlueResourceCacheAPI*(__cdecl*)(uint32_t,uint32_t);
