// Copyright (c) 2026 Error7E35 Studio (Blue Engine contributions).
// See the repository LICENSE.txt for Blue Engine licensing terms.

#pragma once

#include "SourceBridgeCameraTypes.h"
// Legacy camera abstraction / 旧版相机抽象
// 中文：实现必须按值复制字段，不能保存调用方地址。读取返回 false 时输出不可
// 使用；接口不承诺线程安全，并发访问需要外部锁。
// English: Implementations copy fields and retain no caller pointer. A false read
// leaves output unusable; concurrent access requires external synchronization.

class ISourceBridgeCamera
{
public:
    virtual ~ISourceBridgeCamera() = default;

    virtual void SetFromSourceView(
        float x,
        float y,
        float z,
        float pitch,
        float yaw,
        float roll,
        float fov
    ) = 0;

    virtual bool GetCameraState(SourceBridgeCameraState& outState) = 0;

    virtual void Clear() = 0;
};
