// Copyright (c) 2026 Error7E35 Studio (Blue Engine contributions).
// See the repository LICENSE.txt for Blue Engine licensing terms.

#pragma once
#include "BlueWorldServiceBinding.h"
#include "../../Blue Engine Core/Engine/BlueScreenNoticeAPI.h"
#include "tier0/dbg.h"
#include "con_nprint.h"
#include <algorithm>
#include <cmath>
#include <cstdarg>
#include <cstdio>

namespace BlueSource
{
    inline const BlueScreenNoticeAPI& ScreenNoticeAPI()
    {
        const auto& api=BlueWorldServiceBinding::Acquire<BlueScreenNoticeAPI>("BlueEngine_GetScreenNoticeAPI",1);
        if(!api.Post || !api.Clear)BlueTier0Binding::Fail("Incomplete Engine screen notice API.");
        return api;
    }
    inline void PostSourceScreenNotice(const con_nprint_t& options,const char* format,va_list arguments)
    {
        if(!format || options.index<0 || options.index>=1024 || !std::isfinite(options.time_to_live))return;
        char text[2048]{};const int n=std::vsnprintf(text,sizeof(text),format,arguments);
        if(n<0 || n>=int(sizeof(text)))
        {BlueTier0Binding::Get().WriteText(BlueTier0LogLevel::Warning,"Con_NPrintf","Notification exceeds the 2047-byte limit or formatting failed.");return;}
        BlueScreenNotice notice{};notice.size=sizeof(notice);notice.line=uint32_t(options.index);
        notice.flags=options.fixed_width_font?1u:0u;notice.seconds=options.time_to_live;notice.text=text;
        for(int i=0;i<3;++i)
        {
            if(!std::isfinite(options.color[i]))return;
            notice.color[i]=(std::max)(0.0f,(std::min)(1.0f,options.color[i]));
        }
        if(ScreenNoticeAPI().Post(&notice)!=BlueEntityResult::Ok)
            BlueTier0Binding::Get().WriteText(BlueTier0LogLevel::Warning,"Con_NPrintf","Engine rejected screen notification.");
    }
}
