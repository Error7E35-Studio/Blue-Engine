// Copyright (c) 2026 Error7E35 Studio (Blue Engine contributions).
// See the repository LICENSE.txt for Blue Engine licensing terms.

#pragma once

#include <string>
#include <unordered_map>

#include "ContentSystem.h"
#include "SourceServerCommandQueue.h"

class CCommand;

namespace BlueSource
{
    struct ServerCommandContext
    {
        const ContentSystem& content;
        ServerCommandQueue& queue;

        std::unordered_map<std::string, std::string> aliases;

        ServerCommandContext(
            const ContentSystem& contentSystem,
            ServerCommandQueue& commandQueue)
            : content(contentSystem),
            queue(commandQueue)
        {
        }
    };
}

// handled=false 表示交给后续 ConCommand/Cvar 分发。
// handled=false means continue with registered commands/Cvars.
bool BlueBridge_ExecuteHostServerCommand(
    void* context,
    const CCommand& arguments,
    bool& handled);