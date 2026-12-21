// Shaped text, laid out: the textshaping feature's work behind the core's Shaper (imlui.text.shaping).
//
// Glyph fonts. ImGui's glyph cache is indexed by code point, and a shaped glyph (an Arabic medial form, a family
// emoji) has none. Each text face gets a hidden atlas font of its own, its glyph font, with the face's sources (the
// same bytes, scales, offsets and exclusions, the same loaders: the color glyphs' and the deferred emoji fonts'), whose
// code points from firstGlyphCode on are handed out one per (source, glyph) pair met and remapped to that glyph of that
// source (ImFont::AddRemapCodepointToGlyphIndex). So a shaped glyph is rasterized, packed, drawn in color, cached at
// each size and freed by ImGui as a character is, and the glyph font's index holds only the glyphs shaped. It goes with
// its face: forgetGlyphFonts() (the font library's FontRemovedHook) removes it before the face's bytes go.
//
// Shaping. Text is split into paragraphs at '\n'. In a paragraph: the clusters (imlui.features.textshaping.unicode);
// a source for each, the first of the face's sources that has the cluster's characters, as ImGui picks one for a
// character (a variation selector 16 tries the emoji fonts first, 15 last; a space, digit or punctuation stays in the
// font before it when that has it); the script of each character (HarfBuzz's Unicode data; Common and Inherited take
// their neighbours'); the bidi levels (SheenBidi, the direction from the first strong character), only when there is
// a right-to-left character. A run, a stretch of one source, script and level, is shaped by HarfBuzz with the
// paragraph as its context. Lines break after blanks as ImGui's do, and a word longer than the line at the last
// cluster that fits, never inside a cluster or a ligature; each line is put in display order (bidi rules L1 and L2) by
// clusters. Positions are at a font size of 1. Main thread only.
module;

#include "hb.h"
#include "SheenBidi/SheenBidi.h"

export module imlui.features.textshaping.layout;

import std;

import imgui;
import imlui.platform.leak_report;
import imlui.theme.color_font;
import imlui.features.textshaping.unicode;

export namespace imlui::textshaping {

/// A glyph of a shaped line: its code point in the glyph font (ShapedText::glyphFont), where it is at a font size of 1
/// (x from the line's start, y down from the line's top, as ImGui places a character).
struct ShapedGlyph {
    ImWchar code = 0;
    float x = 0.0f;
    float y = 0.0f;
};

/// Where a caret's piece of a shaped line is drawn: a cluster (unicode.cppm's: what the caret steps over), or a share
/// of one HarfBuzz cluster that holds several (a ligature such as lam alef, divided evenly among them in its
/// direction). At a font size of 1, x from the line's start.
struct ShapedCluster {
    std::uint32_t begin = 0; ///< its bytes in the text
    std::uint32_t end = 0;
    float left = 0.0f;
    float right = 0.0f;
    bool rightToLeft = false; ///< its logical start is at its right edge
    /// A cluster starts at `begin` (a caret may be there); false for the rest of a cluster HarfBuzz split in two.
    bool start = true;
};

/// A line of shaped text in display order: its bytes in the text (without the blanks a wrap skips) and its width at a
/// font size of 1.
struct ShapedLine {
    std::uint32_t begin = 0;
    std::uint32_t end = 0;
    float width = 0.0f;
    std::vector<ShapedGlyph> glyphs;
    std::vector<ShapedCluster> clusters; ///< left to right, when shapeText() was asked for them
};

/// A text shaped in one face: its lines (as many as ImGui gives it: a '\n' at the end starts none), the widest line's
/// width at a font size of 1, and the atlas font that draws its glyphs.
struct ShapedText {
    ImFont* glyphFont = nullptr;
    std::vector<ShapedLine> lines;
    float width = 0.0f;
    /// The last line, after a '\n', is 0 wide (its characters take no room: a '\r'): drawn, but ImGui's sizes don't
    /// count it (ImFont::CalcTextSizeA counts a last line only when it is wider than 0).
    bool lastUncounted = false;
    bool withClusters = false; ///< its lines have their clusters (an editor's caret queries)
};

/// Whether text face `face` can have a glyph font: an atlas that loads fonts with ImGui's stb_truetype loader (not a
/// terminal's cells).
[[nodiscard]] bool canShape(ImFont* face);
/// `s` shaped in face `face`, its lines wrapped `wrap` wide at a font size of 1 (0: at line breaks only), with each
/// line's clusters when `withClusters`; nullopt when the face can't have a glyph font.
[[nodiscard]] std::optional<ShapedText> shapeText(ImFont* face, std::string_view s, float wrap,
                                                  bool withClusters = false);
/// Removes the glyph font of `face` from the atlas (before the face goes, with its bytes); nullptr: forgets all of them
/// without touching the atlas (it is being cleared or destroyed, and they go with it).
void forgetGlyphFonts(ImFont* face);
/// The glyph fonts there are; for tests and the cache registry.
[[nodiscard]] std::size_t glyphFontCount();
/// The glyph font of `face`, if it has one yet; for tests.
[[nodiscard]] ImFont* glyphFontOf(ImFont* face);
/// What a glyph font's code point stands for: a glyph of one of its sources.
struct GlyphOfCode {
    int source = 0;
    int glyph = 0;
    bool emoji = false; ///< the source is a deferred emoji font
};
/// What code point `code` of face `face`'s glyph font stands for; nullopt for one it didn't hand out. For tests.
[[nodiscard]] std::optional<GlyphOfCode> glyphOfCode(ImFont* face, ImWchar code);

} // namespace imlui::textshaping

module :private;

namespace imlui::textshaping {

namespace {

/// The first code point a glyph font hands out: below it nothing (ASCII, the fallback and ellipsis characters' usual
/// places) is remapped, and the index stays small.
constexpr ImWchar firstGlyphCode = 0x100;
constexpr std::uint32_t lastGlyphCode = 0x10FFFF;

struct HbFontDeleter {
    void operator()(hb_font_t* f) const { hb_font_destroy(f); }
};

/// What a source of a glyph font is shaped with.
struct ShapingSource {
    std::span<const std::byte> bytes; ///< what `font` was made from: a deferred source's appear once it was read
    std::unique_ptr<hb_font_t, HbFontDeleter> font;
    float scale = 0.0f; ///< pixels a font unit at a font size of 1 (the source's loader's)
    bool emoji = false; ///< a deferred emoji font
};

/// A face's glyph font.
struct GlyphFontEntry {
    ImFontAtlas* atlas = nullptr;
    ImFont* face = nullptr;
    ImGuiID faceId = 0; ///< the face's FontId: another font may later take its address
    ImFont* glyphs = nullptr;
    std::vector<ShapingSource> sources;
    std::unordered_map<std::uint32_t, ImWchar> codes; ///< (source << 16 | glyph) -> code
    std::uint32_t nextCode = firstGlyphCode;
    std::optional<float> fallbackAdvance;
};

std::vector<std::unique_ptr<GlyphFontEntry>> glyphFontEntries;

bool atlasLoadsWithStb(const ImFontAtlas& atlas) { return colorFontLoader(atlas) != nullptr; }

/// The glyph font of `face`, made on first use; null when it can't have one.
GlyphFontEntry* glyphFontEntry(ImFont* face) {
    for (auto it = glyphFontEntries.begin(); it != glyphFontEntries.end(); ++it) {
        if ((*it)->face != face) continue;
        if ((*it)->faceId == face->FontId && (*it)->atlas == face->OwnerAtlas) return it->get();
        glyphFontEntries.erase(it); // another font at the address: the atlas was cleared, and the glyph font with it
        break;
    }
    ImFontAtlas* atlas = face->OwnerAtlas;
    if (!atlas || face->Sources.Size == 0 || !atlasLoadsWithStb(*atlas)) return nullptr;
    auto entry = std::make_unique<GlyphFontEntry>();
    entry->atlas = atlas;
    entry->face = face;
    entry->faceId = face->FontId;
    for (int i = 0; i < face->Sources.Size; ++i) {
        // A copy, taken before AddFont(): it may move the atlas' sources, and the face's pointers to them.
        ImFontConfig cfg = *face->Sources[i];
        cfg.FontLoaderData = nullptr;
        cfg.FontDataOwnedByAtlas = false; // the face's bytes, kept as long as the face (forgetGlyphFonts())
        cfg.MergeMode = i > 0;
        cfg.DstFont = entry->glyphs;
        ImFont* added = atlas->AddFont(&cfg);
        if (i == 0) entry->glyphs = added;
        if (!entry->glyphs) return nullptr;
    }
    entry->sources.resize(static_cast<std::size_t>(entry->glyphs->Sources.Size));
    for (int i = 0; i < entry->glyphs->Sources.Size; ++i)
        entry->sources[static_cast<std::size_t>(i)].emoji = entry->glyphs->Sources[i]->FontDataSize == 0;
    glyphFontEntries.push_back(std::move(entry));
    return glyphFontEntries.back().get();
}

bool excludedFrom(const ImFontConfig& src, char32_t c) {
    if (const ImWchar* r = src.GlyphExcludeRanges)
        for (; r[0] != 0; r += 2)
            if (c >= r[0] && c <= r[1]) return true;
    return false;
}

hb_font_t* shapingFont(GlyphFontEntry& e, int source);

/// Asks source `source`'s loader for the glyph of `c`, as ImGui does (a deferred source reads its font the first time
/// it is asked for an emoji); 0: none.
int loaderGlyph(GlyphFontEntry& e, int source, char32_t c) {
    ImFontConfig* src = e.glyphs->Sources[source];
    const ImFontLoader* loader = src->FontLoader ? src->FontLoader : e.atlas->FontLoader;
    const int glyph = loader->FontSrcGetGlyphIndexFromCodepoint(e.atlas, src, static_cast<ImWchar>(c));
    return glyph > 0 ? glyph : 0; // a deferred source's invisible characters are -1
}

/// The glyph of `c` in source `source`, as ImGui finds it (its exclusions kept); 0: none. An emoji font, once read,
/// answers for every character it has (a keycap's digit, which ImGui never asks it for): only a cluster asks it.
int sourceGlyph(GlyphFontEntry& e, int source, char32_t c) {
    const ImFontConfig& src = *e.glyphs->Sources[source];
    if (excludedFrom(src, c)) return 0;
    if (e.sources[static_cast<std::size_t>(source)].emoji) {
        if (isInvisible(c)) return 0;
        if (hb_font_t* font = shapingFont(e, source)) {
            hb_codepoint_t glyph = 0;
            return hb_font_get_nominal_glyph(font, c, &glyph) ? static_cast<int>(glyph) : 0;
        }
    }
    return loaderGlyph(e, source, c);
}

hb_buffer_t* shapingBuffer();

/// The source's HarfBuzz font, made once its bytes are there; null before (a deferred font not read yet) or when there
/// are none.
hb_font_t* shapingFont(GlyphFontEntry& e, int source) {
    ShapingSource& s = e.sources[static_cast<std::size_t>(source)];
    if (s.font) return s.font.get();
    const ImFontConfig& src = *e.glyphs->Sources[source];
    s.bytes = sourceFontBytes(src);
    if (s.bytes.empty()) return nullptr;
    hb_blob_t* blob =
        hb_blob_create(reinterpret_cast<const char*>(s.bytes.data()), static_cast<unsigned int>(s.bytes.size()),
                       HB_MEMORY_MODE_READONLY, nullptr, nullptr);
    hb_face_t* face = hb_face_create(blob, src.FontNo);
    hb_blob_destroy(blob);
    {
        // HarfBuzz makes its OpenType font functions with the first font and keeps them until the process ends (HB_TINY
        // frees nothing at exit): under a LeakIgnoreScope, as its Unicode functions are (unicodeFunctions()).
        static bool first = true;
        std::optional<platform::LeakIgnoreScope> ignore;
        if (std::exchange(first, false)) ignore.emplace();
        s.font.reset(hb_font_create(face));
    }
    // The stb_truetype loader's scale: the ascender to descender height (hhea) is the size, times the source's own
    // factors, and a deferred font's em scale (imlui.theme.color_font).
    hb_blob_t* hhea = hb_face_reference_table(face, HB_TAG('h', 'h', 'e', 'a'));
    unsigned int length = 0;
    const auto* table = reinterpret_cast<const unsigned char*>(hb_blob_get_data(hhea, &length));
    int height = 0;
    if (table && length >= 8) {
        const auto i16 = [&](unsigned int at) {
            return static_cast<int>(
                static_cast<std::int16_t>(static_cast<std::uint16_t>(table[at] << 8 | table[at + 1])));
        };
        height = i16(4) - i16(6);
    }
    hb_blob_destroy(hhea);
    hb_face_destroy(face);
    if (height <= 0) height = static_cast<int>(std::max(1u, hb_face_get_upem(hb_font_get_face(s.font.get()))));
    float scale = 1.0f / static_cast<float>(height);
    const float reference = e.glyphs->Sources[0]->SizePixels;
    if (src.MergeMode && src.SizePixels != 0.0f && reference != 0.0f) scale *= src.SizePixels / reference;
    s.scale = scale * src.ExtraSizeScale * deferredEmScale(src);
    return s.font.get();
}

ImWchar fallbackCode(const GlyphFontEntry& e) {
    return e.glyphs->FallbackChar != 0 ? e.glyphs->FallbackChar : static_cast<ImWchar>('?');
}

/// The glyph font's code point for glyph `glyph` of source `source`, remapped to it on first use; the fallback
/// character's for glyph 0 (none) and when the codes ran out.
ImWchar glyphCode(GlyphFontEntry& e, int source, unsigned int glyph) {
    if (glyph == 0 || glyph > 0xFFFF) return fallbackCode(e);
    const std::uint32_t key = static_cast<std::uint32_t>(source) << 16 | glyph;
    if (const auto it = e.codes.find(key); it != e.codes.end()) return it->second;
    const auto special = [&](std::uint32_t c) {
        return c == 0x2026 || c == 0xFFFD || c == e.glyphs->FallbackChar || c == e.glyphs->EllipsisChar;
    };
    while (e.nextCode <= lastGlyphCode && special(e.nextCode))
        ++e.nextCode;
    if (e.nextCode > lastGlyphCode) return fallbackCode(e);
    const auto code = static_cast<ImWchar>(e.nextCode++);
    e.glyphs->AddRemapCodepointToGlyphIndex(code, source, static_cast<int>(glyph));
    e.codes.emplace(key, code);
    return code;
}

/// The fallback character's advance at a font size of 1, as ImGui draws a character no source has.
float fallbackAdvance(GlyphFontEntry& e) {
    if (e.fallbackAdvance) return *e.fallbackAdvance;
    float advance = 0.0f;
    const auto c = static_cast<char32_t>(fallbackCode(e));
    for (int i = 0; i < e.glyphs->Sources.Size; ++i) {
        const int glyph = sourceGlyph(e, i, c);
        if (glyph == 0) continue;
        if (hb_font_t* font = shapingFont(e, i))
            advance = static_cast<float>(hb_font_get_glyph_h_advance(font, static_cast<hb_codepoint_t>(glyph))) *
                      e.sources[static_cast<std::size_t>(i)].scale;
        break;
    }
    e.fallbackAdvance = advance;
    return advance;
}

// ---------------------------------------------------------------- a paragraph

constexpr char32_t variationSelectorText = 0xFE0E;
constexpr char32_t variationSelectorEmoji = 0xFE0F;
constexpr char32_t zeroWidthJoinerChar = 0x200D;

/// A glyph of a shaped run, at a font size of 1.
struct RunGlyph {
    ImWchar code = 0;
    std::uint32_t cluster = 0; ///< the paragraph's code point HarfBuzz's cluster starts at
    float advance = 0.0f;
    float x = 0.0f;
    float y = 0.0f;
};

struct ShapingRun {
    std::uint32_t begin = 0;
    std::uint32_t end = 0;
    std::vector<RunGlyph> glyphs; ///< in HarfBuzz's order: display order within the run
};

struct ShapedParagraph {
    std::vector<ShapingRun> runs;
    std::vector<std::uint8_t> levels; ///< per code point
    std::uint8_t baseLevel = 0;
    std::vector<float> advance;           ///< per code point: its HarfBuzz cluster's advance, on its first one
    std::vector<std::uint32_t> clusterOf; ///< per code point: the code point its HarfBuzz cluster starts at
    std::vector<char> breakable;          ///< per code point: a line may start there (a cluster's start)
    std::vector<char> clusterStarts;      ///< per code point: a cluster of ours (unicode.cppm's) starts there
    std::vector<std::pair<std::uint32_t, std::uint32_t>> glyphsOf; ///< per HarfBuzz cluster start: run, first glyph
    std::vector<std::uint32_t> glyphCount;                         ///< per HarfBuzz cluster start
};

struct HbBufferDeleter {
    void operator()(hb_buffer_t* b) const { hb_buffer_destroy(b); }
};

/// The one buffer every run is shaped in (main thread only).
hb_buffer_t* shapingBuffer() {
    static std::unique_ptr<hb_buffer_t, HbBufferDeleter> buffer = [] {
        (void)unicodeFunctions(); // first: the buffer takes them
        return std::unique_ptr<hb_buffer_t, HbBufferDeleter>{hb_buffer_create()};
    }();
    return buffer.get();
}

bool isBlank(char32_t c) { return c == ' ' || c == '\t' || c == 0x3000; }

/// Whether the cluster starting at `c` takes the font before it when that has it: a character of no script of its own.
bool followsFontBefore(hb_script_t script) {
    return script == HB_SCRIPT_COMMON || script == HB_SCRIPT_INHERITED || script == HB_SCRIPT_UNKNOWN;
}

/// Whether `c` may have an emoji look (a keycap's base, or a symbol from U+00A9 on): what a variation selector picks a
/// look for. Elsewhere (after a space, a letter) it asks for nothing, and no emoji font is read for it.
bool mayBeEmoji(char32_t c) {
    return (c >= '0' && c <= '9') || c == '#' || c == '*' || (c >= 0xA9 && !isBlank(c) && !isInvisible(c));
}

/// The source of the cluster `text[a, b)`: see the module comment. -1: none has its first character.
int clusterSource(GlyphFontEntry& e, std::span<const std::uint32_t> text, std::size_t a, std::size_t b, int before,
                  bool commonScript) {
    const int count = e.glyphs->Sources.Size;
    bool emojiFirst = false, emojiLast = false;
    for (std::size_t k = a + 1; k < b && mayBeEmoji(text[a]); ++k) {
        emojiFirst = emojiFirst || text[k] == variationSelectorEmoji;
        emojiLast = emojiLast || text[k] == variationSelectorText;
    }
    const auto covers = [&](int source) {
        if (sourceGlyph(e, source, text[a]) == 0) return false;
        for (std::size_t k = a + 1; k < b; ++k)
            if (!isInvisible(text[k]) && sourceGlyph(e, source, text[k]) == 0) return false;
        return true;
    };
    // Not after an emoji font: a copyright sign after an emoji keeps its text look.
    if (commonScript && before >= 0 && !e.sources[static_cast<std::size_t>(before)].emoji && !emojiFirst &&
        !emojiLast && covers(before))
        return before;
    // The emoji look asked for: the emoji fonts are read (once), whatever the cluster's first character is.
    if (emojiFirst)
        for (int i = 0; i < count; ++i)
            if (e.sources[static_cast<std::size_t>(i)].emoji) loaderGlyph(e, i, U'\U0001F600');
    std::array<int, 64> order{};
    int n = 0;
    const auto add = [&](bool emoji) {
        for (int i = 0; i < count && n < static_cast<int>(order.size()); ++i)
            if (e.sources[static_cast<std::size_t>(i)].emoji == emoji) order[static_cast<std::size_t>(n++)] = i;
    };
    if (emojiFirst || emojiLast) {
        add(emojiFirst);
        add(!emojiFirst);
    } else {
        for (int i = 0; i < count && n < static_cast<int>(order.size()); ++i)
            order[static_cast<std::size_t>(n++)] = i;
    }
    int withFirst = -1;
    for (int k = 0; k < n; ++k) {
        const int source = order[static_cast<std::size_t>(k)];
        if (covers(source)) return source;
        if (withFirst < 0 && sourceGlyph(e, source, text[a]) != 0) withFirst = source;
    }
    return withFirst;
}

void shapeRun(GlyphFontEntry& e, std::span<const std::uint32_t> text, ShapingRun& run, int source, hb_script_t script,
              std::uint8_t level) {
    hb_font_t* font = source >= 0 ? shapingFont(e, source) : nullptr;
    if (!font) {
        // No font to shape with (no source has the characters): each cluster the fallback character, as ImGui draws
        // one.
        for (std::uint32_t k = run.begin; k < run.end; ++k)
            if (!isInvisible(text[k]) && (k == run.begin || !extendsCluster(text[k])))
                run.glyphs.push_back({fallbackCode(e), k, fallbackAdvance(e), 0.0f, 0.0f});
        if (level % 2 == 1) std::ranges::reverse(run.glyphs);
        return;
    }
    hb_buffer_t* buffer = shapingBuffer();
    hb_buffer_clear_contents(buffer);
    hb_buffer_set_direction(buffer, level % 2 == 1 ? HB_DIRECTION_RTL : HB_DIRECTION_LTR);
    hb_buffer_set_script(buffer, script);
    unsigned int flags = HB_BUFFER_FLAG_REMOVE_DEFAULT_IGNORABLES;
    if (run.begin == 0) flags |= HB_BUFFER_FLAG_BOT;
    if (run.end == text.size()) flags |= HB_BUFFER_FLAG_EOT;
    hb_buffer_set_flags(buffer, static_cast<hb_buffer_flags_t>(flags));
    hb_buffer_add_codepoints(buffer, text.data(), static_cast<int>(text.size()), run.begin,
                             static_cast<int>(run.end - run.begin));
    hb_shape(font, buffer, nullptr, 0);
    unsigned int count = 0;
    const hb_glyph_info_t* infos = hb_buffer_get_glyph_infos(buffer, &count);
    const hb_glyph_position_t* positions = hb_buffer_get_glyph_positions(buffer, &count);
    const float scale = e.sources[static_cast<std::size_t>(source)].scale;
    run.glyphs.reserve(count);
    for (unsigned int i = 0; i < count; ++i) {
        RunGlyph g;
        g.cluster = infos[i].cluster;
        if (infos[i].codepoint == 0) {
            g.code = fallbackCode(e);
            g.advance = fallbackAdvance(e);
        } else {
            g.code = glyphCode(e, source, infos[i].codepoint);
            g.advance = static_cast<float>(positions[i].x_advance) * scale;
            g.x = static_cast<float>(positions[i].x_offset) * scale;
            g.y = -static_cast<float>(positions[i].y_offset) * scale;
        }
        run.glyphs.push_back(g);
    }
}

/// The scripts of `text`, Common and Inherited resolved to their neighbours' (the one before, else the one after).
std::vector<hb_script_t> resolvedScripts(std::span<const std::uint32_t> text) {
    hb_unicode_funcs_t* unicode = unicodeFunctions();
    std::vector<hb_script_t> scripts(text.size());
    hb_script_t last = HB_SCRIPT_INVALID;
    for (std::size_t i = 0; i < text.size(); ++i) {
        const hb_script_t s = hb_unicode_script(unicode, text[i]);
        if (!followsFontBefore(s)) last = s;
        scripts[i] = followsFontBefore(s) ? last : s;
    }
    hb_script_t next = HB_SCRIPT_COMMON;
    for (std::size_t i = text.size(); i-- > 0;) {
        if (scripts[i] == HB_SCRIPT_INVALID)
            scripts[i] = next;
        else
            next = scripts[i];
    }
    return scripts;
}

/// The bidi levels of `text` (one per code point) and its base level; all 0 without a right-to-left character.
std::uint8_t bidiLevels(std::span<const std::uint32_t> text, std::vector<std::uint8_t>& levels) {
    levels.assign(text.size(), 0);
    if (std::ranges::none_of(text, [](std::uint32_t c) { return isRightToLeft(static_cast<char32_t>(c)); })) return 0;
    const SBCodepointSequence sequence{SBStringEncodingUTF32, text.data(), text.size()};
    SBAlgorithmRef algorithm = SBAlgorithmCreate(&sequence);
    if (!algorithm) return 0;
    std::uint8_t base = 0;
    for (SBUInteger at = 0; at < text.size();) {
        SBParagraphRef paragraph = SBAlgorithmCreateParagraph(algorithm, at, text.size() - at, SBLevelDefaultLTR);
        if (!paragraph) break;
        const SBUInteger length = SBParagraphGetLength(paragraph);
        const SBLevel* lv = SBParagraphGetLevelsPtr(paragraph);
        for (SBUInteger k = 0; k < length && at + k < text.size(); ++k)
            levels[at + k] = lv[k];
        if (at == 0) base = SBParagraphGetBaseLevel(paragraph);
        SBParagraphRelease(paragraph);
        if (length == 0) break;
        at += length;
    }
    SBAlgorithmRelease(algorithm);
    return base;
}

ShapedParagraph shapeParagraph(GlyphFontEntry& e, std::span<const std::uint32_t> text) {
    ShapedParagraph p;
    const std::size_t n = text.size();
    p.baseLevel = bidiLevels(text, p.levels);
    const std::vector<hb_script_t> scripts = resolvedScripts(text);
    // The clusters: where each starts, and its source.
    std::vector<char> starts(n, 0);
    std::size_t indicators = 0; // regional indicators in a row
    for (std::size_t i = 0; i < n; ++i) {
        const auto c = static_cast<char32_t>(text[i]);
        bool joined = i > 0 && (extendsCluster(c) || text[i - 1] == zeroWidthJoinerChar);
        if (isRegionalIndicator(c)) {
            if (!joined && indicators % 2 == 1) joined = true;
            ++indicators;
        } else if (!extendsCluster(c)) {
            indicators = 0;
        }
        starts[i] = joined ? 0 : 1;
    }
    std::vector<int> sources(n, -1);
    int before = -1;
    for (std::size_t a = 0; a < n;) {
        std::size_t b = a + 1;
        while (b < n && !starts[b])
            ++b;
        const hb_script_t own = hb_unicode_script(unicodeFunctions(), text[a]);
        int source = clusterSource(e, text, a, b, before, followsFontBefore(own));
        if (source < 0) source = before >= 0 ? before : 0; // no source has it: the fallback character
        std::fill(sources.begin() + static_cast<std::ptrdiff_t>(a), sources.begin() + static_cast<std::ptrdiff_t>(b),
                  source);
        before = source;
        a = b;
    }
    // The runs: one source, script and level, broken at cluster starts.
    for (std::size_t a = 0; a < n;) {
        std::size_t b = a + 1;
        while (b < n &&
               (!starts[b] || (sources[b] == sources[a] && scripts[b] == scripts[a] && p.levels[b] == p.levels[a])))
            ++b;
        ShapingRun run;
        run.begin = static_cast<std::uint32_t>(a);
        run.end = static_cast<std::uint32_t>(b);
        shapeRun(e, text, run, sources[a], scripts[a], p.levels[a]);
        p.runs.push_back(std::move(run));
        a = b;
    }
    // HarfBuzz's clusters: their starts (where a line may break when a cluster of ours starts there too), each one's
    // glyphs and advance.
    p.advance.assign(n, 0.0f);
    p.clusterOf.assign(n, 0);
    p.glyphsOf.assign(n, {0, 0});
    p.glyphCount.assign(n, 0);
    std::vector<char> hbStarts(n, 0);
    for (std::size_t r = 0; r < p.runs.size(); ++r) {
        const ShapingRun& run = p.runs[r];
        hbStarts[run.begin] = 1;
        for (std::size_t g = 0; g < run.glyphs.size(); ++g) {
            const RunGlyph& glyph = run.glyphs[g];
            const std::uint32_t c = std::clamp(glyph.cluster, run.begin, run.end - 1);
            hbStarts[c] = 1;
            p.advance[c] += glyph.advance;
            if (p.glyphCount[c] == 0) p.glyphsOf[c] = {static_cast<std::uint32_t>(r), static_cast<std::uint32_t>(g)};
            ++p.glyphCount[c];
        }
    }
    p.breakable.assign(n, 0);
    std::uint32_t current = 0;
    for (std::size_t i = 0; i < n; ++i) {
        if (hbStarts[i]) current = static_cast<std::uint32_t>(i);
        p.clusterOf[i] = current;
        p.breakable[i] = hbStarts[i] && starts[i] ? 1 : 0;
    }
    p.clusterStarts = std::move(starts);
    return p;
}

struct LineSpan {
    std::uint32_t begin = 0;
    std::uint32_t end = 0;
};

/// The lines of paragraph `p` (of `text`) wrapped `wrap` wide (0: one line).
std::vector<LineSpan> breakLines(const ShapedParagraph& p, std::span<const std::uint32_t> text, float wrap) {
    const auto n = static_cast<std::uint32_t>(text.size());
    std::vector<LineSpan> lines;
    if (wrap <= 0.0f || n == 0) {
        lines.push_back({0, n});
        return lines;
    }
    const auto nextBreak = [&](std::uint32_t k) {
        ++k;
        while (k < n && !p.breakable[k])
            ++k;
        return k;
    };
    const auto width = [&](std::uint32_t a, std::uint32_t b) {
        float w = 0.0f;
        for (std::uint32_t k = a; k < b; ++k)
            w += p.advance[k];
        return w;
    };
    constexpr auto none = std::numeric_limits<std::uint32_t>::max();
    std::uint32_t start = 0, wordEnd = none;
    float used = 0.0f;
    bool blankBefore = false;
    for (std::uint32_t k = 0; k < n;) {
        const std::uint32_t next = nextBreak(k);
        const float w = width(k, next);
        if (isBlank(static_cast<char32_t>(text[k]))) {
            if (!blankBefore) wordEnd = k;
            used += w;
            blankBefore = true;
            k = next;
            continue;
        }
        if (used + w > wrap && k > start) {
            const std::uint32_t end = wordEnd != none && wordEnd > start ? wordEnd : k;
            lines.push_back({start, end});
            start = end;
            while (start < n && isBlank(static_cast<char32_t>(text[start])))
                ++start;
            used = 0.0f;
            wordEnd = none;
            blankBefore = false;
            k = start;
            continue;
        }
        used += w;
        blankBefore = false;
        k = next;
    }
    if (start < n || lines.empty()) lines.push_back({start, n});
    return lines;
}

/// Adds to `line` the caret pieces of the HarfBuzz cluster at code point `c` (of the line ending at `lineEnd`), drawn
/// from `left` to `right`: one per cluster of ours starting in it (and one for the rest of a cluster begun before it),
/// sharing its width evenly, left to right. Their bytes are the paragraph's code point indices, made bytes later.
void addCaretPieces(const ShapedParagraph& p, std::uint32_t c, std::uint32_t lineEnd, float left, float right,
                    bool rightToLeft, ShapedLine& line) {
    std::array<std::uint32_t, 16> cuts{};
    std::size_t n = 0;
    cuts[n++] = c;
    std::uint32_t end = c + 1;
    for (; end < lineEnd && p.clusterOf[end] == c; ++end)
        if (p.clusterStarts[end] && n + 1 < cuts.size()) cuts[n++] = end;
    cuts[n] = end;
    const float share = (right - left) / static_cast<float>(n);
    for (std::size_t i = 0; i < n; ++i) {
        // Left to right: the logical first piece is on the left of a left-to-right cluster, on the right of the other.
        const std::size_t j = rightToLeft ? n - 1 - i : i;
        line.clusters.push_back({.begin = cuts[j],
                                 .end = cuts[j + 1],
                                 .left = left + share * static_cast<float>(i),
                                 .right = i + 1 == n ? right : left + share * static_cast<float>(i + 1),
                                 .rightToLeft = rightToLeft,
                                 .start = p.clusterStarts[cuts[j]] != 0});
    }
}

/// Line `span` of paragraph `p` in display order: its glyphs placed from x 0, its width, and its caret pieces when
/// `withClusters`.
ShapedLine displayLine(const ShapedParagraph& p, std::span<const std::uint32_t> text, LineSpan span,
                       bool withClusters) {
    ShapedLine line;
    if (span.end <= span.begin) return line;
    std::vector<std::uint32_t> order(span.end - span.begin);
    std::iota(order.begin(), order.end(), span.begin);
    std::vector<std::uint8_t> levels(p.levels.begin() + static_cast<std::ptrdiff_t>(span.begin),
                                     p.levels.begin() + static_cast<std::ptrdiff_t>(span.end));
    // L1: the blanks at the line's end take the paragraph's level.
    for (std::size_t k = levels.size(); k-- > 0 && isBlank(static_cast<char32_t>(text[span.begin + k]));)
        levels[k] = p.baseLevel;
    // The level each code point is put in order by: its direction on the line.
    std::vector<std::uint8_t> lineLevels;
    if (withClusters) lineLevels = levels;
    // L2: from the highest level to the lowest odd one, each stretch at that level or higher reversed.
    const std::uint8_t highest = levels.empty() ? 0 : *std::ranges::max_element(levels);
    std::uint8_t lowestOdd = 255;
    for (const std::uint8_t l : levels)
        if (l % 2 == 1) lowestOdd = std::min(lowestOdd, l);
    for (int level = highest; level >= lowestOdd && level > 0; --level) {
        for (std::size_t k = 0; k < order.size();) {
            if (levels[k] < level) {
                ++k;
                continue;
            }
            std::size_t end = k;
            while (end < order.size() && levels[end] >= level)
                ++end;
            std::reverse(order.begin() + static_cast<std::ptrdiff_t>(k),
                         order.begin() + static_cast<std::ptrdiff_t>(end));
            std::reverse(levels.begin() + static_cast<std::ptrdiff_t>(k),
                         levels.begin() + static_cast<std::ptrdiff_t>(end));
            k = end;
        }
    }
    // Each HarfBuzz cluster's glyphs once, where its code points are.
    float x = 0.0f;
    std::uint32_t last = std::numeric_limits<std::uint32_t>::max();
    for (const std::uint32_t k : order) {
        const std::uint32_t c = p.clusterOf[k];
        if (c == last) continue;
        last = c;
        const float left = x;
        const auto [run, first] = p.glyphsOf[c];
        for (std::uint32_t g = 0; g < p.glyphCount[c]; ++g) {
            const RunGlyph& glyph = p.runs[run].glyphs[first + g];
            line.glyphs.push_back({glyph.code, x + glyph.x, glyph.y});
            x += glyph.advance;
        }
        if (withClusters) addCaretPieces(p, c, span.end, left, x, lineLevels[c - span.begin] % 2 == 1, line);
    }
    line.width = x;
    return line;
}

} // namespace

bool canShape(ImFont* face) { return face && face->OwnerAtlas && atlasLoadsWithStb(*face->OwnerAtlas); }

std::optional<ShapedText> shapeText(ImFont* face, std::string_view s, float wrap, bool withClusters) {
    if (!canShape(face)) return std::nullopt;
    GlyphFontEntry* e = glyphFontEntry(face);
    if (!e) return std::nullopt;
    std::vector<char32_t> codepoints;
    std::vector<std::uint32_t> offsets;
    decodeUtf8(s, codepoints, offsets);
    // What is shaped: a tab as a space, a carriage return as nothing (ImGui skips it).
    std::vector<std::uint32_t> text(codepoints.size());
    for (std::size_t i = 0; i < codepoints.size(); ++i)
        text[i] = codepoints[i] == '\t'   ? ' '
                  : codepoints[i] == '\r' ? 0x200B
                                          : static_cast<std::uint32_t>(codepoints[i]);
    ShapedText out;
    out.glyphFont = e->glyphs;
    out.withClusters = withClusters;
    for (std::size_t a = 0; a <= text.size();) {
        std::size_t b = a;
        while (b < text.size() && text[b] != '\n')
            ++b;
        // A '\n' at the end starts no line, as ImGui counts them; empty text is one empty line.
        if (a == text.size() && a > 0) break;
        const std::span<const std::uint32_t> paragraph{text.data() + a, b - a};
        const ShapedParagraph p = shapeParagraph(*e, paragraph);
        const std::size_t before = out.lines.size();
        for (const LineSpan span : breakLines(p, paragraph, wrap)) {
            ShapedLine line = displayLine(p, paragraph, span, withClusters);
            line.begin = offsets[a + span.begin];
            line.end = offsets[a + span.end];
            for (ShapedCluster& c : line.clusters) {
                c.begin = offsets[a + c.begin];
                c.end = offsets[a + c.end];
            }
            out.width = std::max(out.width, line.width);
            out.lines.push_back(std::move(line));
        }
        out.lastUncounted =
            a > 0 && b == text.size() && out.lines.size() == before + 1 && out.lines.back().width <= 0.0f;
        a = b + 1;
    }
    return out;
}

void forgetGlyphFonts(ImFont* face) {
    if (!face) {
        glyphFontEntries.clear();
        return;
    }
    for (auto it = glyphFontEntries.begin(); it != glyphFontEntries.end(); ++it) {
        if ((*it)->face != face) continue;
        if ((*it)->faceId == face->FontId && (*it)->atlas == face->OwnerAtlas) (*it)->atlas->RemoveFont((*it)->glyphs);
        glyphFontEntries.erase(it);
        return;
    }
}

std::size_t glyphFontCount() { return glyphFontEntries.size(); }

std::optional<GlyphOfCode> glyphOfCode(ImFont* face, ImWchar code) {
    for (const auto& e : glyphFontEntries) {
        if (e->face != face || e->faceId != face->FontId) continue;
        for (const auto& [key, c] : e->codes) {
            if (c != code) continue;
            const auto source = static_cast<int>(key >> 16);
            return GlyphOfCode{source, static_cast<int>(key & 0xFFFF),
                               e->sources[static_cast<std::size_t>(source)].emoji};
        }
    }
    return std::nullopt;
}

ImFont* glyphFontOf(ImFont* face) {
    for (const auto& e : glyphFontEntries)
        if (e->face == face && e->faceId == face->FontId) return e->glyphs;
    return nullptr;
}

} // namespace imlui::textshaping
