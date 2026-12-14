// Copyright (c) 2026 Error7E35 Studio (Blue Engine contributions).
// See the repository LICENSE.txt for Blue Engine licensing terms.

#pragma once
#include "BlueWorldServiceBinding.h"
#include "SourceModelDetails.h"

namespace BlueSource
{
class ModelPrecache final
{
  public:
    explicit ModelPrecache(const ContentSystem &content)
        : m_content(content), m_thread(BlueTier0Binding::Get().ThreadId())
    {
        Check(API().Create(&m_catalog), "Create model catalog");
    }
    ModelPrecache(const ModelPrecache &) = delete;
    ModelPrecache &operator=(const ModelPrecache &) = delete;
    ~ModelPrecache()
    {
        const auto result = API().Destroy(m_catalog);
        if (result != BlueEntityResult::Ok && result != BlueEntityResult::InvalidHandle)
            BlueTier0Binding::Fail("Cannot release Engine model catalog.");
    }
    int Precache(const char *input)
    {
        try
        {
            Thread();
            const auto name = Normalize(input);
            uint32_t index = 0;
            const auto found = API().Find(m_catalog, name.c_str(), &index);
            if (found == BlueEntityResult::Ok)
                return int(index);
            if (found != BlueEntityResult::NotReady)
                Check(found, "Find model");
            // *n 只能由 BSP 导入，不能拿空包围盒伪造一个子模型。
            // Inline brushes must already exist in the actual BSP catalog.
            if (name[0] == '*')
                throw std::runtime_error("Inline brush model is not in the loaded BSP.");
            DecodedModel model;
            ModelDetails::Decoded metadata;
            if (name.size() > 4 && name.substr(name.size() - 4) == ".vmt")
            {
                auto decoded = ModelDetails::Sprite(m_content, name);
                model = std::move(decoded.first);
                metadata = std::move(decoded.second);
            }
            else
            {
                const auto path = MdlLoader::Normalize(name.c_str());
                try
                {
                    model = MdlLoader::Load(m_content, path);
                    metadata = ModelDetails::Studio(m_content, model);
                }
                catch (const std::runtime_error &error)
                {
                    if (path == "models/error.mdl")
                        throw;
                    BlueTier0Binding::Get().WriteText(BlueTier0LogLevel::Warning, "PrecacheModel",
                        ("Using models/error.mdl for " + name + ": " + error.what()).c_str());
                    model = MdlLoader::Load(m_content, "models/error.mdl");
                    metadata = ModelDetails::Studio(m_content, model);
                    // Preserve the requested registration name so UTIL_SetModel finds its precache.
                    // The adapter image and render geometry both come from the real error asset.
                    model.name = name;
                }
            }
            const auto geometry = model.Definition();
            const auto details = metadata.Definition();
            Check(Query().Add(m_catalog, &geometry, &details, &index), "Register complete model asset");
            return int(index);
        }
        catch (const std::exception &error)
        {
            BlueTier0Binding::Get().WriteText(BlueTier0LogLevel::Error, "PrecacheModel", error.what());
        }
        catch (...)
        {
            BlueTier0Binding::Get().WriteText(BlueTier0LogLevel::Error, "PrecacheModel",
                                              "Unexpected model loading failure.");
        }
        return 0;
    }
    bool IsPrecached(const char *input) const
    {
        try
        {
            Thread();
            const auto name = Normalize(input);
            uint32_t index = 0;
            const auto found = API().Find(m_catalog, name.c_str(), &index);
            if (found == BlueEntityResult::NotReady)
                return false;
            Check(found, "Find precached model");
            return index != 0;
        }
        catch (const std::exception &error)
        {
            BlueTier0Binding::Get().WriteText(BlueTier0LogLevel::Error, "IsModelPrecached", error.what());
            return false;
        }
    }
    BlueModelCatalog Handle() const noexcept
    {
        return m_catalog;
    }

    // world=1，*1=2。整个目录在 PrepareMapEntities 成功之后才发布。
    // The pending level catalog is published only after all imports succeed.
    void RegisterBrushModels(const std::vector<uint8_t> &image, const std::string &worldName)
    {
        Thread();
        const auto metadata = ModelDetails::Brush(m_content,image);
        ModelDetails::Bytes bytes(image);
        const int offset = bytes.I(8 + 14 * 16);
        for (size_t model = 0; model < metadata.size(); ++model)
        {
            BlueEntityBounds bounds{};
            bounds.size = sizeof(bounds);
            for (int axis = 0; axis < 3; ++axis)
            {
                const auto at = size_t(offset) + model * 48;
                const float minimum = bytes.F(at + axis * 4), maximum = bytes.F(at + 12 + axis * 4);
                if (minimum > maximum)
                    throw std::runtime_error("Reversed brush model bounds.");
                bounds.mins[axis] = axis == 1 ? -maximum : minimum;
                bounds.maxs[axis] = axis == 1 ? -minimum : maximum;
            }
            const auto name = model ? "*" + std::to_string(model) : worldName;
            BlueModelDefinition geometry{};
            geometry.size = sizeof(geometry);
            geometry.name = name.c_str();
            geometry.hullBounds = bounds;
            geometry.renderBounds = bounds;
            geometry.materials = metadata[model].materials.data();
            geometry.materialCount = uint32_t(metadata[model].materials.size());
            const auto details = metadata[model].Definition();
            uint32_t index = 0;
            Check(Query().Add(m_catalog, &geometry, &details, &index), "Register actual brush metadata");
            if (index != model + 1)
                throw std::runtime_error("Brush model indices must begin at world=1.");
        }
    }
    static std::string Normalize(const char *input)
    {
        if (!input)
            throw std::runtime_error("Missing model name.");
        size_t length = 0;
        while (length <= 1023 && input[length])
            ++length;
        if (!length || length > 1023)
            throw std::runtime_error("Invalid model name length.");
        std::string name(input, length);
        for (auto &c : name)
        {
            if (c == '\\')
                c = '/';
            if (c >= 'A' && c <= 'Z')
                c = char(c - 'A' + 'a');
            if (uint8_t(c) < 32 || c == ':' || c == '"' || c == '?' || c == '|' || c == '<' || c == '>')
                throw std::runtime_error("Unsafe model name.");
        }
        if (name[0] == '*')
        {
            if (name.size() == 1)
                throw std::runtime_error("Inline model has no index.");
            for (size_t index = 1; index < name.size(); ++index)
                if (name[index] < '0' || name[index] > '9')
                    throw std::runtime_error("Invalid inline model index.");
            return name;
        }
        size_t first = 0;
        while (first <= name.size())
        {
            const auto next = name.find('/', first);
            const auto component = name.substr(first, next == std::string::npos ? next : next - first);
            if (component.empty() || component == "." || component == ".." ||
                component.find('*') != std::string::npos)
                throw std::runtime_error("Unsafe model path component.");
            if (next == std::string::npos)
                break;
            first = next + 1;
        }
        return name;
    }

  private:
    static const BlueModelAssetAPI &API()
    {
        return BlueWorldServiceBinding::Acquire<BlueModelAssetAPI>("BlueEngine_GetModelAssetAPI", 1);
    }
    static const BlueModelQueryAPI &Query()
    {
        return BlueWorldServiceBinding::Acquire<BlueModelQueryAPI>("BlueEngine_GetModelQueryAPI", 1);
    }
    static void Check(BlueEntityResult status, const char *operation)
    {
        if (status != BlueEntityResult::Ok)
            throw std::runtime_error(std::string(operation) +
                                     ": Engine status=" + std::to_string(uint32_t(status)));
    }
    void Thread() const
    {
        if (BlueTier0Binding::Get().ThreadId() != m_thread)
            throw std::runtime_error("Model operations require the Source host thread.");
    }
    const ContentSystem &m_content;
    const uint32_t m_thread;
    BlueModelCatalog m_catalog = 0;
};
} // namespace BlueSource
