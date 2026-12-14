// Copyright (c) 2026 Error7E35 Studio
// See the repository LICENSE.txt for Blue Engine licensing terms.

#pragma once
// Blue UI 的独立 ABI；不包含任何 Source 类型。
// Independent Blue UI ABI; no Source types or headers are used.
#include <stdint.h>

enum class BlueUIResult : uint32_t
{
    Ok,
    InvalidArgument,
    InvalidHandle,
    WrongThread,
    Busy,
    Unsupported,
    Failed
};
struct BlueUIRect
{
    int32_t left, top, right, bottom;
};
enum BlueUIPanelFlags : uint32_t
{
    BlueUIVisible = 1,
    BlueUIEnabled = 2,
    BlueUIMouse = 4,
    BlueUIKeyboard = 8,
    BlueUIPopup = 16,
    BlueUITopmost = 32,
    BlueUIRepaint = 64,
    BlueUIMinimized = 128
};
struct BlueUIPanelState
{
    uint32_t id, parent, flags;
    int32_t x, y, width, height, minimumWidth, minimumHeight, z;
    BlueUIRect insets;
};
enum class BlueUIAnchor : uint32_t
{
    TopLeft,
    TopRight,
    BottomLeft,
    BottomRight,
    Top,
    Right,
    Bottom,
    Left
};
struct BlueUILayoutAPI
{
    uint32_t version, size;
    BlueUIResult(__cdecl *Pin)(void *, uint32_t, uint32_t, BlueUIAnchor, BlueUIAnchor);
};
enum BlueUIPopupOptions : uint32_t
{
    BlueUIPopupTaskbar = 1,
    BlueUIPopupFlash = 2,
    BlueUIPopupToolbar = 4
};
struct BlueUIPopupAPI
{
    uint32_t version, size;
    BlueUIResult(__cdecl *Options)(void *, uint32_t, uint32_t, uint32_t);
    BlueUIResult(__cdecl *Read)(void *, uint32_t, uint32_t *);
    BlueUIResult(__cdecl *SetTitle)(void *, uint32_t, const wchar_t *);
    BlueUIResult(__cdecl *Title)(void *, uint32_t, wchar_t *, uint32_t, uint32_t *);
};
enum class BlueUIChange : uint32_t
{
    Position,
    Size,
    MinimumSize,
    Z,
    Insets,
    Flags,
    Parent,
    Front,
    Back
};
enum class BlueUIEvent : uint32_t
{
    ChildAdded,
    SizeChanged,
    Tick,
    Message,
    DropMessage,
    Delete
};
using BlueUICallback = void(__cdecl *)(void *, uint32_t, BlueUIEvent, uint64_t, uint64_t);
using BlueUIFactory = void *(__cdecl *)(const char *, int *);
struct BlueUICoreAPI
{
    uint32_t version, size;
    BlueUIResult(__cdecl *Create)(BlueUICallback, void *, void **);
    BlueUIResult(__cdecl *Destroy)(void *);
    BlueUIResult(__cdecl *Allocate)(void *, uint32_t *);
    BlueUIResult(__cdecl *Free)(void *, uint32_t);
    BlueUIResult(__cdecl *Read)(void *, uint32_t, BlueUIPanelState *);
    BlueUIResult(__cdecl *Change)(void *, uint32_t, BlueUIChange, const BlueUIPanelState *);
    BlueUIResult(__cdecl *Children)(void *, uint32_t, uint32_t *, uint32_t, uint32_t *);
    BlueUIResult(__cdecl *Geometry)(void *, uint32_t, int32_t *, int32_t *, BlueUIRect *, uint32_t *);
    BlueUIResult(__cdecl *Viewport)(void *, uint32_t, uint32_t);
    BlueUIResult(__cdecl *Tick)(void *, uint32_t, int32_t, uint32_t);
    BlueUIResult(__cdecl *Post)(void *, uint32_t, uint64_t, uint32_t, double);
    BlueUIResult(__cdecl *DeleteLater)(void *, uint32_t);
    BlueUIResult(__cdecl *RunFrame)(void *, double);
    BlueUIResult(__cdecl *Context)(void *, uint32_t, uint32_t *, uint32_t);
    BlueUIResult(__cdecl *SetFactory)(BlueUIFactory);
};
// Context 操作：0 创建，1 销毁，2 绑定根面板，3 激活。默认上下文为 UINT32_MAX。
// Context operations: 0 create, 1 destroy, 2 associate root, 3 activate. Default is UINT32_MAX.

struct BlueUIVertex
{
    float x, y, u, v;
    uint32_t rgba;
};
struct BlueUICanvasAPI
{
    uint32_t version, size;
    BlueUIResult(__cdecl *Viewport)(uint32_t *, uint32_t *);
    BlueUIResult(__cdecl *Create)(uint64_t *);
    BlueUIResult(__cdecl *Destroy)(uint64_t);
    BlueUIResult(__cdecl *Begin)(uint64_t);
    BlueUIResult(__cdecl *Commit)(uint64_t);
    BlueUIResult(__cdecl *Abort)(uint64_t);
    BlueUIResult(__cdecl *Texture)(uint64_t, uint32_t *, uint32_t, uint32_t, const uint8_t *, uint32_t);
    BlueUIResult(__cdecl *RemoveTexture)(uint64_t, uint32_t);
    BlueUIResult(__cdecl *Draw)(uint64_t, uint32_t, const BlueUIVertex *, uint32_t, const uint32_t *,
                                uint32_t, BlueUIRect, uint32_t);
};
// 原生字体标志与 SDK 枚举独立，Bridge 必须逐项转换。
// Native font flags are independent of SDK enums; Bridge translates each flag explicitly.
enum BlueUIFontStyle : uint32_t
{
    BlueUIFontItalic = 1,
    BlueUIFontUnderline = 2,
    BlueUIFontStrikeout = 4,
    BlueUIFontSymbol = 8,
    BlueUIFontAntialias = 16,
    BlueUIFontShadow = 32,
    BlueUIFontOutline = 64
};
struct BlueUIFontMetrics
{
    int32_t tall, ascent, a, b, c;
};
struct BlueUISurfaceAPI
{
    uint32_t version, size;
    BlueUIResult(__cdecl *Create)(const BlueUICanvasAPI *, uint64_t, void **);
    BlueUIResult(__cdecl *Destroy)(void *);
    BlueUIResult(__cdecl *Push)(void *, int32_t, int32_t, BlueUIRect);
    BlueUIResult(__cdecl *Pop)(void *);
    BlueUIResult(__cdecl *Alpha)(void *, float);
    BlueUIResult(__cdecl *Polygon)(void *, uint32_t, const BlueUIVertex *, uint32_t, uint32_t);
    BlueUIResult(__cdecl *Line)(void *, uint32_t, const BlueUIVertex *, const BlueUIVertex *);
    BlueUIResult(__cdecl *Font)(void *, uint32_t *, const wchar_t *, int32_t, int32_t, uint32_t);
    BlueUIResult(__cdecl *Measure)(void *, uint32_t, uint32_t, BlueUIFontMetrics *);
    BlueUIResult(__cdecl *Text)(void *, uint32_t, const wchar_t *, uint32_t, float *, float *, uint32_t,
                                uint32_t);
    BlueUIResult(__cdecl *SetFactory)(BlueUIFactory);
};
