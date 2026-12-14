// Copyright (c) 2026 Error7E35 Studio
// See the repository LICENSE.txt for Blue Engine licensing terms.

#pragma once
#include <cstdint>
// Legacy renderer interface / 旧版渲染器接口
// 中文：本接口没有错误返回、Resize 或世界网格提交，不能满足当前运行时。
// 矩阵指针只在调用期间借用且至少包含 16 个 float；活动代码使用 ../IRenderer.h。
// English: This historical interface lacks failure reporting, resize, and world
// submission. Matrix pointers are borrowed for one call and contain 16 floats.


class IRenderer
{
public:
    virtual void Init(void* window, uint32_t w, uint32_t h) = 0;
    virtual void BeginFrame() = 0;
	virtual void SetCameraMatrices(const float* view, const float* proj) = 0;
    virtual void EndFrame() = 0;
    virtual void Shutdown() = 0;

    virtual ~IRenderer() = default;
};
