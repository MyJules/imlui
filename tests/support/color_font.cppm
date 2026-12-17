// imlui.test.color_font: small TrueType fonts with color glyphs (COLR version 0 and CPAL), built in memory, for the color
// glyph tests and as a seed of the `font` fuzz target. Squares only: every glyph is one or more rectangles. No font file
// of the repo or the system is used, so the tests measure the same everywhere.
export module imlui.test.color_font;

import std;

export namespace imlui::test {

/// A rectangle of a glyph, in font units, y up from the baseline.
struct FontRect {
    int x0 = 0, y0 = 0, x1 = 0, y1 = 0;
};

struct FontGlyph {
    std::vector<FontRect> rects; ///< one contour each; none: an empty glyph
    int advance = 0;
};

struct FontLayer {
    int glyph = 0;
    std::uint16_t palette = 0; ///< 0xFFFF: the text's color
};

struct FontColorGlyph {
    int base = 0;
    std::vector<FontLayer> layers;
};

/// What buildFont() writes. Written as given, also when it breaks the format (for the tests of broken fonts).
struct FontSpec {
    int unitsPerEm = 1000;
    int ascender = 800;
    int descender = -200;
    std::vector<FontGlyph> glyphs;                   ///< glyph 0 first (.notdef)
    std::vector<std::pair<char32_t, int>> characters; ///< code point -> glyph, ascending by code point
    std::vector<FontColorGlyph> colorGlyphs;          ///< COLR's base glyphs; none: no COLR table
    std::vector<std::array<std::uint8_t, 4>> palette; ///< CPAL's one palette, RGBA
    bool cpal = true;                                 ///< writes CPAL (with colorGlyphs)
};

/// The font `spec` describes: the tables head, hhea, maxp, hmtx, cmap (one format 12 map), loca, glyf, and COLR and
/// CPAL when it has color glyphs.
[[nodiscard]] std::string buildFont(const FontSpec& spec);

/// The code points of colorFontSpec()'s glyphs: none of them in Roboto, which the tests draw the text with.
inline constexpr char32_t colorCharacter = 0x1F600;     ///< two layers: a red square, a smaller blue one on it
inline constexpr char32_t foregroundCharacter = 0x1F311; ///< one layer in the text's color
inline constexpr char32_t mixedCharacter = 0x1F534;      ///< a red layer and one in the text's color
inline constexpr char32_t plainCharacter = 0x1F1FA;      ///< no layers: an ordinary glyph
inline constexpr int colorGlyphAdvance = 1000;           ///< the advance of each, in units of a 1000-unit em

/// A font with one glyph of each kind above, upem 1000, ascender 800, descender -200.
[[nodiscard]] FontSpec colorFontSpec();

} // namespace imlui::test

module :private;

namespace imlui::test {

namespace {

void putU16(std::string& s, std::uint32_t v) {
    s.push_back(static_cast<char>((v >> 8) & 0xFF));
    s.push_back(static_cast<char>(v & 0xFF));
}

void putU32(std::string& s, std::uint32_t v) {
    putU16(s, v >> 16);
    putU16(s, v & 0xFFFF);
}

void putI16(std::string& s, int v) { putU16(s, static_cast<std::uint32_t>(static_cast<std::uint16_t>(v))); }

std::string glyphData(const FontGlyph& g) {
    std::string s;
    if (g.rects.empty()) return s;
    int xMin = g.rects[0].x0, yMin = g.rects[0].y0, xMax = g.rects[0].x1, yMax = g.rects[0].y1;
    for (const FontRect& r : g.rects) {
        xMin = std::min(xMin, r.x0), yMin = std::min(yMin, r.y0);
        xMax = std::max(xMax, r.x1), yMax = std::max(yMax, r.y1);
    }
    putI16(s, static_cast<int>(g.rects.size()));
    putI16(s, xMin), putI16(s, yMin), putI16(s, xMax), putI16(s, yMax);
    for (std::size_t i = 0; i < g.rects.size(); ++i)
        putU16(s, static_cast<std::uint32_t>(4 * i + 3)); // end points
    putU16(s, 0);                                         // no instructions
    s.append(4 * g.rects.size(), '\x01');                 // on the curve; coordinates as 16-bit deltas
    std::vector<std::pair<int, int>> points;
    for (const FontRect& r : g.rects)
        points.insert(points.end(), {{r.x0, r.y0}, {r.x0, r.y1}, {r.x1, r.y1}, {r.x1, r.y0}});
    int previous = 0;
    for (const auto& [x, y] : points)
        putI16(s, x - std::exchange(previous, x));
    previous = 0;
    for (const auto& [x, y] : points)
        putI16(s, y - std::exchange(previous, y));
    return s;
}

void pad4(std::string& s) {
    while (s.size() % 4 != 0)
        s.push_back('\0');
}

} // namespace

std::string buildFont(const FontSpec& spec) {
    const auto glyphCount = static_cast<std::uint32_t>(spec.glyphs.size());
    std::vector<std::pair<std::string, std::string>> tables;

    std::string glyf, loca;
    for (const FontGlyph& g : spec.glyphs) {
        putU32(loca, static_cast<std::uint32_t>(glyf.size()));
        glyf += glyphData(g);
        pad4(glyf);
    }
    putU32(loca, static_cast<std::uint32_t>(glyf.size()));

    std::string head;
    putU32(head, 0x00010000), putU32(head, 0x00010000), putU32(head, 0), putU32(head, 0x5F0F3CF5);
    putU16(head, 0x000B), putU16(head, static_cast<std::uint32_t>(spec.unitsPerEm));
    head.append(16, '\0'); // created, modified
    putI16(head, 0), putI16(head, spec.descender), putI16(head, spec.unitsPerEm), putI16(head, spec.ascender);
    putU16(head, 0), putU16(head, 8), putI16(head, 2), putI16(head, 1), putI16(head, 0); // long loca

    int widest = 0;
    for (const FontGlyph& g : spec.glyphs)
        widest = std::max(widest, g.advance);
    std::string hhea;
    putU32(hhea, 0x00010000), putI16(hhea, spec.ascender), putI16(hhea, spec.descender), putI16(hhea, 0);
    putU16(hhea, static_cast<std::uint32_t>(widest)), putI16(hhea, 0), putI16(hhea, 0), putI16(hhea, widest);
    putI16(hhea, 1), putI16(hhea, 0), putI16(hhea, 0);
    hhea.append(8, '\0');
    putI16(hhea, 0), putU16(hhea, glyphCount);

    std::string maxp;
    putU32(maxp, 0x00005000), putU16(maxp, glyphCount);

    std::string hmtx;
    for (const FontGlyph& g : spec.glyphs)
        putU16(hmtx, static_cast<std::uint32_t>(g.advance)), putI16(hmtx, g.rects.empty() ? 0 : g.rects[0].x0);

    std::string cmap;
    putU16(cmap, 0), putU16(cmap, 1), putU16(cmap, 3), putU16(cmap, 10), putU32(cmap, 12);
    putU16(cmap, 12), putU16(cmap, 0), putU32(cmap, static_cast<std::uint32_t>(16 + 12 * spec.characters.size()));
    putU32(cmap, 0), putU32(cmap, static_cast<std::uint32_t>(spec.characters.size()));
    for (const auto& [c, g] : spec.characters)
        putU32(cmap, c), putU32(cmap, c), putU32(cmap, static_cast<std::uint32_t>(g));

    tables = {{"cmap", cmap}, {"glyf", glyf}, {"head", head}, {"hhea", hhea},
              {"hmtx", hmtx}, {"loca", loca}, {"maxp", maxp}};
    if (!spec.colorGlyphs.empty()) {
        std::string colr;
        std::size_t layers = 0;
        for (const FontColorGlyph& c : spec.colorGlyphs)
            layers += c.layers.size();
        const auto bases = static_cast<std::uint32_t>(spec.colorGlyphs.size());
        putU16(colr, 0), putU16(colr, bases), putU32(colr, 14), putU32(colr, 14 + 6 * bases);
        putU16(colr, static_cast<std::uint32_t>(layers));
        std::uint32_t first = 0;
        for (const FontColorGlyph& c : spec.colorGlyphs) {
            putU16(colr, static_cast<std::uint32_t>(c.base)), putU16(colr, first);
            putU16(colr, static_cast<std::uint32_t>(c.layers.size()));
            first += static_cast<std::uint32_t>(c.layers.size());
        }
        for (const FontColorGlyph& c : spec.colorGlyphs)
            for (const FontLayer& l : c.layers)
                putU16(colr, static_cast<std::uint32_t>(l.glyph)), putU16(colr, l.palette);
        tables.emplace_back("COLR", colr);
        if (spec.cpal) {
            std::string cpal;
            const auto colors = static_cast<std::uint32_t>(spec.palette.size());
            putU16(cpal, 0), putU16(cpal, colors), putU16(cpal, 1), putU16(cpal, colors), putU32(cpal, 14);
            putU16(cpal, 0);
            for (const auto& [r, g, b, a] : spec.palette)
                cpal += {static_cast<char>(b), static_cast<char>(g), static_cast<char>(r), static_cast<char>(a)};
            tables.emplace_back("CPAL", cpal);
        }
    }
    std::ranges::sort(tables, {}, [](const auto& t) { return t.first; });

    std::string font;
    const auto count = static_cast<std::uint32_t>(tables.size());
    std::uint32_t power = 1, log = 0;
    while (power * 2 <= count)
        power *= 2, ++log;
    putU32(font, 0x00010000), putU16(font, count), putU16(font, 16 * power), putU16(font, log);
    putU16(font, 16 * count - 16 * power);
    std::size_t offset = 12 + 16 * tables.size();
    for (const auto& [tag, data] : tables) {
        font += tag;
        putU32(font, 0); // checksum: nothing reads it
        putU32(font, static_cast<std::uint32_t>(offset));
        putU32(font, static_cast<std::uint32_t>(data.size()));
        offset += (data.size() + 3) / 4 * 4;
    }
    for (const auto& t : tables) {
        font += t.second;
        pad4(font);
    }
    return font;
}

FontSpec colorFontSpec() {
    FontSpec spec;
    const FontRect full{100, 0, 900, 800};
    spec.glyphs = {
        {{}, 500},                     // 0 .notdef
        {{full}, colorGlyphAdvance},   // 1 colorCharacter (its outline, drawn without color)
        {{full}, colorGlyphAdvance},   // 2 the red layer
        {{{300, 200, 700, 600}}, 500}, // 3 the blue layer
        {{full}, colorGlyphAdvance},   // 4 foregroundCharacter
        {{{200, 100, 800, 700}}, 500}, // 5 a layer in the text's color
        {{full}, colorGlyphAdvance},   // 6 mixedCharacter
        {{full}, colorGlyphAdvance},   // 7 plainCharacter
    };
    spec.characters = {{plainCharacter, 7}, {colorCharacter, 1}, {foregroundCharacter, 4}, {mixedCharacter, 6}};
    std::ranges::sort(spec.characters);
    spec.colorGlyphs = {
        {1, {{2, 0}, {3, 1}}},
        {4, {{5, 0xFFFF}}},
        {6, {{2, 0}, {5, 0xFFFF}}},
    };
    spec.palette = {{255, 0, 0, 255}, {0, 0, 255, 255}};
    return spec;
}

} // namespace imlui::test
