// The terminal's picture: a grid of character cells.
export module imlui.features.terminal.cells;

import std;

export namespace imlui::terminal {

/// A cell, in ImGui pixels (dp at scale 1).
inline constexpr float cellWidth = 8.0f;
inline constexpr float cellHeight = 16.0f;

struct Rgb {
    std::uint8_t r = 0, g = 0, b = 0;
    bool operator==(const Rgb&) const = default;
};

struct Cell {
    char32_t ch = U' '; ///< 0: the right half of the wide character to its left
    Rgb fg{255, 255, 255};
    Rgb bg{};
    bool bold = false;
    bool operator==(const Cell&) const = default;
};

class Grid {
public:
    Grid() = default;
    Grid(int columns, int rows) : m_columns{std::max(0, columns)}, m_rows{std::max(0, rows)} {
        m_cells.resize(static_cast<std::size_t>(m_columns) * static_cast<std::size_t>(m_rows));
    }
    [[nodiscard]] int columns() const { return m_columns; }
    [[nodiscard]] int rows() const { return m_rows; }
    [[nodiscard]] bool contains(int x, int y) const { return x >= 0 && y >= 0 && x < m_columns && y < m_rows; }
    /// The cell at column `x`, row `y`, which must be inside.
    [[nodiscard]] Cell& at(int x, int y) { return m_cells[index(x, y)]; }
    [[nodiscard]] const Cell& at(int x, int y) const { return m_cells[index(x, y)]; }

    /// Where the terminal's own cursor shows (the text caret), if anywhere.
    std::optional<std::pair<int, int>> cursor;

    /// The characters alone, a line per row, trailing spaces dropped (tests, `--dump`).
    [[nodiscard]] std::string text() const;

private:
    [[nodiscard]] std::size_t index(int x, int y) const {
        return static_cast<std::size_t>(y) * static_cast<std::size_t>(m_columns) + static_cast<std::size_t>(x);
    }
    int m_columns = 0, m_rows = 0;
    std::vector<Cell> m_cells;
};

/// `c` in UTF-8, appended to `out`.
void appendUtf8(std::string& out, char32_t c);

} // namespace imlui::terminal

module :private;

namespace imlui::terminal {

void appendUtf8(std::string& out, char32_t c) {
    const auto byte = [&](char32_t v) { out += static_cast<char>(static_cast<unsigned char>(v)); };
    if (c < 0x80) return byte(c);
    if (c < 0x800) return byte(0xC0 | (c >> 6)), byte(0x80 | (c & 0x3F));
    if (c < 0x10000) return byte(0xE0 | (c >> 12)), byte(0x80 | ((c >> 6) & 0x3F)), byte(0x80 | (c & 0x3F));
    byte(0xF0 | (c >> 18)), byte(0x80 | ((c >> 12) & 0x3F)), byte(0x80 | ((c >> 6) & 0x3F)), byte(0x80 | (c & 0x3F));
}

std::string Grid::text() const {
    std::string out;
    for (int y = 0; y < m_rows; ++y) {
        std::string line;
        for (int x = 0; x < m_columns; ++x)
            if (at(x, y).ch != 0) appendUtf8(line, at(x, y).ch);
        line.erase(line.find_last_not_of(' ') + 1);
        out += line + "\n";
    }
    return out;
}

} // namespace imlui::terminal
