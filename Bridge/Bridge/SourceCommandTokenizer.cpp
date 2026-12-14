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

#include <cstring>

#include "tier1/characterset.h"
#include "tier1/convar.h"

characterset_t* CCommand::DefaultBreakSet()
{
    static characterset_t characters = []()
        {
            characterset_t result{};

            for (const char* p = "{}()':"; *p; ++p)
                result.set[static_cast<unsigned char>(*p)] = 1;

            return result;
        }();

    return &characters;
}

CCommand::CCommand()
{
    Reset();
}

void CCommand::Reset()
{
    m_nArgc = 0;
    m_nArgv0Size = 0;
    m_pArgSBuffer[0] = '\0';
    m_pArgvBuffer[0] = '\0';

    for (int i = 0; i < COMMAND_MAX_ARGC; ++i)
        m_ppArgv[i] = nullptr;
}

bool CCommand::Tokenize(
    const char* command,
    characterset_t* breakSet)
{
    Reset();

    if (!command)
        return false;

    // 与 SDK 原始 Tokenize 的输入长度限制保持一致。
    // Match the SDK tokenizer's input-length limit.
    size_t length = 0;

    while (length < COMMAND_MAX_LENGTH && command[length])
        ++length;

    if (length >= COMMAND_MAX_LENGTH - 1)
        return false;

    std::memcpy(m_pArgSBuffer, command, length + 1);

    if (!breakSet)
        breakSet = DefaultBreakSet();

    size_t position = 0;
    size_t used = 0;

    while (position < length)
    {
        while (position < length &&
            static_cast<unsigned char>(
                m_pArgSBuffer[position]) <= ' ')
        {
            ++position;
        }

        if (position == length)
            break;

        if (m_pArgSBuffer[position] == '/' &&
            position + 1 < length &&
            m_pArgSBuffer[position + 1] == '/')
        {
            break;
        }

        if (m_nArgc >= COMMAND_MAX_ARGC)
        {
            Reset();
            return false;
        }

        const size_t tokenStart = position;
        const size_t outputStart = used;

        // ArgS 保留第二个参数开始处的原始文本，包括引号。
        // Preserve the original argument tail, including quotes.
        if (m_nArgc == 1)
            m_nArgv0Size = static_cast<int>(tokenStart);

        if (m_pArgSBuffer[position] == '"')
        {
            ++position;
            bool closed = false;

            while (position < length)
            {
                const char ch = m_pArgSBuffer[position++];

                if (ch == '"')
                {
                    closed = true;
                    break;
                }

                if (used + 1 >= COMMAND_MAX_LENGTH)
                {
                    Reset();
                    return false;
                }

                m_pArgvBuffer[used++] = ch;
            }

            // 不把未闭合引号的输入当成有效命令。
            // Reject unterminated quoted input.
            if (!closed)
            {
                Reset();
                return false;
            }
        }
        else
        {
            const unsigned char first =
                static_cast<unsigned char>(
                    m_pArgSBuffer[position]);

            if (breakSet->set[first])
            {
                if (used + 1 >= COMMAND_MAX_LENGTH)
                {
                    Reset();
                    return false;
                }

                m_pArgvBuffer[used++] =
                    m_pArgSBuffer[position++];
            }
            else
            {
                while (position < length)
                {
                    const unsigned char ch =
                        static_cast<unsigned char>(
                            m_pArgSBuffer[position]);

                    if (ch <= ' ' ||
                        ch == '"' ||
                        breakSet->set[ch])
                    {
                        break;
                    }

                    if (used + 1 >= COMMAND_MAX_LENGTH)
                    {
                        Reset();
                        return false;
                    }

                    m_pArgvBuffer[used++] =
                        m_pArgSBuffer[position++];
                }
            }
        }

        if (used >= COMMAND_MAX_LENGTH)
        {
            Reset();
            return false;
        }

        m_pArgvBuffer[used++] = '\0';
        m_ppArgv[m_nArgc++] =
            m_pArgvBuffer + outputStart;
    }

    return true;
}