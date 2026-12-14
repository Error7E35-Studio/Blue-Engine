// Copyright (c) 2026 Error7E35 Studio (Blue Engine contributions).
// See the repository LICENSE.txt for Blue Engine licensing terms.

// 只在此解析 Source 资源语法；文本查找、颜色解析和缩放由独立原生服务执行。
// Parse Source resource syntax here only; independent native services own text, colors and scaling.
namespace UIResources
{
std::unique_ptr<KeyValues, KVDelete> LoadKV(const char *file, const char *path = nullptr,bool escapes=false)
{
    if (!file || !BlueBridge_GetFileSystem())
        return {};
    CUtlBuffer bytes;
    if (!BlueBridge_GetFileSystem()->ReadFile(file, path, bytes))
        return {};
    const auto *begin = static_cast<const uint8_t *>(bytes.Base());
    const int size = bytes.TellPut();
    if (!begin || size <= 0)
        return {};
    std::string text;
    if (size >= 2 && begin[0] == 255 && begin[1] == 254)
    {
        if ((size - 2) % 2)
            return {};
        std::wstring wide;
        wide.reserve(size_t(size - 2) / 2);
        for (int n = 2; n < size; n += 2)
            wide.push_back(wchar_t(begin[n] | uint16_t(begin[n + 1]) << 8));
        text = UIUTF8(wide.c_str());
    }
    else
    {
        const int bom = size >= 3 && begin[0] == 239 && begin[1] == 187 && begin[2] == 191 ? 3 : 0;
        text.assign(reinterpret_cast<const char *>(begin + bom), size_t(size - bom));
    }
    auto root = std::unique_ptr<KeyValues, KVDelete>(new KeyValues("UIResource"));
    root->UsesEscapeSequences(escapes);
    if (!root->LoadFromBuffer(file, text.c_str(), BlueBridge_GetFileSystem(), path))
        return {};
    return root;
}
class Dictionary
{
    void *value = nullptr;

  public:
    Dictionary()
    {
        Need(UI().resources->Create(&value), "Create native UI resource dictionary");
    }
    ~Dictionary()
    {
        if (value && runtime)
            UI().resources->Destroy(value);
    }
    Dictionary(const Dictionary &) = delete;
    Dictionary &operator=(const Dictionary &) = delete;
    void Clear()
    {
        Need(UI().resources->Clear(value), "Clear native resource dictionary");
    }
    uint32_t Put(const char *key, const wchar_t *text, const char *origin = "")
    {
        uint32_t id = 0;
        Need(UI().resources->Put(value, key, text, origin, &id), "Store native UI resource");
        return id;
    }
    uint32_t Find(const char *key)
    {
        uint32_t id = UINT32_MAX;
        Need(UI().resources->Find(value, key, &id), "Find native UI resource");
        return id;
    }
    std::wstring Read(uint32_t id)
    {
        uint32_t count = 0;
        Need(UI().resources->Read(value, id, nullptr, 0, &count), "Measure native UI string");
        std::wstring text(count, 0);
        Need(UI().resources->Read(value, id, text.data(), count, &count), "Read native UI string");
        text.pop_back();
        return text;
    }
    std::string Name(uint32_t id, bool origin = false)
    {
        auto fn = origin ? UI().resources->Origin : UI().resources->Name;
        uint32_t count = 0;
        Need(fn(value, id, nullptr, 0, &count), "Measure native resource name");
        std::string text(count, 0);
        Need(fn(value, id, text.data(), count, &count), "Read native resource name");
        text.pop_back();
        return text;
    }
    uint32_t Count()
    {
        uint32_t count = 0;
        Need(UI().resources->Count(value, &count), "Count native UI resources");
        return count;
    }
    uint32_t Color(const char *key, uint32_t fallback)
    {
        uint32_t color = fallback;
        Need(UI().resources->Color(value, key, fallback, &color), "Resolve native color");
        return color;
    }
    void Import(KeyValues *node, const std::string &prefix, const char *file)
    {
        std::set<std::string> names;
        for (auto *child = node->GetFirstSubKey(); child; child = child->GetNextKey())
        {
            std::string name=child->GetName();
            std::transform(name.begin(),name.end(),name.begin(),[](unsigned char c){return char(std::tolower(c));});
            // KeyValues::FindKey selects the first matching sibling, including
            // duplicate scheme bindings. Preserve that before native conversion.
            if(!names.insert(name).second)continue;
            const auto path =
                prefix.empty() ? std::string(child->GetName()) : prefix + "/" + child->GetName();
            if (child->GetFirstSubKey())
                Import(child, path, file);
            else
                Put(path.c_str(), UIWide(child->GetString()).c_str(), file);
        }
    }
};
uint32_t Packed(Color c)
{
    return uint32_t(c.r()) | uint32_t(c.g()) << 8 | uint32_t(c.b()) << 16 | uint32_t(c.a()) << 24;
}
Color ColorOf(uint32_t c)
{
    return Color(c & 255, (c >> 8) & 255, (c >> 16) & 255, (c >> 24) & 255);
}
class Localize final : public vgui::ILocalize
{
    std::unique_ptr<Dictionary> dictionary;
    struct Shadow
    {
        std::string name, file, utf8;
        std::wstring value;
    };
    std::map<uint32_t, Shadow> strings;
    std::vector<std::pair<std::string, std::string>> files;
    Dictionary &Data()
    {
        if (!dictionary)
            dictionary = std::make_unique<Dictionary>();
        return *dictionary;
    }
    static const char *Key(const char *name)
    {
        return name && *name == '#' ? name + 1 : name;
    }
    Shadow &Refresh(uint32_t id)
    {
        auto &s = strings[id];
        s.name = Data().Name(id);
        s.file = Data().Name(id, true);
        s.value = Data().Read(id);
        s.utf8 = UIUTF8(s.value.c_str());
        return s;
    }
    bool Load(const std::string &file, const char *path)
    {
        auto root = LoadKV(file.c_str(), path,true);
        if (!root)
            return false;
        auto *tokens = root->FindKey("Tokens");
        if (!tokens)
            return false;
        for (auto *token = tokens->GetFirstSubKey(); token; token = token->GetNextKey())
        {
            if (!_strnicmp(token->GetName(), "[english]", 9))
                continue;
            const auto id =
                Data().Put(Key(token->GetName()), UIWide(token->GetString()).c_str(), file.c_str());
            strings.erase(id);
        }
        const auto entry = std::make_pair(file, std::string(path ? path : ""));
        if (std::find(files.begin(), files.end(), entry) == files.end())
            files.push_back(entry);
        return true;
    }

  public:
    bool AddFile(const char *file, const char *path, bool) override
    {
        if (!file)
            return false;
        std::string name(file);
        const auto at = name.find("%language%");
        if (at == name.npos)
            return Load(name, path);
        char hostLanguage[64]{"english"};
        if (auto *host = BlueBridge_GetEngineClient())
            host->GetUILanguage(hostLanguage, sizeof(hostLanguage));
        std::string language =
            CommandLine() ? CommandLine()->ParmValue("-language", hostLanguage) : hostLanguage;
        const auto english = name.substr(0, at) + "english" + name.substr(at + 10);
        bool ok = Load(english, path);
        if (_stricmp(language.c_str(), "english"))
            ok = Load(name.substr(0, at) + language + name.substr(at + 10), path) || ok;
        return ok;
    }
    void RemoveAll() override
    {
        strings.clear();
        files.clear();
        dictionary.reset();
    }
    wchar_t *Find(const char *name) override
    {
        const auto id = FindIndex(name);
        if (id == INVALID_LOCALIZE_STRING_INDEX)
            return nullptr;
        auto it = strings.find(id);
        if (it == strings.end())
        {
            Refresh(id);
            it = strings.find(id);
        }
        return it->second.value.data();
    }
    StringIndex_t FindIndex(const char *name) override
    {
        return name ? Data().Find(Key(name)) : INVALID_LOCALIZE_STRING_INDEX;
    }
    const char *GetNameByIndex(StringIndex_t id) override
    {
        if (id >= Data().Count())
            return nullptr;
        auto it = strings.find(id);
        if (it == strings.end())
        {
            Refresh(id);
            it = strings.find(id);
        }
        return it->second.name.c_str();
    }
    wchar_t *GetValueByIndex(StringIndex_t id) override
    {
        if (!GetNameByIndex(id))
            return nullptr;
        return strings.at(id).value.data();
    }
    StringIndex_t GetFirstStringIndex() override
    {
        return Data().Count() ? 0 : INVALID_LOCALIZE_STRING_INDEX;
    }
    StringIndex_t GetNextStringIndex(StringIndex_t id) override
    {
        return id < Data().Count() && id + 1 < Data().Count() ? id + 1 : INVALID_LOCALIZE_STRING_INDEX;
    }
    void AddString(const char *name, wchar_t *value, const char *file) override
    {
        if (name && value)
        {
            const auto id = Data().Put(Key(name), value, file ? file : "");
            strings.erase(id);
        }
    }
    void SetValueByIndex(StringIndex_t id, wchar_t *value) override
    {
        if (id >= Data().Count() || !value)
            return;
        const auto name = Data().Name(id), file = Data().Name(id, true);
        Data().Put(name.c_str(), value, file.c_str());
        strings.erase(id);
    }
    bool SaveToFile(const char *file) override
    {
        if (!file)
            return false;
        std::unique_ptr<KeyValues, KVDelete> root(new KeyValues("lang"));
        root->SetString("Language", "English");
        auto *tokens = root->FindKey("Tokens", true);
        for (uint32_t id = 0; id < Data().Count(); ++id)
            if (!_stricmp(Data().Name(id, true).c_str(), file))
                tokens->SetWString(Data().Name(id).c_str(), GetValueByIndex(id));
        return root->SaveToFile(BlueBridge_GetFileSystem(), file, "MOD");
    }
    int GetLocalizationFileCount() override
    {
        return int(files.size());
    }
    const char *GetLocalizationFileName(int id) override
    {
        return id >= 0 && size_t(id) < files.size() ? files[id].first.c_str() : nullptr;
    }
    const char *GetFileNameByIndex(StringIndex_t id) override
    {
        return GetNameByIndex(id) ? strings.at(id).file.c_str() : nullptr;
    }
    void ReloadLocalizationFiles() override
    {
        const auto saved = files;
        RemoveAll();
        for (const auto &[file, path] : saved)
            Load(file, path.empty() ? nullptr : path.c_str());
    }
    const char *FindAsUTF8(const char *name) override
    {
        const auto id = FindIndex(name);
        return id == INVALID_LOCALIZE_STRING_INDEX ? nullptr
                                                   : (GetNameByIndex(id), strings.at(id).utf8.c_str());
    }
    void ConstructString(wchar_t *out, int bytes, const char *name, KeyValues *vars) override
    {
        if (!out || bytes < int(sizeof(wchar_t)))
            return;
        const auto *format = Find(name);
        const auto fallback = UIWide(name);
        std::vector<std::wstring> names, values;
        if (vars)
            for (auto *key = vars->GetFirstSubKey(); key; key = key->GetNextKey())
            {
                names.push_back(UIWide(key->GetName()));
                values.push_back(UIWide(key->GetString()));
            }
        std::vector<const wchar_t *> n, v;
        for (size_t i = 0; i < names.size(); ++i)
        {
            n.push_back(names[i].c_str());
            v.push_back(values[i].c_str());
        }
        uint32_t size = 0;
        Need(UI().resources->Format(format ? format : fallback.c_str(), n.data(), v.data(),
                                    uint32_t(n.size()), nullptr, 0, &size),
             "Measure native localized text");
        std::wstring result(size, 0);
        Need(UI().resources->Format(format ? format : fallback.c_str(), n.data(), v.data(),
                                    uint32_t(n.size()), result.data(), size, &size),
             "Construct native localized text");
        const auto count = (std::min)(size_t(bytes) / sizeof(wchar_t) - 1, result.size() - 1);
        std::copy_n(result.data(), count, out);
        out[count] = 0;
    }
    void ConstructString(wchar_t *out, int bytes, StringIndex_t id, KeyValues *vars) override
    {
        const auto *name = GetNameByIndex(id);
        ConstructString(out, bytes, name ? name : "", vars);
    }
} localize;

class Border final : public vgui::IBorder
{
    struct Line
    {
        int side, offset, start, end;
        Color color;
    };
    std::string name;
    int inset[4]{};
    bool paintFirst = false;
    backgroundtype_e background = BACKGROUND_FILLED;
    std::vector<Line> lines;

  public:
    void Paint(vgui::VPANEL panel) override
    {
        int width = 0, height = 0;
        panelProvider.GetSize(panel, width, height);
        Paint(0, 0, width, height);
    }
    void Paint(int x, int y, int right, int bottom) override
    {
        Paint(x, y, right, bottom, -1, 0, 0);
    }
    void Paint(int x, int y, int right, int bottom, int breakSide, int breakStart, int breakStop) override
    {
        for (const auto &line : lines)
        {
            surfaceProvider.DrawSetColor(line.color);
            const bool horizontal = line.side == SIDE_TOP || line.side == SIDE_BOTTOM;
            int start = (horizontal ? x : y) + line.start, end = (horizontal ? right : bottom) - line.end;
            const auto draw = [&](int a, int b) {
                if (b <= a)
                    return;
                switch (line.side)
                {
                case SIDE_TOP:
                    surfaceProvider.DrawFilledRect(a, y + line.offset, b, y + line.offset + 1);
                    break;
                case SIDE_BOTTOM:
                    surfaceProvider.DrawFilledRect(a, bottom - line.offset - 1, b, bottom - line.offset);
                    break;
                case SIDE_LEFT:
                    surfaceProvider.DrawFilledRect(x + line.offset, a, x + line.offset + 1, b);
                    break;
                case SIDE_RIGHT:
                    surfaceProvider.DrawFilledRect(right - line.offset - 1, a, right - line.offset, b);
                    break;
                }
            };
            if (line.side == breakSide && breakStop > breakStart)
            {
                const int base = horizontal ? x : y;
                draw(start, (std::min)(end, base + breakStart));
                draw((std::max)(start, base + breakStop), end);
            }
            else
                draw(start, end);
        }
    }
    void SetInset(int l, int t, int r, int b) override
    {
        inset[0] = l;
        inset[1] = t;
        inset[2] = r;
        inset[3] = b;
    }
    void GetInset(int &l, int &t, int &r, int &b) override
    {
        l = inset[0];
        t = inset[1];
        r = inset[2];
        b = inset[3];
    }
    void ApplySchemeSettings(vgui::IScheme *scheme, KeyValues *data) override
    {
        lines.clear();
        if (!scheme || !data)
            return;
        // backgroundtype 是交给 SDK Panel 的绘制选择，不是边框本身的几何类型。
        // This selects the SDK Panel background painter; it is not border geometry.
        const int kind = data->GetInt("backgroundtype", BACKGROUND_FILLED);
        if (kind < BACKGROUND_FILLED || kind > BACKGROUND_ROUNDEDCORNERS)
            throw std::runtime_error("Invalid scheme background type.");
        background = static_cast<backgroundtype_e>(kind);
        std::istringstream insets(data->GetString("inset", "0 0 0 0"));
        for (int &value : inset)
            if (!(insets >> value))
                value = 0;
        paintFirst = data->GetInt("paintfirst", 0) != 0;
        const char *sides[]{"Left", "Top", "Right", "Bottom"};
        for (int side = 0; side < 4; ++side)
            if (auto *group = data->FindKey(sides[side]))
                for (auto *entry = group->GetFirstSubKey(); entry; entry = entry->GetNextKey())
                {
                    Line line{side, entry->GetInt("offset", 0), 0, 0,
                              scheme->GetColor(entry->GetString("color", ""), Color(255, 255, 255, 255))};
                    std::istringstream offsets(entry->GetString("inset", "0 0"));
                    offsets >> line.start >> line.end;
                    lines.push_back(line);
                }
    }
    const char *GetName() override
    {
        return name.c_str();
    }
    void SetName(const char *text) override
    {
        name = text ? text : "";
    }
    backgroundtype_e GetBackgroundType() override
    {
        return background;
    }
    bool PaintFirst() override
    {
        return paintFirst;
    }
};
class Scheme final : public vgui::IScheme
{
  public:
    std::string file, tag;
    vgui::VPANEL sizing = 0;
    std::unique_ptr<KeyValues, KVDelete> source;
    Dictionary resources;
    std::map<std::string, std::string> returned;
    std::map<std::string, std::unique_ptr<Border>> borders;
    std::map<std::pair<std::string, bool>, vgui::HFont> fonts;
    std::map<vgui::HFont, std::string> fontNames;
    std::map<std::pair<std::string, bool>, int> fontHeights;
    std::set<std::string> missingFonts;
    void ImportSource()
    {
        resources.Import(source.get(),"",file.c_str());
        // Source BaseSettings override inherited palette entries with the same
        // name. Publish those bindings as native root aliases so alias chains
        // retain this precedence without teaching Core about Source schemes.
        if(auto *settings=source->FindKey("BaseSettings"))
            for(auto *entry=settings->GetFirstSubKey();entry;entry=entry->GetNextKey())
                if(!entry->GetFirstSubKey() && settings->FindKey(entry->GetName())==entry)
                    resources.Put(entry->GetName(),UIWide(entry->GetString()).c_str(),file.c_str());
    }
    int Height()
    {
        int w = 0, h = 0;
        if (sizing && UI().Read(sizing).id)
            panelProvider.GetSize(sizing, w, h);
        else
            surfaceProvider.GetScreenSize(w, h);
        return (std::max)(1, h);
    }
    int Scale(int n, bool inverse = false)
    {
        int result = 0;
        Need(UI().resources->Scale(n, Height(), inverse, &result), "Scale native UI value");
        return result;
    }
    const char *GetResourceString(const char *key) override
    {
        if (!key)
            return "";
        auto id = resources.Find((std::string("BaseSettings/") + key).c_str());
        if (id == UINT32_MAX)
            id = resources.Find(key);
        auto &out = returned[key];
        out = id == UINT32_MAX ? "" : UIUTF8(resources.Read(id).c_str());
        return out.c_str();
    }
    vgui::IBorder *GetBorder(const char *key) override
    {
        if (!key)
            return nullptr;
        const auto found = borders.find(key);
        if (found != borders.end())
            return found->second.get();
        auto *group = source->FindKey("Borders");
        auto *data = group ? group->FindKey(key) : nullptr;
        if (!data)
            return nullptr;
        std::set<std::string> aliases;
        while (data && !data->GetFirstSubKey())
        {
            if (!aliases.insert(data->GetName()).second)
                throw std::runtime_error("Cyclic scheme border alias.");
            data = group->FindKey(data->GetString());
        }
        if (!data)
            return nullptr;
        auto border = std::make_unique<Border>();
        border->SetName(key);
        border->ApplySchemeSettings(this, data);
        const auto pointer = border.get();
        borders.emplace(key, std::move(border));
        return pointer;
    }
    vgui::HFont GetFont(const char *name, bool proportional) override
    {
        if (!name || !*name)
            return 0;
        const auto key = std::make_pair(std::string(name), proportional);
        const auto found = fonts.find(key);
        if (found != fonts.end() && fontHeights[key] == Height())
            return found->second;
        auto *group = source->FindKey("Fonts");
        auto *definition = group ? group->FindKey(name) : nullptr;
        if (!definition)
        {
            // 缺失的方案字体必须能追溯到名称，而不是只留下无效句柄。
            // Identify missing scheme fonts by name instead of reporting only an invalid handle.
            if (missingFonts.insert(name).second)
            {
                const std::string message = "Missing scheme font: scheme=" + tag + " font=" + name;
                BlueTier0Binding::Get().WriteText(BlueTier0LogLevel::Warning, "FontMetrics", message.c_str());
            }
            return 0;
        }
        KeyValues *selected = definition;
        if (!definition->FindKey("name"))
        {
            selected = nullptr;
            KeyValues *proportionalVariant = nullptr;
            int64_t bestDistance = INT64_MAX;
            for (auto *variant = definition->GetFirstSubKey(); variant; variant = variant->GetNextKey())
            {
                if (!variant->FindKey("yres"))
                {
                    if (!proportionalVariant)
                        proportionalVariant = variant;
                    if (proportional)
                        continue;
                }
                int low = 0, high = INT_MAX;
                std::istringstream range(variant->GetString("yres", "0 2147483647"));
                range >> low >> high;
                if (high < low)
                    continue;
                const int64_t distance = Height() < low    ? int64_t(low) - Height()
                                         : Height() > high ? int64_t(Height()) - high
                                                           : 0;
                if (distance < bestDistance)
                {
                    selected = variant;
                    bestDistance = distance;
                }
                if (!distance)
                    break;
            }
            // 新版游戏资源单列无 yres 的比例字体；不能缩放已按分辨率放大的字体。
            // Updated game resources provide a separate proportional variant without yres.
            if (proportional)
            {
                if (!proportionalVariant)
                    for (auto *variant = definition->GetFirstSubKey(); variant;
                         variant = variant->GetNextKey())
                        if (!variant->FindKey("yres"))
                        {
                            proportionalVariant = variant;
                            break;
                        }
                if (proportionalVariant)
                    selected = proportionalVariant;
            }
        }
        if (!selected)
            return 0;
        int flags = 0;
        if (selected->GetInt("italic"))
            flags |= vgui::ISurface::FONTFLAG_ITALIC;
        if (selected->GetInt("underline"))
            flags |= vgui::ISurface::FONTFLAG_UNDERLINE;
        if (selected->GetInt("strikeout"))
            flags |= vgui::ISurface::FONTFLAG_STRIKEOUT;
        if (selected->GetInt("symbol"))
            flags |= vgui::ISurface::FONTFLAG_SYMBOL;
        if (selected->GetInt("antialias"))
            flags |= vgui::ISurface::FONTFLAG_ANTIALIAS;
        if (selected->GetInt("dropshadow"))
            flags |= vgui::ISurface::FONTFLAG_DROPSHADOW;
        if (selected->GetInt("outline"))
            flags |= vgui::ISurface::FONTFLAG_OUTLINE;
        const int tall = selected->GetInt("tall", 14);
        if (selected->GetInt("additive"))
            flags |= vgui::ISurface::FONTFLAG_ADDITIVE;
        if (selected->GetInt("custom"))
            flags |= vgui::ISurface::FONTFLAG_CUSTOM;
        // 分辨率变化时更新原句柄，避免旧 Label 继续使用过期度量或无限分配字体。
        // Rebuild the same handle after resolution changes, avoiding stale Label metrics or unbounded font
        // allocation.
        const auto font = found == fonts.end() ? surfaceProvider.CreateFont() : found->second;
        const int pixelTall = proportional && !selected->FindKey("yres") ? Scale(tall) : tall;
        if (!surfaceProvider.SetFontGlyphSet(font, selected->GetString("name", "Tahoma"), pixelTall,
                                             selected->GetInt("weight", 400), selected->GetInt("blur", 0),
                                             selected->GetInt("scanlines", 0), flags, 0, 0))
            return 0;
        char diagnostic[512];
        std::snprintf(diagnostic, sizeof(diagnostic),
                      "scheme=%s font=%s face=%s height=%d screen=%d proportional=%d", tag.c_str(), name,
                      selected->GetString("name", "Tahoma"), pixelTall, Height(), int(proportional));
        BlueTier0Binding::Get().WriteText(BlueTier0LogLevel::Debug, "FontMetrics", diagnostic);
        fonts[key] = font;
        fontHeights[key] = Height();
        fontNames.emplace(font, name);
        return font;
    }
    const char *GetFontName(const vgui::HFont &font) override
    {
        const auto it = fontNames.find(font);
        return it == fontNames.end() ? "" : it->second.c_str();
    }
    Color GetColor(const char *key, Color fallback) override
    {
        const auto value = key ? resources.Color(key, Packed(fallback)) : Packed(fallback);

        return ColorOf(value);
    }
    int GetBorderCount() const override
    {
        return int(borders.size());
    }
    vgui::IBorder *GetBorderAtIndex(int i) override
    {
        if (i < 0 || size_t(i) >= borders.size())
            return nullptr;
        auto it = borders.begin();
        std::advance(it, i);
        return it->second.get();
    }
    int GetFontCount() const override
    {
        return int(fontNames.size());
    }
    vgui::HFont GetFontAtIndex(int i) override
    {
        if (i < 0 || size_t(i) >= fontNames.size())
            return 0;
        auto it = fontNames.begin();
        std::advance(it, i);
        return it->first;
    }
    const KeyValues *GetColorData() const override
    {
        return source ? source->FindKey("Colors") : nullptr;
    }
    vgui::IBorder *GetBorder2(const char *key) override
    {
        return GetBorder(key);
    }
    vgui::VPANEL GetSizingPanel() override
    {
        return sizing;
    }
};
class Image final : public vgui::IImage
{
    std::string file;
    bool filtered;
    int texture = 0, x = 0, y = 0, width = 0, height = 0, rotation = 0, frame = 0;
    Color color{255, 255, 255, 255};
    bool sized = false;
    void Load()
    {
        if (texture)
            return;
        const auto id = surfaceProvider.CreateNewTextureID(false);
        try
        {
            surfaceProvider.DrawSetTextureFile(id, file.c_str(), filtered ? 1 : 0, false);
        }
        catch (...)
        {
            surfaceProvider.DeleteTextureByID(id);
            throw;
        }
        texture = id;
        if (!sized)
            surfaceProvider.DrawGetTextureSize(texture, width, height);
    }

  public:
    Image(const char *name, bool filter) : file(std::string("vgui/") + name), filtered(filter)
    {
    }
    ~Image()
    {
        if (texture && runtime)
            surfaceProvider.DeleteTextureByID(texture);
    }
    void Paint() override
    {
        Load();
        surfaceProvider.DrawSetTexture(texture);
        surfaceProvider.DrawSetTextureFrame(texture, frame, nullptr);
        surfaceProvider.DrawSetColor(color);
        if (!rotation)
        {
            surfaceProvider.DrawTexturedRect(x, y, x + width, y + height);
            return;
        }
        vgui::Vertex_t vertices[4];
        const float pos[4][2]{{float(x), float(y)},
                              {float(x + width), float(y)},
                              {float(x + width), float(y + height)},
                              {float(x), float(y + height)}};
        const float uv[4][2]{{0, 0}, {1, 0}, {1, 1}, {0, 1}};
        const int offset = rotation == vgui::ROTATED_CLOCKWISE_90       ? 3
                           : rotation == vgui::ROTATED_ANTICLOCKWISE_90 ? 1
                                                                        : 2;
        for (int n = 0; n < 4; ++n)
        {
            vertices[n].m_Position.Init(pos[n][0], pos[n][1]);
            vertices[n].m_TexCoord.Init(uv[(n + offset) % 4][0], uv[(n + offset) % 4][1]);
        }
        surfaceProvider.DrawTexturedPolygon(4, vertices, true);
    }
    void SetPos(int a, int b) override
    {
        x = a;
        y = b;
    }
    void GetContentSize(int &w, int &h) override
    {
        Load();
        surfaceProvider.DrawGetTextureSize(texture, w, h);
    }
    void GetSize(int &w, int &h) override
    {
        Load();
        w = width;
        h = height;
    }
    void SetSize(int w, int h) override
    {
        width = (std::max)(0, w);
        height = (std::max)(0, h);
        sized = true;
    }
    void SetColor(Color value) override
    {
        color = value;
    }
    bool Evict() override
    {
        if (!texture)
            return false;
        surfaceProvider.DeleteTextureByID(texture);
        texture = 0;
        return true;
    }
    int GetNumFrames() override
    {
        Load();
        return surfaceProvider.GetTextureNumFrames(texture);
    }
    void SetFrame(int n) override
    {
        Load();
        if (n < 0 || n >= GetNumFrames())
            throw std::runtime_error("UI image frame is out of range.");
        frame = n;
    }
    vgui::HTexture GetID() override
    {
        Load();
        return uint32_t(texture);
    }
    void SetRotation(int value) override
    {
        if (value < 0 || value > 3)
            throw std::runtime_error("Invalid UI image rotation.");
        rotation = value;
    }
};
void MergeScheme(KeyValues *base, KeyValues *overlay)
{
    for (auto *source = overlay->GetFirstSubKey(); source; source = source->GetNextKey())
    {
        if(overlay->FindKey(source->GetName())!=source)continue;
        auto *destination = base->FindKey(source->GetName());
        // 一个字体的变体必须整体替换；逐字段合并会继承旧字体的 yres/字号选择条件。
        // Replace each font definition as a unit; field merging leaks inherited yres/size variants.
        if (!_stricmp(base->GetName(), "Fonts"))
        {
            if (destination)
            {
                base->RemoveSubKey(destination);
                destination->deleteThis();
            }
            base->AddSubKey(source->MakeCopy());
            continue;
        }
        if (!destination)
        {
            base->AddSubKey(source->MakeCopy());
            continue;
        }
        // 空的 Colors {} 仍是分组，不能 Clear 掉基方案再把它改成空字符串。
        // An empty Colors {} is still a group; it must not erase inherited colors as a string.
        if (source->GetFirstSubKey() || source->GetDataType() == KeyValues::TYPE_NONE)
            MergeScheme(destination, source);
        else
        {
            destination->Clear();
            destination->SetString(nullptr, source->GetString());
        }
    }
}
class Schemes final : public vgui::ISchemeManager
{
    std::map<vgui::HScheme, std::unique_ptr<Scheme>> schemes;
    vgui::HScheme next = 1;
    std::map<std::pair<std::string, bool>, std::unique_ptr<Image>> images;
    std::unique_ptr<KeyValues, KVDelete> Source(const char *file, bool inherit)
    {
        auto overlay = LoadKV(file);
        if (!overlay || !inherit || schemes.empty())
            return overlay;
        std::unique_ptr<KeyValues, KVDelete> base(schemes.begin()->second->source->MakeCopy());
        MergeScheme(base.get(), overlay.get());
        return base;
    }

  public:
    Scheme *Find(vgui::HScheme id)
    {
        auto it = schemes.find(id);
        return it == schemes.end() ? nullptr : it->second.get();
    }
    vgui::HScheme LoadSchemeFromFile(const char *file, const char *tag) override
    {
        return LoadSchemeFromFileEx(0, file, tag);
    }
    void ReloadSchemes() override
    {
        for (auto &[id, s] : schemes)
        {
            auto source = Source(s->file.c_str(), id != GetDefaultScheme());
            if (!source)
                continue;
            s->source = std::move(source);
            s->resources.Clear();
            s->ImportSource();
            s->borders.clear();
            s->fonts.clear();
            s->fontNames.clear();
            s->fontHeights.clear();
            s->missingFonts.clear();
            s->returned.clear();
        }
    }
    void ReloadFonts() override
    {
        for (auto &[id, s] : schemes)
        {
            s->fontHeights.clear();
        }
    }
    vgui::HScheme GetDefaultScheme() override
    {
        return schemes.empty() ? 0 : schemes.begin()->first;
    }
    vgui::HScheme GetScheme(const char *tag) override
    {
        if (tag)
            for (auto &[id, s] : schemes)
                if (!_stricmp(s->tag.c_str(), tag))
                    return id;
        return 0;
    }
    vgui::IImage *GetImage(const char *name, bool filtered) override
    {
        if (!name || !*name)
            return nullptr;
        const auto key = std::make_pair(std::string(name), filtered);
        auto found = images.find(key);
        if (found != images.end())
            return found->second.get();
        auto image = std::make_unique<Image>(name, filtered);
        const auto pointer = image.get();
        images.emplace(key, std::move(image));
        return pointer;
    }
    vgui::HTexture GetImageID(const char *name, bool filtered) override
    {
        auto *image = GetImage(name, filtered);
        return image ? image->GetID() : 0;
    }
    vgui::IScheme *GetIScheme(vgui::HScheme id) override
    {
        return Find(id);
    }
    void Shutdown(bool full) override
    {
        schemes.clear();
        if (full)
            images.clear();
    }
    int GetProportionalScaledValue(int n) override
    {
        return GetProportionalScaledValueEx(GetDefaultScheme(), n);
    }
    int GetProportionalNormalizedValue(int n) override
    {
        return GetProportionalNormalizedValueEx(GetDefaultScheme(), n);
    }
    vgui::HScheme LoadSchemeFromFileEx(vgui::VPANEL panel, const char *file, const char *tag) override
    {
        if (!file || !tag)
            return 0;
        for (auto &[id, s] : schemes)
            if (!_stricmp(s->file.c_str(), file) && !_stricmp(s->tag.c_str(), tag) && s->sizing == panel)
                return id;
        auto source = Source(file, true);
        if (!source)
            return 0;
        auto s = std::make_unique<Scheme>();
        s->file = file;
        s->tag = tag;
        s->sizing = panel;
        s->source = std::move(source);
        s->ImportSource();
        if (auto *files = s->source->FindKey("CustomFontFiles"))
            for (auto *font = files->GetFirstSubKey(); font; font = font->GetNextKey())
                if (!surfaceProvider.AddCustomFontFile(nullptr, font->GetString()))
                    BlueTier0Binding::Get().WriteText(BlueTier0LogLevel::Warning, "VGUI font",
                                                      font->GetString());
        if (next == UINT32_MAX)
            return 0;
        const auto id = next++;
        schemes.emplace(id, std::move(s));
        return id;
    }
    int GetProportionalScaledValueEx(vgui::HScheme id, int n) override
    {
        if (auto *s = Find(id))
            return s->Scale(n);
        int w = 0, h = 0, result = 0;
        surfaceProvider.GetScreenSize(w, h);
        Need(UI().resources->Scale(n, (std::max)(1, h), 0, &result), "Scale UI value");
        return result;
    }
    int GetProportionalNormalizedValueEx(vgui::HScheme id, int n) override
    {
        if (auto *s = Find(id))
            return s->Scale(n, true);
        int w = 0, h = 0, result = 0;
        surfaceProvider.GetScreenSize(w, h);
        Need(UI().resources->Scale(n, (std::max)(1, h), 1, &result), "Normalize UI value");
        return result;
    }
    bool DeleteImage(const char *name) override
    {
        if (!name)
            return false;
        bool removed = false;
        for (auto it = images.begin(); it != images.end();)
            if (!_stricmp(it->first.first.c_str(), name))
            {
                it = images.erase(it);
                removed = true;
            }
            else
                ++it;
        return removed;
    }
    void UpdateBorders() override
    {
        for (auto &[id, s] : schemes)
            s->borders.clear();
    }
} schemes;
static_assert(!std::is_abstract_v<Localize> && !std::is_abstract_v<Scheme> && !std::is_abstract_v<Schemes>);
} // namespace UIResources
