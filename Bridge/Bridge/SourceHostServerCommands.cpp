// Copyright (c) 2026 Error7E35 Studio (Blue Engine contributions).
// See the repository LICENSE.txt for Blue Engine licensing terms.

#ifdef _UNICODE
#undef _UNICODE
#endif

#ifdef UNICODE
#undef UNICODE
#endif

#ifndef COMPILER_MSVC
#define COMPILER_MSVC 1
#endif

#if defined(_M_X64)
#ifndef COMPILER_MSVC64
#define COMPILER_MSVC64 1
#endif
#ifndef PLATFORM_64BITS
#define PLATFORM_64BITS 1
#endif
#endif

#include "SourceServerCommandContext.h"
#include "BlueTier0Binding.h"

#include <cstring>
#include <vector>

#include "tier1/convar.h"

ICvar* BlueBridge_GetCvarInterface();

namespace
{
    void Print(BlueTier0LogLevel level, const char* text)
    {
        BlueTier0Binding::Get().WriteText(
            level, "ServerCommands", text);
    }

    std::string LowerAscii(const char* text)
    {
        std::string result = text ? text : "";

        for (char& ch : result)
        {
            if (ch >= 'A' && ch <= 'Z')
                ch = static_cast<char>(ch - 'A' + 'a');
        }

        return result;
    }

    bool ConfigPath(const char* input, std::string& output)
    {
        output = input ? input : "";

        if (output.empty() || output.size() > 1024)
            return false;

        for (char& ch : output)
        {
            if (ch == '\\')
                ch = '/';
        }

        if (output.front() == '/' || output.back() == '/')
            return false;

        size_t start = 0;

        while (start < output.size())
        {
            const size_t end = output.find('/', start);
            const size_t length =
                end == std::string::npos
                ? output.size() - start
                : end - start;

            const std::string component =
                output.substr(start, length);

            if (component.empty() ||
                component == "." ||
                component == "..")
            {
                return false;
            }

            for (unsigned char ch : component)
            {
                if (ch < 32 ||
                    ch == ':' || ch == '"' ||
                    ch == '<' || ch == '>' ||
                    ch == '|' || ch == '*' || ch == '?')
                {
                    return false;
                }
            }

            if (end == std::string::npos)
                break;

            start = end + 1;
        }

        const size_t slash = output.find_last_of('/');
        const size_t dot = output.find_last_of('.');

        if (dot == std::string::npos ||
            (slash != std::string::npos && dot < slash))
        {
            output += ".cfg";
        }

        // exec 的逻辑目录是 cfg。
        // Resolve exec paths relative to cfg.
        output.insert(0, "cfg/");
        return true;
    }

    bool ExecuteConfig(
        BlueSource::ServerCommandContext& context,
        const char* name)
    {
        std::string path;

        if (!ConfigPath(name, path))
        {
            Print(
                BlueTier0LogLevel::Warning,
                "exec: invalid configuration path.");
            return false;
        }

        std::vector<uint8_t> bytes;
        std::string source;
        std::string error;

        if (!context.content.ReadFile(
            path, bytes, source, error))
        {
            Print(BlueTier0LogLevel::Warning, error.c_str());
            return false;
        }

        if (bytes.size() > 1024 * 1024)
        {
            Print(
                BlueTier0LogLevel::Warning,
                "exec: configuration exceeds 1 MiB.");
            return false;
        }

        if (bytes.empty())
            return true;

        size_t offset = 0;

        // 接受 UTF-8 BOM，不把 BOM 当成命令名的一部分。
        // Skip an optional UTF-8 BOM.
        if (bytes.size() >= 3 &&
            bytes[0] == 0xEF &&
            bytes[1] == 0xBB &&
            bytes[2] == 0xBF)
        {
            offset = 3;
        }

        const char* begin =
            reinterpret_cast<const char*>(bytes.data() + offset);

        size_t length = bytes.size() - offset;

        // 接受单个尾部 NUL，拒绝中间夹杂的二进制数据。
        // Allow one trailing NUL, reject embedded NULs.
        if (length && begin[length - 1] == '\0')
            --length;

        if (std::memchr(begin, '\0', length))
        {
            Print(
                BlueTier0LogLevel::Warning,
                "exec: embedded NUL data rejected.");
            return false;
        }

        std::string script(begin, length);
        script.push_back('\n');

        // 插到剩余命令之前，保持 exec 的执行顺序。
        // Execute the script before the remaining command buffer.
        if (!context.queue.Insert(script.c_str()))
        {
            Print(
                BlueTier0LogLevel::Warning,
                "exec: command buffer capacity exceeded.");
            return false;
        }

        Print(BlueTier0LogLevel::Info, path.c_str());
        return true;
    }

    bool ValidAliasName(const std::string& name)
    {
        if (name.empty() || name.size() > 63)
            return false;

        for (unsigned char ch : name)
        {
            if (ch <= ' ' ||
                ch == '"' || ch == ';' ||
                ch == '/' || ch == '\\' ||
                ch == '{' || ch == '}' ||
                ch == '(' || ch == ')' ||
                ch == '\'' || ch == ':')
            {
                return false;
            }
        }

        return name != "exec" &&
            name != "echo" &&
            name != "alias";
    }
}

bool BlueBridge_ExecuteHostServerCommand(
    void* rawContext,
    const CCommand& arguments,
    bool& handled)
{
    handled = false;

    if (arguments.ArgC() == 0)
        return true;

    const std::string name = LowerAscii(arguments.Arg(0));

    if (name == "echo")
    {
        handled = true;

        std::string message;

        for (int i = 1; i < arguments.ArgC(); ++i)
        {
            if (i > 1)
                message.push_back(' ');

            message += arguments.Arg(i);
        }

        Print(BlueTier0LogLevel::Info, message.c_str());
        return true;
    }

    auto* context =
        static_cast<BlueSource::ServerCommandContext*>(rawContext);

    if (name == "exec" || name == "alias")
    {
        handled = true;

        if (!context)
        {
            Print(
                BlueTier0LogLevel::Warning,
                "Host command context is not bound.");
            return false;
        }
    }

    if (name == "exec")
    {
        if (arguments.ArgC() != 2)
        {
            Print(
                BlueTier0LogLevel::Warning,
                "Usage: exec <filename>");
            return false;
        }

        return ExecuteConfig(*context, arguments.Arg(1));
    }

    if (name == "alias")
    {
        if (arguments.ArgC() == 1)
        {
            for (const auto& entry : context->aliases)
            {
                const std::string line =
                    entry.first + " : " + entry.second;

                Print(BlueTier0LogLevel::Info, line.c_str());
            }

            return true;
        }

        const std::string aliasName =
            LowerAscii(arguments.Arg(1));

        if (!ValidAliasName(aliasName))
            return false;

        if (arguments.ArgC() == 2)
        {
            const auto it = context->aliases.find(aliasName);

            if (it == context->aliases.end())
                return false;

            Print(BlueTier0LogLevel::Info, it->second.c_str());
            return true;
        }

        // 当前要求别名正文为一个参数，包含空格时使用引号。
        // Require one body argument; quote bodies containing spaces.
        if (arguments.ArgC() != 3)
        {
            Print(
                BlueTier0LogLevel::Warning,
                "Usage: alias <name> \"command body\"");
            return false;
        }

        ICvar* registry = BlueBridge_GetCvarInterface();

        if (!registry || registry->FindCommandBase(aliasName.c_str()))
        {
            Print(
                BlueTier0LogLevel::Warning,
                "Alias conflicts with a registered command/Cvar.");
            return false;
        }

        if (context->aliases.find(aliasName) == context->aliases.end() &&
            context->aliases.size() >= 1024)
        {
            return false;
        }

        context->aliases[aliasName] = arguments.Arg(2);
        return true;
    }

    if (context)
    {
        const auto it = context->aliases.find(name);

        if (it != context->aliases.end())
        {
            handled = true;

            std::string expansion = it->second;
            expansion.push_back('\n');

            return context->queue.Insert(expansion.c_str());
        }
    }

    return true;
}