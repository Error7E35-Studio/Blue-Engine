// Copyright (c) 2026 Error7E35 Studio
// See the repository LICENSE.txt for Blue Engine licensing terms.

#pragma once
#include "BlueEntityAPI.h"

using BluePlatformInputContext=uint64_t;
// VK 0..255; wheel pulses 256/257; keypad Enter 258; lock toggles 259..261.
// One selected XInput pad: buttons 272..303, POV 304..307, axis buttons 308..319.
constexpr uint32_t BLUE_PLATFORM_BUTTONS=320,BLUE_PLATFORM_ANALOGS=10;
enum BluePlatformEventKind:uint32_t
{BLUE_INPUT_PRESS=1,BLUE_INPUT_RELEASE,BLUE_INPUT_DOUBLE,BLUE_INPUT_ANALOG,BLUE_INPUT_QUIT,BLUE_INPUT_PAD_ADDED,BLUE_INPUT_PAD_REMOVED,BLUE_INPUT_USER,BLUE_INPUT_TEXT,BLUE_INPUT_REPEAT};
struct BluePlatformEvent{uint32_t kind,tick;int32_t code,value,delta,extra;};
struct BluePlatformInputState
{
    uint32_t size,tick,polls,focused,enabled,padCount,overflow,consoleText,skipControllers;
    int32_t padUser;
    uint8_t down[BLUE_PLATFORM_BUTTONS];
    uint32_t pressed[BLUE_PLATFORM_BUTTONS],released[BLUE_PLATFORM_BUTTONS];
    int32_t analog[BLUE_PLATFORM_ANALOGS],delta[BLUE_PLATFORM_ANALOGS];
};
// UINT32_MAX preserves the corresponding option in Configure/Joystick.
struct BluePlatformInputOptions{uint32_t size,consoleText,skipControllers,novintPure;};
struct BluePlatformInputAPI
{
    uint32_t size,version;
    void*(__cdecl* HostWindow)();
    BlueEntityResult(__cdecl* Create)(BluePlatformInputContext*);
    BlueEntityResult(__cdecl* Destroy)(BluePlatformInputContext);
    BlueEntityResult(__cdecl* Attach)(BluePlatformInputContext,void* hwnd); // null detaches
    BlueEntityResult(__cdecl* Enable)(BluePlatformInputContext,uint32_t);
    BlueEntityResult(__cdecl* MessagePump)(BluePlatformInputContext,uint32_t);
    BlueEntityResult(__cdecl* Poll)(BluePlatformInputContext);
    BlueEntityResult(__cdecl* Sample)(BluePlatformInputContext);
    BlueEntityResult(__cdecl* Read)(BluePlatformInputContext,BluePlatformInputState*);
    BlueEntityResult(__cdecl* Events)(BluePlatformInputContext,BluePlatformEvent*,uint32_t,uint32_t*);
    BlueEntityResult(__cdecl* Post)(BluePlatformInputContext,const BluePlatformEvent*);
    BlueEntityResult(__cdecl* Reset)(BluePlatformInputContext);
    BlueEntityResult(__cdecl* RawMouse)(BluePlatformInputContext,int32_t*,int32_t*,uint32_t*);
    BlueEntityResult(__cdecl* Cursor)(BluePlatformInputContext,int32_t,int32_t);
    BlueEntityResult(__cdecl* SleepInput)(BluePlatformInputContext,int32_t milliseconds);
    BlueEntityResult(__cdecl* Joystick)(BluePlatformInputContext,uint32_t enabled,uint32_t diagonal);
    BlueEntityResult(__cdecl* Primary)(BluePlatformInputContext,int32_t user); // -1 selects first real pad
    BlueEntityResult(__cdecl* Rumble)(BluePlatformInputContext,float,float,int32_t user);
    BlueEntityResult(__cdecl* Configure)(BluePlatformInputContext,const BluePlatformInputOptions*);
};
using BluePlatformInputGetAPIFn=const BluePlatformInputAPI*(__cdecl*)(uint32_t,uint32_t);
