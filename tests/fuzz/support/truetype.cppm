// imlui.fuzz.truetype: reads a font with stb_truetype the way ImGui's loader does (imgui_draw.cpp,
// ImGui_ImplStbTrueType_*), and the layers of its color glyphs the way imlui's color font loader does
// (imlui.theme.color_font), for the `font` fuzz target. Its own copy of stb_truetype (ImGui compiles its copy static
// into imgui_draw.cpp), the same version, with STBTT_assert aborting like ImGui's IM_ASSERT does in imlui.
module;

#include <stdlib.h> // abort, for STBTT_assert

#define STBTT_STATIC
#define STB_TRUETYPE_IMPLEMENTATION
#define STBTT_assert(x)                                                                                                \
    do {                                                                                                               \
        if (!(x)) abort();                                                                                             \
    } while (0)
#include "imstb_truetype.h"

export module imlui.fuzz.truetype;

import std;

import imlui.theme.color_tables;
import imlui.theme.font_check;

export namespace imlui::fuzz {

/// Does with font `bytes` what ImGui does with a font checkFont() accepted: FontSrcInit (stbtt_GetFontOffsetForIndex,
/// stbtt_InitFont, the scale), FontBakedInit (the vertical metrics), FontSrcContainsGlyph and FontBakedLoadGlyph
/// (stbtt_FindGlyphIndex for every code point an ImWchar holds, up to imlui::lastCodepoint; for a glyph other than 0,
/// its box and horizontal metrics, and its bitmap: stbtt_MakeGlyphBitmapSubpixelPrefilter with 2x horizontal
/// oversampling, at a size from 4 to 64px picked by the input's length). Those glyphs are the ones checkFont() checks,
/// and ImGui reaches no other: glyph 0 (a code point the font lacks) it never loads. Aborts when stb_truetype fails to
/// load the font, asserts, or maps a code point to a glyph the font doesn't have, or when ImGui would refuse a glyph's
/// bitmap size: checkFont() promises none of that happens. To keep each run short, it decodes the outline of every
/// glyph found that ImGui would rasterize (stbtt_GetGlyphShape, up to 8192 glyphs) but rasterizes only up to 64 of
/// them, spread over the font. The layers of the color glyphs found (ColorTables) are found too, as the color loader
/// reaches them: their boxes, outlines and bitmaps as the others', without the oversampling (the loader has none).
void readFontLikeImGui(std::span<const std::byte> bytes);

} // namespace imlui::fuzz

module :private;

namespace imlui::fuzz {

void readFontLikeImGui(std::span<const std::byte> bytes) {
    const auto* data = reinterpret_cast<const unsigned char*>(bytes.data());
    const int offset = stbtt_GetFontOffsetForIndex(data, 0);
    if (offset < 0) std::abort();
    stbtt_fontinfo font{};
    if (!stbtt_InitFont(&font, data, offset)) std::abort();
    // ImGui's ScaleFactor (FontSrcInit) times the font size.
    const int size = 4 + static_cast<int>(bytes.size() % 61);
    const float scale = stbtt_ScaleForPixelHeight(&font, 1.0f) * static_cast<float>(size);
    if (!std::isfinite(scale)) std::abort();
    int ascent = 0, descent = 0, lineGap = 0;
    stbtt_GetFontVMetrics(&font, &ascent, &descent, &lineGap);

    const auto glyphs = static_cast<std::size_t>(std::max(font.numGlyphs, 0));
    const auto loadGlyph = [&](int glyph) {
        int x0 = 0, y0 = 0, x1 = 0, y1 = 0, advance = 0, lsb = 0;
        stbtt_GetGlyphBitmapBoxSubpixel(&font, glyph, scale, scale, 0, 0, &x0, &y0, &x1, &y1);
        stbtt_GetGlyphHMetrics(&font, glyph, &advance, &lsb);
    };
    // All the code points ImGui asks a font for. It loads nothing for glyph 0 (FontBakedLoadGlyph returns false), so
    // the glyphs found are all it ever reaches (glyph 0 included, as a part of a composite one).
    std::vector<bool> loaded(glyphs);
    std::vector<int> found;
    // Only these two formats map anything beyond U+FFFF, and a million lookups more would slow every other input.
    const int format = font.data[font.index_map + 1];
    const int last = format == 12 || format == 13 ? imlui::lastCodepoint : 0xFFFF;
    for (int codepoint = 0; codepoint <= last; ++codepoint) {
        const int glyph = stbtt_FindGlyphIndex(&font, codepoint);
        if (glyph < 0 || glyph >= font.numGlyphs) std::abort();
        if (glyph == 0 || loaded[static_cast<std::size_t>(glyph)]) continue;
        loaded[static_cast<std::size_t>(glyph)] = true;
        found.push_back(glyph);
        loadGlyph(glyph);
    }
    // checkFont() accepted the font, so its color tables read.
    const auto colors = imlui::ColorTables::read(bytes);
    if (!colors) std::abort();
    std::vector<int> layers;
    for (const int glyph : found)
        for (const imlui::ColorLayer& layer : colors->layersOf(glyph)) {
            if (layer.glyph < 0 || layer.glyph >= font.numGlyphs) std::abort();
            if (layer.palette != imlui::foregroundColor && !colors->color(layer.palette)) std::abort();
            layers.push_back(layer.glyph);
        }
    std::ranges::sort(layers);
    layers.erase(std::ranges::unique(layers).begin(), layers.end());
    for (const int glyph : layers) {
        if (loaded[static_cast<std::size_t>(glyph)]) continue;
        loaded[static_cast<std::size_t>(glyph)] = true;
        loadGlyph(glyph);
    }

    // The outline of every glyph found that ImGui rasterizes, as stbtt_MakeGlyphBitmap* decodes it. Not those whose
    // box is 0 wide or high at 0: ImGui never rasterizes them, and checkFont() lets their outline make stb_truetype
    // read one vertex past its array (placeholders, a lone point off the curve, as in Calibri).
    for (std::size_t i = 0; i < std::min<std::size_t>(found.size(), 8192); ++i) {
        int x0 = 0, y0 = 0, x1 = 0, y1 = 0;
        stbtt_GetGlyphBox(&font, found[i], &x0, &y0, &x1, &y1);
        if ((x0 == 0 && x1 == 0) || (y0 == 0 && y1 == 0)) continue;
        stbtt_vertex* vertices = nullptr;
        static_cast<void>(stbtt_GetGlyphShape(&font, found[i], &vertices));
        stbtt_FreeShape(&font, vertices);
    }

    // The color loader's bitmaps of the layers: each at its own box (stbtt_GetGlyphBitmapBox, stbtt_MakeGlyphBitmap),
    // where that covers a pixel, as ImGui's loader decides; up to 64 of them.
    std::vector<unsigned char> layerPixels;
    const std::size_t layerStep = std::max<std::size_t>(1, layers.size() / 64);
    for (std::size_t i = 0; i < layers.size(); i += layerStep) {
        int x0 = 0, y0 = 0, x1 = 0, y1 = 0;
        stbtt_GetGlyphBitmapBox(&font, layers[i], scale, scale, &x0, &y0, &x1, &y1);
        if (x0 >= x1 || y0 >= y1) continue;
        const int w = x1 - x0, h = y1 - y0;
        if (!imlui::fitsAtlas(w - 4, h - 4, size)) std::abort();
        layerPixels.assign(static_cast<std::size_t>(w) * static_cast<std::size_t>(h), 0);
        stbtt_MakeGlyphBitmap(&font, layerPixels.data(), w, h, w, scale, scale, layers[i]);
    }

    // FontBakedLoadGlyph's bitmap, for a spread of the glyphs found (the offset varies with the input).
    constexpr int oversampleH = 2, oversampleV = 1;
    constexpr std::size_t maxRasterized = 64;
    std::vector<unsigned char> pixels;
    const std::size_t step = std::max<std::size_t>(1, found.size() / maxRasterized);
    for (std::size_t i = bytes.size() % step; i < found.size(); i += step) {
        const int glyph = found[i];
        const float scaleX = scale * oversampleH, scaleY = scale * oversampleV;
        int x0 = 0, y0 = 0, x1 = 0, y1 = 0;
        stbtt_GetGlyphBitmapBoxSubpixel(&font, glyph, scaleX, scaleY, 0, 0, &x0, &y0, &x1, &y1);
        if (x0 == x1 || y0 == y1) continue; // ImGui's is_visible
        const int w = x1 - x0 + oversampleH - 1, h = y1 - y0 + oversampleV - 1;
        // ImGui asserts on a size <= 0 (an inverted box) and on one its atlas can't hold: checkFont() accepts only
        // glyphs that fit it by the font's units, so by pixels too, less the pixels the edges and the oversampling
        // round up to (at most 3 a side, and one for the scale's own rounding). Both sides in oversampled pixels.
        constexpr int rounding = 4;
        if (w <= 0 || h <= 0 || !imlui::fitsAtlas(w - rounding, oversampleH * (h - rounding), oversampleH * size))
            std::abort();
        pixels.assign(static_cast<std::size_t>(w) * static_cast<std::size_t>(h), 0);
        float subX = 0, subY = 0;
        stbtt_MakeGlyphBitmapSubpixelPrefilter(&font, pixels.data(), w, h, w, scaleX, scaleY, 0, 0, oversampleH,
                                               oversampleV, &subX, &subY, glyph);
    }
}

} // namespace imlui::fuzz
