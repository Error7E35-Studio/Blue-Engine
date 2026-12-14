// Copyright (c) 2026 Error7E35 Studio (Blue Engine contributions).
// See the repository LICENSE.txt for Blue Engine licensing terms.

#include "../../Blue Engine Core/Engine/BlueModelKindAPI.h"
// Source SDK ABI 和可写 Studio 外壳留在 Bridge；模型真值和缓存引用在 Core。
// SDK ABI/writable studio shadows stay in Bridge; Core owns model/cache state.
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
#include "BridgeExport.h"
#include "SourceEngineServerBase.h"
#include "SourceSceneCodec.h"
#include "SourceWorldBrushInfo.h"
#include "BlueClientSceneAPI.h"
#include "BlueClientHostAPI.h"
#include "datacache/imdlcache.h"
#include "engine/ivmodelinfo.h"
#include "model_types.h"
#include "tier1/utlbuffer.h"
#include <cassert>
#include <functional>
#include <map>
#include <set>
#include <type_traits>
#include <unordered_map>

extern "C" uint32_t __cdecl BlueBridge_RegisterSourceTestInterface(const char *, void *);
void BlueBridge_UnregisterSourceTestInterface(const char *, void *);
bool BlueBridge_SampleSurface(const char*,const float*,const float*,const float*,const float*,float*,char*,uint32_t);
void BlueBridge_WorldPointLight(int,const float*,float*);
BlueSource::EngineServerBase *BlueBridge_GetConfiguredEngineServer();
vcollide_t* BlueBridge_GetModelVCollide(const char*,const char*);
BlueClientHost BlueBridge_GetNativeClientHost();

namespace
{
using Result = BlueEntityResult;
void Need(Result status, const char *operation)
{
    if (status != Result::Ok)
        throw std::runtime_error(std::string(operation) +
                                 ": Engine status=" + std::to_string(uint32_t(status)));
}
void ModelLog(const char *text)
{
    BlueTier0Binding::Get().WriteText(BlueTier0LogLevel::Error, "ModelInfo", text);
}
const BlueModelQueryAPI &Query()
{
    return BlueWorldServiceBinding::Acquire<BlueModelQueryAPI>("BlueEngine_GetModelQueryAPI", 1);
}
const BlueModelAssetAPI &Assets()
{
    return BlueWorldServiceBinding::Acquire<BlueModelAssetAPI>("BlueEngine_GetModelAssetAPI", 1);
}
[[noreturn]] void Unsupported(const char *operation)
{
    throw std::runtime_error(std::string(operation) +
                             " requires the corresponding physics/render/animation adapter.");
}

struct ModelIdentity
{
    BlueModelCatalog catalog = 0;
    uint32_t index = 0, resource = 0;
};
struct StudioShadow
{
    uint32_t resource = 0;
    bool nativePin = false;
    std::vector<uint64_t> storage;
    std::vector<uint8_t> vertices, stream;
    std::map<int, std::vector<uint8_t>> decodedBlocks;
    std::vector<uint16_t> autoplay;
    bool autoplayMerged=false;
    std::unique_ptr<virtualmodel_t> virtualModel;
    std::string text;
    void *user = nullptr;
    studiohdr_t *Header()
    {
        return storage.empty() ? nullptr : reinterpret_cast<studiohdr_t *>(storage.data());
    }
    byte *AnimationBlock(int block)
    {
        auto *header = Header();
        if (!header || block <= 0 || block >= header->numanimblocks)
            return nullptr;
        const auto *range = header->pAnimBlock(block);
        if (range->datastart < 0 || range->dataend < range->datastart ||
            uint64_t(range->dataend) > stream.size())
            throw std::runtime_error("Animation block exceeds its actual stream.");
        const auto size = uint32_t(range->dataend - range->datastart);
        if (!size)
            return nullptr;
        auto *data = stream.data() + range->datastart;
        if (!BlueSource::SceneIsCompressed(data, size))
            return data;
        auto found = decodedBlocks.find(block);
        if (found == decodedBlocks.end())
        {
            // Source LZMA 在边界解码，绝不把压缩字节当作动画结构返回。
            // Decode Source LZMA before exposing any SDK animation pointer.
            auto decoded = BlueSource::DecodeSceneBytes(std::vector<uint8_t>(data, data + size));
            found = decodedBlocks.emplace(block, std::move(decoded)).first;
        }
        return found->second.data();
    }
};

class ModelState
{
  public:
    explicit ModelState(BlueSource::EngineServerBase &server) : server(server), thread(GetCurrentThreadId())
    {
    }
    ~ModelState()
    {
        // ABI 外壳存活期间保持 Core 数据有效，析构后归还内部 pin。
        // Keep Core payloads alive throughout shadow lifetimes, then release pins.
        for (auto &entry : shadows)
            if (entry.second->nativePin)
            {
                uint32_t count = 0;
                Query().Lock(entry.first, -1, &count);
            }
    }
    void Thread() const
    {
        if (GetCurrentThreadId() != thread)
            throw std::runtime_error("ModelInfo requires the Source host thread.");
    }
    uint64_t Catalog() const
    {
        Thread();
        const auto value = server.ModelCatalog();
        if (!value)
            throw std::runtime_error("No current model catalog.");
        return value;
    }
    BlueModelQueryInfo Info(uint32_t resource) const
    {
        Thread();
        BlueModelQueryInfo info{};
        info.size = sizeof(info);
        Need(Query().Info(resource, &info), "Read authoritative model metadata");
        return info;
    }
    std::vector<uint8_t> Bytes(uint32_t resource, uint32_t part) const
    {
        uint32_t count = 0;
        const auto status = Query().Read(resource, part, nullptr, 0, &count);
        if (status != Result::Ok && status != Result::BufferTooSmall)
            Need(status, "Count model payload bytes");
        std::vector<uint8_t> bytes(count);
        Need(Query().Read(resource, part, bytes.data(), count, &count), "Read model payload bytes");
        return bytes;
    }
    uint32_t Resource(int index) const
    {
        if (index == 0 || index == -1)
            return 0;
        const bool dynamic = index < -1;
        if (dynamic && (index & 1))
            throw std::runtime_error("Client-only dynamic index used on the server.");
        const int64_t native = dynamic ? (-2 - int64_t(index)) / 2 + 1 : index;
        if (native <= 0 || native > 65535)
            return 0;
        if (dynamic)
        {
            BlueModelQueryInfo info{};
            info.size = sizeof(info);
            const auto status = Query().Info(uint32_t(native), &info);
            if (status == Result::InvalidHandle)
                return 0;
            Need(status, "Resolve global dynamic model");
            return info.dynamic ? uint32_t(native) : 0;
        }
        uint32_t resource = 0;
        const auto found = Query().Acquire(Catalog(), uint32_t(native), &resource);
        if (found == Result::InvalidArgument || found == Result::NotReady)
            return 0;
        Need(found, "Resolve current model resource");
        if (dynamic && !Info(resource).dynamic)
            return 0;
        return resource;
    }
    const model_t *Model(int index)
    {
        Thread();
        const auto resource = Resource(index);
        if (!resource)
            return nullptr;
        const auto native = uint32_t(index < -1 ? (-2 - int64_t(index)) / 2 + 1 : index);
        const auto key = Info(resource).dynamic ? std::make_pair(uint64_t(0), resource)
                                                : std::make_pair(Catalog(), native);
        auto found = identities.find(key);
        if (found == identities.end())
        {
            auto identity = std::make_unique<ModelIdentity>();
            identity->catalog = key.first;
            identity->index = native;
            identity->resource = resource;
            const auto *address = identity.get();
            identityAddresses.insert(address);
            found = identities.emplace(key, std::move(identity)).first;
        }
        // model_t 在公开 SDK 中是不透明类型；只往返我们自己的身份令牌。
        // Never guess model_t's private layout or dereference a foreign token.
        return reinterpret_cast<const model_t *>(found->second.get());
    }
    const ModelIdentity &Identity(const model_t *model,bool validateResource=true) const
    {
        Thread();
        const auto *identity = reinterpret_cast<const ModelIdentity *>(model);
        if (!model) {
            void *stack[12]{}; const auto count=CaptureStackBackTrace(1,12,stack,nullptr);
            for(USHORT i=0;i<count;++i) {
                HMODULE module=nullptr;char modulePath[MAX_PATH]{};
                GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS|GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                    reinterpret_cast<const char*>(stack[i]),&module);
                if(module)GetModuleFileNameA(module,modulePath,MAX_PATH);
                char message[512];std::snprintf(message,sizeof(message),"[NullModelStack] %s + 0x%llx",modulePath,
                    static_cast<unsigned long long>(reinterpret_cast<uintptr_t>(stack[i])-reinterpret_cast<uintptr_t>(module)));
                BlueTier0Binding::Get().WriteText(BlueTier0LogLevel::Error,"ModelInfo",message);
            }
        }
        if (!model || identityAddresses.find(identity) == identityAddresses.end())
            throw std::runtime_error("Foreign/null model identity: "+std::to_string(reinterpret_cast<uintptr_t>(model)));
        if (identity->catalog && identity->catalog != Catalog())
            throw std::runtime_error("Model identity belongs to a retired level catalog.");
        if(validateResource)Info(identity->resource);
        return *identity;
    }
    uint32_t Load(const char *name)
    {
        Thread();
        uint32_t dynamic = 0;
        const auto known = Query().FindDynamic(name, &dynamic);
        if (known == Result::Ok)
            return dynamic;
        if (known != Result::NotReady)
            Need(known, "Find retained dynamic model");
        const int index = server.PrecacheModel(name, true);
        if (index <= 0)
            throw std::runtime_error(std::string("Cannot load actual model: ") + (name ? name : "(null)"));
        const auto resource = Resource(index);
        if (!resource)
            throw std::runtime_error("Loaded model has no metadata resource.");
        return resource;
    }
    StudioShadow &Shadow(uint32_t resource)
    {
        Thread();
        const auto info = Info(resource);
        auto found = shadows.find(resource);
        if (found != shadows.end())
            return *found->second;
        auto pending = std::make_unique<StudioShadow>();
        pending->resource = resource;
        uint32_t locks = 0;
        Need(Query().Lock(resource, 1, &locks), "Pin resident model adapter image");
        struct Guard
        {
            uint32_t resource;
            bool committed = false;
            ~Guard()
            {
                if (!committed)
                {
                    uint32_t count = 0;
                    Query().Lock(resource, -1, &count);
                }
            }
        } guard{resource};
        const auto raw = Bytes(resource, BLUE_MODEL_ADAPTER_IMAGE);
        if (info.kind == BLUE_MODEL_MESH)
        {
            BlueSource::ModelDetails::ValidateStudio(raw);
            pending->storage.resize((raw.size() + 7) / 8);
            std::memcpy(pending->storage.data(), raw.data(), raw.size());
            auto *header = pending->Header();
            if(!header->studiohdr2index)
            {
                // 64 位 SDK 把运行时缓存反向句柄放在 hdr2；旧文件没有时扩充可写外壳。
                // The x64 SDK stores runtime cache backlinks in hdr2; extend legacy writable shadows.
                const size_t offset=(raw.size()+7)&~size_t(7);
                pending->storage.resize((offset+sizeof(studiohdr2_t)+7)/8);
                header=pending->Header();header->studiohdr2index=int(offset);
                std::memset(header->pStudioHdr2(),0,sizeof(studiohdr2_t));
                header->length=int(offset+sizeof(studiohdr2_t));
            }
            if (!Studio_ConvertStudioHdrToNewVersion(header))
                throw std::runtime_error(
                    "SDK conversion discarded incompatible legacy animation; refusing to hide that loss.");
            // 清除序列化运行时指针；不把文件中的数值当作进程指针。
            // Clear serialized runtime pointers before exposing the writable SDK image.
            if (header->studiohdr2index)
            {
                header->pStudioHdr2()->virtualModel = nullptr;
                header->pStudioHdr2()->animblockModel = nullptr;
                header->pStudioHdr2()->pVertexBase = nullptr;
                header->pStudioHdr2()->pIndexBase = nullptr;
            }
            header->activitylistversion = 0;
            header->eventsindexed = 0;
            for (int index = 0; index < header->numtextures; ++index)
            {
                header->pTexture(index)->material = nullptr;
                header->pTexture(index)->clientmaterial = nullptr;
            }
        }
        pending->vertices = Bytes(resource, BLUE_MODEL_VERTEX_IMAGE);
        pending->stream = Bytes(resource, BLUE_MODEL_STREAM_IMAGE);
        const auto autoplay = Bytes(resource, BLUE_MODEL_AUTOPLAY);
        if (autoplay.size() % 2)
            throw std::runtime_error("Malformed autoplay payload.");
        pending->autoplay.resize(autoplay.size() / 2);
        if (!autoplay.empty())
            std::memcpy(pending->autoplay.data(), autoplay.data(), autoplay.size());
        const auto text = Bytes(resource, BLUE_MODEL_TEXT);
        if (text.empty() || text.back())
            throw std::runtime_error("Model KeyValues payload is not terminated.");
        pending->text.assign(reinterpret_cast<const char *>(text.data()), text.size() - 1);
        auto *header = pending->Header();
        if (header)
            headers.emplace(header, resource);
        try
        {
            found = shadows.emplace(resource, std::move(pending)).first;
        }
        catch (...)
        {
            if (header)
                headers.erase(header);
            throw;
        }
        found->second->nativePin = true;
        guard.committed = true;
        if (notify && header)
            notify->OnDataLoaded(MDLCACHE_STUDIOHDR, MDLHandle_t(resource));
        return *found->second;
    }
    virtualmodel_t* Virtual(uint32_t resource)
    {
        auto& shadow=Shadow(resource);auto* header=shadow.Header();
        if(!header || !header->numincludemodels)return nullptr;
        if(shadow.virtualModel)return shadow.virtualModel.get();
        // 先验证依赖图，避免 SDK 递归合并遭遇循环文件或无界深度。
        // Validate dependencies before entering the SDK's recursive composition.
        std::set<uint32_t> active,complete;
        std::function<void(uint32_t,unsigned)> visit=[&](uint32_t id,unsigned depth){
            if(complete.count(id))return;
            if(depth>64 || !active.insert(id).second)throw std::runtime_error("Cyclic/deep studio include graph");
            auto* current=Shadow(id).Header();if(!current)throw std::runtime_error("Included asset is not a studio model");
            if(current->numincludemodels<0 || current->numincludemodels>64)throw std::runtime_error("Studio include count exceeds SDK limit");
            for(int i=0;i<current->numincludemodels;++i)visit(Load(current->pModelGroup(i)->pszName()),depth+1);
            active.erase(id);complete.insert(id);
        };
        visit(resource,0);
        shadow.virtualModel=std::make_unique<virtualmodel_t>();auto* result=shadow.virtualModel.get();
        const int first=result->m_group.AddToTail();result->m_group[first].cache=reinterpret_cast<void*>(uintptr_t(resource));
        try{result->AppendModels(0,header);}catch(...){shadow.virtualModel.reset();throw;}
        // 此字段存的是 MDL 缓存句柄，并非 virtualmodel_t 指针。
        // This backlink is an MDL cache handle, not a virtualmodel_t pointer.
        header->SetVirtualModel(MDLHandleToVirtual(MDLHandle_t(resource)));
        return result;
    }
    StudioShadow& Autoplay(uint32_t resource)
    {
        auto& shadow=Shadow(resource);auto* header=shadow.Header();
        if(header && header->numincludemodels && !shadow.autoplayMerged)
        {
            Virtual(resource);
            const int count=header->CountAutoplaySequences();
            if(count<0 || count>65535)throw std::runtime_error("Virtual autoplay list exceeds SDK index range");
            std::vector<uint16_t> merged(size_t(count),0);
            if(header->CopyAutoplaySequences(merged.data(),count)!=count)throw std::runtime_error("Virtual autoplay list changed during composition");
            shadow.autoplay.swap(merged);shadow.autoplayMerged=true;
        }
        return shadow;
    }
    uint32_t HeaderResource(const studiohdr_t *header) const
    {
        Thread();
        const auto found = headers.find(header);
        if (found == headers.end())
            throw std::runtime_error("Studio header is not owned by this adapter.");
        Info(found->second);
        return found->second;
    }
    int Frame(uint32_t action)
    {
        Thread();
        BlueModelCacheStatus status{};
        status.size = sizeof(status);
        Need(Query().Frame(action<2?action+4:action, &status), "Update actual model frame protection");
        unlockCounter = int(status.unlockCounter);
        return unlockCounter;
    }
    void Flush(uint32_t resource, int flags)
    {
        Thread();
        auto found = shadows.find(resource);
        if (found == shadows.end())
            return;
        const auto info = Info(resource);
        if (info.locks > (found->second->nativePin ? 1u : 0u) || info.references)
            return; // Stronger retention than an unlocked eviction / 保留被引用数据。
        BlueModelCacheStatus status{};
        status.size = sizeof(status);
        Need(Query().Frame(2, &status), "Read model frame locks");
        if (status.frameDepth)
            return;
        if (flags & MDLCACHE_FLUSH_STUDIOHDR)
        {
            auto *header = found->second->Header();
            if (header && notify)
                notify->OnDataUnloaded(MDLCACHE_STUDIOHDR, MDLHandle_t(resource));
            if (header)
                headers.erase(header);
            const bool release = found->second->nativePin;
            shadows.erase(found);
            if (release)
            {
                uint32_t count = 0;
                Need(Query().Lock(resource, -1, &count), "Release resident model adapter image");
            }
            Frame(3);
        }
        // Core 保留实际载荷；这里释放的只是可重新构建的 SDK ABI 外壳。
        // Only adapter shadows are evicted; Core retains authoritative payloads.
    }
    BlueSource::EngineServerBase &server;
    DWORD thread;
    IMDLCacheNotify *notify = nullptr;
    int unlockCounter = 0;
    std::map<std::pair<uint64_t, uint32_t>, std::unique_ptr<ModelIdentity>> identities;
    std::set<const ModelIdentity *> identityAddresses;
    std::map<uint32_t, std::unique_ptr<StudioShadow>> shadows;
    std::map<const studiohdr_t *, uint32_t> headers;
};

class ModelInfo final : public IVModelInfoClient
{
  public:
    explicit ModelInfo(ModelState &state) : state(state) {}
    const model_t *GetModel(int index) override
    {
        return state.Model(index);
    }
    int GetModelIndex(const char *input) const override
    {
        state.Thread();
        if (!input || !*input)
            return -1;
        const auto name = BlueSource::ModelPrecache::Normalize(input);
        uint32_t index = 0;
        const auto result = Assets().Find(state.Catalog(), name.c_str(), &index);
        if (result == Result::NotReady)
        {
            uint32_t resource = 0;
            const auto dynamic = Query().FindDynamic(name.c_str(), &resource);
            if (dynamic == Result::NotReady)
                return -1;
            Need(dynamic, "Find retained dynamic model name");
            return -2 - (int(resource) - 1) * 2;
        }
        Need(result, "Find current precached model");
        uint32_t resource = 0;
        Need(Query().Acquire(state.Catalog(), index, &resource), "Resolve model registration kind");
        if (state.Info(resource).dynamic)
            return -2 - (int(resource) - 1) * 2;
        return int(index);
    }
    const char *GetModelName(const model_t *model) const override
    {
        // Source 在模型尚未设置的构造/销毁阶段允许查询空模型名称。
        // Source permits a null model name during entity construction/teardown.
        if(!model)return "";
        const auto &id = state.Identity(model);
        // 稳定字符串来自身份外壳缓存，不复制权威的模型目录。
        // This is only stable borrowed ABI text, not an authoritative registry.
        auto &name = names[id.resource];
        if (name.empty())
            name = state.Info(id.resource).asset.name;
        return name.c_str();
    }
    vcollide_t *GetVCollide(const model_t *model) override
    {
        const auto info = state.Info(state.Identity(model,false).resource);
        if (info.kind == BLUE_MODEL_BILLBOARD)
            return nullptr;
        const auto world=state.Info(state.Resource(1));
        return BlueBridge_GetModelVCollide(info.asset.name,world.asset.name);
    }
    vcollide_t *GetVCollide(int index) override
    {
        const auto *model = GetModel(index);
        return model ? GetVCollide(model) : nullptr;
    }
    void GetModelBounds(const model_t *model, Vector &minimum, Vector &maximum) const override
    {
        Bounds(state.Info(state.Identity(model,false).resource).asset.hullBounds, minimum, maximum);
    }
    void GetModelRenderBounds(const model_t *model, Vector &minimum, Vector &maximum) const override
    {
        Bounds(state.Info(state.Identity(model,false).resource).asset.renderBounds, minimum, maximum);
    }
    int GetModelFrameCount(const model_t *model) const override
    {
        // Networked C_Sprite::Spawn runs in PreDataUpdate, before its model index
        // is received. No model has zero frames; a foreign non-null token is still rejected.
        if(!model){
            static bool reported=false;
            if(!reported){reported=true;BlueTier0Binding::Get().WriteText(BlueTier0LogLevel::Debug,"ModelInfo",
                "Unset sprite model accepted during SDK PreDataUpdate construction.");}
            return 0;
        }
        return int(state.Info(state.Identity(model,false).resource).frames);
    }
    int GetModelType(const model_t *model) const override
    {
        if (!model)
            return mod_bad;
        const auto& api=BlueWorldServiceBinding::Acquire<BlueModelKindAPI>("BlueEngine_GetModelKindAPI",1);
        uint32_t kind=0;
        Need(api.Read(state.Identity(model,false).resource,&kind),"Read validated model kind");
        return kind == BLUE_MODEL_BRUSH ? mod_brush : kind == BLUE_MODEL_BILLBOARD ? mod_sprite : mod_studio;
    }
    void *GetModelExtraData(const model_t *model) override
    {
        const auto &id = state.Identity(model,false);
        return state.Info(id.resource).kind == BLUE_MODEL_MESH ? state.Shadow(id.resource).Header() : nullptr;
    }
    bool ModelHasMaterialProxy(const model_t *model) const override
    {
        return Flag(model, BLUE_MODEL_PROXY);
    }
    bool IsTranslucent(const model_t *model) const override
    {
        return Flag(model, BLUE_MODEL_TRANSLUCENT);
    }
    bool IsTranslucentTwoPass(const model_t *model) const override
    {
        return Flag(model, BLUE_MODEL_TWO_PASS);
    }
    void RecomputeTranslucency(const model_t *, int, int, void *, float) override
    {
        Unsupported("Per-instance renderer translucency");
    }
    int GetModelMaterialCount(const model_t *model) const override
    {
        return int(state.Info(state.Identity(model,false).resource).asset.materialCount);
    }
    void GetModelMaterials(const model_t *model, int count, IMaterial **output) override
    {
        if (count < 0 || (count && !output))
            throw std::runtime_error("Invalid material output.");
        if (count)
            std::fill(output, output + count, nullptr);
        if (count && GetModelMaterialCount(model))
            Unsupported("SDK IMaterial objects");
    }
    bool IsModelVertexLit(const model_t *model) const override
    {
        return Flag(model, BLUE_MODEL_VERTEX_LIT);
    }
    const char *GetModelKeyValueText(const model_t *model) override
    {
        return state.Shadow(state.Identity(model).resource).text.c_str();
    }
    bool GetModelKeyValue(const model_t *model, CUtlBuffer &buffer) override
    {
        const auto *text = GetModelKeyValueText(model);
        if (!*text)
            return false;
        buffer.Clear();
        buffer.PutString(text);
        return buffer.IsValid();
    }
    float GetModelRadius(const model_t *model) override
    {
        return state.Info(state.Identity(model,false).resource).radius;
    }
    const studiohdr_t *FindModel(const studiohdr_t *header, void **cache, const char *name) const override
    {
        state.HeaderResource(header);
        if (!cache)
            throw std::runtime_error("Missing included-model cache pointer.");
        if (reinterpret_cast<uintptr_t>(*cache) >= 65535)
            throw std::runtime_error("Foreign SDK model cache token.");
        const uint32_t resource = *cache ? uint32_t(reinterpret_cast<uintptr_t>(*cache)) : state.Load(name);
        const auto *result = state.Shadow(resource).Header();
        if (!result)
            throw std::runtime_error("Included model is not a studio asset.");
        *cache = reinterpret_cast<void *>(uintptr_t(resource));
        return result;
    }
    const studiohdr_t *FindModel(void *cache) const override
    {
        if (reinterpret_cast<uintptr_t>(cache) >= 65535)
            throw std::runtime_error("Invalid SDK model cache token.");
        return cache ? state.Shadow(uint32_t(reinterpret_cast<uintptr_t>(cache))).Header() : nullptr;
    }
    virtualmodel_t *GetVirtualModel(const studiohdr_t *header) const override
    {
        state.HeaderResource(header);
        if (!header->numincludemodels)
            return nullptr;
        return state.Virtual(state.HeaderResource(header));
    }
    byte *GetAnimBlock(const studiohdr_t *header, int block) const override
    {
        auto &shadow = state.Shadow(state.HeaderResource(header));
        return shadow.AnimationBlock(block);
    }
    void GetModelMaterialColorAndLighting(const model_t *model, const Vector &origin, const QAngle &angles,
                                          trace_t *trace, Vector &lighting, Vector &color) override
    {
        if(!trace)throw std::invalid_argument("Missing model surface trace");
        int leaf=-1;BlueSource::QueryWorldLeaf(trace->endpos,&leaf,nullptr);
        BlueBridge_WorldPointLight(leaf,trace->endpos.Base(),lighting.Base());
        // An absent collision model during construction has no material surface.
        color.Init(1,1,1);if(!model)return;
        char material[260];
        Vector end=trace->endpos+(trace->endpos-trace->startpos)*.001f;
        BlueBridge_SampleSurface(GetModelName(model),origin.Base(),angles.Base(),trace->startpos.Base(),
            end.Base(),color.Base(),material,sizeof(material));
    }
    void GetIlluminationPoint(const model_t *, IClientRenderable *, const Vector &, const QAngle &,
                              Vector *) override
    {
        Unsupported("Client illumination transforms");
    }
    int GetModelContents(int index) override
    {
        const auto resource = state.Resource(index);
        return resource ? int(state.Info(resource).collisionBits) : 0;
    }
    studiohdr_t *GetStudiomodel(const model_t *model) override
    {
        const auto &id = state.Identity(model,false);
        return state.Info(id.resource).kind == BLUE_MODEL_MESH ? state.Shadow(id.resource).Header() : nullptr;
    }
    int GetModelSpriteWidth(const model_t *model) const override
    {
        return int(state.Info(state.Identity(model,false).resource).width);
    }
    int GetModelSpriteHeight(const model_t *model) const override
    {
        return int(state.Info(state.Identity(model,false).resource).height);
    }
    void SetLevelScreenFadeRange(float minimum, float maximum) override
    {
        Need(Scene().Policy(1,minimum,maximum),"Set level screen fade");
    }
    void GetLevelScreenFadeRange(float *minimum, float *maximum) const override
    {
        BlueClientSceneState value{sizeof(value)};Need(Scene().Read(&value),"Read level screen fade");
        if(minimum)*minimum=value.levelFadeMin;if(maximum)*maximum=value.levelFadeMax;
    }
    void SetViewScreenFadeRange(float minimum, float maximum) override
    {
        Need(Scene().Policy(2,minimum,maximum),"Set view screen fade");
    }
    const BlueClientSceneAPI& Scene() const
    {
        return BlueWorldServiceBinding::Acquire<BlueClientSceneAPI>("BlueEngine_GetClientSceneAPI",1);
    }
    unsigned char ScreenFade(uint32_t kind,const Vector& center,float radius,float scale) const
    {
        const auto& client=BlueWorldServiceBinding::Acquire<BlueClientHostAPI>("BlueEngine_GetClientHostAPI",1);
        const auto host=BlueBridge_GetNativeClientHost();BlueClientStatus status{sizeof(status)};
        Need(client.Read(host,&status),"Read fade viewport");float view[16],projection[16];
        Need(client.Matrices(host,view,projection),"Read fade projection");
        const float native[]{center.x,-center.y,center.z};uint8_t alpha=255;
        Need(Scene().ScreenFade(kind,view,projection,status.width,native,radius,scale,&alpha),"Compute projected screen fade");
        return alpha;
    }
    unsigned char ComputeLevelScreenFade(const Vector &center,float radius,float scale) const override
    {return ScreenFade(0,center,radius,scale);}
    unsigned char ComputeViewScreenFade(const Vector &center,float radius,float scale) const override
    {return ScreenFade(1,center,radius,scale);}
    int GetAutoplayList(const studiohdr_t *header, unsigned short **output) const override
    {
        state.HeaderResource(header);
        if (!output)
            throw std::runtime_error("Missing autoplay output.");
        auto &shadow = state.Autoplay(state.HeaderResource(header));
        *output = shadow.autoplay.empty() ? nullptr : shadow.autoplay.data();
        return int(shadow.autoplay.size());
    }
    CPhysCollide *GetCollideForVirtualTerrain(int) override
    {
        Unsupported("SDK virtual terrain collision");
    }
    bool IsUsingFBTexture(const model_t *model, int, int, void *) const override
    {
        return Flag(model, BLUE_MODEL_FRAMEBUFFER);
    }
    const model_t *FindOrLoadModel(const char *name) override
    {
        state.Load(name);
        return GetModel(GetModelIndex(name));
    }
    MDLHandle_t GetCacheHandle(const model_t *model) const override
    {
        const auto &identity = state.Identity(model);
        return state.Info(identity.resource).kind == BLUE_MODEL_MESH ? MDLHandle_t(identity.resource)
                                                                     : MDLHANDLE_INVALID;
    }
    int GetBrushModelPlaneCount(const model_t *model) const override
    {
        const auto resource = state.Identity(model).resource;
        if (state.Info(resource).kind != BLUE_MODEL_BRUSH)
            return 0;
        return int(state.Bytes(resource, BLUE_MODEL_PLANES).size() / sizeof(BlueModelPlane));
    }
    void GetBrushModelPlane(const model_t *model, int index, cplane_t &plane, Vector *origin) const override
    {
        const auto resource = state.Identity(model).resource;
        if (state.Info(resource).kind != BLUE_MODEL_BRUSH)
            throw std::runtime_error("Model is not a brush.");
        const auto bytes = state.Bytes(resource, BLUE_MODEL_PLANES);
        if (index < 0 || size_t(index) >= bytes.size() / sizeof(BlueModelPlane))
            throw std::runtime_error("Brush plane index exceeds its actual surfaces.");
        BlueModelPlane input{};
        std::memcpy(&input, bytes.data() + size_t(index) * sizeof(input), sizeof(input));
        plane = {};
        plane.dist = input.distance;
        plane.type = 3;
        for (int axis = 0; axis < 3; ++axis)
        {
            plane.normal[axis] = input.normal[axis] * (axis == 1 ? -1.f : 1.f);
            if (plane.normal[axis] < 0)
                plane.signbits |= uint8_t(1u << axis);
            if (origin)
                (*origin)[axis] = input.origin[axis] * (axis == 1 ? -1.f : 1.f);
        }
        // SDK 轴向快路径只接受正轴，负轴保留普通平面类型。
        // The SDK axial fast path requires a positive unit axis.
        for (int axis = 0; axis < 3; ++axis)
            if (plane.normal[axis] == 1 && plane.normal[(axis + 1) % 3] == 0 &&
                plane.normal[(axis + 2) % 3] == 0)
                plane.type = uint8_t(axis);
    }
    int GetSurfacepropsForVirtualTerrain(int) override
    {
        Unsupported("SDK virtual terrain surface properties");
    }
    void OnDynamicModelsStringTableChange(int, const char *, const void *) override
    {
        // 必须等待实际客户端动态模型表同步，不能伪造模型完成。
        // Actual client dynamic-model replication must be connected before accepting this notification.
        Unsupported("Client dynamic-model string-table replication");
    }
    void OnLevelChange() override
    {
        state.Thread();
        names.clear();
    }
    int GetModelClientSideIndex(const char *) const override
    {
        return -1;
    } // No client registry / 没有客户端注册表。
    int RegisterDynamicModel(const char *name, bool client) override
    {
        if (client)
            throw std::runtime_error("Client-only models cannot be registered by the server.");
        const int known = GetModelIndex(name);
        if (known != -1)
            return known;
        const auto resource = state.Load(name);
        Need(Query().Dynamic(resource, 1), "Register synchronous dynamic model");
        return -2 - (int(resource) - 1) * 2;
    }
    bool IsDynamicModelLoading(int index) override
    {
        if (!state.Resource(index))
            throw std::runtime_error("Unknown dynamic model.");
        return false;
    }
    void AddRefDynamicModel(int index) override
    {
        if (index >= -1)
            return;
        uint32_t count = 0;
        const auto resource = state.Resource(index);
        if (!resource)
            throw std::runtime_error("Unknown dynamic model.");
        Need(Query().Reference(resource, 1, &count), "Reference dynamic model");
    }
    void ReleaseDynamicModel(int index) override
    {
        if (index >= -1)
            return;
        uint32_t count = 0;
        const auto resource = state.Resource(index);
        if (!resource)
            throw std::runtime_error("Unknown dynamic model.");
        Need(Query().Reference(resource, -1, &count), "Release dynamic model");
    }
    bool RegisterModelLoadCallback(int index, IModelLoadCallback *callback, bool immediate) override
    {
        state.Thread();
        if (!callback)
            throw std::runtime_error("Missing model load callback.");
        if (!state.Resource(index))
            return false;
        if (!immediate)
            return false; // Already loaded synchronously; no pending request / 已同步完成。
        AddRefDynamicModel(index);
        try
        {
            callback->OnModelLoadComplete(GetModel(index));
        }
        catch (...)
        {
            ReleaseDynamicModel(index);
            throw;
        }
        return true;
    }
    void UnregisterModelLoadCallback(int, IModelLoadCallback *) override
    {
        state.Thread();
    } // Synchronous callbacks are never retained / 不保留已完成回调。
    void InitDynamicModels() override
    {
        state.Thread();
    }
    void ShutdownDynamicModels() override
    {
        state.Thread();
    }
    void AddDynamicModel(const char *name, int requested) override
    {
        if (requested != -1)
            Unsupported("Explicit legacy dynamic model index assignment");
        RegisterDynamicModel(name, false);
    }
    void ReferenceModel(int index) override
    {
        AddRefDynamicModel(index);
    }
    void UnreferenceModel(int index) override
    {
        ReleaseDynamicModel(index);
    }
    void CleanupDynamicModels(bool) override
    {
        state.Thread();
        std::vector<uint32_t> candidates;
        for (const auto &entry : state.shadows)
            if (state.Info(entry.first).dynamic)
                candidates.push_back(entry.first);
        for (auto resource : candidates)
            state.Flush(resource, MDLCACHE_FLUSH_STUDIOHDR);
    } // Core owns retention / 保留策略由 Core 管理。
  private:
    static void Bounds(const BlueEntityBounds &bounds, Vector &minimum, Vector &maximum)
    {
        minimum.Init(bounds.mins[0], -bounds.maxs[1], bounds.mins[2]);
        maximum.Init(bounds.maxs[0], -bounds.mins[1], bounds.maxs[2]);
    }
    bool Flag(const model_t *model, uint32_t flag) const
    {
        const auto flags = state.Info(state.Identity(model,false).resource).flags;
        if (flags & BLUE_MODEL_MATERIAL_UNCLASSIFIED)
            Unsupported("BSP material-system classification");
        return (flags & flag) != 0;
    }
    ModelState &state;
    mutable std::map<uint32_t, std::string> names;
};

class ModelCache final : public IMDLCache
{
  public:
    explicit ModelCache(ModelState &state) : state(state) {}
    bool Connect(CreateInterfaceFn factory) override
    {
        state.Thread();
        return factory != nullptr;
    }
    void Disconnect() override
    {
        state.Thread();
    }
    void *QueryInterface(const char *name) override
    {
        return name && !std::strcmp(name, MDLCACHE_INTERFACE_VERSION) ? this : nullptr;
    }
    InitReturnVal_t Init() override
    {
        state.Frame(2);
        return INIT_OK;
    }
    void Shutdown() override
    {
        Flush();
        state.notify = nullptr;
    }
    void SetCacheNotify(IMDLCacheNotify *notify) override
    {
        state.Thread();
        state.notify = notify;
    }
    MDLHandle_t FindMDL(const char *name) override
    {
        const auto resource = state.Load(name);
        AddRef(MDLHandle_t(resource));
        return MDLHandle_t(resource);
    }
    int AddRef(MDLHandle_t handle) override
    {
        return Count(handle, 1, false);
    }
    int Release(MDLHandle_t handle) override
    {
        return Count(handle, -1, false);
    }
    int GetRef(MDLHandle_t handle) override
    {
        return int(state.Info(handle).references);
    }
    studiohdr_t *GetStudioHdr(MDLHandle_t handle) override
    {
        return state.Shadow(handle).Header();
    }
    studiohwdata_t *GetHardwareData(MDLHandle_t) override
    {
        Unsupported("Studio renderer hardware data");
    }
    vcollide_t *GetVCollide(MDLHandle_t handle) override
    {
        const auto info=state.Info(state.Shadow(handle).resource);
        return BlueBridge_GetModelVCollide(info.asset.name,nullptr);
    }
    unsigned char *GetAnimBlock(MDLHandle_t handle, int block) override
    {
        auto &shadow = state.Shadow(handle);
        return shadow.AnimationBlock(block);
    }
    virtualmodel_t *GetVirtualModel(MDLHandle_t handle) override
    {
        auto *header = GetStudioHdr(handle);
        if (!header || !header->numincludemodels)
            return nullptr;
        return state.Virtual(state.HeaderResource(header));
    }
    int GetAutoplayList(MDLHandle_t handle, unsigned short **output) override
    {
        auto &shadow = state.Autoplay(handle);
        if (!output)
            throw std::runtime_error("Missing autoplay output.");
        *output = shadow.autoplay.empty() ? nullptr : shadow.autoplay.data();
        return int(shadow.autoplay.size());
    }
    vertexFileHeader_t *GetVertexData(MDLHandle_t handle) override
    {
        auto &bytes = state.Shadow(handle).vertices;
        return bytes.empty() ? nullptr : reinterpret_cast<vertexFileHeader_t *>(bytes.data());
    }
    void TouchAllData_Old(MDLHandle_t handle) override
    {
        if (!TouchAllData(handle))
            Unsupported("Complete physics/render model data");
    }
    void SetUserData(MDLHandle_t handle, void *user) override
    {
        state.Shadow(handle).user = user;
    }
    void *GetUserData(MDLHandle_t handle) override
    {
        return state.Shadow(handle).user;
    }
    bool IsErrorModel(MDLHandle_t handle) override
    {
        const auto info = state.Info(handle);
        if (std::strcmp(info.asset.name, "models/error.mdl") == 0)
            return true;
        // A missing asset keeps its requested catalog name but borrows the error studio image.
        if (info.kind != BLUE_MODEL_MESH)
            return false;
        const auto *header = state.Shadow(handle).Header();
        return header && (std::strncmp(header->name, "models/error.mdl", sizeof(header->name)) == 0 ||
                          std::strncmp(header->name, "error.mdl", sizeof(header->name)) == 0);
    }
    void Flush(MDLCacheFlush_t flags = MDLCACHE_FLUSH_ALL) override
    {
        state.Thread();
        std::vector<uint32_t> handles;
        for (const auto &entry : state.shadows)
            handles.push_back(entry.first);
        for (auto handle : handles)
            state.Flush(handle, int(flags));
    }
    void Flush(MDLHandle_t handle, int flags = MDLCACHE_FLUSH_ALL) override
    {
        state.Flush(handle, flags);
    }
    const char *GetModelName(MDLHandle_t handle) override
    {
        auto &name = names[handle];
        if (name.empty())
            name = state.Info(handle).asset.name;
        return name.c_str();
    }
    virtualmodel_t *GetVirtualModelFast(const studiohdr_t *header, MDLHandle_t handle) override
    {
        if (state.HeaderResource(header) != handle)
            throw std::runtime_error("Studio/cache handle mismatch.");
        return GetVirtualModel(handle);
    }
    void BeginLock() override
    {
        state.Frame(0);
    }
    void EndLock() override
    {
        state.Frame(1);
    }
    int *GetFrameUnlockCounterPtrOLD() override
    {
        state.Frame(2);
        return &state.unlockCounter;
    }
    void FinishPendingLoads() override
    {
        state.Thread();
    } // All loads are synchronous / 没有挂起的异步加载。
    vcollide_t *GetVCollideEx(MDLHandle_t handle, bool) override
    {
        return GetVCollide(handle);
    }
    bool GetVCollideSize(MDLHandle_t, int *) override
    {
        Unsupported("SDK collision cache size");
    }
    bool GetAsyncLoad(MDLCacheDataType_t) override
    {
        return false;
    }
    bool SetAsyncLoad(MDLCacheDataType_t, bool async) override
    {
        if (async)
            throw std::runtime_error("This model cache implements synchronous loading only.");
        return false;
    }
    void BeginMapLoad() override
    {
        BeginLock();
    }
    void EndMapLoad() override
    {
        EndLock();
    }
    void MarkAsLoaded(MDLHandle_t handle) override
    {
        GetStudioHdr(handle);
    }
    void InitPreloadData(bool) override
    {
        state.Thread();
    }
    void ShutdownPreloadData() override
    {
        state.Thread();
    }
    bool IsDataLoaded(MDLHandle_t handle, MDLCacheDataType_t type) override
    {
        state.Info(handle);
        const auto found = state.shadows.find(handle);
        if (found == state.shadows.end())
            return false;
        const auto &shadow = *found->second;
        if (type == MDLCACHE_STUDIOHDR)
            return !shadow.storage.empty();
        if (type == MDLCACHE_VERTEXES)
            return !shadow.vertices.empty();
        if (type == MDLCACHE_ANIMBLOCK)
            return !shadow.stream.empty();
        return false;
    }
    int *GetFrameUnlockCounterPtr(MDLCacheDataType_t) override
    {
        return GetFrameUnlockCounterPtrOLD();
    }
    studiohdr_t *LockStudioHdr(MDLHandle_t handle) override
    {
        Count(handle, 1, true);
        try
        {
            return GetStudioHdr(handle);
        }
        catch (...)
        {
            Count(handle, -1, true);
            throw;
        }
    }
    void UnlockStudioHdr(MDLHandle_t handle) override
    {
        Count(handle, -1, true);
    }
    bool PreloadModel(MDLHandle_t handle) override
    {
        return GetStudioHdr(handle) != nullptr;
    }
    void ResetErrorModelStatus(MDLHandle_t handle) override
    {
        state.Info(handle);
    } // Failed models are not replaced with a cached fake model / 失败不伪装成替代模型。
    void MarkFrame() override
    {
        state.Frame(3);
    }
    bool TouchAllData(MDLHandle_t handle) override
    {
        GetStudioHdr(handle);
        return false;
    } // Physics/GPU data is still unavailable / 尚缺物理和 GPU 数据。
  private:
    int Count(uint32_t handle, int delta, bool lock)
    {
        uint32_t count = 0;
        Need((lock ? Query().Lock : Query().Reference)(handle, delta, &count),
             lock ? "Change model pin" : "Change model reference");
        return int(count);
    }
    ModelState &state;
    std::map<uint32_t, std::string> names;
};
static_assert(!std::is_abstract_v<ModelInfo>);
static_assert(!std::is_abstract_v<ModelCache>);
std::unique_ptr<ModelState> g_state;
std::unique_ptr<ModelInfo> g_info;
std::unique_ptr<ModelCache> g_cache;
} // namespace

bool BlueBridge_InitializeModelInfo()
{
    if (g_info)
        return true;
    try
    {
        const auto module = GetModuleHandleW(L"Engine.dll");
        const auto query = module ? reinterpret_cast<BlueModelQueryGetAPIFn>(
                                        GetProcAddress(module, "BlueEngine_GetModelQueryAPI"))
                                  : nullptr;
        const auto *api = query ? query(1, sizeof(BlueModelQueryAPI)) : nullptr;
        if (!api || !api->Add || !api->Acquire || !api->Info || !api->Read || !api->Reference || !api->Lock ||
            !api->Dynamic || !api->Frame || !api->FindDynamic)
            throw std::runtime_error(
                "Rebuild/copy Engine.dll: model query API v1 is missing or incompatible.");
        auto *server = BlueBridge_GetConfiguredEngineServer();
        if (!server)
            throw std::runtime_error("Initialize the actual engine server before ModelInfo.");
        auto state = std::make_unique<ModelState>(*server);
        auto info = std::make_unique<ModelInfo>(*state);
        auto cache = std::make_unique<ModelCache>(*state);
        if (BlueBridge_RegisterSourceTestInterface(VMODELINFO_SERVER_INTERFACE_VERSION, info.get()) != 1u)
            throw std::runtime_error("Cannot register VModelInfoServer004.");
        if (BlueBridge_RegisterSourceTestInterface(MDLCACHE_INTERFACE_VERSION, cache.get()) != 1u)
        {
            BlueBridge_UnregisterSourceTestInterface(VMODELINFO_SERVER_INTERFACE_VERSION, info.get());
            throw std::runtime_error("Cannot register the actual MDLCache004 adapter.");
        }
        if (BlueBridge_RegisterSourceTestInterface(VMODELINFO_CLIENT_INTERFACE_VERSION,
                                                   static_cast<IVModelInfoClient *>(info.get())) != 1u)
        {
            BlueBridge_UnregisterSourceTestInterface(MDLCACHE_INTERFACE_VERSION, cache.get());
            BlueBridge_UnregisterSourceTestInterface(VMODELINFO_SERVER_INTERFACE_VERSION, info.get());
            throw std::runtime_error("Cannot register typed VModelInfoClient006.");
        }
        g_state = std::move(state);
        g_info = std::move(info);
        g_cache = std::move(cache);
        BlueTier0Binding::Get().WriteText(BlueTier0LogLevel::Info, "ModelInfo",
                                          "VModelInfoServer004 and CPU MDLCache004 registered; model "
                                          "metadata/leases use Engine-owned assets.");
        return true;
    }
    catch (const std::exception &error)
    {
        ModelLog(error.what());
        return false;
    }
    catch (...)
    {
        ModelLog("Unexpected ModelInfo initialization failure.");
        return false;
    }
}
void BlueBridge_PrepareModelInfoUnload()
{
    if (!g_state)
        return;
    // 回调可能进入游戏 DLL，必须在 FreeLibrary 前解除。
    // Detach callbacks before unloading their game-DLL owners.
    g_state->notify = nullptr;
}
void BlueBridge_ShutdownModelInfo()
{
    if (!g_info)
        return;
    BlueBridge_PrepareModelInfoUnload();
    BlueBridge_UnregisterSourceTestInterface(MDLCACHE_INTERFACE_VERSION, g_cache.get());
    BlueBridge_UnregisterSourceTestInterface(VMODELINFO_SERVER_INTERFACE_VERSION, g_info.get());
    BlueBridge_UnregisterSourceTestInterface(VMODELINFO_CLIENT_INTERFACE_VERSION,
                                             static_cast<IVModelInfoClient *>(g_info.get()));
    g_cache.reset();
    g_info.reset();
    g_state.reset();
}
const model_t *BlueBridge_GetModelIdentityByName(const char *name, int *index)
{
    if (index)
        *index = -1;
    if (!g_info)
        return nullptr;
    int found = g_info->GetModelIndex(name);
    if (found < 0)
    {
        g_info->FindOrLoadModel(name);
        found = g_info->GetModelIndex(name);
    }
    if (index)
        *index = found;
    return g_info->GetModel(found);
}

IVModelInfoClient *BlueBridge_GetClientModelInfo()
{
    return g_info.get();
}

const studiohdr_t* BlueBridge_FindVirtualModel(const studiohdr_t* header,void** cache,const char* name)
{if(!g_info)throw std::runtime_error("No active model adapter");return g_info->FindModel(header,cache,name);}
const studiohdr_t* BlueBridge_ReadVirtualGroup(void* cache)
{if(!g_info)throw std::runtime_error("No active model adapter");return g_info->FindModel(cache);}
virtualmodel_t* BlueBridge_ReadVirtualModel(const studiohdr_t* header)
{if(!g_info)throw std::runtime_error("No active model adapter");return g_info->GetVirtualModel(header);}
