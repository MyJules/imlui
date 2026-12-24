// The color glyphs of a font: its COLR table's version 0 records (a glyph drawn as a stack of other glyphs, each in a
// color) and the colors of its CPAL table's first palette. Read from untrusted bytes: every offset and count is checked
// against the table before anything is used, so a font that passes ColorTables::read() is never read out of bounds.
// checkFont() (imlui.theme.font_check) rejects a font whose tables are broken and checks the outlines of the layers;
// the color font loader (imlui.theme.color_font) draws the layers. COLR version 1 paints (gradients, transforms) are
// not read: a version 1 table that also has version 0 records (Segoe UI Emoji's has both) is drawn from those.
export module imlui.theme.color_tables;

import std;

export namespace imlui {

/// A layer's palette index that stands for the text's own color rather than a palette's.
inline constexpr std::uint16_t foregroundColor = 0xFFFF;

/// The most layers one color glyph may have: each is a glyph rasterized when it is drawn. Segoe UI Emoji's largest
/// has 120.
inline constexpr std::size_t maxColorLayers = 1024;

/// The most layers all color glyphs of a font may have together, a layer record counted for each glyph that uses it:
/// they may share records, so a small file could name 67 million. Segoe UI Emoji has 55 497.
inline constexpr std::size_t maxColorLayersTogether = std::size_t{1} << 20;

/// One layer of a color glyph: an ordinary glyph of the same font, filled with one color.
struct ColorLayer {
    int glyph = 0;
    std::uint16_t palette = 0; ///< an index into the palette, or foregroundColor

    bool operator==(const ColorLayer&) const = default;
};

/// A palette color, alpha not premultiplied.
struct PaletteColor {
    std::uint8_t r = 0, g = 0, b = 0, a = 0;

    bool operator==(const PaletteColor&) const = default;
};

/// The COLR version 0 records and the first CPAL palette of a font. It points into the font's bytes, which must outlive
/// it. Empty (no color glyphs) by default.
class ColorTables {
public:
    /// The tables of `font` (font 0 of a collection, the one ImGui loads). Empty when the font has no COLR table, no
    /// version 0 records in it, or a COLR version it doesn't know, and when `font` isn't a font at all (checkFont() says
    /// why). An error (`table 'COLR' is broken: ...`) when a table is there but broken: an offset or count past its
    /// table, a glyph the font doesn't have, a palette index past the palette, base glyphs out of order, a glyph with
    /// more than maxColorLayers layers, more than maxColorLayersTogether in all, or COLR without CPAL.
    [[nodiscard]] static std::expected<ColorTables, std::string> read(std::span<const std::byte> font);

    /// Whether the font has no color glyph.
    [[nodiscard]] bool empty() const { return m_baseCount == 0; }
    /// How many glyphs have layers (base glyph records).
    [[nodiscard]] std::size_t baseGlyphCount() const { return m_baseCount; }
    /// The layers of `glyph`, bottom first; empty when it isn't a color glyph.
    [[nodiscard]] std::vector<ColorLayer> layersOf(int glyph) const;
    /// Every glyph some color glyph uses as a layer, ascending, each once.
    [[nodiscard]] std::vector<int> layerGlyphs() const;
    /// The palette's color `index`; nullopt for foregroundColor.
    [[nodiscard]] std::optional<PaletteColor> color(std::uint16_t index) const;

private:
    [[nodiscard]] std::uint32_t u16(std::size_t at) const;

    std::span<const std::byte> m_bytes;
    std::size_t m_baseRecords = 0; ///< where the base glyph records start in m_bytes
    std::size_t m_baseCount = 0;
    std::size_t m_layerRecords = 0;
    std::size_t m_layerCount = 0;
    std::size_t m_colors = 0; ///< the palette's first color record
    std::size_t m_colorCount = 0;
};

} // namespace imlui

module :private;

namespace imlui {

namespace {

/// Big-endian reads that say when they would leave the data.
struct ColorTableReader {
    std::span<const std::byte> bytes;

    [[nodiscard]] bool has(std::size_t at, std::size_t length) const {
        return at <= bytes.size() && length <= bytes.size() - at;
    }
    [[nodiscard]] std::uint32_t u8(std::size_t at) const { return std::to_integer<std::uint32_t>(bytes[at]); }
    [[nodiscard]] std::uint32_t u16(std::size_t at) const { return (u8(at) << 8) | u8(at + 1); }
    [[nodiscard]] std::uint32_t u32(std::size_t at) const { return (u16(at) << 16) | u16(at + 2); }
};

struct ColorTableSpan {
    std::size_t offset = 0;
    std::size_t length = 0;
};

/// The directory record `tag` of the font at `font`; nullopt when there is none or the directory is cut short.
std::optional<ColorTableSpan> colorTableOf(const ColorTableReader& r, std::size_t font, std::string_view tag) {
    if (!r.has(font, 12)) return std::nullopt;
    const std::size_t count = r.u16(font + 4);
    if (!r.has(font + 12, 16 * count)) return std::nullopt;
    for (std::size_t i = 0; i < count; ++i) {
        const std::size_t record = font + 12 + 16 * i;
        bool match = true;
        for (std::size_t k = 0; k < 4; ++k)
            match = match && r.u8(record + k) == static_cast<unsigned char>(tag[k]);
        if (match) return ColorTableSpan{r.u32(record + 8), r.u32(record + 12)};
    }
    return std::nullopt;
}

} // namespace

std::expected<ColorTables, std::string> ColorTables::read(std::span<const std::byte> font) {
    const ColorTableReader r{font};
    if (!r.has(0, 16)) return ColorTables{};
    const std::size_t at = r.u32(0) == 0x74746366 ? r.u32(12) : 0; // 'ttcf': a collection's first font
    const auto colr = colorTableOf(r, at, "COLR");
    if (!colr) return ColorTables{};
    const auto broken = [](std::string_view table, std::string_view why) {
        return std::unexpected{"table '" + std::string{table} + "' is broken: " + std::string{why}};
    };
    if (!r.has(colr->offset, colr->length) || colr->length < 14) return broken("COLR", "it is cut short");
    const std::size_t c = colr->offset;
    // Version 1 keeps version 0's header and records first; a later version may not.
    if (r.u16(c) > 1) return ColorTables{};
    const std::size_t baseCount = r.u16(c + 2);
    if (baseCount == 0) return ColorTables{};
    const std::size_t baseOffset = r.u32(c + 4), layerOffset = r.u32(c + 8), layerCount = r.u16(c + 12);
    if (baseOffset > colr->length || 6 * baseCount > colr->length - baseOffset)
        return broken("COLR", "its base glyphs lie outside it");
    if (layerOffset > colr->length || 4 * layerCount > colr->length - layerOffset)
        return broken("COLR", "its layers lie outside it");

    const auto cpal = colorTableOf(r, at, "CPAL");
    if (!cpal) return broken("COLR", "the font has no 'CPAL' table for its colors");
    if (!r.has(cpal->offset, cpal->length) || cpal->length < 14) return broken("CPAL", "it is cut short");
    const std::size_t p = cpal->offset;
    const std::size_t entries = r.u16(p + 2), palettes = r.u16(p + 4), records = r.u16(p + 6);
    const std::size_t recordsOffset = r.u32(p + 8);
    if (palettes == 0 || 12 + 2 * palettes > cpal->length) return broken("CPAL", "it has no palette");
    const std::size_t first = r.u16(p + 12);
    if (first + entries > records) return broken("CPAL", "its first palette lies past its colors");
    if (recordsOffset > cpal->length || 4 * records > cpal->length - recordsOffset)
        return broken("CPAL", "its colors lie outside it");

    const auto maxp = colorTableOf(r, at, "maxp");
    if (!maxp || !r.has(maxp->offset, 6)) return ColorTables{}; // not a font checkFont() accepts
    const std::size_t glyphs = r.u16(maxp->offset + 4);

    const std::size_t bases = c + baseOffset, layers = c + layerOffset;
    std::optional<std::size_t> previous;
    std::size_t together = 0;
    for (std::size_t i = 0; i < baseCount; ++i) {
        const std::size_t record = bases + 6 * i;
        const std::size_t glyph = r.u16(record), firstLayer = r.u16(record + 2), count = r.u16(record + 4);
        // Looked up by a binary search.
        if (previous && glyph <= *previous) return broken("COLR", "its base glyphs are out of order");
        previous = glyph;
        if (glyph >= glyphs) return broken("COLR", "a base glyph isn't in the font");
        if (count > maxColorLayers) return broken("COLR", "a glyph has too many layers");
        if (firstLayer + count > layerCount) return broken("COLR", "a glyph's layers lie past its layers");
        together += count;
        if (together > maxColorLayersTogether) return broken("COLR", "its glyphs have too many layers together");
    }
    for (std::size_t i = 0; i < layerCount; ++i) {
        const std::size_t record = layers + 4 * i;
        if (r.u16(record) >= glyphs) return broken("COLR", "a layer's glyph isn't in the font");
        const std::uint32_t palette = r.u16(record + 2);
        if (palette != foregroundColor && palette >= entries) return broken("COLR", "a layer's color isn't in the palette");
    }

    ColorTables t;
    t.m_bytes = font;
    t.m_baseRecords = bases;
    t.m_baseCount = baseCount;
    t.m_layerRecords = layers;
    t.m_layerCount = layerCount;
    t.m_colors = p + recordsOffset + 4 * first;
    t.m_colorCount = entries;
    return t;
}

std::uint32_t ColorTables::u16(std::size_t at) const { return ColorTableReader{m_bytes}.u16(at); }

std::vector<ColorLayer> ColorTables::layersOf(int glyph) const {
    std::vector<ColorLayer> out;
    if (glyph < 0) return out;
    const auto wanted = static_cast<std::uint32_t>(glyph);
    // read() checked the records: inside the bytes and ascending by glyph.
    std::size_t low = 0, high = m_baseCount;
    while (low < high) {
        const std::size_t mid = low + (high - low) / 2;
        const std::uint32_t g = u16(m_baseRecords + 6 * mid);
        if (g == wanted) {
            const std::size_t record = m_baseRecords + 6 * mid;
            const std::size_t first = u16(record + 2), count = u16(record + 4);
            out.reserve(count);
            for (std::size_t i = first; i < first + count; ++i) {
                const std::size_t layer = m_layerRecords + 4 * i;
                out.push_back({static_cast<int>(u16(layer)), static_cast<std::uint16_t>(u16(layer + 2))});
            }
            return out;
        }
        if (g < wanted)
            low = mid + 1;
        else
            high = mid;
    }
    return out;
}

std::vector<int> ColorTables::layerGlyphs() const {
    std::vector<int> glyphs;
    for (std::size_t i = 0; i < m_baseCount; ++i) {
        const std::size_t record = m_baseRecords + 6 * i;
        const std::size_t first = u16(record + 2), count = u16(record + 4);
        for (std::size_t k = first; k < first + count; ++k)
            glyphs.push_back(static_cast<int>(u16(m_layerRecords + 4 * k)));
    }
    std::ranges::sort(glyphs);
    const auto [from, to] = std::ranges::unique(glyphs);
    glyphs.erase(from, to);
    return glyphs;
}

std::optional<PaletteColor> ColorTables::color(std::uint16_t index) const {
    if (index == foregroundColor || index >= m_colorCount) return std::nullopt;
    const std::size_t at = m_colors + 4 * std::size_t{index};
    const ColorTableReader r{m_bytes};
    // CPAL stores blue, green, red, alpha.
    return PaletteColor{.r = static_cast<std::uint8_t>(r.u8(at + 2)),
                        .g = static_cast<std::uint8_t>(r.u8(at + 1)),
                        .b = static_cast<std::uint8_t>(r.u8(at)),
                        .a = static_cast<std::uint8_t>(r.u8(at + 3))};
}

} // namespace imlui
