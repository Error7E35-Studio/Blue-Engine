// Copyright (c) 2026 Error7E35 Studio
// See the repository LICENSE.txt for Blue Engine licensing terms.

#include "BlueDeviceEventsAPI.h"
#include <map>
#include <thread>
namespace
{
using R = BlueEntityResult;
struct Observer
{
    BlueDeviceObserver callback;
    void *user;
};
std::map<uint64_t, Observer> observers;
uint64_t next = 1;
bool dispatching = false;
const auto owner = std::this_thread::get_id();
BlueDeviceEventInfo latest{sizeof(latest), BlueDeviceEvent::BeforeShutdown, 0, 0, 0, 0};
R __cdecl Subscribe(BlueDeviceObserver callback, void *user, uint64_t *output)
{
    if (owner != std::this_thread::get_id())
        return R::WrongThread;
    if (!callback || !output)
        return R::InvalidArgument;
    *output = 0;
    if (dispatching)
        return R::NotReady;
    if (!next)
        return R::AllocationFailed;
    try
    {
        const auto id = next++;
        observers.emplace(id, Observer{callback, user});
        *output = id;
        return R::Ok;
    }
    catch (...)
    {
        return R::AllocationFailed;
    }
}
R __cdecl Unsubscribe(uint64_t id)
{
    if (owner != std::this_thread::get_id())
        return R::WrongThread;
    if (dispatching)
        return R::NotReady;
    return observers.erase(id) ? R::Ok : R::InvalidHandle;
}
R __cdecl Read(BlueDeviceEventInfo *out)
{
    if (owner != std::this_thread::get_id())
        return R::WrongThread;
    if (!out || out->size != sizeof(*out))
        return R::InvalidArgument;
    *out = latest;
    return R::Ok;
}
const BlueDeviceEventsAPI api{sizeof(api), 1, Subscribe, Unsubscribe, Read};
} // namespace
BlueEntityResult BluePublishDeviceEvent(BlueDeviceEvent event, uint32_t width, uint32_t height,
                                        uint32_t vertexLayoutChanged)
{
    if (owner != std::this_thread::get_id())
        return R::WrongThread;
    if (dispatching)
        return R::NotReady;
    if (uint32_t(event) < 1 || uint32_t(event) > 4 || vertexLayoutChanged > 1)
        return R::InvalidArgument;
    const BlueDeviceEventInfo notification{sizeof(notification), event, width, height, vertexLayoutChanged,
                                           latest.sequence + 1};
    dispatching = true;
    struct Reset
    {
        ~Reset()
        {
            dispatching = false;
        }
    } reset;
    for (const auto &[id, observer] : observers)
    {
        R result = R::InternalError;
        try
        {
            result = observer.callback(observer.user, &notification);
        }
        catch (...)
        {
            return R::InternalError;
        }
        if (result != R::Ok)
            return result;
    }
    latest = notification;
    return R::Ok;
}
extern "C" __declspec(dllexport)
const BlueDeviceEventsAPI *__cdecl BlueEngine_GetDeviceEventsAPI(uint32_t version, uint32_t size)
{
    return version == 1 && size == sizeof(api) ? &api : nullptr;
}
