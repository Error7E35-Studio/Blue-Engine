// Copyright (c) 2026 Error7E35 Studio (Blue Engine contributions).
// See the repository LICENSE.txt for Blue Engine licensing terms.

// SDK 类型与 Source 脚本只存在于 Bridge；核心持有声音事件与随机状态。
// SDK objects and script syntax stay in Bridge; Core owns event/selection state.
#ifdef UNICODE
#undef UNICODE
#endif
#ifdef _UNICODE
#undef _UNICODE
#endif
#define COMPILER_MSVC 1
#define COMPILER_MSVC64 1
#define PLATFORM_64BITS 1
#include "../../Blue Engine Core/Engine/BlueSoundCueAPI.h"
#include "../../Blue Engine Core/Engine/BlueStreamAPI.h"
#include "BlueWorldServiceBinding.h"
#include "BridgeExport.h"
#include "ContentSystem.h"
#include "SourceFileIOBinding.h"
#include "SourceKeyValues.h"
#include "SourceSoundScriptSupport.h"
#include "ifilelist.h"
#include "soundchars.h"
#include <cassert>
#include <deque>
#include <map>
#include <memory>
#include <set>
#include <sstream>
#include <type_traits>
#include <unordered_map>

extern "C" BLUE_BRIDGE_API uint32_t __cdecl BlueBridge_RegisterSourceTestInterface(const char *, void *);
void BlueBridge_UnregisterSourceTestInterface(const char *, void *);
const ContentSystem *BlueBridge_GetConfiguredServerContent();
namespace
{
using namespace BlueSource;
using namespace BlueSource::SoundScript;
using R = BlueEntityResult;
const BlueSoundCueAPI &Cues()
{
    return BlueWorldServiceBinding::Acquire<BlueSoundCueAPI>("BlueEngine_GetSoundCueAPI", 1);
}
void Need(R result, const char *operation)
{
    if (result != R::Ok)
        throw std::runtime_error(std::string(operation) +
                                 ": Engine status=" + std::to_string(uint32_t(result)));
}
void EmitterLog(const std::string &text, BlueTier0LogLevel level = BlueTier0LogLevel::Error)
{
    BlueTier0Binding::Get().WriteText(level, "SoundEmitter", text.c_str());
}
template <size_t N> void Copy(char (&out)[N], const std::string &text)
{
    if (text.size() >= N)
        throw std::runtime_error("Sound text exceeds SDK field capacity.");
    memcpy(out, text.c_str(), text.size() + 1);
}
std::string Utf8(const std::filesystem::path &p)
{
    auto s = p.generic_u8string();
    return {reinterpret_cast<const char *>(s.data()), s.size()};
}
bool Active(const std::string &input)
{
    if (input.empty())
        return true;
    auto condition = Lower(input);
    condition.erase(
        std::remove_if(condition.begin(), condition.end(),
                       [](char c) { return c == '[' || c == ']' || c == '$' || c == ' ' || c == '\t'; }),
        condition.end());
    bool invert = !condition.empty() && condition.front() == '!';
    if (invert)
        condition.erase(condition.begin());
    bool result = condition == "win32" || condition == "windows" || condition == "pc";
    if (condition != "win32" && condition != "windows" && condition != "pc" && condition != "x360" &&
        condition != "xbox" && condition != "posix" && condition != "linux" && condition != "osx")
        throw std::runtime_error("Unsupported sound-script condition: " + input);
    return invert ? !result : result;
}
std::vector<std::string> Waves(const KeyValuesNode &node)
{
    std::vector<std::string> result;
    for (const auto &child : node.children)
    {
        if (!Active(child.condition))
            continue;
        if (KeyValuesNameEquals(child.key, "wave") && !child.isBlock)
            result.push_back(child.value);
        if (KeyValuesNameEquals(child.key, "rndwave") && child.isBlock)
            for (const auto &wave : child.children)
                if (KeyValuesNameEquals(wave.key, "wave") && !wave.isBlock && Active(wave.condition))
                    result.push_back(wave.value);
    }
    return result;
}
void Set(KeyValuesNode &node, const std::string &key, const std::string &value)
{
    std::erase_if(node.children, [&](const auto &n) { return KeyValuesNameEquals(n.key, key); });
    KeyValuesNode child;
    child.key = key;
    child.value = value;
    node.children.push_back(std::move(child));
}
std::string Quoted(const std::string &text)
{
    std::string result = "\"";
    for (char c : text)
    {
        if (c == '"' || c == '\\')
            result += '\\';
        result += c;
    }
    return result + '"';
}
void Serialize(std::ostringstream &stream, const KeyValuesNode &node, int indent = 0)
{
    std::string pad(size_t(indent), '\t');
    stream << pad << Quoted(node.key);
    if (!node.isBlock)
        stream << "\t" << Quoted(node.value);
    if (!node.condition.empty())
        stream << " " << node.condition;
    if (!node.isBlock)
    {
        stream << "\n";
        return;
    }
    stream << "\n" << pad << "{\n";
    for (const auto &child : node.children)
        Serialize(stream, child, indent + 1);
    stream << pad << "}\n";
}
class SoundEmitter final : public ISoundEmitterSystemBase
{
    const ContentSystem &content;
    BlueSoundCueContext context = 0;
    DWORD thread = GetCurrentThreadId();
    unsigned connections = 0, users = 0;
    bool appInitialized = false;
    std::deque<std::string> symbols;
    std::unordered_map<std::string, UtlSymId_t> symbolIndex;
    std::map<uint32_t, std::unique_ptr<CSoundParametersInternal>> shadows;
    std::map<std::pair<uint32_t, uint32_t>, KeyValuesNode> templates;
    std::set<std::string> sourceFiles;
    std::unordered_map<std::string, gender_t> actors;
    mutable std::map<uint32_t, std::string> names, sources;
    std::string scratch;
    void Thread() const
    {
        if (thread != GetCurrentThreadId())
            throw std::runtime_error("SoundEmitter requires the Source host thread.");
    }
    BlueSoundCueInfo Info(uint32_t index) const
    {
        Thread();
        BlueSoundCueInfo i{};
        i.size = sizeof(i);
        Need(Cues().Read(context, index, &i), "Read sound event");
        return i;
    }
    std::vector<BlueSoundCueScript> Scripts() const
    {
        Thread();
        std::vector<BlueSoundCueScript> result;
        uint32_t previous = UINT32_MAX;
        for (;;)
        {
            BlueSoundCueScript script{};
            script.size = sizeof(script);
            auto r = Cues().NextScript(context, previous, &script);
            if (r == R::NotReady)
                break;
            Need(r, "Read sound script");
            result.push_back(script);
            previous = script.index;
        }
        return result;
    }
    KeyValuesDocument Document(const std::string &name)
    {
        std::vector<uint8_t> bytes;
        std::string source, error;
        if (!content.ReadFile(name, bytes, source, error))
            throw std::runtime_error("Missing sound script " + name + ": " + error);
        KeyValuesDocument document;
        if (!ParseKeyValues(std::string_view(reinterpret_cast<const char *>(bytes.data()), bytes.size()),
                            document, error))
            throw std::runtime_error(name + ": " + error);
        sourceFiles.insert(name);
        return document;
    }
    static void MergeBase(KeyValuesNode &target, const KeyValuesNode &base)
    {
        for (const auto &inherited : base.children)
        {
            auto found = std::find_if(target.children.begin(), target.children.end(), [&](const auto &own) {
                return KeyValuesNameEquals(own.key, inherited.key);
            });
            if (found == target.children.end())
                target.children.push_back(inherited);
            else if (found->isBlock && inherited.isBlock)
                MergeBase(*found, inherited);
        }
    }
    std::vector<KeyValuesNode> Nodes(const std::string &path, std::set<std::string> &visiting)
    {
        auto key = Lower(BlueSource::ServerFilePath(path.c_str()));
        if (!visiting.insert(key).second || visiting.size() > 32)
            throw std::runtime_error("Cyclic/deep sound script include: " + path);
        auto document = Document(key);
        std::vector<KeyValuesNode> result, bases;
        for (const auto &node : document.roots)
        {
            if (!Active(node.condition))
                continue;
            if (KeyValuesNameEquals(node.key, "#include") || KeyValuesNameEquals(node.key, "#base"))
            {
                auto include = Lower(node.value);
                if (!include.starts_with("scripts/"))
                {
                    auto slash = key.rfind('/');
                    include = (slash == std::string::npos ? "" : key.substr(0, slash + 1)) + include;
                }
                auto nested = Nodes(include, visiting);
                auto &destination = KeyValuesNameEquals(node.key, "#base") ? bases : result;
                for (auto &entry : nested)
                    destination.push_back(std::move(entry));
            }
            else
                result.push_back(node);
        }
        // 不移动原解析树再检查键名；#base 按子键递归填补，显式定义优先。
        // Keep parsed keys intact; recursively inherit missing children, preserving explicit values.
        for (const auto &base : bases)
        {
            auto found = std::find_if(result.begin(), result.end(), [&](const auto &own) {
                return KeyValuesNameEquals(own.key, base.key);
            });
            if (found == result.end())
                result.push_back(base);
            else if (found->isBlock && base.isBlock)
                MergeBase(*found, base);
        }
        visiting.erase(key);
        return result;
    }
    std::unique_ptr<CSoundParametersInternal> Parse(const KeyValuesNode &node)
    {
        auto value = std::make_unique<CSoundParametersInternal>();
        for (const auto &field : node.children)
        {
            if (!Active(field.condition) || field.isBlock)
                continue;
            auto key = Lower(field.key);
            if (key == "channel")
                value->ChannelFromString(field.value.c_str());
            else if (key == "volume")
                value->VolumeFromString(field.value.c_str());
            else if (key == "pitch")
                value->PitchFromString(field.value.c_str());
            else if (key == "soundlevel")
                value->SoundLevelFromString(field.value.c_str());
            else if (key == "attenuation")
            {
                auto range = Range(field.value.c_str());
                auto convert = [](float a) { return a > 0 ? 50 + 20 / a : 0.f; };
                float a = convert(range.first), b = convert(range.second);
                value->SetSoundLevel((std::min)(a, b), std::fabs(a - b));
            }
            else if (key == "delay_msec")
            {
                float delay = Scalar(field.value);
                if (delay < 0 || delay > 65535)
                    throw std::runtime_error("Invalid sound delay.");
                value->SetDelayMsec(int(delay));
            }
            else if (key == "play_to_owner_only")
                value->SetOnlyPlayToOwner(Scalar(field.value) != 0);
        }
        for (const auto &wave : Waves(node))
            ExpandSoundNameMacros(*value, wave.c_str());
        if (!value->NumSoundNames())
            throw std::runtime_error("Sound event has no wave entries: " + node.key);
        return value;
    }
    BlueSoundCueDefinition Definition(const char *name, const CSoundParametersInternal &p, uint32_t first,
                                      std::vector<BlueSoundCueVariant> &variants)
    {
        BlueSoundCueDefinition d{};
        d.size = sizeof(d);
        d.name = name;
        d.flags = (p.OnlyPlayToOwner() ? BLUE_CUE_OWNER_ONLY : 0) |
                  (p.ShouldPreload() ? BLUE_CUE_PRELOAD : 0) | (p.UsesGenderToken() ? BLUE_CUE_GENDER : 0) |
                  (p.HadMissingWaveFiles() ? BLUE_CUE_MISSING : 0);
        d.volumeMin = (std::clamp)(float(p.GetVolume().start), 0.f, 1.f);
        d.volumeMax = (std::clamp)(float(p.GetVolume().start) + float(p.GetVolume().range), d.volumeMin, 1.f);
        d.pitchMin = p.GetPitch().start;
        d.pitchMax = d.pitchMin + p.GetPitch().range;
        d.levelMin = p.GetSoundLevel().start;
        d.levelMax = d.levelMin + p.GetSoundLevel().range;
        // The SDK stores this field as uint16, including the -1 replacement sentinel.
        d.channel = p.GetChannel() == uint16(CHAN_REPLACE) ? BLUE_CUE_REPLACE_CHANNEL : p.GetChannel();
        d.delayMilliseconds = p.GetDelayMsec();
        d.firstVariant = first;
        d.variantCount = uint32_t(p.NumSoundNames());
        for (int i = 0; i < p.NumSoundNames(); ++i)
        {
            auto file = p.GetSoundNames()[i];
            BlueSoundCueVariant v{};
            auto symbol = file.symbol;
            Copy(v.wave, GetWaveName(symbol));
            v.gender = file.gender;
            v.present = 1;
            variants.push_back(v);
        }
        return d;
    }
    void Load(const std::string &input, bool overlay, bool preload)
    {
        Thread();
        auto file = BlueSource::ServerFilePath(input.c_str());
        std::set<std::string> visiting;
        std::vector<KeyValuesNode> nodes;
        try { nodes = Nodes(file, visiting); }
        catch (const std::runtime_error &error)
        {
            EmitterLog("Skipping sound script " + file + ": " + error.what(), BlueTier0LogLevel::Warning);
            return;
        }
        std::vector<BlueSoundCueDefinition> definitions;
        std::vector<BlueSoundCueVariant> variants;
        std::set<std::string> seen;
        for (auto &node : nodes)
            if (node.isBlock)
            {
                if (seen.contains(Lower(node.key)))
                {
                    EmitterLog("Ignoring duplicate sound event " + file + " :: " + node.key,
                               BlueTier0LogLevel::Warning);
                    continue;
                }
                const auto first = variants.size();
                try
                {
                    auto p = Parse(node);
                    p->SetShouldPreload(preload);
                    auto definition = Definition(node.key.c_str(), *p, uint32_t(first), variants);
                    definitions.push_back(definition);
                    seen.insert(Lower(node.key));
                }
                catch (const std::runtime_error &error)
                {
                    variants.resize(first);
                    EmitterLog("Skipping sound event " + file + " :: " + node.key + ": " + error.what(),
                               BlueTier0LogLevel::Warning);
                }
            }
        auto import = [&](const std::vector<BlueSoundCueDefinition> &rows) {
            return Cues().Import(context, file.c_str(), overlay, preload, rows.data(),
                                 uint32_t(rows.size()), variants.data(), uint32_t(variants.size()));
        };
        auto status = import(definitions);
        if (status == R::InvalidArgument)
        {
            // Only malformed content takes this slow path. Native imports remain atomic.
            std::vector<BlueSoundCueDefinition> valid;
            for (const auto &definition : definitions)
            {
                BlueSoundCueContext probe = 0;
                Need(Cues().Create(1, &probe), "Create sound validation catalog");
                const auto result = Cues().Import(probe, file.c_str(), overlay, preload, &definition, 1,
                                                  variants.data(), uint32_t(variants.size()));
                Need(Cues().Destroy(probe), "Release sound validation catalog");
                if (result == R::InvalidArgument)
                {
                    EmitterLog("Skipping invalid sound event " + file + " :: " + definition.name +
                                   " (channel=" + std::to_string(definition.channel) +
                                   ", pitch=" + std::to_string(definition.pitchMin) + "," +
                                   std::to_string(definition.pitchMax) + ", level=" +
                                   std::to_string(definition.levelMin) + "," +
                                   std::to_string(definition.levelMax) + ")",
                               BlueTier0LogLevel::Warning);
                    continue;
                }
                Need(result, "Validate sound event");
                valid.push_back(definition);
            }
            definitions.swap(valid);
            status = import(definitions);
        }
        Need(status, ("Import sound script " + file).c_str());
        for (const auto &definition : definitions)
        {
            const auto node = std::find_if(nodes.begin(), nodes.end(), [&](const auto &entry) {
                return entry.isBlock && entry.key == definition.name;
            });
            uint32_t id = 0;
            Need(Cues().Find(context, definition.name, &id), "Resolve imported sound event");
            auto info = Info(id);
            templates.insert_or_assign({id, info.script}, *node);
        }
    }
    bool Start()
    {
        KeyValuesDocument manifest;
        try { manifest = Document("scripts/game_sounds_manifest.txt"); }
        catch (const std::runtime_error &error)
        {
            EmitterLog(std::string("Sound manifest unavailable; using an empty sound catalog: ") + error.what(),
                       BlueTier0LogLevel::Warning);
            return true;
        }
        auto *root = manifest.Find("game_sounds_manifest");
        if (!root || !root->isBlock)
        {
            EmitterLog("Invalid game_sounds_manifest.txt root; using an empty sound catalog.",
                       BlueTier0LogLevel::Warning);
            return true;
        }
        unsigned loaded = 0;
        for (const auto &entry : root->children)
            if (Active(entry.condition))
            {
                if (KeyValuesNameEquals(entry.key, "precache_file") ||
                    KeyValuesNameEquals(entry.key, "preload_file"))
                {
                    Load(entry.value, false, KeyValuesNameEquals(entry.key, "preload_file"));
                    ++loaded;
                }
            }
        if (!loaded)
            EmitterLog("Sound manifest contains no script files; using an empty sound catalog.",
                       BlueTier0LogLevel::Warning);
        std::vector<uint8_t> bytes;
        std::string source, error;
        if (content.ReadFile("scripts/global_actors.txt", bytes, source, error))
        {
            KeyValuesDocument document;
            if (!ParseKeyValues(std::string_view(reinterpret_cast<const char *>(bytes.data()), bytes.size()),
                                document, error))
                throw std::runtime_error(error);
            auto *root = document.Find("globalactors");
            if (root)
                for (auto &actor : root->children)
                    actors[Lower(actor.key)] = Lower(actor.value) == "female" ? GENDER_FEMALE
                                               : Lower(actor.value) == "male" ? GENDER_MALE
                                                                              : GENDER_NONE;
        }
        EmitterLog("Sound manifest loaded: " + std::to_string(GetSoundCount()) + " active events from " +
                       std::to_string(loaded) + " manifest entries.",
                   BlueTier0LogLevel::Info);
        return true;
    }
    KeyValuesNode Export(uint32_t index)
    {
        auto info = Info(index);
        auto found = templates.find({index, info.script});
        KeyValuesNode node;
        if (found != templates.end())
            node = found->second;
        node.key = info.name;
        node.isBlock = true;
        auto *p = InternalGetParametersForSound(int(index));
        Set(node, "channel", p->ChannelToString());
        Set(node, "volume", p->VolumeToString());
        Set(node, "pitch", p->PitchToString());
        Set(node, "soundlevel", p->SoundLevelToString());
        Set(node, "delay_msec", std::to_string(p->GetDelayMsec()));
        Set(node, "play_to_owner_only", p->OnlyPlayToOwner() ? "1" : "0");
        std::erase_if(node.children, [](const auto &n) {
            return KeyValuesNameEquals(n.key, "wave") || KeyValuesNameEquals(n.key, "rndwave") ||
                   KeyValuesNameEquals(n.key, "attenuation");
        });
        const bool converted = p->NumConvertedNames() > 0;
        int count = converted ? p->NumConvertedNames() : p->NumSoundNames();
        KeyValuesNode random;
        random.key = "rndwave";
        random.isBlock = true;
        for (int i = 0; i < count; ++i)
        {
            auto sym = (converted ? p->GetConvertedNames()[i] : p->GetSoundNames()[i]).symbol;
            KeyValuesNode wave;
            wave.key = "wave";
            wave.value = GetWaveName(sym);
            if (count == 1)
                node.children.push_back(wave);
            else
                random.children.push_back(wave);
        }
        if (count > 1)
            node.children.push_back(std::move(random));
        return node;
    }

  public:
    explicit SoundEmitter(const ContentSystem &c) : content(c)
    {
        Need(Cues().Create(0, &context), "Create native sound catalog");
    }
    ~SoundEmitter()
    {
        shadows.clear();
        if (context)
            Cues().Destroy(context);
    }
    bool Connect(CreateInterfaceFn factory) override
    {
        Thread();
        if (!factory || !factory("VFileSystem022", nullptr))
            return false;
        ++connections;
        return true;
    }
    void Disconnect() override
    {
        Thread();
        if (connections)
            --connections;
    }
    void *QueryInterface(const char *name) override
    {
        return name && !strcmp(name, SOUNDEMITTERSYSTEM_INTERFACE_VERSION)
                   ? static_cast<ISoundEmitterSystemBase *>(this)
                   : nullptr;
    }
    InitReturnVal_t Init() override
    {
        Thread();
        appInitialized = true;
        return INIT_OK;
    }
    void Shutdown() override
    {
        Thread();
        users = 0;
        appInitialized = false;
    }
    bool ModInit() override
    {
        Thread();
        if (users)
        {
            ++users;
            return true;
        }
        try
        {
            if (!Start())
                return false;
            users = 1;
            return true;
        }
        catch (const std::exception &e)
        {
            EmitterLog(e.what());
            FlushCatalog();
            return false;
        }
    }
    void FlushCatalog()
    {
        shadows.clear();
        templates.clear();
        actors.clear();
        sourceFiles.clear();
        names.clear();
        sources.clear();
        Need(Cues().Destroy(context), "Destroy sound catalog");
        context = 0;
        Need(Cues().Create(0, &context), "Recreate sound catalog");
    }
    void ModShutdown() override
    {
        Thread();
        if (users && !--users)
            FlushCatalog();
    }
    int GetSoundIndex(const char *name) const override
    {
        Thread();
        if (!name || !*name)
            return -1;
        uint32_t i = 0;
        auto r = Cues().Find(context, name, &i);
        if (r == R::NotReady)
            return -1;
        Need(r, "Find sound event");
        return int(i);
    }
    bool IsValidIndex(int i) override
    {
        Thread();
        if (i < 0)
            return false;
        BlueSoundCueInfo info{};
        info.size = sizeof(info);
        return Cues().Read(context, uint32_t(i), &info) == R::Ok;
    }
    int GetSoundCount() override
    {
        int count = 0;
        for (int i = First(); i != InvalidIndex(); i = Next(i))
            ++count;
        return count;
    }
    const char *GetSoundName(int i) override
    {
        if (!IsValidIndex(i))
            return "";
        names[i] = Info(i).name;
        return names[i].c_str();
    }
    bool GetParametersForSound(const char *name, CSoundParameters &p, gender_t gender,
                               bool emit = false) override
    {
        int index = GetSoundIndex(name);
        if (index < 0)
            return false;
        auto info = Info(index);
        BlueSoundCueSelection selected{};
        selected.size = sizeof(selected);
        auto r = Cues().Select(context, uint32_t(index), uint32_t(gender), emit ? 1u : 0u, &selected);
        if (r == R::NotReady)
            return false;
        Need(r, "Select sound parameters");
        if (strlen(selected.wave) >= sizeof(p.soundname))
        {
            EmitterLog("Selected wave exceeds CSoundParameters::soundname: " + std::string(selected.wave));
            return false;
        }
        CSoundParameters output;
        output.channel = info.channel;
        output.volume = selected.volume;
        output.pitch = selected.pitch;
        output.pitchlow = info.pitchMin;
        output.pitchhigh = info.pitchMax;
        output.soundlevel = soundlevel_t(selected.level);
        output.play_to_owner_only = (info.flags & BLUE_CUE_OWNER_ONLY) != 0;
        output.count = int(selected.variantCount);
        output.delay_msec = info.delayMilliseconds;
        memcpy(output.soundname, selected.wave, strlen(selected.wave) + 1);
        p = output;
        return true;
    }
    const char *GetWaveName(CUtlSymbol &sym) override
    {
        Thread();
        auto id = UtlSymId_t(sym);
        return id < symbols.size() ? symbols[id].c_str() : "";
    }
    // IEngineSound 收到的是 soundscript 名字（武器、脚步等），必须解析成波形。
    // IEngineSound receives soundscript names (weapons, footsteps); resolve them
    // to an actual wave here.
    bool SelectScript(const char *name, char *wave, size_t capacity, float *volume, int *pitch,
                      int *level, int *channel)
    {
        CSoundParameters parameters;
        if (!name || !*name || !wave || capacity == 0)
            return false;
        if (!GetParametersForSound(name, parameters, GENDER_NONE, false))
            return false;
        if (!parameters.soundname[0])
            return false;
        strncpy_s(wave, capacity, parameters.soundname, _TRUNCATE);
        if (volume)
            *volume = parameters.volume;
        if (pitch)
            *pitch = parameters.pitch;
        if (level)
            *level = parameters.soundlevel;
        if (channel)
            *channel = parameters.channel;
        return true;
    }
    CUtlSymbol AddWaveName(const char *name) override
    {
        Thread();
        if (!name || !*name)
            return CUtlSymbol();
        std::string text = name;
        if (text.size() > 1023)
            throw std::runtime_error("Wave name too long.");
        auto key = Lower(text);
        auto it = symbolIndex.find(key);
        if (it != symbolIndex.end())
            return CUtlSymbol(it->second);
        if (symbols.size() >= UTL_INVAL_SYMBOL)
            throw std::runtime_error("SDK wave symbol table is full.");
        UtlSymId_t id = UtlSymId_t(symbols.size());
        symbols.push_back(text);
        symbolIndex.emplace(key, id);
        return CUtlSymbol(id);
    }
    soundlevel_t LookupSoundLevel(const char *name) override
    {
        int i = GetSoundIndex(name);
        return i < 0 ? SNDLVL_NONE : soundlevel_t(Info(i).levelMin);
    }
    const char *GetWavFileForSound(const char *name, const char *model) override
    {
        return GetWavFileForSound(name, GetActorGender(model));
    }
    const char *GetWavFileForSound(const char *name, gender_t gender) override
    {
        CSoundParameters p;
        if (!GetParametersForSound(name, p, gender))
            return "";
        scratch = p.soundname;
        return scratch.c_str();
    }
    int CheckForMissingWavFiles(bool verbose) override
    {
        int missing = 0;
        for (int i = First(); i != InvalidIndex(); i = Next(i))
        {
            auto info = Info(i);
            for (uint32_t n = 0; n < info.variantCount; ++n)
            {
                BlueSoundCueVariant wave{};
                Need(Cues().Variant(context, i, n, &wave), "Read wave for existence check");
                // 句子与实时语音不是磁盘 WAV，由各自运行时负责解析。
                // Sentences and live voice are runtime references, not disk WAV files.
                bool runtimeReference = false;
                for (const char *prefix = wave.wave; IsSoundChar(*prefix); ++prefix)
                    if (*prefix == CHAR_SENTENCE || *prefix == CHAR_USERVOX)
                        runtimeReference = true;
                if (runtimeReference)
                    continue;
                std::vector<uint8_t> bytes;
                std::string source, error;
                bool present = content.ReadFile(SoundPath(wave.wave), bytes, source, error);
                Need(Cues().Present(context, i, n, present), "Record actual wave availability");
                if (!present)
                {
                    ++missing;
                    if (verbose)
                        EmitterLog("Missing " + SoundPath(wave.wave), BlueTier0LogLevel::Warning);
                }
            }
        }
        return missing;
    }
    const char *GetSourceFileForSound(int i) const override
    {
        if (i < 0)
            return "";
        auto info = Info(i);
        sources[i] = info.source;
        return sources[i].c_str();
    }
    int First() const override
    {
        uint32_t i = 0;
        auto r = Cues().Next(context, UINT32_MAX, &i);
        if (r == R::NotReady)
            return -1;
        Need(r, "First sound event");
        return int(i);
    }
    int Next(int i) const override
    {
        if (i < 0)
            return -1;
        uint32_t n = 0;
        auto r = Cues().Next(context, uint32_t(i), &n);
        if (r == R::NotReady)
            return -1;
        Need(r, "Next sound event");
        return int(n);
    }
    int InvalidIndex() const override
    {
        return -1;
    }
    CSoundParametersInternal *InternalGetParametersForSound(int i) override
    {
        if (!IsValidIndex(i))
            return nullptr;
        auto info = Info(i);
        auto pending = std::make_unique<CSoundParametersInternal>();
        pending->SetVolume(info.volumeMin, info.volumeMax - info.volumeMin);
        pending->SetPitch(float(info.pitchMin), float(info.pitchMax - info.pitchMin));
        pending->SetSoundLevel(float(info.levelMin), float(info.levelMax - info.levelMin));
        pending->SetChannel(info.channel);
        pending->SetDelayMsec(info.delayMilliseconds);
        pending->SetOnlyPlayToOwner(info.flags & BLUE_CUE_OWNER_ONLY);
        pending->SetShouldPreload(info.flags & BLUE_CUE_PRELOAD);
        pending->SetUsesGenderToken(info.flags & BLUE_CUE_GENDER);
        pending->SetHadMissingWaveFiles(info.flags & BLUE_CUE_MISSING);
        for (uint32_t n = 0; n < info.variantCount; ++n)
        {
            BlueSoundCueVariant v{};
            Need(Cues().Variant(context, i, n, &v), "Build SDK wave shadow");
            SoundFile sound;
            sound.symbol = AddWaveName(v.wave);
            sound.gender = byte(v.gender);
            sound.available = v.present != 0;
            pending->AddSoundName(sound);
        }
        auto found = templates.find({uint32_t(i), info.script});
        if (found != templates.end())
            for (auto &raw : Waves(found->second))
            {
                SoundFile sound;
                sound.symbol = AddWaveName(raw.c_str());
                pending->AddConvertedName(sound);
            }
        auto &value = shadows[i];
        if (!value)
            value = std::move(pending);
        else
            value->CopyFrom(*pending);
        return value.get();
    }
    bool AddSound(const char *name, const char *source, const CSoundParametersInternal &p) override
    {
        Thread();
        if (GetSoundIndex(name) >= 0)
            return false;
        auto file = BlueSource::ServerFilePath(source);
        std::vector<BlueSoundCueVariant> variants;
        auto d = Definition(
            name, p, 0, variants); // Import new entries through a staged file containing existing entries.
        std::vector<BlueSoundCueDefinition> definitions;
        std::deque<std::string> stableNames;
        for (int i = First(); i != -1; i = Next(i))
        {
            auto info = Info(i);
            if (Lower(info.source) != Lower(file))
                continue;
            auto *existing = InternalGetParametersForSound(i);
            stableNames.push_back(info.name);
            definitions.push_back(
                Definition(stableNames.back().c_str(), *existing, uint32_t(variants.size()), variants));
        }
        definitions.push_back(d);
        uint32_t overlay = 0, preload = 0;
        for (const auto &existing : Scripts())
            if (Lower(existing.file) == Lower(file))
            {
                overlay = existing.overlay;
                preload = existing.preload;
                break;
            }
        Need(Cues().Import(context, file.c_str(), overlay, preload, definitions.data(),
                           uint32_t(definitions.size()), variants.data(), uint32_t(variants.size())),
             "Add native sound event");
        int index = GetSoundIndex(name);
        UpdateSoundParameters(name, p);
        return index >= 0;
    }
    void RemoveSound(const char *name) override
    {
        int i = GetSoundIndex(name);
        if (i >= 0)
            Need(Cues().Remove(context, i), "Remove sound event");
    }
    void MoveSound(const char *name, const char *file) override
    {
        int index = GetSoundIndex(name);
        if (index < 0)
            return;
        auto before = Info(index);
        auto previous = templates.find({uint32_t(index), before.script});
        std::unique_ptr<KeyValuesNode> shadow;
        if (previous != templates.end())
            shadow = std::make_unique<KeyValuesNode>(previous->second);
        Need(Cues().Move(context, index, BlueSource::ServerFilePath(file).c_str()), "Move sound event");
        if (shadow)
            templates.insert_or_assign({uint32_t(index), Info(index).script}, std::move(*shadow));
    }
    void RenameSound(const char *old, const char *name) override
    {
        int i = GetSoundIndex(old);
        if (i >= 0)
            Need(Cues().Rename(context, i, name), "Rename sound event");
    }
    void UpdateSoundParameters(const char *name, const CSoundParametersInternal &p) override
    {
        int i = GetSoundIndex(name);
        if (i < 0)
            throw std::runtime_error("UpdateSoundParameters: unknown event.");
        std::vector<BlueSoundCueVariant> variants;
        auto d = Definition(name, p, 0, variants);
        Need(Cues().Edit(context, i, &d, variants.data(), uint32_t(variants.size())), "Edit sound event");
        auto info = Info(i);
        auto found = templates.find({uint32_t(i), info.script});
        KeyValuesNode node;
        if (found != templates.end())
            node = found->second;
        node.key = name;
        node.isBlock = true;
        std::erase_if(node.children, [](const auto &c) {
            return KeyValuesNameEquals(c.key, "wave") || KeyValuesNameEquals(c.key, "rndwave");
        });
        bool converted = p.NumConvertedNames() > 0;
        int count = converted ? p.NumConvertedNames() : p.NumSoundNames();
        KeyValuesNode random;
        random.key = "rndwave";
        random.isBlock = true;
        for (int n = 0; n < count; ++n)
        {
            auto sym = (converted ? p.GetConvertedNames()[n] : p.GetSoundNames()[n]).symbol;
            KeyValuesNode wave;
            wave.key = "wave";
            wave.value = GetWaveName(sym);
            if (count == 1)
                node.children.push_back(wave);
            else
                random.children.push_back(wave);
        }
        if (count > 1)
            node.children.push_back(std::move(random));
        templates.insert_or_assign({uint32_t(i), info.script}, std::move(node));
    }
    int GetNumSoundScripts() const override
    {
        return int(Scripts().size());
    }
    const char *GetSoundScriptName(int i) const override
    {
        auto scripts = Scripts();
        if (i < 0 || size_t(i) >= scripts.size())
            return "";
        sources[0x80000000u + uint32_t(i)] = scripts[i].file;
        return sources[0x80000000u + uint32_t(i)].c_str();
    }
    bool IsSoundScriptDirty(int i) const override
    {
        auto scripts = Scripts();
        return i >= 0 && size_t(i) < scripts.size() && scripts[i].dirty;
    }
    int FindSoundScript(const char *name) const override
    {
        if (!name)
            return -1;
        auto scripts = Scripts();
        for (size_t i = 0; i < scripts.size(); ++i)
            if (Lower(scripts[i].file) == Lower(name))
                return int(i);
        return -1;
    }
    void SaveChangesToSoundScript(int i) override
    {
        auto scripts = Scripts();
        if (i < 0 || size_t(i) >= scripts.size())
            throw std::runtime_error("Invalid sound script index.");
        auto script = scripts[i];
        std::ostringstream stream;
        for (int sound = First(); sound != -1; sound = Next(sound))
            if (Info(sound).script == script.index)
                Serialize(stream, Export(sound));
        auto bytes = stream.str();
        auto file = BlueSource::ServerFilePath(script.file);
        const auto &io = BlueWorldServiceBinding::Acquire<BlueStreamAPI>("BlueEngine_GetStreamAPI", 1);
        auto physical =
            content.GetDiscovery().gameDirectory /
            std::filesystem::path(std::u8string(reinterpret_cast<const char8_t *>(file.data()), file.size()));
        Need(io.Path(BLUE_PATH_MKDIR, Utf8(physical.parent_path()).c_str(), nullptr, 0, nullptr),
             "Create sound script directory");
        uint32_t error = 0;
        Need(BlueSource::FileIO().WriteAtomic(Utf8(content.GetDiscovery().gameDirectory).c_str(),
                                              file.c_str(), reinterpret_cast<const uint8_t *>(bytes.data()),
                                              bytes.size(), &error),
             "Commit sound script atomically");
        Need(Cues().CleanScript(context, script.index), "Clear saved sound script dirty flag");
    }
    void ExpandSoundNameMacros(CSoundParametersInternal &p, const char *name) override
    {
        if (!name || !*name)
            return;
        std::string input = name;
        bool macro = Lower(input).find("$gender") != std::string::npos;
        SoundFile raw;
        raw.symbol = AddWaveName(name);
        p.AddConvertedName(raw);
        if (macro)
        {
            p.SetUsesGenderToken(true);
            for (gender_t gender : {GENDER_MALE, GENDER_FEMALE})
            {
                SoundFile wave;
                wave.gender = byte(gender);
                wave.symbol = AddWaveName(Expand(gender, input).c_str());
                p.AddSoundName(wave);
            }
        }
        else
        {
            SoundFile wave;
            wave.symbol = AddWaveName(name);
            p.AddSoundName(wave);
        }
    }
    gender_t GetActorGender(const char *model) override
    {
        Thread();
        if (!model)
            return GENDER_NONE;
        auto name = Lower(model);
        auto slash = name.rfind('/');
        if (slash != std::string::npos)
            name.erase(0, slash + 1);
        auto dot = name.rfind('.');
        if (dot != std::string::npos)
            name.resize(dot);
        auto it = actors.find(name);
        return it == actors.end() ? GENDER_NONE : it->second;
    }
    void GenderExpandString(const char *model, const char *in, char *out, int size) override
    {
        GenderExpandString(GetActorGender(model), in, out, size);
    }
    void GenderExpandString(gender_t gender, const char *in, char *out, int size) override
    {
        if (!out || size <= 0)
            return;
        out[0] = 0;
        if (!in)
            return;
        auto value = Expand(gender, in);
        if (value.size() >= size_t(size))
            throw std::runtime_error("Gender expansion buffer too small.");
        memcpy(out, value.c_str(), value.size() + 1);
    }
    bool IsUsingGenderToken(const char *name) override
    {
        int i = GetSoundIndex(name);
        return i >= 0 && (Info(i).flags & BLUE_CUE_GENDER);
    }
    unsigned GetManifestFileTimeChecksum() override
    {
        uint32_t hash = 2166136261u;
        for (const auto &path : sourceFiles)
        {
            uint64_t ticks = 0;
            std::string error;
            if (!content.GetFileTimestamp(path, ticks, error))
            {
                EmitterLog(error);
                return 0;
            }
            for (unsigned char c : path)
            {
                hash ^= c;
                hash *= 16777619u;
            }
            for (int i = 0; i < 8; ++i)
            {
                hash ^= uint8_t(ticks >> (i * 8));
                hash *= 16777619u;
            }
        }
        return hash;
    }
    void AddSoundOverrides(const char *file, bool preload = false) override
    {
        Load(BlueSource::ServerFilePath(file), true, preload);
    }
    void ClearSoundOverrides() override
    {
        Need(Cues().ClearOverrides(context), "Restore base sound layers");
    }
    bool GetParametersForSoundEx(const char *name, HSOUNDSCRIPTHANDLE &handle, CSoundParameters &p,
                                 gender_t gender, bool emit = false) override
    {
        int index = GetSoundIndex(name);
        if (index < 0)
        {
            handle = SOUNDEMITTER_INVALID_HANDLE;
            return false;
        }
        handle = HSOUNDSCRIPTHANDLE(index);
        return GetParametersForSound(name, p, gender, emit);
    }
    soundlevel_t LookupSoundLevelByHandle(const char *name, HSOUNDSCRIPTHANDLE &handle) override
    {
        int i = GetSoundIndex(name);
        handle = i < 0 ? SOUNDEMITTER_INVALID_HANDLE : HSOUNDSCRIPTHANDLE(i);
        return i < 0 ? SNDLVL_NONE : soundlevel_t(Info(i).levelMin);
    }
    void ReloadSoundEntriesInList(IFileList *files) override
    {
        if (!files)
            return;
        auto scripts = Scripts();
        for (const auto &s : scripts)
            if (files->IsFileInList(s.file))
                Load(s.file, s.overlay, s.preload);
    }
    void Flush() override
    {
        auto leases = users;
        FlushCatalog();
        if (leases)
        {
            if (!Start())
                throw std::runtime_error("Sound manifest reload failed.");
            users = leases;
        }
    }
};
static_assert(!std::is_abstract_v<SoundEmitter>);
std::unique_ptr<SoundEmitter> provider;
} // namespace

// 供 IEngineSound 使用：把 soundscript 名字解析成波形与参数。
// Used by IEngineSound: resolve a soundscript name to a wave and parameters.
bool BlueBridge_SelectSoundScript(const char *name, char *wave, size_t capacity, float *volume,
                                  int *pitch, int *level, int *channel)
{
    try
    {
        return provider && provider->SelectScript(name, wave, capacity, volume, pitch, level, channel);
    }
    catch (...)
    {
        return false;
    }
}
bool BlueBridge_InitializeSoundEmitter()
{
    if (provider)
        return true;
    try
    {
        auto *content = BlueBridge_GetConfiguredServerContent();
        if (!content)
            return false;
        auto engine = GetModuleHandleW(L"Engine.dll");
        auto query =
            engine
                ? reinterpret_cast<BlueSoundCueGetAPIFn>(GetProcAddress(engine, "BlueEngine_GetSoundCueAPI"))
                : nullptr;
        if (!query || !query(1, sizeof(BlueSoundCueAPI)))
            throw std::runtime_error("Rebuild Engine.dll: sound cue API v1 is missing.");
        auto pending = std::make_unique<SoundEmitter>(*content);
        if (!BlueBridge_RegisterSourceTestInterface(SOUNDEMITTERSYSTEM_INTERFACE_VERSION, pending.get()))
            return false;
        provider = std::move(pending);
        EmitterLog("VSoundEmitter002 registered; native sound cue catalog connected.",
                   BlueTier0LogLevel::Info);
        return true;
    }
    catch (const std::exception &e)
    {
        EmitterLog(e.what());
        return false;
    }
}
void BlueBridge_ShutdownSoundEmitter()
{
    if (provider)
    {
        BlueBridge_UnregisterSourceTestInterface(SOUNDEMITTERSYSTEM_INTERFACE_VERSION, provider.get());
        provider.reset();
    }
}
