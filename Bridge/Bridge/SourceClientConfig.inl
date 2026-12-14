// Copyright (c) 2026 Error7E35 Studio (Blue Engine contributions).
// See the repository LICENSE.txt for Blue Engine licensing terms.

// SDK 归档标志和按键名仅在 Bridge 转换；文件的原子提交交给 Blue 原生 API。
// Translate SDK archive flags/key names here; native Blue APIs commit the bytes atomically.
bool clientConfigLoaded = false;

// 读写同一个游戏目录，避免 custom 挂载中的 config.cfg 覆盖本次选择。
// Read and write the same selected game directory, independent of custom mounts.
std::string ClientConfigDirectory()
{
    const auto* content = BlueBridge_GetConfiguredServerContent();
    if (!content) throw std::runtime_error("No selected game directory for client configuration.");
    const auto path = content->GetDiscovery().gameDirectory.u8string();
    return std::string(reinterpret_cast<const char*>(path.data()), path.size());
}
std::string ConfigQuote(const char* value)
{
    std::string out = "\"";
    for (const char* p = value ? value : ""; *p; ++p)
    {
        if (*p == '\n' || *p == '\r') throw std::runtime_error("Configuration values cannot contain line breaks.");
        if (*p == '"' || *p == '\\') out += '\\';
        out += *p;
    }
    return out + '"';
}
std::string ConfigRelative(const char* name)
{
    std::string file = name && *name ? name : "config.cfg";
    if (file.size() > 120 || file == "." || file == "..") throw std::runtime_error("Invalid config name.");
    for (unsigned char c : file)
        if (!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
              (c >= '0' && c <= '9') || c == '_' || c == '-' || c == '.'))
            throw std::runtime_error("Config name must remain inside the game cfg directory.");
    if (file.size() < 4 || _stricmp(file.c_str() + file.size() - 4, ".cfg")) file += ".cfg";
    return "cfg/" + file;
}
void WriteClientConfig(const char* name = nullptr)
{
    if (!session || !clientConfigLoaded) return;
    auto* registry = BlueBridge_GetCvarInterface();
    if (!registry) throw std::runtime_error("Cvar registry is unavailable for config save.");
    std::string bytes = "// Source-compatible archived settings and key bindings.\nunbindall\n";
    for (const auto& key : BlueSourceInput::Codes())
    {
        char binding[512]{};
        uint32_t count = 0;
        Need(API().Binding(session, key.native, binding, sizeof(binding), &count), "Read archived binding");
        if (*binding) bytes += "bind " + ConfigQuote(key.name.c_str()) + " " + ConfigQuote(binding) + "\n";
    }
    ICvar::Iterator it(registry);
    for (it.SetFirst(); it.IsValid(); it.Next())
    {
        auto* entry = it.Get();
        if (!entry || entry->IsCommand() || !entry->IsFlagSet(FCVAR_ARCHIVE)) continue;
        auto* variable = static_cast<ConVar*>(entry);
        bytes += std::string(variable->GetName()) + " " + ConfigQuote(variable->GetString()) + "\n";
    }
    const std::string directory = ClientConfigDirectory();
    const auto& streams = BlueWorldServiceBinding::Acquire<BlueStreamAPI>("BlueEngine_GetStreamAPI", 1);
    Need(streams.Path(BLUE_PATH_MKDIR, (directory + "/cfg").c_str(), nullptr, 0, nullptr), "Create game cfg directory");
    const auto& files = BlueWorldServiceBinding::Acquire<BlueFileIOAPI>("BlueEngine_GetFileIOAPI", 1);
    uint32_t error = 0;
    const auto result = files.WriteAtomic(directory.c_str(), ConfigRelative(name).c_str(),
                           reinterpret_cast<const uint8_t*>(bytes.data()), bytes.size(), &error);
    if (result != R::Ok)
        throw std::runtime_error("Config save failed: " + directory + "/" + ConfigRelative(name) +
                                 "; Windows error=" + std::to_string(error));
    registry->ConsolePrintf("Wrote %s\n", ConfigRelative(name).c_str());
}
void LoadClientConfig()
{
    if (!session || clientConfigLoaded) return;
    auto* files = BlueBridge_GetFileSystem();
    auto* registry = BlueBridge_GetCvarInterface();
    if (!files || !registry) return;
    CUtlBuffer buffer;
    const std::string selected = ClientConfigDirectory() + "/cfg/config.cfg";
    const char* loaded = "cfg/config.cfg";
    if (!files->ReadFile(selected.c_str(), nullptr, buffer))
    {
        // 原版仅在没有用户配置时执行游戏提供的默认绑定。
        // Stock config_default.cfg is used only when no user configuration exists.
        const auto& streams = BlueWorldServiceBinding::Acquire<BlueStreamAPI>("BlueEngine_GetStreamAPI", 1);
        BlueStreamEntry entry{};
        if (streams.Path(BLUE_PATH_QUERY, selected.c_str(), nullptr, 0, &entry) == R::Ok)
            throw std::runtime_error("Existing config.cfg could not be read; refusing to replace it.");
        loaded = "cfg/config_default.cfg";
        if (!files->ReadFile(loaded, "GAME", buffer))
        {
            clientConfigLoaded = true;
            return;
        }
    }
    const std::string bytes(static_cast<const char*>(buffer.Base()), size_t(buffer.TellPut()));
    // 每行只恢复变量与绑定，不把归档数据作为无限制脚本执行。
    // Restore variables/bindings per line, without executing archive data as an unrestricted script.
    std::istringstream input(bytes);
    std::string line;
    while (std::getline(input, line))
    {
        std::vector<std::string> words;
        for (size_t i = 0; i < line.size();)
        {
            while (i < line.size() && static_cast<unsigned char>(line[i]) <= 32) ++i;
            if (i == line.size() || line.compare(i, 2, "//") == 0) break;
            std::string word;
            if (line[i] == '"')
            {
                ++i;
                while (i < line.size() && line[i] != '"')
                {
                    if (line[i] == '\\' && i + 1 < line.size() && (line[i+1] == '\\' || line[i+1] == '"')) ++i;
                    word += line[i++];
                }
                if (i == line.size()) { words.clear(); break; }
                ++i;
            }
            else while (i < line.size() && static_cast<unsigned char>(line[i]) > 32) word += line[i++];
            words.push_back(std::move(word));
        }
        if (words.empty()) continue;
        if (words.size() == 1 && !_stricmp(words[0].c_str(), "unbindall"))
            for (const auto& key : BlueSourceInput::Codes()) Need(API().Bind(session, key.native, ""), "Restore empty binding table");
        else if (words.size() == 3 && !_stricmp(words[0].c_str(), "bind"))
        {
            const auto key = BlueSourceInput::Native(BlueSourceInput::Parse(words[1].c_str()));
            if (key != UINT32_MAX) Need(API().Bind(session, key, words[2].c_str()), "Restore archived binding");
        }
        else if (words.size() == 2)
            if (auto* variable = registry->FindVar(words[0].c_str()))
                if (variable->IsFlagSet(FCVAR_ARCHIVE)) variable->SetValue(words[1].c_str());
    }
    clientConfigLoaded = true;
    registry->ConsolePrintf("Loaded %s\n", loaded);
}
