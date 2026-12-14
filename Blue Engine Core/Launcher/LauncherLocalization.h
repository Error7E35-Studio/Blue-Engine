// Copyright (c) 2026 Error7E35 Studio
// See the repository LICENSE.txt for Blue Engine licensing terms.

#pragma once

// Launcher DLL localization / 启动器 DLL 本地化
//
// 中文：这个模块只服务于 Engine.dll 启动前的错误界面。因为此时内容系统
// 可能尚未建立，所有必要文案都内置在启动器中。语言选择会优先尊重
// 游戏/平台设置，再回退到系统 UI 语言，不支持的语言统一使用英文。
// English: This module serves errors shown before Engine.dll starts. The content
// system may not exist yet, so required strings are embedded in the launcher.
// Selection prefers game/platform settings, falls back to the system UI locale,
// and always uses English for an unsupported language.

#include <filesystem>
#include <string>

enum class LauncherLanguage
{
    English,
    SimplifiedChinese,
    TraditionalChinese,
    Japanese,
    German,
    Korean,
    Russian,
    French
};

struct LauncherErrorMessage
{
    std::wstring title;
    std::wstring body;
};

namespace LauncherLocalization
{
    // 检测顺序：游戏目录 config.json -> exe 旁 config.json -> Steam -> Windows UI。
    // Order: game config.json -> config.json beside exe -> Steam -> Windows UI.
    LauncherLanguage DetectLanguage(const std::filesystem::path& executableDirectory,
                                    const std::filesystem::path& expectedGameDirectory);

    // expectedRelativePath 应当传入例如 L"be\\gameinfo.txt" 的用户可读相对路径。
    // expectedRelativePath is a user-facing relative path such as L"be\\gameinfo.txt".
    LauncherErrorMessage BuildGameNotFound(LauncherLanguage language,
                                           const std::wstring& expectedRelativePath);
}
