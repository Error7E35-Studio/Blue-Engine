// Copyright (c) 2026 Error7E35 Studio
// See the repository LICENSE.txt for Blue Engine licensing terms.

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#define UNICODE
#define _UNICODE
#include <windows.h>
#include <shellapi.h>
#include <shlobj.h>
#include <shobjidl.h>
#include "BlueUIPlatformAPI.h"
#include <algorithm>
#include <chrono>
#include <cstring>
#include <cwchar>
#include <string>
#include <vector>
#pragma comment(lib, "user32.lib")
#pragma comment(lib, "gdi32.lib")
#pragma comment(lib, "advapi32.lib")
#pragma comment(lib, "shell32.lib")
#pragma comment(lib, "ole32.lib")
namespace
{
using R = BlueUIResult;
const auto epoch = std::chrono::steady_clock::now();
double __cdecl Time()
{
    return std::chrono::duration<double>(std::chrono::steady_clock::now() - epoch).count();
}
R Copy(const std::wstring &value, wchar_t *out, uint32_t capacity, uint32_t *required)
{
    if (!required || (!out && capacity))
        return R::InvalidArgument;
    *required = uint32_t(value.size() + 1);
    if (!out && !capacity)
        return R::Ok;
    if (capacity < *required)
    {
        if (capacity)
            *out = 0;
        return R::InvalidArgument;
    }
    std::copy(value.begin(), value.end(), out);
    out[value.size()] = 0;
    return R::Ok;
}
struct ClipboardLock
{
    bool open = OpenClipboard(nullptr) != FALSE;
    ~ClipboardLock()
    {
        if (open)
            CloseClipboard();
    }
};
R __cdecl ReadText(BlueUIPlatformText kind, wchar_t *out, uint32_t capacity, uint32_t *required)
{
    try
    {
        std::wstring result;
        switch (kind)
        {
        case BlueUIPlatformText::ProcessArguments:
            result = GetCommandLineW();
            break;
        case BlueUIPlatformText::Clipboard: {
            ClipboardLock lock;
            if (!lock.open)
                return R::Busy;
            const auto handle = GetClipboardData(CF_UNICODETEXT);
            if (handle)
            {
                const auto *text = static_cast<const wchar_t *>(GlobalLock(handle));
                if (!text)
                    return R::Failed;
                const auto limit = GlobalSize(handle) / sizeof(wchar_t);
                const auto length = wcsnlen(text, limit);
                result.assign(text, length);
                GlobalUnlock(handle);
            }
            break;
        }
        case BlueUIPlatformText::Desktop: {
            PWSTR path = nullptr;
            const auto status = SHGetKnownFolderPath(FOLDERID_Desktop, 0, nullptr, &path);
            if (FAILED(status))
                return R::Failed;
            try
            {
                result = path;
            }
            catch (...)
            {
                CoTaskMemFree(path);
                throw;
            }
            CoTaskMemFree(path);
            break;
        }
        case BlueUIPlatformText::Drives: {
            const auto n = GetLogicalDriveStringsW(0, nullptr);
            if (!n)
                return R::Failed;
            std::vector<wchar_t> drives(n + 1);
            if (!GetLogicalDriveStringsW(n, drives.data()))
                return R::Failed;
            result.assign(drives.data(), n);
            break;
        }
        default:
            return R::InvalidArgument;
        }
        return Copy(result, out, capacity, required);
    }
    catch (...)
    {
        return R::Failed;
    }
}
R __cdecl Clipboard(const wchar_t *text, uint32_t length)
{
    if (!text && length)
        return R::InvalidArgument;
    if (length > 1048576)
        return R::InvalidArgument;
    auto memory = GlobalAlloc(GMEM_MOVEABLE, (size_t(length) + 1) * sizeof(wchar_t));
    if (!memory)
        return R::Failed;
    auto *target = static_cast<wchar_t *>(GlobalLock(memory));
    if (!target)
    {
        GlobalFree(memory);
        return R::Failed;
    }
    if (length)
        std::copy_n(text, length, target);
    target[length] = 0;
    GlobalUnlock(memory);
    ClipboardLock lock;
    if (!lock.open)
    {
        GlobalFree(memory);
        return R::Busy;
    }
    if (!EmptyClipboard() || !SetClipboardData(CF_UNICODETEXT, memory))
    {
        GlobalFree(memory);
        return R::Failed;
    }
    return R::Ok;
}
// 最后一个反斜线后是值名；根键必须明确指定，避免隐式写入其他配置树。
// The last path component is the value name; the registry hive must be explicit.
struct RegistryPath
{
    HKEY hive = nullptr;
    std::wstring key, value;
};
bool Split(const wchar_t *path, RegistryPath &out, bool tree = false)
{
    if (!path)
        return false;
    std::wstring p(path);
    std::replace(p.begin(), p.end(), L'/', L'\\');
    const auto slash = p.find(L'\\');
    if (slash == p.npos)
        return false;
    const auto root = p.substr(0, slash);
    if (!_wcsicmp(root.c_str(), L"HKEY_CURRENT_USER") || !_wcsicmp(root.c_str(), L"HKCU"))
        out.hive = HKEY_CURRENT_USER;
    else if (!_wcsicmp(root.c_str(), L"HKEY_LOCAL_MACHINE") || !_wcsicmp(root.c_str(), L"HKLM"))
        out.hive = HKEY_LOCAL_MACHINE;
    else
        return false;
    const auto last = tree ? p.size() : p.find_last_of(L'\\');
    if (last <= slash)
        return false;
    out.key = p.substr(slash + 1, last - slash - 1);
    if (!tree)
        out.value = p.substr(last + 1);
    return !out.key.empty();
}
R __cdecl RegistryText(const wchar_t *path, wchar_t *out, uint32_t capacity, uint32_t *required)
{
    try
    {
        RegistryPath p;
        if (!Split(path, p) || !required)
            return R::InvalidArgument;
        DWORD bytes = 0;
        auto status =
            RegGetValueW(p.hive, p.key.c_str(), p.value.c_str(), RRF_RT_REG_SZ, nullptr, nullptr, &bytes);
        if (status != ERROR_SUCCESS)
            return R::Failed;
        std::vector<wchar_t> value(bytes / sizeof(wchar_t) + 1);
        status = RegGetValueW(p.hive, p.key.c_str(), p.value.c_str(), RRF_RT_REG_SZ, nullptr, value.data(),
                              &bytes);
        return status == ERROR_SUCCESS ? Copy(std::wstring(value.data()), out, capacity, required)
                                       : R::Failed;
    }
    catch (...)
    {
        return R::Failed;
    }
}
R WriteRegistry(const wchar_t *path, DWORD type, const void *value, DWORD bytes)
{
    RegistryPath p;
    if (!Split(path, p))
        return R::InvalidArgument;
    HKEY key = nullptr;
    if (RegCreateKeyExW(p.hive, p.key.c_str(), 0, nullptr, 0, KEY_SET_VALUE, nullptr, &key, nullptr) !=
        ERROR_SUCCESS)
        return R::Failed;
    const auto status =
        RegSetValueExW(key, p.value.c_str(), 0, type, static_cast<const BYTE *>(value), bytes);
    RegCloseKey(key);
    return status == ERROR_SUCCESS ? R::Ok : R::Failed;
}
R __cdecl SetRegistryText(const wchar_t *path, const wchar_t *value)
{
    try
    {
        return value ? WriteRegistry(path, REG_SZ, value, DWORD((wcslen(value) + 1) * sizeof(wchar_t)))
                     : R::InvalidArgument;
    }
    catch (...)
    {
        return R::Failed;
    }
}
R __cdecl RegistryNumber(const wchar_t *path, int32_t *value)
{
    try
    {
        RegistryPath p;
        if (!Split(path, p) || !value)
            return R::InvalidArgument;
        DWORD bytes = sizeof(*value);
        return RegGetValueW(p.hive, p.key.c_str(), p.value.c_str(), RRF_RT_REG_DWORD, nullptr, value,
                            &bytes) == ERROR_SUCCESS
                   ? R::Ok
                   : R::Failed;
    }
    catch (...)
    {
        return R::Failed;
    }
}
R __cdecl SetRegistryNumber(const wchar_t *path, int32_t value)
{
    try
    {
        return WriteRegistry(path, REG_DWORD, &value, sizeof(value));
    }
    catch (...)
    {
        return R::Failed;
    }
}
R __cdecl DeleteRegistryTree(const wchar_t *path)
{
    try
    {
        RegistryPath p;
        if (!Split(path, p, true))
            return R::InvalidArgument;
        return RegDeleteTreeW(p.hive, p.key.c_str()) == ERROR_SUCCESS ? R::Ok : R::Failed;
    }
    catch (...)
    {
        return R::Failed;
    }
}
double __cdecl IdleSeconds()
{
    LASTINPUTINFO info{sizeof(info)};
    return GetLastInputInfo(&info) ? double(DWORD(GetTickCount() - info.dwTime)) / 1000.0 : 0.0;
}
R __cdecl Date(BlueUIDate *out)
{
    if (!out)
        return R::InvalidArgument;
    SYSTEMTIME t{};
    GetLocalTime(&t);
    *out = {t.wYear, t.wMonth, t.wDayOfWeek, t.wDay, t.wHour, t.wMinute, t.wSecond};
    return R::Ok;
}
R __cdecl FreeSpace(const wchar_t *path, double *out)
{
    if (!path || !out)
        return R::InvalidArgument;
    ULARGE_INTEGER free{};
    if (!GetDiskFreeSpaceExW(path, &free, nullptr, nullptr))
        return R::Failed;
    *out = double(free.QuadPart);
    return R::Ok;
}
R __cdecl Execute(const wchar_t *verb, const wchar_t *file, const wchar_t *args)
{
    if (!verb || !file)
        return R::InvalidArgument;
    return reinterpret_cast<INT_PTR>(ShellExecuteW(nullptr, verb, file, args, nullptr, SW_SHOWNORMAL)) > 32
               ? R::Ok
               : R::Failed;
}
R __cdecl Cursor(void *window, int32_t *x, int32_t *y, uint32_t write)
{
    if (!x || !y || write > 1)
        return R::InvalidArgument;
    POINT p{*x, *y};
    const auto hwnd = static_cast<HWND>(window);
    if (write)
    {
        if (hwnd && !ClientToScreen(hwnd, &p))
            return R::Failed;
        return SetCursorPos(p.x, p.y) ? R::Ok : R::Failed;
    }
    if (!GetCursorPos(&p) || (hwnd && !ScreenToClient(hwnd, &p)))
        return R::Failed;
    *x = p.x;
    *y = p.y;
    return R::Ok;
}
R __cdecl CursorShape(uint32_t shape, uint32_t forceVisible)
{
    if (shape > 13 || forceVisible > 1)
        return R::InvalidArgument;
    const LPCWSTR shapes[]{nullptr,     IDC_ARROW,   IDC_IBEAM,  IDC_WAIT,       IDC_CROSS,
                           IDC_HAND,    IDC_SIZENS,  IDC_SIZEWE, IDC_SIZENWSE,   IDC_SIZENESW,
                           IDC_UPARROW, IDC_SIZEALL, IDC_NO,     IDC_APPSTARTING};
    const auto cursor = (shape || forceVisible) ? LoadCursorW(nullptr, shapes[shape ? shape : 1]) : nullptr;
    if ((shape || forceVisible) && !cursor)
        return R::Failed;
    SetCursor(cursor);
    return R::Ok;
}
R __cdecl Capture(void *window)
{
    if (window)
    {
        SetCapture(static_cast<HWND>(window));
        return GetCapture() == window ? R::Ok : R::Failed;
    }
    return ReleaseCapture() || !GetCapture() ? R::Ok : R::Failed;
}
struct COMScope
{
    HRESULT status = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    ~COMScope()
    {
        if (SUCCEEDED(status))
            CoUninitialize();
    }
};
R __cdecl Shortcut(const wchar_t *file, const wchar_t *target, const wchar_t *args, const wchar_t *work,
                   const wchar_t *icon)
{
    if (!file || !target)
        return R::InvalidArgument;
    COMScope apartment;
    IShellLinkW *link = nullptr;
    auto h = CoCreateInstance(__uuidof(ShellLink), nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&link));
    if (FAILED(h))
        return R::Failed;
    h = link->SetPath(target);
    if (SUCCEEDED(h) && args)
        h = link->SetArguments(args);
    if (SUCCEEDED(h) && work)
        h = link->SetWorkingDirectory(work);
    if (SUCCEEDED(h) && icon)
        h = link->SetIconLocation(icon, 0);
    IPersistFile *persist = nullptr;
    if (SUCCEEDED(h))
        h = link->QueryInterface(IID_PPV_ARGS(&persist));
    if (SUCCEEDED(h))
        h = persist->Save(file, TRUE);
    if (persist)
        persist->Release();
    link->Release();
    return SUCCEEDED(h) ? R::Ok : R::Failed;
}
R __cdecl ReadShortcut(const wchar_t *file, wchar_t *target, wchar_t *args, uint32_t capacity)
{
    if (!file || !target || !args || !capacity || capacity > INT_MAX)
        return R::InvalidArgument;
    *target = *args = 0;
    COMScope apartment;
    IShellLinkW *link = nullptr;
    auto h = CoCreateInstance(__uuidof(ShellLink), nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&link));
    if (FAILED(h))
        return R::Failed;
    IPersistFile *persist = nullptr;
    h = link->QueryInterface(IID_PPV_ARGS(&persist));
    if (SUCCEEDED(h))
        h = persist->Load(file, STGM_READ);
    if (SUCCEEDED(h))
        h = link->GetPath(target, int(capacity), nullptr, SLGP_RAWPATH);
    if (SUCCEEDED(h))
        h = link->GetArguments(args, int(capacity));
    if (persist)
        persist->Release();
    link->Release();
    return SUCCEEDED(h) ? R::Ok : R::Failed;
}
R __cdecl ClipboardImage(void *window, int32_t x, int32_t y, int32_t right, int32_t bottom)
{
    if (!window || right <= x || bottom <= y || right - x > 16384 || bottom - y > 16384)
        return R::InvalidArgument;
    auto hwnd = static_cast<HWND>(window);
    HDC source = GetDC(hwnd);
    if (!source)
        return R::Failed;
    HDC destination = CreateCompatibleDC(source);
    HBITMAP image = CreateCompatibleBitmap(source, right - x, bottom - y);
    HGDIOBJ old = destination && image ? SelectObject(destination, image) : nullptr;
    const bool copied = old && BitBlt(destination, 0, 0, right - x, bottom - y, source, x, y, SRCCOPY);
    if (old)
        SelectObject(destination, old);
    if (destination)
        DeleteDC(destination);
    ReleaseDC(hwnd, source);
    ClipboardLock lock;
    const bool transferred = copied && lock.open && EmptyClipboard() && SetClipboardData(CF_BITMAP, image);
    if (!transferred && image)
        DeleteObject(image);
    return transferred ? R::Ok : R::Failed;
}
R __cdecl Activate(void *window)
{
    auto hwnd = static_cast<HWND>(window);
    if (!IsWindow(hwnd))
        return R::InvalidArgument;
    return SetForegroundWindow(hwnd) ? R::Ok : R::Failed;
}
R __cdecl Attention(void *window, uint32_t enable)
{
    auto hwnd = static_cast<HWND>(window);
    if (!IsWindow(hwnd) || enable > 1)
        return R::InvalidArgument;
    FLASHWINFO info{sizeof(info), hwnd, DWORD(enable ? FLASHW_TRAY | FLASHW_TIMERNOFG : FLASHW_STOP), 0, 0};
    FlashWindowEx(&info);
    return R::Ok;
}
const BlueUIPlatformAPI api{1,
                            sizeof(api),
                            Time,
                            ReadText,
                            Clipboard,
                            RegistryText,
                            SetRegistryText,
                            RegistryNumber,
                            SetRegistryNumber,
                            DeleteRegistryTree,
                            IdleSeconds,
                            Date,
                            FreeSpace,
                            Execute,
                            Cursor,
                            CursorShape,
                            Capture,
                            Shortcut,
                            ReadShortcut,
                            ClipboardImage,
                            Activate,
                            Attention};
} // namespace
extern "C" __declspec(dllexport)
const BlueUIPlatformAPI *__cdecl BlueVGUI_GetPlatformAPI(uint32_t version, uint32_t size)
{
    return version == 1 && size == sizeof(api) ? &api : nullptr;
}
