// Copyright (c) 2026 Error7E35 Studio (Blue Engine contributions).
// See the repository LICENSE.txt for Blue Engine licensing terms.

// Source SDK 对象只存在于 Bridge；材质状态、引用计数与设备能力来自 Engine。
// Source SDK objects stay in Bridge; Engine owns material state, references and device caps.
#ifdef UNICODE
#undef UNICODE
#endif
#ifdef _UNICODE
#undef _UNICODE
#endif
#ifndef COMPILER_MSVC
#define COMPILER_MSVC 1
#endif
#ifndef COMPILER_MSVC64
#define COMPILER_MSVC64 1
#endif
#ifndef PLATFORM_64BITS
#define PLATFORM_64BITS 1
#endif
#include "../../Blue Engine Core/Engine/BlueMaterialCatalogAPI.h"
#include "BlueWorldServiceBinding.h"
#include "BlueDeviceEventsAPI.h"
#include "BlueGraphicsAdapterAPI.h"
#include "SourceVideoSettings.h"
#include "BridgeExport.h"
#include "SourceEngineServerBase.h"
#include "SourceVmtLoader.h"
#include "materialsystem/imaterial.h"
#include "materialsystem/imaterialsystem.h"
#include "materialsystem/imaterialsystemhardwareconfig.h"
#include "materialsystem/imaterialvar.h"
#include "materialsystem/materialsystem_config.h"
#include "mathlib/vmatrix.h"
#include "tier1/KeyValues.h"
#include <algorithm>
#include <array>
#include <cassert>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <set>
#include <stdexcept>
#include <string>
#include <vector>

extern "C" uint32_t __cdecl BlueBridge_RegisterSourceTestInterface(const char *, void *);
void BlueBridge_UnregisterSourceTestInterface(const char *, void *);
const ContentSystem *BlueBridge_GetConfiguredServerContent();
IMatRenderContext *BlueBridge_GetMaterialRenderContext();
void BlueBridge_ShutdownMaterialRenderContext();
namespace
{
using R = BlueEntityResult;
const BlueMaterialCatalogAPI &API()
{
    return BlueWorldServiceBinding::Acquire<BlueMaterialCatalogAPI>("BlueEngine_GetMaterialCatalogAPI", 1);
}
void Need(R result, const char *operation)
{
    if (result != R::Ok)
        throw std::runtime_error(std::string(operation) +
                                 ": Engine status=" + std::to_string(uint32_t(result)));
}
[[noreturn]] void Unsupported(const char *operation)
{
    const std::string message = std::string(operation) + ": Source render submission is not implemented.";
    BlueTier0Binding::Get().WriteText(BlueTier0LogLevel::Error, "MaterialSystem", message.c_str());
    throw std::runtime_error(message);
}
std::string Name(const char *value)
{
    if (!value || !*value)
        throw std::invalid_argument("Empty material name.");
    std::string result = value;
    for (auto &c : result)
    {
        if (c == '\\')
            c = '/';
        if (c >= 'A' && c <= 'Z')
            c += char('a' - 'A');
    }
    if (result.starts_with("materials/"))
        result.erase(0, 10);
    if (result.ends_with(".vmt"))
        result.resize(result.size() - 4);
    if (result.size() > 259 || result.find("..") != std::string::npos ||
        result.find(':') != std::string::npos)
        throw std::invalid_argument("Invalid logical material name.");
    return result;
}
BlueRenderDeviceInfo Device()
{
    BlueRenderDeviceInfo result{};
    result.size = sizeof(result);
    Need(API().Device(&result), "Read real renderer caps");
    return result;
}
class Material;
class Variable final : public IMaterialVar
{
    IMaterial *owner;
    uint64_t handle;
    std::string name, text;
    VMatrix matrix;
    ITexture *texture = nullptr;
    IMaterial *material = nullptr;
    void *opaque = nullptr;
    FourCC tag = FOURCC_UNKNOWN;
    void Store(const std::string &value)
    {
        text = value;
        m_pStringVal = text.data();
        Need(API().SetProperty(handle, name.c_str(), text.c_str()), "Write native material parameter");
    }
    void Numeric(const float *value, int count, MaterialVarType_t type)
    {
        if (!value || count < 1 || count > 4)
            throw std::invalid_argument("Invalid vector parameter.");
        for (int i = 0; i < count; ++i)
            if (!std::isfinite(value[i]))
                throw std::invalid_argument("Non-finite material parameter.");
        m_Type = type;
        m_nNumVectorComps = count;
        m_intVal = int(std::clamp(double(value[0]), double(INT_MIN), double(INT_MAX)));
        for (int i = 0; i < 4; ++i)
            m_VecVal[i] = i < count ? value[i] : 0;
        std::string result = count > 1 ? "[" : "";
        char number[64];
        for (int i = 0; i < count; ++i)
        {
            std::snprintf(number, sizeof(number), "%.9g", value[i]);
            if (i)
                result += ' ';
            result += number;
        }
        if (count > 1)
            result += ']';
        Store(result);
    }

  public:
    Variable(IMaterial *parent, uint64_t id, const char *key) : owner(parent), handle(id), name(key)
    {
        m_pStringVal = nullptr;
        m_intVal = 0;
        m_VecVal.Init(0, 0, 0, 0);
        m_Type = MATERIAL_VAR_TYPE_UNDEFINED;
        m_nNumVectorComps = 0;
        m_bFakeMaterialVar = 0;
        m_nTempIndex = 0;
        m_Name = CUtlSymbol(key);
        for (int r = 0; r < 4; ++r)
            for (int c = 0; c < 4; ++c)
                matrix[r][c] = r == c ? 1.0f : 0.0f;
    }
    ITexture *GetTextureValue() override
    {
        return texture;
    }
    const char *GetName() const override
    {
        return name.c_str();
    }
    MaterialVarSym_t GetNameAsSymbol() const override
    {
        return m_Name;
    }
    void SetFloatValue(float val) override
    {
        Numeric(&val, 1, MATERIAL_VAR_TYPE_FLOAT);
    }
    void SetIntValue(int val) override
    {
        float f = float(val);
        Numeric(&f, 1, MATERIAL_VAR_TYPE_INT);
        m_intVal = val;
        Store(std::to_string(val));
    }
    void SetStringValue(const char *val) override
    {
        if (!val)
            throw std::invalid_argument("Null parameter string.");
        m_Type = MATERIAL_VAR_TYPE_STRING;
        m_nNumVectorComps = 0;
        m_intVal = atoi(val);
        m_VecVal[0] = float(atof(val));
        Store(val);
    }
    const char *GetStringValue() const override
    {
        return text.c_str();
    }
    void SetFourCCValue(FourCC type, void *pData) override
    {
        tag = type;
        opaque = pData;
        m_Type = MATERIAL_VAR_TYPE_FOURCC;
        Store("<bridge-fourcc>");
    }
    void GetFourCCValue(FourCC *type, void **ppData) override
    {
        if (type)
            *type = tag;
        if (ppData)
            *ppData = opaque;
    }
    void SetVecValue(const float *val, int numcomps) override
    {
        Numeric(val, numcomps, MATERIAL_VAR_TYPE_VECTOR);
    }
    void SetVecValue(float x, float y) override
    {
        float v[]{x, y};
        SetVecValue(v, 2);
    }
    void SetVecValue(float x, float y, float z) override
    {
        float v[]{x, y, z};
        SetVecValue(v, 3);
    }
    void SetVecValue(float x, float y, float z, float w) override
    {
        float v[]{x, y, z, w};
        SetVecValue(v, 4);
    }
    void GetLinearVecValue(float *val, int count) const override
    {
        if (!val || count < 1 || count > 4)
            throw std::invalid_argument("Invalid color output.");
        for (int i = 0; i < count; ++i)
            val[i] = m_VecVal[i] < 0 ? 0
                     : m_VecVal[i] >= 0.95f
                         ? 1
                         : std::pow(float(std::nearbyint(m_VecVal[i] * 255.0f)) / 255.0f, 2.2f);
    }
    void SetTextureValue(ITexture *value) override
    {
        if (value)
            Unsupported("IMaterialVar::SetTextureValue");
        texture = nullptr;
        m_Type = MATERIAL_VAR_TYPE_TEXTURE;
        Store("");
    }
    IMaterial *GetMaterialValue() override
    {
        return material;
    }
    void SetMaterialValue(IMaterial *value) override
    {
        material = value;
        m_Type = MATERIAL_VAR_TYPE_MATERIAL;
        Store(value ? value->GetName() : "");
    }
    bool IsDefined() const override
    {
        return m_Type != MATERIAL_VAR_TYPE_UNDEFINED;
    }
    void SetUndefined() override
    {
        m_Type = MATERIAL_VAR_TYPE_UNDEFINED;
        m_nNumVectorComps = 0;
        m_intVal = 0;
        m_VecVal.Init();
        Store("");
    }
    void SetMatrixValue(const VMatrix &value) override
    {
        std::string result;
        char number[64];
        for (int r = 0; r < 4; ++r)
            for (int c = 0; c < 4; ++c)
            {
                if (!std::isfinite(value[r][c]))
                    throw std::invalid_argument("Invalid matrix.");
                std::snprintf(number, sizeof(number), "%.9g ", value[r][c]);
                result += number;
            }
        Store(result);
        std::memcpy(&matrix, &value, sizeof(matrix));
        m_Type = MATERIAL_VAR_TYPE_MATRIX;
    }
    const VMatrix &GetMatrixValue() override
    {
        return matrix;
    }
    bool MatrixIsIdentity() const override
    {
        return matrix.IsIdentity();
    }
    void CopyFrom(IMaterialVar *source) override
    {
        if (!source)
            throw std::invalid_argument("Null source variable.");
        switch (source->GetType())
        {
        case MATERIAL_VAR_TYPE_INT:
            SetIntValue(source->GetIntValue());
            break;
        case MATERIAL_VAR_TYPE_FLOAT:
            SetFloatValue(source->GetFloatValue());
            break;
        case MATERIAL_VAR_TYPE_VECTOR:
            SetVecValue(source->GetVecValue(), source->VectorSize());
            break;
        case MATERIAL_VAR_TYPE_MATRIX:
            SetMatrixValue(source->GetMatrixValue());
            break;
        case MATERIAL_VAR_TYPE_TEXTURE:
            SetTextureValue(source->GetTextureValue());
            break;
        case MATERIAL_VAR_TYPE_MATERIAL:
            SetMaterialValue(source->GetMaterialValue());
            break;
        case MATERIAL_VAR_TYPE_FOURCC: {
            FourCC type;
            void *data;
            source->GetFourCCValue(&type, &data);
            SetFourCCValue(type, data);
            break;
        }
        case MATERIAL_VAR_TYPE_UNDEFINED:
            SetUndefined();
            break;
        default:
            SetStringValue(source->GetStringValue());
            break;
        }
    }
    void SetValueAutodetectType(const char *value) override
    {
        if (!value)
            throw std::invalid_argument("Null parameter value.");
        const char *start = value;
        while (*start && isspace(static_cast<unsigned char>(*start)))
            ++start;
        if (*start == '[' || *start == '{')
        {
            const bool bytes = *start == '{';
            char close = bytes ? '}' : ']';
            ++start;
            float values[4]{};
            int count = 0;
            while (count < 4)
            {
                char *end = nullptr;
                double number = strtod(start, &end);
                if (end == start)
                    break;
                values[count++] = float(number);
                start = end;
            }
            while (*start && isspace(static_cast<unsigned char>(*start)))
                ++start;
            if (count > 0 && *start == close)
            {
                if (bytes)
                    for (int i = 0; i < count; ++i)
                        values[i] /= 255.0f;
                SetVecValue(values, count);
                return;
            }
        }
        char *end = nullptr;
        long number = strtol(value, &end, 10);
        if (*value && end != value && !*end && number >= INT_MIN && number <= INT_MAX)
        {
            SetIntValue(int(number));
            return;
        }
        double real = strtod(value, &end);
        if (*value && end != value && !*end && std::isfinite(real))
        {
            SetFloatValue(float(real));
            return;
        }
        SetStringValue(value);
    }
    IMaterial *GetOwningMaterial() override
    {
        return owner;
    }
    void SetVecComponentValue(float val, int component) override
    {
        if (component < 0 || component > 3)
            throw std::invalid_argument("Invalid vector component.");
        float copy[4];
        std::copy_n(m_VecVal.Base(), 4, copy);
        copy[component] = val;
        SetVecValue(copy, (std::max)(component + 1, int(m_nNumVectorComps)));
    }

  protected:
    int GetIntValueInternal() const override
    {
        return m_intVal;
    }
    float GetFloatValueInternal() const override
    {
        return m_VecVal[0];
    }
    const float *GetVecValueInternal() const override
    {
        return m_VecVal.Base();
    }
    void GetVecValueInternal(float *val, int count) const override
    {
        if (!val || count < 1 || count > 4)
            throw std::invalid_argument("Invalid vector destination.");
        std::copy_n(m_VecVal.Base(), count, val);
    }
    int VectorSizeInternal() const override
    {
        return m_nNumVectorComps;
    }
};
class Hardware final : public IMaterialSystemHardwareConfig
{
  public:
    bool HasDestAlphaBuffer() const override
    {
        return Device().ready != 0;
    }
    bool HasStencilBuffer() const override
    {
        return Device().ready != 0;
    }
    int GetFrameBufferColorDepth() const override
    {
        return Device().ready ? 32 : 0;
    }
    int GetSamplerCount() const override
    {
        return int(Device().samplerLimit);
    }
    bool HasSetDeviceGammaRamp() const override
    {
        return false;
    }
    bool SupportsCompressedTextures() const override
    {
        const auto d = Device();
        return d.bc1 && d.bc3;
    }
    VertexCompressionType_t SupportsCompressedVertices() const override
    {
        return VERTEX_COMPRESSION_NONE;
    }
    bool SupportsVertexAndPixelShaders() const override
    {
        return Device().ready != 0;
    }
    bool SupportsPixelShaders_1_4() const override
    {
        return Device().ready != 0;
    }
    bool SupportsStaticControlFlow() const override
    {
        return Device().ready != 0;
    }
    bool SupportsPixelShaders_2_0() const override
    {
        return Device().ready != 0;
    }
    bool SupportsVertexShaders_2_0() const override
    {
        return Device().ready != 0;
    }
    int MaximumAnisotropicLevel() const override
    {
        return int(Device().maxAnisotropy);
    }
    int MaxTextureWidth() const override
    {
        return int(Device().textureLimit);
    }
    int MaxTextureHeight() const override
    {
        return int(Device().textureLimit);
    }
    int TextureMemorySize() const override
    {
        return 0;
    }
    bool SupportsOverbright() const override
    {
        return false;
    }
    bool SupportsCubeMaps() const override
    {
        return Device().ready != 0;
    }
    bool SupportsMipmappedCubemaps() const override
    {
        return Device().ready != 0;
    }
    bool SupportsNonPow2Textures() const override
    {
        return Device().ready != 0;
    }
    int GetTextureStageCount() const override
    {
        return 0;
    }
    int NumVertexShaderConstants() const override
    {
        return 0;
    }
    int NumPixelShaderConstants() const override
    {
        return 0;
    }
    int MaxNumLights() const override
    {
        return 0;
    }
    bool SupportsHardwareLighting() const override
    {
        return false;
    }
    int MaxBlendMatrices() const override
    {
        return 0;
    }
    int MaxBlendMatrixIndices() const override
    {
        return 0;
    }
    int MaxTextureAspectRatio() const override
    {
        return int(Device().textureLimit);
    }
    int MaxVertexShaderBlendMatrices() const override
    {
        return 0;
    }
    int MaxUserClipPlanes() const override
    {
        return 0;
    }
    bool UseFastClipping() const override
    {
        return false;
    }
    int GetDXSupportLevel() const override
    {
        return Device().ready ? 95 : 0;
    }
    const char *GetShaderDLLName() const override
    {
        return "shaderbgfx";
    }
    bool ReadPixelsFromFrontBuffer() const override
    {
        return false;
    }
    bool PreferDynamicTextures() const override
    {
        return false;
    }
    bool SupportsHDR() const override
    {
        return false;
    }
    bool HasProjectedBumpEnv() const override
    {
        return false;
    }
    bool SupportsSpheremapping() const override
    {
        return false;
    }
    bool NeedsAAClamp() const override
    {
        return false;
    }
    bool NeedsATICentroidHack() const override
    {
        return false;
    }
    bool SupportsColorOnSecondStream() const override
    {
        return Device().vertexStreams > 1;
    }
    bool SupportsStaticPlusDynamicLighting() const override
    {
        return false;
    }
    bool PreferReducedFillrate() const override
    {
        return false;
    }
    int GetMaxDXSupportLevel() const override
    {
        return GetDXSupportLevel();
    }
    bool SpecifiesFogColorInLinearSpace() const override
    {
        return false;
    }
    bool SupportsSRGB() const override
    {
        return Device().srgb != 0;
    }
    bool FakeSRGBWrite() const override
    {
        return false;
    }
    bool CanDoSRGBReadFromRTs() const override
    {
        return false;
    }
    bool SupportsGLMixedSizeTargets() const override
    {
        return false;
    }
    bool IsAAEnabled() const override
    {
        return false;
    }
    int GetVertexTextureCount() const override
    {
        return 0;
    }
    int GetMaxVertexTextureDimension() const override
    {
        return 0;
    }
    int MaxTextureDepth() const override
    {
        return Device().texture3D ? int(Device().textureLimit) : 0;
    }
    HDRType_t GetHDRType() const override
    {
        return HDR_TYPE_NONE;
    }
    HDRType_t GetHardwareHDRType() const override
    {
        return HDR_TYPE_NONE;
    }
    bool SupportsPixelShaders_2_b() const override
    {
        return Device().ready != 0;
    }
    bool SupportsStreamOffset() const override
    {
        return false;
    }
    int StencilBufferBits() const override
    {
        return Device().ready ? 8 : 0;
    }
    int MaxViewports() const override
    {
        return Device().ready ? 1 : 0;
    }
    void OverrideStreamOffsetSupport(bool bOverrideEnabled, bool bEnableSupport) override
    {
        if (bOverrideEnabled && bEnableSupport)
            Unsupported(__FUNCTION__);
    }
    int GetShadowFilterMode() const override
    {
        return 0;
    }
    int NeedsShaderSRGBConversion() const override
    {
        return 0;
    }
    bool UsesSRGBCorrectBlending() const override
    {
        return Device().srgb != 0;
    }
    bool SupportsShaderModel_3_0() const override
    {
        return Device().ready != 0;
    }
    bool HasFastVertexTextures() const override
    {
        return false;
    }
    int MaxHWMorphBatchCount() const override
    {
        return 0;
    }
    bool ActuallySupportsPixelShaders_2_b() const override
    {
        return Device().ready != 0;
    }
    bool SupportsHDRMode(HDRType_t nHDRMode) const override
    {
        return nHDRMode == HDR_TYPE_NONE;
    }
    bool GetHDREnabled(void) const override
    {
        return false;
    }
    void SetHDREnabled(bool bEnable) override
    {
        if (bEnable)
            Unsupported(__FUNCTION__);
    }
    bool SupportsBorderColor(void) const override
    {
        return false;
    }
    bool SupportsFetch4(void) const override
    {
        return false;
    }
    bool CanStretchRectFromTextures(void) const override
    {
        return Device().textureBlit != 0;
    }
};
Hardware g_hardware;
class Material final : public IMaterial
{
  public:
    uint64_t handle;
    mutable BlueMaterialInfo info{};
    std::map<std::string, std::unique_ptr<Variable>> variables;
    std::vector<IMaterialVar *> parameters;
    bool hasProxy = false;
    explicit Material(uint64_t id) : handle(id)
    {
        Info();
    }
    const BlueMaterialInfo &Info() const
    {
        info.size = sizeof(info);
        Need(API().Read(handle, &info), "Read native material");
        return info;
    }
    bool Has(const char *key)
    {
        uint32_t required = 0;
        return API().Property(handle, key, nullptr, 0, &required) == R::BufferTooSmall && required > 1;
    }
    void Apply(KeyValues *source)
    {
        if (!source)
            throw std::invalid_argument("Null material definition.");
        Need(API().Program(handle, source->GetName()), "Set native material program");
        variables.clear();
        hasProxy = source->FindKey("Proxies") != nullptr;
        struct Flag
        {
            const char *key;
            MaterialVarFlags_t flag;
        };
        static const Flag flags[] = {{"$translucent", MATERIAL_VAR_TRANSLUCENT},
                                     {"$alphatest", MATERIAL_VAR_ALPHATEST},
                                     {"$additive", MATERIAL_VAR_ADDITIVE},
                                     {"$nocull", MATERIAL_VAR_NOCULL},
                                     {"$model", MATERIAL_VAR_MODEL},
                                     {"$vertexcolor", MATERIAL_VAR_VERTEXCOLOR},
                                     {"$vertexalpha", MATERIAL_VAR_VERTEXALPHA},
                                     {"$ignorez", MATERIAL_VAR_IGNOREZ},
                                     {"$nodraw", MATERIAL_VAR_NO_DRAW}};
        for (auto *key = source->GetFirstValue(); key; key = key->GetNextValue())
        {
            auto name = Name(key->GetName());
            auto value = std::make_unique<Variable>(this, handle, name.c_str());
            value->SetValueAutodetectType(key->GetString());
            variables.emplace(name, std::move(value));
        }
        for (const auto &flag : flags)
            SetMaterialVarFlag(flag.flag, source->GetInt(flag.key) != 0);
        AlphaModulate(std::clamp(source->GetFloat("$alpha", 1), 0.0f, 1.0f));
    }

    const char *GetName() const override
    {
        return Info().name;
    }
    const char *GetTextureGroupName() const override
    {
        return Info().group;
    }
    PreviewImageRetVal_t GetPreviewImageProperties(int *width, int *height, ImageFormat *imageFormat,
                                                   bool *isTranslucent) const override
    {
        if (width)
            *width = 0;
        if (height)
            *height = 0;
        if (imageFormat)
            *imageFormat = IMAGE_FORMAT_UNKNOWN;
        if (isTranslucent)
            *isTranslucent = info.alpha < 1;
        return MATERIAL_NO_PREVIEW_IMAGE;
    }
    PreviewImageRetVal_t GetPreviewImage(unsigned char *data, int width, int height,
                                         ImageFormat imageFormat) const override
    {
        return MATERIAL_NO_PREVIEW_IMAGE;
    }
    int GetMappingWidth() override
    {
        return 0;
    }
    int GetMappingHeight() override
    {
        return 0;
    }
    int GetNumAnimationFrames() override
    {
        return 1;
    }
    bool InMaterialPage(void) override
    {
        return false;
    }
    void GetMaterialOffset(float *pOffset) override
    {
        if (pOffset)
        {
            pOffset[0] = pOffset[1] = 0;
        }
    }
    void GetMaterialScale(float *pScale) override
    {
        if (pScale)
        {
            pScale[0] = pScale[1] = 1;
        }
    }
    IMaterial *GetMaterialPage(void) override
    {
        return nullptr;
    }
    IMaterialVar *FindVar(const char *varName, bool *found, bool complain) override
    {
        const auto key = Name(varName);
        auto i = variables.find(key);
        const bool present = i != variables.end() && i->second->IsDefined();
        if (found)
            *found = present;
        if (i == variables.end())
        {
            auto v = std::make_unique<Variable>(this, handle, key.c_str());
            auto *p = v.get();
            variables.emplace(key, std::move(v));
            return p;
        }
        return i->second.get();
    }
    void IncrementReferenceCount(void) override
    {
        Need(API().Reference(handle, 1), "Retain material");
    }
    void DecrementReferenceCount(void) override
    {
        Need(API().Reference(handle, -1), "Release material");
    }
    int GetEnumerationID(void) const override
    {
        return int(handle);
    }
    void GetLowResColorSample(float s, float t, float *color) const override
    {
        Unsupported(__FUNCTION__);
    }
    void RecomputeStateSnapshots() override
    {
        Refresh();
    }
    bool IsTranslucent() override
    {
        return Info().alpha < 1 || (info.flags & MATERIAL_VAR_TRANSLUCENT) != 0;
    }
    bool IsAlphaTested() override
    {
        return (Info().flags & MATERIAL_VAR_ALPHATEST) != 0;
    }
    bool IsVertexLit() override
    {
        return _stricmp(Info().program, "VertexLitGeneric") == 0;
    }
    VertexFormat_t GetVertexFormat() const override
    {
        return VERTEX_POSITION | VERTEX_COLOR | VERTEX_NORMAL | VERTEX_TEXCOORD_SIZE(0, 2);
    }
    bool HasProxy(void) const override
    {
        return hasProxy;
    }
    bool UsesEnvCubemap(void) override
    {
        return Has("$envmap");
    }
    bool NeedsTangentSpace(void) override
    {
        return Has("$bumpmap");
    }
    bool NeedsPowerOfTwoFrameBufferTexture(bool bCheckSpecificToThisFrame) override
    {
        return false;
    }
    bool NeedsFullFrameBufferTexture(bool bCheckSpecificToThisFrame) override
    {
        return false;
    }
    bool NeedsSoftwareSkinning(void) override
    {
        return false;
    }
    void AlphaModulate(float alpha) override
    {
        auto value = Info();
        Need(API().State(handle, value.flags, alpha, value.color), "Set material alpha");
    }
    void ColorModulate(float r, float g, float b) override
    {
        auto value = Info();
        float color[]{r, g, b};
        Need(API().State(handle, value.flags, value.alpha, color), "Set material color");
    }
    void SetMaterialVarFlag(MaterialVarFlags_t flag, bool on) override
    {
        auto value = Info();
        value.flags = on ? value.flags | uint32_t(flag) : value.flags & ~uint32_t(flag);
        Need(API().State(handle, value.flags, value.alpha, value.color), "Set material flag");
    }
    bool GetMaterialVarFlag(MaterialVarFlags_t flag) const override
    {
        return (Info().flags & uint32_t(flag)) != 0;
    }
    void GetReflectivity(Vector &reflect) override
    {
        auto i = variables.find("$reflectivity");
        if (i != variables.end())
        {
            auto *v = i->second->GetVecValue();
            reflect.Init(v[0], v[1], v[2]);
        }
        else
            reflect.Init(0.2f, 0.2f, 0.2f);
    }
    bool GetPropertyFlag(MaterialPropertyTypes_t type) override
    {
        return false;
    }
    bool IsTwoSided() override
    {
        return GetMaterialVarFlag(MATERIAL_VAR_NOCULL);
    }
    void SetShader(const char *pShaderName) override
    {
        Need(API().Program(handle, pShaderName), "Update native material program");
    }
    int GetNumPasses(void) override
    {
        return 0;
    }
    int GetTextureMemoryBytes(void) override
    {
        return 0;
    }
    void Refresh() override
    {
        Info();
    }
    bool NeedsLightmapBlendAlpha(void) override
    {
        return _stricmp(Info().program, "WorldVertexTransition") == 0;
    }
    bool NeedsSoftwareLighting(void) override
    {
        return false;
    }
    int ShaderParamCount() const override
    {
        return int(variables.size());
    }
    IMaterialVar **GetShaderParams(void) override
    {
        parameters.clear();
        for (auto &[key, value] : variables)
            parameters.push_back(value.get());
        return parameters.empty() ? nullptr : parameters.data();
    }
    bool IsErrorMaterial() const override
    {
        return Info().error != 0;
    }
    void SetUseFixedFunctionBakedLighting(bool bEnable) override
    {
        if (bEnable)
            Unsupported(__FUNCTION__);
    }
    float GetAlphaModulation() override
    {
        return Info().alpha;
    }
    void GetColorModulation(float *r, float *g, float *b) override
    {
        auto value = Info();
        if (r)
            *r = value.color[0];
        if (g)
            *g = value.color[1];
        if (b)
            *b = value.color[2];
    }
    MorphFormat_t GetMorphFormat() const override
    {
        return 0;
    }
    IMaterialVar *FindVarFast(char const *pVarName, unsigned int *pToken) override
    {
        bool found = false;
        auto *value = FindVar(pVarName, &found, false);
        if (pToken)
            *pToken = found ? value->GetNameAsSymbol() : ~0u;
        return value;
    }
    void SetShaderAndParams(KeyValues *pKeyValues) override
    {
        KeyValues::AutoDelete consume(pKeyValues);
        Apply(pKeyValues);
    }
    const char *GetShaderName() const override
    {
        return Info().program;
    }
    void DeleteIfUnreferenced() override
    {
        /* 删除由 MaterialSystem 回收，避免在成员调用中销毁 this。 / Collected by MaterialSystem, never delete
         * this mid-call. */
    }
    bool IsSpriteCard() override
    {
        return _stricmp(Info().program, "SpriteCard") == 0;
    }
    void CallBindProxy(void *proxyData) override
    {
        if (hasProxy)
            Unsupported(__FUNCTION__);
    }
    IMaterial *CheckProxyReplacement(void *proxyData) override
    {
        if (hasProxy)
            Unsupported(__FUNCTION__);
        return this;
    }
    void RefreshPreservingMaterialVars() override
    {
        Refresh();
    }
    bool WasReloadedFromWhitelist() override
    {
        return false;
    }
    bool IsPrecached() const override
    {
        return false;
    }
};
std::map<std::string, std::unique_ptr<Material>> g_materials;
class MaterialSystem final : public IMaterialSystem
{
  public:
    uint64_t deviceObserver = 0;
    bool resourcesReleased = false;
    std::vector<MaterialBufferReleaseFunc_t> releaseCallbacks;
    std::vector<MaterialBufferRestoreFunc_t> restoreCallbacks;
    const BlueDeviceEventsAPI &Events()
    {
        return BlueWorldServiceBinding::Acquire<BlueDeviceEventsAPI>("BlueEngine_GetDeviceEventsAPI", 1);
    }
    static BlueEntityResult __cdecl OnDeviceEvent(void *user, const BlueDeviceEventInfo *event)
    {
        if (!user || !event || event->size != sizeof(*event))
            return BlueEntityResult::InvalidArgument;
        auto &self = *static_cast<MaterialSystem *>(user);
        try
        {
            if (event->event == BlueDeviceEvent::BeforeReset ||
                event->event == BlueDeviceEvent::BeforeShutdown)
                self.ReleaseResources();
            else if (event->event == BlueDeviceEvent::AfterReset ||
                     event->event == BlueDeviceEvent::AfterStartup)
                self.Restore(event->vertexLayoutChanged ? MATERIAL_RESTORE_VERTEX_FORMAT_CHANGED : 0);
            return BlueEntityResult::Ok;
        }
        catch (const std::exception &e)
        {
            BlueTier0Binding::Get().WriteText(BlueTier0LogLevel::Error, "Material device callback", e.what());
            return BlueEntityResult::InternalError;
        }
        catch (...)
        {
            return BlueEntityResult::InternalError;
        }
    }
    ~MaterialSystem()
    {
        if (deviceObserver)
            Events().Unsubscribe(deviceObserver);
    }
    void Restore(int flags)
    {
        if (!resourcesReleased)
            return;
        const auto callbacks = restoreCallbacks;
        for (auto callback : callbacks)
            if (std::find(restoreCallbacks.begin(), restoreCallbacks.end(), callback) !=
                restoreCallbacks.end())
                callback(flags);
        resourcesReleased = false;
    }
    mutable MaterialSystem_Config_t config;
    IMaterialProxyFactory *proxy = nullptr;
    bool connected = false;
    uint32_t streamSuspensions = 0;
    std::vector<ModeChangeCallbackFunc_t> modeCallbacks;
    bool pumpingModeChanges = false;
    mutable uint32_t videoGeneration = 0;
    uint32_t notifiedVideoGeneration = 0;
    void PumpModeChanges()
    {
        if (pumpingModeChanges)
            return;
        const auto device = Device();
        if (!device.ready || (notifiedVideoGeneration == BlueBridge_VideoGeneration() &&
                              config.m_VideoMode.m_Width == int(device.width) &&
                              config.m_VideoMode.m_Height == int(device.height)))
            return;
        UpdateConfigSnapshot();
        notifiedVideoGeneration = videoGeneration;
        pumpingModeChanges = true;
        struct Reset
        {
            bool &value;
            ~Reset()
            {
                value = false;
            }
        } reset{pumpingModeChanges};
        // SDK 回调只留在 Bridge；实际尺寸来自已经完成更新的原生渲染器。
        // SDK callbacks stay in Bridge; dimensions come from the native renderer after its resize.
        const auto callbacks = modeCallbacks;
        for (auto callback : callbacks)
            if (std::find(modeCallbacks.begin(), modeCallbacks.end(), callback) != modeCallbacks.end())
                callback();
    }
    void UpdateConfigSnapshot() const
    {
        auto d = Device();
        config.m_VideoMode.m_Width = int(d.width);
        config.m_VideoMode.m_Height = int(d.height);
        config.m_VideoMode.m_Format = IMAGE_FORMAT_RGBA8888;
        config.dxSupportLevel = g_hardware.GetDXSupportLevel();
        BlueBridge_ReadVideoConfig(config);
        videoGeneration = BlueBridge_VideoGeneration();
        config.SetFlag(MATSYS_VIDCFG_FLAGS_ENABLE_HDR, false);
    }
    Material *Create(const char *rawName, const char *group, KeyValues *kv, bool error)
    {
        const auto name = Name(rawName);
        auto found = g_materials.find(name);
        if (found != g_materials.end())
            return found->second.get();
        if (g_materials.size() >= 65534)
            throw std::runtime_error("Material handle table exhausted.");
        BlueMaterialDescription desc{sizeof(desc),   name.c_str(), group ? group : "Other textures",
                                     kv->GetName(),  nullptr,      0,
                                     uint32_t(error)};
        uint64_t id = 0;
        Need(API().Create(&desc, &id), "Create native material");
        if (id >= 65535)
        {
            API().Erase(id);
            throw std::runtime_error("SDK material handle space exhausted.");
        }
        try
        {
            auto value = std::make_unique<Material>(id);
            value->Apply(kv);
            auto *result = value.get();
            g_materials.emplace(name, std::move(value));
            return result;
        }
        catch (...)
        {
            API().Erase(id);
            throw;
        }
    }
    Material *Find(const char *rawName, const char *group, bool complain)
    {
        const auto name = Name(rawName);
        auto found = g_materials.find(name);
        if (found != g_materials.end())
            return found->second.get();
        const auto *content = BlueBridge_GetConfiguredServerContent();
        BlueSource::MaterialAsset asset;
        std::string error;
        if (content && BlueSource::LoadVmt(*content, name, asset, error))
        {
            auto *kv = new KeyValues(asset.shaderName.c_str());
            KeyValues::AutoDelete consume(kv);
            std::function<void(KeyValues *, const BlueSource::KeyValuesNode &)> convert =
                [&](KeyValues *target, const BlueSource::KeyValuesNode &source) {
                    for (const auto &child : source.children)
                    {
                        if (child.children.empty())
                            target->SetString(child.key.c_str(), child.value.c_str());
                        else
                        {
                            auto *block = new KeyValues(child.key.c_str());
                            target->AddSubKey(block);
                            convert(block, child);
                        }
                    }
                };
            convert(kv, asset.definition);
            return Create(name.c_str(), group, kv, false);
        }
        if (complain)
            BlueTier0Binding::Get().WriteText(BlueTier0LogLevel::Warning, "MaterialSystem", error.c_str());
        auto *kv = new KeyValues("UnlitGeneric");
        KeyValues::AutoDelete consume(kv);
        kv->SetInt("$error", 1);
        return Create(name.c_str(), group, kv, true);
    }

    bool Connect(CreateInterfaceFn factory) override
    {
        return factory != nullptr;
    }
    void Disconnect() override
    {
        connected = false;
    }
    void *QueryInterface(const char *pInterfaceName) override
    {
        if (!pInterfaceName)
            return nullptr;
        if (!strcmp(pInterfaceName, MATERIAL_SYSTEM_INTERFACE_VERSION) ||
            !strcmp(pInterfaceName, MATERIAL_SYSTEM_INTERFACE_VERSION_OLD))
            return static_cast<IMaterialSystem *>(this);
        if (!strcmp(pInterfaceName, MATERIALSYSTEM_HARDWARECONFIG_INTERFACE_VERSION))
            return &g_hardware;
        return nullptr;
    }
    InitReturnVal_t Init() override
    {
        if (!Device().ready)
            return INIT_FAILED;
        if (!deviceObserver &&
            Events().Subscribe(OnDeviceEvent, this, &deviceObserver) != BlueEntityResult::Ok)
            return INIT_FAILED;
        return INIT_OK;
    }
    void Shutdown() override
    {
        connected = false;
    }
    CreateInterfaceFn Init(char const *pShaderAPIDLL, IMaterialProxyFactory *pMaterialProxyFactory,
                           CreateInterfaceFn fileSystemFactory, CreateInterfaceFn cvarFactory) override
    {
        Unsupported(__FUNCTION__);
    }
    void SetShaderAPI(char const *pShaderAPIDLL) override
    {
        Unsupported(__FUNCTION__);
    }
    void SetAdapter(int nAdapter, int nFlags) override
    {
        Unsupported(__FUNCTION__);
    }
    void ModInit() override
    {
        connected = true;
    }
    void ModShutdown() override
    {
        connected = false;
    }
    void SetThreadMode(MaterialThreadMode_t mode, int nServiceThread = -1) override
    {
        if (mode != MATERIAL_SINGLE_THREADED)
            Unsupported(__FUNCTION__);
    }
    MaterialThreadMode_t GetThreadMode() override
    {
        return MATERIAL_SINGLE_THREADED;
    }
    bool IsRenderThreadSafe() override
    {
        return false;
    }
    void ExecuteQueued() override
    {
        /* 当前没有渲染队列。 / No render queue exists in this synchronous provider. */
    }
    IMaterialSystemHardwareConfig *GetHardwareConfig(const char *pVersion, int *returnCode) override
    {
        void *value = QueryInterface(pVersion);
        if (returnCode)
            *returnCode = value ? 0 : 1;
        return value == &g_hardware ? &g_hardware : nullptr;
    }
    bool UpdateConfig(bool bForceUpdate) override
    {
        BlueBridge_PumpVideoSettings();
        const bool changed = videoGeneration != BlueBridge_VideoGeneration();
        UpdateConfigSnapshot();
        return changed;
    }
    bool OverrideConfig(const MaterialSystem_Config_t &config, bool bForceUpdate) override
    {
        return BlueBridge_RequestVideoConfig(config);
    }
    const MaterialSystem_Config_t &GetCurrentConfigForVideoCard() const override
    {
        // 引用必须反映已应用的真实配置，不能返回创建适配器时留下的旧快照。
        // The reference must reflect the applied native configuration, not the construction-time snapshot.
        UpdateConfigSnapshot();
        return config;
    }
    bool GetRecommendedConfigurationInfo(int nDXLevel, KeyValues *pKeyValues) override
    {
        return BlueBridge_RecommendVideoConfig(nDXLevel > 0 ? nDXLevel : g_hardware.GetDXSupportLevel(), pKeyValues);
    }
    int GetDisplayAdapterCount() const override
    {
        return Device().ready ? 1 : 0;
    }
    int GetCurrentAdapter() const override
    {
        return Device().ready ? 0 : -1;
    }
    void GetDisplayAdapterInfo(int adapter, MaterialAdapterInfo_t &info) const override
    {
        if (adapter != 0)
            throw std::invalid_argument("The active renderer exposes one logical adapter.");
        const auto &graphics =
            BlueWorldServiceBinding::Acquire<BlueGraphicsAdapterAPI>("BlueEngine_GetGraphicsAdapterAPI", 1);
        BlueGraphicsAdapterInfo actual{};
        actual.size = sizeof(actual);
        Need(graphics.Current(&actual), "Read real graphics adapter");
        info = {};
        strncpy_s(info.m_pDriverName, actual.description, _TRUNCATE);
        info.m_VendorID = actual.vendor;
        info.m_DeviceID = actual.device;
        info.m_SubSysID = actual.subsystem;
        info.m_Revision = actual.revision;
        info.m_nDriverVersionHigh = unsigned(actual.driverVersion >> 32);
        info.m_nDriverVersionLow = unsigned(actual.driverVersion);
        info.m_nDXSupportLevel = info.m_nMaxDXSupportLevel = g_hardware.GetDXSupportLevel();
    }
    int GetModeCount(int adapter) const override
    {
        if (adapter != 0)
            return 0;
        const auto &graphics =
            BlueWorldServiceBinding::Acquire<BlueGraphicsAdapterAPI>("BlueEngine_GetGraphicsAdapterAPI", 1);
        uint32_t count = 0;
        const auto r = graphics.Modes(nullptr, 0, &count);
        if (r != R::BufferTooSmall)
            Need(r, "Enumerate actual display modes");
        return int(count);
    }
    void GetModeInfo(int adapter, int mode, MaterialVideoMode_t &info) const override
    {
        if (adapter != 0 || mode < 0)
            throw std::invalid_argument("Invalid logical adapter or mode.");
        const auto &graphics =
            BlueWorldServiceBinding::Acquire<BlueGraphicsAdapterAPI>("BlueEngine_GetGraphicsAdapterAPI", 1);
        uint32_t count = 0;
        const auto r = graphics.Modes(nullptr, 0, &count);
        if (r != R::BufferTooSmall)
            Need(r, "Read display mode count");
        std::vector<BlueGraphicsMode> modes(count);
        Need(graphics.Modes(modes.data(), count, &count), "Read actual display modes");
        if (size_t(mode) >= modes.size())
            throw std::out_of_range("Display mode index.");
        const auto &actual = modes[mode];
        info = {actual.width, actual.height, IMAGE_FORMAT_RGBA8888, actual.refresh};
    }
    void AddModeChangeCallBack(ModeChangeCallbackFunc_t func) override
    {
        if (func && std::find(modeCallbacks.begin(), modeCallbacks.end(), func) == modeCallbacks.end())
            modeCallbacks.push_back(func);
    }
    void GetDisplayMode(MaterialVideoMode_t &mode) const override
    {
        const auto &graphics =
            BlueWorldServiceBinding::Acquire<BlueGraphicsAdapterAPI>("BlueEngine_GetGraphicsAdapterAPI", 1);
        BlueGraphicsMode actual{};
        Need(graphics.Desktop(&actual), "Read actual desktop mode");
        mode = {actual.width, actual.height, IMAGE_FORMAT_RGBA8888, actual.refresh};
    }
    bool SetMode(void *hwnd, const MaterialSystem_Config_t &config) override
    {
        return BlueBridge_RequestVideoConfig(config);
    }
    bool SupportsMSAAMode(int nMSAAMode) override
    {
        return BlueBridge_SupportsVideoSamples(nMSAAMode);
    }
    const MaterialSystemHardwareIdentifier_t &GetVideoCardIdentifier(void) const override
    {
        Unsupported(__FUNCTION__);
    }
    void SpewDriverInfo() const override
    {
        auto d = Device();
        BlueTier0Binding::Get().WriteText(BlueTier0LogLevel::Info, "MaterialSystem", d.name);
    }
    void GetDXLevelDefaults(uint &max_dxlevel, uint &recommended_dxlevel) override
    {
        max_dxlevel = recommended_dxlevel = uint(g_hardware.GetDXSupportLevel());
    }
    void GetBackBufferDimensions(int &width, int &height) const override
    {
        const auto d = Device();
        width = int(d.width);
        height = int(d.height);
    }
    ImageFormat GetBackBufferFormat() const override
    {
        return IMAGE_FORMAT_RGBA8888;
    }
    bool SupportsHDRMode(HDRType_t nHDRModede) override
    {
        return nHDRModede == HDR_TYPE_NONE;
    }
    bool AddView(void *hwnd) override
    {
        Unsupported(__FUNCTION__);
    }
    void RemoveView(void *hwnd) override
    {
        Unsupported(__FUNCTION__);
    }
    void SetView(void *hwnd) override
    {
        Unsupported(__FUNCTION__);
    }
    void BeginFrame(float frameTime) override
    {
        Unsupported(__FUNCTION__);
    }
    void EndFrame() override
    {
        Unsupported(__FUNCTION__);
    }
    void Flush(bool flushHardware) override
    {
        Unsupported(__FUNCTION__);
    }
    void SwapBuffers() override
    {
        Unsupported(__FUNCTION__);
    }
    void EvictManagedResources() override
    {
        Unsupported(__FUNCTION__);
    }
    void ReleaseResources(void) override
    {
        if (resourcesReleased)
            return;
        const auto callbacks = releaseCallbacks;
        for (auto callback : callbacks)
            if (std::find(releaseCallbacks.begin(), releaseCallbacks.end(), callback) !=
                releaseCallbacks.end())
                callback();
        resourcesReleased = true;
    }
    void ReacquireResources(void) override
    {
        Restore(0);
    }
    void AddReleaseFunc(MaterialBufferReleaseFunc_t func) override
    {
        if (func &&
            std::find(releaseCallbacks.begin(), releaseCallbacks.end(), func) == releaseCallbacks.end())
            releaseCallbacks.push_back(func);
    }
    void RemoveReleaseFunc(MaterialBufferReleaseFunc_t func) override
    {
        std::erase(releaseCallbacks, func);
    }
    void AddRestoreFunc(MaterialBufferRestoreFunc_t func) override
    {
        if (func &&
            std::find(restoreCallbacks.begin(), restoreCallbacks.end(), func) == restoreCallbacks.end())
            restoreCallbacks.push_back(func);
    }
    void RemoveRestoreFunc(MaterialBufferRestoreFunc_t func) override
    {
        std::erase(restoreCallbacks, func);
    }
    void ResetTempHWMemory(bool bExitingLevel) override
    {
        Unsupported(__FUNCTION__);
    }
    void HandleDeviceLost() override
    {
        Unsupported(__FUNCTION__);
    }
    int ShaderCount() const override
    {
        Unsupported(__FUNCTION__);
    }
    int GetShaders(int nFirstShader, int nMaxCount, IShader **ppShaderList) const override
    {
        Unsupported(__FUNCTION__);
    }
    int ShaderFlagCount() const override
    {
        Unsupported(__FUNCTION__);
    }
    const char *ShaderFlagName(int nIndex) const override
    {
        Unsupported(__FUNCTION__);
    }
    void GetShaderFallback(const char *pShaderName, char *pFallbackShader, int nFallbackLength) override
    {
        Unsupported(__FUNCTION__);
    }
    IMaterialProxyFactory *GetMaterialProxyFactory() override
    {
        return proxy;
    }
    void SetMaterialProxyFactory(IMaterialProxyFactory *pFactory) override
    {
        proxy = pFactory;
    }
    void EnableEditorMaterials() override
    {
        Unsupported(__FUNCTION__);
    }
    void SetInStubMode(bool bInStubMode) override
    {
        if (bInStubMode)
            throw std::invalid_argument("Stub rendering is disabled.");
    }
    void DebugPrintUsedMaterials(const char *pSearchSubString, bool bVerbose) override
    {
        for (const auto &[name, mat] : g_materials)
            if (mat->Info().references &&
                (!pSearchSubString || name.find(pSearchSubString) != std::string::npos))
                BlueTier0Binding::Get().WriteText(BlueTier0LogLevel::Info, "MaterialSystem", name.c_str());
    }
    void DebugPrintUsedTextures(void) override
    {
        Unsupported(__FUNCTION__);
    }
    void ToggleSuppressMaterial(char const *pMaterialName) override
    {
        Unsupported(__FUNCTION__);
    }
    void ToggleDebugMaterial(char const *pMaterialName) override
    {
        Unsupported(__FUNCTION__);
    }
    bool UsingFastClipping(void) override
    {
        return false;
    }
    int StencilBufferBits(void) override
    {
        return g_hardware.StencilBufferBits();
    }
    void UncacheAllMaterials() override
    {
        UncacheUnusedMaterials(false);
    }
    void UncacheUnusedMaterials(bool bRecomputeStateSnapshots) override
    {
        for (auto i = g_materials.begin(); i != g_materials.end();)
        {
            auto *value = i->second.get();
            if (!value->Info().references)
            {
                Need(API().Erase(value->handle), "Collect unused material");
                i = g_materials.erase(i);
            }
            else
                ++i;
        }
    }
    void CacheUsedMaterials() override
    {
        for (auto &[name, mat] : g_materials)
            if (mat->Info().references)
                mat->Refresh();
    }
    void ReloadTextures() override
    {
        Unsupported(__FUNCTION__);
    }
    void ReloadMaterials(const char *pSubString) override
    {
        Unsupported(__FUNCTION__);
    }
    IMaterial *CreateMaterial(const char *pMaterialName, KeyValues *pVMTKeyValues) override
    {
        if (!pVMTKeyValues)
            throw std::invalid_argument("Null VMT.");
        KeyValues::AutoDelete consume(pVMTKeyValues);
        return Create(pMaterialName, "Other textures", pVMTKeyValues, false);
    }
    IMaterial *FindMaterial(char const *pMaterialName, const char *pTextureGroupName, bool complain,
                            const char *pComplainPrefix) override
    {
        return Find(pMaterialName, pTextureGroupName, complain);
    }
    bool IsMaterialLoaded(char const *pMaterialName) override
    {
        return g_materials.count(Name(pMaterialName)) != 0;
    }
    MaterialHandle_t FirstMaterial() const override
    {
        return g_materials.empty() ? InvalidMaterial()
                                   : MaterialHandle_t(g_materials.begin()->second->handle);
    }
    MaterialHandle_t NextMaterial(MaterialHandle_t h) const override
    {
        bool found = false;
        for (const auto &[name, mat] : g_materials)
        {
            if (found)
                return MaterialHandle_t(mat->handle);
            if (mat->handle == h)
                found = true;
        }
        return InvalidMaterial();
    }
    MaterialHandle_t InvalidMaterial() const override
    {
        return MaterialHandle_t(~0u);
    }
    IMaterial *GetMaterial(MaterialHandle_t h) const override
    {
        for (auto &[name, mat] : g_materials)
            if (mat->handle == h)
                return mat.get();
        return nullptr;
    }
    int GetNumMaterials() const override
    {
        return int(g_materials.size());
    }
    void SetAsyncTextureLoadCache(void *hFileCache) override
    {
        Unsupported(__FUNCTION__);
    }
    ITexture *FindTexture(char const *pTextureName, const char *pTextureGroupName, bool complain,
                          int nAdditionalCreationFlags) override
    {
        Unsupported(__FUNCTION__);
    }
    bool IsTextureLoaded(char const *pTextureName) const override
    {
        Unsupported(__FUNCTION__);
    }
    ITexture *CreateProceduralTexture(const char *pTextureName, const char *pTextureGroupName, int w, int h,
                                      ImageFormat fmt, int nFlags) override
    {
        Unsupported(__FUNCTION__);
    }
    void BeginRenderTargetAllocation() override
    {
        Unsupported(__FUNCTION__);
    }
    void EndRenderTargetAllocation() override
    {
        Unsupported(__FUNCTION__);
    }
    ITexture *CreateRenderTargetTexture(int w, int h, RenderTargetSizeMode_t sizeMode, ImageFormat format,
                                        MaterialRenderTargetDepth_t depth) override
    {
        Unsupported(__FUNCTION__);
    }
    ITexture *CreateNamedRenderTargetTextureEx(const char *pRTName, int w, int h,
                                               RenderTargetSizeMode_t sizeMode, ImageFormat format,
                                               MaterialRenderTargetDepth_t depth, unsigned int textureFlags,
                                               unsigned int renderTargetFlags) override
    {
        Unsupported(__FUNCTION__);
    }
    ITexture *CreateNamedRenderTargetTexture(const char *pRTName, int w, int h,
                                             RenderTargetSizeMode_t sizeMode, ImageFormat format,
                                             MaterialRenderTargetDepth_t depth, bool bClampTexCoords,
                                             bool bAutoMipMap) override
    {
        Unsupported(__FUNCTION__);
    }
    ITexture *CreateNamedRenderTargetTextureEx2(const char *pRTName, int w, int h,
                                                RenderTargetSizeMode_t sizeMode, ImageFormat format,
                                                MaterialRenderTargetDepth_t depth, unsigned int textureFlags,
                                                unsigned int renderTargetFlags) override
    {
        Unsupported(__FUNCTION__);
    }
    void BeginLightmapAllocation() override
    {
        Unsupported(__FUNCTION__);
    }
    void EndLightmapAllocation() override
    {
        Unsupported(__FUNCTION__);
    }
    int AllocateLightmap(int width, int height, int offsetIntoLightmapPage[2], IMaterial *pMaterial) override
    {
        Unsupported(__FUNCTION__);
    }
    int AllocateWhiteLightmap(IMaterial *pMaterial) override
    {
        Unsupported(__FUNCTION__);
    }
    void UpdateLightmap(int lightmapPageID, int lightmapSize[2], int offsetIntoLightmapPage[2],
                        float *pFloatImage, float *pFloatImageBump1, float *pFloatImageBump2,
                        float *pFloatImageBump3) override
    {
        Unsupported(__FUNCTION__);
    }
    int GetNumSortIDs() override
    {
        Unsupported(__FUNCTION__);
    }
    void GetSortInfo(MaterialSystem_SortInfo_t *sortInfoArray) override
    {
        Unsupported(__FUNCTION__);
    }
    void GetLightmapPageSize(int lightmap, int *width, int *height) const override
    {
        Unsupported(__FUNCTION__);
    }
    void ResetMaterialLightmapPageInfo() override
    {
        Unsupported(__FUNCTION__);
    }
    void ClearBuffers(bool bClearColor, bool bClearDepth, bool bClearStencil) override
    {
        Unsupported(__FUNCTION__);
    }
    IMatRenderContext *GetRenderContext() override
    {
        return BlueBridge_GetMaterialRenderContext();
    }
    bool SupportsShadowDepthTextures(void) override
    {
        return false;
    }
    void BeginUpdateLightmaps(void) override
    {
        Unsupported(__FUNCTION__);
    }
    void EndUpdateLightmaps(void) override
    {
        Unsupported(__FUNCTION__);
    }
    MaterialLock_t Lock() override
    {
        Unsupported(__FUNCTION__);
    }
    void Unlock(MaterialLock_t) override
    {
        Unsupported(__FUNCTION__);
    }
    ImageFormat GetShadowDepthTextureFormat() override
    {
        return IMAGE_FORMAT_UNKNOWN;
    }
    bool SupportsFetch4(void) override
    {
        return false;
    }
    IMatRenderContext *CreateRenderContext(MaterialContextType_t type) override
    {
        Unsupported(__FUNCTION__);
    }
    IMatRenderContext *SetRenderContext(IMatRenderContext *) override
    {
        Unsupported(__FUNCTION__);
    }
    bool SupportsCSAAMode(int nNumSamples, int nQualityLevel) override
    {
        return false;
    }
    void RemoveModeChangeCallBack(ModeChangeCallbackFunc_t func) override
    {
        std::erase(modeCallbacks, func);
    }
    IMaterial *FindProceduralMaterial(const char *pMaterialName, const char *pTextureGroupName,
                                      KeyValues *pVMTKeyValues) override
    {
        auto i = g_materials.find(Name(pMaterialName));
        if (i != g_materials.end())
        {
            if (pVMTKeyValues)
                pVMTKeyValues->deleteThis();
            return i->second.get();
        }
        if (!pVMTKeyValues)
            return Find(pMaterialName, pTextureGroupName, true);
        KeyValues::AutoDelete consume(pVMTKeyValues);
        return Create(pMaterialName, pTextureGroupName, pVMTKeyValues, false);
    }
    ImageFormat GetNullTextureFormat() override
    {
        return IMAGE_FORMAT_UNKNOWN;
    }
    void AddTextureAlias(const char *pAlias, const char *pRealName) override
    {
        Unsupported(__FUNCTION__);
    }
    void RemoveTextureAlias(const char *pAlias) override
    {
        Unsupported(__FUNCTION__);
    }
    int AllocateDynamicLightmap(int lightmapSize[2], int *pOutOffsetIntoPage, int frameID) override
    {
        Unsupported(__FUNCTION__);
    }
    void SetExcludedTextures(const char *pScriptName) override
    {
        Unsupported(__FUNCTION__);
    }
    void UpdateExcludedTextures(void) override
    {
        Unsupported(__FUNCTION__);
    }
    bool IsInFrame() const override
    {
        return false;
    }
    void CompactMemory() override
    {
        Unsupported(__FUNCTION__);
    }
    void ReloadFilesInList(IFileList *pFilesToReload) override
    {
        Unsupported(__FUNCTION__);
    }
    bool AllowThreading(bool bAllow, int nServiceThread) override
    {
        return false;
    }
    IMaterial *FindMaterialEx(char const *pMaterialName, const char *pTextureGroupName, int nContext,
                              bool complain, const char *pComplainPrefix) override
    {
        return Find(pMaterialName, pTextureGroupName, complain);
    }
    void SetRenderTargetFrameBufferSizeOverrides(int nWidth, int nHeight) override
    {
        Unsupported(__FUNCTION__);
    }
    void GetRenderTargetFrameBufferDimensions(int &nWidth, int &nHeight) override
    {
        GetBackBufferDimensions(nWidth, nHeight);
    }
    char *GetDisplayDeviceName() const override
    {
        return nullptr;
    }
    ITexture *CreateTextureFromBits(int w, int h, int mips, ImageFormat fmt, int srcBufferSize,
                                    byte *srcBits) override
    {
        Unsupported(__FUNCTION__);
    }
    void OverrideRenderTargetAllocation(bool rtAlloc) override
    {
        Unsupported(__FUNCTION__);
    }
    ITextureCompositor *NewTextureCompositor(int w, int h, const char *pCompositeName, int nTeamNum,
                                             uint64 randomSeed, KeyValues *stageDesc,
                                             uint32 texCompositeCreateFlags) override
    {
        Unsupported(__FUNCTION__);
    }
    void AsyncFindTexture(const char *pFilename, const char *pTextureGroupName,
                          IAsyncTextureOperationReceiver *pRecipient, void *pExtraArgs, bool bComplain,
                          int nAdditionalCreationFlags) override
    {
        Unsupported(__FUNCTION__);
    }
    ITexture *CreateNamedTextureFromBitsEx(const char *pName, const char *pTextureGroupName, int w, int h,
                                           int mips, ImageFormat fmt, int srcBufferSize, byte *srcBits,
                                           int nFlags) override
    {
        Unsupported(__FUNCTION__);
    }
    bool AddTextureCompositorTemplate(const char *pName, KeyValues *pTmplDesc,
                                      int nTexCompositeTemplateFlags) override
    {
        Unsupported(__FUNCTION__);
    }
    bool VerifyTextureCompositorTemplates() override
    {
        Unsupported(__FUNCTION__);
    }
    RenderBackend_t GetRenderBackend() const override
    {
        const auto d = Device();
        if (std::strstr(d.name, "Vulkan"))
            return RENDER_BACKEND_VULKAN;
        if (std::strstr(d.name, "OpenGL"))
            return RENDER_BACKEND_TOGL;
        return RENDER_BACKEND_UNKNOWN;
    }
    void SuspendTextureStreaming() override
    {
        ++streamSuspensions;
    }
    void ResumeTextureStreaming() override
    {
        if (!streamSuspensions)
            throw std::logic_error("Unbalanced texture streaming resume.");
        --streamSuspensions;
    }
};

std::unique_ptr<MaterialSystem> g_system;
} // namespace
bool BlueBridge_InitializeMaterialSystem()
{
    if (g_system)
        return true;
    try
    {
        const auto &api = API();
        if (!api.Create || !api.Find || !api.Read || !api.Property || !api.SetProperty || !api.Reference ||
            !api.State || !api.Device || !api.Erase || !api.Program)
            throw std::runtime_error("Engine material API is incomplete.");
        auto provider = std::make_unique<MaterialSystem>();
        provider->UpdateConfigSnapshot();
        if (provider->Init() != INIT_OK)
            return false;
        if (BlueBridge_RegisterSourceTestInterface(MATERIAL_SYSTEM_INTERFACE_VERSION,
                                                   static_cast<IMaterialSystem *>(provider.get())) != 1u)
            return false;
        if (BlueBridge_RegisterSourceTestInterface(MATERIAL_SYSTEM_INTERFACE_VERSION_OLD,
                                                   static_cast<IMaterialSystem *>(provider.get())) != 1u)
        {
            BlueBridge_UnregisterSourceTestInterface(MATERIAL_SYSTEM_INTERFACE_VERSION, provider.get());
            return false;
        }
        if (BlueBridge_RegisterSourceTestInterface(MATERIALSYSTEM_HARDWARECONFIG_INTERFACE_VERSION,
                                                   &g_hardware) != 1u)
        {
            BlueBridge_UnregisterSourceTestInterface(MATERIAL_SYSTEM_INTERFACE_VERSION, provider.get());
            BlueBridge_UnregisterSourceTestInterface(MATERIAL_SYSTEM_INTERFACE_VERSION_OLD, provider.get());
            return false;
        }
        g_system = std::move(provider);
        BlueTier0Binding::Get().WriteText(
            BlueTier0LogLevel::Info, "MaterialSystem",
            "Native material catalog, SDK material parameters and actual bgfx capabilities connected.");
        return true;
    }
    catch (const std::exception &e)
    {
        BlueTier0Binding::Get().WriteText(BlueTier0LogLevel::Error, "MaterialSystem", e.what());
        return false;
    }
}
void BlueBridge_ShutdownMaterialSystem()
{
    if (!g_system)
        return;
    BlueBridge_UnregisterSourceTestInterface(MATERIAL_SYSTEM_INTERFACE_VERSION, g_system.get());
    BlueBridge_UnregisterSourceTestInterface(MATERIAL_SYSTEM_INTERFACE_VERSION_OLD, g_system.get());
    BlueBridge_UnregisterSourceTestInterface(MATERIALSYSTEM_HARDWARECONFIG_INTERFACE_VERSION, &g_hardware);
    BlueBridge_ShutdownMaterialRenderContext();
    for (auto &[name, mat] : g_materials)
    {
        auto references = mat->Info().references;
        if (references)
            API().Reference(mat->handle, -references);
        API().Erase(mat->handle);
    }
    g_materials.clear();
    g_system.reset();
}

// 只借用 Bridge 创建的材质外壳，不把 SDK 指针传给 Core。
// Borrow only Bridge-owned material wrappers; no SDK pointer enters Core.
uint64_t BlueBridge_GetNativeMaterialHandle(IMaterial *material)
{
    if (!material)
        return 0;
    for (const auto &item : g_materials)
        if (item.second.get() == material)
            return item.second->handle;
    throw std::invalid_argument("Material was not created by the Blue material adapter.");
}
void BlueBridge_PumpMaterialModeChanges()
{
    if (g_system)
        g_system->PumpModeChanges();
}
IMaterial *BlueBridge_FindMaterial(const char *name)
{
    return g_system?g_system->Find(name,TEXTURE_GROUP_OTHER,true):nullptr;
}
