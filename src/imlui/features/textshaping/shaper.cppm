// The textshaping feature's Shaper (imlui.text.shaping): what the core measures, wraps and draws text with that ImGui
// would draw wrong. Text is drawn again every frame, so each layout (imlui.features.textshaping.layout) is cached by
// its face, its text and its wrap width over its size (positions are at a font size of 1, so one layout serves every
// size): a frame hashes the text, finds the layout and walks its glyphs. The cache is bounded: when it reaches
// shapedCacheLimit layouts it starts over, and it is emptied when a glyph font goes (its code points with it).
export module imlui.features.textshaping.shaper;

import std;

import imgui;
import imlui.diag.cache_registry;
import imlui.features.textshaping.layout;
import imlui.features.textshaping.unicode;
import imlui.text.shaping;

export namespace imlui::textshaping {

/// The layouts kept at most before the cache starts over.
inline constexpr std::size_t shapedCacheLimit = 2048;

/// The feature's shaper, which its registerTypes gives the core.
[[nodiscard]] const text::Shaper& shaper();
/// What the font library tells of a face it removes (FontRemovedHook): its glyph font goes, and the cached layouts.
void faceRemoved(ImFont* face);
/// The layouts cached; for tests and the cache registry.
[[nodiscard]] std::size_t shapedCacheSize();
/// How many times text was shaped (a layout made, not found in the cache); for tests.
[[nodiscard]] std::size_t shapeCount();

} // namespace imlui::textshaping

module :private;

namespace imlui::textshaping {

namespace {

/// A cached layout's key, as looked up (the text not copied).
struct ShapedKeyView {
    const ImFont* face = nullptr;
    ImGuiID faceId = 0;
    float wrap = 0.0f;
    std::string_view text;
};

struct ShapedKey {
    const ImFont* face = nullptr;
    ImGuiID faceId = 0;
    float wrap = 0.0f;
    std::string text;
    [[nodiscard]] ShapedKeyView view() const { return {face, faceId, wrap, text}; }
};

struct ShapedKeyHash {
    using is_transparent = void;
    std::size_t operator()(const ShapedKeyView& k) const noexcept {
        std::size_t h = std::hash<std::string_view>{}(k.text);
        const auto mix = [&h](std::size_t v) { h ^= v + 0x9e3779b97f4a7c15ull + (h << 6) + (h >> 2); };
        mix(std::hash<const void*>{}(k.face));
        mix(std::hash<ImGuiID>{}(k.faceId));
        mix(std::hash<float>{}(k.wrap));
        return h;
    }
    std::size_t operator()(const ShapedKey& k) const noexcept { return (*this)(k.view()); }
};

struct ShapedKeyEqual {
    using is_transparent = void;
    static bool same(const ShapedKeyView& a, const ShapedKeyView& b) {
        return a.face == b.face && a.faceId == b.faceId && a.wrap == b.wrap && a.text == b.text;
    }
    bool operator()(const ShapedKeyView& a, const ShapedKeyView& b) const { return same(a, b); }
    bool operator()(const ShapedKey& a, const ShapedKeyView& b) const { return same(a.view(), b); }
    bool operator()(const ShapedKeyView& a, const ShapedKey& b) const { return same(a, b.view()); }
    bool operator()(const ShapedKey& a, const ShapedKey& b) const { return same(a.view(), b.view()); }
};

std::unordered_map<ShapedKey, ShapedText, ShapedKeyHash, ShapedKeyEqual> shapedCache;
std::size_t shapes = 0;

/// The paragraph shapedWrapPosition() last shaped, and its lines' bytes. A walk over a wrapped text's lines
/// (text::textLines(), the snackbar's) asks for each line's end with the rest of the paragraph from that line on:
/// answered from the paragraph's layout, instead of shaping every rest again (a paragraph of n lines would be shaped n
/// times, each rest a layout of its own in the cache).
struct WrapWalk {
    const ImFont* face = nullptr;
    ImGuiID faceId = 0;
    float wrap = 0.0f;
    std::string paragraph;
    std::vector<std::pair<std::uint32_t, std::uint32_t>> lines; ///< each line's begin and end in `paragraph`
};
WrapWalk wrapWalk;

/// The cache's wrap: the wrap width over the size (one layout serves every size), 0 for none.
float wrapOverSize(float size, float wrapWidth) { return wrapWidth > 0.0f && size > 0.0f ? wrapWidth / size : 0.0f; }

/// The layout of `s` in `face` wrapped `wrapWidth` pixels wide at `size` (0: at line breaks), cached; null when the
/// face can't be shaped.
const ShapedText* shaped(ImFont* face, float size, std::string_view s, float wrapWidth) {
    const float wrap = wrapOverSize(size, wrapWidth);
    const ShapedKeyView key{face, face->FontId, wrap, s};
    if (const auto it = shapedCache.find(key); it != shapedCache.end()) return &it->second;
    std::optional<ShapedText> t = shapeText(face, s, wrap);
    if (!t) return nullptr;
    ++shapes;
    if (shapedCache.size() >= shapedCacheLimit) shapedCache.clear();
    const auto [it, added] = shapedCache.emplace(ShapedKey{face, face->FontId, wrap, std::string{s}}, std::move(*t));
    return &it->second;
}

bool shaperTakes(ImFont* font, std::string_view s) { return textNeedsShaping(s) && canShape(font); }

ImVec2 shapedSize(ImFont* font, float size, std::string_view s, float wrapWidth) {
    const ShapedText* t = shaped(font, size, s, wrapWidth);
    if (!t)
        return font->CalcTextSizeA(size, std::numeric_limits<float>::max(), wrapWidth, s.data(), s.data() + s.size());
    return {t->width * size, static_cast<float>(t->lines.size() - (t->lastUncounted ? 1 : 0)) * size};
}

const char* shapedWrapPosition(ImFont* font, float size, std::string_view s, float wrapWidth) {
    // The first paragraph's first line; ImGui's walk asks again after it.
    const std::string_view paragraph = s.substr(0, s.find('\n'));
    const float wrap = wrapOverSize(size, wrapWidth);
    // The rest of the paragraph shaped last, from the start of one of its lines: that line's end.
    if (wrapWalk.face == font && wrapWalk.faceId == font->FontId && wrapWalk.wrap == wrap && !paragraph.empty() &&
        wrapWalk.paragraph.ends_with(paragraph)) {
        const auto at = static_cast<std::uint32_t>(wrapWalk.paragraph.size() - paragraph.size());
        const auto line =
            std::ranges::lower_bound(wrapWalk.lines, at, {}, &std::pair<std::uint32_t, std::uint32_t>::first);
        if (line != wrapWalk.lines.end() && line->first == at && line->second > at)
            return s.data() + (line->second - at);
    }
    const ShapedText* t = shaped(font, size, paragraph, wrapWidth);
    if (!t) return font->CalcWordWrapPosition(size, s.data(), s.data() + s.size(), wrapWidth);
    wrapWalk.face = font;
    wrapWalk.faceId = font->FontId;
    wrapWalk.wrap = wrap;
    wrapWalk.paragraph.assign(paragraph);
    wrapWalk.lines.clear();
    for (const ShapedLine& l : t->lines)
        wrapWalk.lines.emplace_back(l.begin, l.end);
    std::size_t end = t->lines.empty() ? paragraph.size() : t->lines.front().end;
    if (end == 0 && !paragraph.empty()) end = std::max<std::size_t>(1, t->lines.size() > 1 ? t->lines[1].begin : 1);
    return s.data() + std::min(end, paragraph.size());
}

void drawShaped(ImDrawList* dl, ImFont* font, float size, ImVec2 pos, ImU32 color, std::string_view s, float wrapWidth,
                const ImVec4* clip) {
    const ShapedText* t = shaped(font, size, s, wrapWidth);
    if (!t) {
        constexpr float far = 1e30f;
        font->RenderText(dl, size, pos, color, clip ? *clip : ImVec4{-far, -far, far, far}, s.data(),
                         s.data() + s.size(), wrapWidth);
        return;
    }
    // At the face's density, as ImGui would draw the face.
    t->glyphFont->CurrentRasterizerDensity = font->CurrentRasterizerDensity;
    ImFontBaked* baked = t->glyphFont->GetFontBaked(size);
    if (!baked || !(baked->Size > 0.0f)) return;
    const float scale = size / baked->Size;
    float x0 = pos.x, y = pos.y;
    if ((dl->Flags & ImDrawFlags_TextNoPixelSnap) == 0) {
        x0 = std::trunc(x0);
        y = std::trunc(y);
    }
    const ImU32 untinted = color | ~imgui::colAlphaMask; // a color glyph keeps its colors, with the text's alpha
    for (const ShapedLine& line : t->lines) {
        // As ImGui's RenderText: the lines above the clip rect skipped, none drawn below it.
        if (clip && y > clip->w) break;
        if (clip && y + size < clip->y) {
            y += size;
            continue;
        }
        for (const ShapedGlyph& g : line.glyphs) {
            const ImFontGlyph* glyph = baked->FindGlyph(g.code);
            if (!glyph || !glyph->Visible) continue;
            const float x = x0 + g.x * size, top = y + g.y * size;
            dl->PrimReserve(6, 4);
            dl->PrimRectUV({x + glyph->X0 * scale, top + glyph->Y0 * scale},
                           {x + glyph->X1 * scale, top + glyph->Y1 * scale}, {glyph->U0, glyph->V0},
                           {glyph->U1, glyph->V1}, glyph->Colored ? untinted : color);
        }
        y += size;
    }
}

std::size_t shapedClusterStart(std::string_view s, std::size_t at) { return clusterStartIn(s, at); }

constexpr text::Shaper featureShaper{
    .takes = &shaperTakes,
    .size = &shapedSize,
    .wrapPosition = &shapedWrapPosition,
    .draw = &drawShaped,
    .clusterStart = &shapedClusterStart,
};

// The cache registry (imlui.diag.cache_registry): the layouts (bounded by shapedCacheLimit) and the glyph fonts (one
// per text face, gone with it).
const bool shapingCachesRegistered =
    diag::registerCache("textshaping.layouts", diag::Bound::cap(shapedCacheLimit),
                        [](const diag::CacheContext&) { return diag::CacheSize{.entries = shapedCache.size()}; }) &&
    diag::registerCache("textshaping.glyphFonts", diag::Bound::perState(),
                        [](const diag::CacheContext&) { return diag::CacheSize{.entries = glyphFontCount()}; });

} // namespace

const text::Shaper& shaper() { return featureShaper; }

void faceRemoved(ImFont* face) {
    forgetGlyphFonts(face);
    shapedCache.clear();
    wrapWalk = {};
}

std::size_t shapedCacheSize() { return shapedCache.size(); }

std::size_t shapeCount() { return shapes; }

} // namespace imlui::textshaping
