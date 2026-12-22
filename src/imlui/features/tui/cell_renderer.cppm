// ImGui's draw data as cells.
//
// A glyph is a quad whose texture coordinates lie in the pixel the cell fonts gave its character
// (imlui.features.tui.cell_font); anything else is triangles, sampled once per cell, at its center. Strokes thinner
// than half a cell are left out, rather than filling whole cells where one happens to cross centers.
export module imlui.features.tui.cell_renderer;

import std;
import imgui;
import imlui.runtime.context_key;
import imlui.theme.font_library;
import imlui.features.tui.cell_font;
import imlui.features.tui.cells;

export namespace imlui::terminal {

/// Draws a frame over `grid`, whose size is the display's in cells, from `background` on every cell. Between
/// ImGui::Render and the next NewFrame, in the context that drew it, with useCellFonts().
void drawCells(const ImDrawData& data, Grid& grid, Rgb background = {});

} // namespace imlui::terminal

module :private;

namespace imlui::terminal {

namespace {

/// Pixels a glyph may lie left of or above the middle between two cells and still belong to the later one: text
/// centered on half a cell keeps its letters a cell apart whatever the rounding.
constexpr float cellSlack = 0.25f;
/// Strokes and rects thinner than this aren't drawn: half a cell's width, with room for the pixel that anti-aliasing
/// adds to a stroke.
constexpr float thinnestShape = 4.5f;
constexpr float opaqueAlpha = 0.95f;
constexpr float invisibleAlpha = 1.0f / 255.0f;

struct PaintColor {
    float r = 0, g = 0, b = 0, a = 0; ///< 0 to 255, the alpha 0 to 1
};

PaintColor unpacked(ImU32 c) {
    const auto channel = [c](unsigned shift) { return static_cast<float>((c >> shift) & 0xFFu); };
    return {channel(0), channel(8), channel(16), channel(24) / 255.0f};
}

Rgb blended(Rgb under, const PaintColor& c) {
    const auto mix = [&](std::uint8_t from, float to) {
        return static_cast<std::uint8_t>(std::lround(static_cast<float>(from) * (1.0f - c.a) + to * c.a));
    };
    return {mix(under.r, c.r), mix(under.g, c.g), mix(under.b, c.b)};
}

/// A character of the atlas, by its pixel.
struct AtlasChar {
    char32_t ch = 0;
    int cells = 1;
    bool bold = false;
    const ImFontGlyph* glyph = nullptr;
};

/// The atlas's characters by their pixel, kept between frames: made again only when what they are made of changed
/// (CellPainter::readFonts()), not on every frame from every glyph baked. Glyphs baked since (a canvas's braille
/// dots, a few a frame) are added to it.
struct CellGlyphMap {
    /// A baked font as the map last read it.
    struct Bake {
        const ImFontBaked* baked = nullptr;
        std::uint64_t hash = 0; ///< of the font and its first `count` glyphs
        int count = 0;
    };
    std::uint64_t base = 0; ///< of what all of `chars` depends on: the context, the atlas's texture, the bold face
    bool made = false;
    std::vector<Bake> bakes; ///< in imgui::bakedFonts()'s order
    std::vector<Bake> read;  ///< this frame's, swapped with `bakes` (its memory kept)
    std::unordered_map<std::uint32_t, AtlasChar> chars;
};
CellGlyphMap cellGlyphMap; // main thread only, like ImGui

/// `h` with `v` mixed in (SplitMix64's finalizer on `v`, then a multiply): a 64-bit hash of a sequence of words.
std::uint64_t cellHashed(std::uint64_t h, std::uint64_t v) {
    v += 0x9E3779B97F4A7C15ull;
    v = (v ^ (v >> 30)) * 0xBF58476D1CE4E5B9ull;
    v = (v ^ (v >> 27)) * 0x94D049BB133111EBull;
    v ^= v >> 31;
    return (std::rotl(h, 23) ^ v) * 0x100000001B3ull;
}

/// The cells whose centers lie in a clip rect.
struct CellClip {
    int x0 = 0, y0 = 0, x1 = 0, y1 = 0; ///< x1, y1: past the last
    [[nodiscard]] bool empty() const { return x0 >= x1 || y0 >= y1; }
    [[nodiscard]] bool contains(int x, int y) const { return x >= x0 && y >= y0 && x < x1 && y < y1; }
};

/// The first cell whose center is at `pixels` or later, between 0 and `count`.
int firstCellFrom(float pixels, float size, int count) {
    return static_cast<int>(std::clamp(std::ceil(pixels / size - 0.5f), 0.0f, static_cast<float>(count)));
}

/// A frame being drawn.
class CellPainter {
public:
    CellPainter(const ImDrawData& data, Grid& grid);
    void draw(const ImDrawList& list, const ImDrawCmd& cmd);

private:
    /// What a command's triangles are filled with besides their vertices' color.
    struct Texels {
        const ImTextureData* texture = nullptr; ///< null: no pixels to read here
        [[nodiscard]] PaintColor at(double u, double v) const;
    };

    void readFonts();
    /// Draws the quad with the opposite corners `a` and `c` if it is a glyph's; false when it is none.
    bool glyph(const ImDrawVert& a, const ImDrawVert& c, const CellClip& clip);
    void triangle(const ImDrawVert& a, const ImDrawVert& b, const ImDrawVert& c, const CellClip& clip,
                  const Texels& texels);
    void put(int x, int y, const AtlasChar& ch, ImU32 color);
    void fill(int x, int y, const PaintColor& c);
    /// Takes the character out of a cell, with its other half when it is wide.
    void erase(int x, int y);

    Grid& m_grid;
    ImVec2 m_origin;
    const ImTextureData* m_fonts = nullptr;       ///< the atlas's texture
    std::vector<const ImTextureData*> m_oldFonts; ///< those it grew out of
    const std::unordered_map<std::uint32_t, AtlasChar>& m_chars = cellGlyphMap.chars;
};

CellPainter::CellPainter(const ImDrawData& data, Grid& grid) : m_grid{grid}, m_origin{data.DisplayPos} { readFonts(); }

void CellPainter::readFonts() {
    const ImFontAtlas* atlas = ImGui::GetIO().Fonts;
    m_fonts = atlas ? atlas->TexData : nullptr;
    if (!m_fonts) return;
    for (const ImTextureData* t : atlas->TexList)
        if (t != m_fonts) m_oldFonts.push_back(t);
    // A face on higher lines is another font of the same file.
    const auto file = [](const ImFont* f) { return f && f->Sources.Size > 0 ? f->Sources[0]->FontData : nullptr; };
    const void* medium = file(imlui::mediumFace());
    if (medium == file(imlui::regularFace())) medium = nullptr;
    const auto bakes = imgui::bakedFonts();
    // The map is made of the context, the atlas's texture and size, which face is bold, and each baked font's glyphs
    // (where they are, the vector they lie in, their pixels and characters). Hashing them is a plain loop; making the
    // map hashed and allocated a node per glyph on every frame. Glyphs baked on demand since the last frame are
    // added, when those before them are as they were; anything else (a texture grown or repacked, which moves the
    // glyphs, a glyph vector that grew into other memory, another font) makes the map again.
    const auto address = [](const void* p) { return static_cast<std::uint64_t>(reinterpret_cast<std::uintptr_t>(p)); };
    const auto bits = [](float f) { return static_cast<std::uint64_t>(std::bit_cast<std::uint32_t>(f)); };
    std::uint64_t base = cellHashed(0, contextKey());
    base = cellHashed(base, address(atlas));
    base = cellHashed(base, address(m_fonts));
    base = cellHashed(base, static_cast<std::uint64_t>(static_cast<std::uint32_t>(m_fonts->UniqueID)));
    base = cellHashed(base, static_cast<std::uint64_t>(static_cast<std::uint32_t>(m_fonts->Width)) << 32 |
                                static_cast<std::uint32_t>(m_fonts->Height));
    base = cellHashed(base, address(medium));
    CellGlyphMap& map = cellGlyphMap;
    bool kept = map.made && base == map.base && map.bakes.size() == static_cast<std::size_t>(bakes.Size);
    map.read.clear();
    for (int i = 0; i < bakes.Size; ++i) {
        const ImFontBaked* baked = bakes[i];
        const CellGlyphMap::Bake* last = kept ? &map.bakes[static_cast<std::size_t>(i)] : nullptr;
        if (last && (last->baked != baked || last->count > baked->Glyphs.Size)) kept = false;
        std::uint64_t hash = cellHashed(0, address(baked));
        hash = cellHashed(hash, address(file(baked->OwnerFont)));
        hash = cellHashed(hash, address(baked->Glyphs.Data));
        for (int k = 0; k < baked->Glyphs.Size; ++k) {
            if (kept && k == last->count && hash != last->hash) kept = false;
            const ImFontGlyph& g = baked->Glyphs[k];
            hash = cellHashed(hash, static_cast<std::uint64_t>(g.Codepoint) << 1 | (g.Visible ? 1u : 0u));
            hash = cellHashed(hash, bits(g.U0) << 32 | bits(g.V0));
        }
        if (kept && last->count == baked->Glyphs.Size && hash != last->hash) kept = false;
        map.read.push_back({baked, hash, baked->Glyphs.Size});
    }
    if (!kept) map.chars.clear();
    for (int i = 0; i < bakes.Size; ++i) {
        const ImFontBaked* baked = bakes[i];
        const bool bold = medium && file(baked->OwnerFont) == medium;
        for (int k = kept ? map.bakes[static_cast<std::size_t>(i)].count : 0; k < baked->Glyphs.Size; ++k) {
            const ImFontGlyph& g = baked->Glyphs[k];
            if (!g.Visible) continue;
            const auto x = static_cast<std::uint32_t>(std::lround(g.U0 * static_cast<float>(m_fonts->Width)));
            const auto y = static_cast<std::uint32_t>(std::lround(g.V0 * static_cast<float>(m_fonts->Height)));
            const auto c = static_cast<char32_t>(g.Codepoint);
            map.chars.try_emplace(y << 16 | x, AtlasChar{shownAs(c), cellsOf(c), bold, &g});
        }
    }
    map.bakes.swap(map.read);
    map.base = base;
    map.made = true;
}

void CellPainter::erase(int x, int y) {
    Cell& cell = m_grid.at(x, y);
    if (cell.ch == 0 && x > 0) m_grid.at(x - 1, y).ch = U' ';
    if (x + 1 < m_grid.columns() && m_grid.at(x + 1, y).ch == 0) m_grid.at(x + 1, y).ch = U' ';
    cell.ch = U' ';
    cell.bold = false;
}

void CellPainter::fill(int x, int y, const PaintColor& c) {
    if (c.a < invisibleAlpha) return;
    Cell& cell = m_grid.at(x, y);
    cell.bg = blended(cell.bg, c);
    cell.fg = blended(cell.fg, c);
    if (c.a >= opaqueAlpha) erase(x, y);
}

void CellPainter::put(int x, int y, const AtlasChar& ch, ImU32 color) {
    for (int i = 0; i < ch.cells; ++i) {
        erase(x + i, y);
        Cell& cell = m_grid.at(x + i, y);
        cell.fg = blended(cell.bg, unpacked(color));
        cell.bold = ch.bold;
    }
    // After the erasing, which takes a right half for one of the character before it.
    m_grid.at(x, y).ch = ch.ch;
    if (ch.cells == 2) m_grid.at(x + 1, y).ch = 0;
}

bool CellPainter::glyph(const ImDrawVert& a, const ImDrawVert& c, const CellClip& clip) {
    // ImGui and the atlas cut glyphs at a clip rect on the CPU, texture coordinates too: the middle of what is left is
    // in the glyph's pixel still.
    const float width = static_cast<float>(m_fonts->Width), height = static_cast<float>(m_fonts->Height);
    const float u = (a.uv.x + c.uv.x) * 0.5f * width, v = (a.uv.y + c.uv.y) * 0.5f * height;
    if (!(u >= 0.0f && v >= 0.0f && u < width && v < height)) return false;
    const auto it = m_chars.find(static_cast<std::uint32_t>(v) << 16 | static_cast<std::uint32_t>(u));
    if (it == m_chars.end()) return false;
    const ImFontGlyph& g = *it->second.glyph;
    const float du = c.uv.x - a.uv.x, dv = c.uv.y - a.uv.y;
    if (du == 0.0f || dv == 0.0f || unpacked(a.col).a < invisibleAlpha) return true;
    // The middle of the whole glyph, from the part of it that the quad shows.
    const float cx = a.pos.x - m_origin.x + ((g.U0 + g.U1) * 0.5f - a.uv.x) * (c.pos.x - a.pos.x) / du;
    const float cy = a.pos.y - m_origin.y + ((g.V0 + g.V1) * 0.5f - a.uv.y) * (c.pos.y - a.pos.y) / dv;
    const int cells = it->second.cells;
    const float left = (cx + cellSlack) / cellWidth - static_cast<float>(cells - 1) * 0.5f;
    const float top = (cy + cellSlack) / cellHeight;
    // Far outside: not a cell, and no int either.
    if (!(std::fabs(left) < 1.0e6f && std::fabs(top) < 1.0e6f)) return true;
    const int x = static_cast<int>(std::floor(left)), y = static_cast<int>(std::floor(top));
    // Half a wide character can't be shown.
    if (clip.contains(x, y) && clip.contains(x + cells - 1, y)) put(x, y, it->second, a.col);
    return true;
}

PaintColor CellPainter::Texels::at(double u, double v) const {
    if (!texture) return {0.5f, 0.5f, 0.5f, 1.0f}; // some image: neither its white nor its black
    const auto texel = [](double t, int size) {
        return std::clamp(static_cast<int>(t * static_cast<double>(size)), 0, size - 1);
    };
    const auto index = static_cast<std::size_t>(texel(v, texture->Height)) * static_cast<std::size_t>(texture->Width) +
                       static_cast<std::size_t>(texel(u, texture->Width));
    const unsigned char* p = texture->Pixels + index * static_cast<std::size_t>(texture->BytesPerPixel);
    const auto unit = [](unsigned char c) { return static_cast<float>(c) / 255.0f; };
    if (texture->BytesPerPixel == 1) return {1.0f, 1.0f, 1.0f, unit(p[0])};
    return {unit(p[0]), unit(p[1]), unit(p[2]), unit(p[3])};
}

void CellPainter::triangle(const ImDrawVert& a, const ImDrawVert& b, const ImDrawVert& c, const CellClip& clip,
                           const Texels& texels) {
    if (((a.col | b.col | c.col) >> imgui::colAlphaShift) == 0) return;
    const auto [left, right] = std::minmax({a.pos.x, b.pos.x, c.pos.x});
    const auto [top, bottom] = std::minmax({a.pos.y, b.pos.y, c.pos.y});
    const int x0 = std::max(clip.x0, firstCellFrom(left - m_origin.x, cellWidth, m_grid.columns()));
    const int x1 = std::min(clip.x1, firstCellFrom(right - m_origin.x, cellWidth, m_grid.columns()));
    const int y0 = std::max(clip.y0, firstCellFrom(top - m_origin.y, cellHeight, m_grid.rows()));
    const int y1 = std::min(clip.y1, firstCellFrom(bottom - m_origin.y, cellHeight, m_grid.rows()));
    if (x0 >= x1 || y0 >= y1) return; // the most of them: no center in the box

    struct Point {
        double x, y;
    };
    const auto point = [&](const ImDrawVert& v) {
        return Point{static_cast<double>(v.pos.x - m_origin.x), static_cast<double>(v.pos.y - m_origin.y)};
    };
    const auto side = [](Point p, Point q, Point r) { return (q.x - p.x) * (r.y - p.y) - (q.y - p.y) * (r.x - p.x); };
    const Point pa = point(a), pb = point(b), pc = point(c);
    const double area = side(pa, pb, pc);
    if (area == 0.0) return;
    const PaintColor ca = unpacked(a.col), cb = unpacked(b.col), cc = unpacked(c.col);
    for (int y = y0; y < y1; ++y)
        for (int x = x0; x < x1; ++x) {
            // A hair off the center: a rect's diagonal runs through centers, and both of its triangles would color
            // the cell there (a translucent one twice).
            const Point p{(x + 0.5) * static_cast<double>(cellWidth) + 0.013,
                          (y + 0.5) * static_cast<double>(cellHeight) + 0.007};
            const double wa = side(pb, pc, p) / area, wb = side(pc, pa, p) / area, wc = 1.0 - wa - wb;
            if (wa < 0.0 || wb < 0.0 || wc < 0.0) continue;
            const PaintColor t = texels.at(
                wa * static_cast<double>(a.uv.x) + wb * static_cast<double>(b.uv.x) + wc * static_cast<double>(c.uv.x),
                wa * static_cast<double>(a.uv.y) + wb * static_cast<double>(b.uv.y) + wc * static_cast<double>(c.uv.y));
            const auto fa = static_cast<float>(wa), fb = static_cast<float>(wb), fc = static_cast<float>(wc);
            const auto mix = [&](float PaintColor::* m) { return (ca.*m * fa + cb.*m * fb + cc.*m * fc) * (t.*m); };
            fill(x, y, {mix(&PaintColor::r), mix(&PaintColor::g), mix(&PaintColor::b), mix(&PaintColor::a)});
        }
}

/// Whether the two triangles at `i` (six indices) make a stroke's segment or a thin rect: a quad with two parallel
/// sides closer than thinnestShape. Two neighbors in a filled shape's fan have none.
template <class Index>
bool thinPair(const ImDrawVert* vtx, const Index* i) {
    // The corners one triangle has and the other doesn't.
    int only = -1, other = 3 + 4 + 5;
    for (int k = 0; k < 3; ++k) {
        int twin = -1;
        for (int n = 3; n < 6; ++n)
            if (i[n] == i[k]) twin = n;
        if (twin >= 0)
            other -= twin;
        else if (only < 0)
            only = k;
        else
            return false; // one corner in common, or none
    }
    if (only < 0 || other < 3 || other > 5) return false;
    // The quad p, s, q, t: the sides ps and tq, and pt and sq.
    const ImVec2 p = vtx[i[only]].pos, q = vtx[i[other]].pos;
    const ImVec2 s = vtx[i[(only + 1) % 3]].pos, t = vtx[i[(only + 2) % 3]].pos;
    const auto close = [](ImVec2 a, ImVec2 b, ImVec2 c, ImVec2 d) { // ab and cd
        const ImVec2 u{b.x - a.x, b.y - a.y}, v{d.x - c.x, d.y - c.y}, w{c.x - a.x, c.y - a.y};
        const float lu = std::hypot(u.x, u.y), lv = std::hypot(v.x, v.y);
        const bool parallel = std::fabs(u.x * v.y - u.y * v.x) < 0.05f * lu * lv && u.x * v.x + u.y * v.y > 0.0f;
        return parallel && std::fabs(u.x * w.y - u.y * w.x) < thinnestShape * lu;
    };
    return close(p, s, t, q) || close(p, t, s, q);
}

void CellPainter::draw(const ImDrawList& list, const ImDrawCmd& cmd) {
    if (cmd.UserCallback || cmd.ElemCount < 3) return;
    const CellClip clip{firstCellFrom(cmd.ClipRect.x - m_origin.x, cellWidth, m_grid.columns()),
                        firstCellFrom(cmd.ClipRect.y - m_origin.y, cellHeight, m_grid.rows()),
                        firstCellFrom(cmd.ClipRect.z - m_origin.x, cellWidth, m_grid.columns()),
                        firstCellFrom(cmd.ClipRect.w - m_origin.y, cellHeight, m_grid.rows())};
    if (clip.empty()) return;
    const ImTextureData* texture = cmd.TexRef._TexData;
    const Texels texels{texture && texture->Pixels ? texture : nullptr};
    const bool text = texture && texture == m_fonts;
    // Drawn before the atlas grew in this very frame: where its glyphs were isn't known anymore. They are left out, for
    // a frame, rather than shown as blocks.
    const bool oldText = std::ranges::contains(m_oldFonts, texture);
    const ImDrawVert* vtx = list.VtxBuffer.Data + cmd.VtxOffset;
    const auto* idx = list.IdxBuffer.Data + cmd.IdxOffset;
    const auto* const end = idx + cmd.ElemCount;
    while (idx + 3 <= end) {
        if (idx + 6 <= end) {
            // ImGui draws a glyph as four vertices, indices v, v+1, v+2, v, v+2, v+3.
            const bool quad = (text || oldText) && idx[1] == idx[0] + 1 && idx[2] == idx[0] + 2 && idx[3] == idx[0] &&
                              idx[4] == idx[0] + 2 && idx[5] == idx[0] + 3;
            const ImDrawVert& a = vtx[idx[0]];
            const ImDrawVert& c = vtx[idx[2]];
            const bool shown = quad && (text ? glyph(a, c, clip) : a.uv.x != c.uv.x && a.uv.y != c.uv.y);
            if (shown || thinPair(vtx, idx)) {
                idx += 6;
                continue;
            }
        }
        triangle(vtx[idx[0]], vtx[idx[1]], vtx[idx[2]], clip, texels);
        idx += 3;
    }
}

/// The cell of the text caret, if a field has one.
std::optional<std::pair<int, int>> caretCell(const ImDrawData& data, const Grid& grid) {
    const ImGuiContext* ctx = ImGui::GetCurrentContext();
    if (!ctx || !ctx->PlatformImeData.WantVisible) return std::nullopt;
    // ImGui gives the caret's place to the left of it by a pixel.
    const ImVec2 at = ctx->PlatformImeData.InputPos;
    const float x = std::floor((at.x + 1.0f - data.DisplayPos.x) / cellWidth + 0.5f);
    const float y = std::floor((at.y + cellSlack - data.DisplayPos.y) / cellHeight + 0.5f);
    if (!(x >= 0.0f && y >= 0.0f && x < static_cast<float>(grid.columns()) && y < static_cast<float>(grid.rows())))
        return std::nullopt;
    return std::pair{static_cast<int>(x), static_cast<int>(y)};
}

} // namespace

void drawCells(const ImDrawData& data, Grid& grid, Rgb background) {
    for (int y = 0; y < grid.rows(); ++y)
        for (int x = 0; x < grid.columns(); ++x)
            grid.at(x, y) = Cell{.bg = background};
    CellPainter painter{data, grid};
    for (const ImDrawList* list : data.CmdLists)
        for (const ImDrawCmd& cmd : list->CmdBuffer)
            painter.draw(*list, cmd);
    grid.cursor = caretCell(data, grid);
}

} // namespace imlui::terminal
