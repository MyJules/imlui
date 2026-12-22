// Lines in the terminal's cells, as braille dots (docs/terminal.md, "Charts and canvas lines"): a Canvas's strokes and
// the charts' terminal look, read back as text from the cells.
#include <gtest/gtest.h>

import std;
import imgui;
import imlui.color;
import imlui.draw.dots;
import imlui.features.tui.cells;
import imlui.tests.terminal.dump;
import imlui.tests.terminal.host;
import imlui.theme.scheme;
import imlui.theme.theme;

namespace terminal = imlui::terminal;

// C++ allocations, counted while `counting` is on: what a frame of a busy canvas allocates.
namespace {
std::atomic<bool> counting{false};
std::atomic<long long> allocations{0};
} // namespace

void* operator new(std::size_t size) {
    if (counting.load(std::memory_order_relaxed)) allocations.fetch_add(1, std::memory_order_relaxed);
    if (void* p = std::malloc(size == 0 ? 1 : size)) return p;
    throw std::bad_alloc{};
}
void operator delete(void* p) noexcept { std::free(p); }
void operator delete(void* p, std::size_t) noexcept { std::free(p); }

namespace {

using terminal::Cell;
using terminal::Grid;
using terminal::Rgb;

class TerminalLines : public testing::Test {
protected:
    TerminalLines() : app{IMLUI_TERMINAL_CHARTS_DIR, 40, 12} {}

    /// Shows `tree` (Lua: the root's children) and settles it; returns the rows from `first`, `count` of them.
    std::string show(std::string_view tree, int first = 0, int count = -1) {
        app.run(std::format("root = ApplicationWindow {{ padding = 0, scrollable = false, {} }}", tree));
        for (int i = 0; i < 6; ++i)
            app.frame(1.0f / 60.0f);
        return rows(first, count);
    }
    /// The rows from `first`, `count` of them (-1: the rest), trailing spaces dropped.
    [[nodiscard]] std::string rows(int first = 0, int count = -1) const {
        std::string out;
        int row = 0;
        for (const auto line : std::views::split(app.grid().text(), '\n')) {
            if (row >= first && (count < 0 || row < first + count)) out += std::string{std::string_view{line}} + "\n";
            ++row;
        }
        while (out.ends_with("\n\n"))
            out.pop_back();
        return out;
    }
    [[nodiscard]] const Cell& at(int x, int y) const { return app.grid().at(x, y); }

    static Rgb rgb(imlui::Color c) {
        const auto byte = [](float v) {
            return static_cast<std::uint8_t>(std::lround(std::clamp(v, 0.0f, 1.0f) * 255.0f));
        };
        return {byte(c.r), byte(c.g), byte(c.b)};
    }
    static Rgb role(imlui::Color imlui::Scheme::* r) { return rgb(imlui::theme().scheme.*r); }

    terminal::App app;
};

// ---------------------------------------------------------------- Canvas

// Dots of 4 x 4 dp: a line through the middle of its end pixels, the dots of those pixels and of those between.
TEST_F(TerminalLines, ACanvasLineIsDots) {
    EXPECT_EQ(show(R"(Canvas { height = 48, onPaint = function(self, p)
                          p:line(0, 4, 63, 4)     -- dot row 1, the first 16 dots
                          p:line(72, 0, 72, 47)   -- dot column 18
                          p:line(80, 0, 111, 31)  -- a diagonal, a dot a row
                      end })"),
              "⠒⠒⠒⠒⠒⠒⠒⠒ ⡇⠑⢄\n"
              "         ⡇  ⠑⢄\n"
              "         ⡇\n");
}

TEST_F(TerminalLines, ACanvasCircleAndCurves) {
    EXPECT_EQ(show(R"(Canvas { height = 64, onPaint = function(self, p)
                          p:circle(32, 32, 28, "primary", 0, true)
                          p:arc(96, 32, 28, 180, 360)
                          p:quadBezier(160, 60, 200, 0, 240, 60)
                      end })"),
              " ⢀⠤⠒⠒⠤⡀  ⡠⠒⠒⠒⠒⢄\n"
              "⢠⠃    ⠘⡄⢸      ⢣        ⣀⣀\n"
              "⠘⡄    ⢠⠃       ⠈     ⡠⠒⠉  ⠉⠒⢄\n"
              " ⠈⠒⠤⠤⠒⠁             ⡰⠁       ⠣⡀\n");
}

// A stroke is cut at the canvas's edges: a cell whose middle is outside it shows none of its dots.
TEST_F(TerminalLines, ACanvasStrokeIsClippedToIt) {
    EXPECT_EQ(show(R"(Row { Canvas { width = 28, height = 16, onPaint = function(self, p)
                          p:line(-40, 0, 200, 0)
                          p:line(0, 12, 200, 12)
                      end } })"),
              "⣉⣉⣉\n");
}

// The painter's transforms move, scale and turn the dots too; a stroke is one dot wide whatever its thickness.
TEST_F(TerminalLines, ACanvasStrokeFollowsTheTransform) {
    EXPECT_EQ(show(R"(Canvas { height = 48, onPaint = function(self, p)
                          p:save(); p:translate(8, 16); p:line(0, 0, 31, 0, "primary", 6); p:restore()
                          p:save(); p:scale(2); p:line(40, 0, 55, 0); p:restore()
                          p:save(); p:rotate(90, 160, 0); p:line(160, 0, 191, 0); p:restore()
                      end })"),
              "          ⠉⠉⠉⠉      ⡇\n"
              " ⠉⠉⠉⠉               ⡇\n");
}

// What is scrolled out of a ScrollView isn't drawn; what shows is the right part.
TEST_F(TerminalLines, ACanvasPartlyScrolledOutShowsItsVisiblePart) {
    const std::string tree = R"(ScrollView { id = "sv", height = 32, Canvas { height = 64, onPaint = function(self, p)
                                    for row = 0, 3 do p:line(0, row * 16 + row * 4, 31, row * 16 + row * 4) end
                                end } })";
    EXPECT_EQ(show(tree, 0, 2), "⠉⠉⠉⠉\n⠒⠒⠒⠒\n");
    app.run("sv:scrollTo(0, 16)");
    for (int i = 0; i < 4; ++i)
        app.frame(1.0f / 60.0f);
    EXPECT_EQ(rows(0, 2), "⠒⠒⠒⠒\n⠤⠤⠤⠤\n");
}

// Fills are cell backgrounds, the dots over them in the stroke's color; the last stroke's color is the cell's.
TEST_F(TerminalLines, ACanvasFillsAndStrokesShareCells) {
    EXPECT_EQ(show(R"(Canvas { height = 16, onPaint = function(self, p)
                          p:rect(0, 0, 32, 16, "surfaceContainerHighest")
                          p:line(0, 0, 63, 0, "primary")
                          p:line(32, 12, 47, 12, "error")
                      end })"),
              "⠉⠉⠉⠉⣉⣉⠉⠉\n");
    EXPECT_EQ(at(0, 0).bg, role(&imlui::Scheme::surfaceContainerHighest));
    EXPECT_EQ(at(0, 0).fg, role(&imlui::Scheme::primary));
    EXPECT_EQ(at(4, 0).fg, role(&imlui::Scheme::error));
    EXPECT_EQ(at(6, 0).fg, role(&imlui::Scheme::primary));
}

// Two lines crossing: the cell they share in the color of the one drawn last, both lines' dots kept.
TEST_F(TerminalLines, TwoCrossingLinesColorTheirCells) {
    EXPECT_EQ(show(R"(Canvas { height = 32, onPaint = function(self, p)
                          p:line(0, 4, 31, 4, "primary")
                          p:line(12, 0, 12, 31, "error")
                      end })"),
              "⠒⢺⠒⠒\n"
              " ⢸\n");
    EXPECT_EQ(at(0, 0).fg, role(&imlui::Scheme::primary));
    EXPECT_EQ(at(1, 0).fg, role(&imlui::Scheme::error));
    EXPECT_EQ(at(2, 0).fg, role(&imlui::Scheme::primary));
}

// Text drawn on the canvas keeps its cells, whenever it is drawn.
TEST_F(TerminalLines, ACanvasTextWinsOverItsDots) {
    EXPECT_EQ(show(R"(Canvas { height = 16, onPaint = function(self, p)
                          p:text(8, 0, "ab")
                          p:line(0, 8, 63, 8)
                      end })"),
              "⠤ab⠤⠤⠤⠤⠤\n");
}

// ---------------------------------------------------------------- Plot

// The y axis at the left: the minimum on the base line, a label every second row up from it, a `┤` at each; the
// line's points on dots, from the left edge to the right one, a labelled value on its row's top dots (2 here).
TEST_F(TerminalLines, ARampIsALineOfDots) {
    EXPECT_EQ(show(R"(Plot { values = { 0, 1, 2, 3, 4 }, width = 80, height = 80 })"), "4┤      ⡠⠊\n"
                                                                                       " │    ⢀⠎\n"
                                                                                       "2┤  ⢀⠔⠁\n"
                                                                                       " │⡠⠒⠁\n"
                                                                                       "0└────────\n");
}

TEST_F(TerminalLines, ATitledSine) {
    EXPECT_EQ(show(R"(Plot { title = "Sine", width = 160, height = 112,
                           values = (function() local t = {} for i = 0, 40 do t[#t + 1] = math.sin(i / 40 * 2 * math.pi) end return t end)() })"),
              "Sine\n"
              "  │\n"
              " 1┤ ⢀⠤⠊⠉⠑⢄\n"
              "  │⢀⠇     ⠱⡀\n"
              " 0┤⠁       ⠘⢄     ⢠⠊\n"
              "  │         ⠈⠢⣀⣀⣀⠤⠊\n"
              "-1└─────────────────\n");
}

// A fixed range: a line at its maximum is the plot's top row of dots, at its minimum (the base line's value) the bottom
// row, just above the base line.
TEST_F(TerminalLines, FlatLinesAtTheMinimumAndTheMaximum) {
    EXPECT_EQ(show(R"(Row { Plot { min = 0, max = 1, values = { 0, 0, 0 }, width = 80, height = 48 },
                           Plot { min = 0, max = 1, values = { 1, 1, 1 }, width = 80, height = 48 } })"),
              "1┤          1┤⠉⠉⠉⠉⠉⠉⠉⠉\n"
              " │⣀⣀⣀⣀⣀⣀⣀⣀   │\n"
              "0└────────  0└────────\n");
}

// A lone value is a dot in the middle; no value, the axis alone.
TEST_F(TerminalLines, ASinglePointAndAnEmptySeries) {
    EXPECT_EQ(show(R"(Row { Plot { values = { 5 }, width = 80, height = 48 },
                           Plot { values = { }, width = 80, height = 48 } })"),
              "6┤          1┤\n"
              " │   ⢀       │\n"
              "5└────────  0└────────\n");
}

// A value that isn't finite is a gap in the line; the range is the finite values'.
TEST_F(TerminalLines, GapsInTheLine) {
    EXPECT_EQ(
        show(R"(Plot { values = { 1, 2, math.huge, 4, 3, -math.huge, 1 }, width = 160, height = 80, fill = false })"),
        "4┤         ⠑⠤⡀\n"
        " │           ⠈\n"
        "2┤⢀⡠⠒⠁\n"
        " │⠁                ⠈\n"
        "0└──────────────────\n");
}

// A Lua `0/0` (NaN) is a gap too, as an infinity is: not a dip to 0.
TEST_F(TerminalLines, NaNFromLuaIsAGap) {
    const std::string nan = show(R"(Plot { values = { 1, 2, 0/0, 4 }, width = 160, height = 80, fill = false })");
    EXPECT_EQ(nan, show(R"(Plot { values = { 1, 2, math.huge, 4 }, width = 160, height = 80, fill = false })"));
    EXPECT_NE(nan, show(R"(Plot { values = { 1, 2, 0, 4 }, width = 160, height = 80, fill = false })"));
    EXPECT_EQ(nan, "4┤                 ⠈\n"
                   " │\n"
                   "2┤ ⣀⡠⠤⠒⠊⠁\n"
                   " │⠉\n"
                   "0└──────────────────\n");
}

// The area under the line: the cells entirely under it, tinted; the others as they were.
TEST_F(TerminalLines, TheAreaIsTheCellsUnderTheLine) {
    show(R"(Plot { min = 0, max = 4, values = { 4, 0 }, width = 80, height = 80 })");
    const Rgb surface = role(&imlui::Scheme::surface);
    EXPECT_EQ(at(2, 0).bg, surface); // the line's cell
    EXPECT_NE(at(2, 1).bg, surface); // under it
    EXPECT_NE(at(2, 3).bg, surface);
    EXPECT_EQ(at(9, 3).bg, surface); // the line's last cell, at the bottom
    show(R"(Plot { min = 0, max = 4, fill = false, values = { 4, 0 }, width = 80, height = 80 })");
    EXPECT_EQ(at(2, 3).bg, surface);
}

// Bars: whole columns, their tops in eighths of a cell.
TEST_F(TerminalLines, BarsInEighths) {
    EXPECT_EQ(
        show(
            R"(Plot { kind = "bars", min = 0, max = 8, values = { 1, 2, 3, 4, 5, 6, 7, 8 }, width = 80, height = 32 })"),
        "8┤▁▂▃▄▅▆▇█\n"
        "0└────────\n");
}

// A bar that hangs from the base line ends in a cell of its color, with the eighths it leaves in the background's.
TEST_F(TerminalLines, NegativeBarsHangFromTheBaseLine) {
    EXPECT_EQ(show(R"(Plot { kind = "bars", min = -4, max = 4, values = { -4, -2, 2, 4 }, width = 80, height = 48 })"),
              " 4┤    ▄ █\n"
              "  │█ ▄\n"
              "-4└───────\n");
    const Rgb primary = role(&imlui::Scheme::primary);
    EXPECT_EQ(at(5, 1).bg, primary);
    EXPECT_EQ(at(5, 1).fg, role(&imlui::Scheme::surface));
}

// The hover readout: the value nearest to the middle of the cell column under the mouse, above its point.
TEST_F(TerminalLines, TheHoverReadoutSnapsToACellColumn) {
    show(R"(Plot { values = { 0, 1, 2, 3, 4 }, width = 80, height = 80 })");
    terminal::play(app, "move:6,2"); // the plot's fifth column: the third value, 2
    EXPECT_EQ(rows(), "4┤      ⡠⠊\n"
                      " │    2⠎\n"
                      "2┤  ⢀⠔⠁\n"
                      " │⡠⠒⠁\n"
                      "0└────────\n");
    terminal::play(app, "move:7,2"); // the sixth: the fourth value, 3
    EXPECT_EQ(rows(), "4┤     3⡠⠊\n"
                      " │    ⢀⠎\n"
                      "2┤  ⢀⠔⠁\n"
                      " │⡠⠒⠁\n"
                      "0└────────\n");
}

// Bars: the hovered one in the hover color, its value above it.
TEST_F(TerminalLines, AHoveredBar) {
    show(R"(Plot { kind = "bars", min = 0, max = 4, values = { 1, 2, 3, 4 }, width = 80, height = 80 })");
    terminal::play(app, "move:5,3");
    EXPECT_EQ(rows(), "4┤       █\n"
                      " │   2 █ █\n"
                      "2┤   █ █ █\n"
                      " │ █ █ █ █\n"
                      "0└────────\n");
    const Rgb primary = role(&imlui::Scheme::primary);
    EXPECT_NE(at(5, 2).fg, primary); // the hovered bar
    EXPECT_EQ(at(7, 2).fg, primary);
}

// More points than dot columns: each column's lowest and highest point, a line as long as the plot.
TEST_F(TerminalLines, ManyPointsAreDrawnByColumn) {
    EXPECT_EQ(show(R"(Plot { width = 80, height = 48, fill = false,
                           values = (function() local t = {} for i = 1, 5000 do t[i] = i % 2 end return t end)() })"),
              "1┤⣿⣿⣿⣿⣿⣿⣿⣿\n"
              " │⣿⣿⣿⣿⣿⣿⣿⣿\n"
              "0└────────\n");
}

// A Plot keeps its range, its line's points and its bars from frame to frame: a change of its values, its width or its
// range draws what a Plot shown with them from the start draws, never the frame before's.
TEST_F(TerminalLines, APlotFollowsItsValuesWidthAndRange) {
    struct Step {
        std::string_view values;
        int width = 80;
        int min = 0, max = 0; // max > min: a fixed range; else the automatic one
    };
    constexpr std::string_view thirds = "(function() local t = {} for i = 1, 3000 do t[i] = i % 3 end return t end)()";
    constexpr std::string_view fifths = "(function() local t = {} for i = 1, 3000 do t[i] = i % 5 end return t end)()";
    // The steps of a Plot with the automatic range, then of one with a fixed range (its props bound to a state).
    const std::vector<Step> automatic{
        {"{ 0, 1, 2, 3, 4 }", 80, 0, 0}, {"{ 4, 3, 2, 1, 0 }", 80, 0, 0}, {"{ 4, 3, 2, 1, 0 }", 160, 0, 0},
        {thirds, 160, 0, 0},             {fifths, 160, 0, 0},
    };
    const std::vector<Step> fixed{
        {"{ 4, 3, 2, 1, 0 }", 160, 0, 8}, {"{ 4, 3, 2, 1, 0 }", 160, 0, 4}, {thirds, 160, 0, 4},
        {fifths, 160, 0, 4},              {fifths, 80, 0, 4},               {fifths, 80, -4, 4},
    };
    for (const std::string_view kind : {"lines", "bars"})
        for (const std::vector<Step>* steps : {&automatic, &fixed}) {
            const bool ranged = steps == &fixed;
            const auto range = [&](const Step& s) {
                return ranged ? std::format(", min = {}, max = {}", s.min, s.max) : std::string{};
            };
            std::vector<std::string> fresh;
            for (const Step& s : *steps)
                fresh.push_back(show(std::format(R"(Plot {{ kind = "{}", fill = false, height = 80, width = {},
                                                            values = {}{} }})",
                                                 kind, s.width, s.values, range(s))));
            const Step& first = steps->front();
            app.run(std::format("s = state {{ values = {}, width = {}, min = {}, max = {} }}", first.values, first.width,
                                first.min, first.max));
            show(std::format(R"(Plot {{ kind = "{}", fill = false, height = 80, width = function() return s.width end,
                                         values = function() return s.values end{} }})",
                             kind, ranged ? ", min = function() return s.min end, max = function() return s.max end" : ""));
            for (std::size_t i = 0; i < steps->size(); ++i) {
                const Step& s = (*steps)[i];
                app.run(std::format("s.values = {}; s.width = {}; s.min = {}; s.max = {}", s.values, s.width, s.min,
                                    s.max));
                for (int f = 0; f < 4; ++f)
                    app.frame(1.0f / 60.0f);
                EXPECT_EQ(rows(), fresh[i])
                    << kind << (ranged ? ", fixed range" : ", automatic range") << ", step " << i;
            }
        }
}

// The labels of a chart's text: their rows (from the top) and texts, from the base line's (`└`) and each `┤`'s.
struct AxisLabels {
    std::vector<int> rows;
    std::vector<std::string> texts;
};
AxisLabels labelsOf(const std::string& shown) {
    AxisLabels out;
    int row = 0;
    for (const auto part : std::views::split(shown, '\n')) {
        const std::string_view line{part};
        for (const std::string_view mark : {"┤", "└"})
            if (const std::size_t at = line.find(mark); at != std::string_view::npos) {
                std::string_view label = line.substr(0, at);
                while (label.starts_with(' '))
                    label.remove_prefix(1);
                if (mark == "┤" || !label.empty()) {
                    out.rows.push_back(row);
                    out.texts.emplace_back(label);
                }
            }
        ++row;
    }
    return out;
}

// Evenly spaced labels, always: a stride of whole rows from the base line up, each the value at its row. An automatic
// range is widened so they come out round; a fixed one is kept.
TEST_F(TerminalLines, TheLabelsAreEvenlySpaced) {
    struct Case {
        std::string_view plot;
        std::vector<std::string> labels; // from the top
    };
    const Case cases[] = {
        // 0..8 over 8 rows: every second row.
        {R"(kind = "bars", values = { 8, 3 }, height = 144)", {"8", "6", "4", "2", "0"}},
        // Over 7 rows: the range widened to 8.75, a label every second row.
        {R"(kind = "bars", values = { 8, 3 }, height = 128)", {"7.5", "5", "2.5", "0"}},
        {R"(values = { 0, 1 }, height = 80)", {"1", "0.5", "0"}},
        // -2..4 over 8 rows: -2.5..4.17, every third row (the least range of round labels).
        {R"(values = { -2, 4 }, height = 144)", {"2.5", "0", "-2.5"}},
        {R"(values = { 0, 1000 }, height = 144)", {"1000", "750", "500", "250", "0"}},
        // A fixed range kept as given: 0..1 over 7 rows has no round step, so its ends alone (the rows divided by 7).
        {R"(min = 0, max = 1, values = { 0.5 }, height = 128)", {"1", "0"}},
        // 0..10 over 6 rows: a step of 5, every third row.
        {R"(min = 0, max = 10, values = { 3 }, height = 112)", {"10", "5", "0"}},
        // A 2-row chart: its two ends.
        {R"(values = { 0, 1 }, height = 48)", {"1", "0"}},
        // Across 0 in 2 rows: no round step spans it from the base line to the top in one stride, so a label a row.
        {R"(values = { -1, 1 }, height = 48)", {"1", "0", "-1"}},
    };
    for (const Case& c : cases) {
        const std::string shown = show(std::format("Plot {{ width = 160, {} }}", c.plot));
        const AxisLabels labels = labelsOf(shown);
        EXPECT_EQ(labels.texts, c.labels) << c.plot << "\n" << shown;
        ASSERT_GE(labels.rows.size(), 2u) << shown;
        const int stride = labels.rows[1] - labels.rows[0];
        EXPECT_GE(stride, 1);
        for (std::size_t i = 1; i < labels.rows.size(); ++i)
            EXPECT_EQ(labels.rows[i] - labels.rows[i - 1], stride) << c.plot << "\n" << shown;
    }
}

// The value at a labelled row is where it is drawn: a flat line at a label's value is that row's top dots, and a bar
// that reaches it fills the row and not the one above.
TEST_F(TerminalLines, ALabelledValueIsDrawnOnItsRow) {
    EXPECT_EQ(show(R"(Row { Plot { min = 0, max = 8, values = { 4, 4, 4, 4 }, width = 80, height = 144, fill = false },
                            Plot { kind = "bars", min = 0, max = 8, values = { 6, 4 }, width = 80, height = 144 } })"),
              "8┤          8┤\n"
              " │           │\n"
              "6┤          6┤ ██\n"
              " │           │ ██\n"
              "4┤⠉⠉⠉⠉⠉⠉⠉⠉  4┤ ██  ██\n"
              " │           │ ██  ██\n"
              "2┤          2┤ ██  ██\n"
              " │           │ ██  ██\n"
              "0└────────  0└────────\n");
    // Auto range, 7 rows: 2.5 is the row of its label too.
    const std::string shown = show(R"(Plot { values = { 0, 2.5, 2.5, 8 }, width = 160, height = 128, fill = false })");
    const AxisLabels labels = labelsOf(shown);
    ASSERT_EQ(labels.texts, (std::vector<std::string>{"7.5", "5", "2.5", "0"})) << shown;
    const std::string row = rows(labels.rows[2], 1);
    EXPECT_NE(row.find("⠉⠉"), std::string::npos) << shown; // the flat part at 2.5, the row's top dots
}

// The terminal skin in a window (not in cells): its chart look draws its base skin's chart (Material's, whose lines the
// cells leave out), and a Canvas its strokes as in a window: no dots.
TEST_F(TerminalLines, OutsideTheCellsNoDots) {
    app.setCharacters(false);
    const std::string shown = show(R"(Plot { title = "Out", values = { 0, 1, 2, 3, 4 }, width = 160, height = 96 },
                                     Canvas { height = 32, onPaint = function(self, p) p:line(0, 4, 63, 4) end })");
    EXPECT_TRUE(shown.starts_with("Out")) << shown;
    for (int y = 0; y < app.grid().rows(); ++y)
        for (int x = 0; x < app.grid().columns(); ++x)
            ASSERT_FALSE(at(x, y).ch >= U'\u2800' && at(x, y).ch <= U'\u28FF') << shown;
}

// Another skin in a terminal (Material here) draws its charts with the terminal's look, which draws in cells.
TEST_F(TerminalLines, AnotherSkinsChartInCellsIsTheTerminals) {
    app.run(R"(theme { design = "material" })");
    EXPECT_EQ(show(R"(Plot { values = { 0, 1, 2, 3, 4 }, width = 80, height = 80 })"), "4┤      ⡠⠊\n"
                                                                                       " │    ⢀⠎\n"
                                                                                       "2┤  ⢀⠔⠁\n"
                                                                                       " │⡠⠒⠁\n"
                                                                                       "0└────────\n");
    EXPECT_EQ(at(2, 3).fg, role(&imlui::Scheme::primary));
    EXPECT_NE(at(2, 3).fg, (Rgb{0x7A, 0xA2, 0xF7})); // Material's primary, not the terminal's
}

// A busy animated canvas allocates nothing more for more strokes: its dots keep their memory from frame to frame.
TEST_F(TerminalLines, ABusyCanvasAllocatesNothingPerStroke) {
    app.run("strokes = 100");
    show(R"(Canvas { id = "c", height = 160, animated = true, onPaint = function(self, p)
                 local t = p.time
                 for i = 1, strokes do
                     local x, y = (i * 37) % 320, (i * 53) % 160
                     p:line(x, y, x + 12 * math.cos(t + i), y + 12 * math.sin(t + i), i % 2 == 0 and "primary" or "error")
                     if i % 4 == 0 then p:circle(x, y, 6, "success", 0, true) end
                 end
             end })");
    // Frames of a canvas of `strokes` strokes each, after two to warm up: the C++ allocations of 30 of them. The frames
    // themselves allocate a little, the same however many strokes the canvas draws.
    const auto frameAllocations = [&](int strokes) {
        app.run(std::format("strokes = {}", strokes));
        app.frame(1.0f / 60.0f);
        app.frame(1.0f / 60.0f);
        allocations = 0;
        counting = true;
        for (int i = 0; i < 30; ++i)
            app.frame(1.0f / 60.0f);
        counting = false;
        return allocations.load();
    };
    const long long none = frameAllocations(0), many = frameAllocations(3000), again = frameAllocations(0);
    // 90 000 strokes: an allocation for each would be 90 000 more; what the frames allocate besides varies a little.
    EXPECT_LT(many, std::max(none, again) + 256) << "30 frames without strokes allocated " << none << " and " << again
                                                 << " times, with 3000 strokes each " << many;
}

// The dots themselves, exactly: a warm grid takes a picture of thousands of lines and curves without an allocation.
TEST(Dots, AWarmGridAllocatesNothing) {
    imlui::draw::DotGrid g;
    std::vector<ImVec2> curve;
    for (int i = 0; i < 64; ++i)
        curve.push_back({100.0f + 60.0f * std::cos(static_cast<float>(i) * 0.1f),
                         80.0f + 60.0f * std::sin(static_cast<float>(i) * 0.1f)});
    const auto picture = [&] {
        g.begin({0.0f, 0.0f}, {0.0f, 0.0f}, {320.0f, 160.0f});
        for (int i = 0; i < 3000; ++i) {
            const auto x = static_cast<float>((i * 37) % 320), y = static_cast<float>((i * 53) % 160);
            g.line({x, y}, {x + 12.0f, y - 7.0f}, 0xFF0000FFu);
        }
        for (int i = 0; i < 50; ++i)
            g.polyline(curve, i % 2 == 0, 0xFFFF0000u);
        g.keepText({8.0f, 8.0f}, {40.0f, 24.0f});
    };
    picture();
    allocations = 0;
    counting = true;
    picture();
    counting = false;
    EXPECT_EQ(allocations.load(), 0);
}

} // namespace
