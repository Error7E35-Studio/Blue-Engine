// Copyright (c) 2026 Error7E35 Studio
// See the repository LICENSE.txt for Blue Engine licensing terms.

#include "BlueServerControlAPI.h"
#include "BlueWorldServicesInternal.h"

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif

#ifndef NOMINMAX
#define NOMINMAX
#endif

#include <Windows.h>

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <deque>
#include <filesystem>
#include <map>
#include <memory>
#include <mutex>
#include <new>
#include <string>
#include <system_error>
#include <thread>
#include <utility>
#include <vector>

extern "C" const BlueGameHostAPI* __cdecl BlueEngine_GetGameHostAPI(
    uint32_t version,
    uint32_t size);

namespace
{
    using Result = BlueEntityResult;

    constexpr uint32_t kApiVersion = 1;
    constexpr uint32_t kMaximumPhase = 4;
    constexpr uint32_t kMaximumClasses = 65535;
    constexpr uint32_t kMaximumStyles = 256;
    constexpr size_t kMaximumStyleLength = 256;
    constexpr size_t kMaximumRequests = 16;
    constexpr size_t kMaximumRequirements = 8192;
    constexpr size_t kMaximumDecals = 65536;
    constexpr size_t kMaximumRootPathLength = 32767;

    // 只用于把参数校验失败转换成稳定的 C ABI 返回值。
    // Invalid arguments never propagate C++ exceptions across the API boundary.
    struct InvalidArgument
    {
    };

    // -------------------------------------------------------------------------
    // 字符串和路径
    // -------------------------------------------------------------------------

    std::string ReadText(
        const char* input,
        size_t maximumLength,
        bool allowEmpty = false)
    {
        if (!input)
            throw InvalidArgument{};

        size_t length = 0;
        while (length <= maximumLength && input[length] != '\0')
            ++length;

        if (length > maximumLength || (!allowEmpty && length == 0))
            throw InvalidArgument{};

        return std::string(input, length);
    }

    template<size_t Capacity>
    std::string ReadStringField(const char(&input)[Capacity])
    {
        const auto* end = static_cast<const char*>(
            std::memchr(input, '\0', Capacity));

        if (!end)
            throw InvalidArgument{};

        return std::string(input, static_cast<size_t>(end - input));
    }

    std::filesystem::path ReadUtf8RootPath(const char* input)
    {
        const std::string text = ReadText(input, kMaximumRootPathLength);

        // char8_t 字符串明确表示 UTF-8，避免 Windows 按系统代码页解释路径。
        // C++20 path accepts u8string directly; deprecated u8path is unnecessary.
        const std::u8string utf8(text.begin(), text.end());
        return std::filesystem::path(utf8);
    }

    bool IsValidMapName(const std::string& name)
    {
        if (!name.empty() && name.front() == '/')
            return false;

        if (name.find("..") != std::string::npos)
            return false;

        for (char character : name)
        {
            const auto byte = static_cast<unsigned char>(character);
            if (byte < 33 || character == ';' || character == '"' ||
                character == ':' || character == '\\')
            {
                return false;
            }
        }

        return true;
    }

    bool IsTransitionSaveFile(const std::filesystem::path& file)
    {
        std::wstring extension = file.extension().wstring();

        for (wchar_t& character : extension)
        {
            if (character >= L'A' && character <= L'Z')
                character = static_cast<wchar_t>(character + (L'a' - L'A'));
        }

        return extension == L".hl1" ||
            extension == L".hl2" ||
            extension == L".hl3";
    }

    // -------------------------------------------------------------------------
    // 状态与句柄注册表
    // -------------------------------------------------------------------------

    struct ServerState
    {
        std::thread::id ownerThread = std::this_thread::get_id();
        BlueGameHost host = 0;
        uint32_t phase = 0;
        uint32_t classCount = 0;
        bool saveClearPending = false;

        std::map<uint32_t, std::string> styles;
        std::vector<BlueServerRequirement> requirements;
        std::vector<BlueServerDecal> decals;
        std::deque<BlueServerRequest> requests;
    };

    struct ServerRegistry
    {
        std::mutex mutex;
        BlueServerControl nextHandle = 1;
        std::map<BlueServerControl, std::shared_ptr<ServerState>> servers;
    };

    ServerRegistry& GetRegistry()
    {
        static ServerRegistry registry;
        return registry;
    }

    template<class Function>
    Result InvokeOnOwnerThread(BlueServerControl handle, Function&& function)
    {
        try
        {
            std::shared_ptr<ServerState> state;

            // 注册表锁只保护句柄查找，业务回调期间不持有这把锁。
            // The shared reference keeps the state alive after lookup.
            {
                auto& registry = GetRegistry();
                std::lock_guard<std::mutex> lock(registry.mutex);

                const auto found = registry.servers.find(handle);
                if (found == registry.servers.end())
                    return Result::InvalidHandle;

                state = found->second;
            }

            if (state->ownerThread != std::this_thread::get_id())
                return Result::WrongThread;

            return function(*state);
        }
        catch (const InvalidArgument&)
        {
            return Result::InvalidArgument;
        }
        catch (const std::bad_alloc&)
        {
            return Result::AllocationFailed;
        }
        catch (...)
        {
            return Result::InternalError;
        }
    }

    // -------------------------------------------------------------------------
    // 创建、销毁和服务器阶段
    // -------------------------------------------------------------------------

    Result __cdecl CreateServerControl(
        BlueGameHost host,
        BlueServerControl* output)
    {
        if (!output)
            return Result::InvalidArgument;

        *output = 0;

        const auto* hostAPI = BlueEngine_GetGameHostAPI(
            kApiVersion,
            static_cast<uint32_t>(sizeof(BlueGameHostAPI)));

        if (!hostAPI)
            return Result::NotReady;

        BlueGameHostInfo hostInfo{};
        hostInfo.size = static_cast<uint32_t>(sizeof(hostInfo));

        const Result hostResult = hostAPI->ReadHost(host, &hostInfo);
        if (hostResult != Result::Ok)
            return hostResult;

        try
        {
            auto state = std::make_shared<ServerState>();
            state->host = host;

            auto& registry = GetRegistry();
            std::lock_guard<std::mutex> lock(registry.mutex);

            if (registry.nextHandle == 0)
                return Result::InternalError;

            const BlueServerControl handle = registry.nextHandle;
            registry.servers.emplace(handle, std::move(state));
            ++registry.nextHandle;

            // 只有状态成功加入注册表后，才把句柄交给调用方。
            // Failed allocation leaves the caller's output handle at zero.
            *output = handle;
            return Result::Ok;
        }
        catch (...)
        {
            return Result::AllocationFailed;
        }
    }

    Result __cdecl DestroyServerControl(BlueServerControl handle)
    {
        const Result result = InvokeOnOwnerThread(
            handle,
            [](ServerState&) { return Result::Ok; });

        if (result != Result::Ok)
            return result;

        auto& registry = GetRegistry();
        std::lock_guard<std::mutex> lock(registry.mutex);
        registry.servers.erase(handle);
        return Result::Ok;
    }

    Result __cdecl ReadServerStatus(
        BlueServerControl handle,
        BlueServerControlStatus* output)
    {
        if (!output || output->size != sizeof(*output))
            return Result::InvalidArgument;

        return InvokeOnOwnerThread(handle, [&](ServerState& state)
            {
                BlueServerControlStatus result{};
                result.size = static_cast<uint32_t>(sizeof(result));
                result.phase = state.phase;
                result.classes = state.classCount;
                result.styles = static_cast<uint32_t>(state.styles.size());
                result.requirements = static_cast<uint32_t>(state.requirements.size());
                result.decals = static_cast<uint32_t>(state.decals.size());
                result.saveClearPending = state.saveClearPending ? 1u : 0u;
                result.pendingRequests = static_cast<uint32_t>(state.requests.size());

                *output = result;
                return Result::Ok;
            });
    }

    Result __cdecl SetServerPhase(
        BlueServerControl handle,
        uint32_t phase,
        uint32_t classCount)
    {
        if (phase > kMaximumPhase || classCount > kMaximumClasses)
            return Result::InvalidArgument;

        return InvokeOnOwnerThread(handle, [&](ServerState& state)
            {
                state.phase = phase;
                state.classCount = classCount;
                return Result::Ok;
            });
    }

    // -------------------------------------------------------------------------
    // 换图和结束游戏请求
    // -------------------------------------------------------------------------

    Result __cdecl QueueServerRequest(
        BlueServerControl handle,
        const BlueServerRequest* request)
    {
        if (!request || request->size != sizeof(*request))
            return Result::InvalidArgument;

        return InvokeOnOwnerThread(handle, [&](ServerState& state)
            {
                const BlueServerRequest copy = *request;
                const std::string mapName = ReadStringField(copy.map);

                // landmark 当前不由 Core 解析，但仍必须是有界、终止的字符串。
                // Preserve the payload while validating its fixed-size ABI field.
                ReadStringField(copy.landmark);

                if (copy.kind != BLUE_SERVER_CHANGE_MAP &&
                    copy.kind != BLUE_SERVER_END_GAME)
                {
                    return Result::InvalidArgument;
                }

                if (copy.kind == BLUE_SERVER_CHANGE_MAP && mapName.empty())
                    return Result::InvalidArgument;

                if (!IsValidMapName(mapName))
                    return Result::InvalidArgument;

                if (state.requests.size() >= kMaximumRequests)
                    return Result::NotReady;

                state.requests.push_back(copy);
                return Result::Ok;
            });
    }

    Result __cdecl TakeServerRequest(
        BlueServerControl handle,
        BlueServerRequest* output)
    {
        if (!output || output->size != sizeof(*output))
            return Result::InvalidArgument;

        return InvokeOnOwnerThread(handle, [&](ServerState& state)
            {
                if (state.requests.empty())
                    return Result::NotReady;

                *output = state.requests.front();
                state.requests.pop_front();
                return Result::Ok;
            });
    }

    // -------------------------------------------------------------------------
    // 光照样式
    // -------------------------------------------------------------------------

    Result __cdecl SetLightStyle(
        BlueServerControl handle,
        uint32_t index,
        const char* value)
    {
        return InvokeOnOwnerThread(handle, [&](ServerState& state)
            {
                if (index >= kMaximumStyles)
                    return Result::InvalidArgument;

                std::string pattern = ReadText(value, kMaximumStyleLength, true);

                for (char character : pattern)
                {
                    if (character < 'a' || character > 'z')
                        return Result::InvalidArgument;
                }

                state.styles[index] = std::move(pattern);
                return Result::Ok;
            });
    }

    Result __cdecl ReadLightStyle(
        BlueServerControl handle,
        uint32_t index,
        char* output,
        uint32_t capacity,
        uint32_t* requiredCount)
    {
        if (!requiredCount || (!output && capacity != 0))
            return Result::InvalidArgument;

        return InvokeOnOwnerThread(handle, [&](ServerState& state)
            {
                const auto found = state.styles.find(index);
                if (found == state.styles.end())
                    return Result::NotReady;

                // 长度包含结尾 NUL；容量不足时不写入部分字符串。
                // Count-only queries use nullptr/0 and receive BufferTooSmall.
                *requiredCount = static_cast<uint32_t>(found->second.size() + 1);
                if (capacity < *requiredCount)
                    return Result::BufferTooSmall;

                std::memcpy(output, found->second.c_str(), *requiredCount);
                return Result::Ok;
            });
    }

    // -------------------------------------------------------------------------
    // 资源一致性要求
    // -------------------------------------------------------------------------

    Result __cdecl SetFileRequirement(
        BlueServerControl handle,
        const BlueServerRequirement* requirement)
    {
        if (!requirement || requirement->size != sizeof(*requirement))
            return Result::InvalidArgument;

        return InvokeOnOwnerThread(handle, [&](ServerState& state)
            {
                const BlueServerRequirement copy = *requirement;
                const std::string fileName = ReadStringField(copy.file);

                if (fileName.empty() || copy.kind < 1 || copy.kind > 3)
                    return Result::InvalidArgument;

                for (int axis = 0; axis < 3; ++axis)
                {
                    if (!std::isfinite(copy.mins[axis]) ||
                        !std::isfinite(copy.maxs[axis]) ||
                        copy.mins[axis] > copy.maxs[axis])
                    {
                        return Result::InvalidArgument;
                    }
                }

                // 同一文件、同一种要求覆盖旧记录，不重复占用容量。
                // Different requirement kinds remain independent entries.
                for (BlueServerRequirement& existing : state.requirements)
                {
                    if (existing.kind == copy.kind &&
                        std::strcmp(existing.file, copy.file) == 0)
                    {
                        existing = copy;
                        return Result::Ok;
                    }
                }

                if (state.requirements.size() >= kMaximumRequirements)
                    return Result::NotReady;

                state.requirements.push_back(copy);
                return Result::Ok;
            });
    }

    Result __cdecl ReadFileRequirement(
        BlueServerControl handle,
        uint32_t index,
        BlueServerRequirement* output)
    {
        if (!output || output->size != sizeof(*output))
            return Result::InvalidArgument;

        return InvokeOnOwnerThread(handle, [&](ServerState& state)
            {
                if (index >= state.requirements.size())
                    return Result::NotReady;

                *output = state.requirements[index];
                return Result::Ok;
            });
    }

    // -------------------------------------------------------------------------
    // 静态贴花基线
    // -------------------------------------------------------------------------

    Result __cdecl AddStaticDecal(
        BlueServerControl handle,
        const BlueServerDecal* decal)
    {
        if (!decal || decal->size != sizeof(*decal))
            return Result::InvalidArgument;

        return InvokeOnOwnerThread(handle, [&](ServerState& state)
            {
                if (decal->decal < 0 || decal->entity < 0 || decal->model < 0)
                    return Result::InvalidArgument;

                for (float coordinate : decal->position)
                {
                    if (!std::isfinite(coordinate))
                        return Result::InvalidArgument;
                }

                if (state.decals.size() >= kMaximumDecals)
                    return Result::NotReady;

                state.decals.push_back(*decal);
                return Result::Ok;
            });
    }

    Result __cdecl ReadStaticDecal(
        BlueServerControl handle,
        uint32_t index,
        BlueServerDecal* output)
    {
        if (!output || output->size != sizeof(*output))
            return Result::InvalidArgument;

        return InvokeOnOwnerThread(handle, [&](ServerState& state)
            {
                if (index >= state.decals.size())
                    return Result::NotReady;

                *output = state.decals[index];
                return Result::Ok;
            });
    }

    // -------------------------------------------------------------------------
    // 关卡切换临时存档
    // -------------------------------------------------------------------------

    Result __cdecl ClearTransitionSaves(
        BlueServerControl handle,
        const char* gameRoot,
        uint32_t* deletedCount)
    {
        if (!deletedCount)
            return Result::InvalidArgument;

        *deletedCount = 0;

        return InvokeOnOwnerThread(handle, [&](ServerState& state)
            {
                std::filesystem::path root = ReadUtf8RootPath(gameRoot);
                if (!root.is_absolute())
                    return Result::InvalidArgument;

                std::error_code error;
                root = std::filesystem::canonical(root, error);
                if (error)
                    return Result::NotReady;

                const std::filesystem::path saveDirectory = root / L"save";
                if (!std::filesystem::exists(saveDirectory, error))
                {
                    state.saveClearPending = false;
                    return error ? Result::InternalError : Result::Ok;
                }

                const DWORD directoryAttributes = GetFileAttributesW(
                    saveDirectory.c_str());

                if (directoryAttributes == INVALID_FILE_ATTRIBUTES ||
                    (directoryAttributes & FILE_ATTRIBUTE_REPARSE_POINT) != 0 ||
                    (directoryAttributes & FILE_ATTRIBUTE_DIRECTORY) == 0)
                {
                    return Result::InvalidArgument;
                }

                // 只删除 save 目录直接包含的 .hl1/.hl2/.hl3 临时文件。
                // Never recurse, delete .sav files, or follow reparse-point entries.
                for (const auto& entry : std::filesystem::directory_iterator(saveDirectory))
                {
                    const std::filesystem::path file = entry.path();
                    if (!IsTransitionSaveFile(file))
                        continue;

                    const DWORD attributes = GetFileAttributesW(file.c_str());
                    if (attributes == INVALID_FILE_ATTRIBUTES ||
                        (attributes & FILE_ATTRIBUTE_DIRECTORY) != 0 ||
                        (attributes & FILE_ATTRIBUTE_REPARSE_POINT) != 0)
                    {
                        continue;
                    }

                    if (!DeleteFileW(file.c_str()))
                        return Result::InternalError;

                    ++(*deletedCount);
                }

                state.saveClearPending = false;
                return Result::Ok;
            });
    }

    Result __cdecl SetDeferredSaveClear(
        BlueServerControl handle,
        uint32_t pending)
    {
        if (pending > 1)
            return Result::InvalidArgument;

        return InvokeOnOwnerThread(handle, [&](ServerState& state)
            {
                state.saveClearPending = pending != 0;
                return Result::Ok;
            });
    }

    // -------------------------------------------------------------------------
    // 关卡状态重置和稳定 API 表
    // -------------------------------------------------------------------------

    Result __cdecl ResetServerLevel(BlueServerControl handle)
    {
        return InvokeOnOwnerThread(handle, [](ServerState& state)
            {
                state.styles.clear();
                state.requirements.clear();
                state.decals.clear();
                state.phase = 0;

                // 类数量属于 DLL 生命周期；请求和延迟清理需要跨关卡保留。
                // Preserve classCount, requests and saveClearPending, as before.
                return Result::Ok;
            });
    }

    // 字段顺序必须与 BlueServerControlAPI.h 一致，保持现有 v1 ABI。
    // Private function names can change; the public table layout cannot.
    const BlueServerControlAPI g_serverControlAPI{
        static_cast<uint32_t>(sizeof(BlueServerControlAPI)),
        kApiVersion,
        &CreateServerControl,
        &DestroyServerControl,
        &ReadServerStatus,
        &SetServerPhase,
        &QueueServerRequest,
        &TakeServerRequest,
        &SetLightStyle,
        &ReadLightStyle,
        &SetFileRequirement,
        &ReadFileRequirement,
        &AddStaticDecal,
        &ReadStaticDecal,
        &ClearTransitionSaves,
        &SetDeferredSaveClear,
        &ResetServerLevel
    };
}

BLUE_WORLD_SERVICE_EXPORT const BlueServerControlAPI* __cdecl
BlueEngine_GetServerControlAPI(uint32_t version, uint32_t size)
{
    if (version != g_serverControlAPI.version || size != g_serverControlAPI.size)
        return nullptr;

    return &g_serverControlAPI;
}

void BlueResetServerControls()
{
    // Engine 关闭时，在宿主线程、外部 API 调用结束后清理全部状态。
    // Shutdown must not run concurrently with an in-flight state operation.
    auto& registry = GetRegistry();
    std::lock_guard<std::mutex> lock(registry.mutex);
    registry.servers.clear();
}
