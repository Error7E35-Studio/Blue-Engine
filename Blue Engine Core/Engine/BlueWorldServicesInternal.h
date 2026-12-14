// Copyright (c) 2026 Error7E35 Studio
// See the repository LICENSE.txt for Blue Engine licensing terms.

#pragma once

#if defined(_WIN32)
#define BLUE_WORLD_SERVICE_EXPORT extern "C" __declspec(dllexport)
#else
#define BLUE_WORLD_SERVICE_EXPORT extern "C"
#endif

// Internal lifecycle hooks. Never shared with game or adapter modules.
void BlueResetSpatialPartitions();
void BlueResetVisibilityWorlds();
void BlueResetGameHosts();
void BlueResetCueCatalogs();
void BlueResetModelCatalogs();
void BlueResetSequenceCatalogs();
void BlueResetScreenNotices();
void BlueResetCaptionCatalogs();

// Stop native simulation clocks during Engine shutdown.
void BlueResetSimulationClocks();

// Stop message queues before destroying the host registry.
void BlueResetClientMessages();

// Bridge releases opaque resources before unloading their owners.
void BlueResetResourceCaches();
void BlueResetResourceQueues();

void BlueResetTransmitContexts();
void BlueResetPlatformInput();

void BlueTickAudio();
void BlueResetAudio();

void BlueResetServerControls();

// 静态道具场景的内部关闭钩子。
// Internal shutdown hook for static-prop scenes.
void BlueResetStaticProps();
