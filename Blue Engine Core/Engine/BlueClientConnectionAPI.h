// Copyright (c) 2026 Error7E35 Studio
// See the repository LICENSE.txt for Blue Engine licensing terms.

#pragma once
#include "BlueClientHostAPI.h"
// Lightweight logical connection queries do not poll the window manager.
struct BlueClientConnectionState { uint32_t size,flags,connected,inGame,localPlayer,maxClients,appId; float angles[3]; };
struct BlueClientConnectionAPI {
 uint32_t size,version;
 BlueEntityResult(__cdecl *Read)(BlueClientHost,BlueClientConnectionState*);
 BlueEntityResult(__cdecl *CanUseSoloSnapshot)(BlueGameHost,BlueHostClient,uint32_t*);
};
using BlueClientConnectionGetAPIFn=const BlueClientConnectionAPI*(__cdecl *)(uint32_t,uint32_t);
