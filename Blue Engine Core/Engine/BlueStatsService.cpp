// Copyright (c) 2026 Error7E35 Studio
// See the repository LICENSE.txt for Blue Engine licensing terms.

#include "BlueStatsAPI.h"
#include "BlueWorldServicesInternal.h"
#define WIN32_LEAN_AND_MEAN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <Windows.h>
#include <algorithm>
#include <cstring>
#include <deque>
#include <filesystem>
#include <memory>
#include <mutex>
#include <random>
#include <string>
#include <thread>
#include <unordered_map>
#include <vector>
namespace
{
using R = BlueEntityResult;
struct Record
{
    uint64_t sequence;
    uint32_t version;
    std::string map;
    std::vector<uint8_t> bytes;
};
struct Context
{
    std::thread::id thread = std::this_thread::get_id();
    std::filesystem::path root;
    bool initialized = false, enabled = false, hdr = false, cafe = false, busy = false;
    BlueStatsSink sink = nullptr;
    void *user = nullptr;
    uint64_t next = 1, delivered = 0;
    std::string identity;
    std::deque<std::shared_ptr<Record>> records;
    uint64_t queuedBytes = 0;
};
std::mutex mutex;
uint64_t next = 1;
std::unordered_map<uint64_t, std::shared_ptr<Context>> contexts;
std::shared_ptr<Context> Get(uint64_t id)
{
    auto it = contexts.find(id);
    return it == contexts.end() ? nullptr : it->second;
}
template <class F> R With(uint64_t id, F &&fn)
{
    try
    {
        std::lock_guard lock(mutex);
        auto c = Get(id);
        if (!c)
            return R::InvalidHandle;
        if (c->thread != std::this_thread::get_id())
            return R::WrongThread;
        return fn(*c);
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
R __cdecl Create(const char *root, uint64_t *out)
{
    if (!root || !out || !*root)
        return R::InvalidArgument;
    *out = 0;
    try
    {
        std::string value = root;
        if (value.size() > 32000)
            return R::InvalidArgument;
        auto c = std::make_shared<Context>();
        c->root = std::filesystem::path(
            std::u8string(reinterpret_cast<const char8_t *>(value.data()), value.size()));
        if (!c->root.is_absolute())
            return R::InvalidArgument;
        std::lock_guard lock(mutex);
        if (next == UINT64_MAX)
            return R::AllocationFailed;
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
    auto result = With(id, [](Context &c) { return c.busy ? R::NotReady : R::Ok; });
    if (result == R::Ok)
    {
        std::lock_guard lock(mutex);
        contexts.erase(id);
    }
    return result;
}
R __cdecl Initialize(uint64_t id)
{
    return With(id, [](Context &c) {
        c.initialized = true;
        return R::Ok;
    });
}
R __cdecl Configure(uint64_t id, uint32_t enabled, uint32_t hdr, uint32_t cafe)
{
    if (enabled > 1 || hdr > 1 || cafe > 1)
        return R::InvalidArgument;
    return With(id, [&](Context &c) {
        if (c.busy)
            return R::NotReady;
        c.enabled = enabled != 0;
        c.hdr = hdr != 0;
        c.cafe = cafe != 0;
        if (!enabled)
        {
            c.records.clear();
            c.queuedBytes = 0;
        }
        return R::Ok;
    });
}
R __cdecl SetSink(uint64_t id, BlueStatsSink sink, void *user)
{
    return With(id, [&](Context &c) {
        if (c.busy)
            return R::NotReady;
        c.sink = sink;
        c.user = user;
        return R::Ok;
    });
}
R __cdecl Status(uint64_t id, BlueStatsStatus *out)
{
    if (!out || out->size != sizeof(*out))
        return R::InvalidArgument;
    return With(id, [&](Context &c) {
        BlueStatsStatus s{};
        s.size = sizeof(s);
        s.initialized = c.initialized;
        s.enabled = c.enabled;
        s.hdr = c.hdr;
        s.cyberCafe = c.cafe;
        s.pending = uint32_t(c.records.size());
        s.delivered = c.delivered;
        *out = s;
        return R::Ok;
    });
}
R Deliver(uint64_t id, const std::shared_ptr<Record> &record, uint32_t *delivered)
{
    std::shared_ptr<Context> context;
    BlueStatsSink sink = nullptr;
    void *user = nullptr;
    {
        std::lock_guard lock(mutex);
        context = Get(id);
        if (!context)
            return R::InvalidHandle;
        if (context->busy)
            return R::NotReady;
        if (!context->sink)
            return R::Ok;
        context->busy = true;
        sink = context->sink;
        user = context->user;
    }
    BlueStatsPacket packet{sizeof(packet),   record->version,     uint32_t(record->bytes.size()),
                           record->sequence, record->map.c_str(), record->bytes.data()};
    uint32_t accepted = 0;
    try
    {
        accepted = sink(user, &packet);
    }
    catch (...)
    {
        accepted = 0;
    }
    {
        std::lock_guard lock(mutex);
        context->busy = false;
        if (accepted == 1)
        {
            std::erase(context->records, record);
            context->queuedBytes -= record->bytes.size();
            ++context->delivered;
            *delivered = 1;
        }
    }
    return R::Ok;
}
R __cdecl Submit(uint64_t id, const BlueStatsPacket *packet, uint32_t *delivered)
{
    if (!packet || packet->size != sizeof(*packet) || !delivered || packet->byteCount > 16u * 1024u * 1024u ||
        (packet->byteCount && !packet->data) || !packet->map)
        return R::InvalidArgument;
    *delivered = 0;
    std::shared_ptr<Record> record;
    auto result = With(id, [&](Context &c) {
        if (!c.initialized || !c.enabled || c.busy)
            return R::NotReady;
        if (c.records.size() >= 128 || c.queuedBytes + packet->byteCount > 64u * 1024u * 1024u)
            return R::NotReady;
        std::string map = packet->map;
        if (map.size() > 255 || c.next == UINT64_MAX)
            return R::InvalidArgument;
        auto pending = std::make_shared<Record>();
        pending->sequence = c.next;
        pending->version = packet->version;
        pending->map = std::move(map);
        if (packet->byteCount)
            pending->bytes.assign(static_cast<const uint8_t *>(packet->data),
                                  static_cast<const uint8_t *>(packet->data) + packet->byteCount);
        c.records.push_back(pending);
        ++c.next;
        c.queuedBytes += packet->byteCount;
        record = std::move(pending);
        return R::Ok;
    });
    if (result != R::Ok)
        return result;
    return Deliver(id, record, delivered);
}
R __cdecl Retry(uint64_t id, uint32_t *delivered)
{
    if (!delivered)
        return R::InvalidArgument;
    *delivered = 0;
    std::shared_ptr<Record> record;
    auto result = With(id, [&](Context &c) {
        if (!c.initialized || !c.enabled || c.busy || c.records.empty())
            return R::NotReady;
        record = c.records.front();
        return R::Ok;
    });
    return result == R::Ok ? Deliver(id, record, delivered) : result;
}
bool ReadIdentity(const std::filesystem::path &file, std::string &out)
{
    HANDLE h = CreateFileW(file.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING,
                           FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h == INVALID_HANDLE_VALUE)
        return false;
    char data[33]{};
    DWORD got = 0;
    bool ok = ::ReadFile(h, data, 33, &got, nullptr) != 0;
    CloseHandle(h);
    if (!ok || got != 32)
        return false;
    for (char c : std::string(data, 32))
        if (!((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f')))
            return false;
    out.assign(data, 32);
    return true;
}
R __cdecl Identity(uint64_t id, char *out, uint32_t capacity)
{
    if (!out || capacity < 33)
        return R::BufferTooSmall;
    return With(id, [&](Context &c) {
        if (c.identity.empty())
        {
            // 只有真正请求 ID 时才写入本地匿名标识；不收集 Steam 身份。
            // Persist a random local identity lazily; never derive it from Steam credentials.
            std::filesystem::create_directories(c.root);
            auto file = c.root / L"anonymous-id.txt";
            if (!ReadIdentity(file, c.identity))
            {
                std::random_device random;
                std::string value;
                const char hex[] = "0123456789abcdef";
                for (int i = 0; i < 32; ++i)
                    value += hex[random() & 15u];
                HANDLE h = CreateFileW(file.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_NEW,
                                       FILE_ATTRIBUTE_NORMAL, nullptr);
                if (h == INVALID_HANDLE_VALUE)
                {
                    if (!ReadIdentity(file, c.identity))
                        return R::InternalError;
                }
                else
                {
                    DWORD written = 0;
                    bool ok = ::WriteFile(h, value.data(), 32, &written, nullptr) && written == 32 &&
                              FlushFileBuffers(h);
                    CloseHandle(h);
                    if (!ok)
                    {
                        DeleteFileW(file.c_str());
                        return R::InternalError;
                    }
                    c.identity = std::move(value);
                }
            }
        }
        memcpy(out, c.identity.c_str(), 33);
        return R::Ok;
    });
}
R __cdecl ReadPending(uint64_t id, uint32_t index, BlueStatsRecord *out, void *bytes, uint32_t capacity,
                      uint32_t *needed)
{
    if (!out || out->size != sizeof(*out) || !needed || (capacity && !bytes))
        return R::InvalidArgument;
    return With(id, [&](Context &c) {
        if (index >= c.records.size())
            return R::NotReady;
        const auto &r = *c.records[index];
        *needed = uint32_t(r.bytes.size());
        if (capacity < r.bytes.size())
            return R::BufferTooSmall;
        BlueStatsRecord result{};
        result.size = sizeof(result);
        result.version = r.version;
        result.sequence = r.sequence;
        result.byteCount = uint32_t(r.bytes.size());
        memcpy(result.map, r.map.c_str(), r.map.size() + 1);
        if (!r.bytes.empty())
            memcpy(bytes, r.bytes.data(), r.bytes.size());
        *out = result;
        return R::Ok;
    });
}
const BlueStatsAPI api{sizeof(api), 1,      Create, Destroy, Initialize, Configure,
                       SetSink,     Status, Submit, Retry,   Identity,   ReadPending};
} // namespace
BLUE_WORLD_SERVICE_EXPORT const BlueStatsAPI *__cdecl BlueEngine_GetStatsAPI(uint32_t v, uint32_t s)
{
    return v == 1 && s == sizeof(api) ? &api : nullptr;
}
