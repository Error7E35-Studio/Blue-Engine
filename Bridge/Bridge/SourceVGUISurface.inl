// Copyright (c) 2026 Error7E35 Studio (Blue Engine contributions).
// See the repository LICENSE.txt for Blue Engine licensing terms.

#include "BlueEngineVersion.h"

using namespace vgui;
class Surface final : public IMatSystemSurface
{
    struct Texture
    {
        uint32_t native = 0;
        int width = 0, height = 0;
        std::string file;
        std::vector<uint8_t> pixels;
        int linear = 1;
        bool borrowed=false;
    };
    struct FontInfo
    {
        uint32_t native = 0;
        int flags = 0, tall = 0;
        std::string name;
        std::map<int, BlueUIFontMetrics> metrics;
    };
    std::map<int, Texture> textures;
    std::map<HFont, FontInfo> fonts;
    std::vector<BlueUIRect> clips;
    std::vector<VPANEL> currentPanels;
    std::vector<VPANEL> popups;
    std::map<VPANEL, std::wstring> titleShadows;
    std::set<std::string> fontFiles;
    int nextTexture = 1, selectedTexture = 0, textX = 0, textY = 0;
    HFont nextFont = 1, selectedFont = 0;
    VPANEL embedded = 0, restrictPanel = 0;
    uint32_t color = 0xffffffffu, textColor = 0xffffffffu;
    float alpha = 1;
    std::map<std::string,int> hudMaterials;
    Vertex_t glyphVertices[2];
    std::map<uint32_t,int> glyphTextures;
    PlaySoundFunc_t sound = nullptr;
    bool painting = false;
    // Each active traversal owns a snapshot. Reuse storage only after its
    // callbacks return; recursive/reentrant traversal must keep outer snapshots.
    std::deque<std::vector<VPANEL>> solveChildren;
    size_t solveChildrenUsed = 0;
    bool cursorLocked = false, alwaysVisible = false, cursorVisible = true, extendedKeys = true;
    HCursor desiredCursor = dc_arrow;
    uint32_t CursorShape(HCursor cursor)
    {
        switch (cursor)
        {
        case dc_none:
            return 0;
        case dc_arrow:
            return 1;
        case dc_ibeam:
            return 2;
        case dc_hourglass:
            return 3;
        case dc_waitarrow:
            return 13;
        case dc_crosshair:
            return 4;
        case dc_hand:
            return 5;
        case dc_sizens:
            return 6;
        case dc_sizewe:
            return 7;
        case dc_sizenwse:
            return 8;
        case dc_sizenesw:
            return 9;
        case dc_up:
            return 10;
        case dc_sizeall:
            return 11;
        case dc_no:
            return 12;
        default:
            Unsupported("Custom VGUI cursor resource is not loaded.");
        }
    }
    void ApplyCursor()
    {
        if (cursorLocked || desiredCursor == dc_blank)
            return;
        const auto shape = CursorShape(desiredCursor);
        Need(UI().platform->CursorShape(shape, alwaysVisible ? 1u : 0u), "Apply native cursor");
        cursorVisible = shape != 0 || alwaysVisible;
        Need(UI().input->Set(UI().inputState, BlueUIInputField::Cursor, shape), "Store native cursor shape");
    }
    static std::wstring FormatText(const char *fmt, va_list args)
    {
        if (!fmt)
            return {};
        va_list copy;
        va_copy(copy, args);
        const int count = _vscprintf(fmt, copy);
        va_end(copy);
        if (count < 0 || count > 1048576)
            throw std::runtime_error("Invalid formatted UI text size.");
        std::vector<char> bytes(size_t(count) + 1);
        va_copy(copy, args);
        vsnprintf_s(bytes.data(), bytes.size(), _TRUNCATE, fmt, copy);
        va_end(copy);
        return UIWide(bytes.data());
    }
    static uint32_t RGBA(int r, int g, int b, int a)
    {
        return uint32_t((std::clamp)(r, 0, 255)) | uint32_t((std::clamp)(g, 0, 255)) << 8 |
               uint32_t((std::clamp)(b, 0, 255)) << 16 | uint32_t((std::clamp)(a, 0, 255)) << 24;
    }
    uint32_t TextureHandle(int id)
    {
        if (!id)
            return 0;
        auto it = textures.find(id);
        if (it == textures.end() || !it->second.native)
            throw std::runtime_error("VGUI texture has no pixels.");
        return it->second.native;
    }
    FontInfo &Font(HFont id)
    {
        auto it = fonts.find(id);
        if (it == fonts.end() || !it->second.native)
            throw std::runtime_error("VGUI font has no glyph set: handle=" + std::to_string(id) +
                                     ", registered=" + std::to_string(it != fonts.end()) +
                                     ", selected=" + std::to_string(selectedFont));
        return it->second;
    }
    BlueUIFontMetrics Metrics(HFont id, int ch)
    {
        BlueUIFontMetrics m{};
        // SDK 控件构造期间允许尚未选择字体；无字体的测量值是零。
        // SDK controls may measure before selecting a font; an unset font has zero metrics.
        if (!id)
            return m;
        auto& font=Font(id);
        const auto cached=font.metrics.find(ch);
        if(cached!=font.metrics.end())return cached->second;
        Need(UI().surface->Measure(UI().painter, font.native, uint32_t(ch), &m), "Measure native glyph");
        font.metrics.emplace(ch,m);
        return m;
    }
    void Quad(float l, float t, float r, float b, float u0, float v0, float u1, float v1, uint32_t texture)
    {
        const BlueUIVertex v[4]{
            {l, t, u0, v0, color}, {r, t, u1, v0, color}, {r, b, u1, v1, color}, {l, b, u0, v1, color}};
        Need(UI().surface->Polygon(UI().painter, texture, v, 4, 0), "Draw native UI quad");
    }
    void Upload(int id, const uint8_t *pixels, int w, int h, int linear)
    {
        auto it = textures.find(id);
        if (it == textures.end() || !pixels || w <= 0 || h <= 0 || w > 4096 || h > 4096)
            throw std::runtime_error("Invalid VGUI texture upload.");
        std::vector<uint8_t> copy(pixels, pixels + size_t(w) * h * 4);
        Need(UI().canvas->Texture(UI().canvasId, &it->second.native, w, h, copy.data(), linear ? 1u : 0u),
             "Upload native UI texture");
        it->second.width = w;
        it->second.height = h;
        it->second.pixels = std::move(copy);
        it->second.linear = linear;
    }
    // SDK 枚举仅在桥接映射；像素转换由不含 Source 类型的原生位图服务执行。
    // Map SDK formats here; native bitmap services perform the pixel conversion.
    std::vector<uint8_t> DecodePixels(const uint8_t *pixels, int w, int h, ImageFormat format)
    {
        if (!pixels || w <= 0 || h <= 0 || w > 4096 || h > 4096)
            throw std::runtime_error("Invalid VGUI pixel buffer.");
        BlueUIBitmapFormat nativeFormat;
        switch (format)
        {
        case IMAGE_FORMAT_RGBA8888:
            nativeFormat = BlueUIBitmapFormat::RGBA8;
            break;
        case IMAGE_FORMAT_BGRA8888:
            nativeFormat = BlueUIBitmapFormat::BGRA8;
            break;
        default:
            Unsupported("VGUI pixel format conversion");
        }
        const uint32_t count = uint32_t(w) * uint32_t(h) * 4;
        uint32_t required = 0;
        Need(UI().bitmap->Decode(nativeFormat, uint32_t(w), uint32_t(h), pixels, count,
                                 nullptr, 0, &required), "Measure converted VGUI pixels");
        std::vector<uint8_t> converted(required);
        Need(UI().bitmap->Decode(nativeFormat, uint32_t(w), uint32_t(h), pixels, count,
                                 converted.data(), required, &required), "Convert VGUI pixels");
        return converted;
    }
    void UploadPixels(int id, const uint8_t *pixels, int w, int h, ImageFormat format, int linear)
    {
        auto converted = DecodePixels(pixels, w, h, format);
        Upload(id, converted.data(), w, h, linear);
    }
    void Paint(VPANEL panel, bool includePopups)
    {
        if (painting)
            throw std::runtime_error("Nested top-level VGUI PaintTraverse is invalid.");
        int w, h;
        GetScreenSize(w, h);
        Need(UI().core->Viewport(UI().tree, w, h), "Resize native UI viewport");
        Need(UI().canvas->Begin(UI().canvasId), "Begin UI frame");
        painting = true;
        try
        {
            panelProvider.PaintTraverse(panel, true, true);
            if (includePopups)
            {
                auto copy = popups;
                for (auto popup : copy)
                    if (popup != panel && UI().Read(popup).id)
                        panelProvider.PaintTraverse(popup, true, true);
            }
            if (!currentPanels.empty())
                throw std::runtime_error("Unbalanced VGUI PushMakeCurrent/PopMakeCurrent.");
            // 载入提示由原版 GameUI 绘制，避免宿主叠加第二份文字。
            // Let the original GameUI draw its loading indicator without a duplicate host overlay.
            Need(UI().canvas->Commit(UI().canvasId), "Commit UI frame");
            painting = false;
        }
        catch (...)
        {
            while (!currentPanels.empty())
            {
                UI().surface->Pop(UI().painter);
                currentPanels.pop_back();
            }
            clips.clear();
            UI().canvas->Abort(UI().canvasId);
            painting = false;
            throw;
        }
    }

  public:
    bool HUDMesh(const BlueSourceHUDMeshPacket &packet)
    {
        if(!painting||currentPanels.empty())return false;
        uint32_t textureHandle=0;
        // This procedural Source material is flat additive white, not a VTF
        // named after the material. Native texture zero is the white primitive.
        if(_stricmp(packet.material,"vgui/white_additive")){
            auto found=hudMaterials.find(packet.material);
            if(found==hudMaterials.end()){
                const int texture=CreateNewTextureID(false);
                DrawSetTextureFile(texture,packet.material,1,false);
                found=hudMaterials.emplace(packet.material,texture).first;
            }
            textureHandle=textures.at(found->second).native;
        }
        BlueUIVertex vertices[4]{};
        for(int i=0;i<4;++i){const auto &input=packet.vertices[i];
            for(float v:input.position)if(!std::isfinite(v))return false;
            for(float v:input.uv)if(!std::isfinite(v))return false;
            vertices[i]={input.position[0],input.position[1],input.uv[0],input.uv[1],RGBA(input.color[0],input.color[1],input.color[2],input.color[3])};
        }
        Need(UI().surface->Polygon(UI().painter,textureHandle,vertices,4,packet.additive),"Draw native HUD material quad");
        return true;
    }
    void Reset()
    {
        if (runtime)
        {
            UI().canvas->Abort(UI().canvasId);
            // 清空已提交帧，关闭后不继续显示上一帧 UI。
            // Clear the committed frame so shutdown cannot leave stale UI visible.
            Need(UI().canvas->Begin(UI().canvasId), "Begin empty shutdown frame");
            Need(UI().canvas->Commit(UI().canvasId), "Clear shutdown frame");
            for (auto &[id, t] : textures)
                if (t.native&&!t.borrowed)
                    UI().canvas->RemoveTexture(UI().canvasId, t.native);
            if (UI().painter)
            {
                Need(UI().surface->Destroy(UI().painter), "Release native surface fonts and state");
                UI().painter = nullptr;
            }
        }
        textures.clear();
        hudMaterials.clear();
        glyphTextures.clear();
        fonts.clear();
        fontFiles.clear();
        titleShadows.clear();
        clips.clear();
        currentPanels.clear();
        popups.clear();
        nextTexture = 1;
        nextFont = 1;
        selectedTexture = 0;
        selectedFont = 0;
        embedded = 0;
        restrictPanel = 0;
        alpha = 1;
        painting = false;
        sound = nullptr;
        textX = 0;
        textY = 0;
        cursorLocked = false;
        alwaysVisible = false;
        cursorVisible = true;
        desiredCursor = dc_arrow;
    }
    bool Connect(CreateInterfaceFn) override
    {
        return runtime != nullptr;
    }
    void Disconnect() override {}
    void *QueryInterface(const char *name) override
    {
        if (!name)
            return nullptr;
        if (!strcmp(name, VGUI_SURFACE_INTERFACE_VERSION))
            return static_cast<ISurface *>(this);
        if (!strcmp(name, MAT_SYSTEM_SURFACE_INTERFACE_VERSION))
            return static_cast<IMatSystemSurface *>(this);
        return nullptr;
    }
    InitReturnVal_t Init() override
    {
        if (!runtime)
            return INIT_FAILED;
        if (!UI().painter &&
            UI().surface->Create(UI().canvas, UI().canvasId, &UI().painter) != BlueUIResult::Ok)
            return INIT_FAILED;
        return INIT_OK;
    }

    void Shutdown() override
    {
        Reset();
    }

    void RunFrame() override
    {
        // 字形按需栅格化，帧提交由 PaintTraverse 完成。
        // Glyphs are rasterized on demand; PaintTraverse commits frames.
    }

    VPANEL GetEmbeddedPanel() override
    {
        return embedded;
    }

    void SetEmbeddedPanel(VPANEL pPanel) override
    {
        embedded = pPanel;
    }

    void PushMakeCurrent(VPANEL panel, bool useInsets) override
    {
        auto state = UI().Read(panel);
        int x = 0, y = 0;
        BlueUIRect clip{};
        uint32_t visible = 0;
        Need(UI().core->Geometry(UI().tree, uint32_t(panel), &x, &y, &clip, &visible),
             "Resolve native panel transform");
        if (useInsets)
        {
            x += state.insets.left;
            y += state.insets.top;
            clip.left = (std::max)(clip.left, x);
            clip.top = (std::max)(clip.top, y);
            clip.right = (std::min)(clip.right, x + state.width - state.insets.left - state.insets.right);
            clip.bottom = (std::min)(clip.bottom, y + state.height - state.insets.top - state.insets.bottom);
        }
        Need(UI().surface->Push(UI().painter, x, y, clip), "Push native draw state");
        clips.push_back(clip);
        currentPanels.push_back(panel);
    }

    void PopMakeCurrent(VPANEL panel) override
    {
        if (currentPanels.empty() || currentPanels.back() != panel)
            throw std::runtime_error("VGUI panel context mismatch.");
        Need(UI().surface->Pop(UI().painter), "Pop native draw state");
        currentPanels.pop_back();
        clips.pop_back();
    }

    void DrawSetColor(int r, int g, int b, int a) override
    {
        color = RGBA(r, g, b, a);
    }

    void DrawSetColor(Color col) override
    {
        DrawSetColor(col.r(), col.g(), col.b(), col.a());
    }

    void DrawFilledRect(int x0, int y0, int x1, int y1) override
    {

        Quad(float(x0), float(y0), float(x1), float(y1), 0, 0, 1, 1, 0);
    }

    void DrawFilledRectArray(IntRect *pRects, int numRects) override
    {
        if (numRects < 0 || (!pRects && numRects))
            throw std::runtime_error("Invalid rect array.");
        for (int i = 0; i < numRects; ++i)
        {
            auto &q = pRects[i];
            DrawFilledRect(q.x0, q.y0, q.x1, q.y1);
        }
    }

    void DrawOutlinedRect(int x0, int y0, int x1, int y1) override
    {
        DrawFilledRect(x0, y0, x1, y0 + 1);
        DrawFilledRect(x0, y1 - 1, x1, y1);
        DrawFilledRect(x0, y0 + 1, x0 + 1, y1 - 1);
        DrawFilledRect(x1 - 1, y0 + 1, x1, y1 - 1);
    }

    void DrawLine(int x0, int y0, int x1, int y1) override
    {
        BlueUIVertex a{float(x0), float(y0), 0, 0, color}, b{float(x1), float(y1), 1, 1, color};
        Need(UI().surface->Line(UI().painter, 0, &a, &b), "Draw UI line");
    }

    void DrawPolyLine(int *px, int *py, int numPoints) override
    {
        if (numPoints < 0 || (!px && numPoints) || (!py && numPoints))
            throw std::runtime_error("Invalid line array.");
        for (int i = 1; i < numPoints; ++i)
            DrawLine(px[i - 1], py[i - 1], px[i], py[i]);
    }

    void DrawSetTextFont(HFont font) override
    {
        selectedFont = font;
    }

    void DrawSetTextColor(int r, int g, int b, int a) override
    {
        textColor = RGBA(r, g, b, a);
    }

    void DrawSetTextColor(Color col) override
    {
        DrawSetTextColor(col.r(), col.g(), col.b(), col.a());
    }

    void DrawSetTextPos(int x, int y) override
    {
        textX = x;
        textY = y;
    }

    void DrawGetTextPos(int &x, int &y) override
    {
        x = textX;
        y = textY;
    }

    void DrawPrintText(const wchar_t *text, int textLen, FontDrawType_t drawType) override
    {
        if (textLen < 0 || (!text && textLen))
            throw std::runtime_error("Invalid VGUI text.");
        // INVALID_FONT 是 SDK 用于缺失图标/可选字体的合法哨兵；不提交无字形的绘制。
        // INVALID_FONT is the SDK sentinel for missing icons/optional fonts; submit no glyphs for it.
        if (!textLen || selectedFont == vgui::INVALID_FONT)
            return;
        auto &font = Font(selectedFont);
        float x = float(textX), y = float(textY);
        const bool additive = drawType == FONT_DRAW_ADDITIVE ||
                              (drawType == FONT_DRAW_DEFAULT && (font.flags & FONTFLAG_ADDITIVE));
        Need(UI().surface->Text(UI().painter, font.native, text, uint32_t(textLen), &x, &y, textColor,
                                additive),
             "Draw native glyphs");
        textX = int(std::lround(x));
        textY = int(std::lround(y));
    }

    void DrawUnicodeChar(wchar_t wch, FontDrawType_t drawType) override
    {
        DrawPrintText(&wch, 1, drawType);
    }

    void DrawFlushText() override
    {
        // 绘图指令已经顺序写入原生队列。
        // Draw commands have already been appended in order.
    }

    IHTML *CreateHTMLWindow(vgui::IHTMLEvents *events, VPANEL context) override
    {
        Unsupported("CreateHTMLWindow");
    }

    void PaintHTMLWindow(vgui::IHTML *htmlwin) override
    {
        Unsupported("PaintHTMLWindow");
    }

    void DeleteHTMLWindow(IHTML *htmlwin) override
    {
        Unsupported("DeleteHTMLWindow");
    }

    int DrawGetTextureId(char const *filename) override
    {
        if (!filename)
            return -1;
        for (auto &[id, t] : textures)
            if (t.file == filename)
                return id;
        return -1;
    }

    bool DrawGetTextureFile(int id, char *filename, int maxlen) override
    {
        auto it = textures.find(id);
        if (it == textures.end() || !filename || maxlen <= 0)
            return false;
        strncpy_s(filename, maxlen, it->second.file.c_str(), _TRUNCATE);
        return !it->second.file.empty();
    }

    void DrawSetTextureFile(int id, const char *filename, int hardwareFilter, bool forceReload) override
    {
        auto found = textures.find(id);
        if (found == textures.end() || !filename || !*filename)
            throw std::runtime_error("Invalid VGUI texture file request.");
        if (!forceReload && found->second.file == filename && found->second.native)
            return;
        const auto *content = BlueBridge_GetConfiguredServerContent();
        if (!content)
            throw std::runtime_error("VGUI texture has no mounted content.");
        BlueSource::SourceAssetLoader loader(*content);
        BlueSource::LoadedMaterial material;
        std::string error;
        std::shared_ptr<const BlueSource::TextureAsset> texture;
        if (loader.LoadMaterial(filename, material, error))
            texture = material.baseTexture;
        if (!texture && std::string(filename).ends_with(".vtf"))
            loader.LoadTexture(filename, texture, error);
        if (!texture || texture->frames.empty() || texture->frames[0].mips.empty())
        {
            // 与 Source 的错误材质语义一致：缺失图像可见地使用错误棋盘，不假装读取成功。
            // Match Source error-material semantics: missing images visibly use an error checker, never a
            // fabricated asset.
            const std::string message =
                std::string(filename) + ": " + error + "; displaying the error checker.";
            BlueTier0Binding::Get().WriteText(BlueTier0LogLevel::Warning, "VGUI texture", message.c_str());
            uint8_t pixels[8 * 8 * 4]{};
            for (int y = 0; y < 8; ++y)
                for (int x = 0; x < 8; ++x)
                {
                    auto *p = pixels + (y * 8 + x) * 4;
                    const bool magenta = ((x / 4) ^ (y / 4)) != 0;
                    p[0] = p[2] = magenta ? 255 : 0;
                    p[3] = 255;
                }
            Upload(id, pixels, 8, 8, hardwareFilter);
            found->second.file = filename;
            return;
        }
        const auto frame = uint32_t((std::max)(0, material.material.baseTextureFrame));
        if (frame >= texture->frames.size() || texture->frames[frame].mips.empty())
            throw std::runtime_error("Invalid UI texture frame.");
        const auto &mip = texture->frames[frame].mips[0];
        BlueUIBitmapFormat format;
        switch (texture->format)
        {
        case BlueSource::TextureFormat::RGBA8:
            format = BlueUIBitmapFormat::RGBA8;
            break;
        case BlueSource::TextureFormat::BC1:
            format = BlueUIBitmapFormat::Block1;
            break;
        case BlueSource::TextureFormat::BC2:
            format = BlueUIBitmapFormat::Block2;
            break;
        case BlueSource::TextureFormat::BC3:
            format = BlueUIBitmapFormat::Block3;
            break;
        default:
            throw std::runtime_error("Unsupported VGUI texture format.");
        }
        uint32_t count = 0;
        Need(UI().bitmap->Decode(format, mip.width, mip.height, mip.pixels.data(),
                                 uint32_t(mip.pixels.size()), nullptr, 0, &count),
             "Measure decoded UI texture");
        std::vector<uint8_t> pixels(count);
        Need(UI().bitmap->Decode(format, mip.width, mip.height, mip.pixels.data(),
                                 uint32_t(mip.pixels.size()), pixels.data(), count, &count),
             "Decode native UI texture");
        Upload(id, pixels.data(), int(mip.width), int(mip.height), hardwareFilter);
        found->second.file = filename;
    }

    void DrawSetTextureRGBA(int id, const unsigned char *rgba, int wide, int tall, int hardwareFilter,
                            bool forceReload) override
    {
        Upload(id, rgba, wide, tall, hardwareFilter);
    }

    void DrawSetTexture(int id) override
    {
        // Source 的无纹理哨兵可为 0 或 -1，统一映射为原生白色图元。
        // Source uses 0/-1 for untextured drawing; map both to the native white texture.
        if (id == 0 || id == -1)
        {
            selectedTexture = 0;
            return;
        }
        if (!textures.contains(id))
            throw std::runtime_error("Unknown VGUI texture ID=" + std::to_string(id));
        selectedTexture = id;
    }

    void DrawGetTextureSize(int id, int &wide, int &tall) override
    {
        auto it = textures.find(id);
        wide = it == textures.end() ? 0 : it->second.width;
        tall = it == textures.end() ? 0 : it->second.height;
    }

    void DrawTexturedRect(int x0, int y0, int x1, int y1) override
    {
        Quad(float(x0), float(y0), float(x1), float(y1), 0, 0, 1, 1, TextureHandle(selectedTexture));
    }

    bool IsTextureIDValid(int id) override
    {
        return textures.contains(id);
    }

    bool DeleteTextureByID(int id) override
    {
        auto it = textures.find(id);
        if (it == textures.end())
            return false;
        if (it->second.native&&!it->second.borrowed)
            Need(UI().canvas->RemoveTexture(UI().canvasId, it->second.native), "Remove UI texture");
        textures.erase(it);
        if (selectedTexture == id)
            selectedTexture = 0;
        return true;
    }

    int CreateNewTextureID(bool procedural) override
    {
        if (nextTexture == INT32_MAX)
            throw std::runtime_error("VGUI texture handle limit.");
        const int id = nextTexture++;
        textures.emplace(id, Texture{});
        return id;
    }

    void GetScreenSize(int &wide, int &tall) override
    {
        uint32_t w = 0, h = 0;
        Need(UI().canvas->Viewport(&w, &h), "Read Engine UI viewport");
        wide = int(w);
        tall = int(h);
    }

    void SetAsTopMost(VPANEL panel, bool state) override
    {
        panelProvider.SetTopmostPopup(panel, state);
    }

    void BringToFront(VPANEL panel) override
    {
        panelProvider.MoveToFront(panel);
        MovePopupToFront(panel);
    }

    void SetForegroundWindow(VPANEL panel) override
    {
        BringToFront(panel);
        const auto &input =
            BlueWorldServiceBinding::Acquire<BluePlatformInputAPI>("BlueEngine_GetPlatformInputAPI", 1);
        // Windows 可以按焦点规则拒绝抢占；面板仍然在游戏内置顶。
        // Windows may reject foreground activation; the in-game panel still moves to the front.
        UI().platform->Activate(input.HostWindow());
    }

    void SetPanelVisible(VPANEL panel, bool state) override
    {
        panelProvider.SetVisible(panel, state);
    }

    void SetMinimized(VPANEL panel, bool state) override
    {
        UI().Flag(panel, BlueUIMinimized, state);
        Invalidate(panel);
    }

    bool IsMinimized(VPANEL panel) override
    {
        return (UI().Read(panel).flags & BlueUIMinimized) != 0;
    }

    void FlashWindow(VPANEL panel, bool state) override
    {
        Need(UI().popups->Options(UI().tree, uint32_t(panel), BlueUIPopupFlash, state ? BlueUIPopupFlash : 0),
             "Set native popup attention");
        const auto &input =
            BlueWorldServiceBinding::Acquire<BluePlatformInputAPI>("BlueEngine_GetPlatformInputAPI", 1);
        Need(UI().platform->Attention(input.HostWindow(), state ? 1u : 0u),
             "Request native taskbar attention");
    }

    void SetTitle(VPANEL panel, const wchar_t *title) override
    {
        Need(UI().popups->SetTitle(UI().tree, uint32_t(panel), title ? title : L""),
             "Set native popup title");
    }

    void SetAsToolBar(VPANEL panel, bool state) override
    {
        Need(UI().popups->Options(UI().tree, uint32_t(panel), BlueUIPopupToolbar,
                                  state ? BlueUIPopupToolbar : 0),
             "Set native popup toolbar");
    }

    void CreatePopup(VPANEL panel, bool minimised, bool showTaskbarIcon, bool disabled, bool mouseInput,
                     bool kbInput) override
    {
        // vguimatsurface 弹出面板属于游戏视口，不额外创建桌面 HWND。
        // vguimatsurface popups belong to the game viewport; they do not create desktop HWNDs.
        panelProvider.SetPopup(panel, true);
        Need(UI().popups->Options(UI().tree, uint32_t(panel), BlueUIPopupTaskbar,
                                  showTaskbarIcon ? BlueUIPopupTaskbar : 0),
             "Register native popup taskbar eligibility");
        SetMinimized(panel, minimised);
        panelProvider.SetEnabled(panel, !disabled);
        panelProvider.SetMouseInputEnabled(panel, mouseInput);
        panelProvider.SetKeyBoardInputEnabled(panel, kbInput);
        AddPanel(panel);
    }

    void SwapBuffers(VPANEL panel) override
    {
        // UI 只提交真实绘图队列；主窗口交换由 Engine 的统一 EndFrame 执行。
        // Commit actual UI draw commands; Engine alone owns backbuffer presentation.
        // 外层 Paint 已在收集图元时，使用它的 Commit，避免嵌套打开同一画布。
        // An active paint already commits the canvas; do not nest its recording scope.
        if (painting)
            return;
        const auto target = panel ? panel : embedded;
        if (!target || !UI().Read(target).id)
            throw std::runtime_error("SwapBuffers has no valid VGUI root.");
        Paint(target, true);
    }

    void Invalidate(VPANEL panel) override
    {
        // Panel::Repaint 已经调用到这里，不能反向调用同一个 SDK 方法。
        // Panel::Repaint already calls this method; calling it back would recurse indefinitely.
        if (UI().Read(panel).id)
            UI().Flag(panel, BlueUIRepaint, true);
    }

    void SetCursor(HCursor cursor) override
    {
        if (cursor == dc_alwaysvisible_push)
        {
            alwaysVisible = true;
            ApplyCursor();
            return;
        }
        if (cursor == dc_alwaysvisible_pop)
        {
            alwaysVisible = false;
            ApplyCursor();
            return;
        }
        desiredCursor = cursor;
        ApplyCursor();
    }

    void SetCursorAlwaysVisible(bool visible) override
    {
        alwaysVisible = visible;
        ApplyCursor();
    }

    bool IsCursorVisible() override
    {
        return cursorVisible;
    }

    void ApplyChanges() override
    {
        ApplyCursor();
    }

    bool IsWithin(int x, int y) override
    {
        int w, h;
        GetScreenSize(w, h);
        return x >= 0 && y >= 0 && x < w && y < h;
    }

    bool HasFocus() override
    {
        auto* engine=BlueBridge_GetEngineClient();
        return engine && engine->IsActiveApp();
    }

    bool SupportsFeature(SurfaceFeature_e feature) override
    {
        return feature == ANTIALIASED_FONTS || feature == DROPSHADOW_FONTS || feature == OUTLINE_FONTS;
    }

    void RestrictPaintToSinglePanel(VPANEL panel) override
    {
        restrictPanel = panel;
    }

    void SetModalPanel(VPANEL panel) override
    {
        Need(UI().input->Set(UI().inputState, BlueUIInputField::Modal, uint32_t(panel)),
             "Set native modal panel");
    }

    VPANEL GetModalPanel() override
    {
        BlueUIInputState state{};
        Need(UI().input->Read(UI().inputState, &state), "Read native modal panel");
        return state.modal;
    }

    void UnlockCursor() override
    {
        cursorLocked = false;
        ApplyCursor();
    }

    void LockCursor() override
    {
        cursorLocked = true;
    }

    void SetTranslateExtendedKeys(bool state) override
    {
        extendedKeys = state;
    }

    VPANEL GetTopmostPopup() override
    {
        for (int i = GetPopupCount() - 1; i >= 0; --i)
            if (panelProvider.IsFullyVisible(popups[i]))
                return popups[i];
        return 0;
    }

    void SetTopLevelFocus(VPANEL panel) override
    {
        if (!panel || !UI().Read(panel).id)
            return;
        MovePopupToFront(panel);
        panelProvider.RequestFocus(panel, 0);
    }

    HFont CreateFont() override
    {
        if (nextFont == UINT32_MAX)
            throw std::runtime_error("VGUI font handle limit.");
        auto id = nextFont++;
        fonts.emplace(id, FontInfo{});
        return id;
    }

    bool SetFontGlyphSet(HFont font, const char *windowsFontName, int tall, int weight, int blur,
                         int scanlines, int flags, int nRangeMin, int nRangeMax) override
    {
        auto it = fonts.find(font);
        if (it == fonts.end() || !windowsFontName || blur < 0 || blur > 16 || scanlines < 0 || scanlines > 32)
            return false;
        int n = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, windowsFontName, -1, nullptr, 0);
        if (!n)
            return false;
        std::wstring name(n, L'\0');
        MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, windowsFontName, -1, name.data(), n);
        auto id = it->second.native;
        // 不把 SDK 枚举直接传给原生模块。
        // Never pass SDK enum values directly to the native module.
        const int supported = FONTFLAG_ITALIC | FONTFLAG_UNDERLINE | FONTFLAG_STRIKEOUT | FONTFLAG_SYMBOL |
                              FONTFLAG_ANTIALIAS | FONTFLAG_DROPSHADOW | FONTFLAG_OUTLINE |
                              FONTFLAG_ADDITIVE | FONTFLAG_CUSTOM | FONTFLAG_GAUSSIANBLUR;
        if (flags & ~supported)
            return false;
        uint32_t nativeStyle = 0;
        if (flags & FONTFLAG_ITALIC)
            nativeStyle |= BlueUIFontItalic;
        if (flags & FONTFLAG_UNDERLINE)
            nativeStyle |= BlueUIFontUnderline;
        if (flags & FONTFLAG_STRIKEOUT)
            nativeStyle |= BlueUIFontStrikeout;
        if (flags & FONTFLAG_SYMBOL)
            nativeStyle |= BlueUIFontSymbol;
        if (flags & FONTFLAG_ANTIALIAS)
            nativeStyle |= BlueUIFontAntialias;
        if (flags & FONTFLAG_DROPSHADOW)
            nativeStyle |= BlueUIFontShadow;
        if (flags & FONTFLAG_OUTLINE)
            nativeStyle |= BlueUIFontOutline;
        auto result = UI().surface->Font(UI().painter, &id, name.c_str(), tall, (std::clamp)(weight, 0, 1000), nativeStyle);
        if (result != BlueUIResult::Ok)
            return false;
        if (UI().extras->FontEffects(UI().painter, id, blur, scanlines) != BlueUIResult::Ok)
            return false;
        it->second = {id, flags, tall, windowsFontName};
        return true;
    }

    bool AddCustomFontFile(const char *fontName, const char *fontFileName) override
    {
        if (!fontFileName || !*fontFileName)
            return false;
        if (fontFiles.contains(fontFileName))
            return true;
        CUtlBuffer bytes;
        if (!BlueBridge_GetFileSystem()->ReadFile(fontFileName, nullptr, bytes) || bytes.TellPut() <= 0)
            return false;
        uint32_t faces = 0;
        if (UI().extras->FontFile(UI().painter, static_cast<const uint8_t *>(bytes.Base()),
                                  uint32_t(bytes.TellPut()), &faces) != BlueUIResult::Ok ||
            !faces)
            return false;
        fontFiles.insert(fontFileName);
        return true;
    }

    int GetFontTall(HFont font) override
    {
        return Metrics(font, L' ').tall;
    }

    int GetFontTallRequested(HFont font) override
    {
        return font == vgui::INVALID_FONT ? 0 : Font(font).tall;
    }

    int GetFontAscent(HFont font, wchar_t wch) override
    {
        return Metrics(font, wch).ascent;
    }

    bool IsFontAdditive(HFont font) override
    {
        return font != vgui::INVALID_FONT && (Font(font).flags & FONTFLAG_ADDITIVE) != 0;
    }

    void GetCharABCwide(HFont font, int ch, int &a, int &b, int &c) override
    {
        auto m = Metrics(font, ch);
        a = m.a;
        b = m.b;
        c = m.c;
    }

    int GetCharacterWidth(HFont font, int ch) override
    {
        auto m = Metrics(font, ch);
        return m.a + m.b + m.c;
    }

    void GetTextSize(HFont font, const wchar_t *text, int &wide, int &tall) override
    {
        wide = 0;
        tall = GetFontTall(font);
        int line = 0;
        if (text)
            for (auto p = text; *p; ++p)
            {
                if (*p == L'\n')
                {
                    wide = (std::max)(wide, line);
                    line = 0;
                    tall += GetFontTall(font);
                }
                else
                {
                    float advance = 0, bearing = 0;
                    GetKernedCharWidth(font, *p, p > text ? p[-1] : 0, p[1] == L'\n' ? 0 : p[1],
                                       advance, bearing);
                    line += int(std::floor(advance + 0.6f));
                }
            }
        wide = (std::max)(wide, line);
    }

    VPANEL GetNotifyPanel() override
    {
        Unsupported("GetNotifyPanel");
    }

    void SetNotifyIcon(VPANEL context, HTexture icon, VPANEL panelToReceiveMessages,
                       const char *text) override
    {
        Unsupported("SetNotifyIcon");
    }

    void PlaySound(const char *fileName) override
    {
        if (!sound)
            Unsupported("VGUI sound callback is not installed");
        sound(fileName);
    }

    int GetPopupCount() override
    {
        std::erase_if(popups, [](VPANEL p) { return !UI().Read(p).id; });
        return int(popups.size());
    }

    VPANEL GetPopup(int index) override
    {
        return index >= 0 && index < GetPopupCount() ? popups[index] : 0;
    }

    bool ShouldPaintChildPanel(VPANEL childPanel) override
    {
        return UI().Read(childPanel).id && !IsMinimized(childPanel) &&
               !panelProvider.IsPopup(childPanel) &&
               (!restrictPanel || childPanel == restrictPanel ||
                panelProvider.HasParent(childPanel, restrictPanel));
    }

    bool RecreateContext(VPANEL panel) override
    {
        return UI().Read(panel).id != 0;
    }

    void AddPanel(VPANEL panel) override
    {
        if (panelProvider.IsPopup(panel) && std::find(popups.begin(), popups.end(), panel) == popups.end())
            popups.push_back(panel);
    }

    void ReleasePanel(VPANEL panel) override
    {
        std::erase(popups, panel);
        titleShadows.erase(panel);
        if (embedded == panel)
            embedded = 0;
    }

    void MovePopupToFront(VPANEL panel) override
    {
        if (std::find(popups.begin(), popups.end(), panel) != popups.end())
        {
            std::erase(popups, panel);
            popups.push_back(panel);
        }
    }

    void MovePopupToBack(VPANEL panel) override
    {
        if (std::find(popups.begin(), popups.end(), panel) != popups.end())
        {
            std::erase(popups, panel);
            popups.insert(popups.begin(), panel);
        }
    }

    void SolveTraverse(VPANEL panel, bool forceApplySchemeSettings) override
    {
        static std::map<std::string,double> thinkCosts;static unsigned samples=0;
        const bool trace=CommandLine()->CheckParm("-blue_ui_profile");
        // 父控件布局前，先让整棵子树拥有字体/边框度量；否则第一次布局会缓存零高度。
        // Initialize subtree font/border metrics before parent layout can cache zero-sized children.
        const auto childrenOf = [&](VPANEL p) -> std::vector<VPANEL>& {
            if (solveChildrenUsed == solveChildren.size())
                solveChildren.emplace_back();
            auto &children = solveChildren[solveChildrenUsed];
            auto& source = panelProvider.GetChildren(p);
            children.clear();
            children.reserve(size_t(source.Count()));
            for (int i = 0; i < source.Count(); ++i)
                children.push_back(source[i]);
            ++solveChildrenUsed;
            return children;
        };
        struct SnapshotScope {
            size_t &used;
            ~SnapshotScope() { --used; }
        };
        const auto schemes = [&](auto&& visit, VPANEL p) -> void {
            if (!UI().Read(p).id)
                return;
            // SDK 自己检查 NEEDS_SCHEME_UPDATE，普通帧也必须派发。
            // SDK checks NEEDS_SCHEME_UPDATE itself, including on ordinary frames.
            panelProvider.PerformApplySchemeSettings(p);
            if (!UI().Read(p).id)
                return;
            const auto &children = childrenOf(p);
            const SnapshotScope snapshot{solveChildrenUsed};
            for (auto child : children)
                if (UI().Read(child).parent == uint32_t(p))
                    visit(visit, child);
        };
        const auto layout = [&](auto&& visit, VPANEL p) -> void {
            if (!UI().Read(p).id)
                return;
            // 布局过程中可以创建新控件；调用前再次处理其 dirty scheme。
            // Layout can create controls; apply any newly dirty scheme before their Think callback.
            panelProvider.PerformApplySchemeSettings(p);
            const auto thinkStart=trace ? std::chrono::steady_clock::now() : std::chrono::steady_clock::time_point{};
            panelProvider.Think(p);
            if(trace)thinkCosts[panelProvider.GetName(p)]+=std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-thinkStart).count();
            if (!UI().Read(p).id)
                return;
            panelProvider.Solve(p);
            const auto &children = childrenOf(p);
            const SnapshotScope snapshot{solveChildrenUsed};
            for (auto child : children)
                if (UI().Read(child).parent == uint32_t(p))
                    visit(visit, child);
        };
        // 独立弹窗也属于嵌入式视口，必须参与 scheme/layout 和输入根约束。
        // Detached popups belong to the embedded viewport and need scheme/layout plus input ancestry.
        const auto popupSnapshot = popups;
        for (auto popup : popupSnapshot)
            if (popup != panel && UI().Read(popup).id && !panelProvider.GetParent(popup))
                panelProvider.SetParent(popup, embedded);
        schemes(schemes, panel);
        layout(layout, panel);
        if(trace&&++samples==120){std::vector<std::pair<double,std::string>> order;for(const auto &cost:thinkCosts)order.emplace_back(cost.second,cost.first);std::sort(order.rbegin(),order.rend());for(size_t i=0;i<(std::min)(size_t(8),order.size());++i){char text[256];std::snprintf(text,sizeof(text),"[UIThink] %s %.3f ms/frame",order[i].second.c_str(),order[i].first/120);BlueTier0Binding::Get().WriteText(BlueTier0LogLevel::Debug,"VGUI",text);}thinkCosts.clear();samples=0;}
    }

    void PaintTraverse(VPANEL panel) override
    {
        Paint(restrictPanel ? restrictPanel : panel, false);
    }

    void EnableMouseCapture(VPANEL panel, bool state) override
    {
        UISetMouseCapture(panel,state);
    }

    void GetWorkspaceBounds(int &x, int &y, int &wide, int &tall) override
    {
        x = 0;
        y = 0;
        GetScreenSize(wide, tall);
    }

    void GetAbsoluteWindowBounds(int &x, int &y, int &wide, int &tall) override
    {
        Unsupported("GetAbsoluteWindowBounds");
    }

    void GetProportionalBase(int &width, int &height) override
    {
        width = 640;
        height = 480;
    }

    void CalculateMouseVisible() override
    {
        ApplyCursor();
    }

    bool NeedKBInput() override
    {
        for (auto popup : popups)
            if (UI().Read(popup).id && panelProvider.IsFullyVisible(popup) &&
                panelProvider.IsKeyBoardInputEnabled(popup))
                return true;
        BlueUIInputState state{};
        Need(UI().input->Read(UI().inputState, &state), "Read native keyboard focus");
        return state.focus != 0;
    }

    bool HasCursorPosFunctions() override
    {
        return true;
    }

    void SurfaceGetCursorPos(int &x, int &y) override
    {
        const auto &platform =
            BlueWorldServiceBinding::Acquire<BluePlatformInputAPI>("BlueEngine_GetPlatformInputAPI", 1);
        Need(UI().platform->Cursor(platform.HostWindow(), &x, &y, 0), "Read native surface cursor");
    }

    void SurfaceSetCursorPos(int x, int y) override
    {
        const auto &platform =
            BlueWorldServiceBinding::Acquire<BluePlatformInputAPI>("BlueEngine_GetPlatformInputAPI", 1);
        Need(UI().platform->Cursor(platform.HostWindow(), &x, &y, 1), "Set native surface cursor");
    }

    void DrawTexturedLine(const Vertex_t &a, const Vertex_t &b) override
    {
        BlueUIVertex va{a.m_Position.x, a.m_Position.y, a.m_TexCoord.x, a.m_TexCoord.y, color},
            vb{b.m_Position.x, b.m_Position.y, b.m_TexCoord.x, b.m_TexCoord.y, color};
        Need(UI().surface->Line(UI().painter, TextureHandle(selectedTexture), &va, &vb),
             "Draw textured line");
    }

    void DrawOutlinedCircle(int x, int y, int radius, int segments) override
    {
        if (radius < 0 || segments < 3 || segments > 65535)
            throw std::runtime_error("Invalid circle.");
        for (int i = 0; i < segments; ++i)
        {
            float a = float(i) * 6.28318530718f / segments, b = float(i + 1) * 6.28318530718f / segments;
            DrawLine(x + int(std::lround(radius * std::cos(a))), y + int(std::lround(radius * std::sin(a))),
                     x + int(std::lround(radius * std::cos(b))), y + int(std::lround(radius * std::sin(b))));
        }
    }

    void DrawTexturedPolyLine(const Vertex_t *p, int n) override
    {
        if (n < 0 || (!p && n))
            throw std::runtime_error("Invalid polyline.");
        for (int i = 0; i < n; ++i)
            DrawTexturedLine(p[i], p[(i + 1) % n]);
    }

    void DrawTexturedSubRect(int x0, int y0, int x1, int y1, float texs0, float text0, float texs1,
                             float text1) override
    {
        Quad(float(x0), float(y0), float(x1), float(y1), texs0, text0, texs1, text1,
             TextureHandle(selectedTexture));
    }

    void DrawTexturedPolygon(int n, Vertex_t *pVertice, bool bClipVertices) override
    {
        if (n < 3 || !pVertice)
            throw std::runtime_error("Invalid polygon.");
        std::vector<BlueUIVertex> v;
        v.reserve(n);
        for (int i = 0; i < n; ++i)
            v.push_back({pVertice[i].m_Position.x, pVertice[i].m_Position.y, pVertice[i].m_TexCoord.x,
                         pVertice[i].m_TexCoord.y, color});
        Need(UI().surface->Polygon(UI().painter, TextureHandle(selectedTexture), v.data(), uint32_t(n), 0),
             "Draw UI polygon");
    }

    const wchar_t *GetTitle(VPANEL panel) override
    {
        uint32_t count = 0;
        Need(UI().popups->Title(UI().tree, uint32_t(panel), nullptr, 0, &count),
             "Measure native popup title");
        auto &title = titleShadows[panel];
        title.resize(count);
        Need(UI().popups->Title(UI().tree, uint32_t(panel), title.data(), count, &count),
             "Read native popup title");
        title.pop_back();
        return title.c_str();
    }

    bool IsCursorLocked(void) const override
    {
        return cursorLocked;
    }

    void SetWorkspaceInsets(int left, int top, int right, int bottom) override
    {
        Unsupported("SetWorkspaceInsets");
    }

    bool DrawGetUnicodeCharRenderInfo(wchar_t ch, CharRenderInfo &info) override
    {
        info.valid=false;if(selectedFont==vgui::INVALID_FONT)return false;
        const auto query=reinterpret_cast<const BlueUIGlyphAPI *(__cdecl*)(uint32_t,uint32_t)>(GetProcAddress(UI().surfaceModule,"BlueSurface_GetGlyphAPI"));
        const auto *api=query?query(1,sizeof(BlueUIGlyphAPI)):nullptr;if(!api)throw std::runtime_error("Deploy native glyph quad API");
        BlueUIGlyphQuad quad{sizeof(quad)};Need(api->Read(UI().painter,Font(selectedFont).native,ch,&quad),"Read native glyph quad");
        auto found=glyphTextures.find(quad.texture);
        if(found==glyphTextures.end()){const int id=CreateNewTextureID(false);textures.at(id).native=quad.texture;textures.at(id).borrowed=true;found=glyphTextures.emplace(quad.texture,id).first;}
        glyphVertices[0].Init(Vector2D(textX+quad.left,textY+quad.top),Vector2D(quad.u0,quad.v0));
        glyphVertices[1].Init(Vector2D(textX+quad.right,textY+quad.bottom),Vector2D(quad.u1,quad.v1));
        info.x=textX;info.y=textY;info.verts=glyphVertices;info.textureId=found->second;
        info.abcA=quad.metrics.a;info.abcB=quad.metrics.b;info.abcC=quad.metrics.c;info.fontTall=quad.metrics.tall;info.currentFont=selectedFont;info.ch=ch;
        info.drawType=(Font(selectedFont).flags&FONTFLAG_ADDITIVE)?FONT_DRAW_ADDITIVE:FONT_DRAW_NONADDITIVE;
        info.shouldclip=true;info.valid=true;return true;
    }

    void DrawRenderCharFromInfo(const CharRenderInfo &info) override
    {
        if(!info.valid||!info.verts)return;
        const auto &a=info.verts[0],&b=info.verts[1];
        const BlueUIVertex vertices[4]{{a.m_Position.x,a.m_Position.y,a.m_TexCoord.x,a.m_TexCoord.y,textColor},{b.m_Position.x,a.m_Position.y,b.m_TexCoord.x,a.m_TexCoord.y,textColor},{b.m_Position.x,b.m_Position.y,b.m_TexCoord.x,b.m_TexCoord.y,textColor},{a.m_Position.x,b.m_Position.y,a.m_TexCoord.x,b.m_TexCoord.y,textColor}};
        Need(UI().surface->Polygon(UI().painter,TextureHandle(info.textureId),vertices,4,info.drawType==FONT_DRAW_ADDITIVE),"Draw cropped native glyph");
        textX=info.x+info.abcA+info.abcB+info.abcC;textY=info.y;
    }

    void DrawSetAlphaMultiplier(float alpha /* [0..1] */) override
    {
        Need(UI().surface->Alpha(UI().painter, alpha), "Set native UI alpha");
        this->alpha = alpha;
    }

    float DrawGetAlphaMultiplier() override
    {
        return alpha;
    }

    void SetAllowHTMLJavaScript(bool state) override
    {
        Unsupported("SetAllowHTMLJavaScript");
    }

    void OnScreenSizeChanged(int nOldWidth, int nOldHeight) override
    {
        int w, h;
        GetScreenSize(w, h);
        Need(UI().core->Viewport(UI().tree, w, h), "Resize panel tree");
        if (embedded)
            panelProvider.Repaint(embedded);
    }

    vgui::HCursor CreateCursorFromFile(char const *curOrAniFile, char const *pPathID) override
    {
        Unsupported("CreateCursorFromFile");
    }

    IVguiMatInfo *DrawGetTextureMatInfoFactory(int id) override
    {
        Unsupported("DrawGetTextureMatInfoFactory");
    }

    void PaintTraverseEx(VPANEL panel, bool paintPopups) override
    {
        Paint(restrictPanel ? restrictPanel : panel, paintPopups);
    }

    float GetZPos() const override
    {
        return 0.0f; // 二维绘制按提交顺序排序。 / 2D drawing follows submission order.
    }

    void SetPanelForInput(VPANEL vpanel) override
    {
        Unsupported("SetPanelForInput");
    }

    void DrawFilledRectFastFade(int x0, int y0, int x1, int y1, int fadeStartPt, int fadeEndPt,
                                unsigned int alpha0, unsigned int alpha1, bool bHorizontal) override
    {
        Unsupported("DrawFilledRectFastFade");
    }

    void DrawFilledRectFade(int x0, int y0, int x1, int y1, unsigned int alpha0, unsigned int alpha1,
                            bool bHorizontal) override
    {
        Unsupported("DrawFilledRectFade");
    }

    void DrawSetTextureRGBAEx(int id, const unsigned char *rgba, int wide, int tall,
                              ImageFormat imageFormat) override
    {
        UploadPixels(id, rgba, wide, tall, imageFormat, 1);
    }

    void DrawSetTextScale(float sx, float sy) override
    {
        Unsupported("DrawSetTextScale");
    }

    bool SetBitmapFontGlyphSet(HFont font, const char *windowsFontName, float scalex, float scaley,
                               int flags) override
    {
        Unsupported("SetBitmapFontGlyphSet");
    }

    bool AddBitmapFontFile(const char *fontFileName) override
    {
        Unsupported("AddBitmapFontFile");
    }

    void SetBitmapFontName(const char *pName, const char *pFontFilename) override
    {
        Unsupported("SetBitmapFontName");
    }

    const char *GetBitmapFontName(const char *pName) override
    {
        Unsupported("GetBitmapFontName");
    }

    void ClearTemporaryFontCache(void) override
    {
        Unsupported("ClearTemporaryFontCache");
    }

    IImage *GetIconImageForFullPath(char const *pFullPath) override
    {
        Unsupported("GetIconImageForFullPath");
    }

    void DrawUnicodeString(const wchar_t *pwString, FontDrawType_t drawType) override
    {
        if (pwString)
            DrawPrintText(pwString, int(wcslen(pwString)), drawType);
    }

    void PrecacheFontCharacters(HFont font, const wchar_t *pCharacters) override
    {
        if (pCharacters)
            for (auto p = pCharacters; *p; ++p)
                Metrics(font, *p);
    }

    const char *GetResolutionKey(void) const override
    {
        Unsupported("GetResolutionKey");
    }

    const char *GetFontName(HFont font) override
    {
        return font == vgui::INVALID_FONT ? "" : Font(font).name.c_str();
    }

    const char *GetFontFamilyName(HFont font) override
    {
        return font == vgui::INVALID_FONT ? "" : Font(font).name.c_str();
    }

    void GetKernedCharWidth(HFont font, wchar_t ch, wchar_t chBefore, wchar_t chAfter, float &wide,
                            float &abcA) override
    {
        wide = abcA = 0;
        if (!font)
            return;
        // SDK TextImage 会逐字携带相邻字符调用；由原生模块完成真实字体度量。
        // SDK TextImage supplies adjacent characters per glyph; native code measures the actual font.
        Need(UI().fontMetrics->Advance(UI().painter, Font(font).native, uint32_t(ch),
                                        uint32_t(chBefore), uint32_t(chAfter), &wide, &abcA),
             "Measure native contextual glyph");
    }

    bool ForceScreenSizeOverride(bool bState, int wide, int tall) override
    {
        Unsupported("ForceScreenSizeOverride");
    }

    bool ForceScreenPosOffset(bool bState, int x, int y) override
    {
        Unsupported("ForceScreenPosOffset");
    }

    void OffsetAbsPos(int &x, int &y) override
    {
        Unsupported("OffsetAbsPos");
    }

    void ResetFontCaches() override
    {
        Unsupported("ResetFontCaches");
    }

    int GetTextureNumFrames(int id) override
    {
        return IsTextureIDValid(id) ? 1 : 0;
    }

    void DrawSetTextureFrame(int id, int nFrame, unsigned int *pFrameCache) override
    {
        if (nFrame || !IsTextureIDValid(id))
            Unsupported("Animated VGUI textures");
        if (pFrameCache)
            *pFrameCache = 0;
    }

    bool IsScreenSizeOverrideActive(void) override
    {
        return false;
    }

    bool IsScreenPosOverrideActive(void) override
    {
        return false;
    }

    void DestroyTextureID(int id) override
    {
        DeleteTextureByID(id);
    }

    void DrawUpdateRegionTextureRGBA(int nTextureID, int x, int y, const unsigned char *pchData, int wide,
                                     int tall, ImageFormat imageFormat) override
    {
        auto found = textures.find(nTextureID);
        if (found == textures.end() || !found->second.native)
            throw std::runtime_error("Unknown or uninitialized VGUI region texture.");
        const auto &texture = found->second;
        if (!pchData || x < 0 || y < 0 || wide < 0 || tall < 0 ||
            int64_t(x) + wide > texture.width || int64_t(y) + tall > texture.height)
            throw std::runtime_error("VGUI texture update is outside its allocation.");
        if (!wide || !tall)
            return;
        // SDK HTML 回调传入完整帧；矩形只指定脏区，源行跨度仍为纹理全宽。
        // SDK HTML supplies a complete frame; the rectangle selects dirty pixels,
        // while the source row stride remains the full texture width.
        auto source = DecodePixels(pchData, texture.width, texture.height, imageFormat);
        auto updated = texture.pixels;
        const size_t stride = size_t(texture.width) * 4;
        for (int row = 0; row < tall; ++row)
        {
            const size_t offset = size_t(y + row) * stride + size_t(x) * 4;
            std::memcpy(updated.data() + offset, source.data() + offset, size_t(wide) * 4);
        }
        // 更新前完成转换与校验；保留脏区外像素和原有采样方式。
        // Validate/convert before uploading; preserve other pixels and filtering.
        Upload(nTextureID, updated.data(), texture.width, texture.height, texture.linear);
    }

    bool BHTMLWindowNeedsPaint(IHTML *htmlwin) override
    {
        Unsupported("BHTMLWindowNeedsPaint");
    }

    const char *GetWebkitHTMLUserAgentString() override
    {
        // Steam HTML 将此标识追加到真实浏览器的 User-Agent；这里仅标识宿主产品。
        // Steam HTML appends this product token to its actual browser User-Agent.
        // 静态存储保证浏览器异步创建期间指针持续有效，不伪装浏览器版本或能力。
        // Static storage keeps the pointer valid for asynchronous browser creation.
        static constexpr char productAgent[] = "BlueEngine/" BLUE_ENGINE_VERSION_BUILD;
        return productAgent;
    }

    void *Deprecated_AccessChromeHTMLController() override
    {
        Unsupported("Deprecated_AccessChromeHTMLController");
    }

    void SetFullscreenViewport(int x, int y, int w, int h) override
    {
        if (w <= 0 || h <= 0 || int64_t(x) + w > 65535 || int64_t(y) + h > 65535)
            throw std::runtime_error("Invalid fullscreen UI viewport.");
        BlueUIRect rect{x, y, x + w, y + h};
        Need(UI().extras->Viewport(UI().painter, 1, &rect), "Set native fullscreen UI viewport");
    }

    void GetFullscreenViewport(int &x, int &y, int &w, int &h) override
    {
        BlueUIRect rect{};
        Need(UI().extras->Viewport(UI().painter, 0, &rect), "Read native fullscreen UI viewport");
        x = rect.left;
        y = rect.top;
        w = rect.right - x;
        h = rect.bottom - y;
    }

    void PushFullscreenViewport() override
    {
        BlueUIRect rect{};
        Need(UI().extras->Viewport(UI().painter, 0, &rect), "Read native fullscreen UI viewport");
        Need(UI().extras->Viewport(UI().painter, 2, &rect), "Push native fullscreen UI viewport");
    }

    void PopFullscreenViewport() override
    {
        BlueUIRect rect{};
        Need(UI().extras->Viewport(UI().painter, 3, &rect), "Pop native fullscreen UI viewport");
    }

    void SetSoftwareCursor(bool bUseSoftwareCursor) override
    {
        Unsupported("SetSoftwareCursor");
    }

    void PaintSoftwareCursor() override
    {
        Unsupported("PaintSoftwareCursor");
    }

    void AttachToWindow(void *hwnd, bool bLetAppDriveInput) override
    {
        Unsupported("AttachToWindow");
    }

    void EnableWindowsMessages(bool bEnable) override
    {
        Unsupported("EnableWindowsMessages");
    }

    void Begin3DPaint(int iLeft, int iTop, int iRight, int iBottom, bool bRenderToTexture) override
    {
        Unsupported("Begin3DPaint");
    }

    void End3DPaint() override
    {
        Unsupported("End3DPaint");
    }

    void DisableClipping(bool bDisable) override
    {
        BlueUIRect rect{};
        uint32_t state = bDisable ? 1u : 0u;
        Need(UI().extras->Clip(UI().painter, 2, &rect, &state), "Change native clipping state");
    }

    void GetClippingRect(int &left, int &top, int &right, int &bottom, bool &bClippingDisabled) override
    {
        BlueUIRect rect{};
        uint32_t state = 0;
        Need(UI().extras->Clip(UI().painter, 0, &rect, &state), "Read native clipping state");
        left = rect.left;
        top = rect.top;
        right = rect.right;
        bottom = rect.bottom;
        bClippingDisabled = state != 0;
    }

    void SetClippingRect(int left, int top, int right, int bottom) override
    {
        BlueUIRect rect{left, top, right, bottom};
        uint32_t state = 0;
        Need(UI().extras->Clip(UI().painter, 1, &rect, &state), "Set native clipping rectangle");
    }

    void SetMouseCallbacks(GetMouseCallback_t getFunc, SetMouseCallback_t setFunc) override
    {
        Unsupported("SetMouseCallbacks");
    }

    void InstallPlaySoundFunc(PlaySoundFunc_t soundFunc) override
    {
        sound = soundFunc;
    }

    void DrawColoredCircle(int centerx, int centery, float radius, int r, int g, int b, int a) override
    {
        if (radius < 0)
            throw std::runtime_error("Invalid radius.");
        auto previous = color;
        color = RGBA(r, g, b, a);
        std::vector<BlueUIVertex> v;
        for (int i = 0; i < 64; ++i)
        {
            float angle = float(i) * 6.28318530718f / 64;
            v.push_back(
                {centerx + radius * std::cos(angle), centery + radius * std::sin(angle), 0, 0, color});
        }
        Need(UI().surface->Polygon(UI().painter, 0, v.data(), 64, 0), "Draw colored circle");
        color = previous;
    }

    int DrawColoredText(vgui::HFont font, int x, int y, int r, int g, int b, int a, const char *fmt,
                        ...) override
    {
        va_list args;
        va_start(args, fmt);
        std::wstring text;
        try
        {
            text = FormatText(fmt, args);
        }
        catch (...)
        {
            va_end(args);
            throw;
        }
        va_end(args);
        DrawSetTextFont(font);
        DrawSetTextColor(r, g, b, a);
        DrawSetTextPos(x, y);
        DrawPrintText(text.c_str(), int(text.size()), FONT_DRAW_DEFAULT);
        return textX;
    }

    void DrawColoredTextRect(vgui::HFont font, int x, int y, int w, int h, int r, int g, int b, int a,
                             const char *fmt, ...) override
    {
        if (font == vgui::INVALID_FONT || w <= 0 || h <= 0)
            return;
        va_list args;
        va_start(args, fmt);
        std::wstring text;
        try
        {
            text = FormatText(fmt, args);
        }
        catch (...)
        {
            va_end(args);
            throw;
        }
        va_end(args);
        int32_t tall = 0;
        auto &info = Font(font);
        Need(UI().extras->TextBox(UI().painter, info.native, text.c_str(), uint32_t(text.size()), float(x),
                                  float(y), float(w), float(h), RGBA(r, g, b, a),
                                  info.flags & FONTFLAG_ADDITIVE ? 1u : 0u, 1, &tall),
             "Draw native word-wrapped text");
    }

    void DrawTextHeight(vgui::HFont font, int w, int &h, const char *fmt, ...) override
    {
        if (font == vgui::INVALID_FONT || w <= 0)
        {
            h = 0;
            return;
        }
        va_list args;
        va_start(args, fmt);
        std::wstring text;
        try
        {
            text = FormatText(fmt, args);
        }
        catch (...)
        {
            va_end(args);
            throw;
        }
        va_end(args);
        int32_t tall = 0;
        Need(UI().extras->TextBox(UI().painter, Font(font).native, text.c_str(), uint32_t(text.size()), 0, 0,
                                  float(w), 65535, 0, 0, 0, &tall),
             "Measure native word-wrapped text");
        h = tall;
    }

    int DrawTextLen(vgui::HFont font, const char *fmt, ...) override
    {
        va_list args;
        va_start(args, fmt);
        std::wstring text;
        try
        {
            text = FormatText(fmt, args);
        }
        catch (...)
        {
            va_end(args);
            throw;
        }
        va_end(args);
        int wide = 0, tall = 0;
        GetTextSize(font, text.c_str(), wide, tall);
        return wide;
    }

    void DrawPanelIn3DSpace(vgui::VPANEL pRootPanel, const VMatrix &panelCenterToWorld, int nPixelWidth,
                            int nPixelHeight, float flWorldWidth, float flWorldHeight) override
    {
        Unsupported("DrawPanelIn3DSpace");
    }

    void DrawSetTextureMaterial(int id, IMaterial *pMaterial) override
    {
        Unsupported("DrawSetTextureMaterial");
    }

    bool HandleInputEvent(const InputEvent_t &event) override
    {
        Unsupported("HandleInputEvent");
    }

    void Set3DPaintTempRenderTarget(const char *pRenderTargetName) override
    {
        Unsupported("Set3DPaintTempRenderTarget");
    }

    void Reset3DPaintTempRenderTarget(void) override
    {
        Unsupported("Reset3DPaintTempRenderTarget");
    }

    IMaterial *DrawGetTextureMaterial(int id) override
    {
        Unsupported("DrawGetTextureMaterial");
    }

    void GetFullscreenViewportAndRenderTarget(int &x, int &y, int &w, int &h,
                                              ITexture **ppRenderTarget) override
    {
        GetFullscreenViewport(x, y, w, h);
        if (ppRenderTarget)
            *ppRenderTarget = nullptr;
    }

    void SetFullscreenViewportAndRenderTarget(int x, int y, int w, int h, ITexture *pRenderTarget) override
    {
        if (pRenderTarget)
            Unsupported("UI render-to-texture is not connected.");
        SetFullscreenViewport(x, y, w, h);
    }

    int DrawGetTextureId(ITexture *pTexture) override
    {
        Unsupported("DrawGetTextureId");
    }

    void BeginSkinCompositionPainting() override
    {
        Unsupported("BeginSkinCompositionPainting");
    }

    void EndSkinCompositionPainting() override
    {
        Unsupported("EndSkinCompositionPainting");
    }

    void DrawSetTextureRGBAEx2(int id, const unsigned char *rgba, int wide, int tall, ImageFormat format,
                               bool bLinearFilter) override
    {
        UploadPixels(id, rgba, wide, tall, format, bLinearFilter);
    }

} surfaceProvider;
