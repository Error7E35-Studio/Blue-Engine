// Copyright (c) 2026 Error7E35 Studio (Blue Engine contributions).
// See the repository LICENSE.txt for Blue Engine licensing terms.

#include "BridgeExport.h"
#include "BlueTier0Binding.h"

#include <algorithm>
#include <cerrno>
#include <climits>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <utility>
#include <vector>

// 此声明仅用于 Bridge 内部的 Source ABI 适配。
// Keep this Source ABI declaration inside Bridge.
//
// 虚函数顺序必须与 SDK 的 ICommandLine 一致。
// Virtual function order must match the SDK.
//
// 不添加虚析构函数，否则虚函数表位置会变化。
// Do not add a virtual destructor: it changes the ABI.
class ICommandLine
{
public:
    virtual void CreateCmdLine(const char* commandLine) = 0;
    virtual void CreateCmdLine(int argc, char** argv) = 0;

    virtual const char* GetCmdLine() const = 0;

    virtual const char* CheckParm(
        const char* name,
        const char** value = nullptr) const = 0;

    virtual void RemoveParm(const char* name) = 0;
    virtual void AppendParm(
        const char* name,
        const char* values) = 0;

    virtual const char* ParmValue(
        const char* name,
        const char* defaultValue = nullptr) const = 0;

    virtual int ParmValue(
        const char* name,
        int defaultValue) const = 0;

    virtual float ParmValue(
        const char* name,
        float defaultValue) const = 0;

    virtual int ParmCount() const = 0;
    virtual int FindParm(const char* name) const = 0;
    virtual const char* GetParm(int index) const = 0;

    virtual void SetParm(int index, const char* value) = 0;

    virtual const char* ParmValueByIndex(
        int index,
        const char* defaultValue = nullptr) const = 0;

    virtual bool HasParm(const char* name) const = 0;
    virtual const char** GetParms() const = 0;

    virtual void CreateCmdLine1(
        const char* commandLine,
        bool parseParameterFiles) = 0;

    virtual void CreateCmdLine1(
        int argc,
        char** argv,
        bool parseParameterFiles) = 0;
};

namespace
{
    using Arguments = std::vector<std::string>;

    bool IsSpace(char ch)
    {
        return ch == ' ' || ch == '\t' ||
            ch == '\r' || ch == '\n';
    }

    bool EqualParameter(const char* left, const char* right)
    {
        return left && right && _stricmp(left, right) == 0;
    }

    // 数值形式的负数可以作为参数值。
    // Negative numbers can be parameter values.
    bool IsParameterBoundary(const std::string& value)
    {
        if (value.empty())
            return false;

        if (value[0] != '-' && value[0] != '+')
            return false;

        if (value.size() > 1)
        {
            char* end = nullptr;
            std::strtod(value.c_str(), &end);

            if (end != value.c_str() && *end == '\0')
                return false;
        }

        return true;
    }

    // 解析引号和引号前的反斜杠，保留空字符串参数。
    // Parse quotes and preceding backslashes; preserve empty arguments.
    Arguments ParseArguments(const char* text)
    {
        Arguments result;

        if (!text)
            return result;

        const char* cursor = text;

        while (*cursor)
        {
            while (IsSpace(*cursor))
                ++cursor;

            if (!*cursor)
                break;

            std::string argument;
            bool quoted = false;

            while (*cursor)
            {
                if (!quoted && IsSpace(*cursor))
                    break;

                if (*cursor == '\\')
                {
                    size_t slashCount = 0;

                    while (*cursor == '\\')
                    {
                        ++slashCount;
                        ++cursor;
                    }

                    if (*cursor == '"')
                    {
                        argument.append(slashCount / 2, '\\');

                        if ((slashCount & 1u) != 0)
                        {
                            argument.push_back('"');
                            ++cursor;
                        }
                        else
                        {
                            quoted = !quoted;
                            ++cursor;
                        }
                    }
                    else
                    {
                        argument.append(slashCount, '\\');
                    }

                    continue;
                }

                if (*cursor == '"')
                {
                    quoted = !quoted;
                    ++cursor;
                    continue;
                }

                argument.push_back(*cursor);
                ++cursor;
            }

            result.emplace_back(std::move(argument));
        }

        return result;
    }

    // 重建命令行时转义引号及结尾反斜杠。
    // Escape quotes and trailing backslashes when rebuilding the line.
    std::string QuoteArgument(const std::string& argument)
    {
        std::string result = "\"";
        size_t slashCount = 0;

        for (const char ch : argument)
        {
            if (ch == '\\')
            {
                ++slashCount;
                continue;
            }

            if (ch == '"')
            {
                result.append(slashCount * 2 + 1, '\\');
                result.push_back('"');
            }
            else
            {
                result.append(slashCount, '\\');
                result.push_back(ch);
            }

            slashCount = 0;
        }

        result.append(slashCount * 2, '\\');
        result.push_back('"');
        return result;
    }

    std::string ReadProcessCommandLine()
    {
        const wchar_t* wide = GetCommandLineW();

        const int required = WideCharToMultiByte(
            CP_UTF8, 0, wide, -1, nullptr, 0, nullptr, nullptr);

        if (required <= 0)
            BlueTier0Binding::Fail("Unable to read the process command line.");

        std::string result(static_cast<size_t>(required), '\0');

        if (!WideCharToMultiByte(
            CP_UTF8, 0, wide, -1,
            result.data(), required, nullptr, nullptr))
        {
            BlueTier0Binding::Fail("Unable to convert the process command line.");
        }

        result.pop_back();
        return result;
    }

    // 展开 @文件；限制深度与参数总量，阻止递归文件无限展开。
    // Expand @files with bounded recursion and argument counts.
    void ExpandArguments(
        const Arguments& input,
        Arguments& output,
        unsigned depth)
    {
        constexpr unsigned maxDepth = 16;
        constexpr size_t maxArguments = 65536;
        constexpr size_t maxFileBytes = 4 * 1024 * 1024;

        if (depth > maxDepth)
            BlueTier0Binding::Fail("Command-line parameter files recurse too deeply.");

        for (const std::string& argument : input)
        {
            if (argument.size() > 1 && argument[0] == '@')
            {
                const std::string filename = argument.substr(1);

                std::ifstream stream(
                    std::filesystem::u8path(filename),
                    std::ios::binary | std::ios::ate);

                if (!stream)
                    BlueTier0Binding::Fail("Unable to open a command-line parameter file.");

                const auto length = stream.tellg();

                if (length < 0 ||
                    static_cast<unsigned long long>(length) > maxFileBytes)
                {
                    BlueTier0Binding::Fail("Invalid command-line parameter file size.");
                }

                std::string text(static_cast<size_t>(length), '\0');
                stream.seekg(0, std::ios::beg);

                if (!text.empty() &&
                    !stream.read(
                        text.data(),
                        static_cast<std::streamsize>(text.size())))
                {
                    BlueTier0Binding::Fail("Unable to read a command-line parameter file.");
                }

                // 支持 UTF-8 BOM。
                // Accept a UTF-8 BOM.
                if (text.size() >= 3 &&
                    static_cast<unsigned char>(text[0]) == 0xef &&
                    static_cast<unsigned char>(text[1]) == 0xbb &&
                    static_cast<unsigned char>(text[2]) == 0xbf)
                {
                    text.erase(0, 3);
                }

                if (text.find('\0') != std::string::npos)
                    BlueTier0Binding::Fail("A parameter file contains an embedded NUL.");

                ExpandArguments(
                    ParseArguments(text.c_str()), output, depth + 1);
            }
            else
            {
                if (output.size() >= maxArguments)
                    BlueTier0Binding::Fail("Too many command-line arguments.");

                output.push_back(argument);
            }
        }
    }

    class SourceCommandLine final : public ICommandLine
    {
    public:
        SourceCommandLine()
        {
            const std::string commandLine = ReadProcessCommandLine();
            CreateCmdLine1(commandLine.c_str(), true);
        }

        void CreateCmdLine(const char* text) override
        {
            CreateCmdLine1(text, true);
        }

        void CreateCmdLine(int argc, char** argv) override
        {
            CreateCmdLine1(argc, argv, true);
        }

        const char* GetCmdLine() const override
        {
            return m_commandLine.c_str();
        }

        const char* CheckParm(
            const char* name,
            const char** value) const override
        {
            if (value)
                *value = nullptr;

            const int index = FindParm(name);

            if (index == 0)
                return nullptr;

            if (value)
                *value = ParmValueByIndex(index, nullptr);

            return m_arguments[static_cast<size_t>(index)].c_str();
        }

        void RemoveParm(const char* name) override
        {
            if (!name || !*name)
                return;

            for (size_t index = 1; index < m_arguments.size();)
            {
                if (!EqualParameter(m_arguments[index].c_str(), name))
                {
                    ++index;
                    continue;
                }

                size_t end = index + 1;

                while (end < m_arguments.size() &&
                    !IsParameterBoundary(m_arguments[end]))
                {
                    ++end;
                }

                m_arguments.erase(
                    m_arguments.begin() + static_cast<ptrdiff_t>(index),
                    m_arguments.begin() + static_cast<ptrdiff_t>(end));
            }

            Rebuild();
        }

        void AppendParm(const char* name, const char* values) override
        {
            if (!name || !*name)
                return;

            // 先复制，允许参数来自本对象返回的字符串。
            // Copy first: inputs may point into this object.
            const std::string savedName(name);
            Arguments savedValues = ParseArguments(values);

            RemoveParm(savedName.c_str());
            m_arguments.push_back(savedName);

            for (std::string& value : savedValues)
                m_arguments.emplace_back(std::move(value));

            Rebuild();
        }

        const char* ParmValue(
            const char* name,
            const char* defaultValue) const override
        {
            const int index = FindParm(name);

            return index == 0
                ? defaultValue
                : ParmValueByIndex(index, defaultValue);
        }

        int ParmValue(const char* name, int defaultValue) const override
        {
            const char* text = ParmValue(name, static_cast<const char*>(nullptr));

            if (!text)
                return defaultValue;

            errno = 0;
            char* end = nullptr;
            const long value = std::strtol(text, &end, 10);

            if (end == text || *end != '\0' ||
                errno == ERANGE || value < INT_MIN || value > INT_MAX)
            {
                return defaultValue;
            }

            return static_cast<int>(value);
        }

        float ParmValue(const char* name, float defaultValue) const override
        {
            const char* text = ParmValue(name, static_cast<const char*>(nullptr));

            if (!text)
                return defaultValue;

            errno = 0;
            char* end = nullptr;
            const float value = std::strtof(text, &end);

            return end == text || *end != '\0' || errno == ERANGE
                ? defaultValue
                : value;
        }

        int ParmCount() const override
        {
            return static_cast<int>(m_arguments.size());
        }

        int FindParm(const char* name) const override
        {
            if (!name || !*name)
                return 0;

            // 索引 0 是程序名；SDK 使用 0 表示未找到。
            // Index zero is the executable; zero also means not found.
            for (size_t index = 1; index < m_arguments.size(); ++index)
            {
                if (EqualParameter(m_arguments[index].c_str(), name))
                    return static_cast<int>(index);
            }

            return 0;
        }

        const char* GetParm(int index) const override
        {
            if (index < 0 ||
                static_cast<size_t>(index) >= m_arguments.size())
            {
                return "";
            }

            return m_arguments[static_cast<size_t>(index)].c_str();
        }

        void SetParm(int index, const char* value) override
        {
            if (index < 0 ||
                static_cast<size_t>(index) >= m_arguments.size())
            {
                return;
            }

            const std::string copy = value ? value : "";
            m_arguments[static_cast<size_t>(index)] = copy;
            Rebuild();
        }

        const char* ParmValueByIndex(
            int index,
            const char* defaultValue) const override
        {
            if (index <= 0)
                return defaultValue;

            const size_t next = static_cast<size_t>(index) + 1;

            if (next >= m_arguments.size() ||
                IsParameterBoundary(m_arguments[next]))
            {
                return defaultValue;
            }

            return m_arguments[next].c_str();
        }

        bool HasParm(const char* name) const override
        {
            return FindParm(name) != 0;
        }

        const char** GetParms() const override
        {
            return m_pointers.data();
        }

        void CreateCmdLine1(
            const char* text,
            bool parseParameterFiles) override
        {
            Assign(ParseArguments(text), parseParameterFiles);
        }

        void CreateCmdLine1(
            int argc,
            char** argv,
            bool parseParameterFiles) override
        {
            Arguments arguments;

            if (argc > 0 && argv)
            {
                arguments.reserve(static_cast<size_t>(argc));

                for (int index = 0; index < argc; ++index)
                    arguments.emplace_back(argv[index] ? argv[index] : "");
            }

            Assign(std::move(arguments), parseParameterFiles);
        }

    private:
        void Assign(Arguments arguments, bool expandFiles)
        {
            if (arguments.empty())
                arguments.emplace_back("");

            if (expandFiles)
            {
                Arguments expanded;
                expanded.push_back(arguments.front());

                Arguments tail(
                    arguments.begin() + 1,
                    arguments.end());

                ExpandArguments(tail, expanded, 0);
                arguments = std::move(expanded);
            }

            m_arguments = std::move(arguments);
            Rebuild();
        }

        void Rebuild()
        {
            m_commandLine.clear();
            m_pointers.clear();
            m_pointers.reserve(m_arguments.size() + 1);

            for (const std::string& argument : m_arguments)
            {
                if (!m_commandLine.empty())
                    m_commandLine.push_back(' ');

                m_commandLine += QuoteArgument(argument);
                m_pointers.push_back(argument.c_str());
            }

            m_pointers.push_back(nullptr);
        }

        Arguments m_arguments;
        std::string m_commandLine;
        mutable std::vector<const char*> m_pointers;
    };

    SourceCommandLine& CommandLineInstance()
    {
        static SourceCommandLine instance;
        return instance;
    }
}

#if defined(_M_IX86) && !defined(BLUE_BRIDGE_STATIC)
#pragma comment(linker, "/EXPORT:CommandLine_Tier0=_CommandLine_Tier0")
#pragma comment(linker, "/EXPORT:HushAsserts=_HushAsserts")
#endif

extern "C" BLUE_BRIDGE_API ICommandLine* __cdecl CommandLine_Tier0()
{
    return &CommandLineInstance();
}

extern "C" BLUE_BRIDGE_API bool __cdecl HushAsserts()
{
    // 安静断言由启动参数控制；不禁用致命错误处理。
    // Quiet assertions are controlled by a launch option.
    return CommandLineInstance().HasParm("-hushasserts");
}