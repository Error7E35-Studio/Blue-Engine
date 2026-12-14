// Copyright (c) 2026 Error7E35 Studio
// See the repository LICENSE.txt for Blue Engine licensing terms.

#include "BlueServerExtensionAPI.h"
#include "BlueWorldServicesInternal.h"
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstring>
#include <memory>
#include <mutex>
#include <thread>
#include <unordered_map>
#include <unordered_set>
#include <vector>
extern "C" const BlueGameHostAPI *__cdecl BlueEngine_GetGameHostAPI(uint32_t, uint32_t);
namespace
{
using R = BlueEntityResult;
using Clock = std::chrono::steady_clock;
struct Query
{
    uint64_t client, owner;
};
struct Dialog
{
    BluePluginDialog value;
    Clock::time_point expires;
};
struct Context
{
    uint64_t host = 0, serial = 1;
    std::thread::id thread = std::this_thread::get_id();
    std::unordered_set<uint64_t> owners;
    std::vector<uint64_t> stack;
    std::unordered_map<int32_t, Query> queries;
    std::unordered_map<uint64_t, Dialog> dialogs;
};
std::mutex mutex;
uint64_t next = 1, nextOwner = 1;
std::unordered_map<uint64_t, std::unique_ptr<Context>> contexts;
const BlueGameHostAPI &Hosts()
{
    return *BlueEngine_GetGameHostAPI(1, sizeof(BlueGameHostAPI));
}
bool Client(Context &c, uint64_t token)
{
    BlueGameHostInfo host{};
    host.size = sizeof(host);
    if (Hosts().ReadHost(c.host, &host) != R::Ok)
        return false;
    for (uint32_t i = 0; i < host.maxClients; ++i)
    {
        BlueHostClientInfo info{};
        info.size = sizeof(info);
        if (Hosts().ReadClient(c.host, i, &info) == R::Ok && info.client == token)
            return (info.flags & BLUE_HOST_CLIENT_LOCAL) && !(info.flags & BLUE_HOST_CLIENT_FAKE);
    }
    return false;
}
template <class F> R With(uint64_t id, F &&fn)
{
    try
    {
        std::lock_guard lock(mutex);
        auto it = contexts.find(id);
        if (it == contexts.end())
            return R::InvalidHandle;
        if (it->second->thread != std::this_thread::get_id())
            return R::WrongThread;
        return fn(*it->second);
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
R __cdecl Create(uint64_t host, uint64_t *out)
{
    if (!out)
        return R::InvalidArgument;
    *out = 0;
    BlueGameHostInfo info{};
    info.size = sizeof(info);
    if (Hosts().ReadHost(host, &info) != R::Ok)
        return R::InvalidHandle;
    try
    {
        std::lock_guard lock(mutex);
        if (next == UINT64_MAX)
            return R::AllocationFailed;
        auto c = std::make_unique<Context>();
        c->host = host;
        auto id = next++;
        contexts.emplace(id, std::move(c));
        *out = id;
        return R::Ok;
    }
    catch (...)
    {
        return R::AllocationFailed;
    }
}
R __cdecl Destroy(uint64_t id)
{
    auto r = With(id, [](Context &c) { return c.stack.empty() ? R::Ok : R::NotReady; });
    if (r == R::Ok)
    {
        std::lock_guard lock(mutex);
        contexts.erase(id);
    }
    return r;
}
R __cdecl Register(uint64_t id, uint64_t *out)
{
    if (!out)
        return R::InvalidArgument;
    return With(id, [&](Context &c) {
        if (nextOwner == UINT64_MAX)
            return R::AllocationFailed;
        auto token = nextOwner++;
        c.owners.insert(token);
        *out = token;
        return R::Ok;
    });
}
R __cdecl Unregister(uint64_t id, uint64_t owner)
{
    return With(id, [&](Context &c) {
        if (!c.owners.contains(owner))
            return R::InvalidHandle;
        if (std::find(c.stack.begin(), c.stack.end(), owner) != c.stack.end())
            return R::NotReady;
        c.owners.erase(owner);
        for (auto &q : c.queries)
            if (q.second.owner == owner)
                q.second.owner = 0;
        std::erase_if(c.dialogs, [&](auto &d) { return d.second.value.owner == owner; });
        return R::Ok;
    });
}
R __cdecl Enter(uint64_t id, uint64_t owner)
{
    return With(id, [&](Context &c) {
        if (!c.owners.contains(owner))
            return R::InvalidHandle;
        c.stack.push_back(owner);
        return R::Ok;
    });
}
R __cdecl Leave(uint64_t id, uint64_t owner)
{
    return With(id, [&](Context &c) {
        if (c.stack.empty() || c.stack.back() != owner)
            return R::InvalidArgument;
        c.stack.pop_back();
        return R::Ok;
    });
}
R __cdecl Current(uint64_t id, uint64_t *out)
{
    if (!out)
        return R::InvalidArgument;
    return With(id, [&](Context &c) {
        *out = c.stack.empty() ? 0 : c.stack.back();
        return R::Ok;
    });
}
R __cdecl BindQuery(uint64_t id, int32_t cookie, uint64_t client, uint64_t owner)
{
    return With(id, [&](Context &c) {
        if (cookie < 0 || !c.owners.contains(owner) || !Client(c, client) || c.queries.contains(cookie))
            return R::InvalidArgument;
        if (c.queries.size() >= 4096)
            return R::NotReady;
        c.queries.emplace(cookie, Query{client, owner});
        return R::Ok;
    });
}
R __cdecl TakeQuery(uint64_t id, int32_t cookie, uint64_t client, uint64_t *owner)
{
    if (!owner)
        return R::InvalidArgument;
    return With(id, [&](Context &c) {
        auto it = c.queries.find(cookie);
        if (it == c.queries.end())
            return R::NotReady;
        if (it->second.client != client || !Client(c, client))
        {
            c.queries.erase(it);
            return R::InvalidHandle;
        }
        *owner = it->second.owner;
        c.queries.erase(it);
        return R::Ok;
    });
}
bool ValidText(const char *s, size_t n)
{
    return memchr(s, 0, n) != nullptr;
}
R __cdecl Post(uint64_t id, const BluePluginDialog *dialog)
{
    if (!dialog || dialog->size != sizeof(*dialog) || dialog->type > 4 || dialog->optionCount > 16 ||
        !std::isfinite(dialog->seconds) || dialog->seconds <= 0 || dialog->seconds > 200)
        return R::InvalidArgument;
    if (!ValidText(dialog->title, sizeof(dialog->title)) ||
        !ValidText(dialog->message, sizeof(dialog->message)))
        return R::InvalidArgument;
    for (float c : dialog->color)
        if (!std::isfinite(c) || c < 0 || c > 1)
            return R::InvalidArgument;
    for (uint32_t i = 0; i < dialog->optionCount; ++i)
        if (!ValidText(dialog->options[i].label, 256) || !ValidText(dialog->options[i].command, 512))
            return R::InvalidArgument;
    return With(id, [&](Context &c) {
        if (!Client(c, dialog->client) || (dialog->owner && !c.owners.contains(dialog->owner)))
            return R::InvalidHandle;
        auto old = c.dialogs.find(dialog->client);
        if (old != c.dialogs.end() && old->second.expires > Clock::now() &&
            old->second.value.priority < dialog->priority)
            return R::NotReady;
        if (c.serial == UINT64_MAX)
            return R::AllocationFailed;
        Dialog pending{};
        pending.value = *dialog;
        pending.value.serial = c.serial++;
        pending.value.displayed = 0;
        pending.expires = Clock::now() + std::chrono::duration_cast<Clock::duration>(
                                             std::chrono::duration<double>(dialog->seconds));
        c.dialogs.insert_or_assign(dialog->client, std::move(pending));
        return R::Ok;
    });
}
R __cdecl ReadDialog(uint64_t id, uint64_t client, BluePluginDialog *out)
{
    if (!out || out->size != sizeof(*out))
        return R::InvalidArgument;
    return With(id, [&](Context &c) {
        auto it = c.dialogs.find(client);
        if (it == c.dialogs.end())
            return R::NotReady;
        if (!Client(c, client) || it->second.expires <= Clock::now())
        {
            c.dialogs.erase(it);
            return R::NotReady;
        }
        *out = it->second.value;
        return R::Ok;
    });
}
R __cdecl Mark(uint64_t id, uint64_t client, uint64_t serial)
{
    return With(id, [&](Context &c) {
        auto it = c.dialogs.find(client);
        if (it == c.dialogs.end() || it->second.value.serial != serial || !Client(c, client) ||
            it->second.expires <= Clock::now())
            return R::NotReady;
        it->second.value.displayed = 1;
        return R::Ok;
    });
}
R __cdecl Choose(uint64_t id, uint64_t client, uint64_t serial, uint32_t option, char *out, uint32_t capacity)
{
    return With(id, [&](Context &c) {
        auto it = c.dialogs.find(client);
        if (it == c.dialogs.end() || !Client(c, client))
            return R::NotReady;
        auto &d = it->second.value;
        if (d.type != 1 || !d.displayed || d.serial != serial || it->second.expires <= Clock::now() ||
            option >= d.optionCount)
            return R::InvalidArgument;
        size_t bytes = strlen(d.options[option].command) + 1;
        if (!out || capacity < bytes)
            return R::BufferTooSmall;
        memcpy(out, d.options[option].command, bytes);
        c.dialogs.erase(it);
        return R::Ok;
    });
}
R __cdecl Reset(uint64_t id)
{
    return With(id, [](Context &c) {
        c.queries.clear();
        c.dialogs.clear();
        return R::Ok;
    });
}
const BlueServerExtensionAPI api{sizeof(api), 1,     Create,  Destroy,   Register,  Unregister,
                                 Enter,       Leave, Current, BindQuery, TakeQuery, Post,
                                 ReadDialog,  Mark,  Choose,  Reset};
} // namespace
BLUE_WORLD_SERVICE_EXPORT const BlueServerExtensionAPI *__cdecl BlueEngine_GetServerExtensionAPI(uint32_t v,
                                                                                                 uint32_t s)
{
    return v == 1 && s == sizeof(api) ? &api : nullptr;
}
