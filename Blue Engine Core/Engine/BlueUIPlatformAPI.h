// Copyright (c) 2026 Error7E35 Studio
// See the repository LICENSE.txt for Blue Engine licensing terms.

#pragma once
#include "BlueUIAPI.h"
// 平台服务只接受独立的标量、UTF-16 文本和 Win32 窗口句柄。
// Platform services accept only independent scalars, UTF-16 text and Win32 window handles.
enum class BlueUIPlatformText : uint32_t
{
    Clipboard,
    ProcessArguments,
    Desktop,
    Drives
};
struct BlueUIDate
{
    int32_t year, month, weekday, day, hour, minute, second;
};
struct BlueUIPlatformAPI
{
    uint32_t version, size;
    double(__cdecl *Time)();
    BlueUIResult(__cdecl *ReadText)(BlueUIPlatformText, wchar_t *, uint32_t, uint32_t *);
    BlueUIResult(__cdecl *Clipboard)(const wchar_t *, uint32_t);
    BlueUIResult(__cdecl *RegistryText)(const wchar_t *, wchar_t *, uint32_t, uint32_t *);
    BlueUIResult(__cdecl *SetRegistryText)(const wchar_t *, const wchar_t *);
    BlueUIResult(__cdecl *RegistryNumber)(const wchar_t *, int32_t *);
    BlueUIResult(__cdecl *SetRegistryNumber)(const wchar_t *, int32_t);
    BlueUIResult(__cdecl *DeleteRegistryTree)(const wchar_t *);
    double(__cdecl *IdleSeconds)();
    BlueUIResult(__cdecl *Date)(BlueUIDate *);
    BlueUIResult(__cdecl *FreeSpace)(const wchar_t *, double *);
    BlueUIResult(__cdecl *Execute)(const wchar_t *, const wchar_t *, const wchar_t *);
    BlueUIResult(__cdecl *Cursor)(void *, int32_t *, int32_t *, uint32_t);
    BlueUIResult(__cdecl *CursorShape)(uint32_t, uint32_t);
    BlueUIResult(__cdecl *Capture)(void *);
    BlueUIResult(__cdecl *Shortcut)(const wchar_t *, const wchar_t *, const wchar_t *, const wchar_t *,
                                    const wchar_t *);
    BlueUIResult(__cdecl *ReadShortcut)(const wchar_t *, wchar_t *, wchar_t *, uint32_t);
    BlueUIResult(__cdecl *ClipboardImage)(void *, int32_t, int32_t, int32_t, int32_t);
    BlueUIResult(__cdecl *Activate)(void *);
    BlueUIResult(__cdecl *Attention)(void *, uint32_t);
};
// 独立光标：0 隐藏，1 箭头，2 文本，3 等待，4 十字，5 手形，6..9 缩放，10 上箭头，11 移动，12 禁止，13
// 后台忙。 Independent cursors: 0 hidden, 1 arrow, 2 text, 3 wait, 4 cross, 5 hand, 6..9 resize, 10 up, 11
// move, 12 no, 13 busy.
