// Copyright (c) 2026 Error7E35 Studio (Blue Engine contributions).
// See the repository LICENSE.txt for Blue Engine licensing terms.

// Source 的窄字符 ABI 只在 Bridge 内使用。
// Keep the Source narrow-character ABI inside Bridge.
#ifdef _UNICODE
#undef _UNICODE
#endif
#ifdef UNICODE
#undef UNICODE
#endif
#ifndef COMPILER_MSVC
#define COMPILER_MSVC 1
#endif
#if defined(_M_X64)
#ifndef COMPILER_MSVC64
#define COMPILER_MSVC64 1
#endif
#ifndef PLATFORM_64BITS
#define PLATFORM_64BITS 1
#endif
#endif

#include "BridgeExport.h"
#include "BlueTier0Binding.h"
#include "ContentSystem.h"
#include "SourceKeyValues.h"
#include <algorithm>
#include <array>
#include <cassert>
#include <cstdint>
#include <cstring>
#include <memory>
#include <string>
#include <thread>
#include <type_traits>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>
#include "igameevents.h"
#include "tier1/KeyValues.h"

// KeyValues 和 bitbuf 的真实 SDK 实现来自 tier1.lib，不能用空对象替代。
// Link the matching SDK x64 tier1.lib for KeyValues and bitbuf implementations.
extern "C" BLUE_BRIDGE_API uint32_t __cdecl
BlueBridge_RegisterSourceTestInterface(const char*, void*);
void BlueBridge_UnregisterSourceTestInterface(const char*, void*);

namespace
{
    void Report(const std::string& text)
    {
        BlueTier0Binding::Get().WriteText(
            BlueTier0LogLevel::Warning, "GameEvents", text.c_str());
    }

    struct DeleteKeys
    {
        void operator()(KeyValues* p) const { if (p) p->deleteThis(); }
    };
    using Keys = std::unique_ptr<KeyValues, DeleteKeys>;

    enum class FieldType { Local, String, Float, Long, Short, Byte, Bool, Uint64 };
    struct Field { std::string name; FieldType type; };
    struct Definition
    {
        std::string name;
        std::vector<Field> fields;
        int id = 0;
        bool reliable = false;
        bool local = false;
    };

    bool ParseType(const std::string& text, FieldType& type)
    {
        if (text == "local" || text == "none") type = FieldType::Local;
        else if (text == "string") type = FieldType::String;
        else if (text == "float") type = FieldType::Float;
        else if (text == "long") type = FieldType::Long;
        else if (text == "short") type = FieldType::Short;
        else if (text == "byte") type = FieldType::Byte;
        else if (text == "bool") type = FieldType::Bool;
        else if (text == "uint64") type = FieldType::Uint64;
        else return false;
        return true;
    }

    // 真实 IGameEvent 对象；GetDataKeys 返回同一份 SDK KeyValues 数据。
    // A concrete event whose SDK KeyValues is shared by all access methods.
    class Event final : public IGameEvent
    {
    public:
        explicit Event(std::shared_ptr<const Definition> description)
            : definition(std::move(description)), data(new KeyValues(definition->name.c_str())) {}

        const char* GetName() const override { return definition->name.c_str(); }
        bool IsReliable() const override { return definition->reliable; }
        bool IsLocal() const override { return definition->local; }
        bool IsEmpty(const char* key = nullptr) override { return data->IsEmpty(key); }
        bool GetBool(const char* key = nullptr, bool value = false) const override
        { return data->GetBool(key, value); }
        int GetInt(const char* key = nullptr, int value = 0) const override
        { return data->GetInt(key, value); }
        float GetFloat(const char* key = nullptr, float value = 0) const override
        { return data->GetFloat(key, value); }
        const char* GetString(const char* key = nullptr, const char* value = "") const override
        { return data->GetString(key, value); }
        uint64 GetUint64(const char* key = nullptr, uint64 value = 0) const override
        { return data->GetUint64(key, value); }
        const wchar_t* GetWString(const char* key = nullptr, const wchar_t* value = L"") const override
        { return data->GetWString(key, value); }
        const void* GetPtr(const char* key = nullptr) const override
        { return data->GetPtr(key); }
        void SetBool(const char* key, bool value) override { data->SetBool(key, value); }
        void SetInt(const char* key, int value) override { data->SetInt(key, value); }
        void SetFloat(const char* key, float value) override { data->SetFloat(key, value); }
        void SetString(const char* key, const char* value) override { data->SetString(key, value ? value : ""); }
        void SetUint64(const char* key, uint64 value) override { data->SetUint64(key, value); }
        void SetWString(const char* key, const wchar_t* value) override { data->SetWString(key, value ? value : L""); }
        void SetPtr(const char* key, const void* value) override
        { data->SetPtr(key, const_cast<void*>(value)); }
        KeyValues* GetDataKeys() const override { return data.get(); }

        bool ForEventData(IGameEventVisitor2* visitor) const override
        {
            if (!visitor) return false;
            // 回调可以修改原事件；遍历独立快照，避免迭代器和字符串失效。
            // Visit a snapshot so mutation in a visitor cannot invalidate iteration.
            Keys snapshot(data->MakeCopy());
            for (KeyValues* key = snapshot->GetFirstSubKey(); key; key = key->GetNextKey())
            {
                const char* name = key->GetName();
                bool keepGoing = true;
                const auto field = std::find_if(definition->fields.begin(), definition->fields.end(),
                    [name](const Field& f) { return f.name == name; });
                if (field != definition->fields.end() && field->type == FieldType::Bool)
                    keepGoing = visitor->VisitBool(name, key->GetBool());
                else switch (key->GetDataType())
                {
                case KeyValues::TYPE_STRING: keepGoing = visitor->VisitString(name, key->GetString()); break;
                case KeyValues::TYPE_FLOAT: keepGoing = visitor->VisitFloat(name, key->GetFloat()); break;
                case KeyValues::TYPE_INT: keepGoing = visitor->VisitInt(name, key->GetInt()); break;
                case KeyValues::TYPE_UINT64: keepGoing = visitor->VisitUint64(name, key->GetUint64()); break;
                case KeyValues::TYPE_WSTRING: keepGoing = visitor->VisitWString(name, key->GetWString()); break;
                case KeyValues::TYPE_PTR: keepGoing = visitor->VisitLocal(name, key->GetPtr()); break;
                default: keepGoing = visitor->VisitLocal(name, nullptr); break;
                }
                if (!keepGoing) return false;
            }
            return true;
        }

        std::shared_ptr<const Definition> definition;
        Keys data;
    };
    static_assert(!std::is_abstract<Event>::value, "All SDK IGameEvent methods must be implemented.");

    class Events final : public IGameEventManager2
    {
        struct Listener
        {
            IGameEventListener2* object;
            std::string name;
            bool server;
            uint64_t generation;
        };
    public:
        explicit Events(std::unique_ptr<ContentSystem> content)
            : m_content(std::move(content)), m_owner(std::this_thread::get_id()) {}

        ~Events() override
        {
            // 游戏 DLL 已卸载，不调用任何 listener 虚函数。
            // Game DLLs are gone; never invoke listener virtual methods here.
            for (auto& item : m_owned) delete item.second;
        }

        int LoadEventsFromFile(const char* filename) override
        {
            Check();
            if (!filename || !*filename) return 0;
            std::vector<uint8_t> bytes;
            std::string source, error;
            if (!m_content->ReadFile(filename, bytes, source, error))
            { Report(std::string(filename) + ": " + error); return 0; }
            if (bytes.empty()) { Report(std::string(filename) + ": empty event definition file."); return 0; }
            BlueSource::KeyValuesDocument document;
            if (!BlueSource::ParseKeyValues(std::string_view(
                reinterpret_cast<const char*>(bytes.data()), bytes.size()), document, error))
            { Report(std::string(filename) + ": " + error); return 0; }

            // 先校验整份文件，再一次性提交；坏文件不留下半份定义。
            // Validate the complete file before committing definitions.
            auto pending = m_definitions;
            auto ids = m_ids;
            int loaded = 0;
            for (const auto& root : document.roots)
            {
                if (!root.isBlock) continue;
                for (const auto& node : root.children)
                {
                    if (!node.isBlock || node.key.empty() || node.key.size() >= MAX_EVENT_NAME_LENGTH)
                    { Report("Invalid event description in " + std::string(filename)); return 0; }
                    auto definition = std::make_shared<Definition>();
                    definition->name = node.key;
                    std::unordered_set<std::string> names;
                    for (const auto& field : node.children)
                    {
                        // 本轮不猜测条件语法；应在解析器实现条件选择后再开放。
                        // Reject unevaluated conditions instead of silently selecting a branch.
                        if (field.isBlock || !field.condition.empty() || field.key.empty() ||
                            !names.insert(field.key).second)
                        { Report("Invalid/conditional event field: " + node.key); return 0; }
                        if (field.key == "reliable" && (field.value == "0" || field.value == "1"))
                        { definition->reliable = field.value == "1"; continue; }
                        if (field.key == "local" && (field.value == "0" || field.value == "1"))
                        { definition->local = field.value == "1"; continue; }
                        FieldType type;
                        if (!ParseType(field.value, type))
                        { Report("Unsupported event field type: " + field.value); return 0; }
                        definition->fields.push_back({field.key, type});
                    }
                    if (!node.condition.empty() || !root.condition.empty())
                    { Report("Conditional event definition requires condition evaluation."); return 0; }
                    auto existing = pending.find(node.key);
                    if (existing != pending.end())
                        definition->id = existing->second->id;
                    else
                    {
                        if (ids.size() >= MAX_EVENT_NUMBER)
                        { Report("Game event ID capacity exceeded."); return 0; }
                        definition->id = static_cast<int>(ids.size());
                        ids.push_back(node.key);
                    }
                    pending[node.key] = std::move(definition);
                    ++loaded;
                }
            }
            m_definitions.swap(pending);
            m_ids.swap(ids);
            return loaded;
        }

        void Reset() override
        {
            Check();
            // 不释放调用方尚持有的事件，也不破坏正在派发的事件。
            // Outstanding events keep their immutable definition alive.
            m_listeners.clear();
            m_definitions.clear();
            m_ids.clear();
        }

        bool AddListener(IGameEventListener2* object, const char* name, bool server) override
        {
            Check();
            if (!object || !name || !m_definitions.count(name)) return false;
            for (const Listener& l : m_listeners)
                if (l.object == object && l.name == name && l.server == server) return true;
            m_listeners.push_back({object, name, server, ++m_generation});
            return true;
        }
        bool FindListener(IGameEventListener2* object, const char* name) override
        {
            Check();
            if (!name) return false;
            for (const Listener& l : m_listeners)
                if (l.object == object && l.name == name) return true;
            return false;
        }
        void RemoveListener(IGameEventListener2* object) override
        {
            Check();
            m_listeners.erase(std::remove_if(m_listeners.begin(), m_listeners.end(),
                [object](const Listener& l) { return l.object == object; }), m_listeners.end());
        }

        IGameEvent* CreateEvent(const char* name, bool force = false) override
        {
            Check();
            if (!name) return nullptr;
            auto found = m_definitions.find(name);
            if (found == m_definitions.end()) return nullptr;
            if (!force && std::none_of(m_listeners.begin(), m_listeners.end(),
                [name](const Listener& l) { return l.name == name; })) return nullptr;
            return Own(std::make_unique<Event>(found->second));
        }

        bool FireEvent(IGameEvent* event, bool dontBroadcast = false) override
        { return Dispatch(event, true, !dontBroadcast); }
        bool FireEventClientSide(IGameEvent* event) override
        { return Dispatch(event, false, true); }

        IGameEvent* DuplicateEvent(IGameEvent* event) override
        {
            Check();
            Event* original = Owned(event);
            if (!original) return nullptr;
            auto copy = std::make_unique<Event>(original->definition);
            copy->data.reset(original->data->MakeCopy());
            return Own(std::move(copy));
        }
        void FreeEvent(IGameEvent* event) override
        {
            Check();
            auto found = m_owned.find(event);
            if (found == m_owned.end()) { if (event) Report("FreeEvent received an unowned event."); return; }
            if (m_dispatching.count(event))
            { Report("A listener cannot free the event being dispatched."); return; }
            Event* owned = found->second;
            m_owned.erase(found);
            delete owned;
        }

        bool SerializeEvent(IGameEvent* event, bf_write* output) override
        {
            Check();
            Event* owned = Owned(event);
            if (!owned || !output || output->IsOverflowed() || owned->IsLocal() || !Current(*owned)) return false;
            // 带界限的临时 bitbuffer；序列化失败不改变调用方的写入位置。
            // A bounded staging buffer avoids a partial destination write on failure.
            alignas(4) std::array<unsigned char, MAX_EVENT_BYTES> bytes{};
            bf_write writer(bytes.data(), static_cast<int>(bytes.size()));
            writer.WriteUBitLong(owned->definition->id, MAX_EVENT_BITS);
            for (const Field& field : owned->definition->fields)
            {
                const char* key = field.name.c_str();
                switch (field.type)
                {
                case FieldType::Local: break;
                case FieldType::String: if (!writer.WriteString(owned->GetString(key))) return false; break;
                case FieldType::Float: writer.WriteFloat(owned->GetFloat(key)); break;
                case FieldType::Long: writer.WriteSBitLong(owned->GetInt(key), 32); break;
                case FieldType::Short: writer.WriteSBitLong(static_cast<short>(owned->GetInt(key)), 16); break;
                case FieldType::Byte: writer.WriteUBitLong(static_cast<unsigned char>(owned->GetInt(key)), 8); break;
                case FieldType::Bool: writer.WriteUBitLong(owned->GetBool(key) ? 1u : 0u, 1); break;
                case FieldType::Uint64:
                {
                    const uint64 value = owned->GetUint64(key);
                    writer.WriteUBitLong(static_cast<unsigned int>(value), 32);
                    writer.WriteUBitLong(static_cast<unsigned int>(value >> 32), 32);
                    break;
                }
                }
                if (writer.IsOverflowed()) return false;
            }
            const int bits = writer.GetNumBitsWritten();
            if (output->GetNumBitsLeft() < bits) return false;
            return output->WriteBits(bytes.data(), bits) && !output->IsOverflowed();
        }

        IGameEvent* UnserializeEvent(bf_read* input) override
        {
            Check();
            if (!input || input->IsOverflowed()) return nullptr;
            bf_read reader = *input;
            const unsigned int id = reader.ReadUBitLong(MAX_EVENT_BITS);
            if (reader.IsOverflowed() || id >= m_ids.size()) return nullptr;
            auto found = m_definitions.find(m_ids[id]);
            if (found == m_definitions.end() || found->second->local) return nullptr;
            auto event = std::make_unique<Event>(found->second);
            for (const Field& field : event->definition->fields)
            {
                const char* key = field.name.c_str();
                switch (field.type)
                {
                case FieldType::Local: break;
                case FieldType::String:
                {
                    char text[MAX_EVENT_BYTES]{};
                    if (!reader.ReadString(text, static_cast<int>(sizeof(text)))) return nullptr;
                    event->SetString(key, text);
                    break;
                }
                case FieldType::Float: event->SetFloat(key, reader.ReadFloat()); break;
                case FieldType::Long: event->SetInt(key, reader.ReadSBitLong(32)); break;
                case FieldType::Short: event->SetInt(key, reader.ReadSBitLong(16)); break;
                case FieldType::Byte: event->SetInt(key, reader.ReadUBitLong(8)); break;
                case FieldType::Bool: event->SetBool(key, reader.ReadUBitLong(1) != 0); break;
                case FieldType::Uint64:
                {
                    const uint64 low = reader.ReadUBitLong(32);
                    const uint64 high = reader.ReadUBitLong(32);
                    event->SetUint64(key, low | (high << 32));
                    break;
                }
                }
                if (reader.IsOverflowed() || reader.GetNumBitsRead() - input->GetNumBitsRead() > MAX_EVENT_BYTES * 8)
                    return nullptr;
            }
            IGameEvent* result = Own(std::move(event));
            *input = reader;
            return result;
        }

        bool Busy() const { return !m_dispatching.empty(); }

    private:
        void Check() const
        {
            if (std::this_thread::get_id() != m_owner)
                BlueTier0Binding::Fail("Game event service must run on the Source host thread.");
        }
        Event* Owned(IGameEvent* event) const
        {
            const auto found = m_owned.find(event);
            return found == m_owned.end() ? nullptr : found->second;
        }
        bool Current(const Event& event) const
        {
            auto found = m_definitions.find(event.GetName());
            return found != m_definitions.end() && found->second == event.definition;
        }
        IGameEvent* Own(std::unique_ptr<Event> event)
        {
            Event* result = event.get();
            m_owned.emplace(static_cast<IGameEvent*>(result), result);
            event.release();
            return result;
        }
        bool Dispatch(IGameEvent* input, bool server, bool client)
        {
            Check();
            Event* event = Owned(input);
            if (!event || m_dispatching.count(input)) return false;
            // 回调删除/重新注册 listener 时，按 generation 验证原订阅是否仍有效。
            // Generation checks handle removal and re-registration during callbacks.
            const std::vector<Listener> listeners = m_listeners;
            m_dispatching.insert(input);
            struct Finish
            {
                Events& owner; IGameEvent* event;
                ~Finish() { owner.m_dispatching.erase(event); owner.FreeEvent(event); }
            } finish{*this, input};
            for (const Listener& candidate : listeners)
            {
                const bool selected = candidate.server ? server : (client && (!server || !event->IsLocal()));
                if (!selected || candidate.name != event->GetName()) continue;
                const auto alive = std::find_if(m_listeners.begin(), m_listeners.end(),
                    [&candidate](const Listener& current) { return current.generation == candidate.generation; });
                if (alive != m_listeners.end()) candidate.object->FireGameEvent(event);
            }
            // 单机内存路径在同一线程投递客户端 listener；未实现远端网络发送。
            // Local client dispatch is in-process. No remote transport is claimed.
            return true;
        }

        std::unique_ptr<ContentSystem> m_content;
        std::thread::id m_owner;
        std::unordered_map<std::string, std::shared_ptr<const Definition>> m_definitions;
        std::vector<std::string> m_ids;
        std::vector<Listener> m_listeners;
        std::unordered_map<IGameEvent*, Event*> m_owned;
        std::unordered_set<IGameEvent*> m_dispatching;
        uint64_t m_generation = 0;
    };
    static_assert(!std::is_abstract<Events>::value, "Implement the complete SDK IGameEventManager2 vtable.");
    std::unique_ptr<Events> g_events;
    std::wstring g_directory;
}

// 注册实际服务，先于 DLLInit / Client Init。
// Register the concrete service before either game DLL initializes.
bool BlueBridge_InitializeGameEvents(const wchar_t* gameDirectory)
{
    if (!gameDirectory || !*gameDirectory) return false;
    if (g_events) return g_directory == gameDirectory;
    try
    {
        auto content = std::make_unique<ContentSystem>();
        std::wstring executable = L"BlueBridge";
        std::wstring option = L"-game";
        std::wstring directory(gameDirectory);
        wchar_t* arguments[] = {executable.data(), option.data(), directory.data()};
        std::string error;
        if (!content->Initialize(3, arguments, error))
        { Report("Game events content mount failed: " + error); return false; }
        auto events = std::make_unique<Events>(std::move(content));
        // Engine 的事件先载入；游戏自身随后加载 gameevents.res / ModEvents.res。
        // Engine events load first; the DLL loads its own additional resources.
        if (events->LoadEventsFromFile("resource/serverevents.res") <= 0)
        { Report("Required engine event definitions could not be loaded."); return false; }
        // 在注册前完成可能分配内存的目录拷贝。
        // Perform allocating operations before publishing the interface pointer.
        g_directory = directory;
        if (BlueBridge_RegisterSourceTestInterface(INTERFACEVERSION_GAMEEVENTSMANAGER2, events.get()) != 1u)
        { g_directory.clear(); return false; }
        g_events = std::move(events);
        BlueTier0Binding::Get().WriteText(BlueTier0LogLevel::Info, "GameEvents",
            "GAMEEVENTSMANAGER002 created, engine events loaded, interface registered.");
        return true;
    }
    catch (...)
    {
        Report("Game event service initialization failed with a C++ exception.");
        return false;
    }
}

void BlueBridge_ShutdownGameEvents()
{
    if (!g_events) return;
    if (g_events->Busy()) BlueTier0Binding::Fail("Cannot unload game events from an active listener.");
    BlueBridge_UnregisterSourceTestInterface(INTERFACEVERSION_GAMEEVENTSMANAGER2, g_events.get());
    g_events.reset();
    g_directory.clear();
}
