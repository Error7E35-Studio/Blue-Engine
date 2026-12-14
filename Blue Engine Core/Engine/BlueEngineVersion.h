// Copyright (c) 2026 Error7E35 Studio
// See the repository LICENSE.txt for Blue Engine licensing terms.

#pragma once

// Blue Engine release identity / Blue Engine 发布标识
//
// Keep every user-visible component on one version source. The numeric build
// uses YYMMDD.sequence so local Developer Beta packages remain sortable.
// 所有用户可见组件共用此版本源；构建号为 xxxxx.序号。
#define BLUE_ENGINE_VERSION_MAJOR 2
#define BLUE_ENGINE_VERSION_MINOR 5
#define BLUE_ENGINE_VERSION_CHANNEL "Developer Beta"
#define BLUE_ENGINE_VERSION_BUILD "29235.1000"

#define BLUE_ENGINE_VERSION_STRING "3"
#define BLUE_ENGINE_PRODUCT_NAME "Blue Engine"
#define BLUE_ENGINE_WINDOW_TITLE \
    BLUE_ENGINE_PRODUCT_NAME " " BLUE_ENGINE_VERSION_CHANNEL " " BLUE_ENGINE_VERSION_STRING
#define BLUE_ENGINE_DISPLAY_VERSION \
    BLUE_ENGINE_WINDOW_TITLE " - Hoshino  build: " BLUE_ENGINE_VERSION_BUILD

