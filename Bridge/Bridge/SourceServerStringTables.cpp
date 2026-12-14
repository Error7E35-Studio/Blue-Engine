// Copyright (c) 2026 Error7E35 Studio (Blue Engine contributions).
// See the repository LICENSE.txt for Blue Engine licensing terms.

// Source 使用窄字符 ABI。
// Source uses the narrow-character ABI.
#ifdef UNICODE
#undef UNICODE
#endif

#ifdef _UNICODE
#undef _UNICODE
#endif

#if defined(_MSC_VER)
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
#elif defined(_M_IX86)
#ifndef COMPILER_MSVC32
#define COMPILER_MSVC32 1
#endif
#endif
#endif

#include "BlueTier0Binding.h"
#include "BridgeExport.h"
#include "networkstringtabledefs.h"

#include <cstdint>
#include <cstring>
#include <memory>
#include <string>
#include <thread>
#include <unordered_map>
#include <vector>

extern "C" BLUE_BRIDGE_API uint32_t __cdecl BlueBridge_RegisterSourceTestInterface(const char *version,
                                                                                   void *object);

void BlueBridge_UnregisterSourceTestInterface(const char *version, void *object);

namespace
{
struct TableState
{
    std::thread::id owner = std::this_thread::get_id();
    int tick = 0;
    int callbacks = 0;
    bool locked = false;

    void Check() const
    {
        if (std::this_thread::get_id() != owner)
        {
            BlueTier0Binding::Fail("Server string tables called from the wrong thread.");
        }
    }
};

std::string Key(const char *text, bool filename)
{
    std::string result(text);

    for (char &character : result)
    {
        if (filename && character == '\\')
            character = '/';

        if (character >= 'A' && character <= 'Z')
        {
            character = static_cast<char>(character - 'A' + 'a');
        }
    }

    return result;
}

class ServerTable final : public INetworkStringTable
{
  private:
    struct Entry
    {
        std::string text;
        std::vector<unsigned char> data;
    };

  public:
    ServerTable(TableState &state, TABLEID id, const char *name, int maximum, int fixedSize, int networkBits,
                bool filenames)
        : m_state(state), m_id(id), m_name(name), m_maximum(maximum), m_fixedSize(fixedSize),
          m_networkBits(networkBits), m_filenames(filenames)
    {
        // Entry 单独分配，增加字符串不移动已有字符串对象。
        // Individually allocated entries preserve string addresses.
        m_entries.reserve(static_cast<size_t>(maximum));

        for (int value = maximum - 1; value > 0; value >>= 1)
            ++m_entryBits;
    }

    const char *GetTableName() const override
    {
        m_state.Check();
        return m_name.c_str();
    }

    TABLEID GetTableId() const override
    {
        m_state.Check();
        return m_id;
    }

    int GetNumStrings() const override
    {
        m_state.Check();
        return static_cast<int>(m_entries.size());
    }

    int GetMaxStrings() const override
    {
        m_state.Check();
        return m_maximum;
    }

    int GetEntryBits() const override
    {
        m_state.Check();
        return m_entryBits;
    }

    void SetTick(int tick) override
    {
        m_state.Check();

        if (tick < 0 || tick < m_tick)
            BlueTier0Binding::Fail("Invalid string-table tick.");

        m_tick = tick;
    }

    bool ChangedSinceTick(int tick) const override
    {
        m_state.Check();
        return m_lastChanged > tick;
    }

    int AddString(bool isServer, const char *value, int length = -1, const void *userdata = nullptr) override
    {
        m_state.Check();

        if (!value || length < -1 || (!isServer && !m_allowClientAdd))
        {
            return INVALID_STRING_INDEX;
        }

        try
        {
            const std::string key = Key(value, m_filenames);
            const auto existing = m_lookup.find(key);

            if (existing != m_lookup.end())
            {
                // -1 明确表示保留已有用户数据。
                // -1 explicitly preserves existing user data.
                if (length >= 0)
                {
                    SetStringUserData(existing->second, length, userdata);
                }

                return existing->second;
            }

            if (m_state.locked || m_entries.size() >= static_cast<size_t>(m_maximum) ||
                !ValidData(length, userdata))
            {
                return INVALID_STRING_INDEX;
            }

            auto entry = std::make_unique<Entry>();
            entry->text = m_filenames ? key : std::string(value);

            if (length > 0)
            {
                const auto *bytes = static_cast<const unsigned char *>(userdata);

                entry->data.assign(bytes, bytes + length);
            }

            const int index = static_cast<int>(m_entries.size());

            // reserve 已保证 push_back 不再分配数组。
            // reserve ensures the pointer-array insertion cannot allocate.
            const auto inserted = m_lookup.emplace(key, index);

            if (!inserted.second)
                return inserted.first->second;

            m_entries.push_back(std::move(entry));
            m_lastChanged = m_tick;

            Notify(index);
            return index;
        }
        catch (...)
        {
            BlueTier0Binding::Fail("Unable to add server string-table entry.");
        }
    }

    const char *GetString(int index) override
    {
        m_state.Check();

        Entry *entry = At(index);
        return entry ? entry->text.c_str() : nullptr;
    }

    void SetStringUserData(int index, int length, const void *userdata) override
    {
        m_state.Check();

        Entry *entry = At(index);

        if (!entry || !ValidData(length, userdata) || length < 0)
        {
            BlueTier0Binding::Fail("Invalid server string-table user data.");
        }

        try
        {
            std::vector<unsigned char> replacement;

            if (length > 0)
            {
                const auto *bytes = static_cast<const unsigned char *>(userdata);

                replacement.assign(bytes, bytes + length);
            }

            if (replacement == entry->data)
                return;

            if (m_state.locked)
            {
                BlueTier0Binding::Fail("Attempted to modify a locked string table.");
            }

            entry->data.swap(replacement);
            m_lastChanged = m_tick;
            Notify(index);
        }
        catch (...)
        {
            BlueTier0Binding::Fail("Unable to update server string-table user data.");
        }
    }

    const void *GetStringUserData(int index, int *length) override
    {
        m_state.Check();

        Entry *entry = At(index);

        if (length)
        {
            *length = entry ? static_cast<int>(entry->data.size()) : 0;
        }

        return entry && !entry->data.empty() ? entry->data.data() : nullptr;
    }

    int FindStringIndex(const char *text) override
    {
        m_state.Check();

        if (!text)
            return INVALID_STRING_INDEX;

        try
        {
            const auto found = m_lookup.find(Key(text, m_filenames));

            return found == m_lookup.end() ? INVALID_STRING_INDEX : found->second;
        }
        catch (...)
        {
            BlueTier0Binding::Fail("Unable to search server string table.");
        }
    }

    void SetStringChangedCallback(void *object, pfnStringChanged function) override
    {
        m_state.Check();
        m_callbackObject = object;
        m_callback = function;
    }

    void AllowClientAdd(bool allow)
    {
        m_state.Check();
        m_allowClientAdd = allow;
    }

  private:
    Entry *At(int index)
    {
        return index >= 0 && static_cast<size_t>(index) < m_entries.size()
                   ? m_entries[static_cast<size_t>(index)].get()
                   : nullptr;
    }

    bool ValidData(int length, const void *data) const
    {
        if (length < -1 || (length > 0 && !data))
            return false;

        if (length <= 0)
            return true;

        return m_fixedSize == 0 || length == m_fixedSize;
    }

    void Notify(int index)
    {
        if (!m_callback)
            return;

        try
        {
            // 回调可重入并修改同一条目，因此复制本次通知的数据。
            // Reentrant callbacks may modify the same entry.
            Entry *entry = At(index);
            const std::string text = entry->text;
            const std::vector<unsigned char> data = entry->data;

            const pfnStringChanged function = m_callback;
            void *object = m_callbackObject;

            struct CallbackGuard
            {
                TableState &state;

                explicit CallbackGuard(TableState &value) : state(value)
                {
                    ++state.callbacks;
                }

                ~CallbackGuard()
                {
                    --state.callbacks;
                }
            } guard(m_state);

            function(object, this, index, text.c_str(), data.empty() ? nullptr : data.data());
        }
        catch (...)
        {
            BlueTier0Binding::Fail("Server string-table callback failed.");
        }
    }

    TableState &m_state;
    TABLEID m_id;
    std::string m_name;
    int m_maximum;
    int m_fixedSize;
    int m_networkBits;
    int m_entryBits = 0;
    int m_tick = 0;
    int m_lastChanged = -1;
    bool m_filenames;
    bool m_allowClientAdd = false;

    std::vector<std::unique_ptr<Entry>> m_entries;
    std::unordered_map<std::string, int> m_lookup;

    void *m_callbackObject = nullptr;
    pfnStringChanged m_callback = nullptr;
};

class ServerTables final : public INetworkStringTableContainer
{
  public:
    INetworkStringTable *CreateStringTable(const char *name, int maximum, int fixedSize = 0,
                                           int networkBits = 0) override
    {
        return CreateStringTableEx(name, maximum, fixedSize, networkBits, false);
    }

    INetworkStringTable *CreateStringTableEx(const char *name, int maximum, int fixedSize = 0,
                                             int networkBits = 0, bool filenames = false) override
    {
        m_state.Check();

        // Source 的 GameRulesCreation 表容量为 1，对应零位索引；它仍是有效的二次幂。
        // Source's GameRulesCreation table has one entry and a zero-bit index; one is a valid power of two.
        if (!name || !*name || maximum < 1 || maximum >= static_cast<int>(INVALID_STRING_INDEX) ||
            (maximum & (maximum - 1)) != 0 || fixedSize < 0 || networkBits < 0 ||
            static_cast<int64_t>(networkBits) > static_cast<int64_t>(fixedSize) * 8 || m_state.locked ||
            m_tables.size() >= MAX_TABLES)
        {
            return nullptr;
        }

        try
        {
            const std::string key = Key(name, false);

            for (const auto &table : m_tables)
            {
                if (Key(table->GetTableName(), false) == key)
                    return nullptr;
            }

            auto table = std::make_unique<ServerTable>(m_state, static_cast<TABLEID>(m_tables.size()), name,
                                                       maximum, fixedSize, networkBits, filenames);

            table->SetTick(m_state.tick);

            ServerTable *result = table.get();
            m_tables.push_back(std::move(table));
            return result;
        }
        catch (...)
        {
            BlueTier0Binding::Fail("Unable to create server string table.");
        }
    }

    void RemoveAllTables() override
    {
        m_state.Check();

        if (m_state.callbacks != 0)
        {
            BlueTier0Binding::Fail("Cannot destroy string tables during their callbacks.");
        }

        m_tables.clear();
    }

    INetworkStringTable *FindTable(const char *name) const override
    {
        m_state.Check();

        if (!name)
            return nullptr;

        try
        {
            const std::string key = Key(name, false);

            for (const auto &table : m_tables)
            {
                if (Key(table->GetTableName(), false) == key)
                    return table.get();
            }

            return nullptr;
        }
        catch (...)
        {
            BlueTier0Binding::Fail("Unable to find server string table.");
        }
    }

    INetworkStringTable *GetTable(TABLEID id) const override
    {
        m_state.Check();

        return id >= 0 && static_cast<size_t>(id) < m_tables.size() ? m_tables[static_cast<size_t>(id)].get()
                                                                    : nullptr;
    }

    int GetNumTables() const override
    {
        m_state.Check();
        return static_cast<int>(m_tables.size());
    }

    void SetAllowClientSideAddString(INetworkStringTable *table, bool allow) override
    {
        m_state.Check();

        for (const auto &owned : m_tables)
        {
            if (owned.get() == table)
            {
                owned->AllowClientAdd(allow);
                return;
            }
        }

        BlueTier0Binding::Fail("String table does not belong to this container.");
    }

    void SetTick(int tick)
    {
        m_state.Check();

        if (tick < m_state.tick)
            BlueTier0Binding::Fail("String-table tick moved backwards.");

        m_state.tick = tick;

        for (const auto &table : m_tables)
            table->SetTick(tick);
    }

    bool Lock(bool locked)
    {
        m_state.Check();

        const bool previous = m_state.locked;
        m_state.locked = locked;
        return previous;
    }

  private:
    TableState m_state;
    std::vector<std::unique_ptr<ServerTable>> m_tables;
};

std::unique_ptr<ServerTables> g_tables;
} // namespace

// 创建具体对象并注册到 DLLInit 实际使用的工厂。
// Create and register the concrete object used by DLLInit.
bool BlueBridge_InitializeServerStringTables()
{
    if (g_tables)
        return true;

    try
    {
        auto tables = std::make_unique<ServerTables>();

        if (BlueBridge_RegisterSourceTestInterface(INTERFACENAME_NETWORKSTRINGTABLESERVER, tables.get()) !=
            1u)
        {
            return false;
        }

        g_tables = std::move(tables);

        BlueTier0Binding::Get().WriteText(BlueTier0LogLevel::Info, "ServerStringTables",
                                          "VEngineServerStringTable001 created and registered.");

        return true;
    }
    catch (...)
    {
        BlueTier0Binding::Fail("Server string-table initialization failed.");
    }
}

void BlueBridge_ShutdownServerStringTables()
{
    if (!g_tables)
        return;

    BlueBridge_UnregisterSourceTestInterface(INTERFACENAME_NETWORKSTRINGTABLESERVER, g_tables.get());

    g_tables->RemoveAllTables();
    g_tables.reset();
}

void BlueBridge_SetServerStringTableTick(int tick)
{
    if (!g_tables)
        BlueTier0Binding::Fail("Server string tables are not initialized.");

    g_tables->SetTick(tick);
}

bool BlueBridge_LockServerStringTables(bool locked)
{
    if (!g_tables)
        BlueTier0Binding::Fail("Server string tables are not initialized.");

    return g_tables->Lock(locked);
}
// 只返回 Bridge 自己创建的 SDK 容器，保持模块隔离。
// Expose the Bridge-owned SDK container to other Bridge adapters only.
INetworkStringTableContainer *BlueBridge_GetServerStringTables()
{
    return g_tables.get();
}
