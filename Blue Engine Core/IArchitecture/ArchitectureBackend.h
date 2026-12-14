// Copyright (c) 2026 Error7E35 Studio
// See the repository LICENSE.txt for Blue Engine licensing terms.

#pragma once

#include "IArchitecture.h"

namespace Blue::Architecture::Detail
{
    // Internal platform boundary / 内部平台边界
    // 中文：只有当前目标架构的 cpp 返回平台实现，其他翻译单元通过条件编译
    // 保持为空。工厂不抛异常；识别失败时上层安装保守的无 SIMD 后端。
    // English: Only the active target translation unit returns an implementation.
    // The factory does not throw; callers install a conservative fallback on failure.
    // 平台实现的唯一内部工厂。返回模块持有的单例，调用方不得 delete。
    // Sole internal factory for the active platform implementation. It returns a
    // module-owned singleton which callers must never delete.
    const IArchitecture* CreatePlatformArchitecture();
}
