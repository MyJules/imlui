// Glyph boxes: corrects a TrueType font whose file gives a composite glyph a box smaller than its parts.
//
// A glyph in `glyf` starts with its box, and ImGui's bitmap of it is as large as that box: what lies outside isn't drawn.
// Some fonts get it wrong for glyphs made of others. Selawik (Fluent's) gives "…" and "„" the box of one of their parts,
// so one dot of three showed, and half a quote. The font file stays as it is (Selawik's license reserves its name); the
// bytes ImGui is given are a copy with those boxes widened to hold the parts.
export module imlui.theme.glyph_boxes;

import std;

import imlui.theme.font_check;

export namespace imlui {

/// A copy of font `bytes` (font 0 of a collection) in which every composite glyph's box holds its parts; nullopt when all
/// do already, or the font has no `glyf` outlines. Left alone: glyphs with a scaled or turned part (their box can't be told
/// from the parts' boxes), empty boxes, and boxes that would be too large for the atlas (fitsAtlas()), so a sound font
/// that passed checkFont() still does (one whose tables overlap may not: check the copy before drawing with it). Reads
/// nothing outside `bytes`, whatever they are.
[[nodiscard]] std::optional<std::vector<std::byte>> withWholeBoxes(std::span<const std::byte> bytes);

} // namespace imlui

module :private;

namespace imlui {

namespace {

/// A glyph's box, in font units.
struct GlyphBox {
    int xMin = 0, yMin = 0, xMax = 0, yMax = 0;
};

/// The tables of the font that place and measure its glyphs, each read inside the bytes.
class GlyphTable {
public:
    /// nullopt: a table is missing or cut short.
    static std::optional<GlyphTable> read(std::span<const std::byte> bytes) {
        GlyphTable t{bytes};
        std::size_t font = 0;
        if (!t.has(0, 16)) return std::nullopt;
        if (t.u32(0) == 0x74746366) font = t.u32(12); // "ttcf"
        if (!t.has(font, 12)) return std::nullopt;
        const auto head = t.table(font, 0x68656164, 54), maxp = t.table(font, 0x6D617870, 6),
                   hhea = t.table(font, 0x68686561, 8), loca = t.table(font, 0x6C6F6361, 0),
                   glyf = t.table(font, 0x676C7966, 0);
        if (!head || !maxp || !hhea || !loca || !glyf) return std::nullopt;
        t.m_glyphs = t.u16(maxp->first + 4);
        t.m_loca = loca->first;
        std::tie(t.m_glyf, t.m_glyfSize) = *glyf;
        t.m_longOffsets = t.u16(head->first + 50) != 0;
        if ((t.m_glyphs + 1) * (t.m_longOffsets ? 4 : 2) > loca->second) return std::nullopt;
        // What is drawn as large as the font size: the em, or the font's height (fontMetrics()).
        t.m_size = std::min<int>(static_cast<int>(t.u16(head->first + 18)),
                                 t.i16(hhea->first + 4) - t.i16(hhea->first + 6));
        return t.m_size > 0 ? std::optional{t} : std::nullopt;
    }

    [[nodiscard]] std::size_t glyphs() const { return m_glyphs; }
    [[nodiscard]] int size() const { return m_size; }

    /// The glyph's bytes, [first, second), with a whole header; nullopt when it is empty or not inside `glyf`.
    [[nodiscard]] std::optional<std::pair<std::size_t, std::size_t>> range(std::size_t glyph) const {
        if (glyph >= m_glyphs) return std::nullopt;
        const auto at = [&](std::size_t g) {
            return m_longOffsets ? std::size_t{u32(m_loca + 4 * g)} : 2 * std::size_t{u16(m_loca + 2 * g)};
        };
        const std::size_t begin = at(glyph), end = at(glyph + 1);
        if (end > m_glyfSize || begin > end || end - begin < 10) return std::nullopt;
        return std::pair{m_glyf + begin, m_glyf + end};
    }

    [[nodiscard]] GlyphBox box(std::size_t glyphAt) const {
        return {i16(glyphAt + 2), i16(glyphAt + 4), i16(glyphAt + 6), i16(glyphAt + 8)};
    }

    /// The box around the boxes of the parts of the composite glyph in `range`; nullopt when a part is scaled or turned,
    /// placed by its points, or cut short, or no part has an outline.
    [[nodiscard]] std::optional<GlyphBox> partsBox(std::pair<std::size_t, std::size_t> range) const {
        std::optional<GlyphBox> all;
        std::size_t at = range.first + 10;
        for (bool more = true; more;) {
            if (at + 6 > range.second) return std::nullopt;
            const unsigned flags = u16(at);
            const auto part = this->range(u16(at + 2));
            constexpr unsigned words = 1, offsets = 2, scales = 1 << 3 | 1 << 6 | 1 << 7, follows = 1 << 5;
            if (!(flags & offsets) || (flags & scales)) return std::nullopt;
            at += 4;
            int dx = 0, dy = 0;
            if (flags & words) {
                if (at + 4 > range.second) return std::nullopt;
                dx = i16(at), dy = i16(at + 2);
                at += 4;
            } else {
                dx = static_cast<std::int8_t>(u8(at)), dy = static_cast<std::int8_t>(u8(at + 1));
                at += 2;
            }
            more = (flags & follows) != 0;
            if (!part) continue; // a space, or no such glyph: draws nothing
            const GlyphBox b = box(part->first);
            const GlyphBox moved{b.xMin + dx, b.yMin + dy, b.xMax + dx, b.yMax + dy};
            all = all ? around(*all, moved) : moved;
        }
        return all;
    }

    static GlyphBox around(GlyphBox a, GlyphBox b) {
        return {std::min(a.xMin, b.xMin), std::min(a.yMin, b.yMin), std::max(a.xMax, b.xMax),
                std::max(a.yMax, b.yMax)};
    }

    [[nodiscard]] int i16(std::size_t at) const { return static_cast<std::int16_t>(u16(at)); }

private:
    explicit GlyphTable(std::span<const std::byte> bytes) : m_bytes{bytes} {}

    /// Offset and size of the table `tag` of the font whose directory is at `font`: the first with that tag, as
    /// stb_truetype and checkFont() take it. nullopt: none, not inside the bytes, or under `least` bytes.
    [[nodiscard]] std::optional<std::pair<std::size_t, std::size_t>> table(std::size_t font, std::uint32_t tag,
                                                                           std::size_t least) const {
        for (std::size_t i = 0, count = u16(font + 4); i < count; ++i) {
            const std::size_t record = font + 12 + 16 * i;
            if (!has(record, 16)) return std::nullopt;
            if (u32(record) != tag) continue;
            const std::size_t offset = u32(record + 8), size = u32(record + 12);
            if (!has(offset, size) || size < least) return std::nullopt;
            return std::pair{offset, size};
        }
        return std::nullopt;
    }

    [[nodiscard]] bool has(std::size_t offset, std::size_t size) const {
        return offset <= m_bytes.size() && size <= m_bytes.size() - offset;
    }
    [[nodiscard]] unsigned u8(std::size_t at) const { return std::to_integer<unsigned>(m_bytes[at]); }
    [[nodiscard]] unsigned u16(std::size_t at) const { return u8(at) << 8 | u8(at + 1); }
    [[nodiscard]] std::uint32_t u32(std::size_t at) const { return std::uint32_t{u16(at)} << 16 | u16(at + 2); }

    std::span<const std::byte> m_bytes;
    std::size_t m_glyf = 0, m_glyfSize = 0, m_loca = 0, m_glyphs = 0;
    bool m_longOffsets = false;
    int m_size = 0;
};

} // namespace

std::optional<std::vector<std::byte>> withWholeBoxes(std::span<const std::byte> bytes) {
    const auto table = GlyphTable::read(bytes);
    if (!table) return std::nullopt;
    const int slack = table->size() / 100; // a box a little off is rounding, and the bitmap has room for it
    std::optional<std::vector<std::byte>> fixed;
    std::size_t last = 0; // glyphs in order, so the work is bounded by the table's size
    for (std::size_t glyph = 0; glyph < table->glyphs(); ++glyph) {
        const auto range = table->range(glyph);
        if (!range || range->first < last) continue;
        last = range->second;
        if (table->i16(range->first) >= 0) continue; // contours of its own
        const GlyphBox box = table->box(range->first);
        // checkFont() lets an empty box pass whatever its outline is, as it is never drawn.
        if (box.xMin >= box.xMax || box.yMin >= box.yMax) continue;
        const auto parts = table->partsBox(*range);
        if (!parts) continue;
        const GlyphBox whole = GlyphTable::around(box, *parts);
        if (box.xMin - whole.xMin <= slack && box.yMin - whole.yMin <= slack && whole.xMax - box.xMax <= slack &&
            whole.yMax - box.yMax <= slack)
            continue;
        const std::array sides{whole.xMin, whole.yMin, whole.xMax, whole.yMax};
        if (!std::ranges::all_of(sides, [](int v) { return std::in_range<std::int16_t>(v); }) ||
            !fitsAtlas(whole.xMax - whole.xMin, whole.yMax - whole.yMin, table->size()))
            continue;
        if (!fixed) fixed.emplace(bytes.begin(), bytes.end());
        for (std::size_t i = 0; i < sides.size(); ++i) {
            const auto v = static_cast<std::uint16_t>(sides[i]);
            (*fixed)[range->first + 2 + 2 * i] = static_cast<std::byte>(v >> 8);
            (*fixed)[range->first + 3 + 2 * i] = static_cast<std::byte>(v & 0xFF);
        }
    }
    return fixed;
}

} // namespace imlui
