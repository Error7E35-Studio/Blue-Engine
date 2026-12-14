// Copyright (c) 2026 Error7E35 Studio
// See the repository LICENSE.txt for Blue Engine licensing terms.

#include "BlueStreamAPI.h"
#include "BlueWorldServicesInternal.h"
#ifndef NOMINMAX
#define NOMINMAX
#endif
#define WIN32_LEAN_AND_MEAN
#include <Windows.h>
#include <algorithm>
#include <cstring>
#include <filesystem>
#include <limits>
#include <memory>
#include <mutex>
#include <string>
#include <unordered_map>
#include <vector>

namespace
{
using R = BlueEntityResult;
struct Stream
{
    HANDLE file = INVALID_HANDLE_VALUE;
    std::vector<uint8_t> memory;
    uint64_t cursor = 0;
    DWORD error = 0;
    bool eof = false, append = false;
    ~Stream()
    {
        if (file != INVALID_HANDLE_VALUE)
            CloseHandle(file);
    }
};
std::mutex g_mutex;
std::unordered_map<BlueStreamHandle, std::unique_ptr<Stream>> g_streams;
uint64_t g_next = 1;

std::wstring Wide(const char *s)
{
    if (!s || !*s)
        throw std::invalid_argument("empty path");
    int n = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, s, -1, nullptr, 0);
    if (!n)
        throw std::invalid_argument("invalid UTF-8 path");
    std::wstring result(size_t(n), 0);
    MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, s, -1, result.data(), n);
    result.pop_back();
    return result;
}
template <class F> R Call(F &&fn)
{
    try
    {
        std::lock_guard lock(g_mutex);
        return fn();
    }
    catch (const std::bad_alloc &)
    {
        return R::AllocationFailed;
    }
    catch (const std::invalid_argument &)
    {
        return R::InvalidArgument;
    }
    catch (...)
    {
        return R::InternalError;
    }
}
R Store(std::unique_ptr<Stream> stream, BlueStreamHandle *output)
{
    if (!output || !g_next)
        return R::InvalidArgument;
    const auto id = g_next++;
    g_streams.emplace(id, std::move(stream));
    *output = id;
    return R::Ok;
}
R __cdecl Open(const char *path, const char *mode, BlueStreamHandle *output)
{
    return Call([&] {
        if (!mode || !strchr("rwa", mode[0]))
            return R::InvalidArgument;
        bool plus = strchr(mode, '+') != nullptr;
        DWORD access = mode[0] == 'r' ? GENERIC_READ : GENERIC_WRITE;
        if (plus)
            access |= GENERIC_READ | GENERIC_WRITE;
        auto stream = std::make_unique<Stream>();
        stream->file = CreateFileW(Wide(path).c_str(), access,
                                   FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr,
                                   mode[0] == 'w'   ? CREATE_ALWAYS
                                   : mode[0] == 'a' ? OPEN_ALWAYS
                                                    : OPEN_EXISTING,
                                   FILE_ATTRIBUTE_NORMAL, nullptr);
        if (stream->file == INVALID_HANDLE_VALUE)
            return R::NotReady;
        stream->append = mode[0] == 'a';
        if (stream->append)
        {
            LARGE_INTEGER zero{};
            SetFilePointerEx(stream->file, zero, nullptr, FILE_END);
        }
        return Store(std::move(stream), output);
    });
}
R __cdecl Memory(const void *data, uint64_t size, BlueStreamHandle *output)
{
    return Call([&] {
        if ((size && !data) || size > SIZE_MAX)
            return R::InvalidArgument;
        auto stream = std::make_unique<Stream>();
        if (size)
            stream->memory.assign(static_cast<const uint8_t *>(data),
                                  static_cast<const uint8_t *>(data) + size);
        return Store(std::move(stream), output);
    });
}
R __cdecl Close(BlueStreamHandle id)
{
    return Call([&] { return g_streams.erase(id) ? R::Ok : R::InvalidHandle; });
}
R __cdecl Read(BlueStreamHandle id, void *data, uint32_t count, uint32_t *transferred)
{
    return Call([&] {
        if (!transferred || (count && !data))
            return R::InvalidArgument;
        *transferred = 0;
        auto it = g_streams.find(id);
        if (it == g_streams.end())
            return R::InvalidHandle;
        auto &stream = *it->second;
        if (stream.file == INVALID_HANDLE_VALUE)
        {
            uint64_t available =
                stream.cursor < stream.memory.size() ? stream.memory.size() - stream.cursor : 0;
            *transferred = uint32_t((std::min)(uint64_t(count), available));
            if (*transferred)
                memcpy(data, stream.memory.data() + stream.cursor, *transferred);
            stream.cursor += *transferred;
        }
        else if (!ReadFile(stream.file, data, count, reinterpret_cast<DWORD *>(transferred), nullptr))
        {
            stream.error = GetLastError();
            return R::InternalError;
        }
        stream.eof = *transferred < count;
        return R::Ok;
    });
}
R __cdecl Write(BlueStreamHandle id, const void *data, uint32_t count, uint32_t *transferred)
{
    return Call([&] {
        if (!transferred || (count && !data))
            return R::InvalidArgument;
        *transferred = 0;
        auto it = g_streams.find(id);
        if (it == g_streams.end())
            return R::InvalidHandle;
        auto &s = *it->second;
        if (s.file == INVALID_HANDLE_VALUE)
        {
            s.error = ERROR_ACCESS_DENIED;
            return R::InvalidArgument;
        }
        if (s.append)
        {
            LARGE_INTEGER zero{};
            if (!SetFilePointerEx(s.file, zero, nullptr, FILE_END))
                return R::InternalError;
        }
        if (!WriteFile(s.file, data, count, reinterpret_cast<DWORD *>(transferred), nullptr))
        {
            s.error = GetLastError();
            return R::InternalError;
        }
        s.eof = false;
        return R::Ok;
    });
}
R __cdecl Seek(BlueStreamHandle id, int64_t offset, uint32_t origin)
{
    return Call([&] {
        if (origin > 2)
            return R::InvalidArgument;
        auto it = g_streams.find(id);
        if (it == g_streams.end())
            return R::InvalidHandle;
        auto &s = *it->second;
        if (s.file == INVALID_HANDLE_VALUE)
        {
            uint64_t base = origin == 0 ? 0 : origin == 1 ? s.cursor : s.memory.size();
            if (base > INT64_MAX || (offset > 0 && base > uint64_t(INT64_MAX - offset)) ||
                (offset < 0 && uint64_t(-(offset + 1)) + 1 > base))
                return R::InvalidArgument;
            s.cursor = uint64_t(int64_t(base) + offset);
        }
        else
        {
            LARGE_INTEGER move{};
            move.QuadPart = offset;
            if (!SetFilePointerEx(s.file, move, nullptr, origin))
            {
                s.error = GetLastError();
                return R::InvalidArgument;
            }
        }
        s.eof = false;
        return R::Ok;
    });
}
R __cdecl State(BlueStreamHandle id, BlueStreamState *output)
{
    return Call([&] {
        if (!output)
            return R::InvalidArgument;
        auto it = g_streams.find(id);
        if (it == g_streams.end())
            return R::InvalidHandle;
        auto &s = *it->second;
        BlueStreamState state{};
        state.error = s.error;
        state.eof = s.eof;
        if (s.file == INVALID_HANDLE_VALUE)
        {
            state.length = s.memory.size();
            state.position = s.cursor;
        }
        else
        {
            LARGE_INTEGER length{}, position{}, zero{};
            if (!GetFileSizeEx(s.file, &length) || !SetFilePointerEx(s.file, zero, &position, FILE_CURRENT))
                return R::InternalError;
            state.length = length.QuadPart;
            state.position = position.QuadPart;
        }
        *output = state;
        return R::Ok;
    });
}
R __cdecl Flush(BlueStreamHandle id)
{
    return Call([&] {
        auto it = g_streams.find(id);
        if (it == g_streams.end())
            return R::InvalidHandle;
        auto &s = *it->second;
        if (s.file != INVALID_HANDLE_VALUE && !FlushFileBuffers(s.file))
        {
            s.error = GetLastError();
            return R::InternalError;
        }
        return R::Ok;
    });
}
void Fill(const WIN32_FILE_ATTRIBUTE_DATA &d, BlueStreamEntry &entry)
{
    entry.directory = (d.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0;
    entry.writable = (d.dwFileAttributes & FILE_ATTRIBUTE_READONLY) == 0;
    entry.length = (uint64_t(d.nFileSizeHigh) << 32) | d.nFileSizeLow;
    const uint64_t ticks =
        (uint64_t(d.ftLastWriteTime.dwHighDateTime) << 32) | d.ftLastWriteTime.dwLowDateTime;
    entry.modifiedUnix = int64_t(ticks / 10000000) - 11644473600LL;
}
R __cdecl Path(uint32_t op, const char *path, const char *other, uint32_t value, BlueStreamEntry *output)
{
    return Call([&] {
        if (op == BLUE_PATH_CURRENT)
        {
            if (!output)
                return R::InvalidArgument;
            const auto directory = std::filesystem::current_path().generic_u8string();
            if (directory.size() >= sizeof(output->name))
                return R::BufferTooSmall;
            BlueStreamEntry entry{};
            entry.directory = 1;
            memcpy(entry.name, directory.data(), directory.size());
            *output = entry;
            return R::Ok;
        }
        auto wide = Wide(path);
        std::error_code ec;
        if (op == BLUE_PATH_QUERY)
        {
            if (!output)
                return R::InvalidArgument;
            WIN32_FILE_ATTRIBUTE_DATA data{};
            if (!GetFileAttributesExW(wide.c_str(), GetFileExInfoStandard, &data))
                return R::NotReady;
            BlueStreamEntry entry{};
            Fill(data, entry);
            *output = entry;
            return R::Ok;
        }
        if (op == BLUE_PATH_MKDIR)
        {
            std::filesystem::create_directories(wide, ec);
            return ec ? R::InternalError : R::Ok;
        }
        if (op == BLUE_PATH_REMOVE)
            return DeleteFileW(wide.c_str()) ? R::Ok : R::NotReady;
        if (op == BLUE_PATH_RENAME)
            return MoveFileExW(wide.c_str(), Wide(other).c_str(),
                               MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)
                       ? R::Ok
                       : R::InternalError;
        if (op == BLUE_PATH_WRITABLE)
        {
            DWORD attrs = GetFileAttributesW(wide.c_str());
            if (attrs == INVALID_FILE_ATTRIBUTES)
                return R::NotReady;
            attrs = value ? (attrs & ~FILE_ATTRIBUTE_READONLY) : (attrs | FILE_ATTRIBUTE_READONLY);
            return SetFileAttributesW(wide.c_str(), attrs) ? R::Ok : R::InternalError;
        }
        return R::InvalidArgument;
    });
}
R __cdecl List(const char *path, BlueStreamEntry *output, uint32_t capacity, uint32_t *count)
{
    return Call([&] {
        if (!count || (capacity && !output))
            return R::InvalidArgument;
        std::vector<BlueStreamEntry> entries;
        std::error_code ec;
        std::filesystem::directory_iterator iterator(Wide(path), ec);
        if (ec)
            return R::NotReady;
        for (const auto &item : iterator)
        {
            WIN32_FILE_ATTRIBUTE_DATA data{};
            if (!GetFileAttributesExW(item.path().c_str(), GetFileExInfoStandard, &data))
                return R::InternalError;
            BlueStreamEntry entry{};
            Fill(data, entry);
            auto name = item.path().filename().u8string();
            if (name.size() >= sizeof(entry.name))
                return R::BufferTooSmall;
            memcpy(entry.name, name.data(), name.size());
            entries.push_back(entry);
        }
        *count = uint32_t(entries.size());
        if (capacity < entries.size())
            return R::BufferTooSmall;
        std::copy(entries.begin(), entries.end(), output);
        return R::Ok;
    });
}
const BlueStreamAPI g_api{
    sizeof(BlueStreamAPI), 1, Open, Memory, Close, Read, Write, Seek, State, Flush, Path, List};
} // namespace
BLUE_WORLD_SERVICE_EXPORT const BlueStreamAPI *__cdecl BlueEngine_GetStreamAPI(uint32_t version,
                                                                               uint32_t size)
{
    return version == 1 && size == sizeof(BlueStreamAPI) ? &g_api : nullptr;
}
