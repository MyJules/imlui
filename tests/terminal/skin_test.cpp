// The terminal skin, through the demo app: its pages in 80 x 24, the keyboard focus, typing, a dialog, a filtered list.
#include <gtest/gtest.h>

import std;
import imlui.features.terminal.cells;
import imlui.tests.terminal.dump;
import imlui.tests.terminal.host;

namespace terminal = imlui::terminal;

namespace {

using terminal::Cell;
using terminal::Grid;

class TerminalDemo : public testing::Test {
protected:
    TerminalDemo() : app{IMLUI_TERMINAL_APP_DIR, 80, 24} {
        for (int i = 0; i < 10; ++i)
            app.frame(0.016f);
    }
    [[nodiscard]] std::vector<std::string> lines() const {
        std::vector<std::string> out;
        for (const auto line : std::views::split(app.grid().text(), '\n'))
            out.emplace_back(std::string_view{line});
        return out;
    }
    /// The row that has `text`, the first one.
    [[nodiscard]] int rowOf(std::string_view text) const {
        const std::vector<std::string> all = lines();
        const auto found = std::ranges::find_if(all, [&](const std::string& l) { return l.contains(text); });
        return found == all.end() ? -1 : static_cast<int>(found - all.begin());
    }
    /// The first cell of `text` (ASCII).
    [[nodiscard]] Cell cellOf(std::string_view text) const {
        const Grid& g = app.grid();
        for (int y = 0; y < g.rows(); ++y)
            for (int x = 0; x + static_cast<int>(text.size()) <= g.columns(); ++x) {
                int i = 0;
                while (i < static_cast<int>(text.size()) &&
                       g.at(x + i, y).ch == static_cast<char32_t>(text[static_cast<std::size_t>(i)]))
                    ++i;
                if (i == static_cast<int>(text.size())) return g.at(x, y);
            }
        ADD_FAILURE() << "no \"" << text << "\" in\n" << g.text();
        return {};
    }

    terminal::App app;
};

TEST_F(TerminalDemo, FitsEightyByTwentyFour) {
    EXPECT_EQ(rowOf("imlui in a terminal"), 1);
    EXPECT_EQ(rowOf("Ctrl+Q quit"), 22); // a blank row under it, as beside the window's other edges
    EXPECT_EQ(rowOf("Greet"), 16);
    for (const std::string_view page : {"F3", "F4"}) {
        terminal::play(app, page);
        EXPECT_EQ(rowOf("Ctrl+Q quit"), 22) << page;
    }
}

TEST_F(TerminalDemo, GrowsWithTheTerminal) {
    terminal::play(app, "F3");
    EXPECT_EQ(rowOf("Fortran"), -1);
    app.resize(100, 40);
    for (int i = 0; i < 5; ++i)
        app.frame(0.016f);
    EXPECT_EQ(rowOf("Ctrl+Q quit"), 38);
    EXPECT_NE(rowOf("Fortran"), -1);
}

TEST_F(TerminalDemo, KeyboardFocusIsABlockOfTheAccent) {
    const Cell plain = cellOf("Greet");
    terminal::play(app, "Tab*8");
    const Cell focused = cellOf("Greet");
    EXPECT_NE(focused.bg, plain.bg);
    EXPECT_EQ(focused.bg, (terminal::Rgb{0x7A, 0xA2, 0xF7}));
}

TEST_F(TerminalDemo, AFocusedListHasABarAtItsSides) {
    terminal::play(app, "F3 Tab*4"); // the tabs, the field
    const auto bars = [&] {
        const Grid& g = app.grid();
        int count = 0;
        for (int y = 0; y < g.rows(); ++y)
            count += g.at(1, y).ch == U'▌' && g.at(78, y).ch == U'▐' ? 1 : 0;
        return count;
    };
    EXPECT_EQ(bars(), 0);
    terminal::play(app, "Tab");
    EXPECT_EQ(bars(), 13); // its height
    terminal::play(app, "Enter"); // into it: the focus is an item's
    EXPECT_EQ(bars(), 0);
}

TEST_F(TerminalDemo, TypesGreetsAndAsksBeforeItResets) {
    terminal::play(app, "click:5,6 type:Ada");
    EXPECT_NE(rowOf("Hello, Ada!"), -1);
    terminal::play(app, "click:15,16");
    EXPECT_NE(rowOf("Reset the form?"), -1);
    terminal::play(app, "Escape");
    EXPECT_EQ(rowOf("Reset the form?"), -1);
    EXPECT_NE(rowOf("Hello, Ada!"), -1);
}

TEST_F(TerminalDemo, TheSearchFiltersAndItsArrowsSelect) {
    terminal::play(app, "F3 click:5,6 type:script Down Enter");
    EXPECT_NE(rowOf("2 of 41"), -1);
    EXPECT_EQ(rowOf("JavaScript"), 8);
    EXPECT_NE(rowOf("▌JavaScript"), -1);
    EXPECT_NE(rowOf("JavaScript it is."), -1);
}

} // namespace
