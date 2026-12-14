// Copyright (c) 2026 Error7E35 Studio (Blue Engine contributions).
// See the repository LICENSE.txt for Blue Engine licensing terms.

#pragma once

#include <cstdint>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "ContentSystem.h"
#include "SourceAssetLoader.h"

namespace BlueSource
{
    // 关卡级 CPU 资源缓存，后续由模型/渲染及字符串表适配器消费。
    // Level-scoped CPU resources for later renderer/string-table integration.
    class ServerResourceCache final
    {
    public:
        struct GenericResource
        {
            std::string name;
            std::string source;
            std::vector<uint8_t> bytes;
        };

        struct DecalResource
        {
            std::string name;
            LoadedMaterial material;
        };

        explicit ServerResourceCache(const ContentSystem& content)
            : m_content(content),
            m_assets(content)
        {
        }

        ServerResourceCache(const ServerResourceCache&) = delete;
        ServerResourceCache& operator=(
            const ServerResourceCache&) = delete;

        int PrecacheGeneric(const char* name, std::string& error)
        {
            std::string normalized;

            if (!Normalize(name, normalized))
            {
                error = "Invalid generic resource path.";
                return -1;
            }

            const int existing = FindGeneric(normalized);

            if (existing >= 0)
            {
                error.clear();
                return existing;
            }

            // 此限制是当前宿主的缓存容量，不代表已实现网络字符串表。
            // Host cache capacity; network string-table limits come later.
            if (m_generic.size() >= kCapacity)
            {
                error = "Generic resource cache capacity exceeded.";
                return -1;
            }

            auto resource = std::make_unique<GenericResource>();
            resource->name = normalized;

            if (!m_content.ReadFile(
                normalized,
                resource->bytes,
                resource->source,
                error))
            {
                return -1;
            }

            const int index = static_cast<int>(m_generic.size());

            // 只有读取成功才提交索引。
            // Publish an index only after successful loading.
            m_generic.push_back(std::move(resource));

            error.clear();
            return index;
        }

        int PrecacheDecal(const char* name, std::string& error)
        {
            std::string normalized;

            if (!NormalizeMaterial(name, normalized))
            {
                error = "Invalid decal material path.";
                return -1;
            }

            const int existing = FindDecal(normalized);

            if (existing >= 0)
            {
                error.clear();
                return existing;
            }

            if (m_decals.size() >= kCapacity)
            {
                error = "Decal resource cache capacity exceeded.";
                return -1;
            }

            auto resource = std::make_unique<DecalResource>();
            resource->name = normalized;

            if (!m_assets.LoadMaterial(
                normalized,
                resource->material,
                error))
            {
                return -1;
            }

            const int index = static_cast<int>(m_decals.size());
            m_decals.push_back(std::move(resource));

            error.clear();
            return index;
        }

        bool IsGenericPrecached(const char* name) const
        {
            std::string normalized;

            return Normalize(name, normalized) &&
                FindGeneric(normalized) >= 0;
        }

        bool IsDecalPrecached(const char* name) const
        {
            std::string normalized;

            return NormalizeMaterial(name, normalized) &&
                FindDecal(normalized) >= 0;
        }

        const GenericResource* GenericAt(int index) const noexcept
        {
            if (index < 0 ||
                static_cast<size_t>(index) >= m_generic.size())
            {
                return nullptr;
            }

            return m_generic[static_cast<size_t>(index)].get();
        }

        const DecalResource* DecalAt(int index) const noexcept
        {
            if (index < 0 ||
                static_cast<size_t>(index) >= m_decals.size())
            {
                return nullptr;
            }

            return m_decals[static_cast<size_t>(index)].get();
        }

        // 只能在游戏实体、渲染引用和网络引用都释放后清空。
        // Clear only after game, renderer and network references are released.
        void Clear()
        {
            m_generic.clear();
            m_decals.clear();
            m_assets.Clear();
        }

    private:
        static bool Normalize(const char* input, std::string& output)
        {
            output.clear();

            if (!input || !*input)
                return false;

            std::string name(input);

            if (name.size() > 1024)
                return false;

            for (char& ch : name)
            {
                if (ch == '\\')
                    ch = '/';

                // Source 逻辑资源名称按 ASCII 不区分大小写处理。
                // Canonicalize ASCII case for Source logical paths.
                if (ch >= 'A' && ch <= 'Z')
                    ch = static_cast<char>(ch - 'A' + 'a');
            }

            if (name.front() == '/' || name.back() == '/')
                return false;

            size_t start = 0;

            while (start < name.size())
            {
                const size_t end = name.find('/', start);
                const size_t length =
                    end == std::string::npos
                    ? name.size() - start
                    : end - start;

                if (length == 0)
                    return false;

                const std::string component =
                    name.substr(start, length);

                if (component == "." || component == "..")
                    return false;

                for (unsigned char ch : component)
                {
                    if (ch < 32 ||
                        ch == ':' ||
                        ch == '"' ||
                        ch == '<' ||
                        ch == '>' ||
                        ch == '|' ||
                        ch == '*' ||
                        ch == '?')
                    {
                        return false;
                    }
                }

                if (end == std::string::npos)
                    break;

                start = end + 1;
            }

            output.swap(name);
            return true;
        }

        static bool NormalizeMaterial(
            const char* input,
            std::string& output)
        {
            if (!Normalize(input, output))
                return false;

            if (output.compare(0, 10, "materials/") == 0)
                output.erase(0, 10);

            if (output.size() >= 4 &&
                output.compare(output.size() - 4, 4, ".vmt") == 0)
            {
                output.resize(output.size() - 4);
            }

            return !output.empty() && output.back() != '/';
        }

        int FindGeneric(const std::string& name) const noexcept
        {
            for (size_t i = 0; i < m_generic.size(); ++i)
            {
                if (m_generic[i]->name == name)
                    return static_cast<int>(i);
            }

            return -1;
        }

        int FindDecal(const std::string& name) const noexcept
        {
            for (size_t i = 0; i < m_decals.size(); ++i)
            {
                if (m_decals[i]->name == name)
                    return static_cast<int>(i);
            }

            return -1;
        }

        static constexpr size_t kCapacity = 4096;

        const ContentSystem& m_content;
        SourceAssetLoader m_assets;

        // unique_ptr 保证追加资源时，已有资源对象的地址稳定。
        // Keep resource addresses stable while appending entries.
        std::vector<std::unique_ptr<GenericResource>> m_generic;
        std::vector<std::unique_ptr<DecalResource>> m_decals;
    };
}