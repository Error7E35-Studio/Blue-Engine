// Copyright (c) 2026 Error7E35 Studio
// See the repository LICENSE.txt for Blue Engine licensing terms.

#pragma once
#include "BlueEntityAPI.h"
using BlueStatsContext = uint64_t;
struct BlueStatsPacket
{
    uint32_t size, version, byteCount;
    uint64_t sequence;
    const char *map;
    const void *data;
};
// 由宿主显式安装传输器；true 必须表示接收端确实接受了数据。
// Host-installed transport; true must mean actual receiver acceptance.
using BlueStatsSink = uint32_t(__cdecl *)(void *, const BlueStatsPacket *);
struct BlueStatsStatus
{
    uint32_t size, initialized, enabled, hdr, cyberCafe, pending;
    uint64_t delivered;
};
struct BlueStatsRecord
{
    uint32_t size, version, byteCount;
    uint64_t sequence;
    char map[256];
};
struct BlueStatsAPI
{
    uint32_t size, version;
    BlueEntityResult(__cdecl *Create)(const char *utf8ProfileRoot, BlueStatsContext *);
    BlueEntityResult(__cdecl *Destroy)(BlueStatsContext);
    BlueEntityResult(__cdecl *Initialize)(BlueStatsContext);
    BlueEntityResult(__cdecl *Configure)(BlueStatsContext, uint32_t enabled, uint32_t hdr,
                                         uint32_t cyberCafe);
    BlueEntityResult(__cdecl *SetSink)(BlueStatsContext, BlueStatsSink, void *);
    BlueEntityResult(__cdecl *ReadStatus)(BlueStatsContext, BlueStatsStatus *);
    BlueEntityResult(__cdecl *Submit)(BlueStatsContext, const BlueStatsPacket *, uint32_t *delivered);
    BlueEntityResult(__cdecl *Retry)(BlueStatsContext, uint32_t *delivered);
    BlueEntityResult(__cdecl *Identity)(BlueStatsContext, char *, uint32_t capacity);
    BlueEntityResult(__cdecl *ReadPending)(BlueStatsContext, uint32_t index, BlueStatsRecord *, void *,
                                           uint32_t capacity, uint32_t *needed);
};
using BlueStatsGetAPIFn = const BlueStatsAPI *(__cdecl *)(uint32_t, uint32_t);
