// Copyright (c) 2026 Error7E35 Studio
// See the repository LICENSE.txt for Blue Engine licensing terms.

#include "BlueSimulationClockAPI.h"
#include "BlueWorldServicesInternal.h"
#include <cmath>
#include <limits>
#include <mutex>
#include <unordered_map>
#include <algorithm>
namespace
{
    using R=BlueEntityResult;
    struct Clock{double interval=0,debt=0,real=0;uint64_t ticks=0,frame=0;};
    struct Registry{std::mutex mutex;uint64_t next=1;bool benchmark=false;std::unordered_map<uint64_t,Clock> clocks;};
    Registry& Store(){static Registry r;return r;}
    template<class F>R Call(F&& f)
    {
        try{std::lock_guard<std::mutex> lock(Store().mutex);return f();}
        catch(const std::bad_alloc&){return R::AllocationFailed;}
        catch(...){return R::InternalError;}
    }
    R __cdecl Create(double interval,uint64_t* output)
    {
        if(!output || !std::isfinite(interval) || interval<0.001 || interval>1)return R::InvalidArgument;*output=0;
        return Call([&]{if(Store().next==(std::numeric_limits<uint64_t>::max)())return R::InternalError;
            const auto id=Store().next;Clock c;c.interval=interval;Store().clocks.emplace(id,c);++Store().next;*output=id;return R::Ok;});
    }
    R __cdecl Destroy(uint64_t id){return Call([&]{return Store().clocks.erase(id)?R::Ok:R::InvalidHandle;});}
    R __cdecl Advance(uint64_t id,double elapsed,uint32_t simulating,BlueSimulationStep* output)
    {
        if(!output || output->size!=sizeof(*output) || !std::isfinite(elapsed) || elapsed<0 || elapsed>3600 || simulating>1)return R::InvalidArgument;
        return Call([&]{auto i=Store().clocks.find(id);if(i==Store().clocks.end())return R::InvalidHandle;
            auto next=i->second;if(next.frame==UINT64_MAX || !std::isfinite(next.real+elapsed))return R::InternalError;
            ++next.frame;next.real+=elapsed;uint32_t count=0;
            // Paused wall time must never become simulation debt after resume.
            if(!simulating)next.debt=0;
            else if(Store().benchmark){count=1;next.debt=0;}
            else
            {
                next.debt+=elapsed;
                // Limit each pump, preserving the remainder instead of dropping ticks.
                count=uint32_t((std::min)(64.0,std::floor((next.debt+next.interval*1e-9)/next.interval)));
                next.debt=(std::max)(0.0,next.debt-count*next.interval);
            }
            if(next.ticks>UINT64_MAX-count)return R::InternalError;
            BlueSimulationStep result{};result.size=sizeof(result);result.count=count;result.frame=next.frame;
            result.firstTick=count?next.ticks+1:next.ticks;next.ticks+=count;result.totalTicks=next.ticks;
            result.interval=next.interval;result.realSeconds=next.real;result.remainingSeconds=next.debt;
            // Publish both state and output only after the whole advance validates.
            i->second=next;*output=result;return R::Ok;});
    }
    R __cdecl Benchmark(uint32_t enabled)
    {if(enabled>1)return R::InvalidArgument;return Call([&]{Store().benchmark=enabled!=0;return R::Ok;});}
    const BlueSimulationClockAPI api{sizeof(BlueSimulationClockAPI),1,&Create,&Destroy,&Advance,&Benchmark};
}
BLUE_WORLD_SERVICE_EXPORT const BlueSimulationClockAPI* __cdecl BlueEngine_GetSimulationClockAPI(uint32_t v,uint32_t s)
{return v==api.version && s==api.size?&api:nullptr;}
void BlueResetSimulationClocks(){std::lock_guard<std::mutex> lock(Store().mutex);Store().clocks.clear();Store().benchmark=false;}
