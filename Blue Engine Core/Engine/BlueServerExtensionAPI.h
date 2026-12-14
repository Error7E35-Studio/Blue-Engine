// Copyright (c) 2026 Error7E35 Studio
// See the repository LICENSE.txt for Blue Engine licensing terms.

#pragma once
#include "BlueGameHostAPI.h"
using BlueServerExtensions = uint64_t;
using BluePluginOwner = uint64_t;
struct BluePluginDialogOption
{
    char label[256], command[512];
};
struct BluePluginDialog
{
    uint32_t size, type, priority, optionCount, displayed;
    uint64_t serial, owner, client;
    float seconds, color[4];
    char title[256], message[2048];
    BluePluginDialogOption options[16];
};
struct BlueServerExtensionAPI
{
    uint32_t size, version;
    BlueEntityResult(__cdecl *Create)(BlueGameHost, BlueServerExtensions *);
    BlueEntityResult(__cdecl *Destroy)(BlueServerExtensions);
    BlueEntityResult(__cdecl *Register)(BlueServerExtensions, BluePluginOwner *);
    BlueEntityResult(__cdecl *Unregister)(BlueServerExtensions, BluePluginOwner);
    BlueEntityResult(__cdecl *Enter)(BlueServerExtensions, BluePluginOwner);
    BlueEntityResult(__cdecl *Leave)(BlueServerExtensions, BluePluginOwner);
    BlueEntityResult(__cdecl *Current)(BlueServerExtensions, BluePluginOwner *);
    BlueEntityResult(__cdecl *BindQuery)(BlueServerExtensions, int32_t cookie, BlueHostClient,
                                         BluePluginOwner);
    BlueEntityResult(__cdecl *TakeQuery)(BlueServerExtensions, int32_t cookie, BlueHostClient,
                                         BluePluginOwner *);
    BlueEntityResult(__cdecl *PostDialog)(BlueServerExtensions, const BluePluginDialog *);
    BlueEntityResult(__cdecl *ReadDialog)(BlueServerExtensions, BlueHostClient, BluePluginDialog *);
    BlueEntityResult(__cdecl *MarkDisplayed)(BlueServerExtensions, BlueHostClient, uint64_t serial);
    // 用户实际选择后取出命令；只接受当前菜单、有效选项和未超时的连接。
    // Only a real UI selection on the current, unexpired menu can retrieve a command.
    BlueEntityResult(__cdecl *Choose)(BlueServerExtensions, BlueHostClient, uint64_t serial, uint32_t option,
                                      char *, uint32_t);
    BlueEntityResult(__cdecl *ResetLevel)(BlueServerExtensions);
};
using BlueServerExtensionGetAPIFn = const BlueServerExtensionAPI *(__cdecl *)(uint32_t, uint32_t);
