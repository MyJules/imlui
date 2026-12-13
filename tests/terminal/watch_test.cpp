// What the UI tests' watch mode draws over an app in a terminal (imlui.testing.watch_overlay with cells), over the demo
// app's form: the target, the pointer, the caption row and the failure panel.
#include <gtest/gtest.h>

import std;
import imlui;
import imlui.features.tui.cells;
import imlui.testing.contrast;
import imlui.tests.terminal.dump;
import imlui.tests.terminal.host;

namespace terminal = imlui::terminal;

namespace {

using terminal::Cell;
using terminal::Grid;

class TerminalWatch : public testing::Test {
protected:
    /// The app with an overlay, `o`, that shows its caption row alone.
    terminal::App& start(int columns, int rows, std::string_view first = {}) {
        app.emplace(IMLUI_TERMINAL_APP_DIR, columns, rows);
        app->run(std::string{first} + R"(
            o = UiTestOverlay { cellWidth = 8, cellHeight = 16, testId = "app_test.lua::the form greets",
                                progress = "2/9", caption = 'click "Greet"', hint = "Esc: stop",
                                onContinue = function() continued = (continued or 0) + 1 end }
            table.insert(require("imlui").__overlays, o))");
        frames(10);
        return *app;
    }
    void run(std::string_view code) {
        app->run(code);
        frames(2);
    }
    void frames(int count) {
        for (int i = 0; i < count; ++i)
            app->frame(0.016f);
    }
    /// The target at a rect of cells.
    void target(int x, int y, int w, int h) {
        run(std::format("o.targetVisible = true o.targetX, o.targetY, o.targetWidth, o.targetHeight = {}, {}, {}, {}",
                        x * 8, y * 16, w * 8, h * 16));
    }
    [[nodiscard]] std::vector<std::string> lines() const {
        std::vector<std::string> out;
        for (const auto line : std::views::split(app->grid().text(), '\n'))
            out.emplace_back(std::string_view{line});
        out.resize(static_cast<std::size_t>(app->grid().rows())); // not what follows the last line break
        return out;
    }
    /// The cell `text` (ASCII) starts in.
    [[nodiscard]] std::pair<int, int> placeOf(std::string_view text) const {
        const Grid& g = app->grid();
        for (int y = 0; y < g.rows(); ++y)
            for (int x = 0; x + static_cast<int>(text.size()) <= g.columns(); ++x) {
                std::size_t i = 0;
                while (i < text.size() && g.at(x + static_cast<int>(i), y).ch == static_cast<char32_t>(text[i]))
                    ++i;
                if (i == text.size()) return {x, y};
            }
        ADD_FAILURE() << "no \"" << text << "\" in\n" << g.text();
        return {0, 0};
    }
    /// The cells that differ from `before`.
    [[nodiscard]] std::set<std::pair<int, int>> changedSince(const Grid& before) const {
        std::set<std::pair<int, int>> out;
        for (int y = 0; y < before.rows(); ++y)
            for (int x = 0; x < before.columns(); ++x)
                if (app->grid().at(x, y) != before.at(x, y)) out.emplace(x, y);
        return out;
    }

    std::optional<terminal::App> app;
};

std::set<std::pair<int, int>> cellsIn(int x, int y, int w, int h) {
    std::set<std::pair<int, int>> out;
    for (int row = y; row < y + h; ++row)
        for (int column = x; column < x + w; ++column)
            out.emplace(column, row);
    return out;
}

double contrastOf(const Cell& c) {
    const auto color = [](terminal::Rgb v) {
        const auto unit = [](std::uint8_t b) { return static_cast<float>(b) / 255.0f; };
        return imlui::Color{unit(v.r), unit(v.g), unit(v.b), 1.0f};
    };
    return static_cast<double>(imlui::testing::contrastRatio(color(c.fg), color(c.bg)));
}

TEST_F(TerminalWatch, TheTargetsCellsAreTintedAndItsTextStaysReadable) {
    for (const std::string_view theme : {"", "theme { dark = false }"}) {
        SCOPED_TRACE(theme);
        start(80, 24, theme);
        const Grid before = app->grid();
        const auto [x, y] = placeOf("Greet"); // one row, between others
        target(x - 2, y, 9, 1);
        EXPECT_EQ(changedSince(before), cellsIn(x - 2, y, 9, 1));
        target(2, 5, 36, 2); // a field and its label, quiet texts both
        EXPECT_EQ(changedSince(before), cellsIn(2, 5, 36, 2));
        for (const auto& [cx, cy] : cellsIn(2, 5, 36, 2)) {
            const Cell& c = app->grid().at(cx, cy);
            EXPECT_EQ(c.ch, before.at(cx, cy).ch);
            if (c.ch != U' ' && c.ch != U'▌') EXPECT_GE(contrastOf(c), 3.0) << cx << ',' << cy;
        }
    }
}

TEST_F(TerminalWatch, ATargetBetweenCellsTakesWholeOnesAndAtLeastOne) {
    start(80, 24);
    const Grid before = app->grid();
    run("o.targetVisible = true o.targetX, o.targetY, o.targetWidth, o.targetHeight = 17, 83, 1, 3");
    EXPECT_EQ(changedSince(before), cellsIn(2, 5, 1, 1));
    run("o.targetX, o.targetY, o.targetWidth, o.targetHeight = 21, 83, 24, 20"); // its edges inside cells
    EXPECT_EQ(changedSince(before), cellsIn(3, 5, 3, 1));
}

TEST_F(TerminalWatch, ThePointerIsOneCellAndShowsAPress) {
    for (const std::string_view theme : {"", "theme { dark = false }"}) {
        SCOPED_TRACE(theme);
        start(80, 24, theme);
        const Grid before = app->grid();
        run("o.pointerVisible, o.pointerX, o.pointerY = true, 10 * 8 + 4, 18 * 16 + 8"); // on the bare background
        const auto only = cellsIn(10, 18, 1, 1);
        EXPECT_EQ(changedSince(before), only);
        const Cell up = app->grid().at(10, 18);
        EXPECT_GE(contrastOf(up), 4.5);
        EXPECT_GE(contrastOf({.fg = up.bg, .bg = before.at(10, 18).bg}), 2.0); // it stands out

        run("o.pressed = true");
        EXPECT_EQ(changedSince(before), only);
        const Cell down = app->grid().at(10, 18);
        EXPECT_GE(contrastOf(down), 4.5);
        EXPECT_NE(down.ch, up.ch);
        EXPECT_NE(down.bg, up.bg);

        run("o.pressed = false"); // a click's press lasts a frame: it shows a moment longer
        EXPECT_EQ(app->grid().at(10, 18), down);
        frames(30);
        EXPECT_EQ(app->grid().at(10, 18), up);

        run("o.pressed = true");
        run("o.pressed = false o.pointerX = 20 * 8"); // and not where it wasn't pressed
        EXPECT_EQ(changedSince(before), cellsIn(20, 18, 1, 1));
        EXPECT_EQ(app->grid().at(20, 18), up);
    }
}

TEST_F(TerminalWatch, TheCaptionIsTheLastRow) {
    start(80, 24);
    EXPECT_EQ(lines()[23], " [2/9] app_test.lua::the form greets  click \"Greet\"                   Esc: stop");
    EXPECT_TRUE(lines()[22].contains("Ctrl+Q quit")); // the app's, the row above it
    run("o.status = 'passed'");
    EXPECT_EQ(lines()[23], " [2/9] app_test.lua::the form greets  passed                          Esc: stop");
    // Too much for the row: without the file, then cut, and the action keeps its half.
    run("o.status, o.testId = '', 'app_test.lua::a form with a long name for what it does'");
    EXPECT_EQ(lines()[23], " [2/9] a form with a long name for what it does  click \"Greet\"        Esc: stop");
    run("o.caption = 'type \"a text\\nof two lines, and more\" into \"name\"'");
    EXPECT_EQ(lines()[23], " [2/9] a form with a long name for ...  type \"a text of two lines...  Esc: stop");
}

TEST_F(TerminalWatch, TheCaptionAndThePanelStayInThePartOfTheAppThatIsShown) {
    start(120, 50);
    const Grid before = app->grid();
    run("o.shownWidth, o.shownHeight, o.failure = 80 * 8, 24 * 16, 'it failed'");
    EXPECT_TRUE(lines()[23].starts_with(" [2/9] app_test.lua::the form greets")) << lines()[23];
    EXPECT_LT(placeOf("Continue (Enter)").second, 23);
    for (const auto& [x, y] : changedSince(before)) {
        if (y != 49) EXPECT_TRUE(x < 80 && y < 24) << x << ',' << y;
    }
    EXPECT_EQ(lines()[49].find_first_not_of(' '), std::string::npos) << lines()[49]; // it was there
    run("o.shownWidth, o.shownHeight = 200 * 8, 100 * 16"); // a terminal larger than the app
    EXPECT_TRUE(lines()[49].starts_with(" [2/9] app_test.lua::the form greets")) << lines()[49];
}

TEST_F(TerminalWatch, ANarrowCaptionLeavesOutTheHotkeys) {
    start(40, 10);
    EXPECT_EQ(lines()[9], " [2/9] the form greets  click \"Greet\"");
    run("o.caption = 'click \"a button with a long text\"'");
    EXPECT_EQ(lines()[9], " [2/9] the form greets  click \"a but...");
}

TEST_F(TerminalWatch, TheFailurePanelSaysWhatFailedAndContinues) {
    start(80, 24);
    run(R"(o.status = "failed"
           o.failure = 'test:/app_test.lua:6: expected "Hello, Ada!", got "Hello, you!", which is a message too long for one row')");
    const auto [tx, ty] = placeOf("Test failed");
    EXPECT_EQ(ty, 1);
    const auto [bx, by] = placeOf("Continue (Enter)");
    const std::vector<std::string> shown = lines();
    EXPECT_TRUE(shown[2].contains("│ app_test.lua::the form greets ")) << shown[2];
    EXPECT_TRUE(shown[4].contains("│ test:/app_test.lua:6: expected \"Hello, Ada!\", got \"Hello, you!\", "))
        << shown[4];
    EXPECT_TRUE(shown[5].contains("│ which is a message too long for one row ")) << shown[5];
    EXPECT_TRUE(shown[static_cast<std::size_t>(by) + 1].contains("└──"));
    for (int x = tx - 3; app->grid().at(x, ty).ch != U'┐'; ++x) // the app doesn't show through
        EXPECT_EQ(app->grid().at(x, 3).bg, app->grid().at(tx, ty).bg);

    terminal::play(*app, std::format("click:{},{}", bx - 2, by)); // beside it
    EXPECT_NO_THROW(app->run("assert(continued == nil)"));
    terminal::play(*app, std::format("click:{},{}", bx, by));
    EXPECT_NO_THROW(app->run("assert(continued == 1)"));
}

TEST_F(TerminalWatch, ThePanelKeepsTheMouseFromTheAppUnderIt) {
    start(80, 24);
    const auto [x, y] = placeOf("ystem"); // a page's tab, under the panel
    run("o.failure = 'failed'");
    terminal::play(*app, std::format("click:{},{}", x, y));
    run("o.failure = ''");
    EXPECT_TRUE(app->grid().text().contains("Who are you?")); // still the first page
}

TEST_F(TerminalWatch, ContinueWorksWhileADialogIsOpen) {
    start(80, 24);
    const auto [x, y] = placeOf("Reset");
    terminal::play(*app, std::format("click:{},{} seconds:1", x, y));
    EXPECT_TRUE(app->grid().text().contains("Everything you typed goes away."));
    run("o.failure = 'failed'");
    const auto [bx, by] = placeOf("Continue (Enter)");
    terminal::play(*app, std::format("click:{},{}", bx, by));
    EXPECT_NO_THROW(app->run("assert(continued == 1)"));
}

TEST_F(TerminalWatch, ThePanelLeavesTheTargetVisible) {
    start(80, 24);
    target(2, 5, 36, 2);
    run("o.failure = 'failed'");
    EXPECT_GT(placeOf("Test failed").second, 6);
    target(2, 16, 9, 1);
    EXPECT_EQ(placeOf("Test failed").second, 1);
}

TEST_F(TerminalWatch, ALongFailureIsCutToFit) {
    start(40, 10);
    run("o.failure = string.rep('some words of a long message ', 20)");
    const std::vector<std::string> shown = lines();
    EXPECT_TRUE(shown[0].starts_with("┌─ Test failed ─")) << shown[0];
    EXPECT_TRUE(shown[6].contains("...")) << shown[6];
    EXPECT_TRUE(shown[7].contains("Continue (Enter)")) << shown[7];
    EXPECT_TRUE(shown[8].starts_with("└──")) << shown[8];
    EXPECT_TRUE(shown[9].starts_with(" [2/9] ")) << shown[9];
}

TEST_F(TerminalWatch, TinySizesStayUsable) {
    for (const auto& [columns, rows] : {std::pair{10, 3}, {16, 5}, {20, 4}, {3, 2}, {1, 1}, {200, 2}}) {
        SCOPED_TRACE(std::format("{} x {}", columns, rows));
        start(columns, rows);
        run(R"(o.targetVisible, o.pointerVisible = true, true
               o.targetX, o.targetY, o.targetWidth, o.targetHeight = -50, -50, 5000, 5000
               o.pointerX, o.pointerY = 1e12, -1e12
               o.failure = "something \u{4E16}\u{754C} failed\n\n\tin a deep place")");
        const std::vector<std::string> shown = lines();
        if (columns >= 10) EXPECT_TRUE(app->grid().text().contains("[2/9]"));
        if (columns >= 10 && rows >= 3)
            EXPECT_TRUE(shown[static_cast<std::size_t>(rows) - 2].contains("Contin") ||
                        shown[static_cast<std::size_t>(rows) - 3].contains("Contin"))
                << app->grid().text();
    }
}

} // namespace
