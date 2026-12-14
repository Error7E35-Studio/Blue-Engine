// Copyright (c) 2026 Error7E35 Studio (Blue Engine contributions).
// See the repository LICENSE.txt for Blue Engine licensing terms.

#pragma once

#include <cstddef>
#include <mutex>
#include <string>

#include "BlueTier0Binding.h"

namespace BlueSource
{
    class ServerCommandQueue final
    {
    public:
        // 返回 true 表示已处理；false 表示执行失败。
        // True means handled; false means execution failed.
        using ExecuteFn = bool(__cdecl*)(
            void* context,
            const char* command);

        bool Bind(ExecuteFn execute, void* context)
        {
            if (!execute || m_execute)
                return false;

            m_execute = execute;
            m_context = context;
            m_ownerThread = BlueTier0Binding::Get().ThreadId();
            return true;
        }

        bool Append(const char* text)
        {
            return Add(text, false);
        }

        bool Insert(const char* text)
        {
            return Add(text, true);
        }

        void Execute()
        {
            if (!m_execute)
            {
                Report("Server command executor is not bound.");
                return;
            }

            if (BlueTier0Binding::Get().ThreadId() != m_ownerThread)
            {
                Report("ServerExecute must run on the host thread.");
                return;
            }

            // 回调可以继续插入命令，但不能递归进入执行循环。
            // Callbacks may enqueue commands without recursively pumping.
            if (m_executing)
                return;

            m_executing = true;

            struct ExecutionGuard
            {
                bool& executing;

                ~ExecutionGuard()
                {
                    executing = false;
                }
            } guard{ m_executing };

            // 限制单次执行量，避免自我追加命令阻塞整个游戏线程。
            // Bound each pump to prevent command loops from hanging the host.
            constexpr size_t commandBudget = 256;

            for (size_t i = 0; i < commandBudget; ++i)
            {
                std::string command;

                if (!Pop(command))
                    return;

                if (command.empty())
                    continue;

                if (command.size() > 510)
                {
                    Report("Server command exceeds the SDK tokenizer limit.");
                    continue;
                }

                if (!m_execute(m_context, command.c_str()))
                    Report("Server command execution failed.");
            }

            // 剩余内容保留，交给下一次宿主执行。
            // Preserve remaining commands for the next host pump.
        }

        void Clear()
        {
            std::lock_guard<std::mutex> lock(m_mutex);
            m_buffer.clear();
        }

    private:
        static void Report(const char* message)
        {
            BlueTier0Binding::Get().WriteText(
                BlueTier0LogLevel::Warning,
                "ServerCommands",
                message);
        }

        bool Add(const char* text, bool insert)
        {
            if (!text)
                return false;

            constexpr size_t maximumBytes = 1024 * 1024;

            // 有界扫描，避免无界地接受错误输入。
            // Bound the scan before allocating.
            size_t length = 0;

            while (length <= maximumBytes && text[length])
                ++length;

            if (length > maximumBytes)
                return false;

            std::lock_guard<std::mutex> lock(m_mutex);

            if (length > maximumBytes - m_buffer.size())
                return false;

            if (insert)
                m_buffer.insert(0, text, length);
            else
                m_buffer.append(text, length);

            return true;
        }

        bool Pop(std::string& output)
        {
            std::lock_guard<std::mutex> lock(m_mutex);

            if (m_buffer.empty())
                return false;

            bool quoted = false;
            size_t commandEnd = m_buffer.size();
            size_t consume = m_buffer.size();

            for (size_t i = 0; i < m_buffer.size(); ++i)
            {
                const char ch = m_buffer[i];

                // 换行始终结束当前命令。
                // A newline terminates the current command.
                if (ch == '\n' || ch == '\r')
                {
                    commandEnd = i;
                    consume = i + 1;

                    if (ch == '\r' &&
                        consume < m_buffer.size() &&
                        m_buffer[consume] == '\n')
                    {
                        ++consume;
                    }

                    break;
                }

                if (ch == '"')
                {
                    quoted = !quoted;
                    continue;
                }

                if (quoted)
                    continue;

                if (ch == ';')
                {
                    commandEnd = i;
                    consume = i + 1;
                    break;
                }

                // 引号外的 // 注释一直持续到行尾。
                // Outside quotes, // comments continue to end of line.
                if (ch == '/' &&
                    i + 1 < m_buffer.size() &&
                    m_buffer[i + 1] == '/')
                {
                    commandEnd = i;

                    const size_t newline =
                        m_buffer.find_first_of("\r\n", i + 2);

                    consume = newline == std::string::npos
                        ? m_buffer.size()
                        : newline + 1;

                    break;
                }
            }

            output = m_buffer.substr(0, commandEnd);
            m_buffer.erase(0, consume);
            return true;
        }

        std::mutex m_mutex;
        std::string m_buffer;

        ExecuteFn m_execute = nullptr;
        void* m_context = nullptr;

        uint32_t m_ownerThread = 0;
        bool m_executing = false;
    };
}