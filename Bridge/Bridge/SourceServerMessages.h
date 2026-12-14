// Copyright (c) 2026 Error7E35 Studio (Blue Engine contributions).
// See the repository LICENSE.txt for Blue Engine licensing terms.

#pragma once

// SDK bit buffers and virtual callbacks stay in Bridge. Engine owns all queues.
#include "../../Blue Engine Core/Engine/BlueClientMessageAPI.h"
#include "SourceEdictStore.h"
#include "SourceGameHostBinding.h"
#include "SourceServerCommandQueue.h"
#include "cdll_int.h"
#include "client_class.h"
#include "eiface.h"
#include "icliententitylist.h"
#include "iclientnetworkable.h"
#include "iclientunknown.h"
#include "icvar.h"
#include "irecipientfilter.h"
#include "server_class.h"
#include "tier1/bitbuf.h"
#include "tier1/convar.h"
#include <algorithm>
#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <stdexcept>
#include <unordered_map>
#include <vector>

ICvar *BlueBridge_GetCvarInterface();
// SDK 插件指针只经过 Bridge；Engine 用不透明的归属令牌管理请求。
// Plugin pointers stay in Bridge; Engine routes requests by opaque owner tokens.
bool BlueBridge_BindPluginCvarQuery(int32_t, edict_t *);
int BlueBridge_DispatchPluginCvarReply(int32_t, edict_t *, EQueryCvarValueStatus, const char *, const char *);
void BlueBridge_CancelPluginCvarQuery(int32_t, edict_t *);
void BlueBridge_ResetPluginLevel();

namespace BlueSource
{
class ServerMessages final
{
    enum : uint32_t
    {
        User = 1,
        Entity = 2,
        Print = 3,
        Command = 4,
        Query = 5
    };
    struct Peer
    {
        BlueHostClient client = 0;
        BlueMessageEndpoint endpoint = 0;
    };

  public:
    ServerMessages() = default;
    ServerMessages(const ServerMessages &) = delete;
    ServerMessages &operator=(const ServerMessages &) = delete;
    bool Bind(IServerGameDLL *server, IBaseClientDLL *client, HMODULE module, EdictStore &edicts)
    {
        if (m_server || !server || !client || !module || !edicts.Data())
            return false;
        const auto factory = reinterpret_cast<CreateInterfaceFn>(GetProcAddress(module, "CreateInterface"));
        if (!factory)
            return false;
        int code = 1;
        auto *entities =
            static_cast<IClientEntityList *>(factory(VCLIENTENTITYLIST_INTERFACE_VERSION, &code));
        if (!entities || code != 0)
            return false;
        BlueMessageBus bus = 0;
        if (API().Create(BlueBridge_GetGameHost(), &bus) != BlueEntityResult::Ok)
            return false;
        m_server = server;
        m_client = client;
        m_clientEntities = entities;
        m_edicts = &edicts;
        m_bus = bus;
        m_owner = BlueTier0Binding::Get().ThreadId();
        if (!m_commands.Bind(&ExecuteCommand, this))
        {
            Unbind();
            return false;
        }
        return true;
    }
    void Unbind()
    {
        if (!m_bus)
            return;
        CheckThread();
        const auto status = API().Destroy(m_bus);
        if (status != BlueEntityResult::Ok && status != BlueEntityResult::InvalidHandle)
            throw std::runtime_error("Cannot destroy Engine client-message bus.");
        m_commands.Clear();
        m_peers.clear();
        m_recipients.clear();
        m_building = false;
        m_bus = 0;
        m_server = nullptr;
        m_client = nullptr;
        m_clientEntities = nullptr;
        m_edicts = nullptr;
    }
    void ResetLevel()
    {
        Ready();
        if (m_building || m_pumping)
            throw std::runtime_error("Cannot reset messages during dispatch/build.");
        Require(API().ResetLevel(m_bus), "Reset level client messages");
        BlueBridge_ResetPluginLevel();
        m_commands.Clear();
    }
    bf_write *BeginUser(IRecipientFilter *filter, int type)
    {
        Begin(User);
        if (!filter || type < 0 || type > 255)
            throw std::runtime_error("Invalid UserMessageBegin arguments.");
        char name[128]{};
        int size = -1;
        if (!m_server->GetUserMessageInfo(type, name, sizeof(name), size) || size < -1 ||
            size > MAX_USER_MSG_DATA)
            throw std::runtime_error("UserMessageBegin references an unregistered user message.");
        m_expectedBytes = size;
        m_header.code = type;
        m_header.flags = (filter->IsReliable() ? BLUE_MESSAGE_RELIABLE : 0u) |
                         (filter->IsInitMessage() ? BLUE_MESSAGE_INITIAL | BLUE_MESSAGE_RELIABLE : 0u);
        const int count = filter->GetRecipientCount();
        if (count < 0 || count > m_edicts->MaxClients())
            throw std::runtime_error("Invalid recipient count.");
        for (int i = 0; i < count; ++i)
        {
            const auto info = ReadPlayer(filter->GetRecipientIndex(i));
            if (std::find(m_recipients.begin(), m_recipients.end(), info.client) == m_recipients.end())
                m_recipients.push_back(info.client);
        }
        return &m_writer;
    }
    bf_write *BeginEntity(int index, ServerClass *type, bool reliable)
    {
        Begin(Entity);
        auto *edict = m_edicts->At(index);
        if (!type || !type->GetName() || !edict || edict->IsFree() || !edict->GetUnknown())
            throw std::runtime_error("EntityMessageBegin requires a live server entity/class.");
        // Do not assume that separately loaded client/server class IDs coincide.
        const auto length = std::strlen(type->GetName());
        if (!length || length >= sizeof(m_header.schema))
            throw std::runtime_error("Entity class name is too long.");
        std::memcpy(m_header.schema, type->GetName(), length + 1);
        m_header.object = Object(*edict);
        m_header.flags = reliable ? BLUE_MESSAGE_RELIABLE : 0u;
        for (const auto &p : m_peers)
            m_recipients.push_back(p.second.client);
        return &m_writer;
    }
    void End()
    {
        Ready();
        if (!m_building)
            throw std::runtime_error("MessageEnd without MessageBegin.");
        m_building = false;
        const int bytes = m_writer.GetNumBytesWritten();
        if (m_writer.IsOverflowed() || bytes > MAX_USER_MSG_DATA ||
            (m_expectedBytes >= 0 && bytes != m_expectedBytes))
            throw std::runtime_error("Source message overflow or fixed-size mismatch; packet was not sent.");
        m_header.byteCount = static_cast<uint32_t>(bytes);
        m_header.bitCount = static_cast<uint32_t>(m_writer.GetNumBitsWritten());
        Require(API().Submit(m_bus, &m_header, m_words, m_recipients.data(),
                             static_cast<uint32_t>(m_recipients.size())),
                "Commit client message");
    }
    void PrintTo(edict_t *player, const char *text)
    {
        SendText(Print, player, text, 0);
    }
    void CommandTo(edict_t *player, const char *format, va_list arguments)
    {
        if (!format)
            throw std::runtime_error("ClientCommand has no format string.");
        char text[512]{};
        const int count = std::vsnprintf(text, sizeof(text), format, arguments);
        if (count < 0 || count > 510)
            throw std::runtime_error("ClientCommand exceeds the SDK tokenizer limit.");
        SendText(Command, player, text, 0);
    }
    QueryCvarCookie_t QueryValue(edict_t *player, const char *name, bool plugin = false)
    {
        Ready();
        const int index = m_edicts->IndexOf(player);
        if (index <= 0 || index > m_edicts->MaxClients() || !name || !*name)
            return InvalidQueryCvarCookie;
        BlueHostClientInfo info{};
        info.size = sizeof(info);
        if (BlueGameHostBinding::Get().ReadClient(BlueBridge_GetGameHost(), index - 1, &info) !=
                BlueEntityResult::Ok ||
            player->IsFree() || !player->GetUnknown() || !(info.flags & BLUE_HOST_CLIENT_LOCAL) ||
            (info.flags & BLUE_HOST_CLIENT_FAKE))
            return InvalidQueryCvarCookie;
        int32_t cookie = InvalidQueryCvarCookie;
        Require(API().NextRequest(m_bus, &cookie), "Allocate asynchronous Cvar query");
        if (plugin && !BlueBridge_BindPluginCvarQuery(cookie, player))
            return InvalidQueryCvarCookie;
        try
        {
            SendText(Query, player, name, cookie);
        }
        catch (...)
        {
            if (plugin)
                BlueBridge_CancelPluginCvarQuery(cookie, player);
            throw;
        }
        return cookie;
    }
    void Pump()
    {
        Ready();
        if (m_pumping)
            return;
        if (m_building)
            throw std::runtime_error("Cannot pump an unfinished Source message.");
        m_pumping = true;
        struct Guard
        {
            bool &flag;
            ~Guard()
            {
                flag = false;
            }
        } guard{m_pumping};
        SyncPeers();
        // Copy endpoint tokens: real callbacks may send another message and refresh peers.
        std::vector<std::pair<int, Peer>> peers(m_peers.begin(), m_peers.end());
        for (const auto &p : peers)
        {
            for (int budget = 0; budget < 256; ++budget)
            {
                BlueClientMessage message{};
                message.size = sizeof(message);
                alignas(4) unsigned char data[65536]{};
                uint32_t bytes = 0;
                const auto read = API().Read(m_bus, p.second.endpoint, &message, data, sizeof(data), &bytes);
                if (read == BlueEntityResult::NotReady || read == BlueEntityResult::InvalidHandle)
                    break;
                Require(read, "Read pending client message");
                const int result = Deliver(message, data, p.first);
                if (result < 0)
                    break; // A reliable entity message awaits its actual client entity.
                const auto completed =
                    API().Complete(m_bus, p.second.endpoint, message.sequence, result ? 1u : 0u);
                if (completed != BlueEntityResult::InvalidHandle)
                    Require(completed, "Complete client message");
                if (!result)
                    Log("Actual client message delivery failed; recorded as failed, not delivered.");
            }
        }
    }

  private:
    static const BlueClientMessageAPI &API()
    {
        const auto &a =
            BlueWorldServiceBinding::Acquire<BlueClientMessageAPI>("BlueEngine_GetClientMessageAPI", 1);
        if (!a.Create || !a.Destroy || !a.Attach || !a.Detach || !a.Submit || !a.Read || !a.Complete ||
            !a.ReadStats || !a.ResetLevel || !a.NextRequest)
            BlueTier0Binding::Fail("Incomplete Engine client-message API.");
        return a;
    }
    static void Require(BlueEntityResult status, const char *operation)
    {
        if (status != BlueEntityResult::Ok)
            throw std::runtime_error(std::string(operation) +
                                     ": Engine status=" + std::to_string(uint32_t(status)));
    }
    static void Log(const char *text)
    {
        BlueTier0Binding::Get().WriteText(BlueTier0LogLevel::Warning, "ClientMessages", text);
    }
    void CheckThread() const
    {
        if (m_owner != BlueTier0Binding::Get().ThreadId())
            throw std::runtime_error("Source messages require the Source simulation thread.");
    }
    void Ready() const
    {
        if (!m_server || !m_client || !m_edicts || !m_bus)
            throw std::runtime_error("Source messages are not bound to initialized game DLLs.");
        CheckThread();
    }
    static uint64_t Object(const edict_t &edict)
    {
        constexpr uint32_t mask = (1u << NUM_NETWORKED_EHANDLE_SERIAL_NUMBER_BITS) - 1;
        return uint64_t(uint32_t(edict.m_EdictIndex)) |
               (uint64_t(uint32_t(edict.m_NetworkSerialNumber) & mask) << 32);
    }
    BlueHostClientInfo ReadPlayer(int index)
    {
        auto *edict = m_edicts->At(index);
        if (index <= 0 || index > m_edicts->MaxClients() || !edict || edict->IsFree() || !edict->GetUnknown())
            throw std::runtime_error("Recipient is not an attached real server player.");
        BlueHostClientInfo info{};
        info.size = sizeof(info);
        Require(BlueGameHostBinding::Get().ReadClient(BlueBridge_GetGameHost(), index - 1, &info),
                "Read actual message recipient");
        if (!(info.flags & BLUE_HOST_CLIENT_LOCAL) || (info.flags & BLUE_HOST_CLIENT_FAKE))
            throw std::runtime_error(
                "This transport supports connected local clients; remote transport is not connected.");
        return info;
    }
    void SyncPeers()
    {
        std::unordered_map<int, Peer> pending;
        for (int index = 1; index <= m_edicts->MaxClients(); ++index)
        {
            BlueHostClientInfo info{};
            info.size = sizeof(info);
            const auto status =
                BlueGameHostBinding::Get().ReadClient(BlueBridge_GetGameHost(), index - 1, &info);
            if (status == BlueEntityResult::NotReady)
                continue;
            Require(status, "Enumerate real message recipients");
            if (info.flags & BLUE_HOST_CLIENT_FAKE)
                continue; // Bots have no actual Client DLL endpoint.
            if (!(info.flags & BLUE_HOST_CLIENT_LOCAL))
                throw std::runtime_error(
                    "A remote recipient exists but the remote message transport is not connected.");
            auto *edict = m_edicts->At(index);
            if (!edict || edict->IsFree() || !edict->GetUnknown())
                continue;
            BlueMessageEndpoint endpoint = 0;
            Require(API().Attach(m_bus, info.client, &endpoint),
                    "Attach actual local client-message endpoint");
            pending.emplace(index, Peer{info.client, endpoint});
        }
        for (const auto &old : m_peers)
        {
            const auto p = pending.find(old.first);
            if (p == pending.end() || p->second.client != old.second.client)
            {
                const auto status = API().Detach(m_bus, old.second.endpoint);
                if (status != BlueEntityResult::InvalidHandle)
                    Require(status, "Detach departed client-message endpoint");
            }
        }
        m_peers.swap(pending);
        if (m_peers.size() > 1)
            throw std::runtime_error(
                "One IBaseClientDLL cannot represent multiple split-screen/local client contexts.");
    }
    void Begin(uint32_t channel)
    {
        Ready();
        if (m_building)
            throw std::runtime_error("Nested Source MessageBegin.");
        SyncPeers();
        m_recipients.clear();
        m_header = {};
        m_header.size = sizeof(m_header);
        m_header.channel = channel;
        m_expectedBytes = -1;
        std::memset(m_words, 0, sizeof(m_words));
        m_writer.StartWriting(m_words, sizeof(m_words), 0, MAX_USER_MSG_DATA * 8);
        m_building = true;
    }
    void SendText(uint32_t channel, edict_t *player, const char *text, int32_t code)
    {
        Ready();
        SyncPeers();
        const auto info = ReadPlayer(m_edicts->IndexOf(player));
        if (!text)
            throw std::runtime_error("Client text message has no string.");
        size_t length = 0;
        while (length < 4096 && text[length])
            ++length;
        if (length == 4096)
            throw std::runtime_error("Client text message exceeds 4095 bytes.");
        BlueClientMessage header{};
        header.size = sizeof(header);
        header.channel = channel;
        header.flags = BLUE_MESSAGE_RELIABLE;
        header.code = code;
        header.byteCount = static_cast<uint32_t>(length + 1);
        header.bitCount = header.byteCount * 8;
        header.object = Object(*player);
        Require(API().Submit(m_bus, &header, text, &info.client, 1), "Send actual client text/query");
    }
    static bool __cdecl ExecuteCommand(void *context, const char *text)
    {
        auto &self = *static_cast<ServerMessages *>(context);
        auto *registry = BlueBridge_GetCvarInterface();
        CCommand args;
        bool handled = false;
        if (registry && args.Tokenize(text) && args.ArgC())
        {
            auto *entry = registry->FindCommandBase(args.Arg(0));
            // Preserve the Source restriction on server-sent client commands.
            if (entry && entry->IsFlagSet(FCVAR_SERVER_CAN_EXECUTE) && !entry->IsFlagSet(FCVAR_PROTECTED))
            {
                auto *cheats = registry->FindVar("sv_cheats");
                if (!entry->IsFlagSet(FCVAR_CHEAT) || (cheats && cheats->GetBool()))
                {
                    if (entry->IsCommand())
                    {
                        static_cast<ConCommand *>(entry)->Dispatch(args);
                        handled = true;
                    }
                    else if (args.ArgC() == 2)
                    {
                        static_cast<ConVar *>(entry)->SetValue(args.Arg(1));
                        handled = true;
                    }
                }
            }
        }
        if (!handled)
        {
            self.m_commandFailed = true;
            Log("Server-sent client command was unknown, restricted, or invalid.");
        }
        return handled;
    }
    int Deliver(const BlueClientMessage &header, unsigned char *data, int player)
    {
        if (header.channel == User)
        {
            bf_read reader(data, header.byteCount, header.bitCount);
            return m_client->DispatchUserMessage(header.code, reader) && !reader.IsOverflowed() ? 1 : 0;
        }
        if (header.channel == Entity)
        {
            auto *entity = m_clientEntities->GetClientNetworkable(static_cast<int>(uint32_t(header.object)));
            if (!entity || !entity->GetIClientUnknown())
                return header.flags & BLUE_MESSAGE_RELIABLE ? -1 : 0;
            constexpr uint32_t mask = (1u << NUM_NETWORKED_EHANDLE_SERIAL_NUMBER_BITS) - 1;
            if ((uint32_t(entity->GetIClientUnknown()->GetRefEHandle().GetSerialNumber()) & mask) !=
                uint32_t(header.object >> 32))
                return 0;
            auto *type = entity->GetClientClass();
            if (!type || !type->GetName() || std::strcmp(type->GetName(), header.schema) ||
                type->m_ClassID < 0)
                return 0;
            bf_read reader(data, header.byteCount, header.bitCount);
            entity->ReceiveMessage(type->m_ClassID, reader);
            return !reader.IsOverflowed() ? 1 : 0;
        }
        if (!header.byteCount || data[header.byteCount - 1] != 0 || header.bitCount != header.byteCount * 8)
            return 0;
        const auto *text = reinterpret_cast<const char *>(data);
        auto *registry = BlueBridge_GetCvarInterface();
        if (!registry)
            return 0;
        if (header.channel == Print)
        {
            registry->ConsolePrintf("%s", text);
            return 1;
        }
        if (header.channel == Command)
        {
            m_commandFailed = false;
            if (!m_commands.Append(text) || !m_commands.Append("\n"))
                return 0;
            m_commands.Execute();
            return m_commandFailed ? 0 : 1;
        }
        if (header.channel == Query)
        {
            auto *edict = m_edicts->At(player);
            if (!edict || edict->IsFree() || Object(*edict) != header.object)
                return 0;
            auto *variable = registry->FindVar(text);
            EQueryCvarValueStatus status = eQueryCvarValueStatus_CvarNotFound;
            const char *value = "";
            if (variable)
            {
                if (variable->IsFlagSet(FCVAR_PROTECTED | FCVAR_SERVER_CANNOT_QUERY))
                    status = eQueryCvarValueStatus_CvarProtected;
                else
                {
                    status = eQueryCvarValueStatus_ValueIntact;
                    value = variable->GetString();
                }
            }
            else if (registry->FindCommand(text))
                status = eQueryCvarValueStatus_NotACvar;
            const int pluginResult =
                BlueBridge_DispatchPluginCvarReply(header.code, edict, status, text, value);
            if (pluginResult != 0)
                return pluginResult > 0 ? 1 : 0;
            m_server->OnQueryCvarValueFinished(header.code, edict, status, text, value);
            return 1;
        }
        return 0;
    }
    IServerGameDLL *m_server = nullptr;
    IBaseClientDLL *m_client = nullptr;
    IClientEntityList *m_clientEntities = nullptr;
    EdictStore *m_edicts = nullptr;
    BlueMessageBus m_bus = 0;
    uint32_t m_owner = 0;
    bool m_building = false, m_pumping = false, m_commandFailed = false;
    int m_expectedBytes = -1;
    BlueClientMessage m_header{};
    uint32_t m_words[64]{};
    bf_write m_writer;
    std::vector<BlueHostClient> m_recipients;
    std::unordered_map<int, Peer> m_peers;
    ServerCommandQueue m_commands;
};
} // namespace BlueSource
