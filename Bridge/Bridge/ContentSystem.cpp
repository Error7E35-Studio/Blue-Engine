// Copyright (c) 2026 Error7E35 Studio (Blue Engine contributions).
// See the repository LICENSE.txt for Blue Engine licensing terms.

#include "ContentSystem.h"
#include "SourceFileIOBinding.h"
#include "VpkReader.h"

// gameinfo.txt and mount implementation / gameinfo.txt 与挂载实现
//
// 中文：这里使用一个小型 KeyValues 词法器，而不是用逐行正则表达式。原因是
// Valve 文件允许引号、无引号 token、花括号和 // 注释混排；词法器能可靠定位
// GameInfo/FileSystem/SearchPaths，同时忽略本桥接层不关心的其它键。
// English: A compact KeyValues lexer is used instead of line regexes because
// Valve files freely mix quoted/unquoted tokens, braces, and // comments. This
// reliably locates GameInfo/FileSystem/SearchPaths while ignoring unrelated keys.

#include "SourcePakReader.h"

#include <algorithm>
#include <cctype>
#include <cwctype>
#include <fstream>
#include <iostream>
#include <iterator>
#include <set>
#include <sstream>
#include <system_error>
#include <utility>
#include <windows.h>

namespace
{
struct Token
{
    enum class Type
    {
        Word,
        Open,
        Close,
        End
    } type = Type::End;
    std::string text;
};

class KeyValuesLexer
{
  public:
    explicit KeyValuesLexer(std::string text) : m_text(std::move(text)) {}

    Token Next()
    {
        SkipTrivia();
        if (m_cursor >= m_text.size())
            return {};
        const char first = m_text[m_cursor++];
        if (first == '{')
            return {Token::Type::Open, "{"};
        if (first == '}')
            return {Token::Type::Close, "}"};
        std::string value;
        if (first == '"')
        {
            while (m_cursor < m_text.size())
            {
                const char c = m_text[m_cursor++];
                if (c == '"')
                    break;
                // 保留普通 Windows 路径分隔符，只解码引号和反斜杠自身。
                // Preserve Windows separators; decode only quotes and escaped slashes.
                if (c == '\\' && m_cursor < m_text.size() &&
                    (m_text[m_cursor] == '"' || m_text[m_cursor] == '\\'))
                    value.push_back(m_text[m_cursor++]);
                else
                    value.push_back(c);
            }
        }
        else
        {
            value.push_back(first);
            while (m_cursor < m_text.size())
            {
                const char c = m_text[m_cursor];
                if (std::isspace(static_cast<unsigned char>(c)) || c == '{' || c == '}')
                    break;
                value.push_back(c);
                ++m_cursor;
            }
        }
        return {Token::Type::Word, std::move(value)};
    }

  private:
    void SkipTrivia()
    {
        for (;;)
        {
            while (m_cursor < m_text.size() && std::isspace(static_cast<unsigned char>(m_text[m_cursor])))
                ++m_cursor;
            if (m_cursor + 1 < m_text.size() && m_text[m_cursor] == '/' && m_text[m_cursor + 1] == '/')
            {
                m_cursor += 2;
                while (m_cursor < m_text.size() && m_text[m_cursor] != '\n')
                    ++m_cursor;
                continue;
            }
            return;
        }
    }
    std::string m_text;
    std::size_t m_cursor = 0;
};

std::string Lower(std::string value)
{
    std::transform(value.begin(), value.end(), value.begin(),
                   [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return value;
}

std::string PathUtf8(const std::filesystem::path &path)
{
    const auto value=path.generic_u8string();
    return {reinterpret_cast<const char*>(value.data()),value.size()};
}

bool IsVpkPath(const std::filesystem::path &path)
{
    return Lower(PathUtf8(path.extension())) == ".vpk";
}

std::filesystem::path ExistingDirectoryVpk(std::filesystem::path requested)
{
    std::error_code ec;
    if (std::filesystem::is_regular_file(requested, ec))
        return requested;
    const std::wstring stem = requested.stem().wstring();
    if (stem.size() < 4 || stem.substr(stem.size() - 4) != L"_dir")
    {
        requested.replace_filename(stem + L"_dir.vpk");
        ec.clear();
        if (std::filesystem::is_regular_file(requested, ec))
            return requested;
    }
    return {};
}

// 将候选项解释为游戏目录（也接受直接指向 gameinfo.txt 的形式）。
// Treat a candidate as a game directory, while also accepting gameinfo.txt itself.
bool ResolveGameCandidate(std::filesystem::path candidate, std::filesystem::path &gameDirectory,
                          std::filesystem::path &gameInfoPath)
{
    if (_wcsicmp(candidate.filename().c_str(), L"gameinfo.txt") == 0)
        candidate = candidate.parent_path();

    candidate = std::filesystem::absolute(candidate).lexically_normal();
    const std::filesystem::path info = candidate / L"gameinfo.txt";
    std::error_code ec;
    if (!std::filesystem::is_regular_file(info, ec))
        return false;

    // 网络盘或受限目录上的 canonical 查询可能失败；绝对规范路径仍然可用。
    // Canonicalization may fail on restricted/network paths; the normalized
    // absolute path is still a safe fallback after gameinfo.txt was verified.
    ec.clear();
    const std::filesystem::path canonical = std::filesystem::weakly_canonical(candidate, ec);
    gameDirectory = ec ? candidate : canonical;
    gameInfoPath = gameDirectory / L"gameinfo.txt";
    return true;
}
#include "ContentSteamRoots.inl"
} // namespace

std::string ContentSystem::PathToUtf8(const std::filesystem::path &path)
{
    const std::wstring wide = path.wstring();
    if (wide.empty())
        return {};
    const int count = WideCharToMultiByte(CP_UTF8, 0, wide.c_str(), static_cast<int>(wide.size()), nullptr, 0,
                                          nullptr, nullptr);
    std::string output(static_cast<std::size_t>(count), '\0');
    if (count > 0)
        WideCharToMultiByte(CP_UTF8, 0, wide.c_str(), static_cast<int>(wide.size()), output.data(), count,
                            nullptr, nullptr);
    return output;
}

std::string ContentSystem::NormalizeLogicalPath(std::string path)
{
    std::replace(path.begin(), path.end(), '\\', '/');
    while (path.rfind("./", 0) == 0)
        path.erase(0, 2);
    std::transform(path.begin(), path.end(), path.begin(),
                   [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return path;
}

bool ContentSystem::Initialize(int argc, wchar_t *argv[], std::string &error)
{
    // 重新初始化内容系统时清除上一张地图的内嵌资源。
    // Clear the previous map's embedded resources during reinitialization.
    UnmountMapPak();

    m_mounts.clear();
    error.clear();

    if (!Discover(argc, argv, error))
        return false;

    return ParseAndMountGameInfo(error);
}

bool ContentSystem::Discover(int argc, wchar_t *argv[], std::string &error)
{
    std::vector<wchar_t> modulePath(32768);
    const DWORD length =
        GetModuleFileNameW(nullptr, modulePath.data(), static_cast<DWORD>(modulePath.size()));
    if (length == 0 || length >= modulePath.size())
    {
        error = "GetModuleFileNameW failed";
        return false;
    }
    m_discovery = {};
    m_discovery.executablePath =
        std::filesystem::absolute(std::filesystem::path(modulePath.data())).lexically_normal();
    const auto executableDirectory = m_discovery.executablePath.parent_path();

    // 显式 -game 具有权威性：只要出现该开关，就不允许自动目录抢先。
    // Explicit -game is authoritative: its presence disables automatic lookup.
    bool explicitGameRequested = false;
    for (int index = 1; index < argc; ++index)
    {
        const std::wstring current = argv[index] ? argv[index] : L"";
        if (_wcsicmp(current.c_str(), L"-game") == 0 ||
            (current.size() > 6 && _wcsnicmp(current.c_str(), L"-game=", 6) == 0))
        {
            explicitGameRequested = true;
            break;
        }
    }

    const std::filesystem::path executableStem = m_discovery.executablePath.stem();

    // 未显式使用 -game 时，规则故意保持唯一且可预测：be.exe 只检查
    // <exe-dir>/be/gameinfo.txt，不扫描祖先目录，也不猜测仓库布局。
    // Without explicit -game the rule is intentionally singular: be.exe checks
    // only <exe-dir>/be/gameinfo.txt, with no ancestor scan or repository guess.
    if (!explicitGameRequested)
    {
        m_discovery.usedGameArgument = false;
        m_discovery.gameDirectory = executableDirectory / executableStem;
        m_discovery.gameInfoPath = m_discovery.gameDirectory / L"gameinfo.txt";
        if (ResolveGameCandidate(m_discovery.gameDirectory, m_discovery.gameDirectory,
                                 m_discovery.gameInfoPath))
        {
            error.clear();
            return true;
        }
        error = "gameinfo.txt was not found at: " + PathToUtf8(m_discovery.gameInfoPath);
        return false;
    }

    // 支持 "-game path" 与 "-game=path"。该参数一旦出现，路径就是唯一检查目标。
    // Accept "-game path" and "-game=path". Once present, it is the sole target.
    std::filesystem::path argument;
    bool sawGameSwitch = false;
    for (int index = 1; index < argc; ++index)
    {
        const std::wstring current = argv[index] ? argv[index] : L"";
        if (_wcsicmp(current.c_str(), L"-game") == 0)
        {
            sawGameSwitch = true;
            if (index + 1 < argc && argv[index + 1])
                argument = argv[++index];
        }
        else if (current.size() > 6 && _wcsnicmp(current.c_str(), L"-game=", 6) == 0)
        {
            sawGameSwitch = true;
            argument = current.substr(6);
        }
    }

    if (sawGameSwitch)
    {
        m_discovery.usedGameArgument = true;
        if (argument.empty())
        {
            error = "-game requires a directory or gameinfo.txt path";
            return false;
        }

        // 相对路径严格相对进程当前工作目录；不额外尝试 exe 或父目录。
        // Relative paths are strictly relative to the process working directory;
        // no hidden exe-directory or parent-directory fallback is attempted.
        std::error_code ec;
        if (argument.is_relative())
            argument = std::filesystem::current_path(ec) / argument;
        argument = std::filesystem::absolute(argument).lexically_normal();
        const std::filesystem::path attemptedDirectory =
            _wcsicmp(argument.filename().c_str(), L"gameinfo.txt") == 0 ? argument.parent_path() : argument;
        m_discovery.gameDirectory = attemptedDirectory;
        m_discovery.gameInfoPath = attemptedDirectory / L"gameinfo.txt";
        if (ResolveGameCandidate(argument, m_discovery.gameDirectory, m_discovery.gameInfoPath))
        {
            error.clear();
            return true;
        }
        error = "-game directory does not contain gameinfo.txt: " + PathToUtf8(m_discovery.gameInfoPath);
        return false;
    }

    // explicitGameRequested 与 sawGameSwitch 使用同一语法判定，正常不会到达这里。
    // Both flags use the same syntax test, so this is only a defensive fallback.
    error = "invalid -game argument";
    return false;
}

bool ContentSystem::ParseAndMountGameInfo(std::string &error)
{
    m_gameName.clear();
    std::ifstream stream(m_discovery.gameInfoPath, std::ios::binary);
    if (!stream)
    {
        error = "cannot read gameinfo.txt";
        return false;
    }
    std::string text((std::istreambuf_iterator<char>(stream)), std::istreambuf_iterator<char>());
    if (text.size() >= 3 && static_cast<unsigned char>(text[0]) == 0xEF &&
        static_cast<unsigned char>(text[1]) == 0xBB && static_cast<unsigned char>(text[2]) == 0xBF)
        text.erase(0, 3);

    KeyValuesLexer lexer(std::move(text));
    bool inSearchPaths = false;
    int depth = 0;
    int searchDepth = -1;
    Token previous;
    for (;;)
    {
        Token token = lexer.Next();
        if (token.type == Token::Type::End)
            break;
        if (token.type == Token::Type::Open)
        {
            ++depth;
            if (previous.type == Token::Type::Word && Lower(previous.text) == "searchpaths")
            {
                inSearchPaths = true;
                searchDepth = depth;
            }
            previous = {};
            continue;
        }
        if (token.type == Token::Type::Close)
        {
            if (inSearchPaths && depth == searchDepth)
            {
                inSearchPaths = false;
                searchDepth = -1;
            }
            --depth;
            previous = {};
            continue;
        }
        if (inSearchPaths)
        {
            if (previous.type == Token::Type::Word)
            {
                m_mountPathIDs = previous.text;
                MountSearchPath(token.text);
                previous = {};
            }
            else
                previous = token; // path ID, consumed only to preserve pair structure.
        }
        else if (previous.type == Token::Type::Word)
        {
            // Source's display name is GameInfo/game. title/title2 are
            // menu logo text, and nested keys must not override the name.
            if (depth == 1 && Lower(previous.text) == "game")
                m_gameName = token.text;
            previous = {};
        }
        else
            previous = token;
    }
    if (m_mounts.empty())
    {
        error = "gameinfo.txt contains no usable SearchPaths";
        return false;
    }
    error.clear();
    return true;
}

void ContentSystem::MountSearchPath(const std::string &rawPath)
{
    std::string expanded = rawPath;
    // gameinfo 所在游戏目录的父目录就是本次内容根。使用它而不是 exe 的物理
    // 位置，才能让 -game 指向外部内容树时，普通相对路径和 appid 路径仍正确。
    // The parent of the selected game directory is this session's content root.
    // Unlike the physical exe location, it also works when -game selects an
    // external content tree containing paths such as "betest/custom".
    const std::filesystem::path contentRoot = m_discovery.gameDirectory.parent_path();
    const std::string gameToken = "|gameinfo_path|";
    const std::string sourceToken = "|all_source_engine_paths|";
    auto replaceToken = [&expanded](const std::string &token, const std::string &replacement) {
        for (std::size_t position = Lower(expanded).find(token); position != std::string::npos;
             position = Lower(expanded).find(token, position + replacement.size()))
            expanded.replace(position, token.size(), replacement);
    };
    replaceToken(gameToken, PathToUtf8(m_discovery.gameDirectory) + "/");
    replaceToken(sourceToken, PathToUtf8(contentRoot) + "/");

    // 优先保留随包内容；否则按 appmanifest 的真实安装目录解析显式 appid。
    // Prefer bundled content; otherwise resolve the app's real manifest install root.
    const std::string lowered = Lower(expanded);
    if (lowered.rfind("|appid_", 0) == 0)
    {
        const std::size_t end = expanded.find('|', 1);
        if (end == std::string::npos)
            return;
        const auto relative=expanded.substr(end+1);
        const auto portable=contentRoot/std::filesystem::path(std::u8string(reinterpret_cast<const char8_t*>(relative.data()),relative.size()));
        std::error_code error;
        auto root=contentRoot;
        if(!std::filesystem::exists(portable,error))
        {
            const auto installed=SteamAppRoot(expanded.substr(7,end-7));
            if(!installed.empty())root=installed;
        }
        expanded = PathToUtf8(root) + "/" + relative;
    }

    std::filesystem::path path = std::filesystem::path(
        std::u8string(reinterpret_cast<const char8_t *>(expanded.data()), expanded.size()));
    if (path.is_relative())
        path = contentRoot / path;
    path = path.lexically_normal();
    const std::wstring native = path.wstring();
    if (native.size() >= 2 && native.substr(native.size() - 2) == L"\\*")
    {
        const auto parent = path.parent_path();
        if (!std::filesystem::is_directory(parent))
            return;
        std::vector<std::filesystem::path> children;
        for (const auto &child : std::filesystem::directory_iterator(parent))
            if (child.is_directory() || IsVpkPath(child.path()))
                children.push_back(child.path());
        std::sort(children.begin(), children.end());
        for (const auto &child : children)
            IsVpkPath(child) ? MountVpk(child) : MountDirectoryWithPackages(child);
        return;
    }
    if (IsVpkPath(path))
        MountVpk(path);
    else
        MountDirectoryWithPackages(path);
}

void ContentSystem::MountDirectoryWithPackages(const std::filesystem::path &directory)
{
    if (!std::filesystem::is_directory(directory))
        return;
    std::vector<std::filesystem::path> packages;
    for (const auto &item : std::filesystem::directory_iterator(directory))
    {
        const std::wstring stem = item.path().stem().wstring();
        if (item.is_regular_file() && IsVpkPath(item.path()) && stem.size() >= 4 &&
            stem.substr(stem.size() - 4) == L"_dir")
            packages.push_back(item.path());
    }
    std::sort(packages.begin(), packages.end());
    for (const auto &package : packages)
        MountVpk(package);
    m_mounts.push_back({Mount::Kind::Directory, directory, {}, m_mountPathIDs});
    std::wcout << L"[Content] mounted directory: " << directory.wstring() << L'\n';
}

void ContentSystem::MountVpk(const std::filesystem::path &requested)
{
    const auto path = ExistingDirectoryVpk(requested);
    if (path.empty())
        return;
    auto reader = std::make_shared<VpkReader>();
    std::string error;
    if (!reader->Open(path, error))
    {
        std::wcerr << L"[Content] ignored invalid VPK: " << path.wstring() << L'\n';
        return;
    }
    m_mounts.push_back({Mount::Kind::Vpk, path, reader, m_mountPathIDs});
    std::wcout << L"[Content] mounted VPK: " << path.wstring() << L'\n';
}

bool ContentSystem::ReadFile(const std::string &logicalPath, std::vector<std::uint8_t> &output,
                             std::string &source, std::string &error) const
{
    output.clear();
    source.clear();
    error.clear();

    const std::string normalized = NormalizeLogicalPath(logicalPath);

    if (normalized.empty())
    {
        error = "logical file path is empty";
        return false;
    }

    // 优先读取当前 BSP 内嵌的文件。
    // 地图内的 VMT、VTF 可以覆盖普通 SearchPaths 中的同名资源。
    // Read embedded BSP files first. Map-local VMT and VTF files can
    // override resources with the same logical path in SearchPaths.
    if (m_mapPak && m_mapPak->Contains(normalized))
    {
        if (!m_mapPak->ReadFile(normalized, output, error))
        {
            // 已找到但读取失败时报告实际错误，避免悄悄使用其他版本。
            // Report failures for an existing entry instead of silently
            // substituting a different version from another mount.
            output.clear();
            error = m_mapPakName + ":pakfile:" + normalized + ": " + error;
            return false;
        }

        source = m_mapPakName + ":pakfile:" + normalized;
        error.clear();
        return true;
    }

    // 地图包没有该文件时，按 gameinfo.txt 的挂载顺序继续查找。
    // Fall back to gameinfo mount order when the map has no such file.
    for (const Mount &mount : m_mounts)
    {
        if (mount.kind == Mount::Kind::Vpk)
        {
            if (!mount.vpk || !mount.vpk->Contains(normalized))
                continue;

            if (!mount.vpk->ReadFile(normalized, output, error))
            {
                output.clear();
                error = PathToUtf8(mount.path) + ":" + normalized + ": " + error;
                return false;
            }

            source = PathToUtf8(mount.path) + ":" + normalized;
            error.clear();
            return true;
        }

        const auto diskPath =
            mount.path / std::filesystem::path(std::u8string(
                             reinterpret_cast<const char8_t *>(normalized.data()), normalized.size()));

        std::ifstream stream(diskPath, std::ios::binary);
        if (!stream)
            continue;

        output.assign(std::istreambuf_iterator<char>(stream), std::istreambuf_iterator<char>());

        if (stream.bad())
        {
            output.clear();
            error = "failed to read file: " + PathToUtf8(diskPath);
            return false;
        }

        source = PathToUtf8(diskPath);
        error.clear();
        return true;
    }

    error = "logical file was not found in map pak or SearchPaths: " + normalized;
    return false;
}
bool ContentSystem::ResolveLooseRead(const std::string &logicalPath,std::string &physicalPath) const
{
    const auto normalized=NormalizeLogicalPath(BlueSource::ServerFilePath(logicalPath.c_str()));
    const std::filesystem::path logical(normalized);
    if(logical.has_root_name() || logical.has_root_directory())return false;
    for(const auto &part:logical)if(part=="..")return false;
    if(m_mapPak && m_mapPak->Contains(normalized))return false;
    for(const auto &mount:m_mounts)
    {
        if(mount.kind==Mount::Kind::Vpk)
        {
            if(mount.vpk && mount.vpk->Contains(normalized))return false;
            continue;
        }
        const auto path=mount.path/std::filesystem::path(std::u8string(
            reinterpret_cast<const char8_t *>(normalized.data()),normalized.size()));
        std::error_code error;
        if(std::filesystem::is_regular_file(path,error)){physicalPath=PathToUtf8(path);return true;}
    }
    return false;
}
std::vector<std::string> ContentSystem::ListFiles(const std::string &directory,
                                                  const std::string &extension) const
{
    std::set<std::string> unique;
    const std::string normalizedDirectory = NormalizeLogicalPath(directory);
    const std::string normalizedExtension = Lower(extension);
    if (m_mapPak)
    {
        std::string prefix = normalizedDirectory.empty() ? "" : normalizedDirectory + "/";
        for (const auto &name : m_mapPak->Names())
            if (name.rfind(prefix, 0) == 0 &&
                (normalizedExtension.empty() ||
                 (name.size() >= normalizedExtension.size() && name.ends_with(normalizedExtension))))
                unique.insert(name);
    }
    for (const Mount &mount : m_mounts)
    {
        if (mount.kind == Mount::Kind::Vpk)
        {
            std::vector<std::string> names;
            mount.vpk->ListFiles(normalizedDirectory, normalizedExtension, names);
            unique.insert(names.begin(), names.end());
            continue;
        }
        const auto diskDirectory =
            mount.path /
            std::filesystem::path(std::u8string(reinterpret_cast<const char8_t *>(normalizedDirectory.data()),
                                                normalizedDirectory.size()));
        if (!std::filesystem::is_directory(diskDirectory))
            continue;
        for (const auto &item : std::filesystem::directory_iterator(diskDirectory))
        {
            if (!item.is_regular_file() || (!normalizedExtension.empty() &&
                                            Lower(PathUtf8(item.path().extension())) != normalizedExtension))
                continue;
            unique.insert((normalizedDirectory.empty() ? "" : normalizedDirectory + "/") +
                          Lower(PathUtf8(item.path().filename())));
        }
    }
    return {unique.begin(), unique.end()};
}
bool ContentSystem::MountMapPak(const void *bspBytes, std::size_t bspByteCount, const std::string &mapName,
                                std::string &error)
{
    // 先解析临时挂载，失败时保留当前地图资源。
    // Parse a temporary mount, preserving the current resources on failure.
    auto pak = std::make_shared<SourcePakReader>();

    if (!pak->OpenBsp(bspBytes, bspByteCount, error))
    {
        error = mapName + ": " + error;
        return false;
    }

    // 名称复制成功后再提交挂载。
    // Commit the mount after successfully copying its name.
    m_mapPakName = mapName;
    m_mapPak = std::move(pak);

    error.clear();
    return true;
}

void ContentSystem::UnmountMapPak()
{
    // 只卸载地图资源，不改变 gameinfo.txt 的 SearchPaths。
    // Unmount map resources without changing gameinfo SearchPaths.
    m_mapPak.reset();
    m_mapPakName.clear();
}

std::size_t ContentSystem::MapPakFileCount() const noexcept
{
    return m_mapPak ? m_mapPak->FileCount() : 0;
}

bool ContentSystem::GetFileTimestamp(const std::string &logicalPath, uint64_t &output,
                                     std::string &error) const
{
    try
    {
        const auto normalized = NormalizeLogicalPath(BlueSource::ServerFilePath(logicalPath.c_str()));
        const auto target = m_mapPak && m_mapPak->Contains(normalized)
                                ? NormalizeLogicalPath(BlueSource::ServerFilePath(m_mapPakName.c_str()))
                                : normalized;
        for (const Mount &mount : m_mounts)
        {
            std::filesystem::path backing;
            const bool packaged = mount.kind == Mount::Kind::Vpk;
            if (packaged)
            {
                if (!mount.vpk || !mount.vpk->BackingFile(target, backing))
                    continue;
            }
            else
                backing = mount.path / std::filesystem::u8path(target);
            BlueFileInfo info{};
            info.size = sizeof(info);
            uint32_t native = 0;
            const auto path = PathToUtf8(backing);
            const auto status = BlueSource::FileIO().QueryFile(path.c_str(), &info, &native);
            if (status == BlueEntityResult::Ok)
            {
                output = info.modifiedUtc100ns;
                error.clear();
                return true;
            }
            if (!packaged && status == BlueEntityResult::NotReady)
                continue;
            error = "File timestamp query failed: " + path + "; Win32=" + std::to_string(native);
            return false;
        }
        error = "Logical file timestamp was not found: " + target;
    }
    catch (const std::exception &e)
    {
        error = e.what();
    }
    catch (...)
    {
        error = "Unexpected file timestamp query error.";
    }
    return false;
}

namespace
{
bool PathIDMatches(const std::string &list, const char *id)
{
    if (!id || !*id)
        return true;
    std::string wanted = Lower(id);
    size_t begin = 0;
    do
    {
        size_t end = list.find('+', begin);
        if (Lower(list.substr(begin, end == std::string::npos ? end : end - begin)) == wanted)
            return true;
        if (end == std::string::npos)
            break;
        begin = end + 1;
    } while (begin < list.size());
    return false;
}
} // namespace
ContentSystem ContentSystem::SelectPaths(const char *id, bool packs, bool loose) const
{
    ContentSystem result = *this;
    std::erase_if(result.m_mounts, [&](const Mount &m) {
        return !PathIDMatches(m.pathIDs, id) || (m.kind == Mount::Kind::Vpk ? !packs : !loose);
    });
    if (!packs || (id && *id && Lower(id) != "game"))
        result.UnmountMapPak();
    return result;
}
bool ContentSystem::AddMount(const std::filesystem::path &path, const std::string &ids, bool head)
{
    size_t first = m_mounts.size();
    m_mountPathIDs = ids;
    if (IsVpkPath(path))
        MountVpk(path);
    else
        MountDirectoryWithPackages(path);
    if (first == m_mounts.size())
        return false;
    if (head)
        std::rotate(m_mounts.begin(), m_mounts.begin() + first, m_mounts.end());
    return true;
}
namespace
{
std::string WithoutPathID(const std::string &ids, const char *removed)
{
    if (!removed || !*removed)
        return {};
    std::string result;
    size_t begin = 0;
    for (;;)
    {
        size_t end = ids.find('+', begin);
        auto id = ids.substr(begin, end == std::string::npos ? end : end - begin);
        if (Lower(id) != Lower(removed))
        {
            if (!result.empty())
                result += '+';
            result += id;
        }
        if (end == std::string::npos)
            break;
        begin = end + 1;
    }
    return result;
}
} // namespace
bool ContentSystem::RemoveMount(const std::filesystem::path &path, const char *id)
{
    bool changed = false;
    for (auto &mount : m_mounts)
        if (Lower(PathToUtf8(mount.path.lexically_normal())) == Lower(PathToUtf8(path.lexically_normal())) &&
            PathIDMatches(mount.pathIDs, id))
        {
            mount.pathIDs = WithoutPathID(mount.pathIDs, id);
            changed = true;
        }
    std::erase_if(m_mounts, [](const Mount &mount) { return mount.pathIDs.empty(); });
    return changed;
}
void ContentSystem::RemoveMounts(const char *id)
{
    for (auto &mount : m_mounts)
        mount.pathIDs = WithoutPathID(mount.pathIDs, id);
    std::erase_if(m_mounts, [](const Mount &mount) { return mount.pathIDs.empty(); });
    if (!id || Lower(id) == "game")
        UnmountMapPak();
}
