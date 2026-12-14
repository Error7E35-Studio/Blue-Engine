// Copyright (c) 2026 Error7E35 Studio (Blue Engine contributions).
// See the repository LICENSE.txt for Blue Engine licensing terms.

// 客户端表使用独立的原生命名空间；不会覆盖服务端表的 SDK 回调。
// Client tables use a separate native namespace and never overwrite server SDK callbacks.
#ifdef UNICODE
#undef UNICODE
#endif
#ifdef _UNICODE
#undef _UNICODE
#endif
#define COMPILER_MSVC 1
#define COMPILER_MSVC64 1
#define PLATFORM_64BITS 1
#include <cassert>
#include "BlueWorldServiceBinding.h"
#include "BlueStringTableAPI.h"
#include "networkstringtabledefs.h"
#include <cstring>
#include <map>
#include <memory>
#include <stdexcept>
#include <string>
#include <vector>
extern "C" uint32_t __cdecl BlueBridge_RegisterSourceTestInterface(const char *, void *);
void BlueBridge_UnregisterSourceTestInterface(const char *, void *);
namespace
{
using R = BlueEntityResult;
const BlueStringTableAPI &API()
{
    return BlueWorldServiceBinding::Acquire<BlueStringTableAPI>("BlueEngine_GetStringTableAPI", 1);
}
void Need(R result)
{
    if (result != R::Ok)
        throw std::runtime_error("Native client string table operation failed: " +
                                 std::to_string(uint32_t(result)));
}
struct Group
{
    uint64_t id = 0;
    int callbacks = 0;
    Group()
    {
        Need(API().Create(&id));
    }
    ~Group()
    {
        if (id)
            API().Destroy(id);
    }
};
class Table final : public INetworkStringTable
{
    struct Shadow
    {
        std::string text;
        std::vector<uint8_t> data;
    };
    Group &group;
    uint64_t table;
    std::string name;
    std::map<int, Shadow> shadows;
    void *object = nullptr;
    pfnStringChanged callback = nullptr;
    BlueStringTableInfo Info() const
    {
        BlueStringTableInfo i{};
        i.size = sizeof(i);
        Need(API().Info(group.id, table, &i));
        return i;
    }
    void Notify(int index)
    {
        if (!callback)
            return;
        const char *text = GetString(index);
        int bytes = 0;
        const void *data = GetStringUserData(index, &bytes);
        ++group.callbacks;
        struct Guard
        {
            int &depth;
            ~Guard()
            {
                --depth;
            }
        } guard{group.callbacks};
        callback(object, this, index, text, data);
    }

  public:
    Table(Group &g, const char *value) : group(g), table(0), name(value) {}
    void BindNative(uint64_t value) noexcept
    {
        table = value;
    }
    const char *GetTableName() const override
    {
        return name.c_str();
    }
    TABLEID GetTableId() const override
    {
        return TABLEID(Info().slot);
    }
    int GetNumStrings() const override
    {
        return int(Info().count);
    }
    int GetMaxStrings() const override
    {
        return int(Info().capacity);
    }
    int GetEntryBits() const override
    {
        return int(Info().entryBits);
    }
    void SetTick(int tick) override
    {
        const auto i = Info();
        Need(API().Configure(group.id, table, tick, i.clientAdd));
    }
    bool ChangedSinceTick(int tick) const override
    {
        return Info().changed > tick;
    }
    int AddString(bool authority, const char *value, int length, const void *data) override
    {
        int32_t index = -1;
        uint32_t changed = 0;
        const auto result =
            API().Put(group.id, table, authority ? 1 : 0, value, data, length, &index, &changed);
        if (result == R::InvalidArgument || result == R::NotReady)
            return INVALID_STRING_INDEX;
        Need(result);
        if (changed)
            Notify(index);
        return index;
    }
    const char *GetString(int index) override
    {
        if (index < 0 || index >= GetNumStrings())
            return nullptr;
        uint32_t bytes = 0;
        auto r = API().Text(group.id, table, index, nullptr, 0, &bytes);
        if (r != R::BufferTooSmall)
            Need(r);
        auto &value = shadows[index].text;
        value.resize(bytes);
        Need(API().Text(group.id, table, index, value.data(), bytes, &bytes));
        value.resize(bytes ? bytes - 1 : 0);
        return value.c_str();
    }
    void SetStringUserData(int index, int bytes, const void *input) override
    {
        if (bytes < 0)
            throw std::invalid_argument("Negative client string-table data size.");
        uint32_t changed = 0;
        Need(API().SetData(group.id, table, uint32_t(index), input, uint32_t(bytes), &changed));
        if (changed)
            Notify(index);
    }
    const void *GetStringUserData(int index, int *count) override
    {
        if (count)
            *count = 0;
        if (index < 0 || index >= GetNumStrings())
            return nullptr;
        uint32_t bytes = 0;
        auto r = API().Data(group.id, table, index, nullptr, 0, &bytes);
        if (r != R::BufferTooSmall)
            Need(r);
        auto &value = shadows[index].data;
        value.resize(bytes);
        Need(API().Data(group.id, table, index, value.data(), bytes, &bytes));
        if (count)
            *count = int(bytes);
        return bytes ? value.data() : nullptr;
    }
    int FindStringIndex(const char *value) override
    {
        int32_t index = -1;
        const auto r = API().Find(group.id, table, value, &index);
        if (r == R::NotReady)
            return INVALID_STRING_INDEX;
        Need(r);
        return index;
    }
    void SetStringChangedCallback(void *user, pfnStringChanged fn) override
    {
        object = user;
        callback = fn;
    }
    void Allow(bool allow)
    {
        const auto i = Info();
        Need(API().Configure(group.id, table, i.tick, allow ? 1 : 0));
    }
};
class Tables final : public INetworkStringTableContainer
{
    Group group;
    std::vector<std::unique_ptr<Table>> tables;

  public:
    INetworkStringTable *CreateStringTable(const char *name, int capacity, int bytes, int bits) override
    {
        return CreateStringTableEx(name, capacity, bytes, bits, false);
    }
    INetworkStringTable *CreateStringTableEx(const char *name, int capacity, int bytes, int bits,
                                             bool filenames) override
    {
        if (!name || strlen(name) >= 128 || capacity <= 0 || bytes < 0 || bits < 0 ||
            tables.size() >= MAX_TABLES || FindTable(name))
            return nullptr;
        // 所有可能分配内存的 SDK 外壳操作先完成；原生提交后只做 noexcept 绑定。
        // Complete allocating wrapper work first; only noexcept binding follows the native commit.
        tables.reserve(tables.size() + 1);
        auto table = std::make_unique<Table>(group, name);
        BlueStringTableInfo info{};
        info.size = sizeof(info);
        strcpy_s(info.name, name);
        info.capacity = capacity;
        info.fixedBytes = bytes;
        info.networkBits = bits;
        info.filenames = filenames;
        uint64_t id = 0;
        const auto r = API().AddTable(group.id, &info, &id);
        if (r == R::InvalidArgument)
            return nullptr;
        Need(r);
        table->BindNative(id);
        auto *result = table.get();
        tables.push_back(std::move(table));
        return result;
    }
    void RemoveAllTables() override
    {
        if (group.callbacks)
            throw std::runtime_error("Cannot delete client string tables inside a change callback.");
        Need(API().Clear(group.id));
        tables.clear();
    }
    INetworkStringTable *FindTable(const char *name) const override
    {
        if (!name)
            return nullptr;
        for (auto &t : tables)
            if (!_stricmp(name, t->GetTableName()))
                return t.get();
        return nullptr;
    }
    INetworkStringTable *GetTable(TABLEID id) const override
    {
        return id >= 0 && size_t(id) < tables.size() ? tables[size_t(id)].get() : nullptr;
    }
    int GetNumTables() const override
    {
        return int(tables.size());
    }
    void SetAllowClientSideAddString(INetworkStringTable *table, bool enabled) override
    {
        for (auto &t : tables)
            if (t.get() == table)
            {
                t->Allow(enabled);
                return;
            }
        throw std::invalid_argument("Foreign client string table.");
    }
};
std::unique_ptr<Tables> provider;
} // namespace
bool BlueBridge_InitializeClientStringTables()
{
    if (provider)
        return true;
    try
    {
        auto p = std::make_unique<Tables>();
        if (BlueBridge_RegisterSourceTestInterface(INTERFACENAME_NETWORKSTRINGTABLECLIENT, p.get()) != 1u)
            return false;
        provider = std::move(p);
        return true;
    }
    catch (const std::exception &e)
    {
        BlueTier0Binding::Get().WriteText(BlueTier0LogLevel::Error, "Client string tables", e.what());
        return false;
    }
}
void BlueBridge_ShutdownClientStringTables()
{
    if (provider)
    {
        BlueBridge_UnregisterSourceTestInterface(INTERFACENAME_NETWORKSTRINGTABLECLIENT, provider.get());
        provider->RemoveAllTables();
        provider.reset();
    }
}
