// What the textshaping feature asks of a character: whether text with it needs shaping (ImGui's one glyph per
// character draws it wrong), whether it is written right to left, and where the clusters are, the characters that
// draw together and must not be cut apart (a letter and its marks, an emoji with its joiners, variation selectors,
// skin tone and tags, a pair of regional indicators). Clusters here are close to Unicode's grapheme clusters, what
// font choice, wrapping and cutting need; HarfBuzz's Unicode data gives the marks.
module;

#include "hb.h"

export module imlui.features.textshaping.unicode;

import std;

import imgui;
import imlui.platform.leak_report;

export namespace imlui::textshaping {

/// HarfBuzz's Unicode functions (its own data). HarfBuzz makes them on first use and keeps them until the process ends
/// (HB_TINY frees nothing at exit): made here under a LeakIgnoreScope, so a debug build's exit leak report doesn't
/// count them.
[[nodiscard]] hb_unicode_funcs_t* unicodeFunctions();

/// Whether text with `c` needs shaping: the scripts that join, reorder or stack (Hebrew, Arabic, the Indic and
/// Southeast Asian scripts, ...), combining marks, joiners and bidi controls, variation selectors, skin tones, regional
/// indicators and tags.
[[nodiscard]] bool needsShaping(char32_t c);
/// Whether text with `c` may need reordering: a right-to-left letter or a right-to-left control.
[[nodiscard]] bool isRightToLeft(char32_t c);
/// Whether `c` belongs to the cluster before it whatever that is: a mark, a zero width joiner, a variation selector,
/// a skin tone, a tag.
[[nodiscard]] bool extendsCluster(char32_t c);
/// A regional indicator (half of a flag).
[[nodiscard]] bool isRegionalIndicator(char32_t c);
/// Whether `c` takes no room and needn't be in a font (the joiners, variation selectors and tags): font choice
/// doesn't ask for it.
[[nodiscard]] bool isInvisible(char32_t c);

/// The code points of `s` (as ImGui reads them: an invalid byte is U+FFFD) and where each starts in it; `offsets`
/// gets one more, s.size().
void decodeUtf8(std::string_view s, std::vector<char32_t>& codepoints, std::vector<std::uint32_t>& offsets);

/// The start of the cluster that holds byte `at` (< s.size()) of `s`.
[[nodiscard]] std::size_t clusterStartIn(std::string_view s, std::size_t at);

/// Whether `s` holds a character needsShaping() takes. Pure ASCII is answered by its bytes alone.
[[nodiscard]] bool textNeedsShaping(std::string_view s);

} // namespace imlui::textshaping

module :private;

namespace imlui::textshaping {

namespace {

struct ShapingRange {
    char32_t first, last;
};

constexpr std::array shapingRanges = std::to_array<ShapingRange>({
    {0x0300, 0x036F},   // combining diacritical marks
    {0x0483, 0x0489},   // Cyrillic combining marks
    {0x0591, 0x08FF},   // Hebrew, Arabic, Syriac, Thaana, NKo, Samaritan, Mandaic, Arabic extended
    {0x0900, 0x0DFF},   // Devanagari to Sinhala
    {0x0E00, 0x0FFF},   // Thai, Lao, Tibetan
    {0x1000, 0x109F},   // Myanmar
    {0x1100, 0x11FF},   // Hangul Jamo (conjoining)
    {0x1700, 0x18AF},   // the Philippine scripts, Khmer, Mongolian
    {0x1900, 0x1AFF},   // Limbu to Tai Tham, combining marks extended
    {0x1B00, 0x1CFF},   // Balinese to the Vedic extensions
    {0x1DC0, 0x1DFF},   // combining marks supplement
    {0x200C, 0x200F},   // zero width (non-)joiner, left-to-right and right-to-left marks
    {0x202A, 0x202E},   // bidi embeddings and overrides
    {0x2066, 0x2069},   // bidi isolates
    {0x20D0, 0x20FF},   // combining marks for symbols (the keycap)
    {0xA800, 0xABFF},   // Syloti Nagri to Meetei Mayek
    {0xFB1D, 0xFDFF},   // Hebrew and Arabic presentation forms
    {0xFE00, 0xFE0F},   // variation selectors
    {0xFE20, 0xFE2F},   // combining half marks
    {0xFE70, 0xFEFE},   // Arabic presentation forms B
    {0x10800, 0x11FFF}, // historic right-to-left and Brahmic scripts
    {0x1E800, 0x1EFFF}, // Mende Kikakui, Adlam, Arabic mathematical symbols
    {0x1F1E6, 0x1F1FF}, // regional indicators
    {0x1F3FB, 0x1F3FF}, // skin tones
    {0xE0020, 0xE007F}, // tags
    {0xE0100, 0xE01EF}, // variation selectors supplement
});

constexpr std::array rightToLeftRanges = std::to_array<ShapingRange>({
    {0x0590, 0x08FF},
    {0x200F, 0x200F},
    {0x202B, 0x202B},
    {0x202E, 0x202E},
    {0x2067, 0x2067},
    {0xFB1D, 0xFDFF},
    {0xFE70, 0xFEFF},
    {0x10800, 0x10FFF},
    {0x1E800, 0x1EFFF},
});

static_assert(std::ranges::is_sorted(shapingRanges, {}, &ShapingRange::first));
static_assert(std::ranges::is_sorted(rightToLeftRanges, {}, &ShapingRange::first));

bool inShapingRanges(std::span<const ShapingRange> ranges, char32_t c) {
    const auto it = std::ranges::upper_bound(ranges, c, {}, &ShapingRange::first);
    return it != ranges.begin() && c <= std::prev(it)->last;
}

constexpr char32_t zeroWidthJoiner = 0x200D;

/// The code point that ends just before byte `at` of `s`, and where it starts.
std::pair<char32_t, std::size_t> codepointBefore(std::string_view s, std::size_t at) {
    std::size_t start = at;
    while (start > 0 && at - start < 4) {
        --start;
        if ((static_cast<unsigned char>(s[start]) & 0xC0) != 0x80) break;
    }
    unsigned int c = 0;
    ImTextCharFromUtf8(&c, s.data() + start, s.data() + at);
    return {static_cast<char32_t>(c), start};
}

} // namespace

hb_unicode_funcs_t* unicodeFunctions() {
    static hb_unicode_funcs_t* const functions = [] {
        const platform::LeakIgnoreScope ignore;
        return hb_unicode_funcs_get_default();
    }();
    return functions;
}

bool needsShaping(char32_t c) { return c >= 0x0300 && inShapingRanges(shapingRanges, c); }

bool isRightToLeft(char32_t c) { return c >= 0x0590 && inShapingRanges(rightToLeftRanges, c); }

bool isRegionalIndicator(char32_t c) { return c >= 0x1F1E6 && c <= 0x1F1FF; }

bool isInvisible(char32_t c) {
    return c == 0x200C || c == zeroWidthJoiner || (c >= 0xFE00 && c <= 0xFE0F) || (c >= 0xE0020 && c <= 0xE007F) ||
           (c >= 0xE0100 && c <= 0xE01EF);
}

bool extendsCluster(char32_t c) {
    if (c < 0x0300) return false;
    if (c == zeroWidthJoiner || (c >= 0xFE00 && c <= 0xFE0F) || (c >= 0x1F3FB && c <= 0x1F3FF) ||
        (c >= 0xE0020 && c <= 0xE007F) || (c >= 0xE0100 && c <= 0xE01EF))
        return true;
    switch (hb_unicode_general_category(unicodeFunctions(), c)) {
    case HB_UNICODE_GENERAL_CATEGORY_NON_SPACING_MARK:
    case HB_UNICODE_GENERAL_CATEGORY_SPACING_MARK:
    case HB_UNICODE_GENERAL_CATEGORY_ENCLOSING_MARK: return true;
    default: return false;
    }
}

void decodeUtf8(std::string_view s, std::vector<char32_t>& codepoints, std::vector<std::uint32_t>& offsets) {
    codepoints.clear();
    offsets.clear();
    const char* p = s.data();
    const char* end = p + s.size();
    while (p < end) {
        unsigned int c = 0;
        const int n = ImTextCharFromUtf8(&c, p, end);
        offsets.push_back(static_cast<std::uint32_t>(p - s.data()));
        codepoints.push_back(static_cast<char32_t>(c));
        p += std::max(1, n);
    }
    offsets.push_back(static_cast<std::uint32_t>(s.size()));
}

std::size_t clusterStartIn(std::string_view s, std::size_t at) {
    while (at > 0 && (static_cast<unsigned char>(s[at]) & 0xC0) == 0x80)
        --at;
    // Back over what joins the code point at `at` to the one before it; a bounded walk, as clusters are short.
    for (int steps = 0; at > 0 && steps < 64; ++steps) {
        unsigned int c = 0;
        ImTextCharFromUtf8(&c, s.data() + at, s.data() + s.size());
        const auto [before, beforeAt] = codepointBefore(s, at);
        bool joined = extendsCluster(static_cast<char32_t>(c)) || before == zeroWidthJoiner;
        if (!joined && isRegionalIndicator(static_cast<char32_t>(c))) {
            // The second of a pair when an odd number of indicators come before it in their run, which what extends a
            // cluster doesn't end (as the layout counts them, however long the run).
            std::size_t count = 0;
            for (std::size_t p = at; p > 0;) {
                const auto [r, rAt] = codepointBefore(s, p);
                if (isRegionalIndicator(r))
                    ++count;
                else if (!extendsCluster(r))
                    break;
                p = rAt;
            }
            joined = count % 2 == 1;
        }
        if (!joined) break;
        at = beforeAt;
    }
    return at;
}

bool textNeedsShaping(std::string_view s) {
    const auto* p = reinterpret_cast<const unsigned char*>(s.data());
    const auto* end = p + s.size();
    while (p < end && *p < 0x80)
        ++p;
    while (p < end) {
        if (*p < 0x80) {
            ++p;
            continue;
        }
        unsigned int c = 0;
        const int n = ImTextCharFromUtf8(&c, reinterpret_cast<const char*>(p), reinterpret_cast<const char*>(end));
        if (needsShaping(static_cast<char32_t>(c))) return true;
        p += std::max(1, n);
    }
    return false;
}

} // namespace imlui::textshaping
