// Copyright (c) 2026 Error7E35 Studio
// See the repository LICENSE.txt for Blue Engine licensing terms.

// Blue 原生二维曲面。Windows 只负责栅格化字体，最终绘制仍通过 Engine/bgfx。
// Native Blue 2D surface. Windows rasterizes glyphs; Engine/bgfx performs all final drawing.
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include "BlueUIAPI.h"
#include "BlueUISurfaceExtrasAPI.h"
#include "BlueUIFontAPI.h"
#include "BlueUIGlyphAPI.h"
#include <algorithm>
#include <atomic>
#include <cmath>
#include <map>
#include <memory>
#include <thread>
#include <vector>
#include <windows.h>

namespace
{
std::atomic<BlueUIFactory> factory{nullptr};
constexpr int GlyphAtlasSide = 256;
struct GlyphAtlas
{
    uint32_t texture = 0;
    int nextX = 1, nextY = 1, rowHeight = 0;
    bool dirty = true;
    std::vector<uint8_t> pixels = std::vector<uint8_t>(GlyphAtlasSide * GlyphAtlasSide * 4, 255);
    GlyphAtlas()
    {
        // 透明边缘保留白色 RGB，线性采样时不会产生黑边。
        // Keep transparent padding white to avoid dark fringes under linear filtering.
        for (size_t i = 3; i < pixels.size(); i += 4)
            pixels[i] = 0;
    }
};
struct Glyph
{
    uint32_t texture = 0;
    GlyphAtlas *atlas = nullptr;
    float u0 = 0, v0 = 0, u1 = 1, v1 = 1;
    int width = 0, height = 0, x = 0, y = 0;
    BlueUIFontMetrics metrics{};
};
struct Font
{
    HFONT handle = nullptr;
    uint32_t flags = 0;
    int32_t blur = 0, scanlines = 0;
    int32_t tall = 0, weight = 0;
    std::vector<HFONT> fallbacks;
    std::map<uint32_t, int32_t> kerning;
    bool kerningLoaded = false;
    std::map<uint32_t, int32_t> pairAdjustments;
    std::map<uint32_t, Glyph> glyphs;
    std::vector<std::unique_ptr<GlyphAtlas>> atlases;
    ~Font()
    {
        if (handle)
            DeleteObject(handle);
        for (auto fallback : fallbacks)
            DeleteObject(fallback);
    }
};
struct State
{
    int32_t x = 0, y = 0;
    BlueUIRect clip{0, 0, 65535, 65535};
    bool unclipped = false;
};
struct Surface
{
    std::thread::id owner = std::this_thread::get_id();
    const BlueUICanvasAPI *canvas;
    uint64_t context;
    uint32_t white = 0, nextFont = 1;
    float alpha = 1;
    HDC dc = nullptr;
    std::map<uint32_t, std::unique_ptr<Font>> fonts;
    std::vector<State> stack{State{}};
    BlueUIRect viewport{};
    bool viewportSet = false;
    std::vector<std::pair<BlueUIRect, bool>> viewports;
    struct FontFile
    {
        HANDLE handle;
        std::vector<uint8_t> bytes;
        uint32_t faces;
    };
    std::vector<FontFile> fontFiles;
    BlueUIRect Viewport() const
    {
        if (viewportSet)
            return viewport;
        uint32_t w = 0, h = 0;
        canvas->Viewport(&w, &h);
        return {0, 0, int32_t(w), int32_t(h)};
    }
    ~Surface()
    {
        for (auto &[id, font] : fonts)
        {
            for (auto &[ch, glyph] : font->glyphs)
                if (glyph.texture)
                    canvas->RemoveTexture(context, glyph.texture);
            for (auto &atlas : font->atlases)
                if (atlas->texture)
                    canvas->RemoveTexture(context, atlas->texture);
        }
        if (white)
            canvas->RemoveTexture(context, white);
        fonts.clear();
        for (auto &font : fontFiles)
            RemoveFontMemResourceEx(font.handle);
        if (dc)
            DeleteDC(dc);
    }
    static bool HasGlyph(HDC dc, uint32_t character)
    {
        const wchar_t text = wchar_t(character);
        WORD index = 0xffff;
        return GetGlyphIndicesW(dc, &text, 1, &index, GGI_MARK_NONEXISTING_GLYPHS) != GDI_ERROR && index != 0xffff;
    }
    // 位图字体没有 TrueType 轮廓。使用所选字体实际绘制到离屏 DIB，不能因此中止整帧 UI。
    // Bitmap fonts have no TrueType outlines; rasterize the selected font to an offscreen DIB.
    static bool RasterBitmapGlyph(HDC source, wchar_t character, const TEXTMETRICW &metrics, const ABC &abc,
                                  GLYPHMETRICS &glyph, std::vector<uint8_t> &coverage)
    {
        SIZE extent{};
        if (!GetTextExtentPoint32W(source, &character, 1, &extent))
            return false;
        const int padding = (std::max)(0, -abc.abcA);
        const int width = (std::max)({1, int(extent.cx) + padding, int(abc.abcB) + padding});
        const int height = (std::max)(1, int(metrics.tmHeight));
        if (width > 4096 || height > 4096)
            return false;
        // 在分配覆盖度数组前分配空间，避免异常路径遗留 GDI 资源。
        // Allocate coverage before acquiring GDI resources so allocation failure cannot leak handles.
        const size_t pitch = (size_t(width) + 3) & ~size_t(3);
        coverage.assign(pitch * height, 0);
        HDC target = CreateCompatibleDC(source);
        if (!target)
            return false;
        BITMAPINFO info{};
        info.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
        info.bmiHeader.biWidth = width;
        info.bmiHeader.biHeight = -height;
        info.bmiHeader.biPlanes = 1;
        info.bmiHeader.biBitCount = 32;
        void *pixels = nullptr;
        HBITMAP bitmap = CreateDIBSection(target, &info, DIB_RGB_COLORS, &pixels, nullptr, 0);
        if (!bitmap)
        {
            DeleteDC(target);
            return false;
        }
        const auto oldBitmap = SelectObject(target, bitmap);
        const auto oldFont = SelectObject(target, GetCurrentObject(source, OBJ_FONT));
        SetTextColor(target, RGB(255, 255, 255));
        SetBkColor(target, RGB(0, 0, 0));
        const RECT bounds{0, 0, width, height};
        const bool drawn = ExtTextOutW(target, padding, 0, ETO_OPAQUE, &bounds, &character, 1, nullptr) != FALSE;
        if (drawn)
        {
            GdiFlush();
            const auto *rgba = static_cast<const uint8_t *>(pixels);
            for (int y = 0; y < height; ++y)
                for (int x = 0; x < width; ++x)
                {
                    const auto *pixel = rgba + (size_t(y) * width + x) * 4;
                    coverage[size_t(y) * pitch + x] =
                        uint8_t((uint32_t((std::max)({pixel[0], pixel[1], pixel[2]})) * 64 + 127) / 255);
                }
            glyph = {};
            glyph.gmBlackBoxX = width;
            glyph.gmBlackBoxY = height;
            glyph.gmptGlyphOrigin = {-padding, metrics.tmAscent};
            glyph.gmCellIncX = SHORT(extent.cx);
        }
        SelectObject(target, oldFont);
        SelectObject(target, oldBitmap);
        DeleteObject(bitmap);
        DeleteDC(target);
        return drawn;
    }
    HFONT GlyphFont(Font &font, uint32_t character)
    {
        SelectObject(dc, font.handle);
        if ((font.flags & BlueUIFontSymbol) || HasGlyph(dc, character))
            return font.handle;

        // 只为缺失的字符找字体；保留原字体及图标字体中已有的字形。
        // Find a fallback only for missing characters; preserve existing text/icon glyphs.
        if (font.fallbacks.empty())
        {
            const wchar_t *families[]{L"Microsoft YaHei UI", L"Yu Gothic UI",    L"Malgun Gothic",
                                      L"Segoe UI",           L"Segoe UI Symbol", L"Arial Unicode MS"};
            for (const auto *family : families)
            {
                HFONT fallback =
                    CreateFontW(font.tall, 0, 0, 0, font.weight, (font.flags & BlueUIFontItalic) != 0, FALSE, FALSE,
                                DEFAULT_CHARSET, OUT_TT_PRECIS, CLIP_DEFAULT_PRECIS,
                                font.flags & BlueUIFontAntialias ? ANTIALIASED_QUALITY : NONANTIALIASED_QUALITY,
                                DEFAULT_PITCH, family);
                if (fallback)
                    font.fallbacks.push_back(fallback);
            }
        }
        for (auto fallback : font.fallbacks)
        {
            SelectObject(dc, fallback);
            if (HasGlyph(dc, character))
                return fallback;
        }
        SelectObject(dc, font.handle);
        return font.handle; // 保留字体自身的缺字字形。 / Retain the font's missing-glyph box.
    }
    int PairAdjustment(Font &font, uint32_t left, uint32_t right)
    {
        if (!left || !right || left > 0xffff || right > 0xffff || (font.flags & BlueUIFontSymbol))
            return 0;
        // 字距表属于字体句柄，只加载一次；普通无字距字符对不调用 GDI。
        // Kerning belongs to the font handle; load once and avoid GDI for ordinary pairs.
        if (!font.kerningLoaded)
        {
            const auto previous = SelectObject(dc, font.handle);
            const DWORD count = GetKerningPairsW(dc, 0, nullptr);
            if (count <= 1048576)
            {
                std::vector<KERNINGPAIR> pairs(count);
                const auto got = count ? GetKerningPairsW(dc, count, pairs.data()) : 0;
                for (DWORD i = 0; i < got; ++i)
                    font.kerning[uint32_t(pairs[i].wFirst) << 16 | pairs[i].wSecond] = pairs[i].iKernAmount;
            }
            SelectObject(dc, previous);
            font.kerningLoaded = true;
        }
        const auto found = font.kerning.find(left << 16 | right);
        if (found == font.kerning.end())
            return 0;
        const auto pair = left << 16 | right;
        const auto cached = font.pairAdjustments.find(pair);
        if (cached != font.pairAdjustments.end())
            return cached->second;
        const auto previous = SelectObject(dc, font.handle);
        const int adjustment = HasGlyph(dc, left) && HasGlyph(dc, right) ? found->second : 0;
        SelectObject(dc, previous);
        font.pairAdjustments.emplace(pair, adjustment);
        return adjustment;
    }
    BlueUIResult LoadGlyph(uint32_t fontId, uint32_t ch, Glyph **output)
    {
        auto it = fonts.find(fontId);
        if (it == fonts.end())
            return BlueUIResult::InvalidHandle;
        auto &font = *it->second;
        auto found = font.glyphs.find(ch);
        if (found != font.glyphs.end())
        {
            *output = &found->second;
            return BlueUIResult::Ok;
        }
        // SDK 的单字符接口是 UTF-16 码元；不可绘制码元显示替代字形，不丢弃整个菜单帧。
        // The SDK single-character ABI uses UTF-16 units; replace unsupported units, not the whole frame.
        if (ch > 65535 || (ch >= 0xd800 && ch <= 0xdfff))
            return LoadGlyph(fontId, 0xfffd, output);
        if (font.glyphs.size() >= 8192 && ch != '?')
            return LoadGlyph(fontId, '?', output);
        HGDIOBJ previous = SelectObject(dc, font.handle);
        struct Restore
        {
            HDC dc;
            HGDIOBJ previous;
            ~Restore()
            {
                SelectObject(dc, previous);
            }
        } restore{dc, previous};
        TEXTMETRICW tm{};
        if (!GetTextMetricsW(dc, &tm))
            return BlueUIResult::Failed;
        const auto baseMetrics = tm;
        // 回退字形使用主字体基线/行高，避免中文一出现整行就跳动。
        // Align fallback ink to the primary baseline/line height so mixed text does not jump.
        GlyphFont(font, ch);
        if (!GetTextMetricsW(dc, &tm))
            return BlueUIResult::Failed;
        const wchar_t text = wchar_t(ch);
        ABC abc{};
        if (!GetCharABCWidthsW(dc, ch, ch, &abc))
        {
            SIZE extent{};
            if (!GetTextExtentPoint32W(dc, &text, 1, &extent))
                return BlueUIResult::Failed;
            abc.abcB = extent.cx;
        }
        GLYPHMETRICS gm{};
        MAT2 identity{};
        identity.eM11.value = identity.eM22.value = 1;
        // 非抗锯齿字体使用真正的单色字形；对灰度轮廓阈值化会吃掉细斜线（如 X）。
        // Use real monochrome glyphs for aliased fonts; thresholded gray masks lose thin diagonals.
        const bool antialias = (font.flags & BlueUIFontAntialias) != 0;
        const UINT format = antialias ? GGO_GRAY8_BITMAP : GGO_BITMAP;
        DWORD bytes = GetGlyphOutlineW(dc, ch, format, &gm, 0, nullptr, &identity);
        std::vector<uint8_t> bitmap;
        bool grayCoverage = antialias;
        if (bytes == GDI_ERROR)
        {
            if (!RasterBitmapGlyph(dc, text, tm, abc, gm, bitmap))
                return BlueUIResult::Failed;
            bytes = DWORD(bitmap.size());
            grayCoverage = true;
        }
        Glyph g;
        g.width = int(gm.gmBlackBoxX);
        g.height = int(gm.gmBlackBoxY);
        g.x = gm.gmptGlyphOrigin.x;
        g.y = baseMetrics.tmAscent - gm.gmptGlyphOrigin.y;
        g.metrics = {int(baseMetrics.tmHeight), int(baseMetrics.tmAscent), abc.abcA, int(abc.abcB), abc.abcC};
        // 空格等字形可能报告非零包围盒却返回零字节，只保留前进宽度。
        // Whitespace may report a nonzero box but zero bitmap bytes; retain only its advance.
        if (!bytes)
            g.width = g.height = 0;
        if (g.width && g.height)
        {
            const size_t pitch = grayCoverage ? (size_t(g.width) + 3) & ~size_t(3) : ((size_t(g.width) + 31) / 32) * 4;
            if (g.width > 4096 || g.height > 4096 || pitch * size_t(g.height) > bytes)
                return BlueUIResult::Failed;
            std::vector<uint8_t> rgba(size_t(g.width) * g.height * 4, 255);
            if (bitmap.empty())
            {
                bitmap.resize(bytes);
                if (GetGlyphOutlineW(dc, ch, format, &gm, bytes, bitmap.data(), &identity) == GDI_ERROR)
                    return BlueUIResult::Failed;
            }
            for (int y = 0; y < g.height; ++y)
                for (int x = 0; x < g.width; ++x)
                {
                    const uint32_t coverage = grayCoverage ? bitmap[size_t(y) * pitch + x]
                                              : (bitmap[size_t(y) * pitch + size_t(x) / 8] & (0x80u >> (x % 8))) ? 64u
                                                                                                                 : 0u;
                    rgba[(size_t(y) * g.width + x) * 4 + 3] = uint8_t((std::min)(255u, coverage * 255u / 64u));
                }
            // 扩展边界后做可分离高斯滤波，发光字形不会被原包围盒裁掉。
            // Pad before separable Gaussian filtering so glow is not clipped by the original glyph box.
            if (font.blur)
            {
                const int radius = font.blur, oldWidth = g.width, oldHeight = g.height;
                g.width += radius * 2;
                g.height += radius * 2;
                g.x -= radius;
                g.y -= radius;
                std::vector<float> source(size_t(g.width) * g.height), horizontal(source.size());
                for (int y = 0; y < oldHeight; ++y)
                    for (int x = 0; x < oldWidth; ++x)
                        source[size_t(y + radius) * g.width + x + radius] = rgba[(size_t(y) * oldWidth + x) * 4 + 3];
                std::vector<float> weights(size_t(radius) * 2 + 1);
                float total = 0;
                const float sigma = (std::max)(0.5f, radius * 0.5f);
                for (int n = -radius; n <= radius; ++n)
                {
                    const auto w = std::exp(-float(n * n) / (2 * sigma * sigma));
                    weights[n + radius] = w;
                    total += w;
                }
                for (auto &w : weights)
                    w /= total;
                for (int y = 0; y < g.height; ++y)
                    for (int x = 0; x < g.width; ++x)
                        for (int n = -radius; n <= radius; ++n)
                            if (x + n >= 0 && x + n < g.width)
                                horizontal[size_t(y) * g.width + x] +=
                                    source[size_t(y) * g.width + x + n] * weights[n + radius];
                rgba.assign(size_t(g.width) * g.height * 4, 255);
                for (int y = 0; y < g.height; ++y)
                    for (int x = 0; x < g.width; ++x)
                    {
                        float coverage = 0;
                        for (int n = -radius; n <= radius; ++n)
                            if (y + n >= 0 && y + n < g.height)
                                coverage += horizontal[size_t(y + n) * g.width + x] * weights[n + radius];
                        rgba[(size_t(y) * g.width + x) * 4 + 3] =
                            uint8_t((std::clamp)(std::lround(coverage), 0l, 255l));
                    }
            }
            if (font.scanlines)
                for (int y = 0; y < g.height; ++y)
                    if (y % font.scanlines)
                        for (int x = 0; x < g.width; ++x)
                            rgba[(size_t(y) * g.width + x) * 4 + 3] /= 2;
            if (g.width + 2 > GlyphAtlasSide || g.height + 2 > GlyphAtlasSide)
            {
                // 超大字形保留独立纹理路径，不限制原有字体大小。
                // Keep oversized glyphs on standalone textures without restricting font sizes.
                auto result = canvas->Texture(context, &g.texture, g.width, g.height, rgba.data(), 1);
                if (result != BlueUIResult::Ok)
                    return result;
            }
            else
            {
                GlyphAtlas *page = font.atlases.empty() ? nullptr : font.atlases.back().get();
                if (page && page->nextX + g.width + 1 > GlyphAtlasSide)
                {
                    page->nextX = 1;
                    page->nextY += page->rowHeight;
                    page->rowHeight = 0;
                }
                if (!page || page->nextY + g.height + 1 > GlyphAtlasSide)
                {
                    font.atlases.push_back(std::make_unique<GlyphAtlas>());
                    page = font.atlases.back().get();
                }
                const int x = page->nextX, y = page->nextY;
                for (int row = 0; row < g.height; ++row)
                    std::copy_n(rgba.data() + size_t(row) * g.width * 4, size_t(g.width) * 4,
                                page->pixels.data() + (size_t(y + row) * GlyphAtlasSide + x) * 4);
                g.atlas = page;
                g.u0 = float(x) / GlyphAtlasSide;
                g.v0 = float(y) / GlyphAtlasSide;
                g.u1 = float(x + g.width) / GlyphAtlasSide;
                g.v1 = float(y + g.height) / GlyphAtlasSide;
                page->nextX += g.width + 2;
                page->rowHeight = (std::max)(page->rowHeight, g.height + 2);
                page->dirty = true;
            }
        }
        *output = &font.glyphs.emplace(ch, g).first->second;
        return BlueUIResult::Ok;
    }
};
template <class F> BlueUIResult Use(void *value, F fn)
{
    if (!value)
        return BlueUIResult::InvalidArgument;
    auto &s = *static_cast<Surface *>(value);
    if (s.owner != std::this_thread::get_id())
        return BlueUIResult::WrongThread;
    try
    {
        return fn(s);
    }
    catch (...)
    {
        return BlueUIResult::Failed;
    }
}
uint32_t ApplyAlpha(uint32_t color, float alpha)
{
    return (color & 0x00ffffffu) | (uint32_t(std::lround(float(color >> 24) * alpha)) << 24);
}
BlueUIResult DrawPolygon(Surface &s, uint32_t texture, const BlueUIVertex *input, uint32_t count, uint32_t additive)
{
    if (!input || count < 3 || count > 65535)
        return BlueUIResult::InvalidArgument;
    const auto state = s.stack.back();
    const auto shifted = [](int32_t a, int32_t b) {
        return int32_t((std::clamp)(int64_t(a) + b, int64_t(INT32_MIN), int64_t(INT32_MAX)));
    };
    const auto view = s.Viewport();
    BlueUIRect clip = state.unclipped
                          ? view
                          : BlueUIRect{shifted(state.clip.left, view.left), shifted(state.clip.top, view.top),
                                       shifted(state.clip.right, view.left), shifted(state.clip.bottom, view.top)};
    clip.left = (std::max)(clip.left, view.left);
    clip.top = (std::max)(clip.top, view.top);
    clip.right = (std::min)(clip.right, view.right);
    clip.bottom = (std::min)(clip.bottom, view.bottom);
    clip.right = (std::max)(clip.left, clip.right);
    clip.bottom = (std::max)(clip.top, clip.bottom);
    std::vector<BlueUIVertex> vertices(input, input + count);
    for (auto &v : vertices)
    {
        v.x += float(state.x) + view.left;
        v.y += float(state.y) + view.top;
        v.rgba = ApplyAlpha(v.rgba, s.alpha);
    }
    // 二维凸多边形使用三角扇；凹多边形由调用者预先拆分。
    // Convex 2D polygons use a triangle fan; callers must split concave polygons.
    std::vector<uint32_t> indices;
    indices.reserve(size_t(count - 2) * 3);
    for (uint32_t i = 1; i + 1 < count; ++i)
    {
        indices.push_back(0);
        indices.push_back(i);
        indices.push_back(i + 1);
    }
    return s.canvas->Draw(s.context, texture ? texture : s.white, vertices.data(), count, indices.data(),
                          uint32_t(indices.size()), clip, additive);
}
BlueUIResult __cdecl Create(const BlueUICanvasAPI *canvas, uint64_t context, void **output)
{
    if (!canvas || canvas->version != 1 || canvas->size != sizeof(*canvas) || !output)
        return BlueUIResult::InvalidArgument;
    *output = nullptr;
    try
    {
        auto s = std::make_unique<Surface>();
        s->canvas = canvas;
        s->context = context;
        s->dc = CreateCompatibleDC(nullptr);
        if (!s->dc)
            return BlueUIResult::Failed;
        const uint8_t white[4]{255, 255, 255, 255};
        auto result = canvas->Texture(context, &s->white, 1, 1, white, 0);
        if (result != BlueUIResult::Ok)
            return result;
        *output = s.release();
        return BlueUIResult::Ok;
    }
    catch (...)
    {
        return BlueUIResult::Failed;
    }
}
BlueUIResult __cdecl Destroy(void *value)
{
    if (!value)
        return BlueUIResult::InvalidArgument;
    auto *s = static_cast<Surface *>(value);
    if (s->owner != std::this_thread::get_id())
        return BlueUIResult::WrongThread;
    delete s;
    return BlueUIResult::Ok;
}
BlueUIResult __cdecl Push(void *value, int32_t x, int32_t y, BlueUIRect clip)
{
    return Use(value, [&](Surface &s) {
        if (s.stack.size() >= 1024)
            return BlueUIResult::Failed;
        s.stack.push_back({x, y, clip, s.stack.back().unclipped});
        return BlueUIResult::Ok;
    });
}
BlueUIResult __cdecl Pop(void *value)
{
    return Use(value, [](Surface &s) {
        if (s.stack.size() == 1)
            return BlueUIResult::InvalidArgument;
        s.stack.pop_back();
        return BlueUIResult::Ok;
    });
}
BlueUIResult __cdecl Alpha(void *value, float alpha)
{
    return Use(value, [&](Surface &s) {
        if (!std::isfinite(alpha) || alpha < 0 || alpha > 1)
            return BlueUIResult::InvalidArgument;
        s.alpha = alpha;
        return BlueUIResult::Ok;
    });
}
BlueUIResult __cdecl Polygon(void *value, uint32_t texture, const BlueUIVertex *vertices, uint32_t count,
                             uint32_t additive)
{
    return Use(value, [&](Surface &s) { return DrawPolygon(s, texture, vertices, count, additive); });
}
BlueUIResult __cdecl Line(void *value, uint32_t texture, const BlueUIVertex *a, const BlueUIVertex *b)
{
    return Use(value, [&](Surface &s) {
        if (!a || !b)
            return BlueUIResult::InvalidArgument;
        const float dx = b->x - a->x, dy = b->y - a->y, length = std::hypot(dx, dy);
        if (!std::isfinite(length))
            return BlueUIResult::InvalidArgument;
        if (length <= 0)
            return BlueUIResult::Ok;
        const float nx = -dy * 0.5f / length, ny = dx * 0.5f / length;
        BlueUIVertex v[4]{*a, *b, *b, *a};
        v[0].x += nx;
        v[0].y += ny;
        v[1].x += nx;
        v[1].y += ny;
        v[2].x -= nx;
        v[2].y -= ny;
        v[3].x -= nx;
        v[3].y -= ny;
        return DrawPolygon(s, texture, v, 4, 0);
    });
}
BlueUIResult __cdecl SetFont(void *value, uint32_t *id, const wchar_t *face, int32_t tall, int32_t weight,
                             uint32_t flags)
{
    return Use(value, [&](Surface &s) {
        if (!id || !face || !*face || tall < 1 || tall > 512 || weight < 0 || weight > 1000)
            return BlueUIResult::InvalidArgument;
        // 阴影与描边通过真实字形覆盖率绘制；模糊和位图字体另外实现。
        // Shadow and outline use actual glyph coverage; blur and bitmap fonts require separate
        // implementations.
        if (flags & ~(BlueUIFontItalic | BlueUIFontUnderline | BlueUIFontStrikeout | BlueUIFontSymbol |
                      BlueUIFontAntialias | BlueUIFontShadow | BlueUIFontOutline))
            return BlueUIResult::Unsupported;
        if (*id && !s.fonts.contains(*id))
            return BlueUIResult::InvalidHandle;
        if (!*id && s.nextFont == UINT32_MAX)
            return BlueUIResult::Failed;
        auto font = std::make_unique<Font>();
        font->flags = flags;
        font->tall = tall;
        font->weight = weight;
        // tall 是像素行高；负值会变成字身高度，使实际行高超出控件布局。
        // tall is a pixel cell height; a negative value requests em height and enlarges the layout line.
        font->handle = CreateFontW(
            tall, 0, 0, 0, weight, flags & BlueUIFontItalic, flags & BlueUIFontUnderline, flags & BlueUIFontStrikeout,
            flags & BlueUIFontSymbol ? SYMBOL_CHARSET : DEFAULT_CHARSET, OUT_TT_PRECIS, CLIP_DEFAULT_PRECIS,
            flags & BlueUIFontAntialias ? ANTIALIASED_QUALITY : NONANTIALIASED_QUALITY, DEFAULT_PITCH, face);
        if (!font->handle)
            return BlueUIResult::Failed;
        const auto n = *id ? *id : s.nextFont++;
        if (auto old = s.fonts.find(n); old != s.fonts.end())
        {
            for (auto &[ch, glyph] : old->second->glyphs)
                if (glyph.texture)
                    s.canvas->RemoveTexture(s.context, glyph.texture);
            for (auto &atlas : old->second->atlases)
                if (atlas->texture)
                    s.canvas->RemoveTexture(s.context, atlas->texture);
        }
        s.fonts[n] = std::move(font);
        *id = n;
        return BlueUIResult::Ok;
    });
}
BlueUIResult __cdecl Measure(void *value, uint32_t font, uint32_t ch, BlueUIFontMetrics *output)
{
    return Use(value, [&](Surface &s) {
        if (!output)
            return BlueUIResult::InvalidArgument;
        Glyph *glyph = nullptr;
        auto result = s.LoadGlyph(font, ch, &glyph);
        if (result == BlueUIResult::Ok)
            *output = glyph->metrics;
        return result;
    });
}
BlueUIResult __cdecl Text(void *value, uint32_t font, const wchar_t *text, uint32_t length, float *x, float *y,
                          uint32_t color, uint32_t additive)
{
    return Use(value, [&](Surface &s) {
        if (!text || !x || !y || length > 100000)
            return BlueUIResult::InvalidArgument;
        float penX = *x, penY = *y;
        const float startX = penX;
        for (uint32_t i = 0; i < length; ++i)
        {
            Glyph *glyph = nullptr;
            auto result = s.LoadGlyph(font, text[i] == L'\n' ? L' ' : text[i], &glyph);
            if (result != BlueUIResult::Ok)
                return result;
            if (text[i] == L'\n')
            {
                penX = startX;
                penY += glyph->metrics.tall;
                continue;
            }
            uint32_t glyphTexture = glyph->texture;
            if (glyph->atlas)
            {
                auto &page = *glyph->atlas;
                // 测量只填 CPU 图集；绘制时才上传，避免每测量一个字形就复制整页。
                // Measurement only packs CPU pixels; upload dirty pages lazily when drawing.
                if (page.dirty)
                {
                    result = s.canvas->Texture(s.context, &page.texture, GlyphAtlasSide, GlyphAtlasSide,
                                               page.pixels.data(), 1);
                    if (result != BlueUIResult::Ok)
                        return result;
                    page.dirty = false;
                }
                glyphTexture = page.texture;
            }
            if (glyphTexture)
            {
                const float l = penX + glyph->x, t = penY + glyph->y, r = l + glyph->width, b = t + glyph->height;
                BlueUIVertex vertices[4]{{l, t, glyph->u0, glyph->v0, color},
                                         {r, t, glyph->u1, glyph->v0, color},
                                         {r, b, glyph->u1, glyph->v1, color},
                                         {l, b, glyph->u0, glyph->v1, color}};
                const auto style = s.fonts.at(font)->flags;
                if (style & (BlueUIFontShadow | BlueUIFontOutline))
                {
                    for (int dy = -1; dy <= 1; ++dy)
                        for (int dx = -1; dx <= 1; ++dx)
                        {
                            if ((!dx && !dy) || (!(style & BlueUIFontOutline) && (dx != 1 || dy != 1)))
                                continue;
                            BlueUIVertex effect[4];
                            for (int k = 0; k < 4; ++k)
                            {
                                effect[k] = vertices[k];
                                effect[k].x += dx;
                                effect[k].y += dy;
                                effect[k].rgba = color & 0xff000000u;
                            }
                            result = DrawPolygon(s, glyphTexture, effect, 4, 0);
                            if (result != BlueUIResult::Ok)
                                return result;
                        }
                }
                result = DrawPolygon(s, glyphTexture, vertices, 4, additive);
                if (result != BlueUIResult::Ok)
                    return result;
            }
            const auto style = s.fonts.at(font)->flags;
            const auto next = i + 1 < length && text[i + 1] != L'\n' ? uint32_t(text[i + 1]) : 0;
            const float advance = float(glyph->metrics.a + glyph->metrics.b + glyph->metrics.c +
                                        s.PairAdjustment(*s.fonts.at(font), text[i], next));
            // 字形轮廓不包含下划线/删除线，必须额外生成几何。
            // Glyph outlines do not contain underline/strikeout; generate their geometry explicitly.
            for (uint32_t flag : {uint32_t(BlueUIFontUnderline), uint32_t(BlueUIFontStrikeout)})
                if (style & flag)
                {
                    const float top = penY + (flag == BlueUIFontUnderline ? glyph->metrics.ascent + 1.0f
                                                                          : glyph->metrics.ascent * 0.5f);
                    const BlueUIVertex line[4]{{penX, top, 0, 0, color},
                                               {penX + advance, top, 1, 0, color},
                                               {penX + advance, top + 1, 1, 1, color},
                                               {penX, top + 1, 0, 1, color}};
                    result = DrawPolygon(s, 0, line, 4, additive);
                    if (result != BlueUIResult::Ok)
                        return result;
                }
            penX += advance;
        }
        *x = penX;
        *y = penY;
        return BlueUIResult::Ok;
    });
}
BlueUIResult __cdecl SetFactory(BlueUIFactory value)
{
    factory.store(value);
    return BlueUIResult::Ok;
}
BlueUIResult __cdecl Viewport(void *value, uint32_t operation, BlueUIRect *rect)
{
    return Use(value, [&](Surface &s) {
        if (!rect || operation > 3)
            return BlueUIResult::InvalidArgument;
        if (!operation)
        {
            *rect = s.Viewport();
            return BlueUIResult::Ok;
        }
        if (operation == 3)
        {
            if (s.viewports.empty())
                return BlueUIResult::InvalidArgument;
            const auto last = s.viewports.back();
            s.viewports.pop_back();
            s.viewport = last.first;
            s.viewportSet = last.second;
            return BlueUIResult::Ok;
        }
        if (rect->left < 0 || rect->top < 0 || rect->right <= rect->left || rect->bottom <= rect->top ||
            rect->right > 65535 || rect->bottom > 65535)
            return BlueUIResult::InvalidArgument;
        if (operation == 2)
        {
            if (s.viewports.size() >= 1024)
                return BlueUIResult::Failed;
            s.viewports.emplace_back(s.viewport, s.viewportSet);
        }
        s.viewport = *rect;
        s.viewportSet = true;
        return BlueUIResult::Ok;
    });
}
BlueUIResult __cdecl Clip(void *value, uint32_t operation, BlueUIRect *rect, uint32_t *disabled)
{
    return Use(value, [&](Surface &s) {
        if (!rect || !disabled || operation > 2)
            return BlueUIResult::InvalidArgument;
        auto &state = s.stack.back();
        if (!operation)
        {
            *rect = state.clip;
            *disabled = state.unclipped ? 1u : 0u;
        }
        else if (operation == 1)
        {
            if (rect->right < rect->left || rect->bottom < rect->top)
                return BlueUIResult::InvalidArgument;
            state.clip = *rect;
        }
        else
        {
            if (*disabled > 1)
                return BlueUIResult::InvalidArgument;
            state.unclipped = *disabled != 0;
        }
        return BlueUIResult::Ok;
    });
}
BlueUIResult __cdecl FontFile(void *value, const uint8_t *bytes, uint32_t count, uint32_t *faces)
{
    return Use(value, [&](Surface &s) {
        if (!bytes || !count || count > 64 * 1024 * 1024 || !faces)
            return BlueUIResult::InvalidArgument;
        for (const auto &file : s.fontFiles)
            if (file.bytes.size() == count && std::equal(file.bytes.begin(), file.bytes.end(), bytes))
            {
                *faces = file.faces;
                return BlueUIResult::Ok;
            }
        Surface::FontFile file{};
        file.bytes.assign(bytes, bytes + count);
        DWORD loaded = 0;
        file.handle = AddFontMemResourceEx(file.bytes.data(), count, nullptr, &loaded);
        if (!file.handle)
            return BlueUIResult::Failed;
        file.faces = loaded;
        try
        {
            s.fontFiles.push_back(std::move(file));
        }
        catch (...)
        {
            RemoveFontMemResourceEx(file.handle);
            throw;
        }
        *faces = loaded;
        return BlueUIResult::Ok;
    });
}
BlueUIResult __cdecl FontEffects(void *value, uint32_t font, int32_t blur, int32_t scanlines)
{
    return Use(value, [&](Surface &s) {
        if (blur < 0 || blur > 16 || scanlines < 0 || scanlines > 32)
            return BlueUIResult::InvalidArgument;
        auto found = s.fonts.find(font);
        if (found == s.fonts.end())
            return BlueUIResult::InvalidHandle;
        auto &f = *found->second;
        if (f.blur == blur && f.scanlines == scanlines)
            return BlueUIResult::Ok;
        for (auto &[ch, glyph] : f.glyphs)
            if (glyph.texture)
                s.canvas->RemoveTexture(s.context, glyph.texture);
        for (auto &atlas : f.atlases)
            if (atlas->texture)
                s.canvas->RemoveTexture(s.context, atlas->texture);
        f.glyphs.clear();
        f.atlases.clear();
        f.blur = blur;
        f.scanlines = scanlines;
        return BlueUIResult::Ok;
    });
}
BlueUIResult __cdecl TextBox(void *value, uint32_t font, const wchar_t *text, uint32_t length, float x, float y,
                             float width, float height, uint32_t color, uint32_t additive, uint32_t draw,
                             int32_t *outputHeight)
{
    return Use(value, [&](Surface &s) {
        if (!text || length > 1048576 || !outputHeight || !std::isfinite(x) || !std::isfinite(y) ||
            std::abs(x) > 65535 || std::abs(y) > 65535 || !std::isfinite(width) || !std::isfinite(height) ||
            width <= 0 || height <= 0 || width > 65535 || height > 65535 || draw > 1 || additive > 1)
            return BlueUIResult::InvalidArgument;
        Glyph *space = nullptr;
        auto result = s.LoadGlyph(font, L' ', &space);
        if (result != BlueUIResult::Ok)
            return result;
        struct Run
        {
            uint32_t begin, count;
        };
        std::vector<Run> lines;
        uint32_t start = 0, cursor = 0, lastBreak = UINT32_MAX;
        float advance = 0;
        while (cursor < length)
        {
            const auto ch = text[cursor];
            if (ch == L'\r')
            {
                ++cursor;
                continue;
            }
            if (ch == L'\n')
            {
                lines.push_back({start, cursor - start});
                start = ++cursor;
                advance = 0;
                lastBreak = UINT32_MAX;
                continue;
            }
            Glyph *glyph = nullptr;
            result = s.LoadGlyph(font, uint32_t(ch), &glyph);
            if (result != BlueUIResult::Ok)
                return result;
            const auto next = cursor + 1 < length && text[cursor + 1] != L'\n' ? uint32_t(text[cursor + 1]) : 0;
            const auto widthOfGlyph = float(glyph->metrics.a + glyph->metrics.b + glyph->metrics.c +
                                            s.PairAdjustment(*s.fonts.at(font), ch, next));
            if (advance + widthOfGlyph > width && cursor > start)
            {
                const auto end = lastBreak != UINT32_MAX && lastBreak > start ? lastBreak : cursor;
                lines.push_back({start, end - start});
                start = end;
                if (lastBreak != UINT32_MAX && lastBreak > start)
                    start = lastBreak;
                while (start < length && (text[start] == L' ' || text[start] == L'\t'))
                    ++start;
                cursor = start;
                advance = 0;
                lastBreak = UINT32_MAX;
                continue;
            }
            advance += widthOfGlyph;
            if (ch == L' ' || ch == L'\t')
                lastBreak = cursor;
            ++cursor;
        }
        lines.push_back({start, length - start});
        const int tall = (std::max)(1, space->metrics.tall);
        *outputHeight = int32_t(lines.size() * size_t(tall));
        if (!draw)
            return BlueUIResult::Ok;
        const auto previous = s.stack.back();
        struct Restore
        {
            State &target;
            State value;
            ~Restore()
            {
                target = value;
            }
        } restore{s.stack.back(), previous};
        const auto add = [](int32_t a, int32_t b) {
            return int32_t((std::clamp)(int64_t(a) + b, int64_t(INT32_MIN), int64_t(INT32_MAX)));
        };
        s.stack.back().unclipped = false;
        auto &clip = s.stack.back().clip;
        clip.left = (std::max)(clip.left, add(previous.x, int32_t(std::floor(x))));
        clip.top = (std::max)(clip.top, add(previous.y, int32_t(std::floor(y))));
        clip.right = (std::min)(clip.right, add(previous.x, int32_t(std::ceil(x + width))));
        clip.bottom = (std::min)(clip.bottom, add(previous.y, int32_t(std::ceil(y + height))));
        clip.right = (std::max)(clip.left, clip.right);
        clip.bottom = (std::max)(clip.top, clip.bottom);
        float penY = y;
        for (const auto &line : lines)
        {
            if (penY >= y + height)
                break;
            float penX = x;
            auto pen = penY;
            result = Text(value, font, text + line.begin, line.count, &penX, &pen, color, additive);
            if (result != BlueUIResult::Ok)
                return result;
            penY += tall;
        }
        return BlueUIResult::Ok;
    });
}
BlueUIResult __cdecl FontAdvance(void *value, uint32_t font, uint32_t character, uint32_t before, uint32_t after,
                                 float *advance, float *bearing)
{
    return Use(value, [&](Surface &s) {
        if (!advance || !bearing || before > 0xffff || after > 0xffff)
            return BlueUIResult::InvalidArgument;
        *advance = *bearing = 0;
        Glyph *glyph = nullptr;
        const auto result = s.LoadGlyph(font, character, &glyph);
        if (result != BlueUIResult::Ok)
            return result;
        *bearing = float(glyph->metrics.a);
        *advance = float(glyph->metrics.a + glyph->metrics.b + glyph->metrics.c +
                         s.PairAdjustment(*s.fonts.at(font), character, after));
        return BlueUIResult::Ok;
    });
}
BlueUIResult __cdecl ReadGlyph(void *value,uint32_t font,uint32_t character,BlueUIGlyphQuad *output)
{
    return Use(value,[&](Surface &s){
        if(!output||output->size!=sizeof(*output))return BlueUIResult::InvalidArgument;
        Glyph *glyph=nullptr;auto result=s.LoadGlyph(font,character,&glyph);if(result!=BlueUIResult::Ok)return result;
        uint32_t texture=glyph->texture;
        if(glyph->atlas){auto &page=*glyph->atlas;if(page.dirty){result=s.canvas->Texture(s.context,&page.texture,GlyphAtlasSide,GlyphAtlasSide,page.pixels.data(),1);if(result!=BlueUIResult::Ok)return result;page.dirty=false;}texture=page.texture;}
        *output={sizeof(*output),texture,glyph->metrics,float(glyph->x),float(glyph->y),float(glyph->x+glyph->width),float(glyph->y+glyph->height),glyph->u0,glyph->v0,glyph->u1,glyph->v1};
        return BlueUIResult::Ok;
    });
}
const BlueUIGlyphAPI glyphAPI{1,sizeof(BlueUIGlyphAPI),ReadGlyph};
const BlueUIFontAPI fontAPI{1, sizeof(BlueUIFontAPI), FontAdvance};
const BlueUISurfaceExtrasAPI extras{1, sizeof(extras), Viewport, Clip, FontFile, FontEffects, TextBox};
const BlueUISurfaceAPI api{
    1, sizeof(BlueUISurfaceAPI), Create, Destroy, Push, Pop, Alpha, Polygon, Line, SetFont, Measure, Text, SetFactory};
} // namespace
extern "C" __declspec(dllexport)
const BlueUISurfaceExtrasAPI *__cdecl BlueSurface_GetExtrasAPI(uint32_t version, uint32_t size)
{
    return version == 1 && size == sizeof(extras) ? &extras : nullptr;
}
extern "C" __declspec(dllexport) const BlueUISurfaceAPI *__cdecl BlueSurface_GetAPI(uint32_t version, uint32_t size)
{
    return version == 1 && size == sizeof(api) ? &api : nullptr;
}
extern "C" __declspec(dllexport) void *__cdecl CreateInterface(const char *name, int *code)
{
    auto fn = factory.load();
    if (!name || !fn)
    {
        if (code)
            *code = 1;
        return nullptr;
    }
    return fn(name, code);
}

extern "C" __declspec(dllexport) const BlueUIFontAPI *__cdecl BlueSurface_GetFontAPI(uint32_t version, uint32_t size)
{
    return version == 1 && size == sizeof(fontAPI) ? &fontAPI : nullptr;
}
extern "C" __declspec(dllexport) const BlueUIGlyphAPI *__cdecl BlueSurface_GetGlyphAPI(uint32_t version,uint32_t size)
{
    return version==1&&size==sizeof(glyphAPI)?&glyphAPI:nullptr;
}
