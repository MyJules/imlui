// The table feature's Table beyond plain rows (tests/elements_data_test.cpp has those, in the program with every
// feature): column tables (key, width, align, format, cell),
// sorting, several selected rows, resizing and the rows scrolling under the header, through the headless frame harness.
#include <gtest/gtest.h>

import std;

import imgui;
import imlui.lua.errors;
import imlui.theme.dpi;
import imlui.types.element;
import imlui.types.frame;
import imlui.types.lua_convert;
import imlui.types.script_object;
import imlui.types.type_builder;
import imlui.types.vector_model;
import imlui.features.table.neutral;
import imlui.features.table.table;
import imlui.test.headless_frame;
import imlui.test.last_item_probe;

namespace tabletest {

struct File {
    std::string name;
    double size = 0.0;
    bool operator==(const File&) const = default;
};

} // namespace tabletest

template <>
struct imlui::LuaFields<tabletest::File> {
    static constexpr std::string_view name = "TableTestFile";
    static constexpr std::tuple fields{imlui::field("name", &tabletest::File::name),
                                       imlui::field("size", &tabletest::File::size)};
};

using namespace imlui;
using tabletest::File;

namespace {

using Probe = test::LastItemProbe;

constexpr float headerHeight = 56.0f;
constexpr float rowHeight = 52.0f;

/// A singleton with a C++ list model.
class Disk final : public ScriptObject {
public:
    static void declare(TypeBuilder<Disk>& type) {
        type.property("files", &Disk::files).method("remove", &Disk::remove, {"row"});
    }
    [[nodiscard]] const VectorModel<File>& files() const { return model; }
    void remove(int row) { model.erase(static_cast<std::size_t>(row) - 1); }

    VectorModel<File> model;
};

/// A header cell without a title, sorted by: draws the sort arrow alone, and measures it.
class ArrowProbe final : public Element {
public:
    static void declare(TypeBuilder<ArrowProbe>&) {}
    void render(Frame&) override {
        const ImDrawList* list = ImGui::GetWindowDrawList();
        const int from = list->VtxBuffer.Size;
        table::tableLook().headerCell("", dp(56.0f), {.align = 0.0f, .descending = true});
        float top = std::numeric_limits<float>::max(), bottom = std::numeric_limits<float>::lowest();
        for (int i = from; i < list->VtxBuffer.Size; ++i) {
            top = std::min(top, list->VtxBuffer[i].pos.y);
            bottom = std::max(bottom, list->VtxBuffer[i].pos.y);
        }
        height = bottom - top;
    }
    float height = 0.0f; ///< the arrow's, in pixels
};

class TableTest : public ::testing::Test {
protected:
    void SetUp() override { m_h.registerType<Probe>("Probe"); }
    void TearDown() override {
        EXPECT_TRUE(luaui::errors().empty()) << luaui::errors().front();
        luaui::clearErrors();
    }

    void run(const std::string& code) { ASSERT_EQ(m_h.run(code), ""); }
    void frames(int n = 1) { m_h.renderFrames("root", n); }
    [[nodiscard]] ImVec2 origin() { return m_h.instance<Probe>("root")->min(); }
    /// Clicks on the row shown at `place` (1-based), at `x` from the table's left.
    void clickPlace(int place, float x = 40.0f) {
        const ImVec2 a = origin();
        m_h.click("root", a.x + x, a.y + headerHeight + rowHeight * (static_cast<float>(place) - 0.5f));
    }
    void clickHeader(float x) {
        const ImVec2 a = origin();
        m_h.click("root", a.x + x, a.y + headerHeight * 0.5f);
    }
    /// Holds Ctrl and Shift as given.
    void modifiers(bool ctrl, bool shift) {
        ImGuiIO& io = ImGui::GetIO();
        io.AddKeyEvent(ImGuiMod_Ctrl, ctrl);
        io.AddKeyEvent(ImGuiMod_Shift, shift);
        frames();
    }
    /// A number the Lua expression gives.
    [[nodiscard]] float number(const std::string& expr) {
        const std::string text = m_h.run("error(string.format('%.3f', " + expr + "), 0)");
        float v = std::numeric_limits<float>::quiet_NaN();
        std::from_chars(text.data(), text.data() + text.size(), v);
        return v;
    }
    /// The rows in the order they are shown, by clicking each: `got` is what onRowClicked set.
    [[nodiscard]] std::string shownRows(int count) {
        run("shown = ''");
        for (int place = 1; place <= count; ++place) {
            clickPlace(place);
            run("shown = shown .. got .. ' '");
        }
        const std::string shown = m_h.run("error('=' .. shown, 0)");
        return shown.substr(shown.find('=') + 1);
    }

    Disk m_disk; // outlives the harness, like a host's singleton
    test::HeadlessFrame m_h{test::HeadlessFrame::Options{.builtins = true}};
};

/// `expr` is true in Lua, else the test fails with its values.
#define EXPECT_LUA(expr) EXPECT_EQ(m_h.run("assert(" expr ")"), "")

} // namespace

TEST_F(TableTest, ColumnTablesReadTheirFieldAndFormat) {
    run(R"(
        got, seen = nil, {}
        files = { { name = "b", size = 2048 }, { name = "a", size = 10 } }
        root = Probe { Table { id = "files_", border = false, width = 400, rows = files, columns = {
            "Plain", { title = "Name", key = "name" },
            { title = "Size", key = "size", width = 100, align = "end",
              format = function(v, row) seen[row.name] = v; return v .. " B" end } } } })");
    frames(2);
    EXPECT_EQ(m_h.instance<Table>("files_")->columns(), (std::vector<std::string>{"Plain", "Name", "Size"}));
    EXPECT_LUA("seen.b == 2048 and seen.a == 10");
}

TEST_F(TableTest, WrongColumnsAreReported) {
    run(R"(root = Probe { Table { rows = { { 1 } },
                                  columns = { true, { title = "A", width = "fill", align = "left" } } } })");
    frames(3);
    EXPECT_EQ(luaui::errors().size(), 3u); // once each
    run("root = Probe { Table { rows = {}, columns = 'Name' } }");
    frames(2);
    EXPECT_EQ(luaui::errors().size(), 4u);
    luaui::clearErrors();
}

TEST_F(TableTest, AClickOnAHeaderSortsAndASecondTurnsItAround) {
    run(R"(
        s = state { column = 0, down = false }
        changes = 0
        rows = { { "pear", 10 }, { "Apple", 9 }, { "fig" }, { "cherry", 100 } }
        root = Probe { Table { columns = { "Name", "N" }, rows = rows, border = false, width = 400, sortable = true,
                               sortColumn = bind(s, "column"), sortDescending = bind(s, "down"),
                               onSortColumnChanged = function() changes = changes + 1 end,
                               onRowClicked = function(_, row) got = row end } })");
    frames(2);
    EXPECT_EQ(shownRows(4), "1 2 3 4 ");
    clickHeader(40.0f);
    EXPECT_LUA("s.column == 1 and s.down == false");
    EXPECT_EQ(shownRows(4), "2 4 3 1 "); // without case: Apple, cherry, fig, pear
    clickHeader(40.0f);
    EXPECT_LUA("s.column == 1 and s.down == true");
    EXPECT_EQ(shownRows(4), "1 3 4 2 ");
    clickHeader(300.0f); // numbers by value, and the row without one last
    EXPECT_LUA("s.column == 2 and s.down == false");
    EXPECT_EQ(shownRows(4), "2 1 4 3 ");
    clickHeader(300.0f);
    EXPECT_EQ(shownRows(4), "4 1 2 3 ");
    EXPECT_LUA("changes == 2");
    EXPECT_LUA("rows[1][1] == 'pear' and rows[4][1] == 'cherry'"); // the rows themselves stay as they are
    run("s.column = 0");
    frames();
    EXPECT_EQ(shownRows(4), "1 2 3 4 ");
}

TEST_F(TableTest, OnlySortableHeadersSort) {
    run(R"(
        root = Probe { Table { id = "t", columns = { { title = "A", sortable = false }, "B" }, rows = { { 2, 1 } },
                               border = false, width = 400, sortable = true } })");
    frames(2);
    clickHeader(40.0f);
    EXPECT_LUA("t.sortColumn == 0 or t.sortColumn == nil");
    clickHeader(300.0f);
    EXPECT_LUA("t.sortColumn == 2");
    run("t.sortable = false");
    frames();
    clickHeader(300.0f);
    EXPECT_LUA("not t.sortDescending");
}

// An edit in place, another list and an added row all move the rows; equal rows keep their own order.
TEST_F(TableTest, TheOrderFollowsTheRows) {
    run(R"(
        rows = { { 3 }, { 1 }, { 1 }, { 2 } }
        root = Probe { Table { id = "t", columns = { "N" }, rows = function() return rows end, sortColumn = 1,
                               border = false, width = 400, onRowClicked = function(_, row) got = row end } })");
    frames(2);
    EXPECT_EQ(shownRows(4), "2 3 4 1 ");
    run("t.sortDescending = true");
    frames();
    EXPECT_EQ(shownRows(4), "1 4 2 3 ");
    run("t.sortDescending = false; rows[1][1] = 0");
    frames();
    EXPECT_EQ(shownRows(4), "1 2 3 4 ");
    run("rows = { { 5 }, { 4 }, { 3 }, { 2 } }");
    frames();
    EXPECT_EQ(shownRows(4), "4 3 2 1 ");
    run("rows[5] = { 3.5 }");
    frames();
    EXPECT_EQ(shownRows(5), "4 3 5 2 1 ");
    run("rows = {}");
    frames();
}

TEST_F(TableTest, TextSortsWithoutCaseBeyondAscii) {
    run(R"(
        rows = { { "вода" }, { "Гора" }, { "Абрикос" }, { "école" }, { "École" } }
        root = Probe { Table { columns = { "N" }, rows = rows, sortColumn = 1, border = false, width = 400,
                               onRowClicked = function(_, row) got = row end } })");
    frames(2);
    EXPECT_EQ(shownRows(5), "4 5 3 1 2 ");
}

TEST_F(TableTest, MultipleSelectionTakesCtrlShiftAndCtrlA) {
    run(R"(
        s = state { picked = {} }
        function picked() return table.concat(s.picked, " ") end
        root = Probe { Table { id = "t", columns = { "N" }, rows = { { 5 }, { 4 }, { 3 }, { 2 }, { 1 } },
                               selection = "multiple", selectedRows = bind(s, "picked"),
                               border = false, width = 400 } })");
    frames(2);
    clickPlace(2);
    EXPECT_LUA("picked() == '2', picked()");
    modifiers(true, false);
    clickPlace(4);
    EXPECT_LUA("picked() == '2 4', picked()");
    clickPlace(2);
    EXPECT_LUA("picked() == '4', picked()");
    modifiers(false, true);
    clickPlace(5); // from the last row clicked without Shift
    EXPECT_LUA("picked() == '2 3 4 5', picked()");
    clickPlace(1);
    EXPECT_LUA("picked() == '1 2', picked()");
    modifiers(false, false);
    clickPlace(3);
    EXPECT_LUA("picked() == '3' and t.currentRow == 3, picked()");
    // Ctrl+A, with the focus on a row.
    ImGuiIO& io = ImGui::GetIO();
    modifiers(true, false);
    io.AddKeyEvent(ImGuiKey_A, true);
    frames();
    io.AddKeyEvent(ImGuiKey_A, false);
    modifiers(false, false);
    EXPECT_LUA("picked() == '1 2 3 4 5', picked()");
    run("s.picked = { 4, 1, 4 }");
    frames();
    EXPECT_EQ(m_h.instance<Table>("t")->selectedRows(), (std::vector<int>{1, 4}));
}

// Ctrl+A is the table's while a row's focus ring shows, a Shortcut's after a click: never both. So are Space and Enter
// with Ctrl and Shift, which select as a click with them does.
TEST_F(TableTest, KeepsItsKeysWhileARowsRingShows) {
    run(R"(
        s = state { picked = {} }
        fired = {}
        local function on(name) return function() fired[#fired + 1] = name end end
        function picked() return table.concat(s.picked, " ") .. "|" .. table.concat(fired, " ") end
        root = Column { spacing = 0,
            Probe { id = "p", Table { columns = { "N" }, rows = { { 1 }, { 2 }, { 3 } }, selection = "multiple",
                                      selectedRows = bind(s, "picked"), border = false, width = 400 } },
            Shortcut { "Ctrl+A", onActivated = on("all") },
            Shortcut { "A", onActivated = on("a") },
            Shortcut { "Shift+Space", onActivated = on("range") },
            Shortcut { "Ctrl+Space", onActivated = on("toggle") },
        })");
    frames(2);
    const auto press = [&](ImGuiKeyChord mods, ImGuiKey key) {
        ImGuiIO& io = ImGui::GetIO();
        for (const bool down : {true, false}) {
            if (mods != 0) io.AddKeyEvent(static_cast<ImGuiKey>(mods), down);
            io.AddKeyEvent(key, down);
            frames(2);
        }
    };
    const ImVec2 a = m_h.instance<Probe>("p")->min();
    const auto clickRow = [&](int row) {
        m_h.click("root", a.x + 40.0f, a.y + headerHeight + rowHeight * (static_cast<float>(row) - 0.5f));
        frames();
    };
    clickRow(1);
    press(ImGuiMod_Ctrl, ImGuiKey_A);
    EXPECT_LUA("picked() == '1|all', picked()");
    press(ImGuiMod_Shift, ImGuiKey_Space);
    EXPECT_LUA("picked() == '1|all range', picked()");
    ImGui::SetNavCursorVisible(true); // as after Tab or an arrow key
    frames(2);
    run("fired = {}");
    press(ImGuiMod_Ctrl, ImGuiKey_A);
    EXPECT_LUA("picked() == '1 2 3|', picked()");
    press(0, ImGuiKey_A); // no key of the table's
    EXPECT_LUA("picked() == '1 2 3|a', picked()");
    press(ImGuiMod_Ctrl, ImGuiKey_Space);
    EXPECT_LUA("picked() == '2 3|a', picked()");
    press(0, ImGuiKey_DownArrow);
    press(ImGuiMod_Shift, ImGuiKey_Space);
    EXPECT_LUA("picked() == '1 2|a', picked()");
}

// On the very frames the ring comes, Ctrl+A goes to one of the two, never to both or to none.
TEST_F(TableTest, CtrlAAsTheRingComesGoesToOne) {
    for (int wait = 0; wait < 4; ++wait) {
        run(R"(
            root = nil; collectgarbage()
            s = state { picked = {} }
            fired = 0
            root = Column { spacing = 0,
                Probe { id = "p", Table { columns = { "N" }, rows = { { 1 }, { 2 } }, selection = "multiple",
                                          selectedRows = bind(s, "picked"), border = false, width = 400 } },
                Shortcut { "Ctrl+A", onActivated = function() fired = fired + 1 end },
            })");
        frames(2);
        const ImVec2 a = m_h.instance<Probe>("p")->min();
        m_h.click("root", a.x + 40.0f, a.y + headerHeight + rowHeight * 0.5f);
        frames(2);
        ImGui::SetNavCursorVisible(true);
        if (wait > 0) frames(wait);
        ImGuiIO& io = ImGui::GetIO();
        io.AddKeyEvent(ImGuiMod_Ctrl, true);
        io.AddKeyEvent(ImGuiKey_A, true);
        frames();
        io.AddKeyEvent(ImGuiKey_A, false);
        io.AddKeyEvent(ImGuiMod_Ctrl, false);
        frames(2);
        EXPECT_LUA("fired + #s.picked - 1 == 1, fired .. ' ' .. #s.picked");
    }
}

// A Shift range is the rows between as they are shown; the selection holds their indices in `rows`.
TEST_F(TableTest, ARangeFollowsTheSortedOrder) {
    run(R"(
        s = state { picked = {} }
        root = Probe { Table { columns = { "N" }, rows = { { 3 }, { 1 }, { 4 }, { 2 } }, sortColumn = 1, width = 400,
                               selection = "multiple", selectedRows = bind(s, "picked"), border = false } })");
    frames(2);
    clickPlace(1);
    modifiers(false, true);
    clickPlace(3);
    modifiers(false, false);
    EXPECT_LUA("table.concat(s.picked, ' ') == '1 2 4', table.concat(s.picked, ' ')");
}

TEST_F(TableTest, WithoutSelectionAClickOnlyTells) {
    run(R"(root = Probe { Table { id = "t", columns = { "N" }, rows = { { 1 } }, selection = "none", border = false,
                                  width = 400, onRowClicked = function(_, row) got = row end } })");
    frames(2);
    clickPlace(1);
    EXPECT_LUA("got == 1 and (t.currentRow or 0) == 0");
}

// A Dialog's content is right in its popup, where ImGui's Selectable closes the popup it is clicked in: the dialog
// would open again on the next frame, without its focus.
TEST_F(TableTest, AClickOnARowLeavesTheDialogItIsInOpen) {
    run(R"(s, closed = state { open = true }, 0
           root = Column { Dialog { title = "Files", open = bind(s, "open"),
                                    onOpenChanged = function() closed = closed + 1 end,
               Table { id = "t", columns = { "N" }, rows = { { 1 }, { 2 } }, border = false, width = 300,
                       onRowClicked = function(_, row) got = row end } } })");
    frames(5);
    const ImGuiContext& g = *ImGui::GetCurrentContext();
    ASSERT_EQ(g.OpenPopupStack.Size, 1);
    const int opened = g.OpenPopupStack.Data[0].OpenFrameCount;
    run("at = ui.rectOf('t')");
    const ImVec2 at{number("at.x"), number("at.y")};
    m_h.click("root", at.x + 40.0f, at.y + headerHeight + rowHeight * 1.5f);
    frames(3);
    EXPECT_LUA("got == 2 and t.currentRow == 2 and s.open and closed == 0");
    ASSERT_EQ(g.OpenPopupStack.Size, 1);
    EXPECT_EQ(g.OpenPopupStack.Data[0].OpenFrameCount, opened); // the same popup, not opened again
}

TEST_F(TableTest, CellsHoldElements) {
    run(R"(
        files = { { name = "b" }, { name = "a" }, { name = "c" } }
        removed, built, got = nil, 0, nil
        root = Probe { Table { id = "t", border = false, width = 400, rows = files, sortable = true,
            onRowClicked = function(_, row) got = row end,
            columns = { { title = "Name", key = "name" },
                        { title = "", width = 120, sortable = false, align = "end", cell = function(row, index, ids)
                            built = built + 1
                            return Button { id = "remove", text = "X", width = 60, height = 32,
                                            onClicked = function() removed = row.name .. index end }
                        end } } } })");
    frames(3);
    EXPECT_LUA("built == 3, built");
    EXPECT_NEAR(m_h.instance<Probe>("root")->size().y, headerHeight + 3 * rowHeight, 2.0f);
    // At the column's end; the button takes the click, not the row.
    clickPlace(2, 400.0f - 16.0f - 30.0f);
    EXPECT_LUA("removed == 'a2' and got == nil, removed");
    clickPlace(2, 400.0f - 16.0f - 90.0f); // beside it: the row
    EXPECT_LUA("got == 2");
    // Sorted, the rows keep their cells.
    run("t.sortColumn = 1");
    frames(2);
    clickPlace(1, 400.0f - 16.0f - 30.0f);
    EXPECT_LUA("removed == 'a2' and built == 3, removed");
    // Other columns: the cells are built again.
    run("t.columns = { { title = 'Other', cell = function(row) built = built + 1; return Text { row.name } end } }");
    frames(2);
    EXPECT_LUA("built == 6, built");
}

TEST_F(TableTest, ACellThatIsntAnElementIsReported) {
    run("root = Probe { Table { rows = { { 1 } }, columns = { { title = 'A', cell = function() return 'x' end } } } }");
    frames(3);
    ASSERT_FALSE(luaui::errors().empty());
    EXPECT_NE(luaui::errors().front().find("columns[1].cell must return an element"), std::string::npos)
        << luaui::errors().front();
    luaui::clearErrors();
}

// A cell in the last of many columns, the others without one: the row's Row links it (its parent), as every cell. The
// columns without a cell are `false` in the Row, not holes: past 16 holes the Row's children stopped at the border `#`
// picks, and the cell got no parent (a Timer in it wasn't dropped with the row, a UI test's walk didn't find it).
TEST_F(TableTest, ACellAfterManyColumnsWithoutOneHasItsRowAsParent) {
    run(R"(
        local columns = {}
        for i = 1, 30 do columns[i] = { title = "C" .. i, key = "v" } end
        cellEl = nil
        columns[30].cell = function() cellEl = Text { "last" }; return cellEl end
        root = Probe { Table { border = false, width = 2000, rows = { { v = 1 } }, columns = columns } })");
    frames(3);
    EXPECT_LUA("cellEl ~= nil and cellEl.parent ~= nil and cellEl.parent.__type == 'Row', tostring(cellEl.parent)");
    EXPECT_LUA("cellEl.parent[30] == cellEl and cellEl.parent[1] == false");
}

// A cell may return nil for a row, an If (its children show), and a hidden element.
TEST_F(TableTest, EmptyInlineAndHiddenCells) {
    run(R"(
        clicked = 0
        root = Probe { Table { border = false, width = 400, rows = { { 1 }, { 2 }, { 3 } }, columns = {
            { title = "A", cell = function(row, i)
                if i == 1 then return nil end
                if i == 2 then return Text { "hidden", visible = false } end
                return If { condition = true, Button { "Go", width = 80, height = 32,
                                                       onClicked = function() clicked = clicked + 1 end } }
            end } } } })");
    frames(3);
    EXPECT_NEAR(m_h.instance<Probe>("root")->size().y, headerHeight + 3 * rowHeight, 2.0f);
    clickPlace(3, 50.0f);
    EXPECT_LUA("clicked == 1, clicked");
}

// Only the rows in view get their cells built, and an element taller than its row doesn't change the rows' places.
TEST_F(TableTest, CellsAreBuiltInViewOnly) {
    run(R"(
        built = 0
        rows = {}
        for i = 1, 5000 do rows[i] = { i } end
        root = Probe { Table { id = "t", width = 400, height = 300, border = false, rows = rows, columns = {
            { title = "A", cell = function(row) built = built + 1; return Rectangle { width = 20, height = 90 } end } },
            onRowClicked = function(_, row) got = row end } })");
    frames(3);
    EXPECT_LUA("built > 0 and built < 20, built");
    clickPlace(4);
    EXPECT_LUA("got == 4, got");
}

// With a `height`, the table is that tall and the header stays while the rows scroll under it.
TEST_F(TableTest, RowsScrollUnderTheHeader) {
    for (const char* border : {"false", "true"}) {
        SCOPED_TRACE(border);
        run(std::string{R"(
            rows = {}
            for i = 1, 100 do rows[i] = { i } end
            got = nil
            root = Probe { Table { columns = { "N" }, rows = rows, width = 400, height = 300, sortable = true,
                                   onRowClicked = function(_, row) got = row end, border = )"} +
            border + " } }");
        frames(3);
        EXPECT_NEAR(m_h.instance<Probe>("root")->size().y, 300.0f, 1.0f);
        const ImVec2 a = origin();
        ImGuiIO& io = ImGui::GetIO();
        io.AddMousePosEvent(a.x + 100.0f, a.y + 200.0f);
        frames();
        io.AddMouseWheelEvent(0.0f, -10.0f);
        frames(30);
        clickPlace(2);
        EXPECT_LUA("got ~= nil and got > 3, got");
        clickHeader(40.0f); // still there
        EXPECT_LUA("root[1].sortColumn == 1");
    }
}

// The scrollbar is beside the rows only: the header reaches the table's edge, and is clicked there.
TEST_F(TableTest, TheScrollbarStartsBelowTheHeader) {
    run(R"(
        rows = {}
        for i = 1, 100 do rows[i] = { i } end
        root = Probe { Table { columns = { "N" }, rows = rows, width = 400, height = 300, sortable = true,
                               border = false, onRowClicked = function(_, row) got = row end } })");
    frames(3);
    const ImVec2 a = origin();
    const float x = 400.0f - ImGui::GetStyle().ScrollbarSize * 0.5f;
    clickHeader(x);
    EXPECT_LUA("root[1].sortColumn == 1");
    clickPlace(1);
    EXPECT_LUA("got == 1, got"); // the press beside the header didn't scroll
    // Dragged from its top (just below the header) to the end, the last row shows.
    ImGuiIO& io = ImGui::GetIO();
    io.AddMousePosEvent(a.x + x, a.y + headerHeight + 8.0f);
    frames(2);
    io.AddMouseButtonEvent(0, true);
    frames(2);
    io.AddMousePosEvent(a.x + x, a.y + 400.0f);
    frames(3);
    io.AddMouseButtonEvent(0, false);
    frames(2);
    m_h.click("root", a.x + 40.0f, a.y + 290.0f);
    EXPECT_LUA("got == 100, got");
}

TEST_F(TableTest, TheLastHeaderEndsWhereTheTableDoes) {
    run(R"(root = Probe { Table { columns = { "N" }, rows = { { 1 } }, width = 300, sortable = true, border = false } })");
    frames(3);
    clickHeader(340.0f); // beside it
    EXPECT_LUA("(root[1].sortColumn or 0) == 0, tostring(root[1].sortColumn)");
    clickHeader(290.0f);
    EXPECT_LUA("root[1].sortColumn == 1");
}

TEST_F(TableTest, AFingerScrollsTheRowsAndItsTapsAddToTheSelection) {
    run(R"(
        rows = {}
        for i = 1, 100 do rows[i] = { i } end
        s = state { picked = {} }
        root = Probe { Table { columns = { "N" }, rows = rows, width = 400, height = 300, border = false,
                               selection = "multiple", selectedRows = bind(s, "picked") } })");
    frames(3);
    const ImVec2 a = origin();
    const auto finger = [&](const char* phase, float y) {
        run(std::format("ui.native.injectTouch(1, '{}', {}, {})", phase, a.x + 100.0f, a.y + y));
        frames();
    };
    for (const float y : {80.0f, 130.0f}) { // rows 1 and 2
        finger("down", y);
        finger("up", y);
        frames(2);
    }
    EXPECT_LUA("table.concat(s.picked, ' ') == '1 2', table.concat(s.picked, ' ')");
    finger("down", 280.0f);
    for (float y = 270.0f; y >= 80.0f; y -= 20.0f)
        finger("move", y);
    frames(20); // held still: no fling
    finger("up", 80.0f);
    frames(5);
    EXPECT_LUA("table.concat(s.picked, ' ') == '1 2', table.concat(s.picked, ' ')"); // a drag isn't a tap
    finger("down", 80.0f);
    finger("up", 80.0f);
    frames(2);
    EXPECT_LUA("#s.picked == 3 and s.picked[3] > 3, table.concat(s.picked, ' ')");
}

TEST_F(TableTest, ResizableColumnsFollowADrag) {
    run(R"(
        local function cell() return function() return Rectangle { height = 10, width = "fill" } end end
        root = Probe { Table { id = "t", width = 400, outlined = false, resizable = true, rows = { { 1 } }, columns = {
            { title = "A", width = 100, cell = cell "A" }, { title = "B", cell = cell "B" } } } })");
    frames(3);
    const ImVec2 a = origin();
    ImGuiIO& io = ImGui::GetIO();
    const auto width = [&] {
        const ImGuiTable* table = nullptr;
        ImGuiContext& g = *ImGui::GetCurrentContext();
        for (int i = 0; i < g.Tables.GetMapSize(); ++i)
            if (const ImGuiTable* t = g.Tables.TryGetMapData(i)) table = t;
        return table ? table->Columns[0].WidthGiven : 0.0f;
    };
    EXPECT_NEAR(width(), 100.0f, 1.0f);
    const ImGuiTable* table = ImGui::GetCurrentContext()->Tables.TryGetMapData(0);
    ASSERT_NE(table, nullptr);
    const float edge = table->Columns[0].MaxX;
    io.AddMousePosEvent(edge, a.y + 20.0f);
    frames(2);
    io.AddMouseButtonEvent(0, true);
    frames(2);
    io.AddMousePosEvent(edge + 60.0f, a.y + 20.0f);
    frames(2);
    io.AddMouseButtonEvent(0, false);
    frames(2);
    EXPECT_NEAR(width(), 160.0f, 3.0f);
    frames(5);
    EXPECT_NEAR(width(), 160.0f, 3.0f); // it stays
    run("t.columns = { { title = 'A', width = 80 }, 'B' }");
    frames(3);
    EXPECT_NEAR(width(), 80.0f, 1.0f); // another width from the script
}

TEST_F(TableTest, RowsFromACppModel) {
    m_h.types().registerSingleton("disk", m_disk);
    m_disk.model.replace({{"b", 2.0}, {"c", 1.0}, {"a", 3.0}});
    run(R"(root = Probe { Table { id = "t", width = 400, border = false, rows = disk.files, sortColumn = 1,
                                  columns = { { title = "Name", key = "name" }, { title = "Size", key = "size" } },
                                  onRowClicked = function(_, row) got = row end } })");
    frames(2);
    EXPECT_EQ(shownRows(3), "3 1 2 ");
    run("t.sortColumn = 2");
    frames();
    EXPECT_EQ(shownRows(3), "2 1 3 ");
    m_disk.model.set(0, {"b", 0.5});
    frames();
    EXPECT_EQ(shownRows(3), "1 2 3 ");
}

// A row doesn't move away while a control in it is in use, though its value changes: only once that ends.
TEST_F(TableTest, TheOrderStaysWhileACellIsEdited) {
    run(R"(
        rows = { { name = "" }, { name = "c" }, { name = "d" } }
        root = Probe { Table { width = 400, border = false, rows = rows, sortColumn = 1, columns = {
            { title = "Name", key = "name", width = 200 },
            { title = "Edit", cell = function(row)
                return TextField { text = bind(row, "name"), width = 120, height = 40 } end } },
            onRowClicked = function(_, row) got = row end } })");
    frames(3);
    clickPlace(1, 270.0f); // into the first row's field
    ImGui::GetIO().AddInputCharacter('z');
    ImGui::GetIO().AddInputCharacter('z');
    frames(4);
    EXPECT_LUA("rows[1].name == 'zz', rows[1].name"); // it sorts last now
    ImGui::GetIO().AddInputCharacter('y');
    frames(3);
    EXPECT_LUA("rows[1].name == 'zzy', rows[1].name"); // still typed into
    clickPlace(1, 270.0f);
    EXPECT_LUA("rows[1].name == 'zzy' and got == nil, got"); // the field is still in the first place
    clickPlace(2, 40.0f);                                    // ends it
    frames(3);
    EXPECT_EQ(shownRows(3), "2 3 1 ");
}

// A column without a title is the same column on the next read of a `columns` function, though its table is a new one:
// its cells are kept. A list of other columns given instead of a function builds them again.
TEST_F(TableTest, AnUntitledColumnOfAFunctionKeepsItsCells) {
    run(R"(
        built = 0
        local function cell(row) built = built + 1; return Text { row.name } end
        root = Probe { Table { id = "t", border = false, width = 400, rows = { { name = "a" }, { name = "b" } },
            columns = function() return { { key = "name" }, { width = 72, cell = cell } } end } })");
    frames(5);
    EXPECT_LUA("built == 2, built");
    run(R"(
        t.columns = { { cell = function() built = built + 1; return nil end } }
        s = state { columns = { { cell = function() return nil end } } })");
    frames(3);
    EXPECT_LUA("built == 4, built");
    run("t.columns = { { cell = function() built = built + 1; return nil end } }");
    frames(3);
    EXPECT_LUA("built == 6, built");
    run("t.columns = bind(s, 'columns')");
    frames(3);
    run("s.columns = { { cell = function() built = built + 1; return nil end } }");
    frames(3);
    EXPECT_LUA("built == 8, built");
}

// The delete button of docs/elements.md: the row is gone while the rows after it render, which are read by their old
// count. Nothing is reported, and the next frame shows the rows left, sorted or not.
TEST_F(TableTest, ACellsHandlerMayRemoveItsRow) {
    m_h.types().registerSingleton("disk", m_disk);
    for (const char* rows : {"files", "disk.files"})
        for (const char* sort : {"0", "1"}) {
            SCOPED_TRACE(std::string{rows} + ", sortColumn " + sort);
            m_disk.model.replace({{"c", 1.0}, {"b", 2.0}, {"a", 3.0}});
            run(std::format(R"(
                files = {{ {{ name = "c" }}, {{ name = "b" }}, {{ name = "a" }} }}
                local list = {}
                removed = ""
                root = Probe {{ Table {{ border = false, width = 400, rows = list, sortColumn = {},
                    onRowClicked = function(_, row) got = row end,
                    columns = {{ {{ title = "Name", key = "name" }},
                                {{ width = 120, align = "end", cell = function(row)
                                    return Button {{ text = "X", width = 60, height = 32, onClicked = function()
                                        removed = removed .. row.name
                                        for i = 1, #list do
                                            if list[i].name == row.name then
                                                if list == files then table.remove(files, i) else disk:remove(i) end
                                                return
                                            end
                                        end
                                    end }}
                                end }} }} }} }})",
                            rows, sort));
            frames(3);
            clickPlace(1, 400.0f - 16.0f - 30.0f);
            EXPECT_TRUE(luaui::errors().empty()) << luaui::errors().front();
            frames(2);
            EXPECT_NEAR(m_h.instance<Probe>("root")->size().y, headerHeight + 2 * rowHeight, 2.0f);
            EXPECT_EQ(shownRows(2), sort[0] == '1' ? "2 1 " : "1 2 ");
            clickPlace(1, 400.0f - 16.0f - 30.0f);
            clickPlace(1, 400.0f - 16.0f - 30.0f); // the last one
            frames(2);
            if (sort[0] == '1')
                EXPECT_LUA("removed == 'abc', removed");
            else
                EXPECT_LUA("removed == 'cba', removed");
            EXPECT_NEAR(m_h.instance<Probe>("root")->size().y, headerHeight, 2.0f);
            EXPECT_TRUE(luaui::errors().empty()) << luaui::errors().front();
            luaui::clearErrors();
        }
}

// A row that isn't a table is still reported when a handler removed another one on the same frame.
TEST_F(TableTest, AWrongRowIsReportedAlsoAfterARemoval) {
    run(R"(
        rows = { { 1 }, { 2 }, false, { 4 } }
        go = false
        root = Probe { Table { border = false, width = 400, rows = rows, columns = { { title = "N",
            format = function(v) if go then go = false; table.remove(rows) end return v end } } } })");
    frames(2);
    ASSERT_EQ(luaui::errors().size(), 1u);
    luaui::clearErrors();
    run("go = true");
    frames();
    ASSERT_EQ(luaui::errors().size(), 1u);
    EXPECT_NE(luaui::errors()[0].find("rows[3] is not a list of cells"), std::string::npos) << luaui::errors()[0];
    luaui::clearErrors();
}

// Rows removed on the frame of a click, after it was seen: what is gone is neither clicked nor selected.
TEST_F(TableTest, ARowRemovedOnTheFrameOfItsClickIsntSelected) {
    run(R"(
        rows = { { 1 }, { 2 }, { 3 } }
        go, got = false, nil
        s = state { picked = {} }
        root = Probe { Table { id = "t", border = false, width = 400, rows = rows, selection = "multiple",
            selectedRows = bind(s, "picked"), onRowClicked = function(_, row) got = row end,
            columns = { { title = "N",
                format = function(v) if go and v == 1 then go = false; table.remove(rows) end return v end } } } })");
    frames(2);
    const ImVec2 a = origin();
    ImGuiIO& io = ImGui::GetIO();
    io.AddMousePosEvent(a.x + 40.0f, a.y + headerHeight + rowHeight * 2.5f);
    frames(2);
    io.AddMouseButtonEvent(0, true);
    frames(2);
    run("go = true");
    io.AddMouseButtonEvent(0, false);
    frames();
    EXPECT_LUA("#rows == 2 and got == nil and #s.picked == 0 and (t.currentRow or 0) == 0, got");
    // Ctrl+A takes the rows that are left.
    clickPlace(1);
    modifiers(true, false);
    run("go = true");
    io.AddKeyEvent(ImGuiKey_A, true);
    frames();
    io.AddKeyEvent(ImGuiKey_A, false);
    modifiers(false, false);
    EXPECT_LUA("#rows == 1 and table.concat(s.picked, ' ') == '1', table.concat(s.picked, ' ')");
}

// Beyond 4096 rows the order is checked only for another list. One made where a collected one was is another list too,
// though it has the same address.
TEST_F(TableTest, AListAtACollectedOnesAddressIsSorted) {
    run(R"(
        function make(sign)
            local list = {}
            for i = 1, 5000 do list[i] = { sign * i } end
            return list
        end
        current = make(1)
        root = Probe { Table { border = false, width = 400, height = 300, columns = { "N" }, sortColumn = 1,
                               rows = function() return current end,
                               onRowClicked = function(_, row) got = row end } })");
    frames(2);
    clickPlace(1);
    EXPECT_LUA("got == 1, got");
    run(R"(
        local rows = make(-1)
        local old = string.format("%p", current)
        local others = {}
        for i = 1, 20000 do others[i] = false end
        reused = false
        current = nil
        collectgarbage()
        collectgarbage("stop")
        for i = 1, 20000 do others[i] = {} end -- nothing else is allocated that could take the address
        for _, list in ipairs(others) do
            if string.format("%p", list) == old then
                for k = 1, #rows do list[k] = rows[k] end
                current, reused = list, true
                break
            end
        end
        collectgarbage("restart"))");
    if (m_h.run("assert(reused)") != "") {
        run("current = {}");
        GTEST_SKIP() << "the allocator didn't use the address again";
    }
    frames();
    clickPlace(1);
    EXPECT_LUA("got == 5000, got");
    // The table doesn't keep a list the app let go of.
    run(R"(
        local weak = setmetatable({ current }, { __mode = "v" })
        current = nil
        collectgarbage()
        collectgarbage()
        gone = weak[1] == nil)");
    EXPECT_LUA("gone");
}

// The sort arrow is 16dp at every scale (it was scaled twice).
TEST_F(TableTest, TheSortArrowScalesOnce) {
    m_h.registerType<ArrowProbe>("ArrowProbe");
    run("root = ArrowProbe {}");
    frames(2);
    const float one = m_h.instance<ArrowProbe>("root")->height;
    EXPECT_GT(one, 4.0f);
    EXPECT_LE(one, 16.0f);
    setContentScale(2.0f);
    frames(2);
    const float two = m_h.instance<ArrowProbe>("root")->height;
    setContentScale(1.0f);
    EXPECT_NEAR(two, 2.0f * one, 3.0f);
}
