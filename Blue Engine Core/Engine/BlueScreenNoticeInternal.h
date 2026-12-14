// Copyright (c) 2026 Error7E35 Studio
// See the repository LICENSE.txt for Blue Engine licensing terms.

#pragma once
#include <cstdint>
#include <vector>
struct BlueScreenNoticeDraw
{
    uint32_t line,flags;
    float color[3];
    char text[2048];
};
// Engine-internal only. Called once per render frame; only visible one-shots are consumed.
std::vector<BlueScreenNoticeDraw> BlueTakeScreenNotices(uint32_t visibleLines) noexcept;
void BlueResetScreenNotices();
