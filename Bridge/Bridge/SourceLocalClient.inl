// Copyright (c) 2026 Error7E35 Studio (Blue Engine contributions).
// See the repository LICENSE.txt for Blue Engine licensing terms.

#include "../../Blue Engine Core/Engine/BlueClientConnectionAPI.h"
// 本地连接通过真实 SDK 客户端/服务端回调与 Blue 的字节消息队列交换数据。
// A real local connection exchanges SDK state through Blue's byte-message transport.
#include "BlueClientHostAPI.h"
#include "BlueClientMessageAPI.h"
#include "BlueSourceBridge.h"
#include "BlueSourceModelPacket.h"
#include "BlueWorldServiceBinding.h"
#include "PlayerState.h"
#include "SourceGameHostBinding.h"
void BlueBridge_BeginModelFrame(float simulationTime);
void BlueBridge_ResetModelRendering();
void BlueBridge_ResetClientEffects();
uint32_t __cdecl BlueBridge_SubmitModelPacket(const BlueSourceModelPacket *);
void BlueBridge_DrawStaticModels();
bool BlueBridge_HasKeyboardPopup();
#include "client_class.h"
#include "coordsize.h"
#include "dt_recv.h"
#include <tuple>
#include "dt_send.h"
#include "iclientnetworkable.h"
#include "icvar.h"
#include "iservernetworkable.h"
#include "server_class.h"
#include <array>
#include <chrono>
#include <cstdio>
#include <set>
#include <string_view>
#include <tuple>

INetworkStringTableContainer *BlueBridge_GetServerStringTables();
BlueClientHost BlueBridge_GetNativeClientHost();
ICvar *BlueBridge_GetCvarInterface();
namespace LocalSource
{
char replicationDiagnostic[1024]{};
struct ReplicationLocation
{
    int object = 0, type = 0, sendOffset = 0, receiveOffset = 0, depth = 0;
    const char *send = "", *receive = "", *property = "";
    const void *source = nullptr;
    void *destination = nullptr;
} replicationLocation;
const BlueClientHostAPI &ClientAPI()
{
    return BlueWorldServiceBinding::Acquire<BlueClientHostAPI>("BlueEngine_GetClientHostAPI", 1);
}
const BlueClientMessageAPI &Transport()
{
    return BlueWorldServiceBinding::Acquire<BlueClientMessageAPI>("BlueEngine_GetClientMessageAPI", 1);
}
void Need(BlueEntityResult result, const char *operation)
{
    if (result != BlueEntityResult::Ok)
        throw std::runtime_error(std::string(operation) +
                                 ": native status=" + std::to_string(uint32_t(result)));
}
struct CachedValue
{
    bool valid = false;
    uint8_t numericBytes = 0;
    uint32_t type = 0;
    std::array<uint8_t, 16> numeric{};
    SendVarProxyFn sourceProxy = nullptr;
    std::unique_ptr<std::string> text;
};
using ValueKey = std::tuple<RecvProp *, void *, int>;
// Keep identity and numeric state in one cache line. String storage is cold.
struct alignas(64) CachedProperty
{
    ValueKey key{};
    CachedValue value;
};
static_assert(sizeof(CachedProperty) == 64);
struct NumericTableCache
{
    bool valid = false, rebuild = false;
    std::vector<CachedValue *> values;
    std::vector<uint8_t> bytes;
    uint8_t stride = 0;
    SendVarProxyFn proxy = nullptr;
};
struct Replica
{
    IClientNetworkable *object = nullptr;
    int serial = -1;
    ClientClass *type = nullptr;
    uint64_t snapshotSeen=0;
    // Fixed pages retain pointers across growth and keep traversal order dense.
    static constexpr size_t ReceivedPageSize = 64;
    std::vector<std::unique_ptr<CachedProperty[]>> receivedPages;
    size_t receivedCount = 0;
    std::map<ValueKey, CachedProperty *> receivedLookup;
    std::vector<CachedProperty *> propertyPath;
    size_t propertyCursor=0;
    std::map<std::pair<RecvProp *, void *>, int> lengths;
    std::map<std::tuple<SendTable *, SendTable *, RecvTable *, void *>, NumericTableCache> numericTables;
    CachedProperty *Received(const ValueKey &key)
    {
        auto found = receivedLookup.lower_bound(key);
        if (found != receivedLookup.end() && found->first == key) return found->second;
        const auto page = receivedCount / ReceivedPageSize;
        if (page == receivedPages.size())
            receivedPages.push_back(std::make_unique<CachedProperty[]>(ReceivedPageSize));
        auto *entry = &receivedPages[page][receivedCount % ReceivedPageSize];
        entry->key = key;
        receivedLookup.emplace_hint(found,key,entry);
        ++receivedCount;
        return entry;
    }
};
struct Binding
{
    RecvProp *property;
    void *base;
    void *output;
    int element, object;
    CachedValue *cache = nullptr;
    SendVarProxyFn sourceProxy = nullptr;
    uint8_t numericBytes = 0;
};
// 这份传输头只有整数和原始数值字节，不包含 SDK 指针或虚表。
// This transport header contains integer IDs and value bytes, never SDK pointers/vtables.
struct Value
{
    uint32_t binding, type, bytes;
    uint8_t numeric[16];
};
class Connection
{
  public:
    IServerGameClients *clients = nullptr;
    edict_t *player = nullptr;
    BlueHostClient peer = 0;
    BlueMessageBus bus = 0;
    BlueMessageEndpoint endpoint = 0;
    BlueMessageBus eventBus = 0;
    BlueMessageEndpoint eventEndpoint = 0;
    bool accepted = false, clientLevel = false, active = false;
    bool hasLocalView = false;
    int command = 0;
    double previous = 0;
    float lastSnapshotTime = 0;
    int acknowledgedCommand = 0;
    std::map<int, Replica> replicas;
    std::map<std::string, ClientClass *> classes;
    std::set<std::pair<std::string_view, std::string_view>> excluded;
    std::map<SendTable *,decltype(excluded)> exclusionSchemas;
    std::map<RecvTable *, std::map<std::string_view, RecvProp *>> receiveLookup;
    SendTable *schemaRoot = nullptr;
    using SchemaKey = std::tuple<SendTable *,SendTable *,RecvTable *>;
    struct Schema
    {
        std::vector<std::pair<SendProp *,RecvProp *>> properties;
        uint8_t stride = 0;
        SendVarProxyFn proxy = nullptr;
        SendPropType type = DPT_Int;
    };
    std::map<SchemaKey,Schema> propertySchemas;
    std::vector<Binding> bindings;
    std::vector<uint8_t> values,receiveScratch;
    uint64_t snapshotSerial=0;
    struct Event
    {
        IClientNetworkable *object;
        std::vector<Binding> bindings;
    };
    std::map<uint64_t, Event> events;
    uint64_t nextEvent = 1;
    bool captureOnly = false;
    uint64_t updates = 0, properties = 0;
    CStandardSendProxies *standardProxies = nullptr;
    bool fastNumericProxies = true, validateNumericProxies = false;
    uint64_t numericProxySkips = 0, numericProxyChecks = 0;
    uint64_t numericTableSkips = 0;
    uint64_t lastPreparedSnapshotFrame=UINT64_MAX;
    bool playerAuthority = false;
    INetworkStringTableContainer *clientTables = nullptr;
    std::map<INetworkStringTable *, int> synchronizedTables;
    uint32_t heldInput = 0;
    void(__cdecl *processDataChanges)() = nullptr;
    uint32_t(__cdecl *renderModels)(BlueSourceModelVisitor) = nullptr;
    uint32_t(__cdecl *readView)(BlueSourceViewPacket *) = nullptr;
    IPrediction *prediction = nullptr;
    int predictionSnapshotFrame = 0;
    BlueSourceBridge::MovementInput bufferedInput{};
    float pendingPitch = 0, pendingYaw = 0;
    std::map<ButtonCode_t, std::string> heldBindings;
    Replica *updating = nullptr;
    DataUpdateType_t updateKind = DATA_UPDATE_DATATABLE_CHANGED;
    bool updateBegun = false;
    void BeginUpdate()
    {
        if (updating && !updateBegun)
        {
            updating->object->PreDataUpdate(updateKind);
            updateBegun = true;
        }
    }

    void SampleInput()
    {
        BlueSourceBridge::MovementInput sample{};
        if (!BlueSourceBridge::PullMovementInput(&sample))
        {
            bufferedInput = {};
            pendingPitch = pendingYaw = 0;
            return;
        }
        bufferedInput = sample;
        pendingPitch += sample.lookPitchDelta;
        pendingYaw += sample.lookYawDelta;
    }
    void KeyEvent(ButtonCode_t code, bool down)
    {
        if(CommandLine()->CheckParm("-blue_input_trace")){char text[128];std::snprintf(text,sizeof(text),"[KeyTrace] code=%d down=%d held=%zu",int(code),int(down),heldBindings.size());BlueTier0Binding::Get().WriteText(BlueTier0LogLevel::Debug,"Input",text);}
        if (!active || code == BUTTON_CODE_INVALID)
            return;
        const auto host = BlueBridge_GetNativeClientHost();
        auto held = heldBindings.find(code);
        if (!down)
        {
            const std::string binding = held == heldBindings.end() ? "" : held->second;
            g_testClient->IN_KeyEvent(0, code, binding.c_str());
            if (held != heldBindings.end())
            {
                std::string release = binding;
                release[0] = '-';
                release += " " + std::to_string(int(code));
                Need(ClientAPI().Queue(host, BlueClientCommandKind::LocalTrusted, release.c_str()),
                     "Release actual gameplay binding");
                heldBindings.erase(held);
            }
            return;
        }
        if (held != heldBindings.end())
            return;
        BlueClientStatus status{sizeof(status)};
        Need(ClientAPI().Read(host, &status), "Read gameplay input ownership");
        if (!status.active || (status.flags & (BlueClientUIVisible | BlueClientGameplayUI | BlueClientConsole)))
            return;
        char binding[4096]{};
        uint32_t count = 0;
        Need(ClientAPI().Binding(host, BlueSourceInput::Native(code), binding, sizeof(binding), &count),
             "Read actual gameplay binding");
        // 原版先询问 Client：武器栏可消费 +attack 来确认切枪，不能同时开火。
        // Ask the real client first: weapon selection can consume +attack as confirmation.
        if (!g_testClient->IN_KeyEvent(1, code, binding) || !*binding)
            return;
        std::string command = binding;
        if (command.front() == '+')
        {
            heldBindings.emplace(code, command);
            command += " " + std::to_string(int(code));
        }
        Need(ClientAPI().Queue(host, BlueClientCommandKind::LocalTrusted, command.c_str()),
             "Dispatch actual gameplay binding");
    }
    void KeyEvents()
    {
        if (!active)
            return;
        BlueClientStatus status{sizeof(status)};
        Need(ClientAPI().Read(BlueBridge_GetNativeClientHost(), &status), "Read gameplay focus");
        if (!status.active || (status.flags & (BlueClientUIVisible | BlueClientGameplayUI | BlueClientConsole)))
        {
            // 焦点/界面切换时松开已执行的绑定，使用按下时的文本，避免重绑定后卡键。
            // Release using the press-time binding on focus/UI changes, even after rebinding.
            while (!heldBindings.empty())
                KeyEvent(heldBindings.begin()->first, false);
            return;
        }
        const auto* input = BlueBridge_GetInputSystem();
        if(input){
            std::vector<ButtonCode_t> released;
            for(const auto &held:heldBindings)if(!input->IsButtonDown(held.first))released.push_back(held.first);
            for(auto code:released)KeyEvent(code,false);
        }
        if (!input || input->GetEventCount() <= 0)
            return;
        const auto* data = input->GetEventData();
        const std::vector<InputEvent_t> events(data, data + input->GetEventCount());
        for (const auto& event : events)
        {
            if (event.m_nType != IE_ButtonPressed && event.m_nType != IE_ButtonReleased)
                continue;
            const auto code = ButtonCode_t(event.m_nData);
            // 控制台和 Escape 由共享 UI 路径分发一次。
            // Console and Escape are dispatched once by the shared UI path.
            if (code != KEY_ESCAPE && code != KEY_BACKQUOTE)
                KeyEvent(code, event.m_nType == IE_ButtonPressed);
        }
    }
    void ProcessInputFrame()
    {
        // HUD 必须在编码 CUserCmd 之前消费确认键，否则选枪确认会变成真正开火。
        // HUD consumes confirmation before CUserCmd encoding, preventing accidental shots.
        if (active)
            g_testClient->HudProcessInput(true);
    }
    void Input(float interval)
    {
        if (!active)
            return;
        g_clientGlobals.interval_per_tick = g_activeServerGlobals->interval_per_tick;
        g_clientGlobals.curtime = g_activeServerGlobals->curtime;
        g_clientGlobals.frametime = interval;
        g_clientGlobals.tickcount = g_activeServerGlobals->tickcount;
        g_clientGlobals.framecount = g_activeServerGlobals->framecount;
        g_testClient->FrameStageNotify(FRAME_START);
        SampleInput();
        auto input = bufferedInput;
        input.lookPitchDelta = pendingPitch;
        input.lookYawDelta = pendingYaw;
        pendingPitch = pendingYaw = 0;
        auto *registry = BlueBridge_GetCvarInterface();
        if (!registry)
            throw std::runtime_error("Local input has no actual client command registry");
        // Engine 已拥有鼠标捕获，只由 Bridge 应用一次增量，避免 SDK 再采样导致翻倍。
        // Engine owns capture; apply each delta once instead of sampling again through SDK mouse
        // code.
        // SDK mouse sampling is disabled in the standalone client; do not warp the cursor here.
        // 独立客户端停用 SDK 鼠标采样，此处不再每 tick 改动光标。
        BlueClientStatus status{sizeof(status)};
        Need(ClientAPI().Read(BlueBridge_GetNativeClientHost(), &status), "Read actual input view");
        auto *playerState = clients->GetPlayerState(player);
        if (!playerState)
            throw std::runtime_error("Local input has no server player state");
        if (playerState->fixangle != FIXANGLE_NONE)
        {
            // 原引擎发送 FixAngle 后清除此标志；遗漏会令 PlayerRunCommand 永远忽略鼠标角度。
            // The original host clears fixangle after delivery; otherwise PlayerRunCommand ignores
            // viewangles.
            float corrected[3];
            for (int i = 0; i < 3; ++i)
                corrected[i] =
                    playerState->fixangle == FIXANGLE_RELATIVE
                        ? (i == 0 ? status.angles[i] : -status.angles[i]) + playerState->anglechange[i]
                        : playerState->v_angle[i];
            const float nativeFix[]{corrected[0], -corrected[1], -corrected[2]};
            Need(ClientAPI().Angles(BlueBridge_GetNativeClientHost(), nativeFix),
                 "Deliver actual server FixAngle");
            playerState->fixangle = FIXANGLE_NONE;
            playerState->anglechange.Init();
            Need(ClientAPI().Read(BlueBridge_GetNativeClientHost(), &status), "Read corrected input view");
        }
        // 历史快照使用 0.1 度/像素；恢复原始像素后只让原版 SDK 应用灵敏度。
        // Undo the legacy snapshot scale; only the real SDK applies mouse sensitivity.
        BlueSourceBridge::StageMouseDelta(-input.lookYawDelta * 10.f, input.lookPitchDelta * 10.f);
        if (command == INT_MAX)
            throw std::runtime_error("Local command sequence exhausted");
        g_testClient->IN_SetSampleTime(interval);
        g_testClient->CreateMove(++command, interval, true);
        // Execute the real SDK prediction while this command is still pending.
        // The synchronous server will acknowledge it in Snapshot(); without
        // prediction first, that acknowledgement restores uninitialized private
        // weapon/viewmodel state (including the animation start time).
        prediction->Update(predictionSnapshotFrame, true, acknowledgedCommand, command);
        // A valid HL2 command may contain one IK contact per edict. Budget
        // both full BitCoords (flags, sign, integer, fraction) for every record,
        // plus 512 bits for all fixed fields and the contact count. bf_write
        // storage must be aligned and sized to whole 32-bit words.
        constexpr size_t userCommandBits =
            MAX_EDICTS * (MAX_EDICT_BITS + 2 * (3 + COORD_INTEGER_BITS + COORD_FRACTIONAL_BITS)) + 512;
        constexpr size_t userCommandBytes = ((userCommandBits + 31) / 32) * 4;
        static_assert(userCommandBytes <= 65536, "User command exceeds Blue message limit");
        alignas(4) uint8_t encoded[userCommandBytes]{};
        bf_write output(encoded, sizeof(encoded));
        if (!g_testClient->WriteUsercmdDeltaToBuffer(&output, -1, command, true) || output.IsOverflowed())
            throw std::runtime_error("Actual client could not encode its user command");
        BlueClientMessage message{sizeof(message)};
        message.channel = 102;
        message.flags = BLUE_MESSAGE_RELIABLE;
        message.byteCount = output.GetNumBytesWritten();
        message.bitCount = output.GetNumBitsWritten();
        strcpy_s(message.schema, "blue.local.usercmd.v1");
        Need(Transport().Submit(bus, &message, encoded, &peer, 1), "Send actual encoded user command");
        alignas(4) uint8_t received[userCommandBytes]{};
        uint32_t required = 0;
        Need(Transport().Read(bus, endpoint, &message, received, sizeof(received), &required),
             "Receive actual encoded user command");
        bf_read reader(received, required, int(message.bitCount));
        clients->ProcessUsercmds(player, &reader, 1, 1, 0, false, g_engineServer->IsPaused());
        if (reader.IsOverflowed())
            throw std::runtime_error("Actual server rejected user-command bit stream");
        Need(Transport().Complete(bus, endpoint, message.sequence, 1), "Acknowledge actual user command");
    }

    void Authority(bool enabled)
    {
        using SetAuthority = bool(__cdecl *)(uint32_t);
        const auto engine = GetModuleHandleW(L"Engine.dll");
        const auto set = engine ? reinterpret_cast<SetAuthority>(
                                      GetProcAddress(engine, "BlueEngine_SetExternalPlayerAuthority"))
                                : nullptr;
        if (!set || !set(enabled ? 1u : 0u))
            throw std::runtime_error("Cannot set native player simulation authority");
        playerAuthority = enabled;
    }
    void PrepareViewControl()
    {
        auto *state = clients->GetPlayerState(player);
        if (!state || !readView)
            throw std::runtime_error("Actual player view is unavailable");
        QAngle localAngles = state->v_angle;
        if (hasLocalView && !g_activeServerGlobals->simTicksThisFrame)
        {
            // A render-only frame retains the mouse view already sampled by
            // the client instead of replacing it with the last server tick.
            BlueClientStatus status{sizeof(status)};
            Need(ClientAPI().Read(BlueBridge_GetNativeClientHost(), &status), "Read local render view");
            localAngles.Init(status.angles[0], -status.angles[1], -status.angles[2]);
        }
        const float controlAngles[]{localAngles.x, -localAngles.y, -localAngles.z};
        Need(ClientAPI().Angles(BlueBridge_GetNativeClientHost(),controlAngles),"Publish control angles");
        prediction->SetLocalViewAngles(localAngles);
        hasLocalView = true;
    }
    void PublishView(bool prepareControl = true)
    {
        if (prepareControl) PrepareViewControl();
        BlueSourceViewPacket view{sizeof(view)};
        if (!readView(&view)) throw std::runtime_error("Actual client CalcView failed");
        BlueSourceBridge::PlayerState camera;
        std::copy_n(view.origin,3,camera.origin);
        std::copy_n(view.angles,3,camera.viewAngles);
        camera.fov=view.horizontalFov;camera.nearZ=view.nearZ;camera.farZ=view.farZ;
        camera.simulationTick=uint64_t(g_clientGlobals.tickcount);
        camera.valid=true;
        BlueSourceBridge::PushPlayerStateAndTick(camera);
    }

    void InitializeSend(SendTable *table, std::set<SendTable *> &visited)
    {
        if (!table || !visited.insert(table).second)
            return;
        for (int n = 0; n < table->GetNumProps(); ++n)
        {
            auto *p = table->GetProp(n);
            // SENDINFO_VECTORELEM 用负偏移作为初始化标记；采样前必须还原真实成员偏移。
            // SENDINFO_VECTORELEM uses negative offsets as initialization markers, not addresses.
            if (p->GetOffset() < 0)
            {
                if (p->GetOffset() == INT_MIN)
                    throw std::runtime_error("Invalid vector element offset");
                p->SetOffset(-p->GetOffset());
            }
            if (p->GetType() == DPT_Array)
            {
                if (!n)
                    throw std::runtime_error("Send array has no element descriptor");
                auto *element = table->GetProp(n - 1);
                p->SetArrayProp(element);
                element->SetInsideArray();
                // SDK 接口使用可写指针，但这里只保存静态属性名，不修改字符串。
                // The SDK setter takes a mutable pointer but only retains this static name.
                if (!element->GetParentArrayPropName())
                    element->SetParentArrayPropName(const_cast<char *>(p->GetName()));
            }
            else if (p->GetType() == DPT_DataTable)
                InitializeSend(p->GetDataTable(), visited);
        }
        table->SetInitialized(true);
    }
    void InitializeReceive(RecvTable *table, std::set<RecvTable *> &visited)
    {
        if (!table || !visited.insert(table).second)
            return;
        for (int n = 0; n < table->GetNumProps(); ++n)
        {
            auto *p = table->GetProp(n);
            if (p->GetType() == DPT_Array)
            {
                if (!n)
                    throw std::runtime_error("Receive array has no element descriptor");
                auto *element = table->GetProp(n - 1);
                p->SetArrayProp(element);
                element->SetInsideArray();
                element->SetParentArrayPropName(p->GetName());
            }
            else if (p->GetType() == DPT_DataTable)
                InitializeReceive(p->GetDataTable(), visited);
        }
        table->SetInitialized(true);
    }

    void Tables()
    {
        auto *source = BlueBridge_GetServerStringTables();
        if (!clientTables)
        {
            int code = 1;
            clientTables = static_cast<INetworkStringTableContainer *>(
                EngineFactory(INTERFACENAME_NETWORKSTRINGTABLECLIENT, &code));
            if (code)
                clientTables = nullptr;
        }
        auto *target = clientTables;
        if (!source || !target)
            throw std::runtime_error("Local connection has no string table containers");
        for (int n = 0; n < source->GetNumTables(); ++n)
        {
            auto *from = source->GetTable(n);
            auto *to = target->FindTable(from->GetTableName());
            const auto synchronized = synchronizedTables.find(from);
            // 多个修改可能发生在同一 tick；回看一个 tick，既不漏更新也不每帧遍历整张表。
            // Recheck the previous tick so same-tick edits survive without scanning unchanged tables every
            // frame.
            if (to && synchronized != synchronizedTables.end() &&
                !from->ChangedSinceTick(synchronized->second - 1))
                continue;
            if (!to)
            {
                to = target->CreateStringTable(from->GetTableName(), from->GetMaxStrings());
                if (!to)
                    throw std::runtime_error("Client string-table creation failed");
                g_testClient->InstallStringTableCallback(from->GetTableName());
            }
            to->SetTick(g_activeServerGlobals->tickcount);
            for (int i = 0; i < from->GetNumStrings(); ++i)
            {
                int length = 0;
                const void *bytes = from->GetStringUserData(i, &length);
                if (i < to->GetNumStrings())
                {
                    if (strcmp(from->GetString(i), to->GetString(i)))
                        throw std::runtime_error("Local string-table order changed");
                    int previous = 0;
                    const void *saved = to->GetStringUserData(i, &previous);
                    if (previous != length || (length && std::memcmp(bytes, saved, length)))
                        to->SetStringUserData(i, length, bytes);
                    continue;
                }
                const int added = to->AddString(true, from->GetString(i), length, bytes);
                if (added != i)
                    throw std::runtime_error("Client/server string table indices diverged");
            }
            synchronizedTables[from] = g_activeServerGlobals->tickcount;
        }
    }
    void Exclusions(SendTable *table, int depth = 0)
    {
        if (!table || depth > 64)
            throw std::runtime_error("Cyclic send table");
        if(depth==0)
        {
            schemaRoot=table;
            const auto cached=exclusionSchemas.find(table);
            if(cached!=exclusionSchemas.end())return;
        }
        for (int n = 0; n < table->GetNumProps(); ++n)
        {
            auto *p = table->GetProp(n);
            if (p->GetFlags() & SPROP_EXCLUDE)
                excluded.emplace(p->GetExcludeDTName(), p->GetName());
            else if (p->GetType() == DPT_DataTable)
                Exclusions(p->GetDataTable(), depth + 1);
        }
        if(depth==0)exclusionSchemas.emplace(table,excluded);
    }
    void Flush()
    {
        if (captureOnly)
            return;
        if (values.empty())
            return;
        BlueClientMessage message{};
        message.size = sizeof(message);
        message.channel = 100;
        message.flags = BLUE_MESSAGE_RELIABLE;
        message.byteCount = uint32_t(values.size());
        message.bitCount = message.byteCount * 8;
        strcpy_s(message.schema, "blue.local.properties.v1");
        Need(Transport().Submit(bus, &message, values.data(), &peer, 1), "Submit local entity properties");
        auto received=std::move(receiveScratch);received.resize(values.size());
        uint32_t required = 0;
        Need(Transport().Read(bus, endpoint, &message, received.data(), uint32_t(received.size()), &required),
             "Read local entity properties");
        Apply(received, bindings);
        if(received.capacity()>receiveScratch.capacity())receiveScratch=std::move(received);
        Need(Transport().Complete(bus, endpoint, message.sequence, 1), "Acknowledge local entity properties");
        values.clear();
        bindings.clear();
    }
    void Apply(const std::vector<uint8_t> &received, const std::vector<Binding> &bindings)
    {
        size_t position = 0;
        while (position < received.size())
        {
            if (sizeof(Value) > received.size() - position)
                throw std::runtime_error("Truncated local property header");
            Value v;
            std::memcpy(&v, received.data() + position, sizeof(v));
            position += sizeof(v);
            if (v.binding >= bindings.size() || v.bytes > received.size() - position)
                throw std::runtime_error("Invalid local property binding");
            const auto &b = bindings[v.binding];
            CRecvProxyData data{};
            data.m_pRecvProp = b.property;
            data.m_iElement = b.element;
            data.m_ObjectID = b.object;
            data.m_Value.m_Type = SendPropType(v.type);
            if (v.type == DPT_String)
                data.m_Value.m_pString = reinterpret_cast<const char *>(received.data() + position);
            else
                std::memcpy(&data.m_Value, v.numeric, sizeof(v.numeric));
            if (auto proxy = b.property->GetProxyFn())
                proxy(&data, b.base, b.output);
            if (b.cache)
            {
                b.cache->type = v.type;
                std::copy_n(v.numeric, 16, b.cache->numeric.begin());
                if (v.type == DPT_String)
                {
                    if (!b.cache->text) b.cache->text = std::make_unique<std::string>();
                    *b.cache->text = data.m_Value.m_pString;
                }
                else b.cache->text.reset();
                b.cache->valid = true;
                b.cache->sourceProxy = b.sourceProxy;
                b.cache->numericBytes = b.numericBytes;
            }
            position += v.bytes;
            ++properties;
        }
    }
    void Temp(IRecipientFilter &filter, float delay, const void *sender, const SendTable *table, int classId)
    {
        if (!peer || !sender || !table || !eventBus)
            throw std::runtime_error("Temporary entity has no accepted local connection");
        bool recipient = false;
        for (int i = 0; i < filter.GetRecipientCount(); ++i)
            if (filter.GetRecipientIndex(i) == 1)
                recipient = true;
        if (!recipient)
            return;
        ClientClass *type = nullptr;
        for (const auto &item : classes)
            if (item.second->m_pCreateEventFn && item.second->m_pRecvTable &&
                !strcmp(item.second->m_pRecvTable->GetName(), table->GetName()))
            {
                type = item.second;
                break;
            }
        if (!type)
            throw std::runtime_error(std::string("Missing temporary-entity receive table: ") +
                                     table->GetName());
        auto *object = type->m_pCreateEventFn();
        if (!object)
            throw std::runtime_error("Actual temporary-entity factory returned null");
        // TE 的对象由 SDK 管理（通常是单例）；只暂存接收绑定，不调用 Release/delete。
        // SDK owns TE instances (usually singletons); retain receive bindings, never Release/delete
        // them.
        auto savedValues = std::move(values);
        auto savedBindings = std::move(bindings);
        auto *savedUpdating = updating;
        updating = nullptr;
        captureOnly = true;
        struct Restore
        {
            Connection &owner;
            std::vector<uint8_t> &values;
            std::vector<Binding> &bindings;
            Replica *previous;
            ~Restore()
            {
                owner.captureOnly = false;
                owner.values = std::move(values);
                owner.bindings = std::move(bindings);
                owner.updating = previous;
            }
        } restore{*this, savedValues, savedBindings, savedUpdating};
        excluded.clear();
        Exclusions(const_cast<SendTable *>(table));
        Copy(const_cast<SendTable *>(table), type->m_pRecvTable, static_cast<const uint8_t *>(sender),
             object->GetDataTableBasePtr(), 0);
        if (values.size() > 65536 || !nextEvent)
            throw std::runtime_error("Temporary-entity packet exceeds transport limits");
        const auto token = nextEvent++;
        events.emplace(token, Event{object, std::move(bindings)});
        BlueClientMessage message{};
        message.size = sizeof(message);
        message.channel = 101;
        message.flags = filter.IsReliable() ? BLUE_MESSAGE_RELIABLE : 0;
        message.code = classId;
        message.object = token;
        // Source uses a negative delay for immediate events (e.g. grenade
        // explosions bypassing interpolation). Blue accepts elapsed seconds only.
        if(!std::isfinite(delay))throw std::runtime_error("Non-finite temporary-entity delay");
        message.delaySeconds = (std::max)(0.f,delay);
        message.byteCount = uint32_t(values.size());
        message.bitCount = message.byteCount * 8;
        strcpy_s(message.schema, "blue.local.tempentity.v1");
        const auto result = Transport().Submit(eventBus, &message, values.data(), &peer, 1);
        if (result != BlueEntityResult::Ok)
        {
            events.erase(token);
            Need(result, "Queue actual temporary entity");
        }
    }
    void PumpEvents()
    {
        for (int n = 0; n < 128; ++n)
        {
            BlueClientMessage message{sizeof(message)};
            uint32_t bytes = 0;
            const auto result = Transport().Read(eventBus, eventEndpoint, &message, nullptr, 0, &bytes);
            if (result == BlueEntityResult::NotReady)
                return;
            if (result != BlueEntityResult::Ok && result != BlueEntityResult::BufferTooSmall)
                Need(result, "Read temporary entity size");
            std::vector<uint8_t> data(bytes);
            Need(Transport().Read(eventBus, eventEndpoint, &message, data.data(), bytes, &bytes),
                 "Read actual temporary entity");
            const auto event = events.find(message.object);
            if (event == events.end())
                throw std::runtime_error("Unknown temporary entity delivery token");
            event->second.object->PreDataUpdate(DATA_UPDATE_CREATED);
            Apply(data, event->second.bindings);
            event->second.object->PostDataUpdate(DATA_UPDATE_CREATED);
            events.erase(event);
            Need(Transport().Complete(eventBus, eventEndpoint, message.sequence, 1),
                 "Acknowledge actual temporary entity");
        }
    }
    uint8_t StandardNumericBytes(SendVarProxyFn proxy, SendPropType type) const
    {
        if (!standardProxies) return 0;
        if (type == DPT_Int)
        {
            if (proxy == standardProxies->m_Int32ToInt32 || proxy == standardProxies->m_UInt32ToInt32) return 4;
            if (proxy == standardProxies->m_Int16ToInt32 || proxy == standardProxies->m_UInt16ToInt32) return 2;
            if (proxy == standardProxies->m_Int8ToInt32 || proxy == standardProxies->m_UInt8ToInt32) return 1;
        }
        if (type == DPT_Float && proxy == standardProxies->m_FloatToFloat) return 4;
        if (type == DPT_Vector && proxy == standardProxies->m_VectorToVector) return 12;
        return 0;
    }
    void FinishNumericTables(Replica &replica)
    {
        // Capture accepted values, never server memory that receive callbacks
        // could have changed after its corresponding send proxy ran.
        for (auto &[key, table] : replica.numericTables)
        {
            if (!table.rebuild) continue;
            table.rebuild = false;
            table.valid = true;
            table.bytes.resize(table.values.size() * table.stride);
            for (size_t i = 0; i < table.values.size(); ++i)
            {
                const auto *value = table.values[i];
                if (!value || !value->valid || value->sourceProxy != table.proxy || value->numericBytes != table.stride)
                {
                    table.valid = false;
                    break;
                }
                std::memcpy(table.bytes.data() + i * table.stride, value->numeric.data(), table.stride);
            }
        }
    }
    void Property(SendProp *s, RecvProp *r, const uint8_t *source, void *destination, void *output,
                  int element, int object, CachedValue **tableValue = nullptr)
    {
        if (!s->GetProxyFn() || !r->GetProxyFn() || s->GetType() != r->GetType())
            return;
        CachedValue *cached = nullptr;
        if (updating)
        {
            const ValueKey key{r,destination,element};
            const auto cursor=updating->propertyCursor++;
            auto &path=updating->propertyPath;
            // Reuse the decoded traversal, checking identity before every use.
            // Recipient proxies and variable array lengths can change the path.
            if(cursor<path.size() && path[cursor]->key==key)cached=&path[cursor]->value;
            else
            {
                auto *entry=updating->Received(key);
                cached=&entry->value;
                if(cursor==path.size())path.push_back(entry);
                else path[cursor]=entry;
            }
        }
        const auto proxy = s->GetProxyFn();
        if (tableValue) *tableValue = cached;
        // The SDK explicitly identifies its pure numeric proxies for engines.
        // Their output is determined solely by these source bytes. Custom
        // proxies, strings and recipient/table proxies always execute normally.
        if (fastNumericProxies && cached && cached->valid && cached->numericBytes &&
            cached->type == uint32_t(s->GetType()) && cached->sourceProxy == proxy)
        {
            // Classification is retained with the successfully received value;
            // the live function identity is still checked on every traversal.
            if (!std::memcmp(cached->numeric.data(), source + s->GetOffset(), cached->numericBytes))
            {
                if (validateNumericProxies)
                {
                    DVariant actual;
                    std::memset(&actual, 0, sizeof(actual));
                    actual.m_Type = s->GetType();
                    proxy(s, source, source + s->GetOffset(), &actual, element, object);
                    if (std::memcmp(cached->numeric.data(), &actual, 16))
                        throw std::runtime_error("Numeric proxy fast path differs from SDK output");
                    ++numericProxyChecks;
                }
                ++numericProxySkips;
                return;
            }
        }
        DVariant value;
        std::memset(&value, 0, sizeof(value));
        value.m_Type = s->GetType();
        proxy(s, source, source + s->GetOffset(), &value, element, object);
        size_t length = 0;
        if (s->GetType() == DPT_String)
        {
            if (!value.m_pString)
                value.m_pString = "";
            length = strnlen_s(value.m_pString, 4096) + 1;
            if (length > 4096)
                throw std::runtime_error("Oversized local string property");
        }
        if (cached)
        {
            if (cached->valid && cached->type == uint32_t(s->GetType()) &&
                (length ? cached->text && *cached->text == value.m_pString
                        : std::memcmp(cached->numeric.data(), &value, 16) == 0))
                return;
        }
        // 只有真实变化才触发 SDK 的更新回调和消息传输；常量属性不反复重置客户端。
        // Dispatch SDK updates/transport only for changed values, preserving unchanged client state.
        BeginUpdate();
        if (values.size() + sizeof(Value) + length > 60000)
            Flush();
        Value v{};
        v.binding = uint32_t(bindings.size());
        v.type = uint32_t(s->GetType());
        v.bytes = uint32_t(length);
        if (!length)
            std::memcpy(v.numeric, &value, sizeof(v.numeric));
        bindings.push_back({r, destination, output, element, object, cached, proxy,
                            StandardNumericBytes(proxy, s->GetType())});
        const auto first = values.size();
        values.resize(first + sizeof(v) + length);
        std::memcpy(values.data() + first, &v, sizeof(v));
        if (length)
            std::memcpy(values.data() + first + sizeof(v), value.m_pString, length);
    }
    void Copy(SendTable *send, RecvTable *receive, const uint8_t *source, void *destination, int object,
              int depth = 0)
    {
        if (!send || !receive || !source || !destination || depth > 64)
            throw std::runtime_error("Invalid local property table");
        auto [schema,inserted]=propertySchemas.try_emplace(SchemaKey{schemaRoot,send,receive});
        if(inserted){
            for (int n = 0; n < send->GetNumProps(); ++n)
        {
            auto *s = send->GetProp(n);
            if (s->GetFlags() & (SPROP_EXCLUDE | SPROP_INSIDEARRAY) ||
                exclusionSchemas.at(schemaRoot).count({send->GetName(), s->GetName()}))
                continue;
            auto &lookup = receiveLookup[receive];
            if (lookup.empty())
                for (int i = 0; i < receive->GetNumProps(); ++i)
                    if (!receive->GetProp(i)->IsInsideArray())
                        lookup.emplace(receive->GetProp(i)->GetName(), receive->GetProp(i));
            const auto found = lookup.find(s->GetName());
            RecvProp *r = found == lookup.end() ? nullptr : found->second;
            if (!r || s->GetType() != r->GetType())
                continue;
            schema->second.properties.emplace_back(s,r);
        }
            auto &plan = schema->second;
            // SendPropArray3 is a flat datatable, rather than DPT_Array. Only
            // dense tables composed entirely of one standard numeric proxy qualify.
            if (plan.properties.size() >= 4 && plan.properties.size() == size_t(send->GetNumProps()))
            {
                auto *first = plan.properties.front().first;
                plan.proxy = first->GetProxyFn();
                plan.type = first->GetType();
                plan.stride = StandardNumericBytes(plan.proxy, plan.type);
                if (plan.stride < 4) plan.stride = 0;
                for (size_t i = 0; plan.stride && i < plan.properties.size(); ++i)
                {
                    const auto [s,r] = plan.properties[i];
                    if (s->GetOffset() != int(i * plan.stride) || s->GetType() != plan.type ||
                        s->GetProxyFn() != plan.proxy || !r->GetProxyFn()) plan.stride = 0;
                }
            }
        }
        const auto &plan = schema->second;
        NumericTableCache *numeric = nullptr;
        if (fastNumericProxies && updating && plan.stride)
        {
            auto &table = updating->numericTables[{schemaRoot,send,receive,destination}];
            bool live = true;
            size_t liveIndex = 0;
            for (const auto [s,r] : plan.properties)
            {
                if (s->GetProxyFn() != plan.proxy || s->GetType() != plan.type ||
                    s->GetOffset() != int(liveIndex * plan.stride) ||
                    r->GetType() != plan.type || !r->GetProxyFn()) { live = false; break; }
                ++liveIndex;
            }
            if (live && table.valid && table.stride == plan.stride && table.proxy == plan.proxy &&
                table.values.size() == plan.properties.size() &&
                !std::memcmp(table.bytes.data(), source, table.bytes.size()))
            {
                if (validateNumericProxies)
                    for (size_t i = 0; i < plan.properties.size(); ++i)
                    {
                        const auto [s,r] = plan.properties[i];
                        DVariant actual;std::memset(&actual,0,sizeof(actual));actual.m_Type=plan.type;
                        plan.proxy(s,source,source+s->GetOffset(),&actual,0,object);
                        if (std::memcmp(table.values[i]->numeric.data(),&actual,16))
                            throw std::runtime_error("Numeric table fast path differs from SDK output");
                        ++numericProxyChecks;
                    }
                updating->propertyCursor += plan.properties.size();
                numericProxySkips += plan.properties.size();
                ++numericTableSkips;
                return;
            }
            table.valid = false;
            table.rebuild = live;
            if (live)
            {
                table.stride = plan.stride;table.proxy = plan.proxy;
                table.values.assign(plan.properties.size(),nullptr);
                numeric = &table;
            }
        }
        size_t planIndex = 0;
        for(const auto &[s,r]:plan.properties)
        {
            auto *output = static_cast<uint8_t *>(destination) + r->GetOffset();
            // 逐属性只保存位置；异常诊断请求时才格式化字符串。
            // Record cheap locations per property; format only when a fault requests diagnostics.
            replicationLocation = {object, int(s->GetType()), s->GetOffset(),     r->GetOffset(),
                                   depth,  send->GetName(),   receive->GetName(), s->GetName(),
                                   source, destination};
            if (s->GetType() == DPT_DataTable)
            {
                CSendProxyRecipients recipients;
                recipients.SetAllRecipients();
                const auto *input =
                    s->GetDataTableProxyFn()
                        ? s->GetDataTableProxyFn()(s, source, source + s->GetOffset(), &recipients, object)
                        : source + s->GetOffset();
                if (!input || !recipients.m_Bits.Get(0))
                    continue;
                void *nested = output;
                if (auto proxy = r->GetDataTableProxyFn())
                    proxy(r, &nested, output, object);
                if (nested)
                    Copy(s->GetDataTable(), r->GetDataTable(), static_cast<const uint8_t *>(input), nested,
                         object, depth + 1);
            }
            else if (s->GetType() == DPT_Array)
            {
                const int count =
                    s->GetArrayLengthProxy() ? s->GetArrayLengthProxy()(source, object) : s->GetNumElements();
                if (count < 0 || count > s->GetNumElements() || count > r->GetNumElements())
                    throw std::runtime_error("Local array length exceeds schema");
                bool changed = true;
                int *previous = nullptr;
                if (updating)
                {
                    auto entry = updating->lengths.try_emplace({r, destination}, -1);
                    previous = &entry.first->second;
                    changed = *previous != count;
                }
                if (changed)
                {
                    BeginUpdate();
                    Flush();
                    if (auto length = r->GetArrayLengthProxy())
                        length(destination, object, count);
                    if (previous)
                        *previous = count;
                }
                for (int i = 0; i < count; ++i)
                    Property(s->GetArrayProp(), r->GetArrayProp(),
                             source + s->GetOffset() + i * s->GetElementStride(), destination,
                             output + i * r->GetElementStride() + r->GetArrayProp()->GetOffset(), i, object);
            }
            else
                Property(s, r, source, destination, output, 0, object,
                         numeric ? &numeric->values[planIndex] : nullptr);
            ++planIndex;
        }
    }
    bool SoloSnapshot()const{
        if(CommandLine()->CheckParm("-blue_full_replication"))return false;
        const auto& api=BlueWorldServiceBinding::Acquire<BlueClientConnectionAPI>("BlueEngine_GetClientConnectionAPI",1);
        uint32_t allowed=0;Need(api.CanUseSoloSnapshot(BlueBridge_GetGameHost(),peer,&allowed),"Read native local-only snapshot policy");
        return allowed!=0;
    }
    void Snapshot(bool dispatchChanges = true)
    {
        uint64_t preparedFrame=UINT64_MAX;
        const auto ticket = g_engineServer->Transmission().BeginDelivery(0,lastPreparedSnapshotFrame,&preparedFrame);
        // Rendering between server ticks does not create another network packet.
        // Keep prediction's packet history tied to actual prepared snapshots.
        if(dispatchChanges&&preparedFrame!=UINT64_MAX&&preparedFrame==lastPreparedSnapshotFrame)return;
        lastPreparedSnapshotFrame=preparedFrame;
        lastSnapshotTime = g_activeServerGlobals->curtime;
        // 本地命令已同步交付且本帧 GameFrame 已返回；将真实已处理序号交给 SDK 预测历史。
        // Commands were delivered synchronously and GameFrame completed; acknowledge their processed
        // sequence through the SDK prediction history instead of leaving its original state frozen.
        const int newlyAcknowledged = command - acknowledgedCommand;
        prediction->PreEntityPacketReceived(newlyAcknowledged, g_activeServerGlobals->framecount);
        g_clientGlobals.curtime = g_activeServerGlobals->curtime;
        g_clientGlobals.frametime = g_activeServerGlobals->frametime;
        g_clientGlobals.tickcount = g_activeServerGlobals->tickcount;
        g_clientGlobals.framecount = g_activeServerGlobals->framecount;
        g_clientGlobals.realtime = g_activeServerGlobals->realtime;
        Tables();
        g_testClient->FrameStageNotify(FRAME_NET_UPDATE_START);
        const bool solo=SoloSnapshot();
        uint32_t visited=0,skipped=0;
        ++snapshotSerial;
        for (int index = 0; index < g_engineServer->Entities().Capacity(); ++index)
        {
            auto *edict = g_engineServer->Entities().At(index);
            if (edict->IsFree() || !edict->GetUnknown() || !edict->m_pNetworkable)
                continue;
            auto *server = edict->m_pNetworkable;
            auto *type = server->GetServerClass();
            if (!type)
                continue;
            const auto found = classes.find(type->GetName());
            if (found == classes.end())
                throw std::runtime_error(std::string("Missing client entity class: ") + type->GetName());
            auto *client = found->second;
            if (!client->m_pCreateFn)
                continue;
            auto &replica = replicas[index];
            if (replica.object && (replica.serial != edict->m_NetworkSerialNumber || replica.type != client))
            {
                replica.object->Release();
                replica = {};
            }
            replica.snapshotSeen=snapshotSerial;
            const bool created = !replica.object;
            ++visited;
            // The SDK's network-variable dirty contract is authoritative. An
            // existing clean entity retains its prior client state without
            // re-running every send proxy. New/reused entities always pack fully.
            if(solo && !created && !edict->HasStateChanged()){++skipped;continue;}
            if (created)
            {
                replica.object = client->m_pCreateFn(index, edict->m_NetworkSerialNumber);
                replica.serial = edict->m_NetworkSerialNumber;
                replica.type = client;
                if (!replica.object)
                    throw std::runtime_error("Actual client entity creation returned null");
            }
            const auto update = created ? DATA_UPDATE_CREATED : DATA_UPDATE_DATATABLE_CHANGED;
            // PreDataUpdate 会自行登记 OnPreDataChanged，不能重复调用或绕过 SDK 事件队列。
            // PreDataUpdate registers OnPreDataChanged itself; preserve the SDK's event lifecycle.
            updating = &replica;
            replica.propertyCursor=0;
            updateKind = update;
            updateBegun = false;
            if (created)
                BeginUpdate();
            excluded.clear();
            Exclusions(type->m_pTable);
            Copy(type->m_pTable, client->m_pRecvTable,
                 reinterpret_cast<const uint8_t *>(server->GetBaseEntity()),
                 replica.object->GetDataTableBasePtr(), index);
            Flush();
            FinishNumericTables(replica);
            if (updateBegun)
                replica.object->PostDataUpdate(update);
            updating = nullptr;
            if (created)
                replica.object->NotifyShouldTransmit(SHOULDTRANSMIT_START);
        }
        for (auto it = replicas.begin(); it != replicas.end();)
            if (it->second.snapshotSeen!=snapshotSerial)
            {
                it->second.object->NotifyShouldTransmit(SHOULDTRANSMIT_END);
                it->second.object->Release();
                it = replicas.erase(it);
            }
            else
                ++it;
        g_testClient->FrameStageNotify(FRAME_NET_UPDATE_POSTDATAUPDATE_START);
        if (dispatchChanges)
            processDataChanges();
        g_testClient->FrameStageNotify(FRAME_NET_UPDATE_POSTDATAUPDATE_END);
        g_testClient->FrameStageNotify(FRAME_NET_UPDATE_END);
        prediction->PostNetworkDataReceived(newlyAcknowledged);
        predictionSnapshotFrame = g_activeServerGlobals->framecount;
        acknowledgedCommand = command;
        ++updates;
        g_engineServer->Transmission().FinishDelivery(0, ticket);
        // All state in this local-only snapshot is now consumed. Never clear
        // shared dirtiness while another real recipient may still need it.
        if(solo)g_engineServer->Entities().BeginChangeFrame();
        if(updates%120==0){char text[160];std::snprintf(text,sizeof(text),"[ReplicationProfile] entities=%u clean=%u packed=%u solo=%u",visited,skipped,visited-skipped,unsigned(solo));Log(BlueTier0LogLevel::Debug,text);}
        if(updates%120==0){char text[192];std::snprintf(text,sizeof(text),"[ProxyProfile] numeric_skips=%llu verified=%llu tables=%llu",static_cast<unsigned long long>(numericProxySkips),static_cast<unsigned long long>(numericProxyChecks),static_cast<unsigned long long>(numericTableSkips));Log(BlueTier0LogLevel::Debug,text);}
        if (updates == 30)
            Log(BlueTier0LogLevel::Info, "Local client received thirty actual entity snapshots.");
        if (updates == 60)
            Log(BlueTier0LogLevel::Info, "Local client received sixty actual entity snapshots.");
    }
    void Start(const char *map)
    {
        HMODULE clientModule = nullptr;
        if (!GetModuleHandleExW(
                GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                reinterpret_cast<LPCWSTR>((*reinterpret_cast<void ***>(g_testClient))[0]), &clientModule))
            throw std::runtime_error("Cannot locate actual client module");
        processDataChanges = reinterpret_cast<void(__cdecl *)()>(
            GetProcAddress(clientModule, "BlueSourceClient_ProcessDataChanges"));
        if (!processDataChanges)
            throw std::runtime_error("Rebuild client.dll: BlueSourceClient_ProcessDataChanges is missing");
        renderModels = reinterpret_cast<uint32_t(__cdecl *)(BlueSourceModelVisitor)>(
            GetProcAddress(clientModule, "BlueSourceClient_RenderModels"));
        readView = reinterpret_cast<uint32_t(__cdecl *)(BlueSourceViewPacket *)>(
            GetProcAddress(clientModule, "BlueSourceClient_ReadView"));
        if (!readView) throw std::runtime_error("Rebuild client.dll: actual client view export is missing");
        if (!renderModels)
            throw std::runtime_error("Rebuild actual client.dll: model pose exporter missing");
        const auto clientFactory =
            reinterpret_cast<CreateInterfaceFn>(GetProcAddress(clientModule, "CreateInterface"));
        prediction =
            clientFactory
                ? static_cast<IPrediction *>(clientFactory(VCLIENT_PREDICTION_INTERFACE_VERSION, nullptr))
                : nullptr;
        if (!prediction)
            throw std::runtime_error("Actual client prediction interface is unavailable");
        const auto factory =
            reinterpret_cast<CreateInterfaceFn>(GetProcAddress(g_serverModule, "CreateInterface"));
        int code = 1;
        clients = factory
                      ? static_cast<IServerGameClients *>(factory(INTERFACEVERSION_SERVERGAMECLIENTS, &code))
                      : nullptr;
        if (!clients || code)
            throw std::runtime_error("Actual ServerGameClients unavailable for local connection");
        standardProxies = g_testServer->GetStandardSendProxies();
        fastNumericProxies = !CommandLine()->CheckParm("-blue_full_property_proxies");
        validateNumericProxies = CommandLine()->CheckParm("-blue_validate_property_proxies") != nullptr;
        numericProxySkips = numericProxyChecks = 0;
        numericTableSkips = 0;
        std::set<RecvTable *> receiveTables;
        std::set<SendTable *> sendTables;
        for (auto *c = g_testClient->GetAllClasses(); c; c = c->m_pNext)
        {
            classes[c->GetName()] = c;
            InitializeReceive(c->m_pRecvTable, receiveTables);
        }
        int classID = 0;
        for (auto *c = g_testServer->GetAllServerClasses(); c; c = c->m_pNext, ++classID)
        {
            InitializeSend(c->m_pTable, sendTables);
            c->m_ClassID = classID;
            auto it = classes.find(c->GetName());
            if (it != classes.end())
                it->second->m_ClassID = classID;
        }
        std::string name = map;
        if (name.rfind("maps/", 0) == 0)
            name.erase(0, 5);
        if (name.size() > 4 && name.substr(name.size() - 4) == ".bsp")
            name.resize(name.size() - 4);
        Tables();
        // SDK 的预初始化服务会立即读取 GetLevelName；此时地图名必须已完整发布。
        // SDK pre-initialization immediately reads GetLevelName; publish the complete name first.
        const std::string levelPath = "maps/" + name + ".bsp";
        Need(ClientAPI().SetText(BlueBridge_GetNativeClientHost(), BlueClientText::Level, levelPath.c_str()),
             "Publish level before client pre-initialization");
        clientLevel = true;
        Log(BlueTier0LogLevel::Info, "Calling actual client LevelInitPreEntity.");
        g_testClient->LevelInitPreEntity(name.c_str());
        Log(BlueTier0LogLevel::Info,
            "Actual client LevelInitPreEntity completed; accepting local connection.");
        player = g_engineServer->Entities().Create(1, g_activeServerGlobals->curtime);
        if (!player)
            throw std::runtime_error("Cannot reserve local player edict");
        char reason[256]{};
        accepted = clients->ClientConnect(player, "Player", "loopback", reason, sizeof(reason));
        if (!accepted)
            throw std::runtime_error(reason[0] ? reason : "Actual server rejected local client");
        BlueHostClientRegistration registration{sizeof(registration), 0, BLUE_HOST_CLIENT_LOCAL, "Player"};
        BlueHostClientInfo info{sizeof(info)};
        Need(BlueGameHostBinding::Get().RegisterClient(BlueBridge_GetGameHost(), &registration, &info),
             "Register accepted local client");
        peer = info.client;
        Need(Transport().Create(BlueBridge_GetGameHost(), &bus), "Create local property transport");
        Need(Transport().Attach(bus, peer, &endpoint), "Attach local property transport");
        Need(Transport().Create(BlueBridge_GetGameHost(), &eventBus),
             "Create local temporary-event transport");
        Need(Transport().Attach(eventBus, peer, &eventEndpoint), "Attach local temporary-event transport");
        Log(BlueTier0LogLevel::Info, "Calling actual local ClientPutInServer.");
        clients->ClientPutInServer(player, "Player");
        if (!player->GetUnknown())
            throw std::runtime_error("ClientPutInServer did not create a player");
        Log(BlueTier0LogLevel::Info, "Calling actual local ClientActive.");
        clients->ClientActive(player, false);
        g_engineServer->PrepareClientTransmission(0);
        Snapshot(false);
        Log(BlueTier0LogLevel::Info, "Calling actual client LevelInitPostEntity.");
        g_testClient->LevelInitPostEntity();
        processDataChanges();
        active = true;
        previous = BlueTier0Binding::Get().ElapsedSeconds();
        Authority(true);
        PublishView();
        Log(BlueTier0LogLevel::Info,
            "Local client accepted, real entities received and client level initialized.");
    }
    void Frame()
    {
        if (!active)
            return;

        // 客户端帧成本拆分：先量出每个阶段，再决定优化哪里。
        // Break the client frame down per stage before optimizing anything.
        using ProfileClock = std::chrono::steady_clock;
        static double snapshotMS = 0, predictMS = 0, hudMS = 0, viewMS = 0, staticMS = 0,
                      modelsMS = 0, endMS = 0;
        static uint32_t profileFrames = 0;

        auto mark = ProfileClock::now();
        const auto stage = [&](double &bucket)
        {
            const auto now = ProfileClock::now();
            bucket += std::chrono::duration<double, std::milli>(now - mark).count();
            mark = now;
        };

        // 渲染帧可能没有模拟 tick；先保存增量，避免高帧率时鼠标移动被下一帧覆盖。
        // A render frame may contain no simulation tick; retain mouse deltas until a command consumes them.
        SampleInput();
        Snapshot();
        stage(snapshotMS);
        // 模拟 tick 与显示帧分离：真实渲染阶段推进插值、客户端动画与附着实体。
        // Separate simulation ticks from display frames; the real render stage updates interpolation,
        // client-side animation and attachment entities.
        g_clientGlobals.curtime = g_serverLifecycle.RenderTime();
        g_clientGlobals.framecount = g_activeServerGlobals->framecount;
        g_clientGlobals.tickcount = g_activeServerGlobals->tickcount;
        g_clientGlobals.realtime = g_activeServerGlobals->realtime;
        // 动画推进依赖真实帧时间：夹到一个 tick 会让低帧率下的动作放慢。
        // Animation advances by the real frame delta; clamping to one tick slows
        // every animation down when the frame rate is low.
        g_clientGlobals.frametime = (std::min)(g_activeServerGlobals->absoluteframetime, 0.25f);
        g_clientGlobals.absoluteframetime = g_activeServerGlobals->absoluteframetime;
        g_clientGlobals.interpolation_amount = g_serverLifecycle.InterpolationFraction();
        prediction->Update(predictionSnapshotFrame, true, acknowledgedCommand, command);
        stage(predictMS);
        // 客户端的 HUD/input 回调现在具有真实的本地玩家对象。
        // HUD/input callbacks now have a real local player entity.
        if(BlueBridge_PrepareClientVGUI())g_testClient->HudVidInit();
        g_testClient->HudUpdate(true);
        Need(ClientAPI().Options(BlueBridge_GetNativeClientHost(), BlueClientGameplayUI,
                                 BlueBridge_HasKeyboardPopup() ? BlueClientGameplayUI : 0),
             "Publish real client popup input ownership");
        stage(hudMS);
        PrepareViewControl();
        if (!g_activeServerGlobals->simTicksThisFrame && bufferedInput.active &&
            g_clientGlobals.frametime > 0 && (pendingPitch != 0 || pendingYaw != 0))
        {
            BlueClientStatus status{sizeof(status)};
            Need(ClientAPI().Read(BlueBridge_GetNativeClientHost(), &status), "Read mouse preview ownership");
            if (!(status.flags & (BlueClientUIVisible | BlueClientGameplayUI | BlueClientConsole)))
            {
                // ExtraMouseSample uses the SDK sensitivity/filtering and updates
                // local prediction without encoding a command or advancing physics.
                // The next CreateMove starts from these angles, so consume once.
                BlueSourceBridge::StageMouseDelta(-pendingYaw * 10.f, pendingPitch * 10.f);
                pendingPitch = pendingYaw = 0;
                g_testClient->ExtraMouseSample(g_clientGlobals.frametime, true);
            }
        }
        g_testClient->FrameStageNotify(FRAME_RENDER_START);
        PublishView(false);
        stage(viewMS);
        BlueBridge_BeginModelFrame(g_clientGlobals.curtime);
        BlueBridge_DrawStaticModels();
        stage(staticMS);
        renderModels(BlueBridge_SubmitModelPacket);
        stage(modelsMS);
        g_testClient->FrameStageNotify(FRAME_RENDER_END);
        stage(endMS);

        if (++profileFrames % 60 == 0)
        {
            char text[256]{};
            std::snprintf(text, sizeof(text),
                          "[ClientProfile] snapshot=%.3f predict=%.3f hud=%.3f view=%.3f "
                          "static=%.3f models=%.3f end=%.3f ms",
                          snapshotMS, predictMS, hudMS, viewMS, staticMS, modelsMS, endMS);
            BlueTier0Binding::Get().WriteText(BlueTier0LogLevel::Debug, "ClientProfile", text);

            snapshotMS = predictMS = hudMS = viewMS = staticMS = modelsMS = endMS = 0;
        }
    }
    void Stop()
    {
        // 在 LevelShutdown 前直接释放已按下的游戏命令，避免切图后遗留卡键。
        // Release held game commands before LevelShutdown without pumping a reentrant command queue.
        if (active)
            for (const auto &held : heldBindings)
            {
                if (g_testClient) g_testClient->IN_KeyEvent(0, held.first, held.second.c_str());
                std::string release = held.second;
                release[0] = '-';
                release += " " + std::to_string(int(held.first));
                CCommand parsed;
                auto *registry = BlueBridge_GetCvarInterface();
                if (registry && parsed.Tokenize(release.c_str()) && parsed.ArgC())
                    if (auto *command = registry->FindCommand(parsed[0])) command->Dispatch(parsed);
            }
        heldBindings.clear();
        BlueSourceBridge::StageMouseDelta(0, 0);
        active = false;
        hasLocalView = false;
        lastSnapshotTime = 0;
        lastPreparedSnapshotFrame=UINT64_MAX;
        acknowledgedCommand = 0;
        Need(ClientAPI().Options(BlueBridge_GetNativeClientHost(), BlueClientGameplayUI, 0),
             "Release client popup input ownership");
        BlueBridge_ResetClientEffects();
        BlueBridge_ResetModelRendering();
        renderModels = nullptr;
        readView = nullptr;
        if (playerAuthority)
            Authority(false);
        if (clientLevel)
        {
            clientLevel = false;
            g_testClient->LevelShutdown();
            replicas.clear();
        }
        if (peer)
        {
            if (player && accepted && player->GetUnknown())
                clients->ClientDisconnect(player);
            Need(BlueGameHostBinding::Get().UnregisterClient(BlueBridge_GetGameHost(), peer),
                 "Unregister local client");
            peer = 0;
        }
        if (bus)
        {
            Need(Transport().Destroy(bus), "Destroy local property transport");
            bus = endpoint = 0;
        }
        if (eventBus)
        {
            Need(Transport().Destroy(eventBus), "Destroy temporary-event transport");
            eventBus = eventEndpoint = 0;
        }
        events.clear();
        if (player && !player->GetUnknown())
            g_engineServer->Entities().Remove(player, g_activeServerGlobals->curtime);
        player = nullptr;
        accepted = false;
        classes.clear();
        receiveLookup.clear();
        propertySchemas.clear();exclusionSchemas.clear();schemaRoot=nullptr;
        updating = nullptr;
        if (clientTables)
            clientTables->RemoveAllTables();
        clientTables = nullptr;
        synchronizedTables.clear();
        updates = properties = 0;
        standardProxies = nullptr;
        numericProxySkips = numericProxyChecks = 0;
        numericTableSkips = 0;
        command = 0;
        heldInput = 0;
        heldBindings.clear();
        bufferedInput = {};
        pendingPitch = pendingYaw = 0;
        processDataChanges = nullptr;
        prediction = nullptr;
        predictionSnapshotFrame = 0;
        Need(ClientAPI().SetText(BlueBridge_GetNativeClientHost(), BlueClientText::Level, ""),
             "Clear local level");
    }
};
Connection connection;
} // namespace LocalSource
void BlueBridge_BeforeServerTick(float interval)
{
    LocalSource::connection.Input(interval);
}
float BlueBridge_GetLocalSnapshotTime()
{
    return LocalSource::connection.lastSnapshotTime;
}
void BlueBridge_FireLocalClientEvents()
{
    if (LocalSource::connection.active)
        LocalSource::connection.PumpEvents();
}
// 与真实输入事件共用转换入口；只接受原生按键编号，不让 SDK 枚举越过边界。
// Share the real input conversion entry; callers supply native keys, never SDK enums.
void BlueBridge_DispatchGameplayKey(uint32_t nativeKey, bool down)
{
    LocalSource::connection.KeyEvent(BlueSourceInput::Source(nativeKey), down);
}
bool BlueBridge_DeliverClientCommand(const char *line)
{
    auto &local = LocalSource::connection;
    if (!local.active || !local.clients || !local.player || !line)
        return false;
    CCommand command;
    if (!command.Tokenize(line) || !command.ArgC())
        return false;
    local.clients->SetCommandClient(0);
    local.clients->ClientCommand(local.player, command);
    return true;
}
void BlueBridge_DeliverTempEntity(IRecipientFilter &filter, float delay, const void *sender,
                                  const SendTable *table, int id)
{
    LocalSource::connection.Temp(filter, delay, sender, table, id);
}
extern "C" BLUE_BRIDGE_API const char *__cdecl BlueBridge_GetReplicationDiagnostic()
{
    const auto &d = LocalSource::replicationLocation;
    std::snprintf(
        LocalSource::replicationDiagnostic, sizeof(LocalSource::replicationDiagnostic),
        "entity=%d table=%s receive=%s property=%s type=%d source=%p destination=%p offsets=%d/%d depth=%d",
        d.object, d.send, d.receive, d.property, d.type, d.source, d.destination, d.sendOffset,
        d.receiveOffset, d.depth);
    return LocalSource::replicationDiagnostic;
}
