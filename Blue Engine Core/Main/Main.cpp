// Copyright (c) 2026 Error7E35 Studio
// See the repository LICENSE.txt for Blue Engine licensing terms.

// Blue Engine executable entry point / Blue Engine EXE 入口
//
// This process entry point owns no engine systems. It resolves bin/launcher.dll
// relative to the executable, forwards the original Unicode argument vector to the
// exported LauncherMain function, and returns its exit code.
// 此入口不拥有引擎系统；它只加载 EXE 所在目录下 bin\launcher.dll，
// 转交 Unicode 命令行并返回 LauncherMain 的退出码。
//
// Load Blue tier0 before launcher: launcher's Bridge import allocates memory
// during CRT initialization, before LauncherMain or Engine initialization can run.
// 先加载 Blue tier0：Launcher 导入的 Bridge 在 CRT 初始化期间就会分配内存，
// 此时 LauncherMain 和 Engine 的初始化代码还没有机会执行。

#include <windows.h>
#include <shellapi.h>
#include <cstdio>
#include <io.h>
#include <share.h>
#pragma comment(lib,"shell32.lib")

#include <filesystem>
#include <iostream>
#include <string>
#include <vector>

namespace
{
    using LauncherMainFn = int(__cdecl*)(int, wchar_t**);

    // Keep dependencies loaded until launcher and its Bridge import have unloaded.
    // RAII 以逆序释放模块，确保 Launcher/Bridge 析构时 tier0 仍然有效。
    class Module final
    {
    public:
        explicit Module(HMODULE handle) noexcept : m_handle(handle) {}
        ~Module()
        {
            if (m_handle)
                FreeLibrary(m_handle);
        }

        Module(const Module&) = delete;
        Module& operator=(const Module&) = delete;

        HMODULE Get() const noexcept { return m_handle; }

    private:
        HMODULE m_handle;
    };

    std::filesystem::path GetExecutableDirectory()
    {
        std::vector<wchar_t> path(32768);
        const DWORD length = GetModuleFileNameW(
            nullptr, path.data(), static_cast<DWORD>(path.size()));
        if (length == 0 || length >= path.size())
            return L".";
        return std::filesystem::path(path.data()).parent_path();
    }

    std::wstring GetErrorText(DWORD error)
    {
        wchar_t* buffer = nullptr;
        const DWORD size = FormatMessageW(
            FORMAT_MESSAGE_ALLOCATE_BUFFER | FORMAT_MESSAGE_FROM_SYSTEM |
            FORMAT_MESSAGE_IGNORE_INSERTS,
            nullptr, error, MAKELANGID(LANG_NEUTRAL, SUBLANG_DEFAULT),
            reinterpret_cast<LPWSTR>(&buffer), 0, nullptr);
        const std::wstring text = size && buffer ? buffer : L"Unknown error";
        if (buffer)
            LocalFree(buffer);
        return L"Windows error " + std::to_wstring(error) + L": " + text;
    }

    int Fail(const std::wstring& message)
    {
        std::wcerr << L"[Bootstrap] " << message << L'\n';
        MessageBoxW(nullptr, message.c_str(), L"Blue Engine startup error",
            MB_ICONERROR | MB_OK);
        return -1;
    }
}

static int RunLauncher(int argc, wchar_t* argv[])
{
    std::cout << "[Bootstrap] Blue Engine\n" << std::flush;

    const std::filesystem::path directory = GetExecutableDirectory();
    // Resolve from the actual executable location, never the current working
    // directory or a machine-specific absolute development path.
    // 所有路径都从 EXE 位置解析，不依赖当前工作目录或开发机绝对路径。
    const std::filesystem::path binDirectory = directory / L"bin";
    const std::filesystem::path tier0Path = binDirectory / L"tier0.dll";
    const std::filesystem::path launcherPath = binDirectory / L"launcher.dll";

    // Load the native memory provider before Bridge's global constructors.
    // This loads tier0's DLL; Engine still owns Blue::Tier0::Initialize/Shutdown.
    // 在 Bridge 全局对象构造前加载原生内存服务所在模块。
    // 此处只加载 DLL；Blue::Tier0 的运行时初始化与关闭仍由 Engine 负责。
    const Module tier0(LoadLibraryExW(
        tier0Path.c_str(), nullptr, LOAD_WITH_ALTERED_SEARCH_PATH));
    if (!tier0.Get())
    {
        const DWORD error = GetLastError();
        return Fail(L"Could not load:\n" + tier0Path.wstring() +
            L"\n\n" + GetErrorText(error));
    }

    // Reject an unrelated or outdated tier0 before loading Bridge.
    // 在加载 Bridge 前拒绝错误版本的 tier0，避免分配器绑定失败被误报为内存不足。
    if (!GetProcAddress(tier0.Get(), "BlueTier0_GetAPI") ||
        !GetProcAddress(tier0.Get(), "BlueMemory_GetAPI"))
    {
        return Fail(L"Blue tier0.dll is missing BlueTier0_GetAPI or BlueMemory_GetAPI.\n"
            L"Deploy the matching Blue Engine tier0.dll:\n" + tier0Path.wstring());
    }
    std::cout << "[Bootstrap] Blue tier0 loaded before launcher/Bridge\n" << std::flush;

    const Module launcher(LoadLibraryExW(
        launcherPath.c_str(), nullptr, LOAD_WITH_ALTERED_SEARCH_PATH));
    if (!launcher.Get())
    {
        const DWORD error = GetLastError();
        return Fail(L"Could not load:\n" + launcherPath.wstring() +
            L"\n\n" + GetErrorText(error));
    }

    const auto launcherMain = reinterpret_cast<LauncherMainFn>(
        GetProcAddress(launcher.Get(), "LauncherMain"));
    if (!launcherMain)
    {
        const DWORD error = GetLastError();
        return Fail(L"launcher.dll does not export LauncherMain.\n\n" +
            GetErrorText(error));
    }

    std::cout << "[Bootstrap] transferring control to bin/launcher.dll\n" << std::flush;
    return launcherMain(argc, argv);
}

int WINAPI wWinMain(HINSTANCE,HINSTANCE,PWSTR,int)
{
    // GUI 子系统不创建控制台；将 CRT/模块输出定向到可定位的文件。
    // GUI startup creates no command window; redirect CRT/module output to a known log file.
    const auto directory=GetExecutableDirectory();
    std::error_code error;
    std::filesystem::create_directories(directory/L"logs",error);
    FILE* log = _wfsopen((directory / L"logs/bootstrap.log").c_str(), L"a", _SH_DENYNO);
    if (log)
    {
        // GUI 进程的 CRT 标准流起初可能没有描述符，先绑定 NUL 再复制日志句柄。
        // GUI CRT streams may start without descriptors; bind NUL before duplicating the log handle.
        // 允许外部读取运行中的日志，不使用独占文件锁。
        // Allow live log readers instead of taking an exclusive file lock.
        FILE* stream = nullptr;
        if (!freopen_s(&stream, "NUL", "w", stdout))
            _dup2(_fileno(log), _fileno(stdout));
        if (!freopen_s(&stream, "NUL", "w", stderr))
            _dup2(_fileno(log), _fileno(stderr));
        setvbuf(stdout, nullptr, _IONBF, 0);
        setvbuf(stderr, nullptr, _IONBF, 0);
        SetStdHandle(STD_OUTPUT_HANDLE, reinterpret_cast<HANDLE>(_get_osfhandle(_fileno(stdout))));
        SetStdHandle(STD_ERROR_HANDLE, reinterpret_cast<HANDLE>(_get_osfhandle(_fileno(stderr))));
        fclose(log);
    }
    int argc=0;
    auto** argv=CommandLineToArgvW(GetCommandLineW(),&argc);
    if(!argv)return Fail(L"Cannot parse the Unicode command line.");
    const auto result=RunLauncher(argc,argv);
    LocalFree(argv);
    return result;
}
