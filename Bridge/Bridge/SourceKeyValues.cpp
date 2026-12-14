// Copyright (c) 2026 Error7E35 Studio (Blue Engine contributions).
// See the repository LICENSE.txt for Blue Engine licensing terms.

#include "SourceKeyValues.h"

#include <cstddef>
#include <exception>
#include <stdexcept>
#include <utility>

namespace BlueSource
{
    namespace
    {
        unsigned char LowerAscii(unsigned char c) noexcept
        {
            if (c >= 'A' && c <= 'Z')
                return static_cast<unsigned char>(c + ('a' - 'A'));

            return c;
        }

        bool IsSpace(char c) noexcept
        {
            return c == ' ' ||
                c == '\t' ||
                c == '\r' ||
                c == '\n' ||
                c == '\f' ||
                c == '\v';
        }

        enum class TokenKind
        {
            End,
            Word,
            Open,
            Close,
            Condition
        };

        struct Token
        {
            TokenKind kind = TokenKind::End;
            std::string text;
            std::size_t line = 1;
        };

        class Parser
        {
        public:
            explicit Parser(std::string_view text)
                : m_text(text)
            {
                // UTF-8 BOM。
                if (m_text.size() >= 3 &&
                    static_cast<unsigned char>(m_text[0]) == 0xef &&
                    static_cast<unsigned char>(m_text[1]) == 0xbb &&
                    static_cast<unsigned char>(m_text[2]) == 0xbf)
                {
                    m_position = 3;
                }
            }

            KeyValuesDocument Parse()
            {
                if (m_text.size() > MaxTextBytes)
                    Error(1, "input exceeds the 8 MiB limit");

                // 不将嵌入 NUL 当成正常文件结尾。
                if (m_text.find('\0') != std::string_view::npos)
                    Error(1, "embedded NUL byte");

                KeyValuesDocument document;
                Advance();
                ParseList(document.roots, false, 0);
                return document;
            }

        private:
            static constexpr std::size_t MaxTextBytes =
                8u * 1024u * 1024u;
            static constexpr std::size_t MaxNodes = 65536;
            static constexpr unsigned MaxDepth = 64;

            [[noreturn]] static void Error(
                std::size_t line,
                const char* message)
            {
                throw std::runtime_error(
                    "KeyValues line " + std::to_string(line) +
                    ": " + message);
            }

            char Take()
            {
                const char c = m_text[m_position++];
                if (c == '\n')
                    ++m_line;
                return c;
            }

            bool StartsComment() const
            {
                return m_position + 1 < m_text.size() &&
                    m_text[m_position] == '/' &&
                    m_text[m_position + 1] == '/';
            }

            void SkipTrivia()
            {
                for (;;)
                {
                    while (m_position < m_text.size() &&
                        IsSpace(m_text[m_position]))
                    {
                        Take();
                    }

                    if (!StartsComment())
                        return;

                    while (m_position < m_text.size() &&
                        m_text[m_position] != '\n')
                    {
                        Take();
                    }
                }
            }

            Token ReadToken()
            {
                SkipTrivia();

                Token result;
                result.line = m_line;

                if (m_position == m_text.size())
                    return result;

                const char first = Take();

                if (first == '{')
                {
                    result.kind = TokenKind::Open;
                    return result;
                }

                if (first == '}')
                {
                    result.kind = TokenKind::Close;
                    return result;
                }

                if (first == '"')
                {
                    result.kind = TokenKind::Word;

                    while (m_position < m_text.size())
                    {
                        const char c = Take();

                        if (c == '"')
                            return result;

                        // 与 SDK 默认配置一致：
                        // 反斜杠不被解释为转义字符。
                        result.text.push_back(c);
                    }

                    Error(result.line, "unterminated quoted string");
                }

                if (first == '[')
                {
                    result.kind = TokenKind::Condition;
                    result.text.push_back(first);

                    while (m_position < m_text.size())
                    {
                        const char c = Take();

                        if (c == '\r' || c == '\n')
                            Error(result.line, "unterminated condition");

                        result.text.push_back(c);

                        if (c == ']')
                            return result;
                    }

                    Error(result.line, "unterminated condition");
                }

                result.kind = TokenKind::Word;
                result.text.push_back(first);

                while (m_position < m_text.size())
                {
                    const char c = m_text[m_position];

                    if (IsSpace(c) || c == '{' || c == '}' ||
                        c == '"' || c == '[' || StartsComment())
                    {
                        break;
                    }

                    result.text.push_back(Take());
                }

                return result;
            }

            void Advance()
            {
                m_current = ReadToken();
            }

            void ParseList(
                std::vector<KeyValuesNode>& nodes,
                bool insideBlock,
                unsigned depth)
            {
                if (depth > MaxDepth)
                    Error(m_current.line, "nesting exceeds 64 levels");

                for (;;)
                {
                    if (m_current.kind == TokenKind::End)
                    {
                        if (insideBlock)
                            Error(m_current.line, "missing closing brace");

                        return;
                    }

                    if (m_current.kind == TokenKind::Close)
                    {
                        if (!insideBlock)
                            Error(m_current.line, "unexpected closing brace");

                        Advance();
                        return;
                    }

                    if (m_current.kind != TokenKind::Word)
                        Error(m_current.line, "expected a key");

                    if (++m_nodeCount > MaxNodes)
                        Error(m_current.line, "too many nodes");

                    KeyValuesNode node;
                    node.key = std::move(m_current.text);
                    Advance();

                    if (m_current.kind == TokenKind::Open)
                    {
                        node.isBlock = true;
                        Advance();
                        ParseList(node.children, true, depth + 1);
                    }
                    else if (m_current.kind == TokenKind::Word)
                    {
                        node.value = std::move(m_current.text);
                        Advance();
                    }
                    else
                    {
                        Error(
                            m_current.line,
                            "expected a value or opening brace");
                    }

                    // 条件位于键值对或块之后。
                    // 例如 "$basetexture" "brick/wall" [$WIN32]
                    if (m_current.kind == TokenKind::Condition)
                    {
                        node.condition = std::move(m_current.text);
                        Advance();
                    }

                    nodes.push_back(std::move(node));
                }
            }

            std::string_view m_text;
            std::size_t m_position = 0;
            std::size_t m_line = 1;
            std::size_t m_nodeCount = 0;
            Token m_current;
        };
    }

    bool KeyValuesNameEquals(
        std::string_view left,
        std::string_view right) noexcept
    {
        if (left.size() != right.size())
            return false;

        for (std::size_t i = 0; i < left.size(); ++i)
        {
            if (LowerAscii(static_cast<unsigned char>(left[i])) !=
                LowerAscii(static_cast<unsigned char>(right[i])))
            {
                return false;
            }
        }

        return true;
    }

    const KeyValuesNode* KeyValuesNode::Find(
        std::string_view name) const
    {
        for (const KeyValuesNode& child : children)
        {
            if (KeyValuesNameEquals(child.key, name))
                return &child;
        }

        return nullptr;
    }

    const KeyValuesNode* KeyValuesDocument::Find(
        std::string_view name) const
    {
        for (const KeyValuesNode& node : roots)
        {
            if (KeyValuesNameEquals(node.key, name))
                return &node;
        }

        return nullptr;
    }

    bool ParseKeyValues(
        std::string_view text,
        KeyValuesDocument& output,
        std::string& error)
    {
        try
        {
            Parser parser(text);
            KeyValuesDocument parsed = parser.Parse();

            output = std::move(parsed);
            error.clear();
            return true;
        }
        catch (const std::exception& exception)
        {
            error = exception.what();
            return false;
        }
    }
}