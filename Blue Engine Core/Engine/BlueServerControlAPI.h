// Copyright (c) 2026 Error7E35 Studio
// See the repository LICENSE.txt for Blue Engine licensing terms.

#pragma once
#include "BlueGameHostAPI.h"

// 通用服务器状态；不得在此放入 Source SDK 类型或指针。
// Engine-owned server state. No SDK objects cross this boundary.
using BlueServerControl = uint64_t;
enum BlueServerRequestKind : uint32_t { BLUE_SERVER_CHANGE_MAP=1, BLUE_SERVER_END_GAME=2 };
struct BlueServerRequest { uint32_t size,kind; char map[256],landmark[256]; };
struct BlueServerControlStatus
{
    uint32_t size,phase,classes,styles,requirements,decals,saveClearPending,pendingRequests;
};
struct BlueServerRequirement
{
    uint32_t size,kind,crc,reserved; uint64_t bytes;
    char file[1024]; float mins[3],maxs[3];
};
struct BlueServerDecal
{
    uint32_t size,lowPriority; int32_t decal,entity,model; float position[3];
};
struct BlueServerControlAPI
{
    uint32_t size,version;
    BlueEntityResult(__cdecl* Create)(BlueGameHost,BlueServerControl*);
    BlueEntityResult(__cdecl* Destroy)(BlueServerControl);
    BlueEntityResult(__cdecl* Status)(BlueServerControl,BlueServerControlStatus*);
    BlueEntityResult(__cdecl* Phase)(BlueServerControl,uint32_t phase,uint32_t classes);
    BlueEntityResult(__cdecl* Queue)(BlueServerControl,const BlueServerRequest*);
    BlueEntityResult(__cdecl* Take)(BlueServerControl,BlueServerRequest*);
    BlueEntityResult(__cdecl* Style)(BlueServerControl,uint32_t,const char*);
    BlueEntityResult(__cdecl* ReadStyle)(BlueServerControl,uint32_t,char*,uint32_t,uint32_t*);
    BlueEntityResult(__cdecl* RequireFile)(BlueServerControl,const BlueServerRequirement*);
    BlueEntityResult(__cdecl* ReadRequirement)(BlueServerControl,uint32_t,BlueServerRequirement*);
    BlueEntityResult(__cdecl* AddDecal)(BlueServerControl,const BlueServerDecal*);
    BlueEntityResult(__cdecl* ReadDecal)(BlueServerControl,uint32_t,BlueServerDecal*);
    // Deletes only per-map transition scratch files (.hl1/.hl2/.hl3), never .sav.
    BlueEntityResult(__cdecl* ClearTransitionSaves)(BlueServerControl,const char* gameRoot,uint32_t* deleted);
    BlueEntityResult(__cdecl* DeferSaveClear)(BlueServerControl,uint32_t pending);
    BlueEntityResult(__cdecl* ResetLevel)(BlueServerControl);
};
using BlueServerControlGetAPIFn=const BlueServerControlAPI*(__cdecl*)(uint32_t,uint32_t);
