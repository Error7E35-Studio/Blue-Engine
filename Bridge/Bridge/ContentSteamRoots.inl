// Copyright (c) 2026 Error7E35 Studio (Blue Engine contributions).
// See the repository LICENSE.txt for Blue Engine licensing terms.

// Steam 库只用于解析显式 appid 搜索路径；不会加载 Steam 游戏的引擎 DLL。
// Installed libraries resolve explicit appid content paths, never foreign engine DLLs.
#pragma comment(lib, "advapi32.lib")
std::vector<std::pair<std::string, std::string>> ReadSteamPairs(const std::filesystem::path &file)
{
    std::ifstream stream(file, std::ios::binary);
    if (!stream)
        return {};
    KeyValuesLexer lexer(std::string(std::istreambuf_iterator<char>(stream), {}));
    std::vector<std::pair<std::string, std::string>> result;
    Token previous;
    for (Token token = lexer.Next(); token.type != Token::Type::End; token = lexer.Next())
    {
        if (token.type != Token::Type::Word)
        {
            previous = {};
            continue;
        }
        if (previous.type == Token::Type::Word)
        {
            result.emplace_back(Lower(previous.text), token.text);
            previous = {};
        }
        else
            previous = token;
    }
    return result;
}
std::filesystem::path SteamAppRoot(const std::string &app)
{
    if (app.empty() || app.find_first_not_of("0123456789") != std::string::npos)
        return {};
    std::vector<std::filesystem::path> roots;
    auto registry = [&](HKEY hive, const wchar_t *key, const wchar_t *value, DWORD flags) {
        wchar_t path[32768]{};
        DWORD bytes = sizeof(path);
        if (RegGetValueW(hive, key, value, RRF_RT_REG_SZ | flags, nullptr, path, &bytes) == ERROR_SUCCESS &&
            path[0])
            roots.emplace_back(path);
    };
    registry(HKEY_CURRENT_USER, L"Software\\Valve\\Steam", L"SteamPath", 0);
    registry(HKEY_LOCAL_MACHINE, L"Software\\Valve\\Steam", L"InstallPath", RRF_SUBKEY_WOW6432KEY);
    const auto installedRoots = roots;
    for (const auto &root : installedRoots)
        for (const auto &[name, path] : ReadSteamPairs(root / L"steamapps/libraryfolders.vdf"))
            if (name == "path")
                roots.emplace_back(
                    std::u8string(reinterpret_cast<const char8_t *>(path.data()), path.size()));
    for (const auto &root : roots)
    {
        const auto apps = root / L"steamapps";
        for (const auto &[name, value] : ReadSteamPairs(apps / ("appmanifest_" + app + ".acf")))
            if (name == "installdir")
            {
                std::filesystem::path directory(
                    std::u8string(reinterpret_cast<const char8_t *>(value.data()), value.size()));
                if (directory.is_absolute())
                    continue;
                bool parent = false;
                for (const auto &part : directory)
                    if (part == L"..")
                        parent = true;
                std::error_code error;
                const auto target = (apps / L"common" / directory).lexically_normal();
                if (!parent && std::filesystem::is_directory(target, error))
                    return target;
            }
    }
    return {};
}
