// Lines in a terminal's cells, as braille dots (docs/terminal.md, "Charts and canvas lines"). A braille character
// (U+2800..U+28FF) is a grid of 2 x 4 dots, any of them on: a cell of 8 x 16 pixels gives 8 dots of 4 x 4 pixels each.
// A DotGrid holds the dots of what is being drawn (a Canvas's strokes, a chart's lines) over the cells of a clip rect,
// and writes them out as braille characters with a font of the terminal's cells (imlui.features.tui.cell_font), which
// the cell renderer turns into cells as any text. The renderer itself leaves thin strokes out; the elements that want
// lines ask for dots here.
//
// One color per cell: the last stroke that puts a dot in a cell gives it its color, and every dot of the cell stays.
// Lines are one dot wide, drawn with Bresenham's steps (no gaps on steep lines). Where a line goes on in about the same
// direction (it turns by less than 45 degrees: a curve's points), the dot at the joint that makes a right-angle step of
// three dots is left out, as the step of one segment would have none: a curve has no doubled dots. Where it turns more,
// the joint is a corner and stays (a rect's). A cell where text lies (keepText()) shows the text: its dots are dropped.
// Main thread only, like all drawing.
export module imlui.draw.dots;

import std;

import imgui;

export namespace imlui::draw {

/// A terminal cell in pixels (at scale 1, as imlui.features.tui.cells has it), and a dot: a quarter of its height, half
/// of its width.
inline constexpr float dotCellWidth = 8.0f, dotCellHeight = 16.0f;
inline constexpr float dotWidth = dotCellWidth / 2.0f, dotHeight = dotCellHeight / 4.0f;

/// The bit of the dot in column `x` (0, 1) and row `y` (0 to 3) of a braille character: U+2800 + the bits of its dots.
[[nodiscard]] constexpr std::uint8_t brailleBit(int x, int y) {
    constexpr std::uint8_t bits[4][2] = {{0x01, 0x08}, {0x02, 0x10}, {0x04, 0x20}, {0x40, 0x80}};
    return bits[y & 3][x & 1];
}
/// The braille character with the dots `bits` (brailleBit()'s).
[[nodiscard]] constexpr char32_t brailleOf(std::uint8_t bits) { return U'\u2800' + bits; }

/// The dots over a rect of cells (see the module comment). Keeps its memory from picture to picture: a canvas that
/// draws every frame allocates nothing once its grid has been as large.
class DotGrid {
public:
    /// Starts a picture over the cells whose centers lie in [clipMin, clipMax) (pixels on screen), the cells counted
    /// from `origin` (the display's top-left corner). Dots outside the clip rect are dropped.
    void begin(ImVec2 origin, ImVec2 clipMin, ImVec2 clipMax);
    /// Whether the picture has any cell.
    [[nodiscard]] bool empty() const { return m_columns <= 0 || m_rows <= 0; }

    /// The dot that holds the point `p` (pixels on screen), in dots from the origin.
    [[nodiscard]] std::pair<int, int> dotAt(ImVec2 p) const;
    /// Turns the dot (`x`, `y`) (dots from the origin) on, in `color`; nothing outside the grid or the clip rect.
    void dot(int x, int y, ImU32 color);
    /// Starts a line at the dot (`x`, `y`) and turns it on.
    void moveTo(int x, int y, ImU32 color);
    /// Draws the line from the last dot of moveTo() or lineTo() to (`x`, `y`), that dot left as it is.
    void lineTo(int x, int y, ImU32 color);

    /// The line from `a` to `b` (pixels on screen), its end dots included.
    void line(ImVec2 a, ImVec2 b, ImU32 color);
    /// The lines through `points` (pixels on screen), and back to the first one when `closed`.
    void polyline(std::span<const ImVec2> points, bool closed, ImU32 color);

    /// The cells whose centers lie in [lo, hi] (pixels on screen), and the one that holds its middle, show text: their
    /// dots aren't drawn.
    void keepText(ImVec2 lo, ImVec2 hi);
    /// keepText() for each glyph `dl` got from vertex `from` on: four vertices each, as ImGui's text.
    void keepTextOf(const ImDrawList& dl, int from);

    /// Draws the cells that have dots as braille characters with `font` at `size` (a font of cells), each in its color,
    /// into `dl` (whose clip rect is the picture's).
    void emit(ImDrawList* dl, ImFont* font, float size);

    /// The dots of the cell at `column`, `row` (cells from the origin): brailleBit()'s; 0 outside the grid.
    [[nodiscard]] std::uint8_t bitsAt(int column, int row) const;
    /// That cell's color (0 when it has no dot).
    [[nodiscard]] ImU32 colorAt(int column, int row) const;

private:
    struct Cell {
        std::uint8_t bits = 0;
        bool text = false;
        ImU32 color = 0;
    };
    /// The cell of the dot (`x`, `y`), null outside the grid.
    [[nodiscard]] Cell* cellOf(int x, int y);
    /// Turns the dot on as part of a line: drops the corner dot before it when it is the doubled dot of a right angle.
    void step(int x, int y, ImU32 color);
    /// A line in dots, after clipping (Bresenham). `direction`: the line's own, before its ends went to whole dots.
    void steps(int x0, int y0, int x1, int y1, ImU32 color, ImVec2 direction);
    /// The segment a-b in dots (fractional), cut to the grid with a dot to spare; false when nothing is left.
    [[nodiscard]] bool clipSegment(ImVec2& a, ImVec2& b) const;
    /// The segment from `a` to `b` (pixels), continuing the line when it starts where the last one ended.
    void segment(ImVec2 a, ImVec2 b, ImU32 color);

    std::vector<Cell> m_cells;
    ImVec2 m_origin{};
    ImVec2 m_clipMin{}, m_clipMax{};
    int m_column0 = 0, m_row0 = 0, m_columns = 0, m_rows = 0;
    /// The line being drawn: its last two dots, whether the last one turned on a dot that was off, the direction of the
    /// last segment, and whether the dot it is at joins two segments in about the same direction.
    struct Pen {
        int x = 0, y = 0, px = 0, py = 0;
        float dx = 0, dy = 0;
        bool down = false, hasPrev = false, lastNew = false, smoothJoint = false;
    } m_pen;
    std::string m_run; ///< the characters of the run being written (emit())
};

} // namespace imlui::draw

module :private;

namespace imlui::draw {

namespace {

/// The most cells a grid takes: a clip rect larger than any terminal is cut to it.
constexpr int maxCells = 1 << 20;

int floorDiv(int a, int b) { return a >= 0 ? a / b : -((-a + b - 1) / b); }

/// The first cell whose center is at `pixels` or later (the cell renderer's rule).
int firstCellFrom(float pixels, float size) {
    const float at = std::ceil(pixels / size - 0.5f);
    return static_cast<int>(std::clamp(at, -1.0e6f, 1.0e6f));
}

void appendUtf8(std::string& out, char32_t c) {
    out += static_cast<char>(0xE0 | (c >> 12));
    out += static_cast<char>(0x80 | ((c >> 6) & 0x3F));
    out += static_cast<char>(0x80 | (c & 0x3F));
}

} // namespace

void DotGrid::begin(ImVec2 origin, ImVec2 clipMin, ImVec2 clipMax) {
    m_origin = origin;
    m_clipMin = clipMin;
    m_clipMax = clipMax;
    m_column0 = firstCellFrom(clipMin.x - origin.x, dotCellWidth);
    m_row0 = firstCellFrom(clipMin.y - origin.y, dotCellHeight);
    m_columns = std::max(0, firstCellFrom(clipMax.x - origin.x, dotCellWidth) - m_column0);
    m_rows = std::max(0, firstCellFrom(clipMax.y - origin.y, dotCellHeight) - m_row0);
    if (static_cast<long long>(m_columns) * m_rows > maxCells) m_rows = maxCells / std::max(1, m_columns);
    m_cells.assign(static_cast<std::size_t>(m_columns) * static_cast<std::size_t>(m_rows), Cell{});
    m_pen = {};
}

std::pair<int, int> DotGrid::dotAt(ImVec2 p) const {
    const auto at = [](float v) { return static_cast<int>(std::clamp(std::floor(v), -1.0e8f, 1.0e8f)); };
    return {at((p.x - m_origin.x) / dotWidth), at((p.y - m_origin.y) / dotHeight)};
}

DotGrid::Cell* DotGrid::cellOf(int x, int y) {
    const int column = floorDiv(x, 2) - m_column0, row = floorDiv(y, 4) - m_row0;
    if (column < 0 || row < 0 || column >= m_columns || row >= m_rows) return nullptr;
    // The dot's middle in the clip rect: a cell the rect cuts shows only the dots inside it.
    const float cx = m_origin.x + (static_cast<float>(x) + 0.5f) * dotWidth;
    const float cy = m_origin.y + (static_cast<float>(y) + 0.5f) * dotHeight;
    if (cx < m_clipMin.x || cy < m_clipMin.y || cx >= m_clipMax.x || cy >= m_clipMax.y) return nullptr;
    return &m_cells[static_cast<std::size_t>(row) * static_cast<std::size_t>(m_columns) +
                    static_cast<std::size_t>(column)];
}

void DotGrid::dot(int x, int y, ImU32 color) {
    if (Cell* c = cellOf(x, y)) {
        c->bits |= brailleBit(x, y);
        c->color = color;
    }
}

void DotGrid::step(int x, int y, ImU32 color) {
    Pen& p = m_pen;
    if (p.down && x == p.x && y == p.y) return;
    // A right-angle step at a smooth joint: the joint touches both its neighbors along the axes, which touch each
    // other diagonally. It goes, unless an earlier stroke had it on.
    if (p.smoothJoint && p.hasPrev && std::abs(x - p.px) == 1 && std::abs(y - p.py) == 1 && p.lastNew) {
        if (Cell* c = cellOf(p.x, p.y)) c->bits &= static_cast<std::uint8_t>(~brailleBit(p.x, p.y));
        p.x = p.px;
        p.y = p.py;
        p.hasPrev = false;
    }
    Cell* c = cellOf(x, y);
    const std::uint8_t bit = brailleBit(x, y);
    const bool fresh = c && (c->bits & bit) == 0;
    if (c) {
        c->bits |= bit;
        c->color = color;
    }
    if (p.down) {
        p.px = p.x;
        p.py = p.y;
        p.hasPrev = true;
    }
    p.x = x;
    p.y = y;
    p.down = true;
    p.lastNew = fresh;
    p.smoothJoint = false;
}

void DotGrid::moveTo(int x, int y, ImU32 color) {
    m_pen = {};
    step(x, y, color);
}

void DotGrid::lineTo(int x, int y, ImU32 color) {
    if (!m_pen.down) {
        moveTo(x, y, color);
        return;
    }
    steps(m_pen.x, m_pen.y, x, y, color, {static_cast<float>(x - m_pen.x), static_cast<float>(y - m_pen.y)});
}

void DotGrid::steps(int x0, int y0, int x1, int y1, ImU32 color, ImVec2 direction) {
    if (!(direction.x == 0.0f && direction.y == 0.0f)) {
        // Joined to the last segment at about its direction: cos 45 degrees.
        const float turn = m_pen.dx * direction.x + m_pen.dy * direction.y;
        const float lengths = std::hypot(m_pen.dx, m_pen.dy) * std::hypot(direction.x, direction.y);
        m_pen.smoothJoint = m_pen.down && m_pen.x == x0 && m_pen.y == y0 && turn > 0.7071f * lengths;
        m_pen.dx = direction.x;
        m_pen.dy = direction.y;
    }
    if (x0 == x1 && y0 == y1) {
        step(x0, y0, color);
        return;
    }
    const int dx = std::abs(x1 - x0), dy = -std::abs(y1 - y0);
    const int sx = x0 < x1 ? 1 : -1, sy = y0 < y1 ? 1 : -1;
    int err = dx + dy;
    for (int x = x0, y = y0;;) {
        step(x, y, color);
        if (x == x1 && y == y1) break;
        const int e2 = 2 * err;
        if (e2 >= dy) {
            err += dy;
            x += sx;
        }
        if (e2 <= dx) {
            err += dx;
            y += sy;
        }
    }
}

bool DotGrid::clipSegment(ImVec2& a, ImVec2& b) const {
    // Liang-Barsky, in dots, against the grid and a dot around it.
    const float x0 = static_cast<float>(m_column0 * 2 - 1), x1 = static_cast<float>((m_column0 + m_columns) * 2 + 1);
    const float y0 = static_cast<float>(m_row0 * 4 - 1), y1 = static_cast<float>((m_row0 + m_rows) * 4 + 1);
    const float dx = b.x - a.x, dy = b.y - a.y;
    float t0 = 0.0f, t1 = 1.0f;
    const auto edge = [&](float p, float q) {
        if (p == 0.0f) return q >= 0.0f;
        const float r = q / p;
        if (p < 0.0f) {
            if (r > t1) return false;
            t0 = std::max(t0, r);
        } else {
            if (r < t0) return false;
            t1 = std::min(t1, r);
        }
        return true;
    };
    if (!edge(-dx, a.x - x0) || !edge(dx, x1 - a.x) || !edge(-dy, a.y - y0) || !edge(dy, y1 - a.y)) return false;
    const ImVec2 from{a.x + dx * t0, a.y + dy * t0}, to{a.x + dx * t1, a.y + dy * t1};
    a = from;
    b = to;
    return true;
}

void DotGrid::segment(ImVec2 a, ImVec2 b, ImU32 color) {
    if (!std::isfinite(a.x) || !std::isfinite(a.y) || !std::isfinite(b.x) || !std::isfinite(b.y)) {
        m_pen.down = false;
        return;
    }
    ImVec2 da{(a.x - m_origin.x) / dotWidth, (a.y - m_origin.y) / dotHeight};
    ImVec2 db{(b.x - m_origin.x) / dotWidth, (b.y - m_origin.y) / dotHeight};
    const ImVec2 start = da;
    if (!clipSegment(da, db)) {
        m_pen.down = false;
        return;
    }
    const int x0 = static_cast<int>(std::floor(da.x)), y0 = static_cast<int>(std::floor(da.y));
    const int x1 = static_cast<int>(std::floor(db.x)), y1 = static_cast<int>(std::floor(db.y));
    // Cut at its start: a line of its own from where it enters.
    if (da.x != start.x || da.y != start.y || !m_pen.down || m_pen.x != x0 || m_pen.y != y0) moveTo(x0, y0, color);
    steps(x0, y0, x1, y1, color, {db.x - da.x, db.y - da.y});
}

void DotGrid::line(ImVec2 a, ImVec2 b, ImU32 color) {
    m_pen.down = false;
    segment(a, b, color);
    m_pen.down = false;
}

void DotGrid::polyline(std::span<const ImVec2> points, bool closed, ImU32 color) {
    m_pen.down = false;
    if (points.size() == 1) segment(points[0], points[0], color);
    for (std::size_t i = 1; i < points.size(); ++i)
        segment(points[i - 1], points[i], color);
    if (closed && points.size() > 2) segment(points.back(), points.front(), color);
    m_pen.down = false;
}

void DotGrid::keepText(ImVec2 lo, ImVec2 hi) {
    if (empty() || !(hi.x >= lo.x) || !(hi.y >= lo.y)) return;
    const auto mark = [this](int column, int row) {
        column -= m_column0;
        row -= m_row0;
        if (column >= 0 && row >= 0 && column < m_columns && row < m_rows)
            m_cells[static_cast<std::size_t>(row) * static_cast<std::size_t>(m_columns) +
                    static_cast<std::size_t>(column)]
                .text = true;
    };
    const int c0 = std::max(m_column0, firstCellFrom(lo.x - m_origin.x, dotCellWidth));
    const int c1 = std::min(m_column0 + m_columns, firstCellFrom(hi.x - m_origin.x, dotCellWidth) + 1);
    const int r0 = std::max(m_row0, firstCellFrom(lo.y - m_origin.y, dotCellHeight));
    const int r1 = std::min(m_row0 + m_rows, firstCellFrom(hi.y - m_origin.y, dotCellHeight) + 1);
    for (int row = r0; row < r1; ++row)
        for (int column = c0; column < c1; ++column) {
            const float cx = m_origin.x + (static_cast<float>(column) + 0.5f) * dotCellWidth;
            const float cy = m_origin.y + (static_cast<float>(row) + 0.5f) * dotCellHeight;
            if (cx >= lo.x && cx <= hi.x && cy >= lo.y && cy <= hi.y) mark(column, row);
        }
    const float mx = (lo.x + hi.x) * 0.5f - m_origin.x, my = (lo.y + hi.y) * 0.5f - m_origin.y;
    if (std::fabs(mx) < 1.0e8f && std::fabs(my) < 1.0e8f)
        mark(static_cast<int>(std::floor(mx / dotCellWidth)), static_cast<int>(std::floor(my / dotCellHeight)));
}

void DotGrid::keepTextOf(const ImDrawList& dl, int from) {
    for (int i = from; i + 4 <= dl.VtxBuffer.Size; i += 4) {
        ImVec2 lo = dl.VtxBuffer[i].pos, hi = lo;
        for (int k = 1; k < 4; ++k) {
            const ImVec2 p = dl.VtxBuffer[i + k].pos;
            lo = {std::min(lo.x, p.x), std::min(lo.y, p.y)};
            hi = {std::max(hi.x, p.x), std::max(hi.y, p.y)};
        }
        keepText(lo, hi);
    }
}

void DotGrid::emit(ImDrawList* dl, ImFont* font, float size) {
    for (int row = 0; row < m_rows; ++row) {
        const Cell* cells = m_cells.data() + static_cast<std::size_t>(row) * static_cast<std::size_t>(m_columns);
        for (int column = 0; column < m_columns;) {
            if (cells[column].bits == 0 || cells[column].text) {
                ++column;
                continue;
            }
            // A run of cells with dots in one color: one text.
            const ImU32 color = cells[column].color;
            const int first = column;
            m_run.clear();
            while (column < m_columns && cells[column].bits != 0 && !cells[column].text &&
                   cells[column].color == color) {
                appendUtf8(m_run, brailleOf(cells[column].bits));
                ++column;
            }
            const ImVec2 at{m_origin.x + static_cast<float>(m_column0 + first) * dotCellWidth,
                            m_origin.y + static_cast<float>(m_row0 + row) * dotCellHeight};
            dl->AddText(font, size, at, color, m_run.data(), m_run.data() + m_run.size());
        }
    }
}

std::uint8_t DotGrid::bitsAt(int column, int row) const {
    column -= m_column0;
    row -= m_row0;
    if (column < 0 || row < 0 || column >= m_columns || row >= m_rows) return 0;
    return m_cells[static_cast<std::size_t>(row) * static_cast<std::size_t>(m_columns) +
                   static_cast<std::size_t>(column)]
        .bits;
}

ImU32 DotGrid::colorAt(int column, int row) const {
    column -= m_column0;
    row -= m_row0;
    if (column < 0 || row < 0 || column >= m_columns || row >= m_rows) return 0;
    const Cell& c =
        m_cells[static_cast<std::size_t>(row) * static_cast<std::size_t>(m_columns) + static_cast<std::size_t>(column)];
    return c.bits ? c.color : 0;
}

} // namespace imlui::draw
