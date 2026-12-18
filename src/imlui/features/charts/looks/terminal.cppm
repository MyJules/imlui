// The terminal's chart look (imlui_feature_look(charts terminal)): linked into a program that has both the charts and
// the terminal skin, or a skin built on it (BASE terminal). In a terminal's cells (ChartOptions::cells) a chart is
// characters, drawn through imlui.skin.terminal.tui as the skin's controls are:
//
//   Title
//    10┤    ⢀⠔⠢⡀
//     5┤  ⡠⠊   ⠈⠢⡀⣀⠔
//     0┤⠔⠁
//      └──────────────
//
// - the y axis a line of box-drawing characters at the left of the data, `┤` where a label is (the grid lines' labels,
//   chartLabel(): every one, or every second, ... from the minimum to the maximum, so that each has a row of its own),
//   its minimum's row above a `└───` base line;
// - a line in braille dots (imlui.draw.dots: 2 x 4 a cell), one dot wide, through each point's dot; with more points
//   than dot columns, through each column's lowest and highest point, as a window's; gaps for non-finite values, a
//   lone point a dot;
// - the area under the line (`fill`) the cells entirely under it, a tint of the series' color at `charts.areaOpacity`;
// - bars whole columns of `█`, their ends in eighths of a cell (`▁▂▃▄▅▆▇`): a bar that hangs from its base line (a
// negative
//   one, or the top part of a cell a bar ends in from above) is the cell in its color with the lower eighths that it
//   leaves in the chart's background color. The base line (0, or the end of a fixed range) is on a cell's edge;
// - the hover readout snaps to the cell column under the mouse (two dots): that column of the plot tinted, the value
//   above the point in a block of surfaceContainerHighest; for bars the hovered bar in the hover color.
//
// Outside the cells (the terminal skin in a window) it draws its base skin's chart (material's), its tokens' defaults
// too, so a design built on it doesn't change there.
export module imlui.features.charts.looks.terminal;

import std;

import imgui;
import imlui.color;
import imlui.controls;
import imlui.draw.dots;
import imlui.features.charts.draw;
import imlui.features.charts.look;
import imlui.features.charts.neutral;
import imlui.features.linked;
import imlui.features.looks;
import imlui.skin.terminal.tui;
import imlui.theme.scheme;
import imlui.theme.theme;
import imlui.theme.typography;
import imlui.widgets.common;
import imlui.widgets.surface;

export namespace imlui::charts {

/// Charts in character cells (see above).
class TerminalChartLook : public ChartLook {
public:
    void chart(const char* id, const std::vector<float>& values, const ChartOptions& o) const override;
    /// In cells: whole columns (40 natural) and rows (10 unless set); else the base skin's.
    [[nodiscard]] ImVec2 chartSize(const ChartOptions& o) const override;
    [[nodiscard]] Outset drawOutset() const override;
    /// The base skin's (so the tokens of a design are the same in a window and in the cells).
    [[nodiscard]] ChartTokens tokenDefaults(const Theme& t) const override;
    [[nodiscard]] bool drawsCells() const override;

private:
    /// What it draws in a window with: the look of the skin it builds on (cellSkin's base), else the neutral one.
    [[nodiscard]] const ChartLook& windowLook() const;
};

} // namespace imlui::charts

export namespace imlui::charts::looks::terminal {

[[nodiscard]] std::unique_ptr<FeatureLook> make();

/// The look in a program's generated list of looks (linkedLooks()).
inline constexpr LinkedLook linkedLook{.feature = "charts", .skin = "terminal", .make = &make};

} // namespace imlui::charts::looks::terminal

module :private;

namespace imlui::charts {

namespace {

/// What every chart draws with, reused from chart to chart (the UI runs on one thread): no allocation once warm.
struct Scratch {
    draw::DotGrid dots;
    std::vector<std::pair<int, int>> points; ///< a run's points, in dots from the plot's corner
    std::vector<int> barAt;                  ///< bars: the bar each column shows (-1: none)
    std::vector<bool> labelled;              ///< rows that have a label
};
Scratch scratch;

/// The rows and columns of a chart in cells.
struct Layout {
    ImVec2 p;             ///< its top-left cell
    int titleRows = 0;    ///< 1 with a title
    int labelColumns = 0; ///< the y labels' width
    int columns = 0;      ///< the data's columns (C)
    int rows = 0;         ///< the data's rows (R)
    bool baseLine = false;
    [[nodiscard]] float axisX() const { return p.x + tui::cols(labelColumns); }
    [[nodiscard]] float plotX() const { return axisX() + tui::cellW; }
    [[nodiscard]] float plotY() const { return p.y + static_cast<float>(titleRows) * tui::cellH; }
    [[nodiscard]] int dotsWide() const { return columns * 2; }
    [[nodiscard]] int dotsHigh() const { return rows * 4; }
};

/// `v` of `axis` as a fraction of its range, 0 to 1.
float fraction(const ChartAxis& axis, float v) {
    return std::clamp((v - axis.min) / (axis.max - axis.min), 0.0f, 1.0f);
}

/// The dot row (from the plot's top) of the fraction `t`: the top dot for 1, the bottom one for 0.
int dotRow(const Layout& l, float t) {
    return static_cast<int>(std::lround(static_cast<float>(l.dotsHigh() - 1) * (1.0f - t)));
}

/// The text of the hover readout, as a window's.
std::string readoutText(float v) {
    char buf[48];
    std::snprintf(buf, sizeof buf, "%.3g", static_cast<double>(v));
    return buf;
}

/// The readout `text` above the cell (`column`, `row`) of the plot (below it in the top row), inside the chart.
void drawReadout(ImDrawList* dl, const Layout& l, float chartRight, int column, int row, std::string_view text) {
    const Scheme& s = widgets::scheme();
    const float w = tui::textWidth(text);
    const int at = row > 0 ? row - 1 : std::min(row + 1, l.rows - 1);
    const float cellX = l.plotX() + tui::cols(column);
    const float x = std::max(l.p.x, std::min(cellX - tui::cols(tui::count(w) / 2), chartRight - w));
    const float y = l.plotY() + static_cast<float>(at) * tui::cellH;
    tui::fill(dl, {x, y}, {x + w, y + tui::cellH}, s.surfaceContainerHighest);
    tui::put(dl, x, y, s.onSurface, text);
}

/// The index of the finite value nearest to `at` (fractional, in values), the earlier on a tie; -1 when none is.
int nearestFinite(const std::vector<float>& values, float at) {
    const int n = static_cast<int>(values.size());
    if (n == 0) return -1;
    const int below = static_cast<int>(std::clamp(std::floor(at), 0.0f, static_cast<float>(n - 1)));
    const auto finite = [&](int i) { return std::isfinite(values[static_cast<std::size_t>(i)]); };
    for (int lo = below, hi = below + 1; lo >= 0 || hi < n; --lo, ++hi) {
        const bool loOk = lo >= 0 && finite(lo), hiOk = hi < n && finite(hi);
        if (loOk && (!hiOk || std::fabs(static_cast<float>(lo) - at) <= std::fabs(static_cast<float>(hi) - at)))
            return lo;
        if (hiOk) return hi;
    }
    return -1;
}

/// The row of grid line `i` of `axis`.
int gridRow(const Layout& l, const ChartAxis& axis, int i) {
    return dotRow(l, static_cast<float>(i) / static_cast<float>(axis.divisions)) / 4;
}

/// Which grid lines have a label: every `k`-th from the minimum, `k` the smallest divisor of the divisions that gives
/// each a row of its own (so the maximum has one too; in a single row, the minimum's alone).
int labelStride(const Layout& l, const ChartAxis& axis) {
    int stride = 1;
    for (; stride < axis.divisions; ++stride) {
        if (axis.divisions % stride != 0) continue;
        bool apart = true;
        for (int i = stride; i <= axis.divisions && apart; i += stride)
            apart = gridRow(l, axis, i) != gridRow(l, axis, i - stride);
        if (apart) break;
    }
    return stride;
}

/// The axis: its line, the labels of every `stride`-th grid line (labelStride()), a `┤` at each, and the base line.
void drawAxis(ImDrawList* dl, const Layout& l, const ChartAxis& axis, const std::vector<std::string>& labels,
              int stride) {
    const Scheme& s = widgets::scheme();
    std::vector<bool>& labelled = scratch.labelled;
    const auto rowOf = [&](int i) { return gridRow(l, axis, i); };
    labelled.assign(static_cast<std::size_t>(l.rows), false);
    for (int i = 0; i <= axis.divisions; i += stride) {
        const int row = rowOf(i);
        if (labelled[static_cast<std::size_t>(row)]) continue;
        labelled[static_cast<std::size_t>(row)] = true;
        if (l.labelColumns == 0) continue;
        const std::string& label = labels[static_cast<std::size_t>(i)];
        tui::put(dl, l.axisX() - tui::textWidth(label), l.plotY() + static_cast<float>(row) * tui::cellH,
                 s.onSurfaceVariant, label);
    }
    for (int row = 0; row < l.rows; ++row)
        tui::put(dl, l.axisX(), l.plotY() + static_cast<float>(row) * tui::cellH, s.outline,
                 labelled[static_cast<std::size_t>(row)] ? "┤" : "│");
    if (l.baseLine)
        tui::put(dl, l.axisX(), l.plotY() + static_cast<float>(l.rows) * tui::cellH, s.outline,
                 "└" + tui::repeat("─", l.columns));
}

/// The line chart's dots, the tint under it and the hover column (before the dots: a background).
void drawLines(ImDrawList* dl, const Layout& l, const ChartAxis& axis, const std::vector<float>& values,
               const ChartOptions& o, Color c, float areaOpacity, int hoverIdx) {
    const int n = static_cast<int>(values.size());
    const float span = static_cast<float>(l.dotsWide() - 1);
    const auto dotX = [&](int i) {
        return n == 1 ? (l.dotsWide() - 1) / 2
                      : static_cast<int>(std::lround(span * static_cast<float>(i) / static_cast<float>(n - 1)));
    };
    const auto value = [&](int i) { return values[static_cast<std::size_t>(i)]; };
    const auto finite = [&](int i) { return std::isfinite(value(i)); };
    const auto dotY = [&](int i) { return dotRow(l, fraction(axis, value(i))); };

    draw::DotGrid& dots = scratch.dots;
    const ImVec2 origin = ImGui::GetMainViewport()->Pos;
    const ImVec2 a{l.plotX(), l.plotY()};
    const ImVec2 b{a.x + tui::cols(l.columns), a.y + static_cast<float>(l.rows) * tui::cellH};
    dots.begin(origin, {std::max(a.x, dl->GetClipRectMin().x), std::max(a.y, dl->GetClipRectMin().y)},
               {std::min(b.x, dl->GetClipRectMax().x), std::min(b.y, dl->GetClipRectMax().y)});
    const auto [x0, y0] = dots.dotAt({a.x + draw::dotWidth * 0.5f, a.y + draw::dotHeight * 0.5f});
    const ImU32 color = c.u32();
    // A run of finite points at a time: more points than dot columns, each column's lowest and highest.
    const bool decimate = n > l.dotsWide();
    std::vector<std::pair<int, int>>& pts = scratch.points;
    for (int i = 0; i < n;) {
        if (!finite(i)) {
            ++i;
            continue;
        }
        int end = i;
        while (end + 1 < n && finite(end + 1))
            ++end;
        pts.clear();
        if (!decimate) {
            for (int k = i; k <= end; ++k)
                pts.emplace_back(dotX(k), dotY(k));
        } else {
            int column = -1, lowAt = 0, highAt = 0;
            const auto flush = [&] {
                if (column < 0) return;
                const int first = std::min(lowAt, highAt), second = std::max(lowAt, highAt);
                pts.emplace_back(column, dotY(first));
                if (second != first) pts.emplace_back(column, dotY(second));
            };
            for (int k = i; k <= end; ++k) {
                const int at = dotX(k);
                if (at != column) {
                    flush();
                    column = at;
                    lowAt = highAt = k;
                } else if (value(k) < value(lowAt)) {
                    lowAt = k;
                } else if (value(k) > value(highAt)) {
                    highAt = k;
                }
            }
            flush();
        }
        dots.moveTo(x0 + pts.front().first, y0 + pts.front().second, color);
        for (std::size_t k = 1; k < pts.size(); ++k)
            dots.lineTo(x0 + pts[k].first, y0 + pts[k].second, color);
        i = end + 1;
    }

    const int column0 = static_cast<int>(std::lround((a.x - origin.x) / tui::cellW));
    const int row0 = static_cast<int>(std::lround((a.y - origin.y) / tui::cellH));
    // The cells entirely under the line: below the lowest cell with a dot of it, in each column.
    if (o.fill && areaOpacity > 0.0f)
        for (int column = 0; column < l.columns; ++column) {
            int lowest = -1;
            for (int row = l.rows - 1; row >= 0 && lowest < 0; --row)
                if (dots.bitsAt(column0 + column, row0 + row) != 0) lowest = row;
            if (lowest < 0 || lowest + 1 >= l.rows) continue;
            const float x = a.x + tui::cols(column);
            tui::fill(dl, {x, a.y + static_cast<float>(lowest + 1) * tui::cellH}, {x + tui::cellW, b.y},
                      c.withAlpha(c.a * areaOpacity));
        }
    if (hoverIdx >= 0) {
        const float x = a.x + tui::cols(dotX(hoverIdx) / 2);
        tui::fill(dl, {x, a.y}, {x + tui::cellW, b.y}, widgets::scheme().onSurface.withAlpha(0.12f));
    }
    dots.emit(dl, font(tui::plain), fontPixels(tui::plain));
}

/// A bar's columns: [first, first + width).
struct BarColumns {
    int first = 0, width = 1;
};

BarColumns barColumns(const Layout& l, int n, int i) {
    const float slot = static_cast<float>(l.columns) / static_cast<float>(n);
    if (slot < 1.0f) return {std::min(l.columns - 1, static_cast<int>((static_cast<float>(i) + 0.5f) * slot)), 1};
    const int width = std::max(1, static_cast<int>(std::lround(slot * 0.6f)));
    const int first =
        static_cast<int>(std::lround(static_cast<float>(i) * slot + (slot - static_cast<float>(width)) * 0.5f));
    return {std::clamp(first, 0, l.columns - width), width};
}

/// The bars, in whole columns and eighths of a cell (see the module comment).
void drawBars(ImDrawList* dl, const Layout& l, const ChartAxis& axis, const std::vector<float>& values, Color c,
              Color hover, int hoverIdx) {
    const int n = static_cast<int>(values.size());
    const int eighths = l.rows * 8;
    // The base line on a cell's edge: 0, or the range's nearer end.
    const int base = static_cast<int>(std::lround(fraction(axis, 0.0f) * static_cast<float>(l.rows))) * 8;
    // More bars than columns: each column shows the one of its bars that reaches farthest from the base line.
    std::vector<int>& barAt = scratch.barAt;
    barAt.assign(static_cast<std::size_t>(l.columns), -1);
    const auto height = [&](int i) {
        return static_cast<int>(
            std::lround(fraction(axis, values[static_cast<std::size_t>(i)]) * static_cast<float>(eighths)));
    };
    for (int i = 0; i < n; ++i) {
        if (!std::isfinite(values[static_cast<std::size_t>(i)])) continue;
        const BarColumns bc = barColumns(l, n, i);
        for (int k = bc.first; k < bc.first + bc.width; ++k) {
            int& at = barAt[static_cast<std::size_t>(k)];
            if (at < 0 || std::abs(height(i) - base) > std::abs(height(at) - base)) at = i;
        }
    }
    const Color background = widgets::surfaceColor();
    for (int column = 0; column < l.columns; ++column) {
        const int i = barAt[static_cast<std::size_t>(column)];
        if (i < 0) continue;
        const int top = height(i), lo = std::min(base, top), hi = std::max(base, top);
        const Color ink = i == hoverIdx ? hover : c;
        const float x = l.plotX() + tui::cols(column);
        for (int row = 0; row < l.rows; ++row) { // from the bottom
            const int from = std::max(lo, row * 8), to = std::min(hi, row * 8 + 8);
            if (to <= from) continue;
            const float y = l.plotY() + static_cast<float>(l.rows - 1 - row) * tui::cellH;
            if (to - from == 8) {
                tui::put(dl, x, y, ink, "█");
            } else if (from == row * 8 || to < row * 8 + 8) { // stands on the cell's bottom
                tui::put(dl, x, y, ink, std::string{"▁▂▃▄▅▆▇"}.substr(static_cast<std::size_t>(to - from - 1) * 3, 3));
            } else { // hangs from its top: the cell in the bar's color, the eighths below it in the background's
                tui::fill(dl, {x, y}, {x + tui::cellW, y + tui::cellH}, ink);
                tui::put(dl, x, y, background,
                         std::string{"▁▂▃▄▅▆▇"}.substr(static_cast<std::size_t>(from - row * 8 - 1) * 3, 3));
            }
        }
    }
}

} // namespace

const ChartLook& TerminalChartLook::windowLook() const {
    const std::optional<std::string> base = skinBase(cellSkin);
    const ChartLook& look = base ? chartLookOf(*base) : neutralChartLook();
    return &look == this ? neutralChartLook() : look;
}

ImVec2 TerminalChartLook::chartSize(const ChartOptions& o) const {
    if (!o.cells) return windowLook().chartSize(o);
    return {tui::itemWidth(o.width, tui::cols(40)), o.height > 0.0f ? tui::rows(o.height) : 10.0f * tui::cellH};
}

Outset TerminalChartLook::drawOutset() const { return windowLook().drawOutset(); }

ChartTokens TerminalChartLook::tokenDefaults(const Theme& t) const { return windowLook().tokenDefaults(t); }

bool TerminalChartLook::drawsCells() const { return true; }

void TerminalChartLook::chart(const char* id, const std::vector<float>& values, const ChartOptions& o) const {
    if (!o.cells) {
        windowLook().chart(id, values, o);
        return;
    }
    const ImVec2 size = chartSize(o);
    const ImVec2 cursor = ImGui::GetCursorScreenPos();
    ImGui::InvisibleButton(id, size);
    const bool hovered = ImGui::IsItemHovered();
    ImDrawList* dl = ImGui::GetWindowDrawList();
    if (!draw::rectVisible(dl, cursor, {cursor.x + size.x, cursor.y + size.y})) return;
    const Scheme& s = widgets::scheme();
    const Color c = o.color.value_or(s.primary);

    Layout l;
    l.p = tui::snap(cursor);
    const int width = tui::count(size.x), height = static_cast<int>(std::lround(size.y / tui::cellH));
    if (!o.title.empty()) {
        tui::putFit(dl, l.p.x, l.p.y, size.x, s.onSurface, o.title, tui::bold);
        l.titleRows = 1;
    }
    l.rows = height - l.titleRows - 1;
    l.baseLine = l.rows >= 1;
    if (!l.baseLine) l.rows = height - l.titleRows;
    if (l.rows < 1) return;

    const ChartAxis axis = chartAxis(values, o);
    std::vector<std::string> labels;
    labels.reserve(static_cast<std::size_t>(axis.divisions) + 1);
    const int stride = labelStride(l, axis);
    for (int i = 0; i <= axis.divisions; ++i) {
        labels.push_back(chartLabel(axis, i));
        if (i % stride == 0) l.labelColumns = std::max(l.labelColumns, tui::count(tui::textWidth(labels.back())));
    }
    if (l.labelColumns + 1 > width / 2) l.labelColumns = 0; // no room for them
    l.columns = width - l.labelColumns - 1;
    if (l.columns < 1) return;
    drawAxis(dl, l, axis, labels, stride);

    // The hovered value: the finite one nearest to the middle of the cell column under the mouse.
    const int n = static_cast<int>(values.size());
    int hoverIdx = -1;
    if (hovered && n > 0) {
        const int column = std::clamp(static_cast<int>(std::floor((ImGui::GetMousePos().x - l.plotX()) / tui::cellW)),
                                      0, l.columns - 1);
        if (o.bars) {
            const float at =
                (static_cast<float>(column) + 0.5f) / static_cast<float>(l.columns) * static_cast<float>(n) - 0.5f;
            hoverIdx = nearestFinite(values, at);
            for (int i = 0; i < n; ++i) { // the bar drawn in that column, if one is
                const BarColumns bc = barColumns(l, n, i);
                if (std::isfinite(values[static_cast<std::size_t>(i)]) && column >= bc.first &&
                    column < bc.first + bc.width)
                    hoverIdx = i;
            }
        } else {
            const float at = n == 1 ? 0.0f
                                    : (static_cast<float>(column) * 2.0f + 0.5f) /
                                          static_cast<float>(l.dotsWide() - 1) * static_cast<float>(n - 1);
            hoverIdx = nearestFinite(values, at);
        }
    }

    if (o.bars)
        drawBars(dl, l, axis, values, c, mix(c, s.onSurface, 0.15f), hoverIdx);
    else if (n > 0)
        drawLines(dl, l, axis, values, o, c, tokens().areaOpacity, hoverIdx);
    if (hoverIdx < 0) return;
    const float v = values[static_cast<std::size_t>(hoverIdx)];
    const int row = dotRow(l, fraction(axis, v)) / 4;
    int column = 0;
    if (o.bars) {
        const BarColumns bc = barColumns(l, n, hoverIdx);
        column = bc.first + (bc.width - 1) / 2;
    } else {
        column = n == 1 ? (l.dotsWide() - 1) / 2 / 2
                        : static_cast<int>(std::lround(static_cast<float>(l.dotsWide() - 1) *
                                                       static_cast<float>(hoverIdx) / static_cast<float>(n - 1))) /
                              2;
    }
    drawReadout(dl, l, l.p.x + size.x, column, row, readoutText(v));
}

} // namespace imlui::charts

namespace imlui::charts::looks::terminal {

std::unique_ptr<FeatureLook> make() { return std::make_unique<TerminalChartLook>(); }

} // namespace imlui::charts::looks::terminal
