// Copyright (c) 2026 Error7E35 Studio (Blue Engine contributions).
// See the repository LICENSE.txt for Blue Engine licensing terms.

#pragma once
// SDK 模块句柄只在 Bridge 内转换，原生模块服务不包含此头文件。
// SDK handle adaptation stays in Bridge; native services never include this header.
class CSysModule;
CSysModule* BlueBridge_LoadFileSystemModule(const char* filename, const char* pathID, bool validated);
void BlueBridge_UnloadFileSystemModule(CSysModule* module);
void BlueBridge_ReleaseFileSystemModuleCode();
