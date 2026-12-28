// The terminal skin, through the demo app: its pages in 80 x 24, the keyboard focus, typing, a dialog, a filtered list.
#include <gtest/gtest.h>

import std;
import imgui;
import imlui.color;
import imlui.features.tui.cells;
import imlui.features.tui.window;
import imlui.runtime.layout_cache;
import imlui.tests.terminal.dump;
import imlui.tests.terminal.host;
import imlui.theme.scheme;
import imlui.theme.skin_tokens;
import imlui.theme.theme;
import imlui.theme.theme_for;

namespace terminal = imlui::terminal;

namespace {

using terminal::Cell;
using terminal::Grid;

class TerminalPage : public testing::Test {
protected:
    explicit TerminalPage(const std::filesystem::path& folder) : app{folder, 80, 24} {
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

class TerminalDemo : public TerminalPage {
protected:
    TerminalDemo() : TerminalPage{IMLUI_TERMINAL_APP_DIR} {}
};

constexpr terminal::Rgb accent{0x7A, 0xA2, 0xF7}; ///< the keyboard focus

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
    EXPECT_EQ(focused.bg, accent);
}

TEST_F(TerminalDemo, TheKeyboardGoesStraightIntoACard) {
    terminal::play(app, "Tab*9");
    EXPECT_EQ(cellOf("Reset").bg, accent);
    terminal::play(app, "Tab"); // the first control in the card beside it
    EXPECT_EQ(cellOf("Small").bg, accent);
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
    EXPECT_EQ(bars(), 13);        // its height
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

/// An app of one script, its frames run; `before` runs before its window is made.
terminal::App appOf(const std::string& name, std::string_view content, std::string_view before = {}) {
    const std::filesystem::path folder = std::filesystem::path{testing::TempDir()} / ("imlui_terminal_" + name);
    std::filesystem::create_directories(folder);
    std::ofstream{folder / "main.lua"} << before << "\nreturn ApplicationWindow { padding = 0, scrollable = false, "
                                       << content << " }";
    return terminal::App{folder, 40, 6};
}
std::string shownBy(terminal::App& app) {
    for (int i = 0; i < 10; ++i)
        app.frame(0.016f);
    return app.grid().text();
}

// A menu with a submenu, opened after a wider one of the bar, is what it is when it is the first: ImGui reuses the
// window, and the submenu's row kept it as wide as it had been, its submenu opening at that far edge.
TEST(TerminalMenu, ASubmenuOpensAtItsMenusEdgeAfterAWiderMenu) {
    constexpr std::string_view content = R"(menuBar = MenuBar {
        Menu { title = "File", MenuItem { "Open" }, Menu { title = "Recent", MenuItem { "One" } } },
        Menu { title = "View", MenuItem { "A row a good deal longer" } } })";
    terminal::App first = appOf("menu", content);
    shownBy(first);
    terminal::play(first, "click:2,0 click:4,2");
    const std::string expected = shownBy(first);
    ASSERT_TRUE(expected.contains("Recent") && expected.contains("One")) << expected;

    terminal::App app = appOf("menu", content);
    shownBy(app);
    terminal::play(app, "click:13,0");
    ASSERT_TRUE(shownBy(app).contains("A row a good deal longer")) << shownBy(app);
    terminal::play(app, "Escape click:2,0 click:4,2");
    EXPECT_EQ(shownBy(app), expected);
}

// A submenu starts in the column after its menu's last, on the line of its row; at its left without room at the right.
TEST(TerminalMenu, ASubmenuCoversNothingOfItsMenu) {
    for (const std::string_view split : {"false", "true"}) {
        SCOPED_TRACE(split);
        terminal::App app = appOf("menu_beside", std::format(R"(menuBar = MenuBar {{
            Menu {{ title = "File", MenuItem {{ "Open" }}, Menu {{ title = "Recent", split = {}, MenuItem {{ "One" }},
                Menu {{ title = "Deep", MenuItem {{ "Two" }} }} }} }} }})",
                                                             split));
        shownBy(app);
        terminal::play(app, "click:2,0");
        shownBy(app);
        const auto beside = [](int depth) {
            const auto& popups = ImGui::GetCurrentContext()->OpenPopupStack;
            ASSERT_GT(popups.Size, depth + 1) << "the submenu didn't open";
            EXPECT_FLOAT_EQ(popups[depth + 1].Window->Pos.x, popups[depth].Window->Rect().Max.x);
        };
        const ImGuiWindow* menu = ImGui::GetCurrentContext()->OpenPopupStack[0].Window;
        const int last = static_cast<int>(std::lround(menu->Rect().Max.x / terminal::cellWidth)) - 1;
        terminal::play(app, std::format("click:{},2", last - 1));
        const std::string shown = shownBy(app);
        beside(0);
        if (split == "false") EXPECT_TRUE(shown.contains("▸  One")) << shown; // the row's arrow is its last cell
    }
}

// A disabled submenu, `split` or not, stays closed under the pointer, a click and the keys; a menu bar's title too.
TEST(TerminalMenu, ADisabledSubmenuStaysClosed) {
    for (const std::string_view split : {"false", "true"}) {
        SCOPED_TRACE(split);
        terminal::App app = appOf("menu_disabled", std::format(R"(menuBar = MenuBar {{
            Menu {{ title = "File", MenuItem {{ "Open" }}, Menu {{ title = "Recent", split = {}, enabled = false,
                MenuItem {{ "One" }} }}, MenuItem {{ "Exit" }} }},
            Menu {{ title = "Edit", enabled = false, MenuItem {{ "Undo" }} }} }})",
                                                               split));
        shownBy(app);
        terminal::play(app, "click:2,0");
        shownBy(app);
        const auto& popups = ImGui::GetCurrentContext()->OpenPopupStack;
        ASSERT_EQ(popups.Size, 1);
        const ImGuiWindow* menu = popups[0].Window;
        const int last = static_cast<int>(std::lround(menu->Rect().Max.x / terminal::cellWidth)) - 1;
        for (const int x : {3, last - 1}) {
            terminal::play(app, std::format("move:{},2", x));
            shownBy(app);
            EXPECT_EQ(popups.Size, 1) << x;
            terminal::play(app, std::format("click:{},2", x));
            shownBy(app);
            EXPECT_EQ(popups.Size, 1) << x;
        }
        terminal::play(app, "Down Down Down");
        shownBy(app);
        ASSERT_EQ(popups.Size, 1);
        const ImGuiID file = popups[0].PopupId;
        terminal::play(app, "move:8,0"); // the bar's other title, while a menu of the bar is open
        shownBy(app);
        ASSERT_EQ(popups.Size, 1);
        EXPECT_EQ(popups[0].PopupId, file);
    }
}

// The arrow keys go down to a split row's label, its arrow and the next row, and up the other way round; right and left
// go between the two, and right on the arrow opens the submenu.
TEST(TerminalMenu, TheArrowKeysGoThroughASplitRowsParts) {
    terminal::App app = appOf("menu_split_keys", R"(menuBar = MenuBar { Menu { title = "File", MenuItem { "Open" },
        Menu { title = "Recent", split = true, MenuItem { "One" } },
        Menu { title = "Older", split = true, MenuItem { "Two" } }, MenuItem { "Exit" } } })");
    shownBy(app);
    terminal::play(app, "click:2,0 Down");
    shownBy(app);
    /// The line of the focus in the menu, and whether it is on an arrow part.
    const auto at = [] {
        const ImGuiContext& g = *ImGui::GetCurrentContext();
        ImRect r = g.NavWindow->NavRectRel[0];
        r.Translate(g.NavWindow->DC.CursorStartPos);
        const ImRect menu = g.NavWindow->Rect();
        return std::pair{static_cast<int>(std::floor((r.GetCenter().y - menu.Min.y) / terminal::cellHeight)),
                         r.Min.x > menu.GetCenter().x};
    };
    const auto step = [&](std::string_view key, int row, bool arrow) {
        SCOPED_TRACE(key);
        terminal::play(app, key);
        shownBy(app);
        EXPECT_EQ(at(), (std::pair{row, arrow}));
    };
    terminal::play(app, "Home");
    step("Down", 1, false); // Recent
    step("Down", 1, true);
    step("Down", 2, false); // Older
    step("Right", 2, true);
    step("Left", 2, false);
    step("Down", 2, true);
    step("Down", 3, false); // Exit
    step("Up", 2, true);    // Older
    step("Up", 2, false);
    step("Up", 1, true); // Recent
    ASSERT_EQ(ImGui::GetCurrentContext()->OpenPopupStack.Size, 1);
    terminal::play(app, "Right");
    shownBy(app);
    EXPECT_EQ(ImGui::GetCurrentContext()->OpenPopupStack.Size, 2);
}

/// The cells of the line `y` from `from` on, `count` of them.
std::u32string cellsOf(const terminal::App& app, int from, int count, int y) {
    std::u32string out;
    for (int x = from; x < from + count; ++x)
        out += app.grid().at(x, y).ch;
    return out;
}

// A split row is one line, its label and arrow in the columns of the other rows', a line before the arrow; with a
// checkable row in the menu too.
TEST(TerminalMenu, ASplitRowIsALineLikeTheOthers) {
    for (const bool checks : {false, true}) {
        SCOPED_TRACE(checks);
        terminal::App app = appOf("menu_split_row", std::format(R"(menuBar = MenuBar {{ Menu {{ title = "File",
            Menu {{ title = "Older", MenuItem {{ "Two" }} }},
            Menu {{ title = "Recent", split = true, MenuItem {{ "One" }} }},
            MenuItem {{ "Exit"{} }} }} }})",
                                                                checks ? ", checked = true" : ""));
        shownBy(app);
        terminal::play(app, "click:2,0 move:39,5");
        const std::string shown = shownBy(app);
        const ImRect menu = ImGui::GetCurrentContext()->OpenPopupStack[0].Window->Rect();
        EXPECT_FLOAT_EQ(menu.GetHeight(), 3.0f * terminal::cellHeight);
        const int left = static_cast<int>(std::lround(menu.Min.x / terminal::cellWidth));
        const int width = static_cast<int>(std::lround(menu.GetWidth() / terminal::cellWidth));
        const std::u32string plain = cellsOf(app, left, width, 1), split = cellsOf(app, left, width, 2),
                             item = cellsOf(app, left, width, 3);
        const std::size_t label = checks ? 3 : 1;
        EXPECT_EQ(plain.find(U"Older"), label) << shown;
        EXPECT_EQ(split.find(U"Recent"), label) << shown;
        EXPECT_EQ(item.find(U"Exit"), label) << shown;
        EXPECT_EQ(split.find(U'▸'), static_cast<std::size_t>(width) - 2) << shown;
        EXPECT_EQ(split.find(U'▸'), plain.find(U'▸')) << shown;
        EXPECT_EQ(split.find(U'│'), static_cast<std::size_t>(width) - 4) << shown;
    }
}

// Each part of a split row has its own highlight and click: the label's runs its action and closes the menu, the
// arrow's opens the submenu. Disabled, both are dim.
TEST(TerminalMenu, ASplitRowsPartsAreTheirOwn) {
    terminal::App app = appOf("menu_split_parts", R"(menuBar = MenuBar { Menu { title = "File", MenuItem { "Open" },
        Menu { title = "Recent", split = true, onClicked = function() chosen = (chosen or 0) + 1 end,
            MenuItem { "One" } },
        Menu { title = "Older", split = true, enabled = false, MenuItem { "Two" } } } })");
    shownBy(app);
    terminal::play(app, "click:2,0 move:39,5");
    shownBy(app);
    const auto& popups = ImGui::GetCurrentContext()->OpenPopupStack;
    ASSERT_EQ(popups.Size, 1);
    const ImRect menu = popups[0].Window->Rect();
    const int left = static_cast<int>(std::lround(menu.Min.x / terminal::cellWidth));
    const int end = static_cast<int>(std::lround(menu.Max.x / terminal::cellWidth)); // the arrow part: its last three
    const Grid& g = app.grid();
    const terminal::Rgb rest = g.at(left, 2).bg;
    /// The columns of the row Recent not in the menu's own color, first and count.
    const auto lit = [&] {
        int first = -1, count = 0;
        for (int x = left; x < end; ++x)
            if (g.at(x, 2).bg != rest) {
                if (first < 0) first = x;
                ++count;
            }
        return std::pair{first, count};
    };
    EXPECT_EQ(lit().second, 0);
    EXPECT_EQ(g.at(left + 1, 3).fg, g.at(end - 2, 3).fg); // Older, disabled: the label and the arrow alike
    EXPECT_NE(g.at(left + 1, 3).fg, g.at(left + 1, 2).fg);
    EXPECT_NE(g.at(end - 2, 3).fg, g.at(end - 2, 2).fg);

    terminal::play(app, std::format("move:{},2", left + 2));
    shownBy(app);
    EXPECT_EQ(lit(), (std::pair{left, end - left - 4}));
    EXPECT_EQ(popups.Size, 1);
    terminal::play(app, std::format("move:{},2", end - 2));
    shownBy(app);
    EXPECT_EQ(lit(), (std::pair{end - 3, 3})); // open, it stays lit
    EXPECT_EQ(popups.Size, 2);
    terminal::play(app, "move:39,5 Escape Escape");
    shownBy(app);
    ASSERT_EQ(popups.Size, 0);
    terminal::play(app, "click:2,0 Home Down");
    shownBy(app);
    ASSERT_EQ(popups.Size, 1);
    EXPECT_EQ(lit(), (std::pair{left, end - left - 4}));
    EXPECT_EQ(g.at(left + 1, 2).bg, accent);
    terminal::play(app, "Down");
    shownBy(app);
    EXPECT_EQ(lit(), (std::pair{end - 3, 3}));
    EXPECT_EQ(g.at(end - 2, 2).bg, accent);

    EXPECT_NO_THROW(app.run("assert(not chosen)"));
    terminal::play(app, std::format("click:{},2", end - 2));
    shownBy(app);
    EXPECT_EQ(popups.Size, 2);
    EXPECT_NO_THROW(app.run("assert(not chosen)"));
    terminal::play(app, std::format("click:{},2", left + 2));
    shownBy(app);
    EXPECT_EQ(popups.Size, 0);
    EXPECT_NO_THROW(app.run("assert(chosen == 1, tostring(chosen))"));
}

// A third level goes on to the left after a second one that had no room at the right.
TEST(TerminalMenu, TheThirdLevelGoesOnToTheLeft) {
    terminal::App app = appOf("menu_left", R"(menuBar = MenuBar {
        Menu { title = "A title that takes a good deal of the bar", MenuItem { "None" } },
        Menu { title = "File", MenuItem { "Open" }, Menu { title = "Recent", MenuItem { "One" },
            Menu { title = "Deep", MenuItem { "Two" } } } } })");
    app.resize(62, 8);
    shownBy(app);
    const std::size_t file = cellsOf(app, 0, 62, 0).find(U"File");
    ASSERT_NE(file, std::u32string::npos);
    terminal::play(app, std::format("click:{},0", file));
    shownBy(app);
    const auto& popups = ImGui::GetCurrentContext()->OpenPopupStack;
    ASSERT_EQ(popups.Size, 1);
    const auto open = [&](int level, int line) {
        const float x = popups[level].Window->Rect().GetCenter().x;
        const int row = static_cast<int>(std::lround(popups[level].Window->Pos.y / terminal::cellHeight)) + line;
        terminal::play(app, std::format("click:{},{}", static_cast<int>(x / terminal::cellWidth), row));
        shownBy(app);
    };
    open(0, 1);
    ASSERT_EQ(popups.Size, 2);
    open(1, 1);
    ASSERT_EQ(popups.Size, 3) << app.grid().text();
    EXPECT_FLOAT_EQ(popups[1].Window->Rect().Max.x, popups[0].Window->Pos.x) << app.grid().text();
    EXPECT_FLOAT_EQ(popups[2].Window->Rect().Max.x, popups[1].Window->Pos.x) << app.grid().text();
}

// Next to the menu by default; a theme's submenuGap is in whole columns, less than one none.
TEST(TerminalMenu, ASubmenusGapIsInWholeColumns) {
    for (const auto& [gap, columns] : {std::pair{4, 0}, {8, 1}, {20, 2}}) {
        SCOPED_TRACE(gap);
        terminal::App app = appOf("menu_gap", R"(menuBar = MenuBar {
            Menu { title = "File", MenuItem { "Open" }, Menu { title = "Recent", MenuItem { "One" } } } })",
                                  std::format("theme {{ design = 'terminal', tokens = {{ submenuGap = {} }} }}", gap));
        shownBy(app);
        terminal::play(app, "click:2,0 click:4,2");
        shownBy(app);
        const auto& popups = ImGui::GetCurrentContext()->OpenPopupStack;
        ASSERT_EQ(popups.Size, 2) << "the submenu didn't open";
        EXPECT_FLOAT_EQ(popups[1].Window->Pos.x - popups[0].Window->Rect().Max.x,
                        static_cast<float>(columns) * terminal::cellWidth);
    }
}

TEST(TerminalSlider, ShowsItsValueWhileItHasTheFocus) {
    terminal::App app = appOf("slider", R"(Slider { width = 160, min = 0, max = 100, stepSize = 10, value = 20 })");
    EXPECT_TRUE(shownBy(app).starts_with("━━━━●───────────────")) << shownBy(app);
    terminal::play(app, "Tab");
    EXPECT_TRUE(shownBy(app).starts_with("━━━━●──────────── 20")) << shownBy(app);
    terminal::play(app, "End"); // the value goes to the longer side; the thumb stays where it was
    EXPECT_TRUE(shownBy(app).starts_with("100 ━━━━━━━━━━━━━━━●")) << shownBy(app);
}

TEST(TerminalSlider, ShowsWhatItsFormatReturns) {
    terminal::App app = appOf("slider_format", R"(Slider { width = 160, max = 100, stepSize = 5, value = 65,
        format = function(v) return ("%d:%02d"):format(v // 60, v % 60) end })");
    EXPECT_EQ(shownBy(app).find("1:05"), std::string::npos) << shownBy(app);
    terminal::play(app, "Tab");
    EXPECT_NE(shownBy(app).find("1:05"), std::string::npos) << shownBy(app);
}

// `__showEnd` (the file picker's path): the end of a text too long for the field, all of it while it is edited.
TEST(TerminalTextField, ShowsTheEndOfALongText) {
    terminal::App app =
        appOf("long_text", R"(TextField { id = "f", width = 96, text = "/home/ada/pictures", __showEnd = true })");
    EXPECT_TRUE(shownBy(app).starts_with("▌…/pictures")) << shownBy(app);
    terminal::play(app, "Tab Home");
    EXPECT_TRUE(shownBy(app).starts_with("▌/home/ada")) << shownBy(app);
}

// `focused` says which field has the focus in the terminal too.
TEST(TerminalTextField, FocusedTellsWhichFieldHasTheFocus) {
    terminal::App app = appOf("focused", R"(Column { spacing = 0,
        TextField { id = "a", width = 96, text = "", focused = false },
        TextField { id = "b", width = 96, text = "", focused = false } })");
    static_cast<void>(shownBy(app));
    EXPECT_NO_THROW(app.run("assert(not a.focused and not b.focused, 'none yet')"));
    terminal::play(app, "Tab");
    static_cast<void>(shownBy(app));
    EXPECT_NO_THROW(app.run("assert(a.focused and not b.focused, 'a')"));
    terminal::play(app, "Tab");
    static_cast<void>(shownBy(app));
    EXPECT_NO_THROW(app.run("assert(not a.focused and b.focused, 'b')"));
}

// Tab goes from a field to the fields in a scroll view and on past them, the view no stop between them (it was: Tab
// stopped on the view, Enter went into it and Tab then stayed there). A view without a control is still a stop.
TEST(TerminalScrollView, TabGoesStraightToTheFieldsInIt) {
    terminal::App app = appOf("scroll_tab", R"(Column { spacing = 0,
        TextField { id = "a", width = 96, text = "", focused = false },
        ScrollView { id = "view", height = 32, contentY = 0, spacing = 0,
            TextField { id = "b", width = 96, text = "", focused = false },
            TextField { id = "c", width = 96, text = "", focused = false },
            TextField { id = "d", width = 96, text = "", focused = false } },
        ScrollView { height = 16, Text "no\ncontrol\nhere" },
        TextField { id = "e", width = 96, text = "", focused = false } })");
    static_cast<void>(shownBy(app));
    for (const std::string_view field : {"a", "b", "c", "d"}) {
        terminal::play(app, "Tab");
        static_cast<void>(shownBy(app));
        EXPECT_NO_THROW(app.run(std::format("assert({}.focused, '{}')", field, field))) << shownBy(app);
    }
    EXPECT_NO_THROW(app.run("assert(view.contentY > 0, 'd was brought into view')")) << shownBy(app);
    terminal::play(app, "Tab"); // the view without a control
    static_cast<void>(shownBy(app));
    EXPECT_NO_THROW(app.run("assert(not d.focused and not e.focused, 'the second view')")) << shownBy(app);
    terminal::play(app, "Tab");
    static_cast<void>(shownBy(app));
    EXPECT_NO_THROW(app.run("assert(e.focused, 'e')")) << shownBy(app);
}

// A click on a row takes the focus from the field above it; the field's onFocusedChanged hides the field's row and
// shows a title instead (a search field). The press still goes to the row that was under the pointer.
TEST(TerminalTextField, AFocusHandlerMovesNothingUnderAPress) {
    const std::filesystem::path folder = std::filesystem::path{testing::TempDir()} / "imlui_terminal_focus_press";
    std::filesystem::create_directories(folder);
    std::ofstream{folder / "main.lua"} << R"(
        s = state { typing = true }
        presses = 0
        return ApplicationWindow { padding = 0, scrollable = false, Column { spacing = 0,
            Row { visible = function() return s.typing end,
                TextField { id = "f", width = 96, text = "",
                    onFocusedChanged = function(_, on) if not on then s.typing = false end end } },
            Text { "title", visible = function() return not s.typing end },
            Box { height = 16, onPressedChanged = function(_, p) if p then presses = presses + 1 end end,
                Text "row" } } })";
    terminal::App app{folder, 40, 6};
    static_cast<void>(shownBy(app));
    app.run("f:focus()");
    const std::string before = shownBy(app);
    EXPECT_NO_THROW(app.run("assert(f.focused and s.typing, 'typing')"));
    const auto lines = std::views::split(before, '\n') | std::ranges::to<std::vector<std::string>>();
    const auto row = std::ranges::find_if(lines, [](const std::string& l) { return l.starts_with("row"); });
    ASSERT_NE(row, lines.end()) << before;
    terminal::play(app, std::format("click:0,{}", row - lines.begin()));
    EXPECT_NO_THROW(app.run("assert(not s.typing, 'the focus left the field')"));
    EXPECT_NO_THROW(app.run("assert(presses == 1, 'presses: ' .. presses)")) << shownBy(app);
}

// The Lua API in the terminal skin as in the others (the same editor): Undo by a button the keyboard went on to, and a
// selection a script makes, kept for the field's next editing.
TEST(TerminalTextField, UndoAndSelectFromAScript) {
    terminal::App app = appOf("lua_api", R"(Column { spacing = 0,
        TextField { id = "f", width = 96, text = "" },
        Button { "Undo", onClicked = function() f:undo() end } })");
    static_cast<void>(shownBy(app));
    terminal::play(app, "Tab type:one_two");
    static_cast<void>(shownBy(app));
    EXPECT_NO_THROW(app.run("assert(f.text == 'one two' and f.canUndo, f.text)"));
    terminal::play(app, "Tab Enter");
    static_cast<void>(shownBy(app));
    EXPECT_NO_THROW(app.run("assert(f.text == 'one' and f.canRedo, f.text)")) << shownBy(app);
    EXPECT_NO_THROW(app.run("f:select(2, 3)"));
    EXPECT_NO_THROW(app.run("assert(f.selectionStart == 2 and f.selectionEnd == 3)"));
    terminal::play(app, "Shift+Tab type:X");
    static_cast<void>(shownBy(app));
    EXPECT_NO_THROW(app.run("assert(f.text == 'oX', f.text)")) << shownBy(app);
}

// A TextArea's lines are rows; a wide character takes two cells (the caret after it two on), and a long line wraps
// at the area's width between words.
TEST(TerminalTextArea, ItsLinesAreRows) {
    terminal::App app = appOf("text_area", R"(TextArea { id = "a", width = 160, height = 80, text = "" })");
    static_cast<void>(shownBy(app));
    terminal::play(app, "Tab type:abc Enter type:\u65E5\u672Cx Enter type:one_two_three_four_five_six");
    const std::string shown = shownBy(app);
    const auto lines = std::views::split(shown, '\n') | std::ranges::to<std::vector<std::string>>();
    const auto first = std::ranges::find_if(lines, [](const std::string& l) { return l.contains("abc"); });
    ASSERT_NE(first, lines.end()) << shown;
    const auto y = static_cast<std::size_t>(first - lines.begin());
    const std::size_t x = first->find("abc");
    ASSERT_GE(lines.size(), y + 4) << shown;
    EXPECT_EQ(lines[y + 1].substr(x), "\u65E5\u672Cx") << shown;
    EXPECT_TRUE(lines[y + 2].substr(x).starts_with("one two")) << shown;
    EXPECT_FALSE(lines[y + 2].contains("six")) << shown;
    EXPECT_TRUE(lines[y + 3].contains("six") || (lines.size() > y + 4 && lines[y + 4].contains("six"))) << shown;
    // The caret after the wide characters: two cells each.
    terminal::play(app, "Ctrl+Home Down End");
    static_cast<void>(shownBy(app));
    const auto column = static_cast<int>(std::ranges::count_if(first->substr(0, x), [](char c) {
        return (static_cast<unsigned char>(c) & 0xC0) != 0x80; // the characters before it, each a cell
    }));
    ASSERT_TRUE(app.grid().cursor.has_value()) << shown;
    EXPECT_EQ(*app.grid().cursor, (std::pair{column + 5, static_cast<int>(y) + 1})) << shown;
}

TEST(TerminalDropdown, TheArrowsGoOnFromItsValue) {
    terminal::App app =
        appOf("dropdown", R"(ComboBox { width = 96, options = { "one", "two", "three" }, value = "two" })");
    EXPECT_TRUE(shownBy(app).starts_with("▌two")) << shownBy(app);
    terminal::play(app, "Tab Enter Down Enter");
    EXPECT_TRUE(shownBy(app).contains("three")) << shownBy(app);
}

TEST(TerminalImage, ShowsItsAltOrNothing) {
    terminal::App app = appOf("image", R"(Column { spacing = 0,
        Image { "app:/cover.png", width = 160, height = 160 },
        Text { "under" },
        Image { alt = "A cover", height = 160 },
        Image { alt = "A longer description", width = 80 },
        Text { "last" } })");
    EXPECT_TRUE(shownBy(app).starts_with("under")) << shownBy(app);
    const std::string shown = shownBy(app);
    EXPECT_TRUE(shown.contains("\nA cover")) << shown;
    EXPECT_FALSE(shown.contains("description")) << shown; // cut at its width
    EXPECT_TRUE(shown.contains("\nlast")) << shown;
}

TEST_F(TerminalDemo, TheSearchFiltersAndItsArrowsSelect) {
    terminal::play(app, "F3 click:5,6 type:script Down Enter");
    EXPECT_NE(rowOf("2 of 41"), -1);
    EXPECT_EQ(rowOf("JavaScript"), 8);
    EXPECT_NE(rowOf("▌JavaScript"), -1);
    EXPECT_NE(rowOf("JavaScript it is."), -1);
}

// ---------------------------------------------------------------- tables, dates and colors (data/main.lua)

class TerminalData : public TerminalPage {
protected:
    // Today pinned (the calendar brackets it), in the week before the page's 2026-12-13, so no row the tests read
    // has it.
    TerminalData() : TerminalPage{IMLUI_TERMINAL_DATA_DIR} {
        app.run("os.date = function() return '2026-12-07 14:20:00' end");
        app.frame(0.016f);
    }
};

TEST_F(TerminalData, ATableIsARowOfCellsEach) {
    EXPECT_EQ(rowOf("Name ↑"), 2);
    EXPECT_EQ(rowOf("Ada"), 3);
    EXPECT_EQ(rowOf("Barbara"), 4); // sorted by the name
    EXPECT_EQ(rowOf("Brian"), 5);
    EXPECT_EQ(rowOf("Dennis"), 6);
    EXPECT_EQ(rowOf("Grace"), -1);                   // further down
    EXPECT_NE(cellOf("Name").bg, cellOf("Ada").bg);  // the header is a block
    EXPECT_NE(cellOf("Brian").bg, cellOf("Ada").bg); // the selected row
}

TEST_F(TerminalData, ATableIsEnteredAndSelectsWithTheKeyboard) {
    terminal::play(app, "Tab");
    EXPECT_EQ(app.grid().at(3, 2).ch, U'▌');
    EXPECT_EQ(app.grid().at(45, 2).ch, U'▐');
    terminal::play(app, "Enter");
    EXPECT_EQ(cellOf("Name").bg, accent);
    terminal::play(app, "Space"); // the other way round
    EXPECT_EQ(rowOf("Name ↓"), 2);
    EXPECT_EQ(rowOf("Margaret"), 3);
    terminal::play(app, "Down");
    const Cell row = cellOf("Margaret");
    EXPECT_EQ(row.bg, accent);
    EXPECT_NE(row.fg, cellOf("Linus").fg);
    terminal::play(app, "Space Down");
    EXPECT_NE(cellOf("Margaret").bg, cellOf("Ken").bg); // selected, and the focus gone on
    EXPECT_EQ(cellOf("Linus").bg, accent);
}

TEST_F(TerminalData, ATreeIsArrowsAndIndentedRows) {
    EXPECT_EQ(rowOf("  ▾ src"), 8);
    EXPECT_EQ(rowOf("    main.lua"), 9);
    EXPECT_EQ(rowOf("    ▸ views"), 10);
    EXPECT_EQ(rowOf("form.lua"), -1);
    terminal::play(app, "Tab*3 Space");
    EXPECT_EQ(rowOf("    ▾ views"), 10);
    EXPECT_EQ(rowOf("      form.lua"), 11);
    EXPECT_EQ(rowOf("Date"), 12);
}

TEST_F(TerminalData, ADateIsPickedInACalendar) {
    EXPECT_EQ(rowOf("December 2026"), 1);
    EXPECT_EQ(rowOf("20  21  22  23  24  25  26"), 6);
    terminal::play(app, "Tab*4 Down");
    EXPECT_EQ(app.grid().at(4, 13).ch, U'◂'); // under the field
    EXPECT_EQ(rowOf("    Clear"), 21);
    terminal::play(app, "Down Right Enter"); // a week and a day on
    EXPECT_EQ(rowOf("    Clear"), -1);
    EXPECT_NE(rowOf("▌12/21/2026"), -1);
}

TEST_F(TerminalData, ACalendarShowsMonthsAndYears) {
    terminal::play(app, "click:62,1");
    EXPECT_EQ(rowOf("Jan      Feb      Mar"), 2);
    EXPECT_EQ(rowOf("Apr      May      Jun"), 4);
    terminal::play(app, "click:62,1");
    EXPECT_EQ(rowOf("◂      2020 - 2031       ▸"), 1);
    EXPECT_EQ(rowOf("2020     2021     2022"), 2);
    terminal::play(app, "click:61,4");
    EXPECT_EQ(rowOf("December 2024"), 1);
}

TEST_F(TerminalData, ATimeIsPickedFromAMenu) {
    terminal::play(app, "Tab*5 Down Down Enter");
    EXPECT_NE(rowOf("▌9:45 AM"), -1);
}

TEST_F(TerminalData, AColorIsTracksAndAHexBox) {
    EXPECT_EQ(app.grid().at(4, 16).bg, accent); // the swatch
    terminal::play(app, "Tab*6 Enter");
    EXPECT_NE(rowOf("H  "), -1);
    EXPECT_EQ(cellOf("221").bg, accent);
    EXPECT_EQ(app.grid().at(5, 17).bg, (terminal::Rgb{0xFF, 0x00, 0x00})); // the hues, from red
    terminal::play(app, "Home Down End");                                  // no hue, all of the saturation
    EXPECT_NE(rowOf("▌     #F70000"), -1);
    terminal::play(app, "Down Home"); // black, which has neither
    EXPECT_NE(rowOf("▌     #000000"), -1);
    EXPECT_NE(rowOf("100"), -1);
    terminal::play(app, "End"); // and back
    EXPECT_NE(rowOf("▌     #FF0000"), -1);
    terminal::play(app, "Escape");
    EXPECT_EQ(rowOf("Hex"), -1);
}

TEST_F(TerminalData, AColorIsTypedInTheHexBox) {
    terminal::play(app, "Tab*6 Enter Tab*3 type:#12");
    EXPECT_NE(rowOf("▌     #7AA2F7"), -1); // not a color yet
    terminal::play(app, "type:3456 Enter");
    EXPECT_NE(rowOf("▌     #123456"), -1);
}

class TerminalDocking : public TerminalPage {
protected:
    TerminalDocking() : TerminalPage{IMLUI_TERMINAL_DOCK_DIR} {}

    /// The column of the first `ch` in `row` from `column` on; -1: none.
    [[nodiscard]] int columnOf(char32_t ch, int row, int column = 0) const {
        for (int x = column; x < app.grid().columns(); ++x)
            if (app.grid().at(x, row).ch == ch) return x;
        return -1;
    }
};

TEST_F(TerminalDocking, LinesBetweenTheAreasMeet) {
    const Grid& g = app.grid();
    const int left = columnOf(U'│', 0), right = columnOf(U'│', 0, left + 1), across = rowOf("Log") - 1;
    ASSERT_GT(left, 0) << g.text();
    ASSERT_GT(right, left) << g.text();
    ASSERT_GT(across, 0) << g.text();
    EXPECT_EQ(g.at(left, across).ch, U'├') << g.text();
    EXPECT_EQ(g.at(right, across).ch, U'┤') << g.text();
    for (int x = left + 1; x < right; ++x)
        EXPECT_EQ(g.at(x, across).ch, U'─') << x;
    for (int y = 0; y < g.rows(); ++y) {
        if (y == across) continue;
        EXPECT_EQ(g.at(left, y).ch, U'│') << y;
        EXPECT_EQ(g.at(right, y).ch, U'│') << y;
    }
}

// The shares of a terminal's width are whole columns, and go back to what they were when it does.
TEST_F(TerminalDocking, AreasAreWholeCellsInEverySize) {
    const std::string before = app.grid().text();
    for (int columns = 79; columns >= 50; --columns) {
        app.resize(columns, 24 - (80 - columns) / 4);
        for (int i = 0; i < 3; ++i)
            app.frame(0.016f);
        const int left = columnOf(U'│', 0), right = columnOf(U'│', 0, left + 1), across = rowOf("Log") - 1;
        ASSERT_GT(left, 0) << columns << "\n" << app.grid().text();
        ASSERT_GT(across, 0) << columns << "\n" << app.grid().text();
        EXPECT_EQ(app.grid().at(left, across).ch, U'├') << columns << "\n" << app.grid().text();
        EXPECT_EQ(app.grid().at(right, across).ch, U'┤') << columns << "\n" << app.grid().text();
    }
    app.resize(80, 24);
    for (int i = 0; i < 3; ++i)
        app.frame(0.016f);
    EXPECT_EQ(app.grid().text(), before);
}

TEST_F(TerminalDocking, TheTabOfTheAreaWithTheFocusIsTheAccentBlock) {
    terminal::play(app, "Alt+Left Alt+Left");
    const Cell files = cellOf("Files"), main = cellOf("Main"), other = cellOf("Other");
    EXPECT_EQ(cellOf("Open").bg, accent); // and its first control has the keyboard
    EXPECT_NE(files.bg, main.bg);
    EXPECT_NE(main.bg, other.bg); // the selected one of two
    terminal::play(app, "Alt+Right");
    EXPECT_EQ(cellOf("Main").bg, files.bg);
    EXPECT_EQ(cellOf("Files").bg, main.bg);
    EXPECT_EQ(cellOf("Go").bg, accent);
}

TEST_F(TerminalDocking, TheKeyboardRearrangesTheAreas) {
    terminal::play(app, "Alt+Left Alt+Left Alt+Right F6");
    EXPECT_NE(rowOf("second"), -1);
    EXPECT_EQ(cellOf("Run").bg, accent);
    terminal::play(app, "Shift+Alt+Down"); // an area of its own, under the one it shared
    EXPECT_NE(rowOf("first"), -1);
    EXPECT_GT(rowOf("Other"), rowOf("first"));
    EXPECT_LT(rowOf("Other"), rowOf("Log"));
    EXPECT_EQ(cellOf("Run").bg, accent);
    terminal::play(app, "Shift+Alt+Down"); // a tab beside the log
    EXPECT_EQ(rowOf("Other"), rowOf("Log"));
    EXPECT_EQ(rowOf("started"), -1);
    const int line = columnOf(U'│', 0);
    terminal::play(app, "Ctrl+Alt+Left");
    EXPECT_EQ(columnOf(U'│', 0), line - 2);
}

// Dragged out by its tab, a window smaller than its area stays under the mouse, so that it can be docked again.
TEST_F(TerminalDocking, ATabIsDraggedToAnotherArea) {
    const int line = columnOf(U'│', 0), log = rowOf("Log");
    const int tab = columnOf(U'O', 0);
    terminal::play(app, std::format("press:{},0 move:{},3 move:10,11 move:9,12 release:9,12", tab, tab + 2));
    for (int i = 0; i < 5; ++i)
        app.frame(0.016f);
    EXPECT_EQ(rowOf("Other"), 0) << app.grid().text();
    EXPECT_LT(columnOf(U'O', 0), line) << app.grid().text();
    EXPECT_EQ(rowOf("Log"), log);
}

// Other dragged out over Main floats; Info dropped beside it (`at`: the floating window's right or bottom drop
// target) makes a floating group of two areas. Returns the group's border's top row; -1: no group.
int floatAGroup(terminal::App& app, std::string_view at) {
    terminal::play(app, std::format("press:30,0 move:32,3 move:35,12 move:35,12 release:35,12 press:66,0 move:67,3 "
                                    "move:{0} move:{0} release:{0}",
                                    at));
    const Grid& g = app.grid();
    for (int y = 0; y < g.rows(); ++y)
        for (int x = 0; x < g.columns(); ++x)
            if (g.at(x, y).ch == U'┌') return y;
    return -1;
}

// The line between a floating group's two areas joins the group's border: a tee where it meets it.
TEST_F(TerminalDocking, ALineSideBySideInAFloatingGroupJoinsItsBorder) {
    const Grid& g = app.grid();
    const int top = floatAGroup(app, "36,14");
    ASSERT_GE(top, 0) << g.text();
    const int left = columnOf(U'┌', top), right = columnOf(U'┐', top), line = columnOf(U'┬', top);
    ASSERT_GT(line, left) << g.text();
    ASSERT_LT(line, right) << g.text();
    int bottom = top + 1;
    while (bottom < g.rows() && g.at(line, bottom).ch == U'│')
        ++bottom;
    ASSERT_GT(bottom, top + 2) << g.text();
    EXPECT_EQ(g.at(line, bottom).ch, U'┴') << g.text();
    EXPECT_EQ(g.at(left, bottom).ch, U'└') << g.text();
    EXPECT_EQ(g.at(right, bottom).ch, U'┘') << g.text();
    for (int x = left + 1; x < right; ++x)
        if (x != line) {
            EXPECT_EQ(g.at(x, top).ch, U'─') << x << "\n" << g.text();
            EXPECT_EQ(g.at(x, bottom).ch, U'─') << x << "\n" << g.text();
        }
}

TEST_F(TerminalDocking, ALineAcrossAFloatingGroupJoinsItsBorder) {
    const Grid& g = app.grid();
    const int top = floatAGroup(app, "33,16");
    ASSERT_GE(top, 0) << g.text();
    const int left = columnOf(U'┌', top), right = columnOf(U'┐', top);
    ASSERT_GT(right, left + 1) << g.text();
    int across = top + 1;
    while (across < g.rows() && g.at(left, across).ch == U'│')
        ++across;
    ASSERT_LT(across, g.rows()) << g.text();
    EXPECT_EQ(g.at(left, across).ch, U'├') << g.text();
    EXPECT_EQ(g.at(right, across).ch, U'┤') << g.text();
    for (int x = left + 1; x < right; ++x)
        EXPECT_EQ(g.at(x, across).ch, U'─') << x << "\n" << g.text();
    EXPECT_EQ(columnOf(U'┬', top, left), -1) << g.text(); // no line meets the top
}

TEST(TerminalWindowDocking, TheWindowSwitchesDockingOn) {
    terminal::TerminalWindow window;
    ASSERT_TRUE(window.create({}));
    const auto on = [&] {
        window.beginFrame();
        window.draw(0.0f, 0.0f, 0.0f);
        return (ImGui::GetIO().ConfigFlags & ImGuiConfigFlags_DockingEnable) != 0;
    };
    EXPECT_FALSE(on());
    window.setDocking(true);
    EXPECT_FALSE(on()); // ImGui takes it on any frame but the second
    EXPECT_TRUE(on());
    window.setDocking(false); // a script loaded again without it
    EXPECT_FALSE(on());
}

TEST(TerminalTable, RowsAreWholeCellsWhateverTheirHeight) {
    const std::filesystem::path folder = std::filesystem::path{testing::TempDir()} / "imlui_terminal_table";
    std::filesystem::create_directories(folder);
    std::ofstream{folder / "main.lua"} << R"(return ApplicationWindow {
        padding = 0, scrollable = false,
        Table { border = false, rowHeight = 40, columns = { "A" }, rows = { { "one" }, { "two" }, { "three" } } } })";
    terminal::App app{folder, 40, 12};
    for (int i = 0; i < 10; ++i)
        app.frame(0.016f);
    const std::string shown = app.grid().text();
    const auto line = [&](std::string_view text) {
        return std::count(shown.begin(), shown.begin() + static_cast<std::ptrdiff_t>(shown.find(text)), '\n');
    };
    EXPECT_EQ(line("two") - line("one"), 2); // 40dp: two whole rows
    EXPECT_EQ(line("three") - line("two"), 2);
}

// A hint line (the keyhints feature's terminal look): each key in the accent with a space at each side, its text in the
// quiet color; neighbours with one text joined (↑↓); in a narrower terminal those that fit, one too wide skipped.
TEST(TerminalKeyHints, AreKeysInTheAccentThenTheirText) {
    const std::filesystem::path folder = std::filesystem::path{testing::TempDir()} / "imlui_terminal_keyhints";
    std::filesystem::create_directories(folder);
    std::ofstream{folder / "main.lua"} << R"(return ApplicationWindow {
        padding = 0, scrollable = false,
        Column { spacing = 0,
            Shortcut { "UpArrow", hint = "move", onActivated = function() end },
            Shortcut { "DownArrow", hint = "move", onActivated = function() end },
            Shortcut { "Space", hint = "stage", onActivated = function() end },
            Shortcut { "Shift+Slash", hint = "help", onActivated = function() end },
            Shortcut { "Ctrl+Q", hint = "quit", onActivated = function() end },
            KeyHints { },
        } })";
    terminal::App app{folder, 60, 6};
    for (int i = 0; i < 10; ++i)
        app.frame(0.016f);
    const std::string shown = app.grid().text();
    const std::string first = shown.substr(0, shown.find('\n'));
    EXPECT_EQ(first.substr(0, first.find_last_not_of(' ') + 1), " ↑↓ move  Space stage  ? help  Ctrl+Q quit") << shown;
    const terminal::Grid& g = app.grid();
    EXPECT_NE(g.at(1, 0).fg, g.at(4, 0).fg);  // the key "↑" and the text "move"
    EXPECT_EQ(g.at(10, 0).fg, g.at(1, 0).fg); // "Space": a key again
    // 24 columns: " ↑↓ move " (9) and " Space stage " (13) fit, " ? help " (8) doesn't, " Ctrl+Q quit " (13) neither.
    app.resize(24, 6);
    for (int i = 0; i < 5; ++i)
        app.frame(0.016f);
    const std::string narrow = app.grid().text();
    const std::string line = narrow.substr(0, narrow.find('\n'));
    EXPECT_EQ(line.substr(0, line.find_last_not_of(' ') + 1), " ↑↓ move  Space stage") << narrow;
    app.resize(30, 6); // 9 + 13 + 8: the third fits too
    for (int i = 0; i < 5; ++i)
        app.frame(0.016f);
    const std::string wider = app.grid().text();
    const std::string third = wider.substr(0, wider.find('\n'));
    EXPECT_EQ(third.substr(0, third.find_last_not_of(' ') + 1), " ↑↓ move  Space stage  ? help") << wider;
}

// A Dialog whose content scrolls keeps its four borders; where it is shows in the column inside the right one.
TEST(TerminalDialog, ScrollingContentKeepsItsBorders) {
    const std::filesystem::path folder = std::filesystem::path{testing::TempDir()} / "imlui_terminal_tall_dialog";
    std::filesystem::create_directories(folder);
    std::ofstream{folder / "main.lua"} << R"(local lines = {}
        for i = 1, 30 do lines[i] = Text { "Line " .. i } end
        return ApplicationWindow {
            padding = 0, scrollable = false,
            Dialog { title = "Tall", open = true, spacing = 0, actions = { Button { "OK" } }, table.unpack(lines) } })";
    terminal::App app{folder, 50, 16};
    const auto expectBorders = [&](std::string_view when) {
        for (int i = 0; i < 10; ++i)
            app.frame(0.016f);
        const Grid& g = app.grid();
        int left = -1, top = -1;
        for (int y = 0; y < g.rows() && top < 0; ++y)
            for (int x = 0; x < g.columns(); ++x)
                if (g.at(x, y).ch == U'┌') {
                    left = x;
                    top = y;
                    break;
                }
        ASSERT_GE(top, 0) << when << "\n" << g.text();
        int right = left + 1;
        while (right < g.columns() && g.at(right, top).ch != U'┐')
            ++right;
        int bottom = top + 1;
        while (bottom < g.rows() && g.at(left, bottom).ch != U'└')
            ++bottom;
        ASSERT_LT(right, g.columns()) << when << "\n" << g.text();
        ASSERT_LT(bottom, g.rows()) << when << "\n" << g.text();
        EXPECT_EQ(g.at(right, bottom).ch, U'┘') << when << "\n" << g.text();
        for (int y = top + 1; y < bottom; ++y) {
            EXPECT_EQ(g.at(left, y).ch, U'│') << when << ", row " << y << "\n" << g.text();
            EXPECT_EQ(g.at(right, y).ch, U'│') << when << ", row " << y << "\n" << g.text();
        }
        // The scrollbar: the column inside the right border has cells of another color than the dialog's fill.
        const terminal::Rgb fill = g.at(left + 1, top + 1).bg;
        int bar = 0;
        for (int y = top + 1; y < bottom; ++y)
            bar += g.at(right - 1, y).bg != fill ? 1 : 0;
        EXPECT_GT(bar, 0) << when << "\n" << g.text();
    };
    expectBorders("at the top");
    EXPECT_FALSE(app.grid().text().contains("Line 30")) << app.grid().text();
    terminal::play(app, "move:25,8 wheel:-40");
    expectBorders("scrolled down");
    EXPECT_TRUE(app.grid().text().contains("Line 30")) << app.grid().text();
}

// The tall Dialog's layout settles: after the frames it takes, a frame places everything by the sizes it has (a size
// measured against one width and laid out against another was stale on every frame, and logged after a few).
TEST(TerminalDialog, ScrollingContentSettles) {
    const std::filesystem::path folder = std::filesystem::path{testing::TempDir()} / "imlui_terminal_settling_dialog";
    std::filesystem::create_directories(folder);
    std::ofstream{folder / "main.lua"} << R"(local lines = {}
        for i = 1, 30 do lines[i] = Text { "Line " .. i } end
        return ApplicationWindow {
            padding = 0, scrollable = false,
            Dialog { title = "Tall", open = true, spacing = 0, actions = { Button { "OK" } }, table.unpack(lines) } })";
    terminal::App app{folder, 50, 16};
    for (int i = 0; i < 30; ++i)
        app.frame(0.016f);
    const std::uint64_t stale = imlui::layout::staleCount();
    for (int i = 0; i < 3; ++i)
        app.frame(0.016f);
    EXPECT_EQ(imlui::layout::staleCount(), stale) << app.grid().text();
}

// The success and warning roles in the terminal's palette (green and yellow, as error is its red), each readable on
// the surface and under its on-color.
TEST(TerminalDesign, HasSuccessAndWarningInItsPalette) {
    for (const bool dark : {false, true}) {
        const imlui::Scheme s = imlui::themeFor("terminal", dark).scheme;
        EXPECT_EQ(imlui::toHex(s.success), dark ? "#9ECE6A" : "#33691E");
        EXPECT_EQ(imlui::toHex(s.warning), dark ? "#E0AF68" : "#8A5300");
        for (const auto& [base, on] :
             {std::pair{s.success, s.onSuccess}, std::pair{s.warning, s.onWarning}, std::pair{s.error, s.onError},
              std::pair{s.surface, s.success}, std::pair{s.surface, s.warning},
              std::pair{s.successContainer, s.onSuccessContainer}, std::pair{s.warningContainer, s.onWarningContainer}})
            EXPECT_GE(imlui::contrastRatio(base, on), 4.5f) << imlui::toHex(on) << " on " << imlui::toHex(base);
    }
}

// The fills an app's own feature look draws a hover and a press with (the neutral looks) are Material's state layer, as
// in the design the terminal's is built on: onSurface at the theme's hoverOpacity and pressedOpacity.
TEST(TerminalDesign, ItsHoverAndPressedFillsFollowTheStateLayerOpacities) {
    imlui::Theme t = imlui::themeFor("terminal", true);
    imlui::SkinTokens k = imlui::designTokens(t);
    EXPECT_EQ(k.hoverFill, t.scheme.onSurface.withAlpha(0.08f));
    EXPECT_EQ(k.pressedFill.withAlpha(1.0f), t.scheme.onSurface);
    EXPECT_NEAR(k.pressedFill.a, 25.0f / 255.0f, 1e-6f); // 1.25 x the hover's 20/255, as Material's
    t.tokens = {{.name = "hoverOpacity", .value = 0.2f}, {.name = "pressedOpacity", .value = 0.3f}};
    k = imlui::designTokens(t);
    EXPECT_EQ(k.hoverFill, t.scheme.onSurface.withAlpha(0.2f));
    EXPECT_NEAR(k.pressedFill.a, 0.3f, 1e-5f); // 1.5 x the hover's 51/255
    EXPECT_FLOAT_EQ(k.controlHeight, 16.0f);   // still in cells
    EXPECT_FLOAT_EQ(k.overlayRadius, 0.0f);
}

// A snackbar's bar is in its intent's color: error red, success green, warning yellow, info the accent.
TEST(TerminalSnackbar, TheBarIsTheIntentsColor) {
    for (const auto& [intent, color] :
         {std::pair{"success", terminal::Rgb{0x9E, 0xCE, 0x6A}}, std::pair{"warning", terminal::Rgb{0xE0, 0xAF, 0x68}},
          std::pair{"error", terminal::Rgb{0xF7, 0x76, 0x8E}}, std::pair{"info", accent}}) {
        const std::filesystem::path folder =
            std::filesystem::path{testing::TempDir()} / (std::string{"imlui_terminal_snackbar_"} + intent);
        std::filesystem::create_directories(folder);
        std::ofstream{folder / "main.lua"} << std::format(R"(ui.snackbar("Saved", {{ intent = "{}" }})
            return ApplicationWindow {{ padding = 0, scrollable = false, Text {{ "page" }} }})",
                                                          intent);
        terminal::App app{folder, 40, 6};
        const std::string shown = shownBy(app);
        const terminal::Grid& g = app.grid();
        int bars = 0;
        for (int y = 0; y < g.rows(); ++y)
            for (int x = 0; x < g.columns(); ++x)
                if (g.at(x, y).ch == U'▌') {
                    ++bars;
                    EXPECT_EQ(g.at(x, y).fg, color) << intent << "\n" << shown;
                }
        EXPECT_EQ(bars, 1) << intent << "\n" << shown;
    }
}

/// The rows of `app`'s screen, without the blanks at their ends.
std::vector<std::string> rowsOf(terminal::App& app) {
    std::vector<std::string> out;
    for (const auto line : std::views::split(shownBy(app), '\n'))
        out.emplace_back(std::string_view{line});
    return out;
}

// Wrapped text keeps its `align` on every line, plain and in parts: 10 columns, "one two" then "three four".
TEST(TerminalText, AWrappedTextKeepsItsAlign) {
    terminal::App app = appOf("wrap_align", R"(Column { width = 80, spacing = 0,
        Text { "one two three four", wrap = true, align = "end" },
        Text { spans = { "one ", "two three four" }, wrap = true, align = "end" },
        Text { "one two three four", wrap = true, align = "center" } })");
    const std::vector<std::string> rows = rowsOf(app);
    ASSERT_GE(rows.size(), 6u);
    EXPECT_TRUE(rows[0] == "   one two") << shownBy(app);
    EXPECT_TRUE(rows[1] == "three four") << shownBy(app);
    EXPECT_TRUE(rows[2] == "   one two") << shownBy(app);
    EXPECT_TRUE(rows[3] == "three four") << shownBy(app);
    const std::size_t centered = rows[4].find("one two"); // 1.5 columns in: one or two
    EXPECT_TRUE(centered == 1 || centered == 2) << shownBy(app);
    EXPECT_TRUE(rows[5] == "three four") << shownBy(app);
}

// A field's label longer than the field (12 columns) is cut with an ellipsis within them, the box's columns: nothing of
// it lands beside the field, in each field, required or not. A required one keeps its " *" after the ellipsis.
TEST(TerminalField, ALongLabelStaysWithinTheFieldsColumns) {
    constexpr std::string_view fields[] = {
        "TextField { {} }",
        "TextArea { height = 32, {} }",
        R"(ComboBox { options = { "a", "b" }, value = "a", {} })",
        "SpinBox { value = 3, {} }",
        R"(DatePicker { date = "2026-01-15", {} })",
        R"(TimePicker { time = "09:30", {} })",
        R"(ColorPicker { color = "#336699", {} })",
    };
    int n = 0;
    for (const std::string_view field : fields)
        for (const bool required : {false, true}) {
            const std::string props = std::format(R"(width = 96, label = "A label much longer than the field"{})",
                                                  required ? ", required = true" : "");
            std::string element{field};
            element.replace(element.find("{}"), 2, props);
            terminal::App app = appOf(std::format("long_label_{}", n++), std::format("Row {{ {} }}", element));
            const std::vector<std::string> rows = rowsOf(app);
            ASSERT_FALSE(rows.empty());
            const std::string& label = rows[0];
            EXPECT_TRUE(label.starts_with("A label")) << shownBy(app);
            EXPECT_TRUE(label.ends_with(required ? "… *" : "…")) << shownBy(app);
            const auto columns = std::ranges::count_if(label, [](char c) { return (c & 0xC0) != 0x80; });
            EXPECT_LE(columns, 12) << shownBy(app);
        }
}

// A required field too narrow for even an ellipsis before its " *": the asterisk alone.
TEST(TerminalField, ANarrowRequiredFieldShowsTheAsteriskAlone) {
    terminal::App app =
        appOf("narrow_required", R"(Row { TextField { width = 16, label = "A label", required = true } })");
    const std::vector<std::string> rows = rowsOf(app);
    ASSERT_FALSE(rows.empty());
    EXPECT_TRUE(rows[0] == "*") << shownBy(app);
}

// A part with a background is drawn where its characters are, on that background, with no cell of room around it.
TEST(TerminalText, APartsBackgroundIsUnderItsCharactersAlone) {
    terminal::App app =
        appOf("span_background", R"(Text { spans = { "ab", { "cd", background = "#ff0000" }, "ef" } })");
    EXPECT_TRUE(shownBy(app).starts_with("abcdef\n")) << shownBy(app);
    const terminal::Grid& g = app.grid();
    constexpr terminal::Rgb red{0xFF, 0x00, 0x00};
    EXPECT_NE(g.at(1, 0).bg, red);
    EXPECT_EQ(g.at(2, 0).bg, red);
    EXPECT_EQ(g.at(3, 0).bg, red);
    EXPECT_NE(g.at(4, 0).bg, red);
}

// Its trailing icon as a button: the next Tab stop, three columns in the accent, pressed with Enter.
TEST(TerminalListItem, TrailingButtonTakesTheFocus) {
    terminal::App app = appOf("list_item_trailing", R"(ListItem { "Song", width = 160, trailingIcon = "close",
        supportingText = "none", onClicked = function(self) self.supportingText = "item" end,
        onTrailingClicked = function(self) self.supportingText = "trailing" end })");
    EXPECT_NE(shownBy(app).find("none"), std::string::npos) << shownBy(app);
    const terminal::Grid& g = app.grid();
    terminal::play(app, "Tab");
    EXPECT_EQ(g.at(0, 0).bg, g.at(10, 0).bg);
    const terminal::Rgb focused = g.at(10, 0).bg;
    terminal::play(app, "Enter");
    EXPECT_NE(shownBy(app).find("item"), std::string::npos) << shownBy(app);
    terminal::play(app, "Tab");
    EXPECT_NE(g.at(10, 0).bg, focused);
    for (const int x : {17, 18, 19})
        EXPECT_EQ(g.at(x, 0).bg, focused) << x;
    EXPECT_NE(g.at(18, 0).fg, focused); // the icon shows on it
    terminal::play(app, "Enter");
    EXPECT_NE(shownBy(app).find("trailing"), std::string::npos) << shownBy(app);
}

// It is the part "trailing" of the item, for UI tests: three columns of the row's height (8 x 16dp a cell).
TEST(TerminalListItem, TrailingButtonIsAPart) {
    terminal::App app = appOf("list_item_part", R"(ListItem { "Song", width = 160, trailingIcon = "close",
        supportingText = "none", onTrailingClicked = function() end, onClicked = function(self)
            local r = ui.rectOf(self, "trailing")
            self.supportingText = ("%d %d %d"):format(r.x // 1, r.width // 1, r.height // 1)
        end })");
    EXPECT_NE(shownBy(app).find("none"), std::string::npos) << shownBy(app);
    terminal::play(app, "Tab");
    terminal::play(app, "Enter");
    EXPECT_NE(shownBy(app).find("136 24 32"), std::string::npos) << shownBy(app);
}

// A ListItem's headline and supporting text in parts, as a Text's: a part's background under its characters.
TEST(TerminalListItem, TakesSpans) {
    terminal::App app = appOf("list_item_spans", R"(ListItem { width = 160,
        spans = { "ab", { "cd", background = "#ff0000" } }, supportingSpans = { "under ", { "it", bold = true } } })");
    const std::vector<std::string> rows = rowsOf(app);
    ASSERT_GE(rows.size(), 2u);
    EXPECT_TRUE(rows[0] == " abcd") << shownBy(app);
    EXPECT_TRUE(rows[1] == " under it") << shownBy(app);
    const terminal::Grid& g = app.grid();
    constexpr terminal::Rgb red{0xFF, 0x00, 0x00};
    EXPECT_NE(g.at(2, 0).bg, red);
    EXPECT_EQ(g.at(3, 0).bg, red);
    EXPECT_EQ(g.at(4, 0).bg, red);
    EXPECT_NE(g.at(5, 0).bg, red);
}

} // namespace
