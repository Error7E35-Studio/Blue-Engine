// Copyright (c) 2026 Error7E35 Studio (Blue Engine contributions).
// See the repository LICENSE.txt for Blue Engine licensing terms.

#include "SourceVmtLoader.h"
#include "ContentSystem.h"

#include <charconv>
#include <cmath>
#include <cstdint>
#include <exception>
#include <locale>
#include <sstream>
#include <stdexcept>
#include <utility>

namespace BlueSource
{
    namespace
    {
        char LowerAscii(char c)
        {
            if (c >= 'A' && c <= 'Z')
                return static_cast<char>(c + ('a' - 'A'));

            return c;
        }

        bool IsSpace(char c)
        {
            return c == ' ' || c == '\t' ||
                c == '\r' || c == '\n';
        }

        std::string_view Trim(std::string_view value)
        {
            while (!value.empty() && IsSpace(value.front()))
                value.remove_prefix(1);

            while (!value.empty() && IsSpace(value.back()))
                value.remove_suffix(1);

            return value;
        }

        bool StartsWithIgnoreCase(
            std::string_view text,
            std::string_view prefix)
        {
            return text.size() >= prefix.size() &&
                KeyValuesNameEquals(text.substr(0, prefix.size()), prefix);
        }

        bool EndsWithIgnoreCase(
            std::string_view text,
            std::string_view suffix)
        {
            return text.size() >= suffix.size() &&
                KeyValuesNameEquals(
                    text.substr(text.size() - suffix.size()), suffix);
        }

        [[noreturn]] void VmtError(const std::string& message)
        {
            throw std::runtime_error(message);
        }

        // 这里只处理简单的平台条件。
        // 未识别条件明确报错，不默认为 true。
        bool ConditionEnabled(const std::string& condition)
        {
            if (condition.empty())
                return true;

            std::string_view token = Trim(condition);

            if (token.size() < 3 ||
                token.front() != '[' || token.back() != ']')
            {
                VmtError("invalid condition: " + condition);
            }

            token.remove_prefix(1);
            token.remove_suffix(1);
            token = Trim(token);

            bool negate = false;

            if (!token.empty() && token.front() == '!')
            {
                negate = true;
                token.remove_prefix(1);
                token = Trim(token);
            }

            bool value = false;

            if (KeyValuesNameEquals(token, "$WIN32"))
            {
#if defined(_WIN32)
                value = true;
#else
                value = false;
#endif
            }
            else if (KeyValuesNameEquals(token, "$WINDOWS"))
            {
#if defined(_WIN32)
                value = true;
#else
                value = false;
#endif
            }
            else if (KeyValuesNameEquals(token, "$LINUX"))
            {
#if defined(__linux__)
                value = true;
#else
                value = false;
#endif
            }
            else if (KeyValuesNameEquals(token, "$OSX"))
            {
#if defined(__APPLE__)
                value = true;
#else
                value = false;
#endif
            }
            else if (KeyValuesNameEquals(token, "$POSIX"))
            {
#if defined(__linux__) || defined(__APPLE__)
                value = true;
#else
                value = false;
#endif
            }
            else if (KeyValuesNameEquals(token, "$PC"))
            {
                value = true;
            }
            else if (KeyValuesNameEquals(token, "$X360"))
            {
                value = false;
            }
            else
            {
                VmtError("unsupported condition: " + condition);
            }

            return negate ? !value : value;
        }

        // 过滤条件后再查询，避免 Find() 返回条件不成立的节点。
        void FilterConditions(KeyValuesNode& block)
        {
            std::vector<KeyValuesNode> selected;
            selected.reserve(block.children.size());

            for (KeyValuesNode& child : block.children)
            {
                if (!ConditionEnabled(child.condition))
                    continue;

                child.condition.clear();

                if (child.isBlock)
                    FilterConditions(child);

                selected.push_back(std::move(child));
            }

            block.children = std::move(selected);
        }

        const KeyValuesNode* FindScalar(
            const KeyValuesNode& root,
            const char* key)
        {
            const KeyValuesNode* node = root.Find(key);

            if (node && node->isBlock)
                VmtError(std::string(key) + " must be a value, not a block");

            return node;
        }

        bool ParseBool(const std::string& value, const char* key)
        {
            const std::string_view text = Trim(value);

            if (text == "1" || KeyValuesNameEquals(text, "true"))
                return true;

            if (text == "0" || KeyValuesNameEquals(text, "false"))
                return false;

            VmtError(std::string("invalid boolean for ") + key);
        }

        float ParseFloat(const std::string& value, const char* key)
        {
            // 使用固定的小数点规则，不受系统语言区域影响。
            std::istringstream stream(value);
            stream.imbue(std::locale::classic());

            float result = 0.0f;

            if (!(stream >> result) || !std::isfinite(result))
                VmtError(std::string("invalid number for ") + key);

            stream >> std::ws;

            if (!stream.eof())
                VmtError(std::string("unexpected characters in ") + key);

            return result;
        }

        int ParseInteger(const std::string& value, const char* key)
        {
            std::string_view text = Trim(value);

            if (!text.empty() && text.front() == '+')
                text.remove_prefix(1);

            if (text.empty())
                VmtError(std::string("empty integer for ") + key);

            int result = 0;

            const auto parsed = std::from_chars(
                text.data(), text.data() + text.size(), result);

            if (parsed.ec != std::errc{} ||
                parsed.ptr != text.data() + text.size())
            {
                VmtError(std::string("invalid integer for ") + key);
            }

            return result;
        }

        void ReadBool(
            const KeyValuesNode& root,
            const char* key,
            bool& output)
        {
            if (const KeyValuesNode* node = FindScalar(root, key))
                output = ParseBool(node->value, key);
        }

        void ReadUnitFloat(
            const KeyValuesNode& root,
            const char* key,
            float& output)
        {
            if (const KeyValuesNode* node = FindScalar(root, key))
            {
                const float value = ParseFloat(node->value, key);

                if (value < 0.0f || value > 1.0f)
                    VmtError(std::string(key) + " must be between 0 and 1");

                output = value;
            }
        }

        void ReadTexture(
            const KeyValuesNode& root,
            const char* key,
            std::string& output)
        {
            const KeyValuesNode* node = FindScalar(root, key);

            if (!node || Trim(node->value).empty())
                return;

            const std::string_view name = Trim(node->value);

            // 运行时生成纹理不是磁盘 VTF。
            if (StartsWithIgnoreCase(name, "_rt_"))
            {
                VmtError(
                    std::string(key) +
                    ": runtime render targets are not implemented");
            }

            std::string error;

            if (!NormalizeMaterialPath(name, ".vtf", output, error))
                VmtError(std::string(key) + ": " + error);
        }
        KeyValuesNode* FindMutableChild(
            KeyValuesNode& parent,
            const std::string& name)
        {
            for (KeyValuesNode& child : parent.children)
            {
                if (KeyValuesNameEquals(child.key, name))
                    return &child;
            }

            return nullptr;
        }

        // Patch 的块节点递归合并；空块不删除原节点中的参数。
        // Merge nested Patch blocks recursively; empty blocks leave existing values intact.
        // VBSP can generate >=DX90 / Proxies blocks even when no scalar changes are present.
        void ApplyPatchSection(
            KeyValuesNode& destination,
            const KeyValuesNode& section,
            bool existingOnly,
            unsigned depth = 0)
        {
            if (!section.isBlock)
                VmtError("Patch insert/replace must be a block");
            if (depth >= 64)
                VmtError("Patch nesting exceeds 64 levels");

            for (const KeyValuesNode& incoming : section.children)
            {
                KeyValuesNode* existing = FindMutableChild(destination, incoming.key);
                if (!existing)
                {
                    if (!existingOnly)
                        destination.children.push_back(incoming);
                    continue;
                }
                if (existing->isBlock != incoming.isBlock)
                    VmtError("Patch changes scalar/block type: " + incoming.key);
                if (incoming.isBlock)
                    ApplyPatchSection(*existing, incoming, existingOnly, depth + 1);
                else
                {
                    existing->value = incoming.value;
                    existing->condition.clear();
                }
            }
        }

        // 返回展开 Patch 后的 shader 根节点。
        //
        // activePaths 按值传递：
        // 每一层拥有自己的 include 链，不需要异常退出时手动回滚。
        //
        // sourceLocation 返回本次请求文件的读取来源。
        // 顶层调用仍能保留原始 Patch 文件的位置。
        KeyValuesNode LoadMaterialDefinition(
            const ContentSystem& content,
            const std::string& materialName,
            std::vector<std::string> activePaths,
            std::string& sourceLocation)
        {
            constexpr std::size_t MaxIncludeDepth = 16;

            std::string path;
            std::string error;

            if (!NormalizeMaterialPath(
                materialName, ".vmt", path, error))
            {
                VmtError(materialName + ": " + error);
            }

            for (const std::string& active : activePaths)
            {
                if (KeyValuesNameEquals(active, path))
                {
                    std::string chain;

                    for (const std::string& item : activePaths)
                    {
                        if (!chain.empty())
                            chain += " -> ";

                        chain += item;
                    }

                    chain += " -> " + path;

                    VmtError("Patch include cycle: " + chain);
                }
            }

            if (activePaths.size() >= MaxIncludeDepth)
                VmtError("Patch include depth exceeds 16: " + path);

            activePaths.push_back(path);

            std::vector<std::uint8_t> bytes;

            if (!content.ReadFile(
                path, bytes, sourceLocation, error))
            {
                VmtError(path + ": " + error);
            }

            if (bytes.empty())
                VmtError(path + ": empty material file");

            KeyValuesDocument document;

            const std::string_view text(
                reinterpret_cast<const char*>(bytes.data()),
                bytes.size());

            if (!ParseKeyValues(text, document, error))
                VmtError(path + ": " + error);

            KeyValuesNode* selected = nullptr;

            for (KeyValuesNode& node : document.roots)
            {
                if (!ConditionEnabled(node.condition))
                    continue;

                // KeyValues 的 #include/#base 与 VMT Patch/include
                // 是不同机制，此处仍不支持前者。
                if (KeyValuesNameEquals(node.key, "#include") ||
                    KeyValuesNameEquals(node.key, "#base"))
                {
                    VmtError(
                        path +
                        ": KeyValues #include/#base are not implemented");
                }

                if (!node.isBlock)
                    VmtError(path + ": material root must be a block");

                if (selected)
                    VmtError(path + ": multiple active material roots");

                selected = &node;
            }

            if (!selected)
                VmtError(path + ": no active material root");

            KeyValuesNode definition = std::move(*selected);

            FilterConditions(definition);
            definition.condition.clear();

            if (!KeyValuesNameEquals(definition.key, "Patch"))
                return definition;

            // 不默默忽略未知 Patch 指令或重复 include。
            unsigned includeCount = 0;

            for (const KeyValuesNode& command : definition.children)
            {
                if (KeyValuesNameEquals(command.key, "include"))
                {
                    ++includeCount;
                }
                else if (!KeyValuesNameEquals(command.key, "insert") &&
                    !KeyValuesNameEquals(command.key, "replace"))
                {
                    VmtError(
                        path + ": unsupported Patch command: " +
                        command.key);
                }
            }

            if (includeCount != 1)
            {
                VmtError(
                    path + ": Patch requires exactly one include");
            }

            const KeyValuesNode* include =
                FindScalar(definition, "include");

            if (!include || Trim(include->value).empty())
                VmtError(path + ": Patch include is empty");

            std::string includedSource;

            // include 使用 materials 逻辑根解析，
            // 不是相对当前 Patch 所在的子目录解析。
            KeyValuesNode expanded = LoadMaterialDefinition(
                content,
                include->value,
                activePaths,
                includedSource);

            // 先 insert，再 replace；同类块保持文件中的顺序。
            for (const KeyValuesNode& command : definition.children)
            {
                if (KeyValuesNameEquals(command.key, "insert"))
                    ApplyPatchSection(expanded, command, false);
            }

            for (const KeyValuesNode& command : definition.children)
            {
                if (KeyValuesNameEquals(command.key, "replace"))
                    ApplyPatchSection(expanded, command, true);
            }

            return expanded;
        }

        bool LoadVmtImpl(
            const ContentSystem& content,
            const std::string& materialName,
            MaterialAsset& output,
            std::string& error)
        {
            std::string path;

            if (!NormalizeMaterialPath(
                materialName, ".vmt", path, error))
            {
                return false;
            }

            std::string source;

            KeyValuesNode expandedDefinition =
                LoadMaterialDefinition(
                    content,
                    path,
                    std::vector<std::string>{},
                    source);

            // 当前材质软件能力为 DX90；后端 DX11/DX12 的选择不改变 VMT 的软件等级。
            // Material software capability is DX90; choosing DX11/DX12 does not change VMT tiers.
            constexpr int softwareLevel = 90;
            const auto blocks = expandedDefinition.children;
            for (const auto& block : blocks)
            {
                if (!block.isBlock) continue;
                std::string key = block.key;
                for (char& c : key) c = LowerAscii(c);
                const auto dx = key.find("dx");
                if (dx == std::string::npos || dx + 2 >= key.size()) continue;
                const auto op = key.substr(0, dx);
                if (op != ">=" && op != "<=" && op != ">" && op != "<" && op != "") continue;
                const auto tier = key.substr(dx + 2);
                // 模型材质可包含 DX90_20b 等 shader 名；仅把纯数字 DX 条件作为等级比较。
                // Names such as DX90_20b are shader variants; only numeric DX conditions are tier tests.
                if (tier.empty() || tier.find_first_not_of("0123456789") != std::string::npos) continue;
                const int level = ParseInteger(tier, "shader tier");
                const bool use = op == ">=" ? softwareLevel >= level : op == "<=" ? softwareLevel <= level :
                                 op == ">" ? softwareLevel > level : op == "<" ? softwareLevel < level : softwareLevel == level;
                if (!use) continue;
                for (const auto& value : block.children)
                {
                    if (auto* existing = FindMutableChild(expandedDefinition, value.key)) *existing = value;
                    else expandedDefinition.children.push_back(value);
                }
            }
            KeyValuesNode* root = &expandedDefinition;


            MaterialAsset material;
            material.sourceName = path;
            material.sourceLocation = source;
            material.shaderName = root->key;

            ReadTexture(*root, "$basetexture", material.baseTexture);
            ReadTexture(*root, "$bumpmap", material.bumpMap);
            ReadTexture(*root, "$detail", material.detailTexture);

            if (const KeyValuesNode* node =
                FindScalar(*root, "$basetexturetransform"))
            {
                material.baseTextureTransform = node->value;
            }

            if (const KeyValuesNode* node =
                FindScalar(*root, "$frame"))
            {
                material.baseTextureFrame =
                    ParseInteger(node->value, "$frame");

                if (material.baseTextureFrame < 0)
                    VmtError("$frame must not be negative");
            }

            ReadUnitFloat(*root, "$alpha", material.alpha);
            ReadUnitFloat(
                *root,
                "$alphatestreference",
                material.alphaTestReference);

            ReadBool(*root, "$alphatest", material.alphaTest);
            ReadBool(*root, "$translucent", material.translucent);
            ReadBool(*root, "$additive", material.additive);
            ReadBool(*root, "$nocull", material.noCull);
            ReadBool(*root, "$selfillum", material.selfIllum);
            ReadBool(*root, "$vertexcolor", material.vertexColor);
            ReadBool(*root, "$vertexalpha", material.vertexAlpha);

            if (root->Find("Proxies"))
            {
                material.warnings.push_back(
                    "Material proxies are preserved but not executed.");
            }

            if (!material.baseTextureTransform.empty())
            {
                material.warnings.push_back(
                    "$basetexturetransform is preserved but not applied yet.");
            }

            if (material.baseTexture.empty())
            {
                material.warnings.push_back(
                    "No $basetexture; interpretation depends on the shader.");
            }

            // 不把未知 shader 偷换成 LightmappedGeneric。
            // 此处只解析材质，shader 支持由渲染层决定。
            material.definition = std::move(*root);

            output = std::move(material);
            error.clear();
            return true;
        }
    }

    bool NormalizeMaterialPath(
        std::string_view name,
        std::string_view extension,
        std::string& output,
        std::string& error)
    {
        if (extension != ".vmt" && extension != ".vtf")
        {
            error = "expected .vmt or .vtf extension";
            return false;
        }

        name = Trim(name);

        if (name.empty() || name.size() > 4096)
        {
            error = "empty or excessively long resource name";
            return false;
        }

        std::string normalized;
        normalized.reserve(name.size());

        for (char c : name)
        {
            const unsigned char byte = static_cast<unsigned char>(c);

            if (byte < 32 || c == ':' || c == '"' ||
                c == '*' || c == '?' || c == '<' ||
                c == '>' || c == '|')
            {
                error = "invalid character in resource name";
                return false;
            }

            normalized.push_back(c == '\\' ? '/' : LowerAscii(c));
        }

        if (normalized.front() == '/')
        {
            error = "absolute resource paths are not allowed";
            return false;
        }

        if (StartsWithIgnoreCase(normalized, "materials/"))
            normalized.erase(0, 10);

        std::string clean;
        std::size_t begin = 0;

        while (begin <= normalized.size())
        {
            const std::size_t slash = normalized.find('/', begin);
            const std::size_t end =
                slash == std::string::npos ? normalized.size() : slash;

            const std::string part = normalized.substr(begin, end - begin);

            if (part == "..")
            {
                error = "parent-directory traversal is not allowed";
                return false;
            }

            if (!part.empty() && part != ".")
            {
                if (!clean.empty())
                    clean.push_back('/');

                clean += part;
            }

            if (slash == std::string::npos)
                break;

            begin = slash + 1;
        }

        if (clean.empty())
        {
            error = "resource name is empty after normalization";
            return false;
        }

        if (!EndsWithIgnoreCase(clean, extension))
        {
            // 避免把误传的 VMT 当成 VTF，或反过来。
            if (EndsWithIgnoreCase(clean, ".vmt") ||
                EndsWithIgnoreCase(clean, ".vtf"))
            {
                error = "resource extension does not match the requested type";
                return false;
            }

            clean.append(extension.data(), extension.size());
        }

        output = "materials/" + clean;
        error.clear();
        return true;
    }

    bool LoadVmt(
        const ContentSystem& content,
        const std::string& materialName,
        MaterialAsset& output,
        std::string& error)
    {
        try
        {
            return LoadVmtImpl(content, materialName, output, error);
        }
        catch (const std::exception& exception)
        {
            error = materialName + ": " + exception.what();
            return false;
        }
    }
}