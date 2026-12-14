// Copyright (c) 2026 Error7E35 Studio (Blue Engine contributions).
// See the repository LICENSE.txt for Blue Engine licensing terms.

// SDK 动画与 Engine 共享单调时钟，不使用 UI DLL 自己的加载时刻。
// SDK animations share the Engine monotonic clock, independent of UI DLL load time.
// Source 的可变 KeyValues 留在兼容层；所有实际 OS 调用交给独立 Blue API。
// Mutable Source KeyValues stay in the adapter; independent Blue APIs perform OS operations.
namespace UIPlatform
{
std::wstring Text(BlueUIPlatformText field)
{
    uint32_t size = 0;
    if (UI().platform->ReadText(field, nullptr, 0, &size) != BlueUIResult::Ok)
        return {};
    std::wstring output(size, 0);
    if (size && UI().platform->ReadText(field, output.data(), size, &size) != BlueUIResult::Ok)
        return {};
    if (!output.empty())
        output.pop_back();
    return output;
}
template <class C> int ClipCopy(const std::basic_string<C> &value, int offset, C *out, int capacity)
{
    if (!out || capacity <= 0 || offset < 0)
        return 0;
    *out = 0;
    if (size_t(offset) >= value.size())
        return 0;
    const auto count = (std::min)(value.size() - size_t(offset), size_t(capacity - 1));
    std::copy_n(value.data() + offset, count, out);
    out[count] = 0;
    return int(count);
}
class System final : public vgui::ISystem
{
    std::unique_ptr<KeyValues, KVDelete> config;
    std::string configFile, configPath, commandLine, desktop;
    double frameTime = 0;

  public:
    void Shutdown() override
    {
        SaveUserConfigFile();
        config.reset();
        configFile.clear();
        configPath.clear();
    }
    void RunFrame() override
    {
        frameTime = BlueTier0Binding::Get().ElapsedSeconds();
    }
    void ShellExecute(const char *verb, const char *file) override
    {
        ShellExecuteEx(verb, file, nullptr);
    }
    double GetFrameTime() override
    {
        return frameTime;
    }
    double GetCurrentTime() override
    {
        return BlueTier0Binding::Get().ElapsedSeconds();
    }
    long GetTimeMillis() override
    {
        return long(uint32_t(uint64_t(GetCurrentTime() * 1000.0)));
    }
    int GetClipboardTextCount() override
    {
        return int(UIUTF8(Text(BlueUIPlatformText::Clipboard).c_str()).size() + 1);
    }
    void SetClipboardText(const char *text, int length) override
    {
        if (!text || length < 0)
            return;
        const std::string bytes(text, size_t(length));
        const auto wide = UIWide(bytes.c_str());
        Need(UI().platform->Clipboard(wide.data(), uint32_t(wide.size())), "Set native clipboard");
    }
    void SetClipboardText(const wchar_t *text, int length) override
    {
        if (!text || length < 0)
            return;
        Need(UI().platform->Clipboard(text, uint32_t(length)), "Set native Unicode clipboard");
    }
    int GetClipboardText(int offset, char *out, int capacity) override
    {
        return ClipCopy(UIUTF8(Text(BlueUIPlatformText::Clipboard).c_str()), offset, out, capacity);
    }
    int GetClipboardText(int offset, wchar_t *out, int capacity) override
    {
        return ClipCopy(Text(BlueUIPlatformText::Clipboard), offset, out, capacity);
    }
    bool SetRegistryString(const char *key, const char *value) override
    {
        return key && value &&
               UI().platform->SetRegistryText(UIWide(key).c_str(), UIWide(value).c_str()) == BlueUIResult::Ok;
    }
    bool GetRegistryString(const char *key, char *value, int capacity) override
    {
        if (!key || !value || capacity <= 0)
            return false;
        *value = 0;
        const auto path = UIWide(key);
        uint32_t n = 0;
        if (UI().platform->RegistryText(path.c_str(), nullptr, 0, &n) != BlueUIResult::Ok)
            return false;
        std::wstring wide(n, 0);
        if (UI().platform->RegistryText(path.c_str(), wide.data(), n, &n) != BlueUIResult::Ok)
            return false;
        const auto bytes = UIUTF8(wide.c_str());
        if (bytes.size() >= size_t(capacity))
            return false;
        ClipCopy(bytes, 0, value, capacity);
        return true;
    }
    bool SetRegistryInteger(const char *key, int value) override
    {
        return key && UI().platform->SetRegistryNumber(UIWide(key).c_str(), value) == BlueUIResult::Ok;
    }
    bool GetRegistryInteger(const char *key, int &value) override
    {
        return key && UI().platform->RegistryNumber(UIWide(key).c_str(), &value) == BlueUIResult::Ok;
    }
    KeyValues *GetUserConfigFileData(const char *name, int id) override
    {
        if (!name || !*name)
            return nullptr;
        if (!config)
            config.reset(new KeyValues("UserConfig"));
        const auto key = std::string(name) + "/" + std::to_string(id);
        return config->FindKey(key.c_str(), true);
    }
    void SetUserConfigFile(const char *file, const char *path) override
    {
        SaveUserConfigFile();
        configFile = file ? file : "";
        configPath = path ? path : "";
        config.reset(new KeyValues("UserConfig"));
        if (!configFile.empty())
            config->LoadFromFile(BlueBridge_GetFileSystem(), configFile.c_str(),
                                 configPath.empty() ? nullptr : configPath.c_str());
    }
    void SaveUserConfigFile() override
    {
        if (config && !configFile.empty() &&
            !config->SaveToFile(BlueBridge_GetFileSystem(), configFile.c_str(),
                                configPath.empty() ? nullptr : configPath.c_str()))
            BlueTier0Binding::Get().WriteText(BlueTier0LogLevel::Warning, "VGUI settings",
                                              "Unable to save user configuration.");
    }
    bool SetWatchForComputerUse(bool) override
    {
        return true;
    }
    double GetTimeSinceLastUse() override
    {
        return UI().platform->IdleSeconds();
    }
    int GetAvailableDrives(char *out, int capacity) override
    {
        if (!out || capacity <= 0)
            return 0;
        const auto wide = Text(BlueUIPlatformText::Drives);
        std::string drives;
        for (size_t n = 0; n < wide.size() && wide[n];)
        {
            const auto length = wcslen(wide.c_str() + n);
            drives += UIUTF8(wide.c_str() + n);
            drives.push_back(0);
            n += length + 1;
        }
        if (drives.size() + 1 > size_t(capacity))
        {
            *out = 0;
            return int(drives.size() + 1);
        }
        std::copy(drives.begin(), drives.end(), out);
        out[drives.size()] = 0;
        return int(drives.size());
    }
    bool CommandLineParamExists(const char *name) override
    {
        return name && CommandLine() && CommandLine()->CheckParm(name) != nullptr;
    }
    const char *GetFullCommandLine() override
    {
        commandLine = UIUTF8(Text(BlueUIPlatformText::ProcessArguments).c_str());
        return commandLine.c_str();
    }
    vgui::KeyCode KeyCode_VirtualKeyToVGUI(int key) override
    {
        return BlueSourceInput::Source(BlueSourceInput::Virtual(key));
    }
    bool GetCurrentTimeAndDate(int *year, int *month, int *weekday, int *day, int *hour, int *minute,
                               int *second) override
    {
        BlueUIDate d{};
        if (UI().platform->Date(&d) != BlueUIResult::Ok)
            return false;
        if (year)
            *year = d.year;
        if (month)
            *month = d.month;
        if (weekday)
            *weekday = d.weekday;
        if (day)
            *day = d.day;
        if (hour)
            *hour = d.hour;
        if (minute)
            *minute = d.minute;
        if (second)
            *second = d.second;
        return true;
    }
    double GetFreeDiskSpace(const char *path) override
    {
        double bytes = 0;
        return path && UI().platform->FreeSpace(UIWide(path).c_str(), &bytes) == BlueUIResult::Ok ? bytes : 0;
    }
    bool CreateShortcut(const char *link, const char *target, const char *args, const char *work,
                        const char *icon) override
    {
        return link && target &&
               UI().platform->Shortcut(UIWide(link).c_str(), UIWide(target).c_str(), UIWide(args).c_str(),
                                       UIWide(work).c_str(),
                                       icon ? UIWide(icon).c_str() : nullptr) == BlueUIResult::Ok;
    }
    bool GetShortcutTarget(const char *link, char *target, char *args, int capacity) override
    {
        if (!link || !target || !args || capacity <= 0)
            return false;
        *target = *args = 0;
        std::vector<wchar_t> a(static_cast<size_t>(capacity)), b(static_cast<size_t>(capacity));
        if (UI().platform->ReadShortcut(UIWide(link).c_str(), a.data(), b.data(), uint32_t(capacity)) !=
            BlueUIResult::Ok)
            return false;
        const auto x = UIUTF8(a.data()), y = UIUTF8(b.data());
        if (x.size() >= size_t(capacity) || y.size() >= size_t(capacity))
            return false;
        ClipCopy(x, 0, target, capacity);
        ClipCopy(y, 0, args, capacity);
        return true;
    }
    bool ModifyShortcutTarget(const char *link, const char *target, const char *args,
                              const char *work) override
    {
        return CreateShortcut(link, target, args, work, nullptr);
    }
    bool GetCommandLineParamValue(const char *name, char *out, int capacity) override
    {
        if (!name || !out || capacity <= 0)
            return false;
        *out = 0;
        const char *value = nullptr;
        if (!CommandLine() || !CommandLine()->CheckParm(name, &value) || !value)
            return false;
        const std::string text(value);
        if (text.size() >= size_t(capacity))
            return false;
        ClipCopy(text, 0, out, capacity);
        return true;
    }
    bool DeleteRegistryKey(const char *key) override
    {
        return key && UI().platform->DeleteRegistryTree(UIWide(key).c_str()) == BlueUIResult::Ok;
    }
    const char *GetDesktopFolderPath() override
    {
        desktop = UIUTF8(Text(BlueUIPlatformText::Desktop).c_str());
        return desktop.c_str();
    }
    void ShellExecuteEx(const char *verb, const char *file, const char *args) override
    {
        if (!verb || !file)
            return;
        Need(UI().platform->Execute(UIWide(verb).c_str(), UIWide(file).c_str(),
                                    args ? UIWide(args).c_str() : nullptr),
             "Execute native shell action");
    }
    void SetClipboardImage(void *window, int x, int y, int right, int bottom) override
    {
        Need(UI().platform->ClipboardImage(window, x, y, right, bottom), "Copy native window image");
    }
} provider;
static_assert(!std::is_abstract_v<System>);
} // namespace UIPlatform
