// checkFont(): a structural check of TrueType/OpenType font data before it goes to ImGui.
//
// ImGui parses fonts with stb_truetype, which trusts the data: offsets are read without bounds checks, and data it
// doesn't expect trips IM_ASSERT_USER_ERROR or STBTT_assert, which abort the program. checkFont() walks everything
// stb_truetype reads when a font is added (stbtt_GetFontOffsetForIndex, stbtt_InitFont), when a glyph is looked up
// (the character map, glyph locations, metrics, the CFF indexes) and when it is rasterized (stbtt_GetGlyphShape), and
// rejects data that would make it read out of bounds, assert, or recurse without end. The tables are checked whole;
// glyphs only as far as ImGui can use them: ImGui asks stb_truetype for glyphs by code point alone, so only a glyph
// the character map gives for a code point ImGui can ask for (drawableGlyphs()) is ever measured or drawn, and with it
// the parts of a composite one. Fonts carry glyphs nothing maps to (alternates, ligatures, placeholders), and a flaw
// there harms nothing. Those glyphs' TrueType outlines (glyf) are decoded the way stb_truetype decodes them (class
// Outlines): every byte of a simple glyph, every part of a composite one, recursively. CFF outlines are programs:
// stb_truetype runs a glyph's charstring to get its box (stbtt_GetGlyphBox, which ImGui calls for every glyph it
// loads) and its shape, and a broken program trips an STBTT_assert there. Once the structure is known to be sound,
// checkFont() runs those glyphs' charstrings through its own copy of stb_truetype, whose STBTT_assert records the
// failure instead of aborting (module stb_truetype). Before that it counts their work, which nested subroutines could
// multiply without end (checkCharstringWork()). A font with color glyphs (COLR and CPAL, imlui.theme.color_tables) has
// its tables checked whole, and the layers of the color glyphs ImGui can draw count as glyphs it draws: the color font
// loader (imlui.theme.color_font) rasterizes each of them and lays them over each other, every time it draws the glyph,
// so their outlines together may take no more work than a few large glyphs, their union must fit the atlas as one
// glyph's box does, and the areas of their boxes together may be at most maxColorLayerArea font sizes squared
// (checkColorGlyphs()): what drawing them costs, rasterizing and compositing, grows with that. The loader bounds its
// bitmaps and that work at any size too.
export module imlui.theme.font_check;

import std;

import imlui.theme.color_tables;
import stb_truetype;

export namespace imlui {

/// Why `bytes` can't be handed to ImGui as a font (font 0 of a collection): `not a TrueType/OpenType font` when the
/// signature is wrong, else what is broken (`table 'glyf' lies outside the file`). nullopt when the font is fine.
[[nodiscard]] std::optional<std::string> checkFont(std::span<const std::byte> bytes);

/// The message checkFont() returns for data that doesn't start like a font at all.
constexpr std::string_view notAFont = "not a TrueType/OpenType font";

/// How a font (font 0 of a collection) is scaled and placed by its vertical metrics.
struct FontMetrics {
    /// What to multiply ImGui's scale with (ImFontConfig::ExtraSizeScale) so that the font is drawn at its em size, as
    /// CSS, Android and the design specs mean a font size: (ascender - descender) / unitsPerEm. ImGui makes the font's
    /// height, ascender to descender, the size, which draws text smaller than asked (14px Roboto at an em of 10.6px).
    float emScale = 1.0f;
    /// The baseline in ImGui's line, as a fraction of it from the top: ascender / (ascender - descender).
    float baseline = 1.0f;
};
/// The metrics of `bytes`. emScale is 1 (ImGui's scale) when the font doesn't give a usable em: unitsPerEm is outside
/// the format's 16 to 16384, or the height isn't between a half and four of it (real fonts: 0.86 to 2.7). Both are 1
/// when the font has no tables to read or no height (checkFont() rejects it).
[[nodiscard]] FontMetrics fontMetrics(std::span<const std::byte> bytes);

/// The highest code point ImGui asks a font for (an ImWchar is 32 bits). The glyphs checkFont() checks are those
/// stbtt_FindGlyphIndex gives for code points 0 to this one, except glyph 0, and the parts of composite ones.
constexpr int lastCodepoint = 0x10FFFF;

/// Whether a glyph with a box `w` by `h` units fits ImGui's font atlas at any text size; `size` is the units drawn as
/// large as the font size (the em, or the font's height where that is what ImGui scales). ImGui gives a glyph a bitmap
/// of its box's size, and one that finds no room in the atlas (8192 pixels a side) trips an IM_ASSERT ("Out of texture
/// memory"). Text is at most typography's maxTextPixels (512) large, ImGui's own limit for a pushed font, so 8 sizes
/// keep a glyph at 4096 pixels, half the atlas' side, which leaves room for the glyphs already in it. A long flat
/// glyph, at most 4 sizes the other way, may be 14 sizes long (7168 pixels): no more of the atlas than a square one.
/// Arabic fonts have one, the ligature U+FDFD, up to 12.1 em long in the Noto and Amiri fonts.
[[nodiscard]] bool fitsAtlas(std::int64_t w, std::int64_t h, std::int64_t size);

} // namespace imlui

module :private;

namespace imlui {

namespace {

/// Big-endian reads with bounds checks.
class Reader {
public:
    explicit Reader(std::span<const std::byte> bytes) : m_bytes{bytes} {}

    [[nodiscard]] std::size_t size() const { return m_bytes.size(); }
    [[nodiscard]] std::span<const std::byte> bytes() const { return m_bytes; }
    [[nodiscard]] const unsigned char* data() const { return reinterpret_cast<const unsigned char*>(m_bytes.data()); }
    /// True when [offset, offset + length) lies inside the data.
    [[nodiscard]] bool has(std::size_t offset, std::size_t length) const {
        return offset <= m_bytes.size() && length <= m_bytes.size() - offset;
    }
    // Callers check has() first.
    [[nodiscard]] std::uint32_t u8(std::size_t at) const { return std::to_integer<std::uint32_t>(m_bytes[at]); }
    [[nodiscard]] std::uint32_t u16(std::size_t at) const { return (u8(at) << 8) | u8(at + 1); }
    [[nodiscard]] std::uint32_t u32(std::size_t at) const { return (u16(at) << 16) | u16(at + 2); }
    /// `count` bytes at `at` as an unsigned number (CFF offsets: 1 to 4 bytes).
    [[nodiscard]] std::uint32_t un(std::size_t at, std::uint32_t count) const {
        std::uint32_t v = 0;
        for (std::uint32_t i = 0; i < count; ++i)
            v = (v << 8) | u8(at + i);
        return v;
    }
    [[nodiscard]] bool tagIs(std::size_t at, std::string_view tag) const {
        for (std::size_t i = 0; i < 4; ++i)
            if (u8(at + i) != static_cast<unsigned char>(tag[i])) return false;
        return true;
    }

private:
    std::span<const std::byte> m_bytes;
};

struct Table {
    std::size_t offset = 0;
    std::size_t length = 0;
};

/// A slice of the data: [begin, end).
struct Range {
    std::size_t begin = 0;
    std::size_t end = 0;
};

using Problem = std::optional<std::string>;

/// The font's height, ascender - descender, in the units of its 'hhea' table: what ImGui scales to the font size
/// (stbtt_ScaleForPixelHeight).
std::int64_t heightOf(const Reader& r, const Table& hhea) {
    return std::int64_t{static_cast<std::int16_t>(r.u16(hhea.offset + 4))} -
           static_cast<std::int16_t>(r.u16(hhea.offset + 6));
}

/// FontMetrics::emScale of a font `height` units high (ascender - descender).
float emScaleOf(std::uint32_t unitsPerEm, std::int64_t height) {
    if (unitsPerEm < 16 || unitsPerEm > 16384) return 1.0f;
    const float scale = static_cast<float>(height) / static_cast<float>(unitsPerEm);
    return scale >= 0.5f && scale <= 4.0f ? scale : 1.0f;
}

/// The first table `tag` in the directory at `font` (the directory is checked already), like stb_truetype's lookup.
std::optional<Table> findTable(const Reader& r, std::size_t font, std::string_view tag) {
    const std::uint32_t count = r.u16(font + 4);
    for (std::uint32_t i = 0; i < count; ++i) {
        const std::size_t record = font + 12 + 16 * std::size_t{i};
        if (r.tagIs(record, tag)) return Table{r.u32(record + 8), r.u32(record + 12)};
    }
    return std::nullopt;
}

// ------------------------------------------------------------------ CFF

/// Checks the CFF INDEX at `at` inside `cff` and sets `end` past it; the ranges of its first elements go to
/// `firstElements`. stb_truetype asserts on an offset size other than 1-4 and reads the offsets without bounds
/// checks.
Problem readIndex(const Reader& r, Range cff, std::size_t at, std::string_view what, std::size_t& end,
                  std::span<Range> firstElements = {}) {
    const std::string broken = "CFF " + std::string{what} + " is broken";
    if (at < cff.begin || at + 2 > cff.end) return broken;
    const std::uint32_t count = r.u16(at);
    if (count == 0) {
        end = at + 2;
        return std::nullopt;
    }
    if (at + 3 > cff.end) return broken;
    const std::uint32_t offSize = r.u8(at + 2);
    if (offSize < 1 || offSize > 4) return broken;
    const std::size_t offsets = at + 3;
    const std::size_t offsetsSize = (std::size_t{count} + 1) * offSize;
    if (offsets + offsetsSize > cff.end) return broken;
    const std::size_t data = offsets + offsetsSize - 1; // offsets count from 1
    std::uint32_t previous = 0;
    for (std::uint32_t i = 0; i <= count; ++i) {
        const std::uint32_t offset = r.un(offsets + std::size_t{i} * offSize, offSize);
        if (offset < 1 || offset < previous || data + offset > cff.end) return broken;
        if (i > 0 && i - 1 < firstElements.size()) firstElements[i - 1] = {data + previous, data + offset};
        previous = offset;
    }
    end = data + previous;
    return std::nullopt;
}

/// The integer operands of the operators stb_truetype reads from a CFF DICT (it asserts on anything but integers
/// there, and on the bytes 31 and 255 anywhere among the operands).
struct DictValues {
    std::uint32_t charStrings = 0;              ///< 17
    std::uint32_t charStringType = 2;           ///< 12 6
    std::uint32_t fdArray = 0;                  ///< 12 36
    std::uint32_t fdSelect = 0;                 ///< 12 37
    std::uint32_t subrs = 0;                    ///< 19 (in a Private DICT)
    std::array<std::uint32_t, 2> privateDict{}; ///< 18: size, offset
};

Problem readDict(const Reader& r, Range dict, std::string_view what, DictValues& out) {
    const std::string broken = "CFF " + std::string{what} + " is broken";
    std::array<std::uint32_t, 2> ints{};
    std::size_t intCount = 0;
    bool onlyInts = true;
    std::set<std::uint32_t> seen; ///< operators read so far
    std::size_t at = dict.begin;
    while (at < dict.end) {
        const std::uint32_t b0 = r.u8(at);
        if (b0 >= 28) { // an operand
            if (b0 == 31 || b0 == 255) return broken;
            std::uint32_t value = 0;
            std::size_t length = 1;
            if (b0 == 30) { // a real number: nibbles up to an 0xF
                onlyInts = false;
                std::size_t i = at + 1;
                for (;; ++i) {
                    if (i >= dict.end) return broken;
                    const std::uint32_t b = r.u8(i);
                    if ((b & 0x0F) == 0x0F || (b >> 4) == 0x0F) break;
                }
                length = i + 1 - at;
            } else if (b0 == 28) {
                length = 3;
            } else if (b0 == 29) {
                length = 5;
            } else if (b0 >= 247) {
                length = 2;
            }
            if (at + length > dict.end) return broken;
            if (b0 == 28)
                value = r.u16(at + 1);
            else if (b0 == 29)
                value = r.u32(at + 1);
            else if (b0 >= 32 && b0 <= 246)
                value = b0 - 139; // negative values wrap like stb_truetype's
            else if (b0 >= 247 && b0 <= 250)
                value = (b0 - 247) * 256 + r.u8(at + 1) + 108;
            else if (b0 >= 251 && b0 <= 254)
                value = 0u - ((b0 - 251) * 256 + r.u8(at + 1) + 108);
            if (intCount < ints.size()) ints[intCount] = value;
            ++intCount;
            at += length;
            continue;
        }
        std::uint32_t op = b0;
        if (b0 == 12) {
            if (at + 1 >= dict.end) return broken;
            op = 0x100 | r.u8(at + 1);
            ++at;
        }
        ++at;
        const bool read =
            op == 17 || op == 18 || op == 19 || op == (0x100 | 6) || op == (0x100 | 36) || op == (0x100 | 37);
        if (read && (!onlyInts || intCount == 0)) return broken;
        // stb_truetype uses an operator's first occurrence.
        const auto first = [&](std::uint32_t& field) {
            if (!seen.contains(op)) field = ints[0];
        };
        if (op == 17) first(out.charStrings);
        if (op == 19) first(out.subrs);
        if (op == (0x100 | 6)) first(out.charStringType);
        if (op == (0x100 | 36)) first(out.fdArray);
        if (op == (0x100 | 37)) first(out.fdSelect);
        if (op == 18) {
            if (intCount < 2) return broken;
            if (!seen.contains(op)) out.privateDict = ints;
        }
        seen.insert(op);
        ints = {};
        intCount = 0;
        onlyInts = true;
    }
    return std::nullopt;
}

/// The Private DICT a font DICT points to, and the local subroutines INDEX in it (stbtt__get_subrs). Adds their bytes
/// to `read`, which has a limit far above any real font's: 256 font DICTs may share a large one, checked for each.
Problem checkPrivate(const Reader& r, Range cff, const DictValues& fontDict, std::size_t& read) {
    const auto [size, offset] = fontDict.privateDict;
    if (size == 0 || offset == 0) return std::nullopt;
    if (offset > cff.end - cff.begin || size > cff.end - cff.begin - offset) return "CFF Private DICT is broken";
    DictValues priv;
    const std::size_t begin = cff.begin + offset;
    read += size;
    if (read > (std::size_t{1} << 22) + 4 * (cff.end - cff.begin)) return "the CFF Private DICTs are too complex";
    if (auto p = readDict(r, {begin, begin + size}, "Private DICT", priv)) return p;
    if (priv.subrs == 0) return std::nullopt;
    if (priv.subrs > cff.end - begin) return "CFF local subroutines are broken";
    std::size_t end = 0;
    if (auto p = readIndex(r, cff, begin + priv.subrs, "local subroutines", end)) return p;
    read += end - (begin + priv.subrs);
    return std::nullopt;
}

/// The FDSelect of a CID font: every glyph's FD must exist (stb_truetype asserts on an index past the FDArray).
Problem checkFdSelect(const Reader& r, Range cff, std::size_t at, std::size_t glyphs, std::uint32_t fdCount) {
    const std::string broken = "CFF FDSelect is broken";
    if (at >= cff.end) return broken;
    const std::uint32_t format = r.u8(at);
    if (format == 0) {
        if (at + 1 + glyphs > cff.end) return broken;
        for (std::size_t i = 0; i < glyphs; ++i)
            if (r.u8(at + 1 + i) >= fdCount) return broken;
        return std::nullopt;
    }
    if (format != 3 || at + 5 > cff.end) return broken;
    const std::size_t ranges = r.u16(at + 1);
    if (at + 5 + 3 * ranges + 2 > cff.end) return broken;
    for (std::size_t i = 0; i < ranges; ++i)
        if (r.u8(at + 5 + 3 * i) >= fdCount) return broken;
    return std::nullopt;
}

/// The CFF table, as stbtt_InitFont and the glyph lookups read it. Offsets in it count from its start. `localLookup`:
/// the most bytes stb_truetype walks through to find the local subroutines of a CID font's glyph, which it does for
/// every glyph that calls one: the FDSelect's ranges, the font DICT and its Private DICT.
Problem checkCff(const Reader& r, Table table, std::size_t glyphs, std::size_t& localLookup) {
    const Range cff{table.offset, table.offset + table.length};
    if (table.length < 4) return "CFF table is broken";
    const std::size_t headerSize = r.u8(cff.begin + 2);
    std::size_t at = cff.begin + headerSize;
    std::array<Range, 1> topDicts{};
    if (auto p = readIndex(r, cff, at, "Name INDEX", at)) return p;
    if (auto p = readIndex(r, cff, at, "Top DICT INDEX", at, topDicts)) return p;
    if (topDicts[0].end == 0) return "CFF table has no Top DICT";
    if (auto p = readIndex(r, cff, at, "String INDEX", at)) return p;
    if (auto p = readIndex(r, cff, at, "global subroutines", at)) return p;

    DictValues top;
    if (auto p = readDict(r, topDicts[0], "Top DICT", top)) return p;
    if (top.charStringType != 2)
        return "CFF charstring type " + std::to_string(top.charStringType) + " isn't supported";
    if (top.charStrings == 0) return "CFF table has no CharStrings";
    const std::size_t length = table.length;
    if (top.charStrings > length) return "CFF CharStrings are broken";
    std::size_t end = 0;
    const std::size_t charStrings = cff.begin + top.charStrings;
    if (auto p = readIndex(r, cff, charStrings, "CharStrings", end)) return p;
    // A glyph's charstring is looked up by index without a check against the count.
    if (r.u16(charStrings) < glyphs) return "CFF CharStrings are truncated";
    std::size_t privateRead = 0;
    if (auto p = checkPrivate(r, cff, top, privateRead)) return p;
    if (top.fdArray != 0) { // a CID font: one font DICT per FD, chosen by FDSelect
        if (top.fdSelect == 0 || top.fdArray > length) return "CFF FDArray is broken";
        const std::size_t fdArray = cff.begin + top.fdArray;
        if (auto p = readIndex(r, cff, fdArray, "FDArray", end)) return p;
        // Every font DICT and its Private DICT (read when a glyph of that FD is drawn).
        const std::uint32_t count = r.u16(fdArray);
        if (count > 256) return "CFF FDArray is broken"; // FDSelect names one in a byte
        const std::uint32_t offSize = count ? r.u8(fdArray + 2) : 1;
        const std::size_t data = fdArray + 3 + (std::size_t{count} + 1) * offSize - 1;
        for (std::uint32_t i = 0; i < count; ++i) {
            const std::size_t first = fdArray + 3 + std::size_t{i} * offSize;
            DictValues fd;
            const Range dict{data + r.un(first, offSize), data + r.un(first + offSize, offSize)};
            if (auto p = readDict(r, dict, "font DICT", fd)) return p;
            if (auto p = checkPrivate(r, cff, fd, privateRead)) return p;
            localLookup = std::max(localLookup, dict.end - dict.begin + fd.privateDict[0]);
        }
        if (top.fdSelect > length) return "CFF FDSelect is broken";
        const std::size_t fdSelect = cff.begin + top.fdSelect;
        if (auto p = checkFdSelect(r, cff, fdSelect, glyphs, count)) return p;
        if (r.u8(fdSelect) == 3) localLookup += 3 * std::size_t{r.u16(fdSelect + 1)};
    }
    return std::nullopt;
}

// ------------------------------------------------------------------ TrueType tables

/// Format 4 (segment mapping to delta values), as stbtt_FindGlyphIndex reads it: the binary search over the segments
/// trusts the header's searchRange / entrySelector / rangeShift, and a segment with an idRangeOffset reads the glyph
/// from glyphIdArray at an offset nothing checks. Only that the lookups stay inside the subtable: drawableGlyphs() asks
/// for every code point the format has, and tells when one maps to a glyph the font doesn't have.
Problem checkCmap4(const Reader& r, std::size_t at, std::size_t length) {
    const std::string broken = "the character map is broken";
    const std::size_t segments = r.u16(at + 6) >> 1;
    if (segments == 0) return broken; // the search reads segment 0 anyway
    // stb_truetype starts at segment rangeShift (in segments) when the code point lies past it, then steps forward
    // by searchRange / 2, / 4, ... entrySelector times: the furthest segment it can reach must exist. (Exactly
    // segments - 1 for the values the spec prescribes.)
    std::size_t furthest = r.u16(at + 12) >> 1;
    const std::size_t searchRange = r.u16(at + 8) >> 1;
    // entrySelector is log2 of the segment count, at most 15. stb_truetype loops that many times on every lookup,
    // so a bogus 65535 would make each one run 65535 steps (found by the `font` fuzz target).
    const std::size_t steps = r.u16(at + 10);
    if (steps > 15) return broken;
    for (std::size_t k = 1; k <= steps; ++k)
        furthest += searchRange >> k;
    if (furthest >= segments) return broken;

    const std::size_t ends = 14, starts = 16 + 2 * segments, rangeOffsets = 16 + 6 * segments;
    for (std::size_t i = 0; i < segments; ++i) {
        const std::size_t first = r.u16(at + starts + 2 * i), last = r.u16(at + ends + 2 * i);
        if (first > last) continue; // no code point matches it
        const std::size_t span = last - first;
        const std::size_t rangeOffset = r.u16(at + rangeOffsets + 2 * i);
        if (rangeOffset == 0) continue; // the glyph is computed from the code point: nothing more is read
        // The entries for first..last start rangeOffset bytes past this segment's idRangeOffset.
        if (rangeOffsets + 2 * i + rangeOffset + 2 * span + 2 > length) return broken;
    }
    return std::nullopt;
}

constexpr std::string_view missingGlyphs = "the character map maps to glyphs the font doesn't have";

/// The character map stb_truetype picks (the last Unicode one, else the last symbol one) and its subtable. Every glyph
/// index it can return must be below `glyphs`: the metrics (hmtx) and CFF lookups use it without a check. (Format 4's:
/// drawableGlyphs().)
Problem checkCmap(const Reader& r, Table cmap, std::size_t glyphs) {
    if (cmap.length < 4) return "table 'cmap' is broken";
    const std::uint32_t count = r.u16(cmap.offset + 2);
    if (4 + 8 * std::size_t{count} > cmap.length) return "table 'cmap' is broken";
    std::optional<std::size_t> subtable, symbol;
    for (std::uint32_t i = 0; i < count; ++i) {
        const std::size_t record = cmap.offset + 4 + 8 * std::size_t{i};
        const std::uint32_t platform = r.u16(record), encoding = r.u16(record + 2);
        if (platform == 0 || (platform == 3 && (encoding == 1 || encoding == 10))) subtable = r.u32(record + 4);
        if (platform == 3 && encoding == 0) symbol = r.u32(record + 4);
    }
    if (!subtable) subtable = symbol;
    if (!subtable) return "the font has no Unicode character map";
    const std::size_t at = cmap.offset + *subtable;
    if (*subtable > cmap.length || cmap.length - *subtable < 8) return "the character map is broken";
    const std::size_t room = cmap.length - *subtable;
    const std::uint32_t format = r.u16(at);
    std::size_t length = 0;
    std::size_t needed = 0;
    switch (format) {
    case 0: length = r.u16(at + 2), needed = 6 + 256; break;
    case 4: length = r.u16(at + 2), needed = 16 + 4 * std::size_t{r.u16(at + 6)}; break;
    case 6:
        if (room < 10) return "the character map is broken"; // its count lies after the 8 bytes checked
        length = r.u16(at + 2), needed = 10 + 2 * std::size_t{r.u16(at + 8)};
        break;
    case 12:
    case 13:
        if (room < 16) return "the character map is broken";
        length = r.u32(at + 4), needed = 16 + 12 * std::size_t{r.u32(at + 12)};
        break;
    default: return "character map format " + std::to_string(format) + " isn't supported";
    }
    if (needed > length || length > room) return "the character map is broken";

    switch (format) {
    case 0: // one byte per code point below length - 6
        for (std::size_t i = 6; i < length; ++i)
            if (r.u8(at + i) >= glyphs) return std::string{missingGlyphs};
        break;
    case 4: return checkCmap4(r, at, length);
    case 6:
        for (std::size_t i = 0; i < r.u16(at + 8); ++i)
            if (r.u16(at + 10 + 2 * i) >= glyphs) return std::string{missingGlyphs};
        break;
    default: // 12 and 13: groups of (first code point, last code point, glyph)
        for (std::size_t i = 0; i < r.u32(at + 12); ++i) {
            const std::size_t group = at + 16 + 12 * i;
            const std::uint64_t first = r.u32(group), last = r.u32(group + 4), glyph = r.u32(group + 8);
            if (first > last) continue; // no code point matches it
            // Format 12 maps the run to consecutive glyphs, 13 all of it to one.
            const std::uint64_t highest = format == 12 ? glyph + (last - first) : glyph;
            if (highest >= glyphs) return std::string{missingGlyphs};
        }
        break;
    }
    return std::nullopt;
}

// ------------------------------------------------------------------ TrueType outlines

/// What stbtt_GetGlyphShape makes of a glyph, as far as the composite glyphs that use it care.
struct Shape {
    std::uint64_t vertices = 0; ///< how many it returns
    std::uint64_t work = 0;     ///< vertices allocated, decoded, copied and transformed on the way, parts included
    std::size_t levels = 0;     ///< levels of composite glyphs inside it
    /// Decoding it reads past stb_truetype's vertex array (a contour that starts at the last point, off the curve, and
    /// is said to go on): harmless unless the glyph is drawn.
    bool readsPast = false;
    /// A box around every coordinate of the vertices, control points included (a line's control point is (0, 0), so
    /// the box always holds it).
    std::int32_t minX = 0, minY = 0, maxX = 0, maxY = 0;
};

/// The TrueType outlines (glyf) of the glyphs ImGui can draw, read the way stbtt_GetGlyphShape reads them when ImGui
/// rasterizes a glyph: stb_truetype trusts the data, so every byte it would read must lie inside the glyph; and it
/// fetches a composite glyph's parts by recursion, so they must not contain the glyph itself (a stack overflow), nest
/// too deeply, or repeat so much that the work explodes. Also the box of each glyph drawn, which ImGui sizes the
/// glyph's bitmap by (a part's box is never used).
class Outlines {
public:
    /// `starts`: the glyphs' offsets in glyf from loca (checked: ascending and inside glyf), one more than there are
    /// glyphs. `size`: the units drawn as large as the font size (fitsAtlas()).
    Outlines(const Reader& r, std::size_t glyf, std::vector<std::size_t> starts, std::int64_t size)
        : m_r{r}, m_glyf{glyf}, m_starts{std::move(starts)}, m_size{size}, m_state(m_starts.size() - 1, State::Unseen),
          m_shapes(m_starts.size() - 1) {}

    /// `glyphs`: those ImGui can draw (drawableGlyphs()). Their parts are read with them.
    Problem check(std::span<const int> glyphs) {
        for (const int g : glyphs) {
            const auto glyph = static_cast<std::size_t>(g);
            if (auto p = shape(glyph, 0)) return p;
            if (auto p = box(glyph)) return p;
        }
        return std::nullopt;
    }

    /// The work of decoding glyph `glyph`, one check() read.
    [[nodiscard]] std::uint64_t work(int glyph) const { return m_shapes[static_cast<std::size_t>(glyph)].work; }

    /// Per glyph, parts included: far above what real glyphs need.
    static constexpr std::uint64_t maxWork = 1 << 22;

private:
    enum class State : std::uint8_t { Unseen, Reading, Read };

    /// Composite glyphs inside composite glyphs: stb_truetype recurses once per level.
    static constexpr std::size_t maxDepth = 16;
    /// Per glyph, parts included: far above what real glyphs need.
    static constexpr std::uint64_t maxVertices = 1 << 18;

    [[nodiscard]] static std::string problem(std::size_t glyph, std::string_view what) {
        return "the outline of glyph " + std::to_string(glyph) + " " + std::string{what};
    }

    Problem shape(std::size_t glyph, std::size_t depth) {
        // A glyph inside `depth` composite glyphs: stb_truetype's recursion reaches depth + its levels.
        if (depth > maxDepth || (m_state[glyph] == State::Read && depth + m_shapes[glyph].levels > maxDepth))
            return problem(glyph, "is nested too deeply");
        if (m_state[glyph] == State::Read) return std::nullopt;
        if (m_state[glyph] == State::Reading) return problem(glyph, "contains itself");
        m_state[glyph] = State::Reading;
        const Range g = range(glyph);
        Shape s;
        if (g.begin != g.end) { // stb_truetype reads nothing of an empty glyph
            // The 10-byte header was checked with loca: numberOfContours (signed), then the box.
            const auto contours = static_cast<std::int16_t>(m_r.u16(g.begin));
            if (contours > 0) {
                if (auto p = simple(glyph, g, static_cast<std::size_t>(contours), s)) return p;
            } else if (contours < 0) {
                if (auto p = composite(glyph, g, depth, s)) return p;
            }
        }
        if (s.vertices > maxVertices || s.work > maxWork) return problem(glyph, "is too complex");
        m_shapes[glyph] = s;
        m_state[glyph] = State::Read;
        return std::nullopt;
    }

    [[nodiscard]] Range range(std::size_t glyph) const {
        return {m_glyf + m_starts[glyph], m_glyf + m_starts[glyph + 1]};
    }

    /// What ImGui does with the box of a glyph it draws (its outline read by shape() already).
    [[nodiscard]] Problem box(std::size_t glyph) const {
        const Range g = range(glyph);
        if (g.begin == g.end) return std::nullopt; // stb_truetype gives it no box
        const auto word = [&](std::size_t at) { return std::int64_t{static_cast<std::int16_t>(m_r.u16(at))}; };
        const std::int64_t xMin = word(g.begin + 2), yMin = word(g.begin + 4), xMax = word(g.begin + 6),
                           yMax = word(g.begin + 8);
        // ImGui gives a glyph a bitmap of its box's size: an inverted box makes that size negative, and both trip an
        // IM_ASSERT.
        if (xMin > xMax || yMin > yMax) return problem(glyph, "has an inverted box");
        if (!fitsAtlas(xMax - xMin, yMax - yMin, m_size)) return problem(glyph, "is far larger than the font");
        // ImGui rasterizes a glyph whose box covers a pixel at some size: unless it is 0 wide or high at 0. Only then
        // is its outline decoded.
        const bool drawn = !(xMin == 0 && xMax == 0) && !(yMin == 0 && yMax == 0);
        if (m_shapes[glyph].readsPast && drawn) return problem(glyph, "is broken");
        return std::nullopt;
    }

    /// A simple glyph (numberOfContours > 0), as stbtt__GetGlyphShapeTT reads it: the contours' end points, the
    /// instructions (skipped), the flags with their repeat counts, then the x and the y coordinates, 1 or 2 bytes
    /// or none each as the flags say. stb_truetype reads them all without a bound, and takes the number of points
    /// from the last end point alone.
    Problem simple(std::size_t glyph, Range g, std::size_t contours, Shape& s) {
        const auto broken = [&] { return problem(glyph, "is broken"); };
        const std::size_t endPts = g.begin + 10;
        if (endPts + 2 * contours + 2 > g.end) return broken();
        const std::size_t points = std::size_t{m_r.u16(endPts + 2 * contours - 2)} + 1;
        std::size_t at = endPts + 2 * contours + 2 + m_r.u16(endPts + 2 * contours); // past the instructions
        m_flags.resize(points);
        std::uint32_t flags = 0, repeat = 0;
        for (std::size_t i = 0; i < points; ++i) {
            if (repeat == 0) {
                if (at >= g.end) return broken();
                flags = m_r.u8(at++);
                if (flags & 8) {
                    if (at >= g.end) return broken();
                    repeat = m_r.u8(at++);
                }
            } else {
                --repeat;
            }
            m_flags[i] = static_cast<std::uint8_t>(flags);
        }
        // The coordinates, as the int16 stb_truetype keeps of its running sums (which can't overflow its int32).
        const auto coordinates = [&](std::uint32_t byteBit, std::uint32_t sameBit, std::int32_t& low,
                                     std::int32_t& high) {
            std::int64_t v = 0;
            for (std::size_t i = 0; i < points; ++i) {
                const std::uint32_t f = m_flags[i];
                if (f & byteBit) {
                    if (at >= g.end) return false;
                    const std::int64_t d = m_r.u8(at++);
                    v += (f & sameBit) ? d : -d;
                } else if (!(f & sameBit)) {
                    if (at + 2 > g.end) return false;
                    v += static_cast<std::int16_t>(m_r.u16(at));
                    at += 2;
                }
                const std::int32_t c = static_cast<std::int16_t>(static_cast<std::uint16_t>(v & 0xFFFF));
                low = std::min(low, c);
                high = std::max(high, c);
            }
            return true;
        };
        if (!coordinates(2, 16, s.minX, s.maxX) || !coordinates(4, 32, s.minY, s.maxY)) return broken();

        // The vertices, counted the way stb_truetype makes them. A contour starts at point 0 and after each end
        // point. One that starts off the curve looks at its next point too, unless its end point says it ends there:
        // for one that starts at the last point and ends, by an end point out of order, after it, that is past
        // stb_truetype's array. No more contours start than there are end points (the last one ends the points), so
        // the vertices fit the points + 2 * contours it allocates.
        std::size_t vertices = 0, contour = 0, nextStart = 0;
        bool wasOff = false, startOff = false;
        const auto close = [&] { vertices += startOff && wasOff ? 2 : 1; };
        for (std::size_t i = 0; i < points; ++i) {
            const bool on = (m_flags[i] & 1) != 0;
            if (i == nextStart) {
                if (i != 0) close();
                if (contour >= contours) return broken(); // can't happen (see above); keeps this inside endPts
                const std::size_t end = m_r.u16(endPts + 2 * contour);
                startOff = !on && i < end;
                if (startOff) {
                    if (i + 1 >= points)
                        s.readsPast = true; // what it reads there decides; either way this is the last point
                    else if (m_flags[i + 1] & 1)
                        ++i; // the next point starts the contour
                }
                ++vertices;
                wasOff = false;
                nextStart = end + 1;
                ++contour;
            } else if (!on) {
                if (wasOff) ++vertices;
                wasOff = true;
            } else {
                ++vertices;
                wasOff = false;
            }
        }
        close();
        s.vertices = vertices;
        s.work = 2 * points + 2 * contours;
        return std::nullopt;
    }

    /// A composite glyph (numberOfContours < 0): parts, each a flags word, a glyph index, an offset (two bytes or
    /// two words) and an optional scale (one, x and y, or a 2x2 matrix), for as long as the flags say more follow.
    /// stb_truetype fetches each part's shape (recursively), transforms it and appends it.
    Problem composite(std::size_t glyph, Range g, std::size_t depth, Shape& s) {
        std::size_t at = g.begin + 10;
        for (bool more = true; more;) {
            if (at + 4 > g.end) return problem(glyph, "is broken");
            const std::uint32_t flags = m_r.u16(at);
            const std::size_t part = m_r.u16(at + 2);
            at += 4;
            // Placing a part by matching points isn't implemented: stb_truetype asserts.
            if (!(flags & 2)) return problem(glyph, "places a part by its points");
            std::size_t size = (flags & 1) ? 4 : 2;
            if (flags & (1 << 3))
                size += 2;
            else if (flags & (1 << 6))
                size += 4;
            else if (flags & (1 << 7))
                size += 8;
            if (at + size > g.end) return problem(glyph, "is broken");
            std::array<float, 6> mtx{1, 0, 0, 1, 0, 0};
            const auto word = [&] {
                const auto v = static_cast<float>(static_cast<std::int16_t>(m_r.u16(at)));
                at += 2;
                return v;
            };
            if (flags & 1) {
                mtx[4] = word();
                mtx[5] = word();
            } else {
                mtx[4] = static_cast<float>(static_cast<std::int8_t>(m_r.u8(at)));
                mtx[5] = static_cast<float>(static_cast<std::int8_t>(m_r.u8(at + 1)));
                at += 2;
            }
            if (flags & (1 << 3)) {
                mtx[0] = mtx[3] = word() / 16384.0f;
            } else if (flags & (1 << 6)) {
                mtx[0] = word() / 16384.0f;
                mtx[3] = word() / 16384.0f;
            } else if (flags & (1 << 7)) {
                for (std::size_t k = 0; k < 4; ++k)
                    mtx[k] = word() / 16384.0f;
            }
            more = (flags & (1 << 5)) != 0;

            // stbtt__GetGlyfOffset gives no outline for a glyph index past the font's.
            if (part >= m_shapes.size()) continue;
            if (auto p = shape(part, depth + 1)) return p;
            const Shape& p = m_shapes[part];
            s.levels = std::max(s.levels, p.levels + 1);
            s.readsPast = s.readsPast || p.readsPast;
            s.work += p.work;
            if (p.vertices == 0) continue;
            // Each coordinate pair (x, y) of a vertex becomes ((short)(a x + c y + e), (short)(b x + d y + f)), and a
            // float-to-int conversion out of range is undefined. The offset (e, f) is scaled too when the flags say so
            // (SCALED_COMPONENT_OFFSET without UNSCALED_COMPONENT_OFFSET). The extremes of an affine map over the
            // part's box lie at its corners.
            std::array<double, 6> t{};
            for (std::size_t k = 0; k < t.size(); ++k)
                t[k] = static_cast<double>(mtx[k]);
            if ((flags & (1 << 11)) && !(flags & (1 << 12))) {
                t[4] *= std::sqrt(t[0] * t[0] + t[1] * t[1]);
                t[5] *= std::sqrt(t[2] * t[2] + t[3] * t[3]);
            }
            constexpr double limit = 32767.0; // a margin below 32768 for float rounding
            for (const std::int32_t x : {p.minX, p.maxX}) {
                for (const std::int32_t y : {p.minY, p.maxY}) {
                    const double tx = t[0] * x + t[2] * y + t[4], ty = t[1] * x + t[3] * y + t[5];
                    if (std::abs(tx) > limit || std::abs(ty) > limit)
                        return problem(glyph, "moves a part out of range");
                    s.minX = std::min(s.minX, static_cast<std::int32_t>(std::floor(tx)));
                    s.maxX = std::max(s.maxX, static_cast<std::int32_t>(std::ceil(tx)));
                    s.minY = std::min(s.minY, static_cast<std::int32_t>(std::floor(ty)));
                    s.maxY = std::max(s.maxY, static_cast<std::int32_t>(std::ceil(ty)));
                }
            }
            // Transformed, then copied with every vertex before it into a new array.
            s.work += 2 * p.vertices + s.vertices;
            s.vertices += p.vertices;
            if (s.vertices > maxVertices || s.work > maxWork) return problem(glyph, "is too complex");
        }
        return std::nullopt;
    }

    const Reader& m_r;
    std::size_t m_glyf;
    std::vector<std::size_t> m_starts;
    std::int64_t m_size;
    std::vector<State> m_state;
    std::vector<Shape> m_shapes;
    std::vector<std::uint8_t> m_flags; ///< a simple glyph's, while it is read
};

/// stb_truetype's view of the font (stbtt_InitFont); false when it fails or asserts. Only for a font whose structure
/// checkSfnt() found sound.
bool initFont(const Reader& r, std::size_t font, stbtt::stbtt_fontinfo& info) {
    const stbtt::AssertWatch watch;
    return stbtt::initFont(&info, r.data(), static_cast<int>(font)) != 0 && !watch.tripped();
}

/// The code points beyond U+FFFF, up to lastCodepoint, that the character map stb_truetype picked has an entry for, as
/// ranges [first, last] in order. Only formats 12 and 13 have any (checkCmap() found their groups inside the subtable).
std::vector<std::pair<int, int>> supplementaryRanges(const stbtt::stbtt_fontinfo& info) {
    const auto u32 = [&](std::size_t at) {
        const unsigned char* p = info.data + static_cast<std::size_t>(info.index_map) + at;
        return std::uint32_t{p[0]} << 24 | std::uint32_t{p[1]} << 16 | std::uint32_t{p[2]} << 8 | std::uint32_t{p[3]};
    };
    if (const std::uint32_t format = u32(0) >> 16; format != 12 && format != 13) return {};
    std::vector<std::pair<int, int>> groups;
    for (std::size_t i = 0; i < u32(12); ++i) {
        const std::uint32_t first = std::max(u32(16 + 12 * i), 0x10000U);
        const std::uint32_t last = std::min(u32(20 + 12 * i), std::uint32_t{lastCodepoint});
        if (first <= last) groups.emplace_back(static_cast<int>(first), static_cast<int>(last));
    }
    // A broken font's may overlap: each code point once, or a small file could ask for hours.
    std::ranges::sort(groups);
    std::vector<std::pair<int, int>> ranges;
    for (const auto& [first, last] : groups) {
        if (!ranges.empty() && first <= ranges.back().second + 1)
            ranges.back().second = std::max(ranges.back().second, last);
        else
            ranges.emplace_back(first, last);
    }
    return ranges;
}

/// The glyphs ImGui can draw, ascending: those stbtt_FindGlyphIndex gives for a code point up to lastCodepoint,
/// except glyph 0. ImGui reaches glyphs only that way (FontSrcContainsGlyph and FontBakedLoadGlyph take a code point;
/// so do the fallback and ellipsis characters), and FontBakedLoadGlyph loads nothing for glyph 0, which stands for a
/// code point the font lacks: glyph 0 is drawn only as a part of a composite glyph. Asking stb_truetype itself picks
/// the subtable and searches it exactly as ImGui's copy does (checkCmap() found its data inside the subtable). nullopt
/// when a code point maps to a glyph the font doesn't have: stb_truetype's own answer, so it stays right when an update
/// of it computes glyphs another way (1.27 adds a format 4 segment's idDelta to the glyphIdArray entries too). Beyond
/// U+FFFF only the code points the map has entries for are asked: a million lookups a font would slow every start.
std::optional<std::vector<int>> drawableGlyphs(const stbtt::stbtt_fontinfo& info) {
    std::vector<bool> found(static_cast<std::size_t>(info.numGlyphs));
    const auto find = [&](int first, int last) {
        for (int codepoint = first; codepoint <= last; ++codepoint) {
            const int glyph = stbtt::findGlyphIndex(&info, codepoint);
            if (glyph < 0 || glyph >= info.numGlyphs) return false;
            found[static_cast<std::size_t>(glyph)] = true;
        }
        return true;
    };
    if (!find(0, 0xFFFF)) return std::nullopt;
    for (const auto& [first, last] : supplementaryRanges(info))
        if (!find(first, last)) return std::nullopt;
    std::vector<int> glyphs;
    for (std::size_t glyph = 1; glyph < found.size(); ++glyph)
        if (found[glyph]) glyphs.push_back(static_cast<int>(glyph));
    return glyphs;
}

/// The work of the CFF charstrings of `glyphs`, counted before stb_truetype runs one: a few nested subroutines make a
/// small font take hours. `localLookup`: checkCff()'s. The most a glyph may take is like Outlines' maxWork: the font is
/// loaded on the main thread, and a glyph is drawn there. All of them together may take a fixed number of steps and 64
/// for each byte of the table. Real fonts take about one step a byte, and 1200 for their largest glyph (Noto Sans CJK).
/// The most steps one CFF glyph may take (checkCharstringWork()).
constexpr std::size_t maxGlyphSteps = std::size_t{1} << 20;

/// Returns the steps of each glyph, in the order of `glyphs`.
std::expected<std::vector<std::size_t>, std::string> checkCharstringWork(const stbtt::stbtt_fontinfo& info,
                                                                         std::span<const int> glyphs,
                                                                         std::size_t tableSize,
                                                                         std::size_t localLookup) {
    const std::size_t maxSteps = (std::size_t{1} << 24) + 64 * tableSize;
    const stbtt::AssertWatch watch; // what trips here trips when stb_truetype runs it: checkCharstrings() reports it
    std::size_t total = 0;
    std::vector<std::size_t> steps;
    steps.reserve(glyphs.size());
    for (const int glyph : glyphs) {
        const stbtt::CharstringCost cost = stbtt::charstringCost(&info, glyph, maxGlyphSteps);
        if (cost.steps >= maxGlyphSteps)
            return std::unexpected{"the CFF charstring of glyph " + std::to_string(glyph) + " is too complex"};
        const std::size_t glyphSteps = cost.steps + (cost.localSubrs ? localLookup : 0);
        total += glyphSteps;
        if (total > maxSteps) return std::unexpected{std::string{"the CFF charstrings are too complex"}};
        steps.push_back(glyphSteps);
    }
    return steps;
}

/// The CFF charstrings of `glyphs`, run by stb_truetype as stbtt_GetGlyphBox runs them, and the boxes they give (see
/// fitsAtlas(), `size` too). A box holds every coordinate, control points included, in 32 bits; the vertices drawn keep
/// 16, and one that wraps leaves the box, which the rasterizer asserts on. Only for a font whose structure checkSfnt()
/// found sound: stb_truetype reads the CFF table through a buffer it thinks is 512 MiB long, so only checkCff()'s
/// checks keep it inside the data.
Problem checkCharstrings(const stbtt::stbtt_fontinfo& info, std::span<const int> glyphs, std::int64_t size) {
    bool asserted = false;
    std::size_t i = 0;
    bool tooLarge = false, outOfRange = false;
    {
        const stbtt::AssertWatch watch;
        for (; i < glyphs.size() && !watch.tripped() && !tooLarge && !outOfRange; ++i) {
            int x0 = 0, y0 = 0, x1 = 0, y1 = 0;
            stbtt::getGlyphBox(&info, glyphs[i], &x0, &y0, &x1, &y1);
            tooLarge = !fitsAtlas(std::int64_t{x1} - x0, std::int64_t{y1} - y0, size);
            outOfRange = std::min(x0, y0) < -32768 || std::max(x1, y1) > 32767;
        }
        asserted = watch.tripped();
    }
    if (asserted) return "the CFF charstring of glyph " + std::to_string(glyphs[i - 1]) + " is broken";
    if (tooLarge) return "the outline of glyph " + std::to_string(glyphs[i - 1]) + " is far larger than the font";
    if (outOfRange) return "the outline of glyph " + std::to_string(glyphs[i - 1]) + " is out of range";
    return std::nullopt;
}

/// The top of every TrueType glyph drawn whose box ends at or below the baseline, from the outline stb_truetype makes
/// of it (stbtt_GetGlyphShape: safe once Outlines found the glyphs sound). ImGui's bitmap for such a glyph starts at
/// the baseline at small sizes, and stb_truetype's rasterizer asserts when an edge of the outline lies wholly above its
/// bitmap's first row (it clamps such edges only for bitmaps that start elsewhere; found by the `font` fuzz target).
/// So the outline must not rise above the baseline. Real fonts' boxes are often a few units off their outlines, but
/// none of these glyphs rises above the baseline. Decoding them all may take maxTopsWork, by `work` (Outlines'): each
/// glyph alone is within Outlines::maxWork, but thousands of small composite glyphs of one heavy part took minutes
/// (found by the audit of December 2026). Real fonts have few such glyphs, of a few hundred units each.
constexpr std::uint64_t maxTopsWork = std::uint64_t{1} << 26;

Problem checkTops(const stbtt::stbtt_fontinfo& info, std::span<const int> glyphs,
                  const std::function<std::uint64_t(int)>& work) {
    std::uint64_t decoded = 0;
    for (const int glyph : glyphs) {
        int x0 = 0, y0 = 0, x1 = 0, y1 = 0;
        if (!stbtt::getGlyphBox(&info, glyph, &x0, &y0, &x1, &y1) || y1 > 0) continue;
        if ((x0 == 0 && x1 == 0) || (y0 == 0 && y1 == 0)) continue; // never drawn (see Outlines)
        decoded += work(glyph);
        if (decoded > maxTopsWork) return std::string{"the outlines below the baseline are too complex"};
        stbtt::stbtt_vertex* vertices = nullptr;
        const int count = stbtt::getGlyphShape(&info, glyph, &vertices);
        // The rasterizer flattens each curve into points on it: its top is an end or the extremum in between.
        double top = -std::numeric_limits<double>::infinity(), y = 0;
        for (int k = 0; k < count; ++k) {
            const stbtt::stbtt_vertex& v = vertices[k];
            const double y2 = v.y;
            top = std::max(top, y2);
            if (v.type == stbtt::vcurve) {
                const double c = v.cy, denominator = y - 2 * c + y2;
                if (denominator != 0) {
                    const double t = (y - c) / denominator;
                    if (t > 0 && t < 1) top = std::max(top, (1 - t) * (1 - t) * y + 2 * t * (1 - t) * c + t * t * y2);
                }
            }
            y = y2;
        }
        stbtt::freeShape(&info, vertices);
        if (top > 0) return "the outline of glyph " + std::to_string(glyph) + " rises above its box";
    }
    return std::nullopt;
}

/// `drawable` (ascending) with the layers of its color glyphs added, ascending, each once: the color font loader
/// rasterizes them when it draws one.
std::vector<int> withLayers(std::span<const int> drawable, const ColorTables& colors) {
    std::vector<int> glyphs{drawable.begin(), drawable.end()};
    if (colors.empty()) return glyphs;
    for (const int glyph : drawable)
        for (const ColorLayer& layer : colors.layersOf(glyph))
            glyphs.push_back(layer.glyph);
    std::ranges::sort(glyphs);
    const auto [from, to] = std::ranges::unique(glyphs);
    glyphs.erase(from, to);
    return glyphs;
}

/// The most a color glyph's layers may cover together, their boxes' areas added, in font sizes squared (the em
/// squared, or the height's where that is the size): 1024 layers of the font's size each took seconds to draw at 64
/// pixels. Segoe UI Emoji's busiest glyph (U+1F993, 27 layers) covers 4.8 em squared, its median one 1.2.
constexpr std::int64_t maxColorLayerArea = 32;

/// The color glyphs among `drawable`, whose layers withLayers() added and their checks found sound: the loader gives
/// one a bitmap of all its layers' boxes together, which must fit ImGui's atlas as one glyph's does (fitsAtlas(),
/// `size` too), and rasterizes every layer each time it draws one, which together may take `maxWork` (the work of
/// a few of the largest ordinary glyphs, by `work`) and cover at most maxColorLayerArea.
Problem checkColorGlyphs(const stbtt::stbtt_fontinfo& info, const ColorTables& colors, std::span<const int> drawable,
                         std::int64_t size, std::uint64_t maxWork,
                         const std::function<std::uint64_t(int)>& work) {
    if (colors.empty()) return std::nullopt;
    // A layer's box, measured once: a CFF glyph's box is its whole charstring run, and any number of color glyphs may
    // share a layer (65 000 of them with one heavy layer took minutes; found by the audit of December 2026).
    struct LayerBox {
        bool drawn = false;
        int x0 = 0, y0 = 0, x1 = 0, y1 = 0;
    };
    std::unordered_map<int, LayerBox> boxes;
    const auto boxOf = [&](int layer) -> const LayerBox& {
        const auto [it, added] = boxes.try_emplace(layer);
        if (added)
            it->second.drawn =
                stbtt::getGlyphBox(&info, layer, &it->second.x0, &it->second.y0, &it->second.x1, &it->second.y1) != 0;
        return it->second;
    };
    for (const int glyph : drawable) {
        const std::vector<ColorLayer> layers = colors.layersOf(glyph);
        std::optional<std::array<std::int64_t, 4>> box;
        std::uint64_t total = 0;
        std::int64_t area = 0; // at most 1024 layers of 65536 by 65536 units: no overflow
        for (const ColorLayer& layer : layers) {
            total += work(layer.glyph);
            const LayerBox& measured = boxOf(layer.glyph);
            if (!measured.drawn) continue; // an empty glyph
            const int x0 = measured.x0, y0 = measured.y0, x1 = measured.x1, y1 = measured.y1;
            area += std::max<std::int64_t>(0, std::int64_t{x1} - x0) * std::max<std::int64_t>(0, std::int64_t{y1} - y0);
            if (!box) box = std::array<std::int64_t, 4>{x0, y0, x1, y1};
            *box = {std::min<std::int64_t>((*box)[0], x0), std::min<std::int64_t>((*box)[1], y0),
                    std::max<std::int64_t>((*box)[2], x1), std::max<std::int64_t>((*box)[3], y1)};
        }
        if (total > maxWork || area > maxColorLayerArea * size * size)
            return "the color glyph " + std::to_string(glyph) + " is too complex";
        if (box && !fitsAtlas((*box)[2] - (*box)[0], (*box)[3] - (*box)[1], size))
            return "the color glyph " + std::to_string(glyph) + " is far larger than the font";
    }
    return std::nullopt;
}

/// One font of the data: the sfnt at `font`.
Problem checkSfnt(const Reader& r, std::size_t font) {
    // stb_truetype keeps offsets into the data in ints.
    if (r.size() > static_cast<std::size_t>(std::numeric_limits<int>::max())) return "the font is too large";
    if (!r.has(font, 12)) return "the font header is truncated";
    const std::uint32_t count = r.u16(font + 4);
    if (count == 0) return "the font has no tables";
    if (!r.has(font + 12, 16 * std::size_t{count})) return "the table directory is truncated";
    for (std::uint32_t i = 0; i < count; ++i) {
        const std::size_t record = font + 12 + 16 * std::size_t{i};
        if (!r.has(r.u32(record + 8), r.u32(record + 12))) {
            std::string tag;
            for (std::size_t j = 0; j < 4; ++j)
                tag += static_cast<char>(r.u8(record + j));
            return "table '" + tag + "' lies outside the file";
        }
    }

    // stbtt_InitFont's required tables, and the sizes of the fields it and the metrics lookups read.
    const auto cmap = findTable(r, font, "cmap");
    const auto head = findTable(r, font, "head");
    const auto hhea = findTable(r, font, "hhea");
    const auto hmtx = findTable(r, font, "hmtx");
    const auto maxp = findTable(r, font, "maxp");
    for (const auto& [table, tag] : {std::pair{&cmap, "cmap"}, std::pair{&head, "head"}, std::pair{&hhea, "hhea"},
                                     std::pair{&hmtx, "hmtx"}, std::pair{&maxp, "maxp"}})
        if (!*table) return "required table '" + std::string{tag} + "' is missing";
    if (head->length < 54) return "table 'head' is broken";
    if (hhea->length < 36) return "table 'hhea' is broken";
    if (maxp->length < 6) return "table 'maxp' is broken";
    // stb_truetype's table lookups return 0 for "missing", so a table at offset 0 would count as missing there.
    for (const auto* t : {&*cmap, &*head, &*hhea, &*hmtx, &*maxp})
        if (t->offset == 0) return "the table directory is broken";
    const std::size_t glyphs = r.u16(maxp->offset + 4);
    // stbtt_FindGlyphIndex gives glyph 0 (.notdef) for every character the font lacks, so it must exist.
    if (glyphs == 0) return "the font has no glyphs";
    // ImGui scales the font by 1 / its height, ascender - descender: 0 would scale every glyph to infinity, and a
    // negative height flips the edges stb_truetype's rasterizer sorts top to bottom, which trips its STBTT_asserts
    // (found by the `font` fuzz target).
    const std::int64_t height = heightOf(r, *hhea);
    if (height <= 0) return "table 'hhea' gives the font no height";
    // Text is drawn at the em size (FontMetrics::emScale), an icon font at its height: the larger glyphs of the two
    // must fit.
    const std::uint32_t unitsPerEm = r.u16(head->offset + 18);
    const std::int64_t size = emScaleOf(unitsPerEm, height) > 1.0f ? std::int64_t{unitsPerEm} : height;
    const std::size_t longMetrics = r.u16(hhea->offset + 34);
    if (longMetrics == 0 && glyphs > 0) return "table 'hhea' is broken";
    const std::size_t shortMetrics = glyphs > longMetrics ? glyphs - longMetrics : 0;
    if (4 * longMetrics + 2 * shortMetrics > hmtx->length) return "table 'hmtx' is truncated";
    if (auto p = checkCmap(r, *cmap, glyphs)) return p;

    if (const auto glyf = findTable(r, font, "glyf"); glyf && glyf->offset != 0) {
        const auto loca = findTable(r, font, "loca");
        if (!loca || loca->offset == 0) return "required table 'loca' is missing";
        const std::uint32_t format = r.u16(head->offset + 50);
        if (format > 1) return "table 'head' is broken";
        const std::size_t entry = format == 0 ? 2 : 4;
        if ((glyphs + 1) * entry > loca->length) return "table 'loca' is truncated";
        // stb_truetype takes a glyph to run from its loca offset to the next one.
        std::vector<std::size_t> starts(glyphs + 1);
        std::size_t previous = 0;
        for (std::size_t i = 0; i <= glyphs; ++i) {
            const std::size_t at = loca->offset + i * entry;
            const std::size_t offset = format == 0 ? 2 * std::size_t{r.u16(at)} : r.u32(at);
            if (offset < previous || offset > glyf->length) return "table 'loca' is broken";
            if (offset != previous && offset - previous < 10) return "table 'glyf' is broken"; // a glyph header
            starts[i] = previous = offset;
        }
        stbtt::stbtt_fontinfo info{};
        if (!initFont(r, font, info)) return "the font can't be read"; // checked: can't happen
        const std::optional<std::vector<int>> drawable = drawableGlyphs(info);
        if (!drawable) return std::string{missingGlyphs};
        const auto colors = ColorTables::read(r.bytes());
        if (!colors) return colors.error();
        const std::vector<int> drawn = withLayers(*drawable, *colors);
        Outlines outlines{r, glyf->offset, std::move(starts), size};
        if (auto p = outlines.check(drawn)) return p;
        if (auto p = checkTops(info, drawn, [&](int glyph) { return outlines.work(glyph); })) return p;
        return checkColorGlyphs(info, *colors, *drawable, size, 4 * Outlines::maxWork,
                                [&](int glyph) { return outlines.work(glyph); });
    }
    const auto cff = findTable(r, font, "CFF ");
    if (!cff || cff->offset == 0) return "the font has neither TrueType ('glyf') nor CFF outlines";
    std::size_t localLookup = 0;
    if (auto p = checkCff(r, *cff, glyphs, localLookup)) return p;
    stbtt::stbtt_fontinfo info{};
    if (!initFont(r, font, info)) return "the CFF table is broken";
    const std::optional<std::vector<int>> drawable = drawableGlyphs(info);
    if (!drawable) return std::string{missingGlyphs};
    const auto colors = ColorTables::read(r.bytes());
    if (!colors) return colors.error();
    const std::vector<int> drawn = withLayers(*drawable, *colors);
    const auto steps = checkCharstringWork(info, drawn, cff->length, localLookup);
    if (!steps) return steps.error();
    if (auto p = checkCharstrings(info, drawn, size)) return p;
    return checkColorGlyphs(info, *colors, *drawable, size, 4 * maxGlyphSteps, [&](int glyph) -> std::uint64_t {
        // `drawn` is ascending, with every layer in it.
        const auto it = std::ranges::lower_bound(drawn, glyph);
        return (*steps)[static_cast<std::size_t>(it - drawn.begin())];
    });
}

} // namespace

bool fitsAtlas(std::int64_t w, std::int64_t h, std::int64_t size) {
    const auto [shortSide, longSide] = std::minmax(w, h);
    return longSide <= 8 * size || (longSide <= 14 * size && shortSide <= 4 * size);
}

FontMetrics fontMetrics(std::span<const std::byte> bytes) {
    const Reader r{bytes};
    if (r.size() < 16) return {};
    const std::size_t font = r.tagIs(0, "ttcf") ? r.u32(12) : 0;
    if (!r.has(font, 12) || !r.has(font + 12, 16 * std::size_t{r.u16(font + 4)})) return {};
    const auto head = findTable(r, font, "head"), hhea = findTable(r, font, "hhea");
    if (!head || !r.has(head->offset, 20) || !hhea || !r.has(hhea->offset, 8)) return {};
    const std::int64_t height = heightOf(r, *hhea);
    if (height <= 0) return {};
    const auto ascender = static_cast<std::int16_t>(r.u16(hhea->offset + 4));
    return {.emScale = emScaleOf(r.u16(head->offset + 18), height),
            .baseline = static_cast<float>(ascender) / static_cast<float>(height)};
}

std::optional<std::string> checkFont(std::span<const std::byte> bytes) {
    const Reader r{bytes};
    if (r.size() < 12) return std::string{notAFont};
    if (r.tagIs(0, std::string_view{"\0\1\0\0", 4}) || r.tagIs(0, "OTTO") || r.tagIs(0, "true")) return checkSfnt(r, 0);
    if (!r.tagIs(0, "ttcf")) return std::string{notAFont};
    // A collection: ImGui loads its first font.
    const std::uint32_t version = r.u32(4);
    if (version != 0x00010000 && version != 0x00020000) return "the font collection header is broken";
    if (r.u32(8) == 0 || r.u32(8) > 0x7FFFFFFF || !r.has(12, 4)) return "the font collection is empty";
    return checkSfnt(r, r.u32(12));
}

} // namespace imlui
