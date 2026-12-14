// Copyright (c) 2026 Error7E35 Studio (Blue Engine contributions).
// See the repository LICENSE.txt for Blue Engine licensing terms.

#pragma once

// 静态链接时不使用 DLL 导入导出。
// Static linkage does not use DLL import/export attributes.
#if defined(BLUE_BRIDGE_STATIC)
#define BLUE_BRIDGE_API

// 编译 Bridge.dll 时导出。
// Export while building Bridge.dll.
#elif defined(BLUE_BRIDGE_EXPORTS)
#define BLUE_BRIDGE_API __declspec(dllexport)

// 使用 Bridge.dll 时导入。
// Import while consuming Bridge.dll.
#else
#define BLUE_BRIDGE_API __declspec(dllimport)
#endif