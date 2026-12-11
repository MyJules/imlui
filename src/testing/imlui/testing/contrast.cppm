// Text contrast as WCAG 2 measures it, read from a frame's draw data: every glyph drawn, its color and the color under
// it. Part of imlui_testing; the skin test kit (imlui.testing.skin_tests) checks each skin's text with it.
//
// How sampleText() finds the pairs, whatever drew them: a glyph is a quad of the font atlas's texture whose corners'
// texture coordinates are a baked glyph's (imgui::bakedFonts(): the font and the size that drew it come with it), so
// text tells itself from the shapes around it (a line's anti-aliased texture, an image) and from icon fonts' glyphs
// (the font is known). What a glyph was drawn over is what the frame shows at its center once no glyph is drawn: the
// frame is rasterized (imlui.testing.rasterizer) with every glyph made transparent, so a fill, a state layer, a
// gradient, a card under a dialog, whatever lies under the glyph, in any window, is composited as the GPU would. The
// glyph's color is its vertices' (alpha included, as ImGui's disabled look multiplies it), composited over that.
export module imlui.testing.contrast;

import std;

import imgui;
import imlui.color;
import imlui.testing.rasterizer;

export namespace imlui::testing {

/// WCAG 2's relative luminance of an opaque sRGB color (its alpha ignored): 0 (black) to 1 (white).
[[nodiscard]] float relativeLuminance(Color c);
/// WCAG 2's contrast ratio of two opaque colors: 1 (the same luminance) to 21 (black and white).
[[nodiscard]] float contrastRatio(Color a, Color b);
/// `fg` composited over the opaque `bg` by its alpha: the opaque color the eye sees.
[[nodiscard]] Color blendOver(Color fg, Color bg);

/// A glyph drawn in a frame and what it was drawn over.
struct TextSample {
    ImVec2 min{}, max{}; ///< the glyph's quad as drawn (clipped to its clip rect), pixels
    unsigned codepoint = 0;
    const ImFont* font = nullptr; ///< the font it was drawn with
    float pixels = 0.0f;          ///< the size it was drawn at (its baked font's)
    Color color;                  ///< its vertices' color, alpha included
    Color background;             ///< the frame's pixel at its center with no glyph drawn
    /// What the eye sees of the glyph: `color` over `background`.
    [[nodiscard]] Color seen() const;
    /// contrastRatio(seen(), background).
    [[nodiscard]] float contrast() const;
};

/// Every glyph of the current context's fonts drawn in `data` (an ImGui frame after ImGui::Render, its context
/// current), but colored ones (emoji) and those clipped away, in draw order. Rasterizes the frame once without the
/// glyphs: their vertices are made transparent for it and put back as they were. `textures`: as rasterize()'s.
[[nodiscard]] std::vector<TextSample> sampleText(ImDrawData& data, const TextureLookup& textures = {});

} // namespace imlui::testing

module :private;

namespace imlui::testing {

namespace {

float linearChannel(float c) {
    c = std::clamp(c, 0.0f, 1.0f);
    return c <= 0.04045f ? c / 12.92f : std::pow((c + 0.055f) / 1.055f, 2.4f);
}

/// A key of a glyph's place in the atlas: its top-left texture coordinates, bit for bit.
std::uint64_t glyphUvKey(float u, float v) {
    return (static_cast<std::uint64_t>(std::bit_cast<std::uint32_t>(u)) << 32) | std::bit_cast<std::uint32_t>(v);
}

/// A baked glyph: its font and size, and its bottom-right texture coordinates.
struct AtlasGlyph {
    const ImFontBaked* baked = nullptr;
    const ImFontGlyph* glyph = nullptr;
};

/// A glyph quad found in a draw list: where its first vertex is.
struct GlyphQuad {
    ImDrawList* list = nullptr;
    unsigned vertex = 0;
    std::size_t sample = 0; ///< its TextSample
};

} // namespace

float relativeLuminance(Color c) {
    return 0.2126f * linearChannel(c.r) + 0.7152f * linearChannel(c.g) + 0.0722f * linearChannel(c.b);
}

float contrastRatio(Color a, Color b) {
    const float la = relativeLuminance(a), lb = relativeLuminance(b);
    return (std::max(la, lb) + 0.05f) / (std::min(la, lb) + 0.05f);
}

Color blendOver(Color fg, Color bg) {
    const float a = std::clamp(fg.a, 0.0f, 1.0f);
    return {fg.r * a + bg.r * (1.0f - a), fg.g * a + bg.g * (1.0f - a), fg.b * a + bg.b * (1.0f - a), 1.0f};
}

Color TextSample::seen() const { return blendOver(color, background); }

float TextSample::contrast() const { return contrastRatio(seen(), background); }

std::vector<TextSample> sampleText(ImDrawData& data, const TextureLookup& textures) {
    std::vector<TextSample> out;
    ImFontAtlas* atlas = ImGui::GetIO().Fonts;
    if (!atlas) return out;
    std::unordered_map<std::uint64_t, AtlasGlyph> glyphs;
    for (const ImFontBaked* baked : imgui::bakedFonts())
        for (const ImFontGlyph& g : baked->Glyphs)
            if (g.Visible && !g.Colored) glyphs.try_emplace(glyphUvKey(g.U0, g.V0), AtlasGlyph{baked, &g});

    std::vector<GlyphQuad> quads;
    for (ImDrawList* list : data.CmdLists) {
        const auto& idx = list->IdxBuffer;
        const auto& vtx = list->VtxBuffer;
        for (const ImDrawCmd& cmd : list->CmdBuffer) {
            if (cmd.UserCallback || cmd.TexRef._TexData != atlas->TexRef._TexData) continue;
            const unsigned end = cmd.IdxOffset + cmd.ElemCount;
            for (unsigned i = cmd.IdxOffset; i + 3 <= end;) {
                // ImGui draws a glyph as one quad: four vertices, indices v, v+1, v+2, v, v+2, v+3.
                const unsigned v = cmd.VtxOffset + idx[static_cast<int>(i)];
                const bool quad = i + 6 <= end && idx[static_cast<int>(i + 1)] == idx[static_cast<int>(i)] + 1 &&
                                  idx[static_cast<int>(i + 2)] == idx[static_cast<int>(i)] + 2 &&
                                  idx[static_cast<int>(i + 3)] == idx[static_cast<int>(i)] &&
                                  idx[static_cast<int>(i + 4)] == idx[static_cast<int>(i)] + 2 &&
                                  idx[static_cast<int>(i + 5)] == idx[static_cast<int>(i)] + 3 &&
                                  v + 3 < static_cast<unsigned>(vtx.Size);
                if (!quad) {
                    i += 3;
                    continue;
                }
                i += 6;
                const ImDrawVert& a = vtx[static_cast<int>(v)];
                const ImDrawVert& c = vtx[static_cast<int>(v + 2)];
                const auto it = glyphs.find(glyphUvKey(a.uv.x, a.uv.y));
                if (it == glyphs.end() || it->second.glyph->U1 != c.uv.x || it->second.glyph->V1 != c.uv.y) continue;
                if ((a.col >> 24) == 0) continue; // transparent: nothing shows
                const ImVec2 min{std::max(a.pos.x, cmd.ClipRect.x), std::max(a.pos.y, cmd.ClipRect.y)};
                const ImVec2 max{std::min(c.pos.x, cmd.ClipRect.z), std::min(c.pos.y, cmd.ClipRect.w)};
                if (max.x - min.x < 1.0f || max.y - min.y < 1.0f) continue; // clipped away
                TextSample s;
                s.min = min;
                s.max = max;
                s.codepoint = it->second.glyph->Codepoint;
                s.font = it->second.baked->OwnerFont;
                s.pixels = it->second.baked->Size;
                s.color = Color::from(ImGui::ColorConvertU32ToFloat4(a.col));
                quads.push_back({list, v, out.size()});
                out.push_back(s);
            }
        }
    }
    if (out.empty()) return out;

    // The frame without its glyphs: their vertices transparent for the rasterizer, then as they were.
    std::vector<ImU32> saved;
    saved.reserve(quads.size() * 4);
    for (const GlyphQuad& q : quads)
        for (unsigned k = 0; k < 4; ++k) {
            ImU32& col = q.list->VtxBuffer[static_cast<int>(q.vertex + k)].col;
            saved.push_back(col);
            col &= 0x00FFFFFFu; // alpha is the top byte whatever the channel order (IM_COL32_A_SHIFT is 24)
        }
    const RasterImage image = rasterize(data, textures);
    std::size_t n = 0;
    for (const GlyphQuad& q : quads)
        for (unsigned k = 0; k < 4; ++k)
            q.list->VtxBuffer[static_cast<int>(q.vertex + k)].col = saved[n++];

    for (TextSample& s : out) {
        const float cx = ((s.min.x + s.max.x) * 0.5f - data.DisplayPos.x) * data.FramebufferScale.x;
        const float cy = ((s.min.y + s.max.y) * 0.5f - data.DisplayPos.y) * data.FramebufferScale.y;
        const int x = std::clamp(static_cast<int>(cx), 0, std::max(0, image.width - 1));
        const int y = std::clamp(static_cast<int>(cy), 0, std::max(0, image.height - 1));
        const std::size_t at =
            (static_cast<std::size_t>(y) * static_cast<std::size_t>(image.width) + static_cast<std::size_t>(x)) * 4;
        if (at + 3 < image.rgba.size())
            s.background = {static_cast<float>(image.rgba[at]) / 255.0f,
                            static_cast<float>(image.rgba[at + 1]) / 255.0f,
                            static_cast<float>(image.rgba[at + 2]) / 255.0f, 1.0f};
    }
    return out;
}

} // namespace imlui::testing
