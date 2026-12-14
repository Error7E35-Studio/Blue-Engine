// Copyright (c) 2026 Error7E35 Studio
// See the repository LICENSE.txt for Blue Engine licensing terms.

#pragma once
#include "BlueUIAPI.h"
#include "BluePlatformInputAPI.h"
enum class BlueUIInputField : uint32_t
{
    Root,
    MouseOver,
    Capture,
    Focus,
    Modal,
    Subtree,
    Listener,
    RestrictSubtree,
    Cursor
};
enum class BlueUIInputEvent : uint32_t
{
    Cursor,
    Press,
    Release,
    DoublePress,
    Typed,
    Wheel,
    Character
};
enum class BlueUIInputQuery : uint32_t
{
    Down,
    Pressed,
    Released,
    Doubled,
    Typed
};
struct BlueUIInputState
{
    uint32_t root, mouseOver, capture, focus, modal, subtree, listener, restrictSubtree, cursor;
    int32_t x, y;
};
// 键盘输入可能没有控件目标（panel=0），宿主仍可处理全局快捷键。
// Keyboard input may have no widget target (panel=0); hosts may still handle accelerators.
using BlueUIInputCallback = void(__cdecl *)(void *, uint32_t, BlueUIInputEvent, int32_t, int32_t);
struct BlueUIInputAPI
{
    uint32_t version, size;
    BlueUIResult(__cdecl *Create)(const BlueUICoreAPI *, void *, const BluePlatformInputAPI *,
                                  BlueUIInputCallback, void *, void **);
    BlueUIResult(__cdecl *Destroy)(void *);
    BlueUIResult(__cdecl *Read)(void *, BlueUIInputState *);
    BlueUIResult(__cdecl *Set)(void *, BlueUIInputField, uint32_t);
    BlueUIResult(__cdecl *Context)(void *, uint32_t, uint32_t *, uint32_t);
    BlueUIResult(__cdecl *Deleted)(void *, uint32_t);
    BlueUIResult(__cdecl *Hit)(void *, uint32_t, int32_t, int32_t, uint32_t *);
    BlueUIResult(__cdecl *Feed)(void *, BlueUIInputEvent, int32_t, int32_t, uint32_t, uint32_t *);
    BlueUIResult(__cdecl *Button)(void *, uint32_t, BlueUIInputQuery, uint32_t *);
    BlueUIResult(__cdecl *Poll)(void *);
};
// Set 的非面板字段：RestrictSubtree 为布尔值，Cursor 为独立光标编号。
// Non-panel Set fields: RestrictSubtree is boolean; Cursor uses independent cursor numbers.
// Context：0 创建，1 删除，2 绑定根，3 激活；默认上下文 UINT32_MAX。
// Context: 0 create, 1 remove, 2 bind root, 3 activate; UINT32_MAX is default.
