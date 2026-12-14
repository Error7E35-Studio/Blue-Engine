// Copyright (c) 2026 Error7E35 Studio
// See the repository LICENSE.txt for Blue Engine licensing terms.

#pragma once

// Camera state and matrix builder / 相机状态与矩阵构建器
//
// 中文：模块保存单个渲染相机，将 Source 坐标和水平 FOV 转换为 bgfx
// 需要的 view/projection 矩阵。outView/outProj 各至少指向 16 个 float。
// English: This module stores one render camera and converts Source axes plus
// horizontal FOV into bgfx view/projection matrices. outView and outProj each
// provide storage for at least 16 floats.

#include <stdint.h>
#include "CameraTypes.h"

namespace CameraSystem
{
    void Init(uint32_t width, uint32_t height);
    void Resize(uint32_t width, uint32_t height);

    void SetCamera(const Camera& camera);
    const Camera& GetCamera();

    void BuildMatrices(float* outView, float* outProj);
}
