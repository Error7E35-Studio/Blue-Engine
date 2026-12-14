// Copyright (c) 2026 Error7E35 Studio (Blue Engine contributions).
// See the repository LICENSE.txt for Blue Engine licensing terms.

#pragma once
#include "ISourceBridgeCamera.h"
// Legacy concrete bridge / 旧版具体相机桥
// 中文：只拥有一个按值快照，不拥有 Source/Engine 对象。提交覆盖、读取复制、
// Clear 撤销旧帧；仅为旧 view.cpp 兼容保留。
// English: Owns one by-value snapshot and no Source/Engine object. Submission
// replaces, retrieval copies, and Clear invalidates it; retained for compatibility.


class SourceBridgeCamera final : public ISourceBridgeCamera
{
public:
    void SetFromSourceView(
        float x,
        float y,
        float z,
        float pitch,
        float yaw,
        float roll,
        float fov
    ) override;

    bool GetCameraState(SourceBridgeCameraState& outState) override;

    void Clear() override;

private:
    SourceBridgeCameraState m_state{};
};

// 给 Source 的 view.cpp 用
SourceBridgeCamera& GetSourceBridgeCamera();
