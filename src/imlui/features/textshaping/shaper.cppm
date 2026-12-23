// The textshaping feature's Shaper (imlui.text.shaping): what the core measures, wraps and draws text with that ImGui
// would draw wrong. Text is drawn again every frame, so each layout (imlui.features.textshaping.layout) is cached by
// its face, its text and its wrap width over its size (positions are at a font size of 1, so one layout serves every
// size): a frame hashes the text, finds the layout and walks its glyphs. The cache is bounded by layouts
// (shapedCacheLimit) and by bytes (shapedCacheBytes) in two generations: new layouts go into the current one, and a
// layout found in the previous one moves to the current one; when the current one is full, the previous one (what
// wasn't used since) is dropped and the current one becomes it. So a full cache drops only what went unused, never
// every layout at once (which would shape every text on screen again in one frame). A layout too large for a generation
// is kept alone, the last such one. Everything is emptied when a glyph font goes (its code points with it). No pointer
// to a layout leaves this module or is held across a call that may add one.
//
// An editor's queries (the caret's x, the offset at an x, the selection's stretches: text::Shaper's), which rich text
// asks of a part's piece of a line too, and the widths of a line's clusters (what rich text wraps a shaped part by) are
// about one line, drawn alone: they use the same cache, the line's layout made with its clusters (where each is
// drawn). A line unwrapped is always made with them, so an edited line measured (its width) and then asked for its
// caret is shaped once, and a line the editor measures and draws every frame too.
export module imlui.features.textshaping.shaper;

import std;

import imgui;
import imlui.diag.cache_registry;
import imlui.features.textshaping.layout;
import imlui.features.textshaping.unicode;
import imlui.text.shaping;

export namespace imlui::textshaping {

/// The layouts kept at most (both generations, and the large one).
inline constexpr std::size_t shapedCacheLimit = 2048;
/// The bytes the layouts in the generations take at most (their texts, glyphs and caret pieces): a generation holds
/// half of it. A layout over a quarter of a generation's is the large one, kept alone.
inline constexpr std::size_t shapedCacheBytes = std::size_t{32} << 20;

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

/// A cached layout and the bytes it takes (shapedBytes()).
struct ShapedEntry {
    ShapedText text;
    std::size_t bytes = 0;
};
using ShapedMap = std::unordered_map<ShapedKey, ShapedEntry, ShapedKeyHash, ShapedKeyEqual>;
/// A generation of the cache: the layouts made or used since it began, and their bytes.
struct ShapedGeneration {
    ShapedMap map;
    std::size_t bytes = 0;
};

/// A generation's share of the bounds. The large layout is one more entry: together at most shapedCacheLimit.
constexpr std::size_t shapedGenerationEntries = (shapedCacheLimit - 1) / 2;
constexpr std::size_t shapedGenerationBytes = shapedCacheBytes / 2;
/// A layout over this is kept alone (shapedLarge), not in a generation it would mostly fill.
constexpr std::size_t shapedLargeBytes = shapedGenerationBytes / 4;

ShapedGeneration shapedCurrent, shapedPrevious;
/// The last layout over shapedLargeBytes: a long shaped text drawn every frame keeps its layout.
std::optional<std::pair<ShapedKey, ShapedEntry>> shapedLarge;
std::size_t shapes = 0;

/// What a layout of `text` takes: its key's text, its lines, their glyphs and caret pieces, and the entry itself.
std::size_t shapedBytes(std::string_view text, const ShapedText& t) {
    std::size_t n = sizeof(ShapedKey) + sizeof(ShapedEntry) + text.size() + t.lines.capacity() * sizeof(ShapedLine);
    for (const ShapedLine& l : t.lines)
        n += l.glyphs.capacity() * sizeof(ShapedGlyph) + l.clusters.capacity() * sizeof(ShapedCluster);
    return n;
}

/// Whether the current generation has no room for a layout of `bytes` more.
bool shapedFull(std::size_t bytes) {
    return shapedCurrent.map.size() >= shapedGenerationEntries || shapedCurrent.bytes + bytes > shapedGenerationBytes;
}

/// Drops the previous generation (what wasn't used since the current one began); the current one becomes it.
void rotateShaped() {
    shapedPrevious = std::move(shapedCurrent);
    shapedCurrent = {};
}

/// The cached layout of `key` (in the current generation, moved there from the previous one, or the large one), or
/// null. Valid until the next layout is added.
ShapedEntry* findShaped(const ShapedKeyView& key) {
    if (shapedLarge && ShapedKeyEqual::same(shapedLarge->first.view(), key)) return &shapedLarge->second;
    if (const auto it = shapedCurrent.map.find(key); it != shapedCurrent.map.end()) return &it->second;
    const auto old = shapedPrevious.map.find(key);
    if (old == shapedPrevious.map.end()) return nullptr;
    ShapedMap::node_type node = shapedPrevious.map.extract(old);
    const std::size_t bytes = node.mapped().bytes;
    shapedPrevious.bytes -= bytes;
    if (shapedFull(bytes)) rotateShaped(); // the node is out of the previous generation this drops
    shapedCurrent.bytes += bytes;
    return &shapedCurrent.map.insert(std::move(node)).position->second;
}

/// Keeps `t`, the new layout of `key` (not cached yet), and returns it. Valid until the next layout is added.
ShapedEntry* keepShaped(const ShapedKeyView& key, ShapedText t) {
    const std::size_t bytes = shapedBytes(key.text, t);
    ShapedKey owned{key.face, key.faceId, key.wrap, std::string{key.text}};
    if (bytes > shapedLargeBytes) {
        shapedLarge.emplace(std::move(owned), ShapedEntry{std::move(t), bytes});
        return &shapedLarge->second;
    }
    if (shapedFull(bytes)) rotateShaped();
    shapedCurrent.bytes += bytes;
    return &shapedCurrent.map.emplace(std::move(owned), ShapedEntry{std::move(t), bytes}).first->second;
}

/// Puts `t` in place of the layout `e` (findShaped()'s, of `text`) holds.
void replaceShaped(ShapedEntry& e, std::string_view text, ShapedText t) {
    const std::size_t bytes = shapedBytes(text, t);
    if (!shapedLarge || &e != &shapedLarge->second) shapedCurrent.bytes = shapedCurrent.bytes - e.bytes + bytes;
    e = ShapedEntry{std::move(t), bytes};
}

std::size_t shapedEntriesKept() { return shapedCurrent.map.size() + shapedPrevious.map.size() + (shapedLarge ? 1 : 0); }

std::size_t shapedBytesKept() {
    return shapedCurrent.bytes + shapedPrevious.bytes + (shapedLarge ? shapedLarge->second.bytes : 0);
}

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
/// face can't be shaped. One line unwrapped is made with its clusters: it may be an editor's line, whose width is
/// measured before its caret is asked for (shapedLineWithClusters() then finds it).
const ShapedText* shaped(ImFont* face, float size, std::string_view s, float wrapWidth) {
    const float wrap = wrapOverSize(size, wrapWidth);
    const ShapedKeyView key{face, face->FontId, wrap, s};
    if (const ShapedEntry* e = findShaped(key)) return &e->text;
    const bool line = wrap == 0.0f && s.find('\n') == std::string_view::npos;
    std::optional<ShapedText> t = shapeText(face, s, wrap, line);
    if (!t) return nullptr;
    ++shapes;
    return &keepShaped(key, std::move(*t))->text;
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

/// Line `s` (no wrap) shaped with its clusters, for an editor's queries, from the cache (shaped() makes a line's
/// layout with them): a layout of `s` there without them (a text with a '\n') is shaped again with them and takes its
/// place, so drawing and the queries share one layout. Null when the face can't be shaped.
const ShapedLine* shapedLineWithClusters(ImFont* face, std::string_view s) {
    const ShapedKeyView key{face, face->FontId, 0.0f, s};
    ShapedEntry* e = findShaped(key);
    if (e && e->text.withClusters) return &e->text.lines.front();
    std::optional<ShapedText> t = shapeText(face, s, 0.0f, true);
    if (!t) return nullptr;
    ++shapes;
    if (e)
        replaceShaped(*e, s, std::move(*t));
    else
        e = keepShaped(key, std::move(*t));
    return &e->text.lines.front();
}

/// The x of the caret at byte `offset` of `line` (bytes [0, size)), at a font size of 1: the leading edge of the
/// cluster that starts there (else of the piece that holds it), at the line's end the trailing edge of its last cluster
/// in logical order.
float lineCaretX(const ShapedLine& line, std::size_t size, std::size_t offset) {
    if (line.clusters.empty()) return 0.0f;
    if (offset >= size) {
        const ShapedCluster& last = *std::ranges::max_element(line.clusters, {}, &ShapedCluster::begin);
        return last.rightToLeft ? last.left : last.right;
    }
    const ShapedCluster* at = nullptr;
    for (const ShapedCluster& c : line.clusters) {
        if (c.begin == offset && c.start) {
            at = &c;
            break;
        }
        if (c.begin <= offset && offset < c.end && (!at || c.begin > at->begin)) at = &c;
    }
    if (!at) return 0.0f;
    return at->rightToLeft ? at->right : at->left;
}

std::optional<float> shapedCaretX(ImFont* font, float size, std::string_view s, std::size_t offset) {
    const ShapedLine* line = shapedLineWithClusters(font, s);
    if (!line) return std::nullopt;
    return lineCaretX(*line, s.size(), offset) * size;
}

std::optional<std::size_t> shapedOffsetAtX(ImFont* font, float size, std::string_view s, float x) {
    const ShapedLine* line = shapedLineWithClusters(font, s);
    if (!line) return std::nullopt;
    const std::vector<ShapedCluster>& pieces = line->clusters;
    if (pieces.empty()) return std::size_t{0};
    const float at = size > 0.0f ? x / size : 0.0f;
    // The piece under x: the first that ends right of it, else the last.
    const auto under = static_cast<std::size_t>(
        std::ranges::find_if(pieces, [&](const ShapedCluster& c) { return at < c.right; }) - pieces.begin());
    const std::size_t index = std::min(under, pieces.size() - 1);
    // Its nearer edge, as the offset on that side of it: a left-to-right piece starts on its left.
    const bool leftHalf = at < (pieces[index].left + pieces[index].right) * 0.5f;
    const auto offsetAtEdge = [&](const ShapedCluster& c, bool left) {
        const std::size_t offset = left != c.rightToLeft ? c.begin : c.end;
        return offset < s.size() ? clusterStartIn(s, offset) : offset; // the start of a cluster HarfBuzz split
    };
    const float edge = leftHalf ? pieces[index].left : pieces[index].right;
    const std::size_t offset = offsetAtEdge(pieces[index], leftHalf);
    // Where the direction changes, the offset on this side may have its caret elsewhere (at its own cluster's leading
    // edge), while the neighbour across the edge has one there: its offset, so the caret lands where the click was.
    constexpr float same = 1e-6f;
    if (std::abs(lineCaretX(*line, s.size(), offset) - edge) > same) {
        const std::size_t other = leftHalf ? index - 1 : index + 1;
        if (other < pieces.size()) {
            const std::size_t across = offsetAtEdge(pieces[other], !leftHalf);
            if (std::abs(lineCaretX(*line, s.size(), across) - edge) <= same) return across;
        }
    }
    return offset;
}

bool shapedSelectionSpans(ImFont* font, float size, std::string_view s, std::size_t from, std::size_t to,
                          std::vector<text::XRange>& out) {
    const ShapedLine* line = shapedLineWithClusters(font, s);
    if (!line) return false;
    // A hair over touching: pieces side by side meet at sums of advances, which may round apart.
    constexpr float touching = 1e-3f;
    const std::size_t first = out.size();
    for (const ShapedCluster& c : line->clusters) {
        if (c.begin < from || c.begin >= to || !(c.right > c.left)) continue;
        const text::XRange r{c.left * size, c.right * size};
        if (out.size() > first && r.min <= out.back().max + touching)
            out.back().max = std::max(out.back().max, r.max);
        else
            out.push_back(r);
    }
    return true;
}

bool shapedClusterWidths(ImFont* font, float size, std::string_view s, std::vector<text::ClusterWidth>& out) {
    const ShapedLine* line = shapedLineWithClusters(font, s);
    if (!line) return false;
    // The caret pieces, left to right, by the cluster each is of (the rest of one HarfBuzz split is its start's), in
    // logical order, the pieces of one cluster added up.
    const std::size_t first = out.size();
    for (const ShapedCluster& c : line->clusters) {
        const std::size_t begin = c.start || c.begin >= s.size() ? c.begin : clusterStartIn(s, c.begin);
        out.push_back({static_cast<std::uint32_t>(begin), (c.right - c.left) * size});
    }
    const auto added = out.begin() + static_cast<std::ptrdiff_t>(first);
    std::ranges::stable_sort(added, out.end(), {}, &text::ClusterWidth::begin);
    auto kept = added;
    for (auto it = added; it != out.end(); ++it) {
        if (kept != added && std::prev(kept)->begin == it->begin) {
            std::prev(kept)->width += it->width;
            continue;
        }
        *kept++ = *it;
    }
    out.erase(kept, out.end());
    return true;
}

constexpr text::Shaper featureShaper{
    .takes = &shaperTakes,
    .size = &shapedSize,
    .wrapPosition = &shapedWrapPosition,
    .draw = &drawShaped,
    .clusterStart = &shapedClusterStart,
    .caretX = &shapedCaretX,
    .offsetAtX = &shapedOffsetAtX,
    .selectionSpans = &shapedSelectionSpans,
    .clusterWidths = &shapedClusterWidths,
};

// The cache registry (imlui.diag.cache_registry): the layouts (bounded by shapedCacheLimit, and by shapedCacheBytes but
// for the large one; trimmed to the current generation, what was used lately) and the glyph fonts (one per text face,
// gone with it).
const bool shapingCachesRegistered =
    diag::registerCache(
        "textshaping.layouts", diag::Bound::cap(shapedCacheLimit),
        [](const diag::CacheContext&) {
            return diag::CacheSize{.entries = shapedEntriesKept(), .bytes = shapedBytesKept()};
        },
        [] { shapedPrevious = {}; }) &&
    diag::registerCache("textshaping.glyphFonts", diag::Bound::perState(),
                        [](const diag::CacheContext&) { return diag::CacheSize{.entries = glyphFontCount()}; });

} // namespace

const text::Shaper& shaper() { return featureShaper; }

void faceRemoved(ImFont* face) {
    forgetGlyphFonts(face);
    shapedCurrent = {};
    shapedPrevious = {};
    shapedLarge.reset();
    wrapWalk = {};
}

std::size_t shapedCacheSize() { return shapedEntriesKept(); }

std::size_t shapeCount() { return shapes; }

} // namespace imlui::textshaping
