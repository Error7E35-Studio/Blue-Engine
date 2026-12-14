// Copyright (c) 2026 Error7E35 Studio
// See the repository LICENSE.txt for Blue Engine licensing terms.

#pragma once
#include "BlueEntityAPI.h"
using BlueResourceQueue=uint64_t;
using BlueResourceJob=uint64_t;
struct BlueResourceView{const uint8_t* data;uint64_t bytes;void* lease;};
using BlueResourceReadFn=BlueEntityResult(__cdecl*)(void*,const char*,const char*,BlueResourceView*);
using BlueResourceReleaseFn=void(__cdecl*)(void*,BlueResourceView*);
struct BlueResourceReader{uint32_t size;void* user;BlueResourceReadFn Read;BlueResourceReleaseFn Release;};
enum:uint32_t{BLUE_RESOURCE_RETAIN=1};
struct BlueResourceRequest{uint32_t size,priority,flags;const char* name;const char* pathTag;uint64_t offset,limit;};
struct BlueResourceCompletion{uint32_t size,priority;BlueResourceJob job;BlueEntityResult result;uint32_t cancelled;uint64_t bytes;};
struct BlueResourceQueueStatus
{
    uint32_t size,queued,running,ready,retained,loading,batching,sameScope,dynamic;
    uint64_t submitted,completed,failed,residentBytes;
};
struct BlueResourceQueueAPI
{
    uint32_t size,version;
    BlueEntityResult(__cdecl* Create)(const BlueResourceReader*,BlueResourceQueue*);
    BlueEntityResult(__cdecl* Destroy)(BlueResourceQueue);
    BlueEntityResult(__cdecl* Submit)(BlueResourceQueue,const BlueResourceRequest*,BlueResourceJob*);
    // Waits for I/O, never invokes external callbacks. -1 waits indefinitely.
    BlueEntityResult(__cdecl* Wait)(BlueResourceQueue,uint32_t minimumPriority,int32_t milliseconds);
    BlueEntityResult(__cdecl* Take)(BlueResourceQueue,uint32_t minimumPriority,BlueResourceCompletion*);
    BlueEntityResult(__cdecl* Read)(BlueResourceQueue,BlueResourceJob,uint8_t*,uint64_t capacity,uint64_t* bytes);
    BlueEntityResult(__cdecl* Complete)(BlueResourceQueue,BlueResourceJob);
    BlueEntityResult(__cdecl* Find)(BlueResourceQueue,const char*,const char*,BlueResourceJob*);
    BlueEntityResult(__cdecl* Replay)(BlueResourceQueue,BlueResourceJob,BlueResourceJob*);
    BlueEntityResult(__cdecl* Cancel)(BlueResourceQueue);
    BlueEntityResult(__cdecl* Purge)(BlueResourceQueue);
    BlueEntityResult(__cdecl* Status)(BlueResourceQueue,BlueResourceQueueStatus*);
    BlueEntityResult(__cdecl* BeginScope)(BlueResourceQueue,const char*,uint64_t revision,uint32_t optimize);
    BlueEntityResult(__cdecl* EndScope)(BlueResourceQueue,uint32_t aborted);
    BlueEntityResult(__cdecl* Batch)(BlueResourceQueue,uint32_t enabled);
    BlueEntityResult(__cdecl* Dynamic)(BlueResourceQueue,uint32_t enabled);
};
using BlueResourceQueueGetAPIFn=const BlueResourceQueueAPI*(__cdecl*)(uint32_t,uint32_t);
