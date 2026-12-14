// Copyright (c) 2026 Error7E35 Studio
// See the repository LICENSE.txt for Blue Engine licensing terms.

#pragma once

// Crash text localization / 崩溃文本本地化
//
// 中文：崩溃阶段不读取外部语言包，因为内容系统可能尚未启动或已损坏。
// 所有必要文本都内置在 tier0.dll，并根据 Windows UI 语言选择。
// English: Crash handling does not load external language packs because the
// content system may be unavailable or corrupted. Essential strings are built
// into tier0.dll and selected from the Windows UI language.

#include <string>
#include <cstdint>

enum class BlueCrashLanguage
{
    English,
    SimplifiedChinese,
    TraditionalChinese,
    Japanese,
    Korean,
    Russian,
    French,
    German
};

struct BlueCrashLocalizedText
{
    std::wstring title;
    std::wstring intro;

    std::wstring reason;
    std::wstring file;
    std::wstring function;
    std::wstring line;

    std::wstring exceptionCode;
    std::wstring exceptionAddress;

    std::wstring crashLog;
    std::wstring minidump;

    std::wstring pressExit;
    std::wstring recentLog,moduleHeader,navigation,noLogs,unavailableLog,unavailableModules,originalReason;
};

namespace BlueCrashLocalization
{
    BlueCrashLanguage DetectSystemLanguage();
    const BlueCrashLocalizedText& GetText();
    const BlueCrashLocalizedText& GetText(BlueCrashLanguage language);
    const std::wstring& GetReasonText(const char* reason,uint32_t exceptionCode,BlueCrashLanguage language);
    const std::wstring& GetReasonText(const char* reason,uint32_t exceptionCode);
}
