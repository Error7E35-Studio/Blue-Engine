// Copyright (c) 2026 Error7E35 Studio
// See the repository LICENSE.txt for Blue Engine licensing terms.

#pragma once
#include <stdint.h>

// 水面只接收通用数值和已上传纹理编号；Source 材质解释留在 Bridge。
// Water receives numeric parameters and uploaded texture IDs; Bridge interprets
// source materials.
struct BlueWaterMaterial {
  uint32_t material, normalTexture, normalFrames, reflectEntities;
  uint32_t environmentTexture, forceCheap;
  float environmentDirectionY, noFresnel, reflectBlend;
  float normalScale[2];
  float frameRate, aboveWater, refractAmount, reflectAmount;
  float refractTint[3], reflectTint[3], fogColor[3];
  float fogStart, fogEnd, scroll[4];
};
struct BlueWaterRenderStatus {
  uint32_t size, materials, planes, submittedSurfaces;
  uint64_t frames;
};
struct BlueWaterRenderAPI {
  uint32_t size, version;
  // Configure 必须在世界场景上传成功后调用；同步复制借用数组。
  // Configure follows a successful world upload and copies the borrowed array
  // synchronously.
  uint32_t(__cdecl *Configure)(const BlueWaterMaterial *, uint32_t count);
  uint32_t(__cdecl *SetTime)(float simulationTime);
  uint32_t(__cdecl *Read)(BlueWaterRenderStatus *);
};
