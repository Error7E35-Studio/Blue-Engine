// Copyright (c) 2026 Error7E35 Studio (Blue Engine contributions).
// See the repository LICENSE.txt for Blue Engine licensing terms.

#pragma once
#include <filesystem>
#include <cstdint>
class CCommand;
class KeyValues;
struct MaterialSystem_Config_t;

// 0 未处理，1 成功接受，2 已处理但失败；失败不能继续当作未知命令吞掉。
// 0 unhandled, 1 accepted, 2 handled failure; never swallow a recognized failure.
uint32_t BlueBridge_VideoCommand(const CCommand& args, bool trusted);
void BlueBridge_ConfigureVideoSettings(const std::filesystem::path& gameDirectory);
void BlueBridge_PumpVideoSettings();
void BlueBridge_ReadVideoConfig(MaterialSystem_Config_t& config);
bool BlueBridge_RequestVideoConfig(const MaterialSystem_Config_t& config);
bool BlueBridge_RecommendVideoConfig(int dxLevel, KeyValues* output);
bool BlueBridge_SupportsVideoSamples(int samples);
uint32_t BlueBridge_VideoGeneration();
