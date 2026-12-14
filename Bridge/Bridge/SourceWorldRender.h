// Copyright (c) 2026 Error7E35 Studio (Blue Engine contributions).
// See the repository LICENSE.txt for Blue Engine licensing terms.

#pragma once
#include "BridgeExport.h"
#include "../../Blue Engine Core/Engine/BlueWorldRenderAPI.h"
#include <stddef.h>
class ContentSystem;
// Source 格式解析只在 Bridge；Engine 收到已展开的通用材质包。
// Only Bridge parses Source formats; Engine receives expanded generic material packets.
BLUE_BRIDGE_API bool BlueBridge_LoadWorldRender(const void *bytes, size_t count,
                                                const ContentSystem *content,
                                                const BlueWorldRenderAPI *render);
