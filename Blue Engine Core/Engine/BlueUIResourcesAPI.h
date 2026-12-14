// Copyright (c) 2026 Error7E35 Studio
// See the repository LICENSE.txt for Blue Engine licensing terms.

#pragma once
#include "BlueUIAPI.h"

// 原生资源字典拥有文本；SDK 句柄及可变返回指针由 Bridge 转换。
// Native dictionaries own text; Bridge adapts SDK handles and mutable return pointers.
struct BlueUIResourcesAPI
{
    uint32_t version, size;
    BlueUIResult(__cdecl *Create)(void **);
    BlueUIResult(__cdecl *Destroy)(void *);
    BlueUIResult(__cdecl *Clear)(void *);
    BlueUIResult(__cdecl *Put)(void *, const char *, const wchar_t *, const char *, uint32_t *);
    BlueUIResult(__cdecl *Find)(void *, const char *, uint32_t *);
    BlueUIResult(__cdecl *Read)(void *, uint32_t, wchar_t *, uint32_t, uint32_t *);
    BlueUIResult(__cdecl *Name)(void *, uint32_t, char *, uint32_t, uint32_t *);
    BlueUIResult(__cdecl *Origin)(void *, uint32_t, char *, uint32_t, uint32_t *);
    BlueUIResult(__cdecl *Count)(void *, uint32_t *);
    BlueUIResult(__cdecl *Color)(void *, const char *, uint32_t, uint32_t *);
    BlueUIResult(__cdecl *Scale)(int32_t, int32_t, uint32_t, int32_t *);
    BlueUIResult(__cdecl *Format)(const wchar_t *, const wchar_t *const *, const wchar_t *const *, uint32_t,
                                  wchar_t *, uint32_t, uint32_t *);
};
