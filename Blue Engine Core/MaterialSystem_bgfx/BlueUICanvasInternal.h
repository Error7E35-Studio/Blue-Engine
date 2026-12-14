// Copyright (c) 2026 Error7E35 Studio
// See the repository LICENSE.txt for Blue Engine licensing terms.

#pragma once
// 仅由 bgfx 渲染线程调用。/ Called only by the bgfx owner thread.
bool BlueUIInitializeGPU();
void BlueUISetViewport(unsigned int width, unsigned int height);
void BlueUIRenderGPU(unsigned int width, unsigned int height);
void BlueUIShutdownGPU();
