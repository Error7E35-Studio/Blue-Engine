// Copyright (c) 2026 Error7E35 Studio
// See the repository LICENSE.txt for Blue Engine licensing terms.

#pragma once

#include <windows.h>

// Win7 without KB2533623 does not export the modern DLL-directory APIs. Resolve
// them dynamically and fall back to a temporary SetDllDirectory scope while
// still loading an exact absolute module path.
// 未安装 KB2533623 的 Win7 不导出新式 DLL 目录 API。运行时探测，
// 旧系统使用临时 SetDllDirectory 作为回退，模块本身仍按绝对路径加载。
class BlueDllSearchPath
{
public:
    BlueDllSearchPath() = default;
    BlueDllSearchPath(const BlueDllSearchPath&) = delete;
    BlueDllSearchPath& operator=(const BlueDllSearchPath&) = delete;

    ~BlueDllSearchPath()
    {
        if (m_cookie && m_removeDirectory)
            m_removeDirectory(m_cookie);
        else if (m_legacyActive)
            SetDllDirectoryW(L"");
    }

    bool Initialize(const wchar_t* directory)
    {
        if (!directory || !directory[0])
            return false;

        HMODULE kernel32 = GetModuleHandleW(L"kernel32.dll");
        if (kernel32)
        {
            const auto setDefault = reinterpret_cast<SetDefaultDirectoriesFn>(
                GetProcAddress(kernel32, "SetDefaultDllDirectories"));
            const auto addDirectory = reinterpret_cast<AddDirectoryFn>(
                GetProcAddress(kernel32, "AddDllDirectory"));
            m_removeDirectory = reinterpret_cast<RemoveDirectoryFn>(
                GetProcAddress(kernel32, "RemoveDllDirectory"));
            if (setDefault && addDirectory && m_removeDirectory &&
                setDefault(LOAD_LIBRARY_SEARCH_DEFAULT_DIRS |
                    LOAD_LIBRARY_SEARCH_USER_DIRS))
            {
                m_cookie = addDirectory(directory);
                if (m_cookie)
                {
                    m_modern = true;
                    return true;
                }
            }
        }

        m_removeDirectory = nullptr;
        m_cookie = nullptr;
        m_legacyActive = SetDllDirectoryW(directory) != FALSE;
        return m_legacyActive;
    }

    HMODULE Load(const wchar_t* absolutePath) const
    {
        if (!absolutePath || !absolutePath[0])
            return nullptr;
        if (m_modern)
        {
            return LoadLibraryExW(absolutePath, nullptr,
                LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR |
                LOAD_LIBRARY_SEARCH_DEFAULT_DIRS |
                LOAD_LIBRARY_SEARCH_USER_DIRS);
        }
        return LoadLibraryExW(absolutePath, nullptr, LOAD_WITH_ALTERED_SEARCH_PATH);
    }

private:
    using SetDefaultDirectoriesFn = BOOL(WINAPI*)(DWORD);
    using AddDirectoryFn = DLL_DIRECTORY_COOKIE(WINAPI*)(PCWSTR);
    using RemoveDirectoryFn = BOOL(WINAPI*)(DLL_DIRECTORY_COOKIE);

    DLL_DIRECTORY_COOKIE m_cookie = nullptr;
    RemoveDirectoryFn m_removeDirectory = nullptr;
    bool m_modern = false;
    bool m_legacyActive = false;
};

