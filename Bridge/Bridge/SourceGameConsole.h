// Copyright (c) 2026 Error7E35 Studio (Blue Engine contributions).
// See the repository LICENSE.txt for Blue Engine licensing terms.

#pragma once
#include "BridgeExport.h"
#include <stdint.h>
enum class BlueTier0LogLevel : uint32_t;
// SDK 对象不跨越 Bridge；外部仅使用简单操作码和文本。
// SDK objects remain in Bridge; callers exchange only operation codes/text.
extern "C" BLUE_BRIDGE_API uint32_t __cdecl BlueBridge_GameConsoleCommand(uint32_t operation);
void BlueBridge_QueueConsoleText(const char* text);
bool BlueBridge_InitializeGameConsole();
void BlueBridge_PumpGameConsole();
void BlueBridge_ShutdownGameConsole();
void BlueBridge_BeginConsoleFrame();
bool BlueBridge_SuppressConsoleCharacter(uint32_t character);
bool BlueBridge_StartConsoleLog();
void BlueBridge_StopConsoleLog();
bool BlueBridge_HasNativeConsoleLog();
void BlueBridge_RecordConsoleOutput(BlueTier0LogLevel level, const char* text);
