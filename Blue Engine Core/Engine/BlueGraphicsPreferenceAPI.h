// Copyright (c) 2026 Error7E35 Studio
// See the repository LICENSE.txt for Blue Engine licensing terms.

#pragma once
#include "BlueEntityAPI.h"
// 只保存下一次启动选择；不在存活的设备上切换图形 API。
// Persist next-start selection only; never swap APIs underneath a live device.
struct BlueGraphicsPreferenceAPI
{
    uint32_t size, version;
    BlueEntityResult(__cdecl* Read)(const wchar_t* path, uint32_t* backend);
    BlueEntityResult(__cdecl* Write)(const wchar_t* path, uint32_t backend);
};
