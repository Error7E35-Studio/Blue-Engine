// Copyright (c) 2026 Error7E35 Studio
// See the repository LICENSE.txt for Blue Engine licensing terms.

#include "LauncherLocalization.h"

// Launcher DLL language detection and embedded messages / 启动器 DLL 语言检测与内置文案
//
// 中文：config.json 解析器只读取 language 字符串，不修改文件，也不要求
// 设置文件使用固定字段顺序。所有路径都由实际 exe 位置派生；没有编译机
// 绝对路径。Windows 注册表只作为 Steam 语言的可选回退，读取失败不影响启动。
// English: The compact config reader extracts only a language string without
// modifying the file or depending on key order. Every filesystem path derives
// from the real executable location; no build-machine absolute path is stored.
// Steam registry lookup is optional and failure simply continues to system UI.

#include <windows.h>

// Launcher localization resolution / 启动器语言解析策略
//
// 中文：优先使用游戏设置，其次 Steam 设置，最后使用 Windows UI language；
// 每一步都只读取已发现 gameinfo 附近或系统提供的位置，不写死开发机目录。
// JSON/VDF 解析刻意只提取语言键，不把启动器绑定到完整第三方解析库。任何
// 文件缺失、编码错误或未知语言都安全落到英文，错误窗口始终能够显示。
// English: Language priority is game setting, Steam setting, then Windows UI
// language. Reads are rooted at discovered content/system locations, never a
// development path. Parsers extract only the language key, avoiding a heavy
// dependency; missing, malformed, or unknown settings safely fall back to English.

#include <algorithm>
#include <cctype>
#include <fstream>
#include <optional>
#include <vector>

namespace
{
std::string LowerAscii(std::string value)
{
    std::transform(value.begin(), value.end(), value.begin(),
        [](unsigned char character) { return static_cast<char>(std::tolower(character)); });
    return value;
}

std::optional<LauncherLanguage> ParseLanguageName(std::string value)
{
    // 接受 Steam 常见别名，但最终收敛到八个稳定枚举。
    // Accept common Steam aliases but normalize to eight stable enum values.
    value = LowerAscii(std::move(value));
    std::replace(value.begin(), value.end(), '-', '_');
    if (value == "english" || value == "en" || value == "en_us" || value == "en_gb")
        return LauncherLanguage::English;
    if (value == "schinese" || value == "simplified_chinese" || value == "zh_cn" || value == "zh_hans")
        return LauncherLanguage::SimplifiedChinese;
    if (value == "tchinese" || value == "traditional_chinese" || value == "zh_tw" || value == "zh_hant")
        return LauncherLanguage::TraditionalChinese;
    if (value == "japanese" || value == "ja" || value == "ja_jp")
        return LauncherLanguage::Japanese;
    if (value == "german" || value == "de" || value == "de_de")
        return LauncherLanguage::German;
    if (value == "korean" || value == "koreana" || value == "ko" || value == "ko_kr")
        return LauncherLanguage::Korean;
    if (value == "russian" || value == "ru" || value == "ru_ru")
        return LauncherLanguage::Russian;
    if (value == "french" || value == "fr" || value == "fr_fr")
        return LauncherLanguage::French;
    return std::nullopt;
}

std::optional<std::string> ReadJsonString(const std::filesystem::path& filePath,
                                          const std::string& wantedKey)
{
    std::ifstream stream(filePath, std::ios::binary);
    if (!stream) return std::nullopt;
    std::string text((std::istreambuf_iterator<char>(stream)), std::istreambuf_iterator<char>());
    if (text.size() >= 3 && static_cast<unsigned char>(text[0]) == 0xEF &&
        static_cast<unsigned char>(text[1]) == 0xBB && static_cast<unsigned char>(text[2]) == 0xBF)
        text.erase(0, 3);

    const std::string lowered = LowerAscii(text);
    const std::string key = "\"" + LowerAscii(wantedKey) + "\"";
    std::size_t cursor = lowered.find(key);
    if (cursor == std::string::npos) return std::nullopt;
    cursor = lowered.find(':', cursor + key.size());
    if (cursor == std::string::npos) return std::nullopt;
    cursor = text.find('"', cursor + 1);
    if (cursor == std::string::npos) return std::nullopt;

    std::string value;
    for (++cursor; cursor < text.size(); ++cursor)
    {
        const char character = text[cursor];
        if (character == '"') return value;
        if (character == '\\' && cursor + 1 < text.size())
            value.push_back(text[++cursor]);
        else
            value.push_back(character);
    }
    return std::nullopt;
}

std::optional<LauncherLanguage> ReadConfigLanguage(const std::filesystem::path& path)
{
    const auto value = ReadJsonString(path, "language");
    if (!value) return std::nullopt;
    // 设置明确存在但不在八种支持语言中时，按要求固定回退英文。
    // An explicit but unsupported setting falls directly back to English.
    const auto parsed = ParseLanguageName(*value);
    return parsed ? *parsed : LauncherLanguage::English;
}

std::optional<LauncherLanguage> ReadSteamLanguage()
{
    wchar_t value[128]{};
    DWORD bytes = sizeof(value);
    const LSTATUS status = RegGetValueW(HKEY_CURRENT_USER, L"Software\\Valve\\Steam",
        L"Language", RRF_RT_REG_SZ, nullptr, value, &bytes);
    if (status != ERROR_SUCCESS) return std::nullopt;

    const int count = WideCharToMultiByte(CP_UTF8, 0, value, -1, nullptr, 0, nullptr, nullptr);
    if (count <= 1) return std::nullopt;
    std::string utf8(static_cast<std::size_t>(count), '\0');
    WideCharToMultiByte(CP_UTF8, 0, value, -1, utf8.data(), count, nullptr, nullptr);
    utf8.pop_back(); // 去掉 API 写入的 NUL。/ Remove the terminating NUL written by the API.
    const auto parsed = ParseLanguageName(std::move(utf8));
    return parsed ? *parsed : LauncherLanguage::English;
}

LauncherLanguage DetectSystemLanguage()
{
    const LANGID language = GetUserDefaultUILanguage();
    switch (PRIMARYLANGID(language))
    {
    case LANG_CHINESE:
        switch (SUBLANGID(language))
        {
        case SUBLANG_CHINESE_TRADITIONAL:
        case SUBLANG_CHINESE_HONGKONG:
        case SUBLANG_CHINESE_MACAU:
            return LauncherLanguage::TraditionalChinese;
        default:
            return LauncherLanguage::SimplifiedChinese;
        }
    case LANG_JAPANESE: return LauncherLanguage::Japanese;
    case LANG_GERMAN: return LauncherLanguage::German;
    case LANG_KOREAN: return LauncherLanguage::Korean;
    case LANG_RUSSIAN: return LauncherLanguage::Russian;
    case LANG_FRENCH: return LauncherLanguage::French;
    case LANG_ENGLISH: return LauncherLanguage::English;
    default: return LauncherLanguage::English;
    }
}

LauncherErrorMessage Message(std::wstring title, std::wstring prefix,
                             const std::wstring& path, std::wstring suffix)
{
    return { std::move(title), std::move(prefix) + path + std::move(suffix) };
}
}

LauncherLanguage LauncherLocalization::DetectLanguage(
    const std::filesystem::path& executableDirectory,
    const std::filesystem::path& expectedGameDirectory)
{
    // 可选路径按调用方优先级读取；失败不是致命错误，继续尝试下一来源。
    // Optional paths are tried in caller priority; parse failure advances safely.
    const std::vector<std::filesystem::path> configCandidates = {
        expectedGameDirectory / L"config.json",
        executableDirectory / L"config.json"
    };
    for (const auto& config : configCandidates)
        if (const auto language = ReadConfigLanguage(config)) return *language;
    if (const auto language = ReadSteamLanguage()) return *language;
    return DetectSystemLanguage();
}

LauncherErrorMessage LauncherLocalization::BuildGameNotFound(
    LauncherLanguage language, const std::wstring& expectedRelativePath)
{
    switch (language)
    {
    case LauncherLanguage::SimplifiedChinese:
        return Message(L"Blue Engine - 找不到游戏", L"找不到 ", expectedRelativePath,
            L"。\n\n请检查游戏文件夹名称和 gameinfo.txt 的位置是否正确，或使用 -game <游戏目录> 参数运行。");
    case LauncherLanguage::TraditionalChinese:
        return Message(L"Blue Engine - 找不到遊戲", L"找不到 ", expectedRelativePath,
            L"。\n\n請檢查遊戲資料夾名稱與 gameinfo.txt 的位置是否正確，或使用 -game <遊戲目錄> 參數執行。");
    case LauncherLanguage::Japanese:
        return Message(L"Blue Engine - ゲームが見つかりません", L"", expectedRelativePath,
            L" が見つかりません。\n\nゲームフォルダー名と gameinfo.txt の場所が正しいか確認するか、-game <ゲームディレクトリ> パラメーターを使用して実行してください。");
    case LauncherLanguage::German:
        return Message(L"Blue Engine - Spiel nicht gefunden", L"", expectedRelativePath,
            L" wurde nicht gefunden.\n\nPrüfen Sie den Namen des Spieleordners und den Speicherort von gameinfo.txt, oder starten Sie das Programm mit -game <Spielverzeichnis>.");
    case LauncherLanguage::Korean:
        return Message(L"Blue Engine - 게임을 찾을 수 없음", L"", expectedRelativePath,
            L"을(를) 찾을 수 없습니다.\n\n게임 폴더 이름과 gameinfo.txt 위치가 올바른지 확인하거나 -game <게임 디렉터리> 매개변수로 실행하십시오.");
    case LauncherLanguage::Russian:
        return Message(L"Blue Engine - Игра не найдена", L"Не удалось найти ", expectedRelativePath,
            L".\n\nПроверьте имя папки игры и расположение gameinfo.txt или запустите программу с параметром -game <каталог игры>.");
    case LauncherLanguage::French:
        return Message(L"Blue Engine - Jeu introuvable", L"Impossible de trouver ", expectedRelativePath,
            L".\n\nVérifiez le nom du dossier du jeu et l'emplacement de gameinfo.txt, ou exécutez le programme avec le paramètre -game <dossier du jeu>.");
    case LauncherLanguage::English:
    default:
        return Message(L"Blue Engine - Game not found", L"Could not find ", expectedRelativePath,
            L".\n\nCheck that the game folder name and the location of gameinfo.txt are correct, or run with -game <game directory>.");
    }
}
