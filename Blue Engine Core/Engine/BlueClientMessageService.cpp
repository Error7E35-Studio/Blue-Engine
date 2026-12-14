// Copyright (c) 2026 Error7E35 Studio
// See the repository LICENSE.txt for Blue Engine licensing terms.

#include "BlueClientMessageAPI.h"
#include "BlueWorldServicesInternal.h"
#include <algorithm>
#include <climits>
#include <chrono>
#include <cmath>
#include <cstring>
#include <deque>
#include <memory>
#include <mutex>
#include <new>
#include <unordered_map>
#include <unordered_set>
#include <vector>

// Engine-internal call to its existing host registry, not a Bridge import.
extern "C" const BlueGameHostAPI* __cdecl BlueEngine_GetGameHostAPI(uint32_t, uint32_t);
namespace
{
    using R = BlueEntityResult;
    constexpr uint64_t QueueBytes = 1024 * 1024, BusBytes = 16 * QueueBytes;
    struct Packet { BlueClientMessage header{}; std::vector<uint8_t> bytes;
        std::chrono::steady_clock::time_point ready; };
    using PacketPtr = std::shared_ptr<const Packet>;
    struct Endpoint
    {
        BlueHostClient client = 0;
        uint64_t bytes = 0;
        std::deque<PacketPtr> packets;
    };
    struct Bus
    {
        BlueGameHost host = 0;
        uint64_t nextEndpoint = 1, nextSequence = 1, nextRequest = 0;
        uint64_t submitted = 0, completed = 0, failed = 0, initialBytes = 0;
        std::unordered_map<uint64_t, Endpoint> endpoints;
        std::deque<PacketPtr> initial;
    };
    struct Storage
    {
        std::mutex mutex;
        uint64_t nextBus = 1;
        std::unordered_map<uint64_t, Bus> buses;
    };
    Storage& Store() { static Storage value; return value; }
    const BlueGameHostAPI& Hosts()
    { return *BlueEngine_GetGameHostAPI(1, sizeof(BlueGameHostAPI)); }
    template<class F> R Call(F&& function) noexcept
    {
        try { std::lock_guard<std::mutex> lock(Store().mutex); return function(); }
        catch (const std::bad_alloc&) { return R::AllocationFailed; }
        catch (...) { return R::InternalError; }
    }
    Bus* Find(uint64_t id)
    { auto i = Store().buses.find(id); return i == Store().buses.end() ? nullptr : &i->second; }
    R HostAlive(const Bus& bus)
    { BlueGameHostInfo info{}; info.size = sizeof(info); return Hosts().ReadHost(bus.host, &info); }
    R Client(const Bus& bus, uint64_t id)
    {
        BlueGameHostInfo host{}; host.size = sizeof(host);
        const auto status = Hosts().ReadHost(bus.host, &host);
        if (status != R::Ok) return status;
        for (uint32_t slot = 0; slot < host.maxClients; ++slot)
        {
            BlueHostClientInfo info{}; info.size = sizeof(info);
            const auto read = Hosts().ReadClient(bus.host, slot, &info);
            if (read == R::NotReady) continue;
            if (read != R::Ok) return read;
            if (info.client == id)
                return (info.flags & BLUE_HOST_CLIENT_LOCAL) && !(info.flags & BLUE_HOST_CLIENT_FAKE)
                    ? R::Ok : R::NotReady;
        }
        return R::InvalidHandle;
    }
    uint64_t Bytes(const Bus& bus)
    {
        uint64_t bytes = bus.initialBytes;
        for (const auto& p : bus.endpoints) bytes += p.second.bytes;
        return bytes;
    }
    void Prune(Bus& bus)
    {
        for (auto i = bus.endpoints.begin(); i != bus.endpoints.end();)
        {
            if (Client(bus, i->second.client) != R::Ok) i = bus.endpoints.erase(i);
            else ++i;
        }
    }
    R __cdecl Create(uint64_t host, uint64_t* output)
    {
        if (!output) return R::InvalidArgument;
        *output = 0;
        return Call([&] {
            Bus bus; bus.host = host;
            const auto status = HostAlive(bus); if (status != R::Ok) return status;
            if (!Store().nextBus) return R::InternalError;
            const auto id = Store().nextBus;
            Store().buses.emplace(id, std::move(bus)); ++Store().nextBus;
            *output = id; return R::Ok;
        });
    }
    R __cdecl Destroy(uint64_t bus)
    { return Call([&] { return Store().buses.erase(bus) ? R::Ok : R::InvalidHandle; }); }
    R __cdecl Attach(uint64_t id, uint64_t client, uint64_t* output)
    {
        if (!output) return R::InvalidArgument;
        *output = 0;
        return Call([&] {
            auto* bus = Find(id); if (!bus) return R::InvalidHandle;
            const auto status = Client(*bus, client); if (status != R::Ok) return status;
            Prune(*bus);
            for (auto& p : bus->endpoints)
                if (p.second.client == client) { *output = p.first; return R::Ok; }
            if (!bus->nextEndpoint || Bytes(*bus) + bus->initialBytes > BusBytes) return R::NotReady;
            Endpoint endpoint; endpoint.client = client;
            endpoint.packets = bus->initial; endpoint.bytes = bus->initialBytes;
            const auto token = bus->nextEndpoint;
            bus->endpoints.emplace(token, std::move(endpoint)); ++bus->nextEndpoint;
            *output = token; return R::Ok;
        });
    }
    R __cdecl Detach(uint64_t id, uint64_t endpoint)
    {
        return Call([&] { auto* bus = Find(id); if (!bus) return R::InvalidHandle;
            return bus->endpoints.erase(endpoint) ? R::Ok : R::InvalidHandle; });
    }
    R __cdecl Submit(uint64_t id, const BlueClientMessage* input, const void* data,
        const uint64_t* recipients, uint32_t count)
    {
        if (!input || input->size != sizeof(*input) || input->byteCount > 65536 ||
            input->bitCount > 8ull * input->byteCount || input->byteCount != (input->bitCount + 7ull) / 8 ||
            (input->byteCount && !data) || (count && !recipients) || count > 4096 ||
            input->flags & ~(BLUE_MESSAGE_RELIABLE | BLUE_MESSAGE_INITIAL) ||
            !std::memchr(input->schema, 0, sizeof(input->schema)) || !std::isfinite(input->delaySeconds) ||
            input->delaySeconds<0 || input->delaySeconds>3600) return R::InvalidArgument;
        return Call([&] {
            auto* bus = Find(id); if (!bus) return R::InvalidHandle;
            auto status = HostAlive(*bus); if (status != R::Ok) return status;
            std::unordered_set<uint64_t> unique;
            std::vector<uint64_t> targets;
            for (uint32_t n = 0; n < count; ++n)
            {
                if (!unique.insert(recipients[n]).second) continue;
                status = Client(*bus, recipients[n]); if (status != R::Ok) return status;
                uint64_t token = 0;
                for (const auto& p : bus->endpoints) if (p.second.client == recipients[n]) { token = p.first; break; }
                if (!token) return R::NotReady;
                targets.push_back(token);
            }
            if (!bus->nextSequence || bus->submitted == UINT64_MAX) return R::InternalError;
            const uint64_t charge = sizeof(BlueClientMessage) + input->byteCount;
            if (Bytes(*bus) + charge * (targets.size() + !!(input->flags & BLUE_MESSAGE_INITIAL)) > BusBytes)
                return R::NotReady;
            for (auto token : targets)
            {
                const auto& peer = bus->endpoints.at(token);
                if (peer.packets.size() >= 4096 || peer.bytes + charge > QueueBytes) return R::NotReady;
            }
            if ((input->flags & BLUE_MESSAGE_INITIAL) &&
                (bus->initial.size() >= 1024 || bus->initialBytes + charge > QueueBytes)) return R::NotReady;
            auto packet = std::make_shared<Packet>(); packet->header = *input;
            packet->ready=std::chrono::steady_clock::now()+std::chrono::duration_cast<std::chrono::steady_clock::duration>(std::chrono::duration<double>(input->delaySeconds));
            packet->header.sequence = bus->nextSequence;
            if (input->byteCount)
            {
                const auto* bytes = static_cast<const uint8_t*>(data);
                packet->bytes.assign(bytes, bytes + input->byteCount);
                if (input->bitCount % 8) packet->bytes.back() &= uint8_t((1u << (input->bitCount % 8)) - 1);
            }
            // Copy only queue references. Allocation failure cannot publish partial fanout.
            Bus pending = *bus; Prune(pending);
            for (auto token : targets)
            { auto& peer = pending.endpoints.at(token); peer.packets.push_back(packet); peer.bytes += charge; }
            if (input->flags & BLUE_MESSAGE_INITIAL)
            { pending.initial.push_back(packet); pending.initialBytes += charge; }
            ++pending.submitted; ++pending.nextSequence;
            *bus = std::move(pending); return R::Ok;
        });
    }
    R __cdecl Read(uint64_t id, uint64_t token, BlueClientMessage* header,
        void* output, uint32_t capacity, uint32_t* required)
    {
        if (!header || header->size != sizeof(*header) || !required || (capacity && !output)) return R::InvalidArgument;
        return Call([&] {
            auto* bus = Find(id); if (!bus) return R::InvalidHandle;
            auto i = bus->endpoints.find(token); if (i == bus->endpoints.end()) return R::InvalidHandle;
            const auto status = Client(*bus, i->second.client);
            if (status != R::Ok) { bus->endpoints.erase(i); return status; }
            const auto now=std::chrono::steady_clock::now();
            const auto ready=std::find_if(i->second.packets.begin(),i->second.packets.end(),[&](const auto& p){return p->ready<=now;});
            if (ready==i->second.packets.end()) { *required = 0; return R::NotReady; }
            const auto& packet = **ready; *required = packet.header.byteCount;
            if (capacity < *required) return R::BufferTooSmall;
            if (*required) std::memcpy(output, packet.bytes.data(), *required);
            *header = packet.header; return R::Ok;
        });
    }
    R __cdecl Complete(uint64_t id, uint64_t token, uint64_t sequence, uint32_t delivered)
    {
        if (delivered > 1) return R::InvalidArgument;
        return Call([&] {
            auto* bus = Find(id); if (!bus) return R::InvalidHandle;
            auto i = bus->endpoints.find(token); if (i == bus->endpoints.end()) return R::InvalidHandle;
            const auto status = Client(*bus, i->second.client);
            if (status != R::Ok) { bus->endpoints.erase(i); return status; }
            auto& peer = i->second;
            if (peer.packets.empty()) return R::NotReady;
            const auto packet=std::find_if(peer.packets.begin(),peer.packets.end(),[&](const auto& p){return p->header.sequence==sequence;});
            if(packet==peer.packets.end() || (*packet)->ready>std::chrono::steady_clock::now())return R::InvalidArgument;
            const auto& header=(*packet)->header;
            peer.bytes -= sizeof(header) + header.byteCount; peer.packets.erase(packet);
            if (delivered) ++bus->completed; else ++bus->failed;
            return R::Ok;
        });
    }
    R __cdecl Stats(uint64_t id, BlueMessageStats* output)
    {
        if (!output || output->size != sizeof(*output)) return R::InvalidArgument;
        return Call([&] {
            auto* bus = Find(id); if (!bus) return R::InvalidHandle;
            const auto status = HostAlive(*bus); if (status != R::Ok) return status;
            Prune(*bus); BlueMessageStats value{}; value.size = sizeof(value);
            value.endpoints = static_cast<uint32_t>(bus->endpoints.size());
            value.initial = static_cast<uint32_t>(bus->initial.size()); value.bytes = Bytes(*bus);
            value.submitted = bus->submitted; value.completed = bus->completed; value.failed = bus->failed;
            for (const auto& peer : bus->endpoints) value.pending += static_cast<uint32_t>(peer.second.packets.size());
            *output = value; return R::Ok;
        });
    }
    R __cdecl Reset(uint64_t id)
    {
        return Call([&] {
            auto* bus = Find(id); if (!bus) return R::InvalidHandle;
            bus->initial.clear(); bus->initialBytes = 0;
            for (auto& peer : bus->endpoints) { peer.second.packets.clear(); peer.second.bytes = 0; }
            return R::Ok;
        });
    }
    R __cdecl Request(uint64_t id, int32_t* output)
    {
        if (!output) return R::InvalidArgument;
        return Call([&] { auto* bus = Find(id); if (!bus) return R::InvalidHandle;
            const auto status = HostAlive(*bus); if (status != R::Ok) return status;
            if (bus->nextRequest > INT_MAX) return R::NotReady;
            *output = static_cast<int32_t>(bus->nextRequest++); return R::Ok; });
    }
    const BlueClientMessageAPI api{sizeof(BlueClientMessageAPI), 1, &Create, &Destroy, &Attach,
        &Detach, &Submit, &Read, &Complete, &Stats, &Reset, &Request};
}
BLUE_WORLD_SERVICE_EXPORT const BlueClientMessageAPI* __cdecl BlueEngine_GetClientMessageAPI(uint32_t version, uint32_t size)
{ return version == api.version && size == api.size ? &api : nullptr; }
void BlueResetClientMessages() { std::lock_guard<std::mutex> lock(Store().mutex); Store().buses.clear(); }
