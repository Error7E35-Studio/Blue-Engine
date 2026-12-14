// Copyright (c) 2026 Error7E35 Studio
// See the repository LICENSE.txt for Blue Engine licensing terms.

#include "BlueGameHostAPI.h"
#include "BlueWorldServicesInternal.h"
#include <cmath>
#include <cstring>
#include <limits>
#include <memory>
#include <mutex>
#include <new>
#include <string>
#include <unordered_map>
#include <vector>

namespace
{
    using R = BlueEntityResult;
    struct Invalid {};
    void Need(bool value) { if (!value) throw Invalid{}; }
    std::string Text(const char* input, size_t limit, bool empty)
    {
        Need(input != nullptr);
        size_t length = 0;
        while (length <= limit && input[length]) ++length;
        Need(length <= limit && (empty || length));
        return std::string(input, length);
    }
    std::string Key(const char* input)
    {
        auto key = Text(input, 127, false);
        for (char& c : key)
        {
            const unsigned char byte = static_cast<unsigned char>(c);
            Need(byte > 32 && byte < 127 && c != '"' && c != '\\' && c != ';');
            if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
        }
        return key;
    }
    template<size_t N> void Copy(char (&out)[N], const std::string& value)
    { Need(value.size() < N); std::memset(out, 0, N); std::memcpy(out, value.data(), value.size()); }
    struct Client
    {
        BlueHostClientInfo info{};
        std::unordered_map<std::string, std::string> values;
    };
    struct Host
    {
        std::vector<std::unique_ptr<Client>> slots;
        uint64_t nextClient = 1;
        int64_t nextUser = 1;
        uint64_t platformId = 0;
        std::string currentSave, lastLoaded;
    };
    struct Storage
    {
        std::mutex mutex;
        uint64_t nextHost = 1;
        std::unordered_map<uint64_t, std::unique_ptr<Host>> hosts;
    };
    Storage& Store() { static Storage storage; return storage; }
    template<class F> R Call(const F& function) noexcept
    {
        try { std::lock_guard<std::mutex> lock(Store().mutex); return function(); }
        catch (const Invalid&) { return R::InvalidArgument; }
        catch (const std::bad_alloc&) { return R::AllocationFailed; }
        catch (...) { return R::InternalError; }
    }
    Host* Find(uint64_t id)
    { auto found = Store().hosts.find(id); return found == Store().hosts.end() ? nullptr : found->second.get(); }
    Client* Peer(Host& host, uint64_t client)
    {
        if (!client) return nullptr;
        for (auto& slot : host.slots) if (slot && slot->info.client == client) return slot.get();
        return nullptr;
    }
    R __cdecl Create(uint32_t maxClients, uint64_t* output)
    {
        if (!output || !maxClients || maxClients > 4096) return R::InvalidArgument;
        *output = 0;
        return Call([&]() {
            if (!Store().nextHost) return R::InternalError;
            auto host = std::make_unique<Host>(); host->slots.resize(maxClients);
            const uint64_t id = Store().nextHost++;
            Store().hosts.emplace(id, std::move(host)); *output = id; return R::Ok;
        });
    }
    R __cdecl Destroy(uint64_t id)
    { return Call([&]() { return Store().hosts.erase(id) ? R::Ok : R::InvalidHandle; }); }
    R __cdecl Register(uint64_t id, const BlueHostClientRegistration* input, BlueHostClientInfo* output)
    {
        if (!input || input->size != sizeof(*input) || !output || output->size != sizeof(*output)) return R::InvalidArgument;
        return Call([&]() {
            auto* host = Find(id); if (!host) return R::InvalidHandle;
            Need((input->flags & ~31u) == 0);
            const auto name = Text(input->name, 127, false);
            uint32_t slot = input->preferredSlot;
            if (slot == UINT32_MAX)
            {
                for (slot = 0; slot < host->slots.size(); ++slot) if (!host->slots[slot]) break;
                if (slot == host->slots.size()) return R::NotReady;
            }
            Need(slot < host->slots.size());
            if (host->slots[slot]) return R::NotReady;
            if (!host->nextClient || host->nextUser > INT32_MAX) return R::InternalError;
            auto peer = std::make_unique<Client>();
            peer->info.size = sizeof(peer->info); peer->info.slot = slot;
            peer->info.client = host->nextClient; peer->info.userId = static_cast<int32_t>(host->nextUser);
            peer->info.flags = input->flags; Copy(peer->info.name, name);
            *output = peer->info;
            host->slots[slot] = std::move(peer); ++host->nextClient; ++host->nextUser;
            return R::Ok;
        });
    }
    R __cdecl Unregister(uint64_t id, uint64_t client)
    {
        return Call([&]() {
            auto* host = Find(id); if (!host) return R::InvalidHandle;
            auto* peer = Peer(*host, client); if (!peer) return R::InvalidHandle;
            host->slots[peer->info.slot].reset(); return R::Ok;
        });
    }
    R __cdecl Read(uint64_t id, uint32_t slot, BlueHostClientInfo* output)
    {
        if (!output || output->size != sizeof(*output)) return R::InvalidArgument;
        return Call([&]() {
            auto* host = Find(id); if (!host) return R::InvalidHandle;
            Need(slot < host->slots.size());
            if (!host->slots[slot]) return R::NotReady;
            *output = host->slots[slot]->info; return R::Ok;
        });
    }
    R __cdecl Identity(uint64_t id, uint64_t client, const BlueHostIdentity* input)
    {
        if (!input || input->size != sizeof(*input)) return R::InvalidArgument;
        return Call([&]() {
            auto* host = Find(id); if (!host) return R::InvalidHandle;
            auto* peer = Peer(*host, client); if (!peer) return R::InvalidHandle;
            Need(input->authenticated <= 1);
            const auto network = Text(input->networkIdentity, 127, true);
            const auto profile = Text(input->profileName, 127, true);
            if (input->authenticated)
                Need(input->platformId != 0 && !network.empty() && !(peer->info.flags & BLUE_HOST_CLIENT_FAKE));
            auto pending = peer->info;
            pending.authenticated = input->authenticated;
            pending.platformId = input->platformId; pending.profileAccountId = input->profileAccountId;
            Copy(pending.profileName, profile); Copy(pending.networkIdentity, network);
            peer->info = pending; return R::Ok;
        });
    }
    R __cdecl NameLocked(uint64_t id, uint64_t client, uint32_t locked)
    {
        if (locked > 1) return R::InvalidArgument;
        return Call([&]() {
            auto* host = Find(id); if (!host) return R::InvalidHandle;
            auto* peer = Peer(*host, client); if (!peer) return R::InvalidHandle;
            if (locked) peer->info.flags |= BLUE_HOST_CLIENT_NAME_LOCKED;
            else peer->info.flags &= ~BLUE_HOST_CLIENT_NAME_LOCKED;
            return R::Ok;
        });
    }
    R __cdecl View(uint64_t id, uint64_t client, BlueEntityHandle entity)
    {
        return Call([&]() {
            auto* host = Find(id); if (!host) return R::InvalidHandle;
            auto* peer = Peer(*host, client); if (!peer) return R::InvalidHandle;
            peer->info.viewEntity = entity; return R::Ok;
        });
    }
    R __cdecl Crosshair(uint64_t id, uint64_t client, float pitch, float yaw)
    {
        if (!std::isfinite(pitch) || !std::isfinite(yaw)) return R::InvalidArgument;
        return Call([&]() {
            auto* host = Find(id); if (!host) return R::InvalidHandle;
            auto* peer = Peer(*host, client); if (!peer) return R::InvalidHandle;
            peer->info.crosshairPitch = pitch; peer->info.crosshairYaw = yaw; return R::Ok;
        });
    }
    R __cdecl ReadValue(uint64_t id, uint64_t client, const char* key, char* output, uint32_t capacity, uint32_t* count)
    {
        if (!count || (capacity && !output)) return R::InvalidArgument;
        *count = 0;
        return Call([&]() {
            auto* host = Find(id); if (!host) return R::InvalidHandle;
            auto* peer = Peer(*host, client); if (!peer) return R::InvalidHandle;
            const auto normalized = Key(key);
            const char* value = nullptr; size_t length = 0;
            if (normalized == "name") { value = peer->info.name; length = std::strlen(value); }
            else
            {
                auto found = peer->values.find(normalized); if (found == peer->values.end()) return R::NotReady;
                value = found->second.c_str(); length = found->second.size();
            }
            *count = static_cast<uint32_t>(length + 1);
            if (!output && !capacity) return R::Ok;
            if (capacity < *count) return R::BufferTooSmall;
            std::memcpy(output, value, length + 1); return R::Ok;
        });
    }
    R __cdecl WriteValue(uint64_t id, uint64_t client, const char* key, const char* value)
    {
        return Call([&]() {
            auto* host = Find(id); if (!host) return R::InvalidHandle;
            auto* peer = Peer(*host, client); if (!peer) return R::InvalidHandle;
            auto normalized = Key(key); auto replacement = Text(value, 1024, true);
            const bool name = normalized == "name";
            if (name)
            {
                Need(!replacement.empty() && replacement.size() < sizeof(peer->info.name));
                if (peer->info.flags & BLUE_HOST_CLIENT_NAME_LOCKED) return R::NotReady;
            }
            // 先提交可能分配内存的字典，再更新固定大小资料，避免一半成功。
            // Commit allocating work before the nonthrowing fixed-size profile update.
            peer->values.insert_or_assign(normalized, replacement);
            if (name) Copy(peer->info.name, replacement);
            return R::Ok;
        });
    }
    R __cdecl ReadHost(uint64_t id, BlueGameHostInfo* output)
    {
        if (!output || output->size != sizeof(*output)) return R::InvalidArgument;
        return Call([&]() {
            auto* host = Find(id); if (!host) return R::InvalidHandle;
            BlueGameHostInfo pending{}; pending.size = sizeof(pending);
            pending.maxClients = static_cast<uint32_t>(host->slots.size());
            for (const auto& client : host->slots) if (client) ++pending.registeredClients;
            pending.serverPlatformId = host->platformId;
            Copy(pending.currentSave, host->currentSave); Copy(pending.lastLoadedSave, host->lastLoaded);
            *output = pending; return R::Ok;
        });
    }
    R __cdecl ServerIdentity(uint64_t id, uint64_t platformId)
    { return Call([&]() { auto* host = Find(id); if (!host) return R::InvalidHandle; host->platformId = platformId; return R::Ok; }); }
    R __cdecl SaveInfo(uint64_t id, const char* current, const char* loaded)
    {
        return Call([&]() {
            auto* host = Find(id); if (!host) return R::InvalidHandle;
            auto pendingCurrent = Text(current, 1023, true), pendingLoaded = Text(loaded, 1023, true);
            host->currentSave.swap(pendingCurrent); host->lastLoaded.swap(pendingLoaded); return R::Ok;
        });
    }
    const BlueGameHostAPI api{sizeof(BlueGameHostAPI), 1u, &Create, &Destroy, &Register, &Unregister,
        &Read, &Identity, &NameLocked, &View, &Crosshair, &ReadValue, &WriteValue, &ReadHost, &ServerIdentity, &SaveInfo};
}
BLUE_WORLD_SERVICE_EXPORT const BlueGameHostAPI* __cdecl BlueEngine_GetGameHostAPI(uint32_t version, uint32_t size)
{ return version == api.version && size == api.size ? &api : nullptr; }
void BlueResetGameHosts()
{ std::lock_guard<std::mutex> lock(Store().mutex); Store().hosts.clear(); }
