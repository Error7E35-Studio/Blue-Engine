// Copyright (c) 2026 Error7E35 Studio
// See the repository LICENSE.txt for Blue Engine licensing terms.

#pragma once
#include "BlueScreenNoticeInternal.h"
#include <algorithm>
#include <cstring>
struct BlueScreenNoticeCell
{
    uint16_t x,y;
    uint8_t color;
    char text[2048];
};
inline uint32_t BlueVisibleScreenNoticeLines(uint32_t height)
{const auto rows=height/16;return rows>3?(std::min)(rows-3,1024u):0;}
inline bool BlueBuildScreenNoticeCell(const BlueScreenNoticeDraw& notice,uint32_t width,uint32_t height,BlueScreenNoticeCell& output)
{
    const uint32_t columns=(std::min)(width/8,65535u);
    if(!columns || notice.line>=BlueVisibleScreenNoticeLines(height))return false;
    // 当前 bgfx 调试字体固定 8x16，使用其 16 色调色板；不暴露 bgfx 给 Bridge。
    // This backend uses the fixed 8x16 debug font and nearest palette color.
    static constexpr float palette[16][3]{
        {0,0,0},{0,0,0.667f},{0,0.667f,0},{0,0.667f,0.667f},
        {0.667f,0,0},{0.667f,0,0.667f},{0.667f,0.333f,0},{0.667f,0.667f,0.667f},
        {0.333f,0.333f,0.333f},{0.333f,0.333f,1},{0.333f,1,0.333f},{0.333f,1,1},
        {1,0.333f,0.333f},{1,0.333f,1},{1,1,0.333f},{1,1,1}};
    BlueScreenNoticeCell pending{};float best=100;
    for(uint8_t i=0;i<16;++i)
    {
        float distance=0;for(int axis=0;axis<3;++axis){const float d=notice.color[axis]-palette[i][axis];distance+=d*d;}
        if(distance<best){best=distance;pending.color=i;}
    }
    const auto count=(std::min)(std::strlen(notice.text),size_t(columns>1?columns-1:1));
    const auto length=(std::min)(count,sizeof(pending.text)-1);
    std::memcpy(pending.text,notice.text,length);
    for(size_t i=0;i<length;++i)if(pending.text[i]=='\r' || pending.text[i]=='\n' || pending.text[i]=='\t')pending.text[i]=' ';
    pending.x=uint16_t(columns>length+1?columns-uint32_t(length)-1:0);
    pending.y=uint16_t(notice.line+3);output=pending;return true;
}
