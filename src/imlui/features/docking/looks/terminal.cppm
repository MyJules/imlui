// The terminal's dock look (imlui_feature_look(docking terminal)): linked into a program that has both the docking and
// the terminal skin, or a skin built on it (BASE terminal). Areas on the app's background, each with a row of its tabs,
// and a line between two areas that joins the others where they meet ("├", "┴", "┼"). Areas are whole cells (chrome()'s
// `cell`). The selected tab is a block, in the area that has the keyboard focus the accent one a focused window's
// title bar is. A line being dragged is in the accent color too. A floating group has a border around it, drawn with its
// lines so that they join it where they meet ("┬", "├").
export module imlui.features.docking.looks.terminal;

import std;

import imgui;
import imlui.color;
import imlui.features.docking.look;
import imlui.features.linked;
import imlui.skin.terminal.tui;
import imlui.theme.scheme;
import imlui.theme.typography;
import imlui.widgets.common;

export namespace imlui::docking {

/// Dock areas in character cells (see above).
class TerminalDockLook : public DockLook {
public:
    [[nodiscard]] DockChrome chrome() const override;
    void tab(ImDrawList* dl, const DockTab& tab) const override;
    void floatingFrame(ImDrawList* dl, ImVec2 a, ImVec2 b, float radius) const override;
    void gaps(ImDrawList* dl, std::span<const DockGap> gaps, std::optional<ImRect> frame) const override;
};

} // namespace imlui::docking

export namespace imlui::docking::looks::terminal {

[[nodiscard]] std::unique_ptr<FeatureLook> make();

/// The look in a program's generated list of looks (linkedLooks()).
inline constexpr LinkedLook linkedLook{.feature = "docking", .skin = "terminal", .make = &make};

} // namespace imlui::docking::looks::terminal

module :private;

namespace imlui::docking {

namespace {

/// Two columns between areas side by side (the line and a space), one row between stacked ones.
constexpr float gapSize = 2.0f * tui::cellW;
static_assert(gapSize == tui::cellH);

/// Where a line leaves a cell.
enum Arm : unsigned char { Up = 1, Down = 2, Left = 4, Right = 8 };

std::string_view lineFor(unsigned char arms) {
    constexpr std::array<std::string_view, 16> characters{" ", "│", "│", "│", "─", "┘", "┐", "┤",
                                                          "─", "└", "┌", "├", "─", "┴", "┬", "┼"};
    return characters[arms & 15U];
}

/// The cells around a floating group's areas that its border lies in: one cell outside them.
ImRect dockBorderCells(const ImRect& frame) {
    const ImVec2 from = tui::snap(frame.Min), to = tui::snap(frame.Max);
    return {{from.x - tui::cellW, from.y - tui::cellH}, {to.x + tui::cellW, to.y + tui::cellH}};
}

/// The cells the lines of one dock tree lie in, and a floating group's border, which they join.
class Lines {
public:
    Lines(std::span<const DockGap> gaps, std::optional<ImRect> border) {
        bool first = true;
        ImVec2 max{};
        const auto take = [&](ImVec2 a, ImVec2 b) {
            m_at = first ? a : ImVec2{std::min(m_at.x, a.x), std::min(m_at.y, a.y)};
            max = first ? b : ImVec2{std::max(max.x, b.x), std::max(max.y, b.y)};
            first = false;
        };
        if (border) take(border->Min, border->Max);
        for (const DockGap& gap : gaps)
            take(tui::snap(gap.min), tui::snap(gap.max));
        if (first) return;
        m_columns = tui::count(max.x - m_at.x);
        m_rows = static_cast<int>(std::lround((max.y - m_at.y) / tui::cellH));
        m_cells.resize(static_cast<std::size_t>(m_columns) * static_cast<std::size_t>(m_rows));
        if (border) layBorder(*border);
        for (const DockGap& gap : gaps)
            lay(gap);
        for (const DockGap& gap : gaps)
            join(gap);
    }

    void draw(ImDrawList* dl) const {
        const Scheme& s = widgets::scheme();
        std::string run;
        for (int row = 0; row < m_rows; ++row)
            for (int column = 0; column < m_columns;) {
                const Cell first = cell(column, row);
                const int start = column;
                run.clear();
                for (; column < m_columns && cell(column, row).arms != 0 && cell(column, row).accent == first.accent;
                     ++column)
                    run += lineFor(cell(column, row).arms);
                if (column == start) ++column;
                tui::put(dl, m_at.x + tui::cols(start), m_at.y + static_cast<float>(row) * tui::cellH,
                         first.accent ? s.primary : s.outline, run);
            }
    }

private:
    struct Cell {
        unsigned char arms = 0;
        bool accent = false;
    };
    struct Range {
        int column = 0, row = 0, endColumn = 0, endRow = 0;
    };

    [[nodiscard]] Range cells(const DockGap& gap) const {
        const ImVec2 a = tui::snap(gap.min), b = tui::snap(gap.max);
        const auto rowOf = [&](float y) { return static_cast<int>(std::lround((y - m_at.y) / tui::cellH)); };
        return {tui::count(a.x - m_at.x), rowOf(a.y), tui::count(b.x - m_at.x), rowOf(b.y)};
    }
    [[nodiscard]] const Cell& cell(int column, int row) const {
        return m_cells[static_cast<std::size_t>(row) * static_cast<std::size_t>(m_columns) +
                       static_cast<std::size_t>(column)];
    }
    Cell* at(int column, int row) {
        const bool inside = column >= 0 && row >= 0 && column < m_columns && row < m_rows;
        return inside ? const_cast<Cell*>(&std::as_const(*this).cell(column, row)) : nullptr;
    }
    void add(int column, int row, int arms, bool accent) {
        Cell* c = at(column, row);
        if (!c) return;
        c->arms = static_cast<unsigned char>(c->arms | arms);
        c->accent = c->accent || accent;
    }
    /// Adds `arms` to a cell that has a line already.
    bool joinTo(int column, int row, int arms) {
        Cell* c = at(column, row);
        if (!c || c->arms == 0) return false;
        c->arms = static_cast<unsigned char>(c->arms | arms);
        return true;
    }

    /// A box around the cells of `r`, as tui::border() draws one (none under 2 x 2 cells).
    void layBorder(const ImRect& r) {
        const int left = tui::count(r.Min.x - m_at.x), right = tui::count(r.Max.x - m_at.x) - 1;
        const int top = static_cast<int>(std::lround((r.Min.y - m_at.y) / tui::cellH));
        const int bottom = static_cast<int>(std::lround((r.Max.y - m_at.y) / tui::cellH)) - 1;
        if (right - left < 1 || bottom - top < 1) return;
        for (int column = left; column <= right; ++column) {
            const int arms = (column > left ? Left : 0) | (column < right ? Right : 0);
            add(column, top, arms | (column == left || column == right ? Down : 0), false);
            add(column, bottom, arms | (column == left || column == right ? Up : 0), false);
        }
        for (int row = top + 1; row < bottom; ++row) {
            add(left, row, Up | Down, false);
            add(right, row, Up | Down, false);
        }
    }

    void lay(const DockGap& gap) {
        const Range r = cells(gap);
        const bool accent = gap.hovered || gap.dragged;
        if (gap.sideBySide)
            for (int row = r.row; row < r.endRow; ++row)
                add(r.column, row, Up | Down, accent);
        else
            for (int column = r.column; column < r.endColumn; ++column)
                add(column, r.row, Left | Right, accent);
    }

    /// Where the gap's ends meet the lines beside them.
    void join(const DockGap& gap) {
        const Range r = cells(gap);
        if (gap.sideBySide) {
            joinTo(r.column, r.row - 1, Down);
            joinTo(r.column, r.endRow, Up);
            return;
        }
        // On the left, a floating group's border is the cell before it; the line of a gap beside it is across that
        // gap's empty column.
        if (!joinTo(r.column - 1, r.row, Right) && joinTo(r.column - 2, r.row, Right))
            add(r.column - 1, r.row, Left | Right, gap.hovered || gap.dragged);
        joinTo(r.endColumn, r.row, Left);
    }

    ImVec2 m_at;
    int m_columns = 0, m_rows = 0;
    std::vector<Cell> m_cells;
};

} // namespace

DockChrome TerminalDockLook::chrome() const {
    const Scheme& s = widgets::scheme();
    return {.pane = s.surface,
            .paneRounding = 0.0f,
            .background = s.surface,
            .dockSpace = s.surface,
            .divider = s.surfaceContainerHigh, // the tabs' row
            .dividerSize = tui::cellH,
            .indicator = tui::none,
            .handle = tui::none, // gaps() draws the line in the accent color
            .handleActive = tui::none,
            .gap = gapSize,
            .cell = {tui::cellW, tui::cellH}};
}

void TerminalDockLook::tab(ImDrawList* dl, const DockTab& tab) const {
    const Scheme& s = widgets::scheme();
    tui::Ink rest{tui::none, s.onSurfaceVariant, s.onSurfaceVariant, s.onSurfaceVariant};
    if (tab.selected && tab.areaFocused)
        rest = {s.primaryContainer, s.onPrimaryContainer, s.onPrimaryContainer, s.onPrimaryContainer};
    else if (tab.selected)
        rest = {s.surfaceContainerHighest, s.onSurface, s.onSurface, s.onSurfaceVariant};
    const tui::Ink ink = tui::inkIn({.hovered = tab.hovered && !tab.selected, .focused = tab.focused}, rest);
    const ImVec2 a = tui::snap(tab.min);
    const float right = tui::snap(tab.max).x;
    tui::fill(dl, a, {right, a.y + tui::cellH}, ink.bg);
    const float label = tui::snap({tab.labelMin, a.y}).x;
    tui::putFit(dl, label, a.y, tui::cols(tui::count(tab.labelMax - label)), ink.fg, tab.label,
                tab.selected ? tui::bold : tui::plain);
    if (tab.closeButton)
        tui::put(dl, right - 2.0f * tui::cellW, a.y, tab.closeHovered && !tab.focused ? s.error : ink.quiet, "×");
}

// The border's cells around the areas, whose panes are drawn; gaps() draws the border in them with the lines.
void TerminalDockLook::floatingFrame(ImDrawList* dl, ImVec2 a, ImVec2 b, float) const {
    const Scheme& s = widgets::scheme();
    const ImVec2 from = tui::snap(a), to = tui::snap(b);
    const ImRect cells = dockBorderCells({a, b});
    const ImVec2 min = cells.Min, max = cells.Max;
    tui::fill(dl, min, {max.x, from.y}, s.surface);
    tui::fill(dl, {min.x, to.y}, max, s.surface);
    tui::fill(dl, {min.x, from.y}, {from.x, to.y}, s.surface);
    tui::fill(dl, {to.x, from.y}, {max.x, to.y}, s.surface);
}

void TerminalDockLook::gaps(ImDrawList* dl, std::span<const DockGap> gaps, std::optional<ImRect> frame) const {
    Lines{gaps, frame ? std::optional<ImRect>{dockBorderCells(*frame)} : std::nullopt}.draw(dl);
}

} // namespace imlui::docking

namespace imlui::docking::looks::terminal {

std::unique_ptr<FeatureLook> make() { return std::make_unique<TerminalDockLook>(); }

} // namespace imlui::docking::looks::terminal
