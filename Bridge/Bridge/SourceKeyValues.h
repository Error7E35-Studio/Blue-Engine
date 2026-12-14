// Copyright (c) 2026 Error7E35 Studio (Blue Engine contributions).
// See the repository LICENSE.txt for Blue Engine licensing terms.

#pragma once

#include <string>
#include <string_view>
#include <vector>

namespace BlueSource
{
    struct KeyValuesNode
    {
        std::string key;
        std::string value;

        // 区分空字符串值与空的 {} 块。
        bool isBlock = false;

        // 保存完整的条件 token，例如 [$WIN32]。
        // 本解析器不判断条件是否成立。
        std::string condition;

        std::vector<KeyValuesNode> children;

        // 只查找直接子节点，键名按 ASCII 忽略大小写。
        // 重复键返回第一个；不会自动筛选条件。
        const KeyValuesNode* Find(std::string_view name) const;
    };

    struct KeyValuesDocument
    {
        std::vector<KeyValuesNode> roots;

        const KeyValuesNode* Find(std::string_view name) const;
    };

    bool KeyValuesNameEquals(
        std::string_view left,
        std::string_view right) noexcept;

    // 输入无需以 '\0' 结尾，解析完成后不保留输入指针。
    // 成功替换 output；失败保留原 output。
    bool ParseKeyValues(
        std::string_view text,
        KeyValuesDocument& output,
        std::string& error);
}