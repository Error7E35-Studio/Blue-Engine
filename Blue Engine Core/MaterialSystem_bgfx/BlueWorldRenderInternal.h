// Copyright (c) 2026 Error7E35 Studio
// See the repository LICENSE.txt for Blue Engine licensing terms.

#pragma once
#include <bgfx/bgfx.h>
void BlueWorldRenderInitialize(bgfx::ProgramHandle program, bgfx::ProgramHandle waterProgram, bgfx::ProgramHandle litProgram);
bool BlueDrawWorldMaterials(const float *view, const float *projection);
void BlueWorldRenderShutdown();
void BlueWorldRenderClear();
bgfx::OcclusionQueryHandle BlueActiveOcclusionQuery();
