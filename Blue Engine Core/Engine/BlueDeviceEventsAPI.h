// Copyright (c) 2026 Error7E35 Studio
// See the repository LICENSE.txt for Blue Engine licensing terms.

#pragma once
#include "BlueEntityAPI.h"
enum class BlueDeviceEvent : uint32_t
{
    BeforeReset = 1,
    AfterReset,
    BeforeShutdown,
    AfterStartup
};
struct BlueDeviceEventInfo
{
    uint32_t size;
    BlueDeviceEvent event;
    uint32_t width, height, vertexLayoutChanged;
    uint64_t sequence;
};
using BlueDeviceObserver = BlueEntityResult(__cdecl *)(void *, const BlueDeviceEventInfo *);
struct BlueDeviceEventsAPI
{
    uint32_t size, version;
    BlueEntityResult(__cdecl *Subscribe)(BlueDeviceObserver, void *, uint64_t *);
    BlueEntityResult(__cdecl *Unsubscribe)(uint64_t);
    BlueEntityResult(__cdecl *Read)(BlueDeviceEventInfo *);
};
// 只由原生渲染器发布，第三方不能通过公开函数表伪造设备事件。
// Only the native renderer publishes events; the public table cannot fabricate device events.
BlueEntityResult BluePublishDeviceEvent(BlueDeviceEvent, uint32_t, uint32_t, uint32_t);
