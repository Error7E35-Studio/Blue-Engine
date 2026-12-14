// Copyright (c) 2026 Error7E35 Studio (Blue Engine contributions).
// See the repository LICENSE.txt for Blue Engine licensing terms.

// Source VCR 的普通运行适配：真实系统调用，不生成录像或回放数据。
// Live VCR-disabled hooks: real OS calls without fabricated recording/playback.
#ifdef UNICODE
#undef UNICODE
#endif
#ifdef _UNICODE
#undef _UNICODE
#endif
#define COMPILER_MSVC 1
#define COMPILER_MSVC64 1
#define PLATFORM_64BITS 1
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <winsock2.h>
#include <windows.h>
#include "BridgeExport.h"
#include "BlueTier0Binding.h"
#include "BlueUtilityAPI.h"
#include "BlueWindowsLiveAPI.h"
#include <ctime>
#include <limits>
#include <type_traits>


#pragma push_macro("TIER0_DLL_EXPORT")
#define TIER0_DLL_EXPORT
#include "tier0/platform.h"
#pragma pop_macro("TIER0_DLL_EXPORT")
#undef PLATFORM_CLASS
#define PLATFORM_CLASS
#include "tier0/vcrmode.h"
static_assert(std::is_same_v<tchar, char>, "Source VCR requires the narrow-character ABI.");

namespace
{
const BlueUtilityAPI& Utility()
{
    static const BlueUtilityAPI* api = []()
    {
        HMODULE module = nullptr;
        if (!GetModuleHandleExW(0, L"tier0.dll", &module))
            BlueTier0Binding::Fail("VCR: Blue tier0.dll must be loaded first.");
        const auto query = reinterpret_cast<BlueUtilityGetAPIFn>(GetProcAddress(module, "BlueUtility_GetAPI"));
        const auto* value = query ? query(1, sizeof(BlueUtilityAPI)) : nullptr;
        if (!value || value->version != 1 || value->size != sizeof(*value) || !value->LocalTime)
            BlueTier0Binding::Fail("VCR: incompatible Blue utility API.");
        // Keep the native API provider alive through DLL static destruction.
        // 保留提供者引用，覆盖 SDK 模块静态析构期间的调用。
        return value;
    }();
    return *api;
}

// 只绑定自有函数表；注册表、套接字、线程等实现位于原生 tier0。
// Bind our own table; registry/socket/thread implementations live in native tier0.
const BlueWindowsLiveAPI& Native()
{
    static const BlueWindowsLiveAPI* api = []()
    {
        HMODULE module = nullptr;
        if (!GetModuleHandleExW(0, L"tier0.dll", &module))
            BlueTier0Binding::Fail("VCR: native tier0.dll is not loaded.");
        const auto query = reinterpret_cast<BlueWindowsLiveGetAPIFn>(
            GetProcAddress(module, "BlueWindowsLive_GetAPI"));
        const auto* value = query ? query(1, sizeof(BlueWindowsLiveAPI)) : nullptr;
        if (!value || value->version != 1 || value->size != sizeof(*value))
            BlueTier0Binding::Fail("VCR: deploy tier0 with BlueWindowsLive_GetAPI.");
        return value;
    }();
    return *api;
}

void LiveLocalTime(tm* output)
{
    if (!output) BlueTier0Binding::Fail("VCR: null local-time output.");
    BlueCalendar value{};
    if (!Utility().LocalTime(int64_t(Native().UnixSeconds()), &value))
        BlueTier0Binding::Fail("VCR: native local-time conversion failed.");
    *output = {};
    output->tm_sec = value.second;
    output->tm_min = value.minute;
    output->tm_hour = value.hour;
    output->tm_mday = value.day;
    output->tm_mon = value.month;
    output->tm_year = value.year;
    output->tm_wday = value.weekDay;
    output->tm_yday = value.yearDay;
    output->tm_isdst = value.daylight;
}
VCR_t MakeTable()
{
    VCR_t table{};
    table.Start = +[](const tchar*, bool, IVCRHelpers*) -> int
    {
        BlueTier0Binding::Get().WriteText(BlueTier0LogLevel::Warning, "VCR",
            "Recording/playback is unavailable; remaining in Disabled mode.");
        return 0;
    };
    table.GetMode = +[]() { return VCR_Disabled; };
    table.GetVCRTraceInterface = +[]() -> IVCRTrace* { return nullptr; };
    // Disabled mode owns no recording state or playback events to consume.
    // 关闭录像时没有录制状态、同步令牌或回放消息，不更改调用方的实时数据。
    table.End = +[]() {};
    table.SetEnabled = +[](int) {};
    table.SyncToken = +[](const tchar*) {};
    table.Hook_Sys_FloatTime = +[](double time) { return time; };
    table.Hook_RecordGameMsg = +[](const InputEvent_t&) {};
    table.Hook_RecordEndGameMsg = +[]() {};
    table.Hook_PlaybackGameMsg = +[](InputEvent_t*) { return false; };
    table.Hook_Cmd_Exec = +[](tchar**) {}; // The caller already loaded the live command text.
    table.GenericRecord = +[](const tchar*, const void*, int) {};
    table.GenericPlayback = +[](const tchar*, void*, int, bool) { return 0; };
    table.GenericValue = +[](const tchar*, void*, int) {};
    table.GenericValueVerify = +[](const tchar*, const void*, int) {};
    table.GenericString = +[](const char*, const char*) {};
    table.GetPercentCompleted = +[]() { return 0.0; };

    // All live hooks preserve the actual Win32/Winsock results and last errors.
    // 普通调用完整转发真实 Win32/Winsock 返回值，不返回假的成功状态。
    table.Hook_PeekMessage = +[](tagMSG* msg, void* window, unsigned first, unsigned last, unsigned remove) -> int
    { return Native().Peek(msg, static_cast<HWND>(window), first, last, remove); };
    table.Hook_recvfrom = +[](int socket, char* data, int bytes, int flags, sockaddr* from, int* length) -> int
    { return Native().SocketReceiveFrom(SOCKET(socket), data, bytes, flags, from, length); };
    table.Hook_recv = +[](int socket, char* data, int bytes, int flags) -> int
    { return Native().SocketReceive(SOCKET(socket), data, bytes, flags); };
    table.Hook_send = +[](int socket, const char* data, int bytes, int flags) -> int
    { return Native().SocketSend(SOCKET(socket), data, bytes, flags); };
    table.Hook_GetCursorPos = +[](tagPOINT* point)
    {
        if (!point || !Native().CursorPosition(point)) BlueTier0Binding::Fail("VCR: GetCursorPos failed.");
    };
    table.Hook_ScreenToClient = +[](void* window, tagPOINT* point)
    {
        if (!point || !Native().ClientPosition(static_cast<HWND>(window), point))
            BlueTier0Binding::Fail("VCR: ScreenToClient failed.");
    };
    table.Hook_GetCommandLine = +[]() -> tchar* { return Native().CommandLine(); };
    table.Hook_RegOpenKeyEx = +[](void* key, const tchar* name, unsigned long options,
                                unsigned long access, void* output) -> long
    { return Native().RegistryOpen(static_cast<HKEY>(key), name, options, access, static_cast<PHKEY>(output)); };
    table.Hook_RegSetValueEx = +[](void* key, const tchar* name, unsigned long reserved,
                                  unsigned long type, const uint8* bytes, unsigned long count) -> long
    { return Native().RegistrySet(static_cast<HKEY>(key), name, reserved, type, bytes, count); };
    table.Hook_RegQueryValueEx = +[](void* key, const tchar* name, unsigned long* reserved,
                                    unsigned long* type, uint8* bytes, unsigned long* count) -> long
    { return Native().RegistryQuery(static_cast<HKEY>(key), name, reserved, type, bytes, count); };
    table.Hook_RegCreateKeyEx = +[](void* key, const tchar* name, unsigned long reserved,
                                   tchar* className, unsigned long options, unsigned long access,
                                   void* security, void* output, unsigned long* disposition) -> long
    {
        return Native().RegistryCreate(static_cast<HKEY>(key), name, reserved, className, options, access,
                               static_cast<LPSECURITY_ATTRIBUTES>(security), static_cast<PHKEY>(output), disposition);
    };
    table.Hook_RegCloseKey = +[](void* key) { Native().RegistryClose(static_cast<HKEY>(key)); };
    table.Hook_GetNumberOfConsoleInputEvents = +[](void* input, unsigned long* count) -> int
    { return Native().ConsoleCount(static_cast<HANDLE>(input), count); };
    table.Hook_ReadConsoleInput = +[](void* input, void* records, int capacity, unsigned long* count) -> int
    { return Native().ConsoleRead(static_cast<HANDLE>(input), static_cast<PINPUT_RECORD>(records), DWORD(capacity), count); };
    table.Hook_LocalTime = LiveLocalTime;
    table.Hook_GetKeyState = +[](int key) -> short { return Native().KeyState(key); };
    table.Hook_CreateThread = +[](void* security, unsigned long stack, void* entry, void* argument,
                                  unsigned long flags, VCRThreadId_t* output) -> void*
    {
        DWORD id = 0;
        HANDLE thread = Native().ThreadCreate(static_cast<LPSECURITY_ATTRIBUTES>(security), stack,
            reinterpret_cast<LPTHREAD_START_ROUTINE>(entry), argument, flags, &id);
        if (output) *output = thread ? VCRThreadId_t(id) : 0;
        return thread;
    };
    table.Hook_WaitForSingleObject = +[](void* object, unsigned long milliseconds) -> unsigned long
    { return Native().WaitOne(static_cast<HANDLE>(object), milliseconds); };
    table.Hook_EnterCriticalSection = +[](void* object)
    { Native().EnterSection(static_cast<LPCRITICAL_SECTION>(object)); };
    table.Hook_Time = +[](long* output)
    {
        const auto now = Native().UnixSeconds();
        if (output) *output = now > (std::numeric_limits<long>::max)() ? -1L : long(now);
    };
    table.Hook_WaitForMultipleObjects = +[](uint32 count, const void** objects, int all, uint32 milliseconds) -> unsigned long
    {
        if (!objects || !count || count > MAXIMUM_WAIT_OBJECTS)
        {
            Native().SetError(ERROR_INVALID_PARAMETER);
            return WAIT_FAILED;
        }
        HANDLE handles[MAXIMUM_WAIT_OBJECTS]{};
        for (uint32 index = 0; index < count; ++index)
            handles[index] = const_cast<void*>(objects[index]);
        return Native().WaitMany(count, handles, all, milliseconds);
    };
    return table;
}
VCR_t table = MakeTable();
}
extern "C" BLUE_BRIDGE_API VCR_t* g_pVCR = &table;
