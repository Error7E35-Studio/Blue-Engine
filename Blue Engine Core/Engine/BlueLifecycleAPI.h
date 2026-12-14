// Copyright (c) 2026 Error7E35 Studio
// See the repository LICENSE.txt for Blue Engine licensing terms.

#pragma once
#include "BlueEntityAPI.h"
enum class BlueLifecycleEvent : uint32_t
{
    LevelBegin = 1,
    EntitiesReady,
    LevelStopping,
    LevelStopped,
    BeforeThink,
    AfterThink,
    BeforeClientUpdate,
    BeforeVisibility,
    BeforeRender,
    AfterRender,
    BeforeUI,
    AfterUI,
    ToolMessage
};
struct BlueLifecycleStatus
{
    uint32_t size;
    uint32_t enabled;
    uint32_t observers;
    uint32_t lastEvent;
    uint64_t sequence;
};
using BlueLifecycleObserver = void(__cdecl *)(void *, BlueLifecycleEvent, uint64_t);
// 回调在发出事件的线程同步执行。活动回调期间不能销毁、退订或切换数据。
// Observers run synchronously on the emitting thread; destruction/unsubscription/data changes are busy during
// dispatch.
struct BlueLifecycleAPI
{
    uint32_t size, version;
    BlueEntityResult(__cdecl *Create)(uint64_t *);
    BlueEntityResult(__cdecl *Destroy)(uint64_t);
    BlueEntityResult(__cdecl *Read)(uint64_t, BlueLifecycleStatus *);
    BlueEntityResult(__cdecl *Enable)(uint64_t, uint32_t);
    BlueEntityResult(__cdecl *Subscribe)(uint64_t, BlueLifecycleObserver, void *, uint64_t *);
    BlueEntityResult(__cdecl *Unsubscribe)(uint64_t, uint64_t);
    BlueEntityResult(__cdecl *Emit)(uint64_t, BlueLifecycleEvent);
    BlueEntityResult(__cdecl *SetDocument)(uint64_t, const char *);
    BlueEntityResult(__cdecl *ReadDocument)(uint64_t, char *, uint32_t, uint32_t *);
};
