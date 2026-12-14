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

#include "BlueTier0Binding.h"

#include "tier1/convar.h"
#include "icvar.h"
#include "SourceServerCommandContext.h"

ICvar* BlueBridge_GetCvarInterface();

namespace
{
    void Report(BlueTier0LogLevel level, const char* message)
    {
        BlueTier0Binding::Get().WriteText(
            level, "ServerCommands", message);
    }

    bool CheatsAllowed(ICvar& registry)
    {
        const ConVar* cheats = registry.FindVar("sv_cheats");
        return cheats && cheats->GetBool();
    }

    bool CanExecute(ICvar& registry, ConCommandBase& entry)
    {
        if (entry.IsFlagSet(FCVAR_CHEAT) &&
            !CheatsAllowed(registry))
        {
            Report(
                BlueTier0LogLevel::Warning,
                "Command/Cvar requires sv_cheats 1.");

            return false;
        }

        return true;
    }
}

// 该入口只接受本地服务端队列。
// 不得直接用于执行来自客户端或网络的数据。
// This executor is for the trusted local server queue.
// Do not expose it directly to client/network input.
bool __cdecl BlueBridge_ExecuteServerConsoleCommand(
    void* context,
    const char* text)
{
    ICvar* registry = BlueBridge_GetCvarInterface();

    if (!registry)
    {
        Report(
            BlueTier0LogLevel::Error,
            "Cvar provider is unavailable.");

        return false;
    }

    CCommand arguments;

    if (!arguments.Tokenize(text))
    {
        Report(
            BlueTier0LogLevel::Warning,
            "Unable to tokenize server command.");

        return false;
    }

    if (arguments.ArgC() == 0)
        return true;

    bool handled = false;

    const bool hostResult = BlueBridge_ExecuteHostServerCommand(
        context, arguments, handled);

    if (handled)
        return hostResult;

    if (ConCommand* command =
        registry->FindCommand(arguments.Arg(0)))
    {
        if (!CanExecute(*registry, *command))
            return false;

        // 通过对象的真实虚函数分发，支持 SDK 的回调形式。
        // Dispatch through the command object's actual virtual method.
        command->Dispatch(arguments);
        return true;
    }

    ConVar* variable = registry->FindVar(arguments.Arg(0));

    if (!variable)
    {
        Report(
            BlueTier0LogLevel::Warning,
            "Unknown server command or Cvar.");

        return false;
    }

    if (arguments.ArgC() == 1)
    {
        // 受保护变量不输出原始值。
        // Do not print protected variable contents.
        if (variable->IsFlagSet(FCVAR_PROTECTED))
        {
            registry->ConsolePrintf(
                "%s = <protected>\n",
                variable->GetName());
        }
        else if (variable->IsFlagSet(FCVAR_NEVER_AS_STRING))
        {
            registry->ConsolePrintf(
                "%s = %g\n",
                variable->GetName(),
                static_cast<double>(variable->GetFloat()));
        }
        else
        {
            registry->ConsolePrintf(
                "%s = \"%s\"\n",
                variable->GetName(),
                variable->GetString());
        }

        return true;
    }

    if (!CanExecute(*registry, *variable))
        return false;

    // 参数包含空格时要求使用引号，避免静默丢失后续参数。
    // Require quotes around values containing spaces.
    if (arguments.ArgC() != 2)
    {
        Report(
            BlueTier0LogLevel::Warning,
            "Cvar assignment expects one value; "
            "quote values containing spaces.");

        return false;
    }

    variable->SetValue(arguments.Arg(1));
    return true;
}