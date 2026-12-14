// Copyright (c) 2026 Error7E35 Studio
// See the repository LICENSE.txt for Blue Engine licensing terms.

#include "BlueScreenNoticeAPI.h"
#include "BlueScreenNoticeInternal.h"
#include "BlueWorldServicesInternal.h"
#include <chrono>
#include <cmath>
#include <cstring>
#include <map>
#include <mutex>
#include <algorithm>

namespace
{
    using Clock=std::chrono::steady_clock;
    struct Entry{BlueScreenNoticeDraw draw{};Clock::time_point expires{};bool once=false;};
    struct Registry{std::mutex mutex;std::map<uint32_t,Entry> lines;};
    Registry& Store(){static Registry r;return r;}
    BlueEntityResult __cdecl Clear(uint32_t line)
    {
        if(line>=1024)return BlueEntityResult::InvalidArgument;
        try{std::lock_guard<std::mutex> lock(Store().mutex);Store().lines.erase(line);return BlueEntityResult::Ok;}
        catch(...){return BlueEntityResult::InternalError;}
    }
    BlueEntityResult __cdecl Post(const BlueScreenNotice* input)
    {
        if(!input || input->size!=sizeof(*input) || input->line>=1024 || input->flags>1 ||
            !std::isfinite(input->seconds) || input->seconds<-1 || (input->seconds<0 && input->seconds!=-1) ||
            input->seconds>86400 || !input->text)return BlueEntityResult::InvalidArgument;
        for(float c:input->color)if(!std::isfinite(c) || c<0 || c>1)return BlueEntityResult::InvalidArgument;
        size_t length=0;while(length<=2047 && input->text[length])++length;
        if(length>2047)return BlueEntityResult::InvalidArgument;
        if(input->seconds==0 || !length)return Clear(input->line);
        try
        {
            Entry pending;pending.draw.line=input->line;pending.draw.flags=input->flags;
            std::copy(input->color,input->color+3,pending.draw.color);
            std::memcpy(pending.draw.text,input->text,length+1);pending.once=input->seconds==-1;
            pending.expires=Clock::now()+std::chrono::duration_cast<Clock::duration>(std::chrono::duration<double>(input->seconds));
            std::lock_guard<std::mutex> lock(Store().mutex);Store().lines.insert_or_assign(input->line,pending);return BlueEntityResult::Ok;
        }
        catch(const std::bad_alloc&){return BlueEntityResult::AllocationFailed;}
        catch(...){return BlueEntityResult::InternalError;}
    }
    const BlueScreenNoticeAPI api{sizeof(BlueScreenNoticeAPI),1,&Post,&Clear};
}
BLUE_WORLD_SERVICE_EXPORT const BlueScreenNoticeAPI* __cdecl BlueEngine_GetScreenNoticeAPI(uint32_t v,uint32_t s)
{return v==api.version && s==api.size?&api:nullptr;}
std::vector<BlueScreenNoticeDraw> BlueTakeScreenNotices(uint32_t visibleLines) noexcept
{
    try
    {
        std::lock_guard<std::mutex> lock(Store().mutex);const auto now=Clock::now();
        for(auto i=Store().lines.begin();i!=Store().lines.end();)
            if(!i->second.once && now>=i->second.expires)i=Store().lines.erase(i);else ++i;
        std::vector<BlueScreenNoticeDraw> output;output.reserve((std::min)(Store().lines.size(),size_t(visibleLines)));
        for(const auto& [line,entry]:Store().lines)if(line<visibleLines)output.push_back(entry.draw);
        // Only consume after the complete snapshot allocation succeeds.
        for(auto i=Store().lines.begin();i!=Store().lines.end();)
            if(i->first<visibleLines && i->second.once)i=Store().lines.erase(i);else ++i;
        return output;
    }
    catch(...){return {};}
}
void BlueResetScreenNotices(){std::lock_guard<std::mutex> lock(Store().mutex);Store().lines.clear();}
