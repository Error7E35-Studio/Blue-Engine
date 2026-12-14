// Copyright (c) 2026 Error7E35 Studio (Blue Engine contributions).
// See the repository LICENSE.txt for Blue Engine licensing terms.

#pragma once
#include <filesystem>
#include <cstdint>
class CCommand;
void BlueBridge_ConfigureGraphicsPreferences(const std::filesystem::path& gameDirectory);
uint32_t BlueBridge_CurrentGraphicsPreference();
bool BlueBridge_SelectGraphicsPreference(uint32_t backend);
bool BlueBridge_CommitGraphicsPreference(bool showNotice = true);
void BlueBridge_CancelGraphicsPreference();
// 在游戏的下一次 UI 帧显示模态提示，不创建系统消息框。
// Show a modal notice on the next game UI frame, without an OS message box.
void BlueBridge_ShowGraphicsRestartNotice();
uint32_t BlueBridge_GraphicsPreferenceCommand(const CCommand& command, bool trusted);
