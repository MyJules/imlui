// Drawing for the widgets: text and icons, elevation shadows and high-quality shapes (true pill radii, smooth arcs,
// pixel-snapped strokes), all culled to the clip rect.
export module imlui.draw.primitives;

import std;

import imgui;
import imlui.runtime.context_key;
import imlui.color;
import imlui.theme.dpi;
import imlui.theme.icons;
import imlui.theme.theme;
import imlui.theme.typography;
import imlui.text.shaping;
import imlui.widgets.theme_access;
import imlui.diag.cache_registry;

export namespace imlui::draw {

inline constexpr float pi = 3.14159265358979f;
/// "Unbounded" extent for text measuring and size constraints.
inline constexpr float hugeExtent = 3.4e38f;

/// Whether the rect [a, b] (with a pixel of slack for the anti-aliased fringe) overlaps the current clip rect of
/// `dl`, the rect the GPU clips its draw commands to. Geometry outside it is built and then thrown away, so the
/// drawing helpers below (shapes, text, icons, shadows) check it and draw nothing outside: a widget scrolled out of
/// view builds no vertices. An empty clip rect (an item rendered unseen) shows nothing.
[[nodiscard]] bool rectVisible(ImDrawList* dl, ImVec2 a, ImVec2 b);

[[nodiscard]] ImVec2 measure(TextStyle style, std::string_view s);
void drawText(ImDrawList* dl, TextStyle style, ImVec2 pos, Color c, std::string_view s);
/// What text in `style` that is cut ends in: the font's ellipsis, or three periods when the font's box for that glyph
/// is too small for its dots, which are drawn no larger than it (one the font library can't correct: withWholeBoxes()).
[[nodiscard]] std::string ellipsis(TextStyle style);
/// ellipsis() in font `f` at `size` pixels, for text drawn at a size no style has (a label animating between two).
[[nodiscard]] std::string ellipsis(ImFont* f, float size);
/// `s` cut to `maxWidth` pixels in `style`: unchanged when it fits, else its longest prefix (cut between code points,
/// with a shaper between clusters: text::clusterStart(); trailing spaces dropped) followed by ellipsis(). Empty when
/// not even the ellipsis fits.
[[nodiscard]] std::string fitText(TextStyle style, std::string_view s, float maxWidth);
/// fitText() in font `f` at `size` pixels: text drawn at a size between two styles' (Material's floating label, which
/// shrinks from bodyLarge to bodySmall as it moves up). The cut follows the size and the width, so while both change
/// steadily it only grows or only shrinks, without flickering; at a style's own size it is that style's fitText().
[[nodiscard]] std::string fitText(ImFont* f, float size, std::string_view s, float maxWidth);
/// How wrapLines() places a word too long for a line.
enum class LongWord {
    Cut,   ///< cut like fitText(), with an ellipsis
    Break, ///< broken where the line is full (between clusters, as fitText() cuts), the rest on the next line
};
/// `s` broken at spaces into at most `maxLines` lines of at most `maxWidth` pixels in `style` (a short label under an
/// icon): a word too long for a line is cut or broken (`longWord`), and the last line takes the rest of `s`, cut with
/// an ellipsis when it is too long. One line, `s` itself, when it fits; none for an empty `s`.
[[nodiscard]] std::vector<std::string> wrapLines(TextStyle style, std::string_view s, float maxWidth, int maxLines,
                                                 LongWord longWord = LongWord::Cut);
/// Draws `s` at `pos`, cut to `maxWidth` pixels like fitText(): a line too long for it ends in the font's ellipsis,
/// and nothing is drawn when not even the ellipsis fits. Returns the width drawn. Unlike ImGui::RenderTextEllipsis it
/// takes the style's font, not the current one.
float drawTextFit(ImDrawList* dl, TextStyle style, ImVec2 pos, float maxWidth, Color c, std::string_view s);
/// Draws `s` vertically centered on `cy`, starting at x.
void drawTextV(ImDrawList* dl, TextStyle style, float x, float cy, Color c, std::string_view s);
/// The largest icon drawIcon() draws, in pixels: a larger size is drawn at this one (ImGui rasterizes each size
/// into its font atlas, and a glyph larger than the atlas aborts).
inline constexpr float maxIconPixels = 1024.0f;
/// Draws icon `name` (a pack's own name, an alias of the theme's or a qualified "<pack>:<name>": imlui.theme.icons)
/// centered at `c`, `size` in dp. Nothing is drawn for an empty name or below a pixel (a size of 0, negative or NaN,
/// which ImGui asserts on); above maxIconPixels the icon is drawn at that size. A name no linked pack draws is a
/// placeholder box half its size, and reportMissingIcon() logs it (once, with the warnings on).
void drawIcon(ImDrawList* dl, std::string_view name, ImVec2 c, float size, Color color);
/// Top y at which to draw `style` text so that its cap height is centered on `cy`, on a whole pixel.
[[nodiscard]] float textTop(TextStyle style, float cy);
/// Multiplies the alpha of the vertices `dl` got from vertex `from` on by `alpha` (0..1): fades what was drawn since,
/// explicit colors included, which ImGui's style alpha leaves alone (a snackbar's fade).
void fadeVertices(ImDrawList* dl, int from, float alpha);
/// Soft elevation shadow behind the rect [a, b]. `level` 0 = none.
void drawShadow(ImDrawList* dl, ImVec2 a, ImVec2 b, float rounding, float level);
/// How far drawShadow() at `level` reaches past its rect, pixels: x left, y top, z right, w bottom (0 where it stays
/// inside). A skin's drawOutset() declares it.
[[nodiscard]] ImVec4 shadowReach(float level);

// Shapes. Use these instead of ImDrawList::AddRect*/AddCircle* for Material shapes. Unlike ImGui's, they
// - use the true radius, clamped only to half the side it spans (so radius >= h/2 is an exact pill),
// - tessellate arcs by their length in pixels (about one segment per 2px), so curves stay smooth at any scale,
// - snap rects to whole pixels; strokes are whole pixels wide and lie inside the shape, so they stay crisp.
// Sizes are pixels (dp-scaled by the caller). `corners` takes ImDrawFlags_Round* flags.

/// Fills the rect [a, b] with rounded corners.
void fillRoundRect(ImDrawList* dl, ImVec2 a, ImVec2 b, float radius, Color c,
                   ImDrawFlags corners = ImDrawFlags_RoundAll);
/// Strokes the outline of the rect [a, b], inside it. `radius` is the outer radius.
void strokeRoundRect(ImDrawList* dl, ImVec2 a, ImVec2 b, float radius, Color c, float thickness,
                     ImDrawFlags corners = ImDrawFlags_RoundAll);
void fillCircle(ImDrawList* dl, ImVec2 center, float radius, Color c);
/// Fills the part of the circle (`center`, `r`) that lies inside the rect [a, b] with rounded corners (as
/// fillRoundRect() takes `radius` and `corners`): a bounded ripple. A circle covering the whole rect fills it as
/// fillRoundRect() does.
void fillRoundRectCircle(ImDrawList* dl, ImVec2 a, ImVec2 b, float radius, ImVec2 center, float r, Color c,
                         ImDrawFlags corners = ImDrawFlags_RoundAll);
/// Strokes a circle inside `radius` (the outer edge of the ring).
void strokeCircle(ImDrawList* dl, ImVec2 center, float radius, Color c, float thickness);
/// Strokes an open arc centered on `radius`, from angle `a0` to `a1` (radians, clockwise from +x).
void strokeArc(ImDrawList* dl, ImVec2 center, float radius, float a0, float a1, Color c, float thickness);
/// Horizontal line covering the pixel rows [y, y + thickness) from x0 to x1.
void hLine(ImDrawList* dl, float x0, float x1, float y, Color c, float thickness);
/// Vertical line covering the pixel columns [x, x + thickness) from y0 to y1.
void vLine(ImDrawList* dl, float x, float y0, float y1, Color c, float thickness);
/// Fills the quad from the segment a-b down to the horizontal line y = `bottom` (a chart's area under its line),
/// with a vertical gradient: `top` at a and b, `bottomColor` at the bottom line.
void fillAreaBelow(ImDrawList* dl, ImVec2 a, ImVec2 b, float bottom, ImU32 top, ImU32 bottomColor);

} // namespace imlui::draw

module :private;

namespace imlui::draw {

bool rectVisible(ImDrawList* dl, ImVec2 a, ImVec2 b) {
    // A draw list nobody pushed a clip rect on clips nothing.
    if (dl->_ClipRectStack.Size == 0) return true;
    const ImVec4& clip = dl->_ClipRectStack.back();
    if (!(clip.z > clip.x && clip.w > clip.y)) return false;
    return a.x - 1.0f < clip.z && b.x + 1.0f > clip.x && a.y - 1.0f < clip.w && b.y + 1.0f > clip.y;
}

ImVec2 measure(TextStyle style, std::string_view s) { return text::textExtent(font(style), fontPixels(style), s); }

void drawText(ImDrawList* dl, TextStyle style, ImVec2 pos, Color c, std::string_view s) {
    // ImGui skips the lines above and below the clip rect cheaply, but walks the glyphs of a line right of it.
    if (!rectVisible(dl, pos, {hugeExtent, hugeExtent})) return;
    text::addText(dl, font(style), fontPixels(style), pos, widgets::col(c), s);
}

std::string ellipsis(TextStyle style) { return ellipsis(font(style), fontPixels(style)); }

std::string ellipsis(ImFont* f, float size) {
    // ImGui bakes U+2026 from three dots when the font lacks it.
    const auto ch = static_cast<std::uint32_t>(f->EllipsisChar != 0 ? f->EllipsisChar : 0x2026);
    if (ch < 0x80) return "...";
    const ImFontGlyph* glyph = f->GetFontBaked(size)->FindGlyph(static_cast<ImWchar>(ch));
    if (!glyph || glyph->X1 < glyph->AdvanceX * 0.5f) return "..."; // three dots fill their advance
    if (ch < 0x800) return {static_cast<char>(0xC0 | (ch >> 6)), static_cast<char>(0x80 | (ch & 0x3F))};
    return {static_cast<char>(0xE0 | (ch >> 12)), static_cast<char>(0x80 | ((ch >> 6) & 0x3F)),
            static_cast<char>(0x80 | (ch & 0x3F))};
}

namespace {

/// A shaped text cut to a width in a font at a size, as fittedTexts looks it up (the text not copied). The ImGui
/// context's key and the font's FontId tell a font apart from another one that later took its address.
struct FitKeyView {
    std::uint64_t context = 0;
    const ImFont* font = nullptr;
    ImGuiID fontId = 0;
    float size = 0.0f;
    float width = 0.0f;
    std::string_view text;
    bool operator==(const FitKeyView&) const = default;
};

struct FitKey {
    std::uint64_t context = 0;
    const ImFont* font = nullptr;
    ImGuiID fontId = 0;
    float size = 0.0f;
    float width = 0.0f;
    std::string text;
    [[nodiscard]] FitKeyView view() const { return {context, font, fontId, size, width, text}; }
};

struct FitKeyHash {
    using is_transparent = void;
    std::size_t operator()(const FitKeyView& k) const noexcept {
        std::size_t h = std::hash<std::string_view>{}(k.text);
        const auto mix = [&h](std::size_t v) { h ^= v + 0x9e3779b97f4a7c15ull + (h << 6) + (h >> 2); };
        mix(std::hash<std::uint64_t>{}(k.context));
        mix(std::hash<const void*>{}(k.font));
        mix(std::hash<ImGuiID>{}(k.fontId));
        mix(std::hash<float>{}(k.size));
        mix(std::hash<float>{}(k.width));
        return h;
    }
    std::size_t operator()(const FitKey& k) const noexcept { return (*this)(k.view()); }
};

struct FitKeyEqual {
    using is_transparent = void;
    bool operator()(const FitKeyView& a, const FitKeyView& b) const { return a == b; }
    bool operator()(const FitKey& a, const FitKeyView& b) const { return a.view() == b; }
    bool operator()(const FitKeyView& a, const FitKey& b) const { return a == b.view(); }
    bool operator()(const FitKey& a, const FitKey& b) const { return a.view() == b.view(); }
};

/// The texts fitText() cut, those the shaper takes: the search for the cut measures a dozen prefixes, each a layout the
/// shaper would shape and keep, so a label drawn cut every frame would fill the shaper's cache with them. Bounded:
/// emptied when it holds fittedTextLimit.
constexpr std::size_t fittedTextLimit = 1024;
std::unordered_map<FitKey, std::string, FitKeyHash, FitKeyEqual> fittedTexts;

/// The end of the longest prefix of `s`, cut between clusters (code points without a shaper: text::clusterStart()),
/// whose text::textExtent() is at most `room`: a binary search over the cuts, each prefix measured anew.
std::size_t searchFitEnd(ImFont* f, float size, std::string_view s, float room) {
    std::vector<std::size_t> cuts;
    for (std::size_t i = 0; i < s.size(); ++i)
        if ((static_cast<unsigned char>(s[i]) & 0xC0) != 0x80 && text::clusterStart(s, i) == i) cuts.push_back(i);
    std::size_t lo = 0, hi = cuts.size(); // cuts[k] with k < lo fit; the answer is in [lo, hi)
    while (lo + 1 < hi) {
        const std::size_t mid = (lo + hi) / 2;
        (text::textExtent(f, size, s.substr(0, cuts[mid])).x <= room ? lo : hi) = mid;
    }
    return cuts.empty() ? 0 : cuts[lo];
}

/// searchFitEnd() for a text no shaper takes, in one walk over its code points up to the cut: ImGui's advances summed
/// as ImFontCalcTextSizeEx() sums them (the same products and sums in the same order, the widest line of a text with
/// line breaks), so each prefix is as wide as textExtent() measures it, to the bit. A prefix of such a text is no
/// shaper's either (the shaper takes a text by its code points). The widths grow with the prefix (advances are never
/// negative), so the first cut too wide ends the walk where the binary search would end. Null for a text that isn't
/// valid UTF-8 (or holds U+FFFD): ImGui decodes a broken sequence at a prefix's end otherwise than within `s`.
std::optional<std::size_t> plainFitEnd(ImFont* f, float size, std::string_view s, float room) {
    constexpr unsigned int invalidCodePoint = 0xFFFD; // IM_UNICODE_CODEPOINT_INVALID: ImGui's decoding of a broken one
    ImFontBaked* baked = f->GetFontBaked(size);
    const float scale = size / baked->Size;
    float widest = 0.0f;
    float line = 0.0f;
    std::size_t end = 0;
    for (std::size_t at = 0; at < s.size();) {
        if (at > 0 && text::clusterStart(s, at) == at) {
            if (!(std::max(widest, line) <= room)) break;
            end = at;
        }
        auto c = static_cast<unsigned int>(static_cast<unsigned char>(s[at]));
        std::size_t next = at + 1;
        if (c >= 0x80) {
            next = at + static_cast<std::size_t>(ImTextCharFromUtf8(&c, s.data() + at, s.data() + s.size()));
            if (c == invalidCodePoint) return std::nullopt;
        }
        if (c == '\n') {
            widest = std::max(widest, line);
            line = 0.0f;
        } else if (c != '\r') {
            float advance = baked->GetCharAdvance(static_cast<ImWchar>(c));
            advance *= scale;
            line += advance;
        }
        at = next;
    }
    return end;
}

/// fitText()'s cut of `s` in `f` at `size`, which doesn't fit in `maxWidth`, made anew; `shaped`: the shaper takes it.
std::string cutToFit(ImFont* f, float size, std::string_view s, float maxWidth, bool shaped) {
    const std::string end = ellipsis(f, size);
    const float room = maxWidth - text::textExtent(f, size, end).x;
    if (room < 0.0f) return {};
    // The longest prefix, cut between clusters, that fits before the ellipsis.
    std::optional<std::size_t> fit = shaped ? std::nullopt : plainFitEnd(f, size, s, room);
    if (!fit) fit = searchFitEnd(f, size, s, room);
    std::string_view head = s.substr(0, *fit);
    while (!head.empty() && head.back() == ' ')
        head.remove_suffix(1);
    std::string line;
    line.reserve(head.size() + end.size());
    line += head;
    line += end;
    return line;
}

/// fitText() of `s`, which is `width` wide (its text::textExtent()), measured by the caller.
std::string fitTextMeasured(ImFont* f, float size, std::string_view s, float maxWidth, float width) {
    if (!f) return {};
    if (width <= maxWidth) return std::string{s};
    if (!(maxWidth > 0.0f)) return {};
    if (!text::shapes(f, s)) return cutToFit(f, size, s, maxWidth, false);
    const FitKeyView key{contextKey(), f, f->FontId, size, maxWidth, s};
    if (const auto it = fittedTexts.find(key); it != fittedTexts.end()) return it->second;
    std::string line = cutToFit(f, size, s, maxWidth, true);
    if (fittedTexts.size() >= fittedTextLimit) fittedTexts.clear();
    fittedTexts.emplace(FitKey{key.context, f, key.fontId, key.size, maxWidth, std::string{s}}, line);
    return line;
}

} // namespace

std::string fitText(TextStyle style, std::string_view s, float maxWidth) {
    return fitText(font(style), fontPixels(style), s, maxWidth);
}

std::string fitText(ImFont* f, float size, std::string_view s, float maxWidth) {
    if (!f) return {};
    return fitTextMeasured(f, size, s, maxWidth, text::textExtent(f, size, s).x);
}

std::vector<std::string> wrapLines(TextStyle style, std::string_view s, float maxWidth, int maxLines,
                                   LongWord longWord) {
    std::vector<std::string> lines;
    if (s.empty()) return lines;
    if (maxLines <= 1 || measure(style, s).x <= maxWidth) {
        lines.push_back(fitText(style, s, maxWidth));
        return lines;
    }
    std::size_t at = 0; // where the text not placed yet starts
    while (true) {
        while (at < s.size() && s[at] == ' ')
            ++at;
        if (at >= s.size()) break;
        if (static_cast<int>(lines.size()) == maxLines - 1) {
            lines.push_back(fitText(style, s.substr(at), maxWidth));
            break;
        }
        // The most words from `at` that fit; a first word that doesn't fit alone is cut or broken.
        std::size_t end = s.find(' ', at);
        if (end == std::string_view::npos) end = s.size();
        if (longWord == LongWord::Break && measure(style, s.substr(at, end - at)).x > maxWidth) {
            ImFont* f = font(style);
            const std::string_view word = s.substr(at, end - at);
            const std::size_t fit = f ? searchFitEnd(f, fontPixels(style), word, maxWidth) : 0;
            if (fit > 0) { // else not even a character fits: cut
                lines.emplace_back(word.substr(0, fit));
                at += fit;
                continue;
            }
        }
        while (end < s.size()) {
            std::size_t next = s.find(' ', end + 1);
            if (next == std::string_view::npos) next = s.size();
            if (measure(style, s.substr(at, next - at)).x > maxWidth) break;
            end = next;
        }
        lines.push_back(fitText(style, s.substr(at, end - at), maxWidth));
        at = end;
    }
    return lines;
}

float drawTextFit(ImDrawList* dl, TextStyle style, ImVec2 pos, float maxWidth, Color c, std::string_view s) {
    const float full = measure(style, s).x;
    if (full <= maxWidth) {
        drawText(dl, style, pos, c, s);
        return full;
    }
    // Cut without measuring the whole text again.
    const std::string line = fitTextMeasured(font(style), fontPixels(style), s, maxWidth, full);
    if (line.empty()) return 0.0f;
    drawText(dl, style, pos, c, line);
    return measure(style, line).x;
}

void drawTextV(ImDrawList* dl, TextStyle style, float x, float cy, Color c, std::string_view s) {
    // A line is at most a font size tall around its center: skip textTop()'s glyph lookup out of view.
    const float size = fontPixels(style);
    if (!rectVisible(dl, {x, cy - size}, {hugeExtent, cy + size})) return;
    drawText(dl, style, {x, textTop(style, cy)}, c, s);
}

namespace {

/// A font at a size, for capCenter()'s cache. The font's FontId and the ImGui context's key tell a font apart from
/// another one that later took its address.
struct CapKey {
    std::uint64_t context = 0;
    const ImFont* font = nullptr;
    ImGuiID fontId = 0;
    float size = 0;
    bool operator==(const CapKey&) const = default;
};

struct CapKeyHash {
    std::size_t operator()(const CapKey& k) const noexcept {
        std::size_t h = std::hash<std::uint64_t>{}(k.context);
        const auto mix = [&h](std::size_t v) { h ^= v + 0x9e3779b97f4a7c15ull + (h << 6) + (h >> 2); };
        mix(std::hash<const void*>{}(k.font));
        mix(std::hash<ImGuiID>{}(k.fontId));
        mix(std::hash<float>{}(k.size));
        return h;
    }
};

/// capCenter()'s results: textTop() runs for every centered text, and the baked font and glyph lookups add up.
std::unordered_map<CapKey, float, CapKeyHash> capCenters;

/// The cap height's center below the line top ('H' spans cap top to baseline) of `f` at `size` pixels, or none when
/// the font has no 'H'.
std::optional<float> capCenter(ImFont* f, float size) {
    const CapKey key{contextKey(), f, f->FontId, size};
    if (const auto it = capCenters.find(key); it != capCenters.end()) return it->second;
    ImFontBaked* baked = f->GetFontBaked(size);
    const ImFontGlyph* g = baked ? baked->FindGlyphNoFallback('H') : nullptr;
    if (!g || !(baked->Size > 0.0f)) return std::nullopt; // not cached: a font without 'H' is rare
    const float center = (g->Y0 + g->Y1) * 0.5f * (size / baked->Size);
    // Sizes are few (the text styles at a scale); a zoom animation passes through many, so the cache starts over now
    // and then rather than grow.
    if (capCenters.size() >= 512) capCenters.clear();
    capCenters.emplace(key, center);
    return center;
}

} // namespace

float textTop(TextStyle style, float cy) {
    const float size = fontPixels(style);
    // Centering the line box doesn't center the capitals (where the baseline is in it is up to the font), and ImGui
    // truncates the text position, which can add a pixel. Center the cap height and round instead.
    float center = size * 0.5f;
    if (ImFont* f = font(style))
        if (const std::optional<float> c = capCenter(f, size)) center = *c;
    return std::floor(cy - center + 0.5f);
}

void fadeVertices(ImDrawList* dl, int from, float alpha) {
    if (alpha >= 1.0f) return;
    const float a = std::clamp(alpha, 0.0f, 1.0f);
    for (int i = std::max(0, from); i < dl->VtxBuffer.Size; ++i) {
        ImU32& c = dl->VtxBuffer.Data[i].col;
        const auto fa = static_cast<float>(c >> 24) * a;
        c = (c & 0x00FFFFFFu) | (static_cast<ImU32>(std::lround(fa)) << 24);
    }
}

void drawIcon(ImDrawList* dl, std::string_view name, ImVec2 c, float size, Color color) {
    if (name.empty()) return;
    noteIconDrawn(name); // what the skin test kit checks a skin's names against
    const float px = std::min(dp(size), maxIconPixels);
    if (!(px >= 1.0f)) return; // also NaN
    // The glyph lies within its size around `c`; out of view, skip the name lookup and the measuring.
    if (!rectVisible(dl, {c.x - px, c.y - px}, {c.x + px, c.y + px})) return;
    const IconGlyph g = iconGlyph(name, px); // a pack's: the design size nearest px
    if (!g.font || g.text.empty()) {
        // No linked pack draws it: a placeholder box, half the icon's size, on whole pixels, so a typo or a pack the
        // build left out shows (in a dev build the log says which).
        reportMissingIcon(name);
        const float half = std::max(1.0f, std::round(px * 0.25f));
        const float stroke = std::max(1.0f, std::round(px / 16.0f));
        const ImVec2 at{std::round(c.x), std::round(c.y)};
        dl->AddRect({at.x - half, at.y - half}, {at.x + half, at.y + half}, widgets::col(color), 0.0f, stroke);
        return;
    }
    ImVec2 sz = g.font->CalcTextSizeA(px, hugeExtent, 0.0f, g.text.c_str());
    ImVec2 at{std::floor(c.x - sz.x * 0.5f), std::floor(c.y - sz.y * 0.5f)};
    if (g.centered) {
        // An icon set's glyphs (Fluent UI System Icons) don't share Material's line box: center the ink instead, on
        // whole pixels.
        ImFontBaked* baked = g.font->GetFontBaked(px);
        if (const ImFontGlyph* glyph = baked ? baked->FindGlyphNoFallback(static_cast<ImWchar>(g.code)) : nullptr) {
            const float scale = baked->Size > 0.0f ? px / baked->Size : 1.0f;
            at = {std::round(c.x - (glyph->X0 + glyph->X1) * 0.5f * scale),
                  std::round(c.y - (glyph->Y0 + glyph->Y1) * 0.5f * scale)};
        }
    }
    dl->AddText(g.font, px, at, widgets::col(color), g.text.c_str());
}

namespace {

constexpr int shadowLayerCount = 6;

/// The growth of drawShadow()'s layer `i` (1 to shadowLayerCount) at `level`, pixels.
float shadowLayerGrowth(int i, float level) { return dp(static_cast<float>(i)) * (0.6f + 0.4f * level); }

} // namespace

void drawShadow(ImDrawList* dl, ImVec2 a, ImVec2 b, float rounding, float level) {
    if (level <= 0) return;
    const bool dark = theme().dark;
    const float base = dark ? 0.22f : 0.10f;
    for (int i = 1; i <= shadowLayerCount; ++i) {
        const float g = shadowLayerGrowth(i, level);
        const float a0 = base * level / static_cast<float>(i + 1);
        fillRoundRect(dl, {a.x - g * 0.6f, a.y - g * 0.2f + dp(1) * level}, {b.x + g * 0.6f, b.y + g + dp(1) * level},
                      rounding + g, widgets::scheme().shadow.withAlpha(a0));
    }
}

ImVec4 shadowReach(float level) {
    if (level <= 0) return {};
    // The widest layer, the last one, as drawShadow() places it.
    const float g = shadowLayerGrowth(shadowLayerCount, level);
    return {g * 0.6f, std::max(0.0f, g * 0.2f - dp(1) * level), g * 0.6f, g + dp(1) * level};
}

namespace {

float snap(float v) { return std::floor(v + 0.5f); }
ImVec2 snap(ImVec2 v) { return {snap(v.x), snap(v.y)}; }

/// Stroke width in whole pixels, at least 1.
float strokePixels(float thickness) { return std::max(1.0f, snap(thickness)); }

/// Segments for an arc of `angle` radians at `radius` pixels: about one per 2px of arc length, at least 4 per
/// quarter turn.
int arcSegments(float radius, float angle) {
    const float byLength = radius * angle * 0.5f;
    const float minimum = 4.0f * angle / (pi * 0.5f);
    return std::max(1, static_cast<int>(std::ceil(std::max(byLength, minimum))));
}

bool samePoint(ImVec2 a, ImVec2 b) { return std::fabs(a.x - b.x) < 0.01f && std::fabs(a.y - b.y) < 0.01f; }

/// Appends a point to the path unless it repeats the last one. Repeated points (where a pill's end arcs meet)
/// have no direction, which breaks the anti-aliased fringe.
void pathPoint(ImDrawList* dl, ImVec2 p) {
    if (dl->_Path.Size > 0 && samePoint(dl->_Path.back(), p)) return;
    dl->_Path.push_back(p);
}

/// Appends `n` + 1 points of an arc around `c` at radius `r`: angles a0 + i * step for i in 0..n, from the cosine
/// and sine of `a0` and of `step` (one sincos per arc, not per point). Each point rotates the last by `step`, in
/// double: the rounding gathered over a few thousand points stays far below a thousandth of a pixel.
template <class Add>
void arcPoints(ImVec2 c, float r, double cos0, double sin0, double step, int n, Add add) {
    const double cs = std::cos(step), sn = std::sin(step);
    double x = cos0, y = sin0;
    const auto cx = static_cast<double>(c.x), cy = static_cast<double>(c.y), rr = static_cast<double>(r);
    for (int i = 0; i <= n; ++i) {
        add(ImVec2{static_cast<float>(cx + x * rr), static_cast<float>(cy + y * rr)});
        const double nx = x * cs - y * sn;
        y = x * sn + y * cs;
        x = nx;
    }
}

/// Quarter arc around `c` starting at `quadrant` quarter turns (0: +x, 1: +y, 2: -x, 3: -y) clockwise; a single
/// point when `r` is 0. A quarter turn's start has an exact cosine and sine.
void pathQuarter(ImDrawList* dl, ImVec2 c, float r, int quadrant) {
    if (r <= 0.0f) {
        pathPoint(dl, c);
        return;
    }
    constexpr double cosines[] = {1.0, 0.0, -1.0, 0.0};
    const auto q = static_cast<std::size_t>(quadrant & 3);
    const int n = arcSegments(r, pi * 0.5f);
    arcPoints(c, r, cosines[q], cosines[(q + 3) & 3], std::numbers::pi * 0.5 / static_cast<double>(n), n,
              [&](ImVec2 p) { pathPoint(dl, p); });
}

ImDrawFlags cornerFlags(ImDrawFlags corners) {
    return (corners & ImDrawFlags_RoundMask_) == 0 ? ImDrawFlags_RoundAll : corners;
}

/// Largest radius [a, b] allows for `corners`: half a side when both of its corners are rounded, the whole side
/// otherwise.
float maxRadius(ImVec2 a, ImVec2 b, ImDrawFlags corners) {
    const auto both = [&](int side) { return (corners & side) == side; };
    const float w = b.x - a.x, h = b.y - a.y;
    const float rw = w * (both(ImDrawFlags_RoundTop) || both(ImDrawFlags_RoundBottom) ? 0.5f : 1.0f);
    const float rh = h * (both(ImDrawFlags_RoundLeft) || both(ImDrawFlags_RoundRight) ? 0.5f : 1.0f);
    return std::max(0.0f, std::min(rw, rh));
}

void pathRoundRect(ImDrawList* dl, ImVec2 a, ImVec2 b, float r, ImDrawFlags corners) {
    if ((corners & ImDrawFlags_RoundMask_) == ImDrawFlags_RoundNone) r = 0.0f;
    r = std::clamp(r, 0.0f, maxRadius(a, b, corners));
    const auto at = [&](int corner) { return (corners & corner) != 0 ? r : 0.0f; };
    const float tl = at(ImDrawFlags_RoundTopLeft), tr = at(ImDrawFlags_RoundTopRight);
    const float br = at(ImDrawFlags_RoundBottomRight), bl = at(ImDrawFlags_RoundBottomLeft);
    pathQuarter(dl, {a.x + tl, a.y + tl}, tl, 2);
    pathQuarter(dl, {b.x - tr, a.y + tr}, tr, 3);
    pathQuarter(dl, {b.x - br, b.y - br}, br, 0);
    pathQuarter(dl, {a.x + bl, b.y - bl}, bl, 1);
    if (dl->_Path.Size > 1 && samePoint(dl->_Path.back(), dl->_Path[0])) dl->_Path.pop_back();
}

void pathCircle(ImDrawList* dl, ImVec2 c, float r) {
    const int n = std::max(16, arcSegments(r, 2.0f * pi));
    // n points: the one after the last would repeat the first.
    arcPoints(c, r, 1.0, 0.0, 2.0 * std::numbers::pi / static_cast<double>(n), n - 1,
              [&](ImVec2 p) { dl->_Path.push_back(p); });
}

} // namespace

void fillRoundRect(ImDrawList* dl, ImVec2 a, ImVec2 b, float radius, Color c, ImDrawFlags corners) {
    if (c.a <= 0.0f) return;
    corners = cornerFlags(corners);
    // A radius meant as a pill stays one when snapping changes the size by a pixel.
    const bool pill = radius >= maxRadius(a, b, corners) - 0.01f;
    const ImVec2 sa = snap(a), sb = snap(b);
    if (sb.x <= sa.x || sb.y <= sa.y || !rectVisible(dl, sa, sb)) return;
    pathRoundRect(dl, sa, sb, pill ? hugeExtent : radius, corners);
    dl->PathFillConvex(widgets::col(c));
}

void strokeRoundRect(ImDrawList* dl, ImVec2 a, ImVec2 b, float radius, Color c, float thickness, ImDrawFlags corners) {
    if (c.a <= 0.0f) return;
    corners = cornerFlags(corners);
    const bool pill = radius >= maxRadius(a, b, corners) - 0.01f;
    const float t = strokePixels(thickness), inset = t * 0.5f;
    // The center line runs `inset` inside the snapped rect: on pixel centers for odd widths, on pixel edges for
    // even ones. Either way the stroke covers whole pixels inside [a, b].
    const ImVec2 sa = snap(a), sb = snap(b);
    if (!rectVisible(dl, sa, sb)) return;
    const ImVec2 pa{sa.x + inset, sa.y + inset}, pb{sb.x - inset, sb.y - inset};
    if (pb.x <= pa.x || pb.y <= pa.y) {
        fillRoundRect(dl, sa, sb, radius, c, corners);
        return;
    }
    pathRoundRect(dl, pa, pb, pill ? hugeExtent : radius - inset, corners);
    dl->PathStroke(widgets::col(c), t, ImDrawFlags_Closed);
}

void fillCircle(ImDrawList* dl, ImVec2 center, float radius, Color c) {
    if (c.a <= 0.0f || radius <= 0.0f) return;
    if (!rectVisible(dl, {center.x - radius, center.y - radius}, {center.x + radius, center.y + radius})) return;
    pathCircle(dl, center, radius);
    dl->PathFillConvex(widgets::col(c));
}

namespace {

/// fillRoundRectCircle()'s polygons: main thread only, like all ImGui code; reused so a ripple allocates nothing.
std::vector<ImVec2> clipOutline, clipped, clipScratch;

/// Keeps the part of the convex polygon `poly` on the inner side of the edge e0 -> e1 of a clockwise (on screen)
/// convex outline (one step of Sutherland-Hodgman).
void clipByEdge(std::vector<ImVec2>& poly, std::vector<ImVec2>& out, ImVec2 e0, ImVec2 e1) {
    out.clear();
    const ImVec2 d{e1.x - e0.x, e1.y - e0.y};
    const auto side = [&](ImVec2 p) { return d.x * (p.y - e0.y) - d.y * (p.x - e0.x); }; // >= 0: inside
    for (std::size_t i = 0; i < poly.size(); ++i) {
        const ImVec2 p = poly[i], q = poly[(i + 1) % poly.size()];
        const float sp = side(p), sq = side(q);
        if (sp >= 0.0f) out.push_back(p);
        if ((sp >= 0.0f) != (sq >= 0.0f)) {
            const float t = sp / (sp - sq);
            out.push_back({p.x + (q.x - p.x) * t, p.y + (q.y - p.y) * t});
        }
    }
    poly.swap(out);
}

} // namespace

void fillRoundRectCircle(ImDrawList* dl, ImVec2 a, ImVec2 b, float radius, ImVec2 center, float r, Color c,
                         ImDrawFlags corners) {
    if (c.a <= 0.0f || !(r > 0.0f)) return;
    corners = cornerFlags(corners);
    const ImVec2 sa = snap(a), sb = snap(b);
    if (sb.x <= sa.x || sb.y <= sa.y) return;
    // What can show: the circle's box inside the rect.
    const ImVec2 va{std::max(sa.x, center.x - r), std::max(sa.y, center.y - r)};
    const ImVec2 vb{std::min(sb.x, center.x + r), std::min(sb.y, center.y + r)};
    if (vb.x <= va.x || vb.y <= va.y || !rectVisible(dl, va, vb)) return;
    const auto inside = [&](ImVec2 p) {
        const float dx = p.x - center.x, dy = p.y - center.y;
        return dx * dx + dy * dy <= r * r;
    };
    if (inside(sa) && inside(sb) && inside({sa.x, sb.y}) && inside({sb.x, sa.y})) {
        fillRoundRect(dl, a, b, radius, c, corners);
        return;
    }
    // The circle cut by each edge of the rect's outline: both are convex and run clockwise, so is what is left.
    const bool pill = radius >= maxRadius(a, b, corners) - 0.01f;
    pathRoundRect(dl, sa, sb, pill ? hugeExtent : radius, corners);
    clipOutline.assign(dl->_Path.begin(), dl->_Path.end());
    dl->PathClear();
    pathCircle(dl, center, r);
    clipped.assign(dl->_Path.begin(), dl->_Path.end());
    dl->PathClear();
    for (std::size_t i = 0; i < clipOutline.size() && clipped.size() >= 3; ++i)
        clipByEdge(clipped, clipScratch, clipOutline[i], clipOutline[(i + 1) % clipOutline.size()]);
    if (clipped.size() < 3) return;
    for (const ImVec2 p : clipped)
        dl->_Path.push_back(p);
    dl->PathFillConvex(widgets::col(c));
}

void strokeCircle(ImDrawList* dl, ImVec2 center, float radius, Color c, float thickness) {
    if (c.a <= 0.0f || radius <= 0.0f) return;
    if (!rectVisible(dl, {center.x - radius, center.y - radius}, {center.x + radius, center.y + radius})) return;
    const float t = strokePixels(thickness);
    if (radius <= t) {
        fillCircle(dl, center, radius, c);
        return;
    }
    pathCircle(dl, center, radius - t * 0.5f);
    dl->PathStroke(widgets::col(c), t, ImDrawFlags_Closed);
}

void strokeArc(ImDrawList* dl, ImVec2 center, float radius, float a0, float a1, Color c, float thickness) {
    if (c.a <= 0.0f || radius <= 0.0f || a1 <= a0) return;
    // The stroke is centered on the arc.
    const float outer = radius + thickness * 0.5f;
    if (!rectVisible(dl, {center.x - outer, center.y - outer}, {center.x + outer, center.y + outer})) return;
    dl->PathArcTo(center, radius, a0, a1, arcSegments(radius, a1 - a0));
    dl->PathStroke(widgets::col(c), thickness);
}

void hLine(ImDrawList* dl, float x0, float x1, float y, Color c, float thickness) {
    if (c.a <= 0.0f) return;
    const float sy = snap(y), sx0 = snap(x0), sx1 = snap(x1);
    const ImVec2 a{sx0, sy}, b{sx1, sy + strokePixels(thickness)};
    if (sx1 > sx0 && rectVisible(dl, a, b)) dl->AddRectFilled(a, b, widgets::col(c));
}

void vLine(ImDrawList* dl, float x, float y0, float y1, Color c, float thickness) {
    if (c.a <= 0.0f) return;
    const float sx = snap(x), sy0 = snap(y0), sy1 = snap(y1);
    const ImVec2 a{sx, sy0}, b{sx + strokePixels(thickness), sy1};
    if (sy1 > sy0 && rectVisible(dl, a, b)) dl->AddRectFilled(a, b, widgets::col(c));
}

void fillAreaBelow(ImDrawList* dl, ImVec2 a, ImVec2 b, float bottom, ImU32 top, ImU32 bottomColor) {
    // ImDrawIdx is 16 or 32 bits (imconfig). The draw list's own index type, rather than a fixed unsigned short: with
    // 32-bit indices a draw list past 65535 vertices numbers them on (no VtxOffset), and a 16-bit cast wrapped the
    // quad's indices onto vertices drawn earlier. With 16-bit indices PrimReserve() starts a new VtxOffset when the
    // vertices would pass 65535, so _VtxCurrentIdx + 3 always fits.
    using DrawIdx = std::remove_pointer_t<decltype(ImDrawList::_IdxWritePtr)>;
    const ImVec2 uv = ImGui::GetFontTexUvWhitePixel();
    dl->PrimReserve(6, 4);
    const unsigned base = dl->_VtxCurrentIdx;
    dl->PrimWriteVtx(a, uv, top);
    dl->PrimWriteVtx(b, uv, top);
    dl->PrimWriteVtx({b.x, bottom}, uv, bottomColor);
    dl->PrimWriteVtx({a.x, bottom}, uv, bottomColor);
    for (const unsigned corner : {0u, 1u, 2u, 0u, 2u, 3u})
        dl->PrimWriteIdx(static_cast<DrawIdx>(base + corner));
}

namespace {

// The cache registry (imlui.diag.cache_registry): its size and bound.
const bool registeredCapCenters =
    diag::registerCache("draw.capCenters", diag::Bound::cap(512),
                        [](const diag::CacheContext&) { return diag::CacheSize{.entries = capCenters.size()}; });
const bool registeredFittedTexts =
    diag::registerCache("draw.fittedTexts", diag::Bound::cap(fittedTextLimit),
                        [](const diag::CacheContext&) { return diag::CacheSize{.entries = fittedTexts.size()}; });

} // namespace

} // namespace imlui::draw
