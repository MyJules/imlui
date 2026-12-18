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
