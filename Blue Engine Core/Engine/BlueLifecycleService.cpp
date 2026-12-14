// Copyright (c) 2026 Error7E35 Studio
// See the repository LICENSE.txt for Blue Engine licensing terms.

#include "BlueLifecycleAPI.h"
#include "BlueWorldServicesInternal.h"
#include <cstring>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <vector>
namespace
{
using R = BlueEntityResult;
struct Observer
{
    BlueLifecycleObserver callback;
    void *context;
};
struct Context
{
    bool enabled = false;
    uint32_t active = 0;
    uint64_t sequence = 0;
    uint32_t lastEvent = 0;
    std::map<uint64_t, Observer> observers;
    std::string document;
    bool hasDocument = false;
};
struct Storage
{
    std::mutex mutex;
    uint64_t next = 1;
    std::map<uint64_t, std::unique_ptr<Context>> contexts;
};
Storage &Store()
{
    static Storage storage;
    return storage;
}
Context *Find(uint64_t id)
{
    auto i = Store().contexts.find(id);
    return i == Store().contexts.end() ? nullptr : i->second.get();
}
template <class F> R Call(F f) noexcept
{
    try
    {
        std::lock_guard<std::mutex> lock(Store().mutex);
        return f();
    }
    catch (const std::bad_alloc &)
    {
        return R::AllocationFailed;
    }
    catch (...)
    {
        return R::InternalError;
    }
}
R __cdecl Create(uint64_t *output)
{
    if (!output)
        return R::InvalidArgument;
    *output = 0;
    return Call([&] {
        if (!Store().next)
            return R::InternalError;
        auto id = Store().next++;
        Store().contexts.emplace(id, std::make_unique<Context>());
        *output = id;
        return R::Ok;
    });
}
R __cdecl Destroy(uint64_t id)
{
    return Call([&] {
        auto *c = Find(id);
        if (!c)
            return R::InvalidHandle;
        if (c->active)
            return R::NotReady;
        Store().contexts.erase(id);
        return R::Ok;
    });
}
R __cdecl Read(uint64_t id, BlueLifecycleStatus *output)
{
    if (!output || output->size != sizeof(*output))
        return R::InvalidArgument;
    return Call([&] {
        auto *c = Find(id);
        if (!c)
            return R::InvalidHandle;
        output->enabled = c->enabled;
        output->observers = uint32_t(c->observers.size());
        output->lastEvent = c->lastEvent;
        output->sequence = c->sequence;
        return R::Ok;
    });
}
R __cdecl Enable(uint64_t id, uint32_t enabled)
{
    if (enabled > 1)
        return R::InvalidArgument;
    return Call([&] {
        auto *c = Find(id);
        if (!c)
            return R::InvalidHandle;
        if (c->active)
            return R::NotReady;
        c->enabled = enabled != 0;
        return R::Ok;
    });
}
R __cdecl Subscribe(uint64_t id, BlueLifecycleObserver callback, void *context, uint64_t *output)
{
    if (!callback || !output)
        return R::InvalidArgument;
    *output = 0;
    return Call([&] {
        auto *c = Find(id);
        if (!c)
            return R::InvalidHandle;
        if (c->active)
            return R::NotReady;
        if (!Store().next)
            return R::InternalError;
        auto token = Store().next++;
        c->observers.emplace(token, Observer{callback, context});
        *output = token;
        return R::Ok;
    });
}
R __cdecl Unsubscribe(uint64_t id, uint64_t token)
{
    return Call([&] {
        auto *c = Find(id);
        if (!c)
            return R::InvalidHandle;
        if (c->active)
            return R::NotReady;
        return c->observers.erase(token) ? R::Ok : R::InvalidHandle;
    });
}
R __cdecl Emit(uint64_t id, BlueLifecycleEvent event)
{
    if (uint32_t(event) < 1 || uint32_t(event) > uint32_t(BlueLifecycleEvent::ToolMessage))
        return R::InvalidArgument;
    std::vector<Observer> observers;
    uint64_t sequence = 0;
    auto result = Call([&] {
        auto *c = Find(id);
        if (!c)
            return R::InvalidHandle;
        if (c->active)
            return R::NotReady;
        if (c->enabled)
            for (const auto &[token, observer] : c->observers)
                observers.push_back(observer);
        ++c->sequence;
        c->lastEvent = uint32_t(event);
        sequence = c->sequence;
        ++c->active;
        return R::Ok;
    });
    if (result != R::Ok)
        return result;
    // 不持有核心锁调用扩展，允许观察者读取真实状态；拒绝递归发出事件。
    // Call outside the core lock so observers can query state; reject recursive emission.
    for (const auto &observer : observers)
    {
        try
        {
            observer.callback(observer.context, event, sequence);
        }
        catch (...)
        {
            result = R::InternalError;
        }
    }
    auto finish = Call([&] {
        auto *c = Find(id);
        if (!c)
            return R::InvalidHandle;
        --c->active;
        return R::Ok;
    });
    return result != R::Ok ? result : finish;
}
R __cdecl SetDocument(uint64_t id, const char *text)
{
    if (!text)
        return R::InvalidArgument;
    size_t size = 0;
    while (size <= 16 * 1024 * 1024 && text[size])
        ++size;
    if (size > 16 * 1024 * 1024)
        return R::InvalidArgument;
    return Call([&] {
        auto *c = Find(id);
        if (!c)
            return R::InvalidHandle;
        if (c->active)
            return R::NotReady;
        std::string value(text, size);
        c->document = std::move(value);
        c->hasDocument = true;
        return R::Ok;
    });
}
R __cdecl ReadDocument(uint64_t id, char *output, uint32_t capacity, uint32_t *required)
{
    if (!required || (!output && capacity))
        return R::InvalidArgument;
    *required = 0;
    return Call([&] {
        auto *c = Find(id);
        if (!c)
            return R::InvalidHandle;
        if (!c->enabled || !c->hasDocument)
            return R::NotReady;
        *required = uint32_t(c->document.size() + 1);
        if (capacity < *required)
            return R::BufferTooSmall;
        std::memcpy(output, c->document.c_str(), *required);
        return R::Ok;
    });
}
const BlueLifecycleAPI api{sizeof(BlueLifecycleAPI),
                           1,
                           Create,
                           Destroy,
                           Read,
                           Enable,
                           Subscribe,
                           Unsubscribe,
                           Emit,
                           SetDocument,
                           ReadDocument};
} // namespace
BLUE_WORLD_SERVICE_EXPORT const BlueLifecycleAPI *__cdecl BlueEngine_GetLifecycleAPI(uint32_t version,
                                                                                     uint32_t size)
{
    return version == 1 && size == sizeof(api) ? &api : nullptr;
}
