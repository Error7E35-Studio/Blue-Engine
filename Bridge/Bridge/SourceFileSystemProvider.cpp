// Copyright (c) 2026 Error7E35 Studio (Blue Engine contributions).
// See the repository LICENSE.txt for Blue Engine licensing terms.

// SDK 的字符 ABI 必须与 client/server 一致。
// Match the narrow-character SDK ABI used by client/server.
#ifdef UNICODE
#undef UNICODE
#endif
#ifdef _UNICODE
#undef _UNICODE
#endif
#define COMPILER_MSVC 1
#define COMPILER_MSVC64 1
#define PLATFORM_64BITS 1
#include "../../Blue Engine Core/Engine/BlueStreamAPI.h"
#include "BlueWorldServiceBinding.h"
#include "BridgeExport.h"
#include "ContentSystem.h"
#include "SourceModuleLoader.h"
#include "filesystem.h"
#include "tier1/KeyValues.h"
#include "tier1/utlbuffer.h"
#include <algorithm>
#include <cctype>
#include <cstdarg>
#include <cstdio>
#include <ctime>
#include <deque>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <set>
#include <stdexcept>
#include <string>
#include <type_traits>
#include <unordered_map>
#include <vector>

extern "C" BLUE_BRIDGE_API uint32_t __cdecl BlueBridge_RegisterSourceTestInterface(const char *, void *);
void BlueBridge_UnregisterSourceTestInterface(const char *, void *);
const ContentSystem *BlueBridge_GetConfiguredServerContent();

namespace
{
using R = BlueEntityResult;
const BlueStreamAPI &Streams()
{
    return BlueWorldServiceBinding::Acquire<BlueStreamAPI>("BlueEngine_GetStreamAPI", 1);
}
std::string Utf8(const std::filesystem::path &p)
{
    auto s = p.generic_u8string();
    return {reinterpret_cast<const char *>(s.data()), s.size()};
}
std::filesystem::path Native(const std::string &p)
{
    try
    {
        return std::filesystem::path(std::u8string(reinterpret_cast<const char8_t *>(p.data()), p.size()));
    }
    catch (const std::system_error &error)
    {
        // 保留原始字节，定位调用者提供的无效路径；不要把损坏的文件名换成另一条路径。
        // Preserve the input bytes to identify malformed caller paths; never substitute another filename.
        std::string bytes;
        constexpr char hex[] = "0123456789abcdef";
        for (size_t i = 0; i < (std::min)(p.size(), size_t(160)); ++i)
        {
            const auto value = static_cast<unsigned char>(p[i]);
            bytes += hex[value >> 4];
            bytes += hex[value & 15];
        }
        throw std::runtime_error("Invalid filesystem path: length=" + std::to_string(p.size()) +
                                 " hex=" + bytes + "; " + error.what());
    }
}
std::string Lower(std::string s)
{
    for (auto &c : s)
    {
        if (c == '\\')
            c = '/';
        else
            c = char(std::tolower(static_cast<unsigned char>(c)));
    }
    return s;
}
bool Copy(const std::string &s, char *out, int size)
{
    if (!out || size <= 0)
        return false;
    out[0] = 0;
    if (s.size() >= size_t(size))
        return false;
    memcpy(out, s.c_str(), s.size() + 1);
    return true;
}
// 星号和问号只参与文件名匹配，不交给磁盘路径解析器。
// Wildcards match names only; they never enter physical path resolution.
bool Match(std::string pattern, std::string value)
{
    pattern = Lower(pattern);
    value = Lower(value);
    if (pattern == "*.*")
        pattern = "*";
    size_t p = 0, v = 0, star = std::string::npos, retry = 0;
    while (v < value.size())
    {
        if (p < pattern.size() && (pattern[p] == '?' || pattern[p] == value[v]))
        {
            ++p;
            ++v;
        }
        else if (p < pattern.size() && pattern[p] == '*')
        {
            star = p++;
            retry = v;
        }
        else if (star != std::string::npos)
        {
            p = star + 1;
            v = ++retry;
        }
        else
            return false;
    }
    while (p < pattern.size() && pattern[p] == '*')
        ++p;
    return p == pattern.size();
}
[[noreturn]] void Unsupported(const char *operation)
{
    const std::string message = std::string("VFileSystem022 unsupported operation: ") + operation;
    BlueTier0Binding::Get().WriteText(BlueTier0LogLevel::Error, "FileSystem", message.c_str());
    throw std::runtime_error(message);
}
struct File
{
    BlueStreamHandle native = 0;
    std::string name;
    bool writable = false, text = false;
    ~File()
    {
        if (native)
            Streams().Close(native);
    }
};
struct Find
{
    std::vector<std::pair<std::string, bool>> entries;
    size_t index = 0;
};
struct Async
{
    FileAsyncRequest_t request;
    std::string name, path;
    FSAsyncStatus_t status = FSASYNC_STATUS_PENDING;
    void *data = nullptr;
    int bytes = 0, refs = 1;
    bool owned = false, retain = false, write = false;
    std::function<FSAsyncStatus_t()> action;
    ~Async()
    {
        if (owned && data)
            g_pMemAlloc->Free(data);
    }
};
struct Cache
{
    std::map<std::string, std::vector<uint8_t>> files;
    bool complete = true;
};

class FileSystem final : public IFileSystem
{
    ContentSystem m_content;
    std::filesystem::path m_game;
    std::recursive_mutex m_mutex;
    std::unordered_map<uintptr_t, std::unique_ptr<File>> m_files;
    std::map<int, Find> m_finds;
    std::map<std::string, uintptr_t> m_names;
    std::map<uintptr_t, std::string> m_strings;
    std::map<std::string, int> m_directoryIDs;
    std::unordered_map<uintptr_t, std::shared_ptr<Async>> m_async;
    std::unordered_map<uintptr_t, std::unique_ptr<Cache>> m_caches;
    std::unordered_map<uintptr_t, std::string> m_asyncFiles;
    std::map<int, std::vector<std::string>> m_waits;
    std::set<std::string> m_requestOnly;
    std::vector<FileSystemLoggingFunc_t> m_loggers;
    void (*m_warning)(const char *, ...) = nullptr;
    FileWarningLevel_t m_warningLevel = FILESYSTEM_WARNING;
    FileSystemStatistics m_statistics{};
    uintptr_t m_next = 1;
    int m_nextFind = 1, m_nextWait = 1;
    bool m_connected = false, m_initialized = false, m_suspend = false, m_callback = false, m_accept = true;
    bool m_writeProtection = false, m_useMap = true;
    unsigned m_mapAccess = 0;
    int m_whitelistFlags = 0;
    FSDirtyDiskReportFunc_t m_dirtyDisk = nullptr;

    ContentSystem View(const char *id, bool packs = true, bool loose = true)
    {
        std::lock_guard lock(m_mutex);
        // 每次取得最新地图包；其它 SDK 挂载保持本文件系统所有。
        // Refresh the active map archive while preserving SDK-added mounts.
        if (m_useMap)
            if (auto *current = BlueBridge_GetConfiguredServerContent())
                m_content.CopyMapMount(*current);
        auto view = m_content.SelectPaths(id, packs, loose);
        if (!id)
            for (const auto &path : m_requestOnly)
                view.RemoveMounts(path.c_str());
        return view;
    }
    std::filesystem::path Physical(const char *name, const char *id, bool write)
    {
        std::lock_guard lock(m_mutex);
        if (!name || !*name)
            return {};
        auto path = Native(name);
        if (path.is_absolute())
        {
            path = path.lexically_normal();
            if (write && m_writeProtection)
            {
                bool allowed = false;
                for (const auto &mount : m_content.SearchMounts())
                    if (mount.kind == ContentSystem::Mount::Kind::Directory)
                    {
                        auto candidate = Lower(Utf8(path)), base = Lower(Utf8(mount.path.lexically_normal()));
                        if (!base.ends_with('/'))
                            base += '/';
                        if (candidate.starts_with(base))
                            allowed = true;
                    }
                if (!allowed)
                    return {};
            }
            return path;
        }
        // 拒绝相对路径逃逸；显式绝对路径保持 Source 工具链兼容。
        // Reject relative traversal; explicit absolute paths retain tool compatibility.
        for (const auto &part : path)
            if (part == "..")
                return {};
        if (path.has_root_name() || path.has_root_directory())
            return {};
        if (write &&
            (!id || !_stricmp(id, "GAME") || !_stricmp(id, "MOD") || !_stricmp(id, "DEFAULT_WRITE_PATH")))
            return (m_game / path).lexically_normal();
        auto view = View(id, false, true);
        for (const auto &mount : view.SearchMounts())
        {
            auto candidate = (mount.path / path).lexically_normal();
            if (write)
                return candidate;
            BlueStreamEntry info{};
            if (Streams().Path(BLUE_PATH_QUERY, Utf8(candidate).c_str(), nullptr, 0, &info) == R::Ok)
                return candidate;
        }
        return {};
    }
    bool Bytes(const char *name, const char *id, std::vector<uint8_t> &data, std::string *resolved = nullptr)
    {
        std::lock_guard lock(m_mutex);
        if (!name || !*name)
            return false;
        const auto path = Native(name);
        if (Lower(Utf8(path.lexically_normal())) == "gameinfo.txt" &&
            (!id || !*id || !_stricmp(id, "GAME") || !_stricmp(id, "MOD")))
        {
            // 始终读取本次 -game/发现过程选中的文件；内容和注释不作改写。
            // Read the file selected by -game/discovery; preserve its contents and comments verbatim.
            const auto selected = Utf8(m_game / "gameinfo.txt");
            return Bytes(selected.c_str(), nullptr, data, resolved);
        }
        if (path.is_absolute())
        {
            BlueStreamHandle h = 0;
            if (Streams().Open(name, "rb", &h) != R::Ok)
                return false;
            BlueStreamState state{};
            bool ok = Streams().State(h, &state) == R::Ok && state.length <= INT_MAX;
            if (ok)
            {
                data.resize(size_t(state.length));
                uint32_t got = 0;
                ok = Streams().Read(h, data.data(), uint32_t(data.size()), &got) == R::Ok &&
                     got == data.size();
            }
            Streams().Close(h);
            if (ok && resolved)
                *resolved = name;
            return ok;
        }
        for (const auto &part : path)
            if (part == "..")
                return false;
        if (path.has_root_name() || path.has_root_directory())
            return false;
        std::string source, error;
        const bool ok = View(id).ReadFile(name, data, source, error);
        if (ok && resolved)
            *resolved = source;
        return ok;
    }
    File *Get(FileHandle_t handle)
    {
        auto it = m_files.find(reinterpret_cast<uintptr_t>(handle));
        return it == m_files.end() ? nullptr : it->second.get();
    }
    BlueStreamState State(FileHandle_t handle)
    {
        BlueStreamState s{};
        s.error = ERROR_INVALID_HANDLE;
        if (auto *file = Get(handle))
            Streams().State(file->native, &s);
        return s;
    }
    void Log(const char *name, const char *access)
    {
        auto snapshot = m_loggers;
        for (auto fn : snapshot)
            if (fn)
                fn(name, access);
    }
    void Warn(const char *text)
    {
        if (m_warningLevel == FILESYSTEM_WARNING_QUIET)
            return;
        if (m_warning)
            m_warning("%s\n", text);
        else
            BlueTier0Binding::Get().WriteText(BlueTier0LogLevel::Warning, "FileSystem", text);
    }
    std::shared_ptr<Async> Control(FSAsyncControl_t control)
    {
        auto it = m_async.find(reinterpret_cast<uintptr_t>(control));
        return it == m_async.end() ? nullptr : it->second;
    }
    void Execute(const std::shared_ptr<Async> &task)
    {
        if (task->status != FSASYNC_STATUS_PENDING)
            return;
        task->status = FSASYNC_STATUS_INPROGRESS;
        task->status = task->action();
        if (task->request.pfnCallback)
        {
            const bool before = m_callback;
            m_callback = true;
            try
            {
                task->request.pfnCallback(task->request, task->bytes, task->status);
            }
            catch (...)
            {
                m_callback = before;
                throw;
            }
            m_callback = before;
        }
        if (task->owned && !task->retain && task->data)
        {
            g_pMemAlloc->Free(task->data);
            task->data = nullptr;
            task->owned = false;
        }
    }
    void Pump(bool force = false, bool writesOnly = false, int priority = INT_MIN)
    {
        if (m_callback || (!force && m_suspend))
            return;
        // 回调可提交后续读取；在回调返回后处理，既不重入也不遗留无主请求。
        // Drain callback-submitted reads after return, without callback reentrancy.
        for (;;)
        {
            if (!force && m_suspend)
                return;
            std::vector<std::pair<uintptr_t, std::shared_ptr<Async>>> tasks;
            for (const auto &pair : m_async)
                if ((!writesOnly || pair.second->write) && pair.second->request.priority >= priority)
                    tasks.push_back(pair);
            std::stable_sort(tasks.begin(), tasks.end(), [](const auto &a, const auto &b) {
                return a.second->request.priority > b.second->request.priority;
            });
            bool serviced = false;
            for (const auto &pair : tasks)
            {
                if (!force && m_suspend)
                    return;
                if (pair.second->status == FSASYNC_STATUS_PENDING)
                {
                    Execute(pair.second);
                    serviced = true;
                }
                if (pair.second->refs == 0 && pair.second->status != FSASYNC_STATUS_PENDING)
                    m_async.erase(pair.first);
            }
            if (!serviced)
                return;
        }
    }
    FSAsyncStatus_t SubmitWrite(const char *name, const void *bytes, int count, bool release, bool append,
                                FSAsyncControl_t *output)
    {
        std::lock_guard lock(m_mutex);
        if (output)
            *output = nullptr;
        if (!m_accept || !name || count < 0 || (count && !bytes))
            return FSASYNC_ERR_FAILURE;
        auto task = std::make_shared<Async>();
        task->name = name;
        task->write = true;
        task->refs = output ? 1 : 0;
        auto payload = std::make_shared<std::vector<uint8_t>>();
        if (count)
            payload->assign(static_cast<const uint8_t *>(bytes), static_cast<const uint8_t *>(bytes) + count);
        // bFreeMemory 属于调用者的转移约定，只能使用同一 SDK 分配器释放。
        // Honor ownership transfer through the same SDK allocator.
        if (release && bytes)
            g_pMemAlloc->Free(const_cast<void *>(bytes));
        const auto key = m_next++;
        auto *raw = task.get();
        task->action = [this, raw, payload, append] {
            auto h = Open(raw->name.c_str(), append ? "ab" : "wb", nullptr);
            if (!h)
                return FSASYNC_ERR_FILEOPEN;
            int written = Write(payload->data(), int(payload->size()), h);
            Close(h);
            raw->bytes = written;
            return size_t(written) == payload->size() ? FSASYNC_OK : FSASYNC_ERR_FAILURE;
        };
        m_async.emplace(key, task);
        if (output)
            *output = reinterpret_cast<FSAsyncControl_t>(key);
        Pump();
        return task->status;
    }

  public:
    explicit FileSystem(const ContentSystem &content)
        : m_content(content), m_game(content.GetDiscovery().gameDirectory)
    {
        m_requestOnly.insert("MOD");
        m_requestOnly.insert("DEFAULT_WRITE_PATH");
    }
    ~FileSystem()
    {
        PrepareUnload();
        m_files.clear();
    }
    void PrepareUnload()
    {
        std::lock_guard lock(m_mutex);
        m_accept = false;
        // 游戏 DLL 仍在内存时完成回调，卸载以后不再执行任何游戏函数。
        // Complete callbacks while their game DLL is still loaded.
        Pump(true);
        m_async.clear();
        m_asyncFiles.clear();
    }
    bool Connect(CreateInterfaceFn) override
    {
        m_connected = true;
        return true;
    }
    void Disconnect() override
    {
        m_connected = false;
    }
    void *QueryInterface(const char *name) override
    {
        if (!name)
            return nullptr;
        if (!strcmp(name, FILESYSTEM_INTERFACE_VERSION))
            return static_cast<IFileSystem *>(this);
        if (!strcmp(name, BASEFILESYSTEM_INTERFACE_VERSION))
            return static_cast<IBaseFileSystem *>(this);
        return nullptr;
    }
    InitReturnVal_t Init() override
    {
        m_initialized = true;
        m_accept = true;
        return INIT_OK;
    }
    void Shutdown() override
    {
        PrepareUnload();
        m_files.clear();
        m_finds.clear();
        m_caches.clear();
        m_initialized = false;
    }
    bool IsSteam() const override
    {
        return false;
    }
    FilesystemMountRetval_t MountSteamContent(int) override
    {
        return FILESYSTEM_MOUNT_FAILED;
    }
    FileHandle_t Open(const char *name, const char *mode, const char *id = nullptr) override
    {
        return OpenEx(name, mode, 0, id, nullptr);
    }
    FileHandle_t OpenEx(const char *name, const char *mode, unsigned flags, const char *id,
                        char **resolved) override
    {
        std::lock_guard lock(m_mutex);
        if (resolved)
            *resolved = nullptr;
        if (!name || !mode || !*mode || !strchr("rwa", *mode))
            return nullptr;
        auto file = std::make_unique<File>();
        file->name = name;
        file->text = strchr(mode, 't') != nullptr;
        file->writable = *mode != 'r' || strchr(mode, '+');
        std::string source;
        if (file->writable)
        {
            auto path = Physical(name, id, true);
            if (path.empty())
                return nullptr;
            source = Utf8(path);
            if (Streams().Open(source.c_str(), mode, &file->native) != R::Ok)
                return nullptr;
        }
        else
        {
            std::vector<uint8_t> data;
            if (flags & FSOPEN_NEVERINPACK)
            {
                auto path = Physical(name, id, false);
                if (path.empty())
                    return nullptr;
                source = Utf8(path);
                if (Streams().Open(source.c_str(), mode, &file->native) != R::Ok)
                    return nullptr;
            }
            else
            {
                // Keep binary loose-file handles streaming. Source menus inspect
                // BSP headers; opening a map must not copy the entire BSP twice.
                const auto path=Native(name);
                const bool stream=!file->text && strchr(mode,'b') && path.is_relative() &&
                    Lower(Utf8(path.lexically_normal()))!="gameinfo.txt" &&
                    View(id).ResolveLooseRead(name,source);
                if(stream)
                {
                    if(Streams().Open(source.c_str(),mode,&file->native)!=R::Ok)return nullptr;
                }
                else
                {
                if (!Bytes(name, id, data, &source))
                    return nullptr;
                // t 模式按 CRT 规则读取 CRLF；b 模式保留全部原始字节。
                // Text reads normalize CRLF; binary reads preserve every byte.
                if (strchr(mode, 't'))
                {
                    size_t n = 0;
                    for (size_t i = 0; i < data.size(); ++i)
                    {
                        if (data[i] == 26)
                            break;
                        if (data[i] == 13 && i + 1 < data.size() && data[i + 1] == 10)
                            continue;
                        data[n++] = data[i];
                    }
                    data.resize(n);
                }
                if (Streams().Memory(data.data(), data.size(), &file->native) != R::Ok)
                    return nullptr;
                }
            }
        }
        const auto key = m_next++;
        m_files.emplace(key, std::move(file));
        if (resolved)
        {
            *resolved = static_cast<char *>(g_pMemAlloc->Alloc(source.size() + 1));
            if (*resolved)
                memcpy(*resolved, source.c_str(), source.size() + 1);
        }
        Log(name, mode);
        return reinterpret_cast<FileHandle_t>(key);
    }
    void Close(FileHandle_t h) override
    {
        std::lock_guard lock(m_mutex);
        m_files.erase(reinterpret_cast<uintptr_t>(h));
    }
    int Read(void *data, int size, FileHandle_t h) override
    {
        std::lock_guard lock(m_mutex);
        auto *f = Get(h);
        if (!f || size < 0)
            return 0;
        uint32_t got = 0;
        if (Streams().Read(f->native, data, uint32_t(size), &got) != R::Ok)
            return 0;
        ++m_statistics.nReads;
        m_statistics.nBytesRead += got;
        return int(got);
    }
    int Write(const void *data, int size, FileHandle_t h) override
    {
        std::lock_guard lock(m_mutex);
        auto *f = Get(h);
        if (!f || size < 0 || !f->writable)
            return 0;
        uint32_t got = 0;
        if (f->text && size)
        {
            if (!data)
                return 0;
            std::vector<uint8_t> translated;
            translated.reserve(size_t(size));
            const auto *source = static_cast<const uint8_t *>(data);
            for (int i = 0; i < size; ++i)
            {
                if (source[i] == '\n' && (i == 0 || source[i - 1] != '\r'))
                    translated.push_back('\r');
                translated.push_back(source[i]);
            }
            if (translated.size() > UINT_MAX ||
                Streams().Write(f->native, translated.data(), uint32_t(translated.size()), &got) != R::Ok ||
                got != translated.size())
                return 0;
            got = uint32_t(size);
        }
        else if (Streams().Write(f->native, data, uint32_t(size), &got) != R::Ok)
            return 0;
        ++m_statistics.nWrites;
        m_statistics.nBytesWritten += got;
        return int(got);
    }
    int ReadEx(void *data, int capacity, int size, FileHandle_t h) override
    {
        return capacity < 0 || size < 0 ? 0 : Read(data, (std::min)(capacity, size), h);
    }
    void Seek(FileHandle_t h, int pos, FileSystemSeek_t origin) override
    {
        std::lock_guard lock(m_mutex);
        if (auto *f = Get(h))
        {
            if (Streams().Seek(f->native, pos, uint32_t(origin)) == R::Ok)
                ++m_statistics.nSeeks;
        }
    }
    unsigned Tell(FileHandle_t h) override
    {
        std::lock_guard lock(m_mutex);
        return unsigned((std::min)(State(h).position, uint64_t(UINT_MAX)));
    }
    unsigned Size(FileHandle_t h) override
    {
        std::lock_guard lock(m_mutex);
        return unsigned((std::min)(State(h).length, uint64_t(UINT_MAX)));
    }
    unsigned Size(const char *name, const char *id) override
    {
        auto h = Open(name, "rb", id);
        if (!h)
            return 0;
        auto n = Size(h);
        Close(h);
        return n;
    }
    void Flush(FileHandle_t h) override
    {
        std::lock_guard lock(m_mutex);
        if (auto *f = Get(h))
            Streams().Flush(f->native);
    }
    bool IsOk(FileHandle_t h) override
    {
        std::lock_guard lock(m_mutex);
        return State(h).error == 0;
    }
    bool EndOfFile(FileHandle_t h) override
    {
        std::lock_guard lock(m_mutex);
        auto s = State(h);
        return s.error || s.eof || s.position >= s.length;
    }
    void SetBufferSize(FileHandle_t, unsigned) override {
    } // 核心流已缓冲或为内存快照。Core streams are already buffered or memory snapshots.
    bool Precache(const char *name, const char *id) override
    {
        return FileExists(name, id);
    }
    bool FileExists(const char *name, const char *id) override
    {
        auto h = Open(name, "rb", id);
        if (!h)
            return false;
        Close(h);
        return true;
    }
    bool IsDirectory(const char *name, const char *id) override
    {
        std::lock_guard lock(m_mutex);
        if (!name)
            return false;
        auto p = Physical(name, id, false);
        BlueStreamEntry e{};
        if (!p.empty() && Streams().Path(BLUE_PATH_QUERY, Utf8(p).c_str(), nullptr, 0, &e) == R::Ok &&
            e.directory)
            return true;
        return !Native(name).is_absolute() && !View(id, true, false).ListFiles(name, "").empty();
    }
    bool IsFileWritable(const char *name, const char *id) override
    {
        std::lock_guard lock(m_mutex);
        auto p = Physical(name, id, false);
        if (p.empty())
            return false;
        BlueStreamEntry e{};
        return Streams().Path(BLUE_PATH_QUERY, Utf8(p).c_str(), nullptr, 0, &e) == R::Ok && e.writable;
    }
    bool SetFileWritable(const char *name, bool writable, const char *id) override
    {
        std::lock_guard lock(m_mutex);
        auto p = Physical(name, id, false);
        return !p.empty() &&
               Streams().Path(BLUE_PATH_WRITABLE, Utf8(p).c_str(), nullptr, writable, nullptr) == R::Ok;
    }
    long GetFileTime(const char *name, const char *id) override
    {
        std::lock_guard lock(m_mutex);
        if (!name)
            return 0;
        if (Native(name).is_absolute())
        {
            BlueStreamEntry e{};
            if (Streams().Path(BLUE_PATH_QUERY, name, nullptr, 0, &e) == R::Ok)
                return long((std::min)(e.modifiedUnix, int64_t(LONG_MAX)));
            return 0;
        }
        uint64_t ticks = 0;
        std::string error;
        if (View(id).GetFileTimestamp(name, ticks, error))
            return long((std::min)(int64_t(ticks / 10000000) - 11644473600LL, int64_t(LONG_MAX)));
        return 0;
    }
    long GetPathTime(const char *path, const char *id) override
    {
        return GetFileTime(path, id);
    }
    void FileTimeToString(char *out, int size, long value) override
    {
        std::tm time{};
        time_t raw = value;
        if (localtime_s(&time, &raw) || !out || size <= 0)
            return;
        if (!strftime(out, size_t(size), "%a %b %d %H:%M:%S %Y", &time))
            out[0] = 0;
    }
    void CreateDirHierarchy(const char *name, const char *id) override
    {
        // 无目录部分的文件使用现有写根，SDK 会传入空目录；无需创建目录。
        // Files without a directory use the existing write root; SDK passes an empty directory.
        if (name && !*name)
            return;
        std::lock_guard lock(m_mutex);
        auto p = Physical(name, id, true);
        if (p.empty() || Streams().Path(BLUE_PATH_MKDIR, Utf8(p).c_str(), nullptr, 0, nullptr) != R::Ok)
            Warn("CreateDirHierarchy failed.");
    }
    void RemoveFile(const char *name, const char *id) override
    {
        std::lock_guard lock(m_mutex);
        auto p = Physical(name, id, true);
        if (p.empty() || Streams().Path(BLUE_PATH_REMOVE, Utf8(p).c_str(), nullptr, 0, nullptr) != R::Ok)
            Warn("RemoveFile failed.");
    }
    bool RenameFile(const char *oldName, const char *newName, const char *id) override
    {
        std::lock_guard lock(m_mutex);
        auto a = Physical(oldName, id, true), b = Physical(newName, id, true);
        return !a.empty() && !b.empty() &&
               Streams().Path(BLUE_PATH_RENAME, Utf8(a).c_str(), Utf8(b).c_str(), 0, nullptr) == R::Ok;
    }
    char *ReadLine(char *out, int size, FileHandle_t h) override
    {
        if (!out || size <= 0)
            return nullptr;
        int n = 0;
        char c = 0;
        while (n + 1 < size && Read(&c, 1, h) == 1)
        {
            if (c == '\r')
                continue;
            out[n++] = c;
            if (c == '\n')
                break;
        }
        out[n] = 0;
        return n ? out : nullptr;
    }
    int FPrintf(FileHandle_t h, const char *format, ...) override
    {
        if (!format)
            return 0;
        va_list args;
        va_start(args, format);
        va_list copy;
        va_copy(copy, args);
        int size = _vscprintf(format, copy);
        va_end(copy);
        if (size < 0)
        {
            va_end(args);
            return 0;
        }
        std::vector<char> text(size_t(size) + 1);
        vsnprintf(text.data(), text.size(), format, args);
        va_end(args);
        return Write(text.data(), size, h);
    }
    bool ReadToBuffer(FileHandle_t h, CUtlBuffer &buffer, int maxBytes, FSAllocFunc_t alloc) override
    {
        std::lock_guard lock(m_mutex);
        unsigned left = Size(h), pos = Tell(h);
        left = pos < left ? left - pos : 0;
        if (left > INT_MAX)
            return false;
        int count = maxBytes > 0 ? (std::min)(maxBytes, int(left)) : int(left);
        if (alloc)
        { // 自定义内存归 CUtlBuffer 的外部缓冲区所有者。Custom allocation stays externally owned.
            void *data = alloc(Get(h) ? Get(h)->name.c_str() : "", unsigned(count) + 1);
            if (!data)
                return false;
            int got = Read(data, count, h);
            static_cast<char *>(data)[got] = 0;
            buffer.SetExternalBuffer(data, count + 1, got, CUtlBuffer::EXTERNAL_GROWABLE);
            return got == count;
        }
        std::vector<uint8_t> bytes(size_t(count), uint8_t{});
        int got = Read(bytes.data(), count, h);
        if (got)
            buffer.Put(bytes.data(), got);
        return got == count;
    }
    bool ReadFile(const char *name, const char *id, CUtlBuffer &buffer, int maximum, int offset,
                  FSAllocFunc_t alloc) override
    {
        if (offset < 0)
            return false;
        auto h = Open(name, "rb", id);
        if (!h)
            return false;
        Seek(h, offset, FILESYSTEM_SEEK_HEAD);
        bool ok = ReadToBuffer(h, buffer, maximum, alloc);
        Close(h);
        return ok;
    }
    bool WriteFile(const char *name, const char *id, CUtlBuffer &buffer) override
    {
        auto h = Open(name, "wb", id);
        if (!h)
            return false;
        int count = buffer.TellPut(), got = Write(buffer.Base(), count, h);
        Close(h);
        return count == got;
    }
    int ReadFileEx(const char *name, const char *id, void **output, bool terminate, bool, int maximum,
                   int offset, FSAllocFunc_t alloc) override
    {
        if (!output || offset < 0)
            return 0;
        auto h = Open(name, "rb", id);
        if (!h)
            return 0;
        unsigned total = Size(h);
        int count =
            offset <= int64_t(total) ? int((std::min)(uint64_t(INT_MAX - 1), uint64_t(total) - offset)) : 0;
        if (maximum > 0)
            count = (std::min)(count, maximum);
        if (!*output)
            *output = alloc ? alloc(name, unsigned(count) + unsigned(terminate))
                            : g_pMemAlloc->Alloc(size_t(count) + size_t(terminate));
        if (!*output)
        {
            Close(h);
            return 0;
        }
        Seek(h, offset, FILESYSTEM_SEEK_HEAD);
        int got = Read(*output, count, h);
        if (terminate)
            static_cast<char *>(*output)[got] = 0;
        Close(h);
        return got;
    }
    void AddSearchPath(const char *path, const char *id, SearchPathAdd_t type) override
    {
        std::lock_guard lock(m_mutex);
        if (!path || !id)
            return;
        auto p = Native(path);
        if (p.is_relative())
            p = m_game.parent_path() / p;
        if (!m_content.AddMount(p.lexically_normal(), id, type == PATH_ADD_TO_HEAD))
            Warn("AddSearchPath found no directory/archive.");
    }
    bool RemoveSearchPath(const char *path, const char *id) override
    {
        std::lock_guard lock(m_mutex);
        if (!path)
            return false;
        auto p = Native(path);
        if (p.is_relative())
            p = m_game.parent_path() / p;
        return m_content.RemoveMount(p.lexically_normal(), id);
    }
    void RemoveAllSearchPaths() override
    {
        std::lock_guard lock(m_mutex);
        m_useMap = false;
        m_content.RemoveMounts(nullptr);
    }
    void RemoveSearchPaths(const char *id) override
    {
        std::lock_guard lock(m_mutex);
        if (!id || !_stricmp(id, "GAME"))
            m_useMap = false;
        m_content.RemoveMounts(id);
    }
    void MarkPathIDByRequestOnly(const char *id, bool only) override
    {
        std::lock_guard lock(m_mutex);
        if (id)
        {
            if (only)
                m_requestOnly.insert(id);
            else
                m_requestOnly.erase(id);
        }
    }
    bool AddPackFile(const char *path, const char *id) override
    {
        std::lock_guard lock(m_mutex);
        return path && Lower(Utf8(Native(path).extension())) == ".vpk" &&
               m_content.AddMount(Native(path), id ? id : "GAME", true);
    }
    int GetSearchPath(const char *id, bool packs, char *out, int size) override
    {
        std::lock_guard lock(m_mutex);
        std::string result;
        auto view = View(id, packs, true);
        for (const auto &mount : view.SearchMounts())
        {
            if (!result.empty())
                result += ';';
            result += Utf8(mount.path);
        }
        Copy(result, out, size);
        return int(result.size() + 1);
    }
    const char *RelativePathToFullPath(const char *name, const char *id, char *out, int size,
                                       PathTypeFilter_t filter, PathTypeQuery_t *type) override
    {
        std::lock_guard lock(m_mutex);
        if (type)
            *type = PATH_IS_NORMAL;
        if (!name)
            return nullptr;
        if (filter == FILTER_CULLPACK)
        {
            auto p = Physical(name, id, false);
            return !p.empty() && Copy(Utf8(p), out, size) ? out : nullptr;
        }
        std::vector<uint8_t> bytes;
        std::string source, error;
        bool found = Native(name).is_absolute()
                         ? Bytes(name, id, bytes, &source)
                         : View(id, true, filter != FILTER_CULLNONPACK).ReadFile(name, bytes, source, error);
        if (!found)
            return nullptr;
        if (type && source.find(":pakfile:") != std::string::npos)
            *type = PATH_IS_MAPPACKFILE;
        else if (type && source.find(".vpk:") != std::string::npos)
            *type = PATH_IS_PACKFILE;
        return Copy(source, out, size) ? out : nullptr;
    }
    const char *GetLocalPath(const char *name, char *out, int size) override
    {
        return RelativePathToFullPath(name, nullptr, out, size, FILTER_CULLPACK, nullptr);
    }
    bool FullPathToRelativePath(const char *full, char *out, int size) override
    {
        return FullPathToRelativePathEx(full, nullptr, out, size);
    }
    bool FullPathToRelativePathEx(const char *full, const char *id, char *out, int size) override
    {
        std::lock_guard lock(m_mutex);
        if (!full)
            return false;
        auto path = Native(full).lexically_normal();
        auto view = View(id, false, true);
        for (const auto &mount : view.SearchMounts())
        {
            auto relative = path.lexically_relative(mount.path.lexically_normal());
            if (relative.empty())
                continue;
            bool valid = true;
            for (const auto &part : relative)
                if (part == "..")
                    valid = false;
            if (valid)
                return Copy(Utf8(relative), out, size);
        }
        return false;
    }
    bool GetCurrentDirectory(char *out, int size) override
    {
        BlueStreamEntry entry{};
        return Streams().Path(BLUE_PATH_CURRENT, nullptr, nullptr, 0, &entry) == R::Ok &&
               Copy(entry.name, out, size);
    }
    const char *FindFirst(const char *wildcard, FileFindHandle_t *out) override
    {
        return FindFirstEx(wildcard, nullptr, out);
    }
    const char *FindFirstEx(const char *wildcard, const char *id, FileFindHandle_t *out) override
    {
        std::lock_guard lock(m_mutex);
        if (!out)
            return nullptr;
        *out = FILESYSTEM_INVALID_FIND_HANDLE;
        if (!wildcard)
            return nullptr;
        auto path = Native(wildcard);
        std::string pattern = Utf8(path.filename()), folder = Utf8(path.parent_path());
        auto view = View(id);
        std::map<std::string, std::pair<std::string, bool>> unique;
        for (auto name : view.ListFiles(folder, ""))
        {
            if (!folder.empty())
                name = name.substr(folder.size() + 1);
            auto slash = name.find('/');
            bool directory = slash != std::string::npos;
            if (directory)
                name.resize(slash);
            if (Match(pattern, name))
                unique.emplace(Lower(name), std::make_pair(name, directory));
        }
        std::vector<std::filesystem::path> dirs;
        if (path.is_absolute())
            dirs.push_back(path.parent_path());
        else
            for (const auto &mount : view.SearchMounts())
                if (mount.kind == ContentSystem::Mount::Kind::Directory)
                    dirs.push_back(mount.path / Native(folder));
        for (const auto &dir : dirs)
        {
            uint32_t n = 0;
            auto result = Streams().List(Utf8(dir).c_str(), nullptr, 0, &n);
            if (result != R::Ok && result != R::BufferTooSmall)
                continue;
            std::vector<BlueStreamEntry> entries(n);
            if (Streams().List(Utf8(dir).c_str(), entries.data(), n, &n) != R::Ok)
                continue;
            for (const auto &e : entries)
                if (Match(pattern, e.name))
                    unique.emplace(Lower(e.name), std::make_pair(e.name, e.directory != 0));
        }
        if (unique.empty())
            return nullptr;
        Find find;
        for (auto &pair : unique)
            find.entries.push_back(std::move(pair.second));
        int key = m_nextFind++;
        auto it = m_finds.emplace(key, std::move(find)).first;
        *out = key;
        return it->second.entries[0].first.c_str();
    }
    const char *FindNext(FileFindHandle_t h) override
    {
        std::lock_guard lock(m_mutex);
        auto it = m_finds.find(h);
        if (it == m_finds.end() || ++it->second.index >= it->second.entries.size())
            return nullptr;
        return it->second.entries[it->second.index].first.c_str();
    }
    bool FindIsDirectory(FileFindHandle_t h) override
    {
        std::lock_guard lock(m_mutex);
        auto it = m_finds.find(h);
        return it != m_finds.end() && it->second.index < it->second.entries.size() &&
               it->second.entries[it->second.index].second;
    }
    void FindClose(FileFindHandle_t h) override
    {
        std::lock_guard lock(m_mutex);
        m_finds.erase(h);
    }
    FileNameHandle_t FindOrAddFileName(const char *name) override
    {
        std::lock_guard lock(m_mutex);
        if (!name)
            return nullptr;
        auto key = Lower(name);
        auto it = m_names.find(key);
        if (it != m_names.end())
            return reinterpret_cast<FileNameHandle_t>(it->second);
        auto token = m_next++;
        m_names.emplace(key, token);
        m_strings.emplace(token, name);
        auto directory = Lower(Utf8(Native(name).parent_path()));
        if (!m_directoryIDs.contains(directory))
            m_directoryIDs.emplace(directory, int(m_directoryIDs.size()));
        return reinterpret_cast<FileNameHandle_t>(token);
    }
    FileNameHandle_t FindFileName(const char *name) override
    {
        std::lock_guard lock(m_mutex);
        auto it = m_names.find(Lower(name ? name : ""));
        return it == m_names.end() ? nullptr : reinterpret_cast<FileNameHandle_t>(it->second);
    }
    bool String(const FileNameHandle_t &token, char *out, int size) override
    {
        std::lock_guard lock(m_mutex);
        auto it = m_strings.find(reinterpret_cast<uintptr_t>(token));
        return it != m_strings.end() && Copy(it->second, out, size);
    }
    int GetPathIndex(const FileNameHandle_t &token) override
    {
        std::lock_guard lock(m_mutex);
        auto it = m_strings.find(reinterpret_cast<uintptr_t>(token));
        if (it == m_strings.end())
            return -1;
        auto directory = Lower(Utf8(Native(it->second).parent_path()));
        const auto path = m_directoryIDs.find(directory);
        return path == m_directoryIDs.end() ? -1 : path->second;
    }
    bool GetOptimalIOConstraints(FileHandle_t, unsigned *offset, unsigned *size, unsigned *align) override
    {
        if (offset)
            *offset = 1;
        if (size)
            *size = 1;
        if (align)
            *align = 1;
        return true;
    }
    void *AllocOptimalReadBuffer(FileHandle_t h, unsigned size, unsigned offset) override
    {
        if (!size)
        {
            auto total = Size(h);
            size = offset < total ? total - offset : 0;
        }
        return g_pMemAlloc->Alloc(size ? size : 1);
    }
    void FreeOptimalReadBuffer(void *data) override
    {
        g_pMemAlloc->Free(data);
    }
    void BeginMapAccess() override
    {
        ++m_mapAccess;
    }
    void EndMapAccess() override
    {
        if (!m_mapAccess)
            throw std::runtime_error("Unbalanced EndMapAccess.");
        --m_mapAccess;
    }
    DVDMode_t GetDVDMode() override
    {
        return DVDMODE_OFF;
    }
    void SetWarningFunc(void (*fn)(const char *, ...)) override
    {
        m_warning = fn;
    }
    void SetWarningLevel(FileWarningLevel_t level) override
    {
        m_warningLevel = level;
    }
    void AddLoggingFunc(FileSystemLoggingFunc_t fn) override
    {
        if (fn && std::find(m_loggers.begin(), m_loggers.end(), fn) == m_loggers.end())
            m_loggers.push_back(fn);
    }
    void RemoveLoggingFunc(FileSystemLoggingFunc_t fn) override
    {
        std::erase(m_loggers, fn);
    }
    const FileSystemStatistics *GetFilesystemStatistics() override
    {
        return &m_statistics;
    }
    void PrintOpenedFiles() override
    {
        for (const auto &pair : m_files)
            Warn(pair.second->name.c_str());
    }
    void PrintSearchPaths() override
    {
        for (const auto &m : m_content.SearchMounts())
            Warn((m.pathIDs + ": " + Utf8(m.path)).c_str());
    }
    void InstallDirtyDiskReportFunc(FSDirtyDiskReportFunc_t fn) override
    {
        m_dirtyDisk = fn;
    }
    bool IsFileImmediatelyAvailable(const char *name) override
    {
        return FileExists(name, nullptr);
    }
    void GetLocalCopy(const char *name) override
    {
        // 已有本地物理文件或本地包，无远程内容需要下载。
        // Loose files and local archives require no remote download.
        if (!FileExists(name, nullptr))
            Warn("GetLocalCopy: file is unavailable.");
    }
    int HintResourceNeed(const char *list, int forget) override
    {
        if (forget)
            m_caches.clear();
        if (!list)
            return 0;
        int missing = 0;
        std::string all = list;
        size_t start = 0;
        while (start < all.size())
        {
            auto end = all.find_first_of(";\n\r", start);
            auto name = all.substr(start, end == std::string::npos ? end : end - start);
            if (!name.empty() && !FileExists(name.c_str(), nullptr))
                ++missing;
            if (end == std::string::npos)
                break;
            start = end + 1;
        }
        return missing;
    }
    WaitForResourcesHandle_t WaitForResources(const char *list) override
    {
        if (!list)
            return 0;
        int key = m_nextWait++;
        std::string names = list;
        size_t begin = 0;
        while (begin < names.size())
        {
            auto end = names.find_first_of(";\r\n", begin);
            auto name = names.substr(begin, end == std::string::npos ? end : end - begin);
            if (!name.empty())
                m_waits[key].push_back(name);
            if (end == std::string::npos)
                break;
            begin = end + 1;
        }
        m_waits.try_emplace(key);
        return key;
    }
    bool GetWaitForResourcesProgress(WaitForResourcesHandle_t h, float *progress, bool *complete) override
    {
        auto it = m_waits.find(h);
        if (it == m_waits.end())
            return false;
        size_t ready = 0;
        for (const auto &name : it->second)
            if (FileExists(name.c_str(), nullptr))
                ++ready;
        if (progress)
            *progress = it->second.empty() ? 1.f : float(ready) / float(it->second.size());
        if (complete)
            *complete = ready == it->second.size();
        return true;
    }
    void CancelWaitForResources(WaitForResourcesHandle_t h) override
    {
        m_waits.erase(h);
    }
    KeyValues *LoadKeyValues(KeyValuesPreloadType_t type, const char *name, const char *id) override
    {
        auto result = std::unique_ptr<KeyValues, void (*)(KeyValues *)>(
            new KeyValues(""), [](KeyValues *p) { p->deleteThis(); });
        if (!LoadKeyValues(*result, type, name, id))
            return nullptr;
        return result.release();
    }
    bool LoadKeyValues(KeyValues &value, KeyValuesPreloadType_t, const char *name, const char *id) override
    {
        std::vector<uint8_t> bytes;
        if (!Bytes(name, id, bytes))
            return false;
        bytes.push_back(0);
        return value.LoadFromBuffer(name, reinterpret_cast<const char *>(bytes.data()), this, id);
    }
    bool ExtractRootKeyName(KeyValuesPreloadType_t type, char *out, size_t size, const char *name,
                            const char *id) override
    {
        auto *kv = LoadKeyValues(type, name, id);
        if (!kv)
            return false;
        bool ok = size <= INT_MAX && Copy(kv->GetName(), out, int(size));
        kv->deleteThis();
        return ok;
    }
    FileCacheHandle_t CreateFileCache() override
    {
        auto id = m_next++;
        m_caches.emplace(id, std::make_unique<Cache>());
        return reinterpret_cast<FileCacheHandle_t>(id);
    }
    void AddFilesToFileCache(FileCacheHandle_t handle, const char **names, int count, const char *id) override
    {
        auto it = m_caches.find(reinterpret_cast<uintptr_t>(handle));
        if (it == m_caches.end() || count < 0 || (!names && count))
            return;
        for (int i = 0; i < count; ++i)
        {
            std::vector<uint8_t> bytes;
            if (Bytes(names[i], id, bytes))
                it->second->files.insert_or_assign(Lower(names[i]), std::move(bytes));
            else
                it->second->complete = false;
        }
    }
    bool IsFileCacheFileLoaded(FileCacheHandle_t h, const char *name) override
    {
        auto it = m_caches.find(reinterpret_cast<uintptr_t>(h));
        return it != m_caches.end() && name && it->second->files.contains(Lower(name));
    }
    bool IsFileCacheLoaded(FileCacheHandle_t h) override
    {
        auto it = m_caches.find(reinterpret_cast<uintptr_t>(h));
        return it != m_caches.end() && it->second->complete;
    }
    void DestroyFileCache(FileCacheHandle_t h) override
    {
        m_caches.erase(reinterpret_cast<uintptr_t>(h));
    }
    void SetWriteProtectionEnable(bool enable) override
    {
        m_writeProtection = enable;
    }
    bool GetWriteProtectionEnable() const override
    {
        return m_writeProtection;
    }
    void SetWhitelistSpewFlags(int flags) override
    {
        m_whitelistFlags = flags;
    }
    int GetWhitelistSpewFlags() override
    {
        return m_whitelistFlags;
    }
    bool GetCaseCorrectFullPath_Ptr(const char *full, char *out, int size) override
    {
        // 磁盘枚举返回实际大小写；不把不存在的路径伪装成已存在。
        // Disk enumeration preserves real spelling and verifies every component.
        if (!full)
            return false;
        auto path = Native(full);
        if (!path.is_absolute())
            return false;
        auto current = path.root_path();
        for (const auto &part : path.relative_path())
        {
            uint32_t count = 0;
            auto r = Streams().List(Utf8(current).c_str(), nullptr, 0, &count);
            if (r != R::Ok && r != R::BufferTooSmall)
                return false;
            std::vector<BlueStreamEntry> entries(count);
            if (Streams().List(Utf8(current).c_str(), entries.data(), count, &count) != R::Ok)
                return false;
            auto wanted = Lower(Utf8(part));
            auto it = std::find_if(entries.begin(), entries.end(),
                                   [&](const auto &e) { return Lower(e.name) == wanted; });
            if (it == entries.end())
                return false;
            current /= Native(it->name);
        }
        return Copy(Utf8(current), out, size);
    }
    // 同步完成是合法的异步结果；暂停时保留请求，恢复/Finish 执行实际 I/O。
    // Inline completion is valid; suspended requests perform real I/O on resume/Finish.
    FSAsyncStatus_t AsyncReadMultiple(const FileAsyncRequest_t *requests, int count,
                                      FSAsyncControl_t *controls) override
    {
        std::lock_guard lock(m_mutex);
        if (!m_accept || count < 0 || (!requests && count))
            return FSASYNC_ERR_FAILURE;
        FSAsyncStatus_t overall = FSASYNC_OK;
        for (int i = 0; i < count; ++i)
        {
            if (controls)
                controls[i] = nullptr;
            const auto &request = requests[i];
            if (!request.pszFilename || request.nOffset < 0 || request.nBytes < -1 ||
                (request.pfnAlloc && (request.flags & FSASYNC_FLAGS_FREEDATAPTR)))
                return FSASYNC_ERR_FAILURE;
            auto task = std::make_shared<Async>();
            task->name = request.pszFilename;
            task->path = request.pszPathID ? request.pszPathID : "";
            task->request = request;
            task->request.pszFilename = task->name.c_str();
            task->request.pszPathID = task->path.empty() ? nullptr : task->path.c_str();
            task->refs = controls ? 1 : 0;
            task->retain = controls != nullptr && !(request.flags & FSASYNC_FLAGS_FREEDATAPTR);
            auto key = m_next++;
            auto *raw = task.get();
            task->action = [this, raw] {
                const auto &req = raw->request;
                std::vector<uint8_t> bytes;
                if (!Bytes(req.pszFilename, req.pszPathID, bytes))
                    return FSASYNC_ERR_FILEOPEN;
                if (req.nBytes == -1)
                    return FSASYNC_OK;
                size_t offset = (std::min)(size_t(req.nOffset), bytes.size());
                size_t size = bytes.size() - offset;
                if (req.nBytes > 0)
                    size = (std::min)(size, size_t(req.nBytes));
                if (size > INT_MAX - 1)
                    return FSASYNC_ERR_NOMEMORY;
                raw->data = req.pData;
                if (!raw->data)
                {
                    size_t allocation = size + ((req.flags & FSASYNC_FLAGS_NULLTERMINATE) ? 1 : 0);
                    if (!allocation)
                        allocation = 1;
                    raw->data = req.pfnAlloc ? req.pfnAlloc(req.pszFilename, unsigned(allocation))
                                             : g_pMemAlloc->Alloc(allocation);
                    if (!raw->data)
                        return FSASYNC_ERR_NOMEMORY;
                    raw->owned = !req.pfnAlloc && !(req.flags & FSASYNC_FLAGS_ALLOCNOFREE);
                }
                else
                    raw->owned = (req.flags & FSASYNC_FLAGS_FREEDATAPTR) != 0;
                if (size)
                    memcpy(raw->data, bytes.data() + offset, size);
                if (req.flags & FSASYNC_FLAGS_NULLTERMINATE)
                    static_cast<char *>(raw->data)[size] = 0;
                raw->request.pData = raw->data;
                raw->bytes = int(size);
                return FSASYNC_OK;
            };
            m_async.emplace(key, task);
            if (controls)
                controls[i] = reinterpret_cast<FSAsyncControl_t>(key);
            if ((request.flags & FSASYNC_FLAGS_SYNC) && !m_callback)
                Execute(task);
            else
                Pump();
            if (task->status < 0)
                overall = task->status;
            else if (task->status == FSASYNC_STATUS_PENDING && overall == FSASYNC_OK)
                overall = FSASYNC_STATUS_PENDING;
        }
        return overall;
    }
    FSAsyncStatus_t AsyncReadMultipleCreditAlloc(const FileAsyncRequest_t *r, int n, const char *, int,
                                                 FSAsyncControl_t *c) override
    {
        return AsyncReadMultiple(r, n, c);
    }
    FSAsyncStatus_t AsyncWrite(const char *n, const void *p, int size, bool free, bool append,
                               FSAsyncControl_t *c) override
    {
        return SubmitWrite(n, p, size, free, append, c);
    }
    FSAsyncStatus_t AsyncAppend(const char *n, const void *p, int size, bool free,
                                FSAsyncControl_t *c) override
    {
        return SubmitWrite(n, p, size, free, true, c);
    }
    FSAsyncStatus_t AsyncAppendFile(const char *target, const char *source, FSAsyncControl_t *c) override
    {
        std::vector<uint8_t> bytes;
        if (!Bytes(source, nullptr, bytes))
            return FSASYNC_ERR_FILEOPEN;
        return SubmitWrite(target, bytes.data(), int(bytes.size()), false, true, c);
    }
    FSAsyncStatus_t AsyncWriteFile(const char *n, const CUtlBuffer *buffer, int size, bool free, bool append,
                                   FSAsyncControl_t *c) override
    {
        if (!buffer || size < 0 || size > buffer->TellPut())
            return FSASYNC_ERR_FAILURE;
        auto result = SubmitWrite(n, buffer->Base(), size, false, append, c);
        if (free)
            delete buffer;
        return result;
    }
    void AsyncFinishAll(int priority) override
    {
        std::lock_guard lock(m_mutex);
        Pump(true, false, priority);
    }
    void AsyncFinishAllWrites() override
    {
        std::lock_guard lock(m_mutex);
        Pump(true, true);
    }
    FSAsyncStatus_t AsyncFlush() override
    {
        std::lock_guard lock(m_mutex);
        for (auto &pair : m_async)
            if (pair.second->status == FSASYNC_STATUS_PENDING)
                pair.second->status = FSASYNC_STATUS_ABORTED;
        return FSASYNC_OK;
    }
    bool AsyncSuspend() override
    {
        std::lock_guard lock(m_mutex);
        if (m_suspend)
            return false;
        m_suspend = true;
        return true;
    }
    bool AsyncResume() override
    {
        std::lock_guard lock(m_mutex);
        if (!m_suspend)
            return false;
        m_suspend = false;
        Pump();
        return true;
    }
    FSAsyncStatus_t AsyncFinish(FSAsyncControl_t h, bool wait) override
    {
        std::lock_guard lock(m_mutex);
        auto task = Control(h);
        if (!task)
            return FSASYNC_ERR_UNKNOWNID;
        if (wait && !m_callback)
            Execute(task);
        return task->status;
    }
    FSAsyncStatus_t AsyncGetResult(FSAsyncControl_t h, void **out, int *bytes) override
    {
        std::lock_guard lock(m_mutex);
        auto task = Control(h);
        if (!task)
            return FSASYNC_ERR_UNKNOWNID;
        if (out)
            *out = task->data;
        if (bytes)
            *bytes = task->bytes;
        return task->status;
    }
    FSAsyncStatus_t AsyncAbort(FSAsyncControl_t h) override
    {
        std::lock_guard lock(m_mutex);
        auto task = Control(h);
        if (!task)
            return FSASYNC_ERR_UNKNOWNID;
        if (task->status == FSASYNC_STATUS_PENDING)
            task->status = FSASYNC_STATUS_ABORTED;
        return task->status;
    }
    FSAsyncStatus_t AsyncStatus(FSAsyncControl_t h) override
    {
        std::lock_guard lock(m_mutex);
        auto task = Control(h);
        return task ? task->status : FSASYNC_ERR_UNKNOWNID;
    }
    FSAsyncStatus_t AsyncSetPriority(FSAsyncControl_t h, int priority) override
    {
        std::lock_guard lock(m_mutex);
        auto task = Control(h);
        if (!task)
            return FSASYNC_ERR_UNKNOWNID;
        task->request.priority = priority;
        return task->status;
    }
    void AsyncAddRef(FSAsyncControl_t h) override
    {
        std::lock_guard lock(m_mutex);
        if (auto task = Control(h))
            ++task->refs;
    }
    void AsyncRelease(FSAsyncControl_t h) override
    {
        std::lock_guard lock(m_mutex);
        if (auto task = Control(h))
            if (--task->refs <= 0 && task->status != FSASYNC_STATUS_PENDING)
                m_async.erase(reinterpret_cast<uintptr_t>(h));
    }
    FSAsyncStatus_t AsyncBeginRead(const char *name, FSAsyncFile_t *out) override
    {
        if (!out || !FileExists(name, nullptr))
            return FSASYNC_ERR_FILEOPEN;
        auto key = m_next++;
        m_asyncFiles.emplace(key, name);
        *out = reinterpret_cast<FSAsyncFile_t>(key);
        return FSASYNC_OK;
    }
    FSAsyncStatus_t AsyncEndRead(FSAsyncFile_t h) override
    {
        return m_asyncFiles.erase(reinterpret_cast<uintptr_t>(h)) ? FSASYNC_OK : FSASYNC_ERR_UNKNOWNID;
    }

    // 非本地服务不能伪装成功；调用者能够观察失败并选择后续路径。
    // Optional nonlocal services report failure instead of claiming completion.
    bool UnzipFile(const char *, const char *, const char *) override
    {
        Warn("Generic ZIP extraction is not implemented; BSP/VPK reads remain available.");
        return false;
    }
    // 这里只转换 SDK 请求；模块路径验证、加载和延迟卸载由专门的加载器负责。
    // Translate SDK requests; the module loader owns validation, loading and deferred unload.
    CSysModule *LoadModule(const char *filename, const char *pathID, bool validated) override
    {
        return BlueBridge_LoadFileSystemModule(filename, pathID, validated);
    }
    void UnloadModule(CSysModule *module) override
    {
        BlueBridge_UnloadFileSystemModule(module);
    }
    void AsyncAddFetcher(IAsyncFileFetch *fetcher) override
    {
        if (fetcher)
            Unsupported("external asynchronous fetchers");
    }
    void AsyncRemoveFetcher(IAsyncFileFetch *) override {}
#if defined(TRACK_BLOCKING_IO)
    void EnableBlockingFileAccessTracking(bool enabled) override
    {
        if (enabled)
            Unsupported("blocking I/O timing collector");
    }
    bool IsBlockingFileAccessEnabled() const override
    {
        return false;
    }
    IBlockingFileItemList *RetrieveBlockingFileAccessInfo() override
    {
        return nullptr;
    }
#endif
    // 预载是优化提示；普通 KeyValues 仍从真实文件解析。
    // Preload is an optimization hint; regular KeyValues still parse real files.
    void SetupPreloadData() override {}
    void DiscardPreloadData() override
    {
        m_caches.clear();
    }
    void LoadCompiledKeyValues(KeyValuesPreloadType_t, const char *) override
    {
        Warn("Compiled KeyValues preloading is unavailable; LoadKeyValues uses source text.");
    }
    bool GetFileTypeForFullPath(const char *full, wchar_t *output, size_t bytes) override
    {
        if (!full || !output || bytes < sizeof(wchar_t))
            return false;
        output[0] = 0;
        auto extension = Native(full).extension().wstring();
        if (extension.empty() || (extension.size() + 1) * sizeof(wchar_t) > bytes)
            return false;
        memcpy(output, extension.c_str(), (extension.size() + 1) * sizeof(wchar_t));
        return true;
    }
    void EnableWhitelistFileTracking(bool enable, bool cache, bool check) override
    {
        if (enable || cache || check)
            Unsupported("pure-server file integrity tracking");
    }
    void RegisterFileWhitelist(IPureServerWhitelist *whitelist, IFileList **reload) override
    {
        if (reload)
            *reload = nullptr;
        if (whitelist)
            Unsupported("pure-server whitelist enforcement");
    }
    void MarkAllCRCsUnverified() override {}
    void CacheFileCRCs(const char *, ECacheCRCType, IFileList *) override
    {
        Unsupported("pure-server CRC cache");
    }
    EFileCRCStatus CheckCachedFileHash(const char *, const char *, int, FileHash_t *) override
    {
        return k_eFileCRCStatus_CantOpenFile;
    }
    int GetUnverifiedFileHashes(CUnverifiedFileHash *, int) override
    {
        return 0;
    }
    bool RegisterMemoryFile(CMemoryFileBacking *, CMemoryFileBacking **existing) override
    {
        if (existing)
            *existing = nullptr;
        Warn("External CMemoryFileBacking registration is unsupported.");
        return false;
    }
    void UnregisterMemoryFile(CMemoryFileBacking *) override {}
    void CacheAllVPKFileHashes(bool cache, bool check) override
    {
        if (cache || check)
            Unsupported("VPK integrity hash cache");
    }
    bool CheckVPKFileHash(int, int, int, MD5Value_t &) override
    {
        return false;
    }
    void NotifyFileUnloaded(const char *filename, const char *) override
    {
        if (filename)
            for (auto &pair : m_caches)
                pair.second->files.erase(Lower(filename));
    }
};
static_assert(!std::is_abstract_v<FileSystem>, "VFileSystem022 must implement every SDK slot.");
std::unique_ptr<FileSystem> g_provider;
} // namespace

bool BlueBridge_InitializeFileSystem()
{
    if (g_provider)
        return true;
    try
    {
        const auto *content = BlueBridge_GetConfiguredServerContent();
        if (!content)
            return false;
        // 先检查导出，再获取保留引用的绑定，给旧 Engine 留下可读日志。
        // Diagnose an old Engine before entering the retained API binding.
        auto engine = GetModuleHandleW(L"Engine.dll");
        auto query =
            engine ? reinterpret_cast<BlueStreamGetAPIFn>(GetProcAddress(engine, "BlueEngine_GetStreamAPI"))
                   : nullptr;
        if (!query || !query(1, sizeof(BlueStreamAPI)))
            throw std::runtime_error(
                "Rebuild and copy Engine.dll: BlueStreamAPI v1 is missing or incompatible.");
        const auto &api = Streams();
        if (!api.Open || !api.Memory || !api.Close || !api.Read || !api.Write || !api.Seek || !api.State ||
            !api.Flush || !api.Path || !api.List)
            return false;
        auto provider = std::make_unique<FileSystem>(*content);
        provider->AddSearchPath(Utf8(content->GetDiscovery().gameDirectory).c_str(), "MOD+DEFAULT_WRITE_PATH",
                                PATH_ADD_TO_HEAD);
        if (!BlueBridge_RegisterSourceTestInterface(FILESYSTEM_INTERFACE_VERSION,
                                                    static_cast<IFileSystem *>(provider.get())))
            return false;
        if (!BlueBridge_RegisterSourceTestInterface(BASEFILESYSTEM_INTERFACE_VERSION,
                                                    static_cast<IBaseFileSystem *>(provider.get())))
        {
            BlueBridge_UnregisterSourceTestInterface(FILESYSTEM_INTERFACE_VERSION,
                                                     static_cast<IFileSystem *>(provider.get()));
            return false;
        }
        g_provider = std::move(provider);
        BlueTier0Binding::Get().WriteText(
            BlueTier0LogLevel::Info, "FileSystem",
            "VFileSystem022 / VBaseFileSystem011 registered; Engine byte streams connected.");
        return true;
    }
    catch (const std::exception &e)
    {
        BlueTier0Binding::Get().WriteText(BlueTier0LogLevel::Error, "FileSystem", e.what());
        return false;
    }
}
void BlueBridge_PrepareFileSystemUnload()
{
    if (g_provider)
        g_provider->PrepareUnload();
}
void BlueBridge_ShutdownFileSystem()
{
    if (!g_provider)
        return;
    BlueBridge_UnregisterSourceTestInterface(FILESYSTEM_INTERFACE_VERSION,
                                             static_cast<IFileSystem *>(g_provider.get()));
    BlueBridge_UnregisterSourceTestInterface(BASEFILESYSTEM_INTERFACE_VERSION,
                                             static_cast<IBaseFileSystem *>(g_provider.get()));
    g_provider.reset();
}

// 只返回本层拥有的 SDK 适配器，原生模块不会接收该指针。
// Return this layer's SDK adapter only; native modules never receive this pointer.
IFileSystem *BlueBridge_GetFileSystem()
{
    return g_provider.get();
}
