// Copyright (c) 2026 Error7E35 Studio
// See the repository LICENSE.txt for Blue Engine licensing terms.

#pragma once
#include <bgfx/bgfx.h>
bool BlueBgfxPrepareDevice(bgfx::Init&);
void BlueBgfxDeviceAfterInitialize(bgfx::RendererType::Enum);
void BlueBgfxDeviceBeforeShutdown(bgfx::RendererType::Enum);
void BlueBgfxReleasePreparedDevice(bgfx::RendererType::Enum);
uint32_t BlueBgfxDeviceSampleMask(bgfx::RendererType::Enum);

#include "../Engine/BlueGraphicsAdapterAPI.h"
#include "../Engine/BlueGraphicsDeviceAPI.h"
BlueEntityResult BlueBgfxReadAdapter(BlueGraphicsAdapterInfo*);
BlueEntityResult BlueBgfxReadGraphicsDevice(BlueGraphicsDeviceInfo*);
