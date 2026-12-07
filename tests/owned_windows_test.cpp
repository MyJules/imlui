// The child windows of dead elements are deleted (imlui.runtime.owned_windows, imgui::discardWindows): views that build
// their elements again (a Repeater over a new model, a ListView whose rows are regrouped as the window is resized) no
// longer grow ImGui's window list without bound, while a live element keeps its window however long it is hidden.
#include <gtest/gtest.h>

import std;

import lua;
import imgui;
import imlui.lua.errors;
import imlui.runtime.owned_windows;
import imlui.theme.theme;
import imlui.test.headless_frame;

using namespace imlui;

namespace {

class OwnedWindowsTest : public ::testing::Test {
protected:
    void run(std::string_view code) { ASSERT_EQ(m_h.run(code), ""); }
    /// Renders `frames` frames, collecting Lua's garbage before each (the elements a rebuild dropped die).
    void renderCollecting(int frames) {
        for (int i = 0; i < frames; ++i) {
            run("collectgarbage(); collectgarbage()");
            m_h.renderFrame("root");
        }
    }

    test::HeadlessFrame m_h{test::HeadlessFrame::Options{.builtins = true}};
};

/// Begins a frame in the harness's context by hand (for the ImGui-level tests).
void beginFrame() {
    ImGui::GetIO().DeltaTime = 1.0f / 60.0f;
    ImGui::NewFrame();
    ImGui::SetNextWindowPos({0, 0});
    ImGui::SetNextWindowSize({400, 400});
    ImGui::Begin("##host", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoSavedSettings);
}
void endFrame() {
    ImGui::End();
    ImGui::Render();
}

} // namespace

TEST_F(OwnedWindowsTest, ARepeaterRebuildingItsCardsKeepsTheWindowCountBounded) {
    run(R"(
        s = state { gen = 0 }
        root = Column {
            Repeater {
                model = function() local t = {} for i = 1, 8 do t[i] = { s.gen, i } end return t end,
                delegate = function(item) return Card { width = 100, height = 40, Text { tostring(item[2]) } } end,
            },
        })");
    renderCollecting(4);
    const int steady = imgui::windowCount();
    EXPECT_GE(steady, 9); // the host and a window per card
    for (int i = 0; i < 50; ++i) {
        run("s.gen = s.gen + 1"); // new items: every card is built again, with new IDs
        renderCollecting(1);
    }
    renderCollecting(3); // the last cards dropped are no longer drawn: deleted
    EXPECT_LE(imgui::windowCount(), steady + 8) << "the dead cards' windows were kept";
    EXPECT_EQ(windows::pendingCount(), 0U);
    EXPECT_TRUE(luaui::errors().empty());
}

TEST_F(OwnedWindowsTest, AGridRegroupedByItsColumnCountKeepsTheWindowCountBounded) {
    // The imlui steam app's grid: a ListView of rows of cards, the rows regrouped (new row tables, new keys) whenever
    // the column count follows the window's width. Each regrouping builds every card again.
    run(R"(
        s = state { cols = 3 }
        local cache = {}
        local function rows()
            if cache.cols ~= s.cols then
                local list = {}
                for i = 1, 24, s.cols do
                    local row = {}
                    for j = i, math.min(i + s.cols - 1, 24) do row[#row + 1] = j end
                    list[#list + 1] = row
                end
                cache = { cols = s.cols, rows = list }
            end
            return cache.rows
        end
        root = ListView {
            height = 400,
            model = rows,
            key = function(row) return table.concat(row, ",") end,
            delegate = function(row)
                return Row { Repeater { model = row, delegate = function(n)
                    return Card { width = 60, height = 60, ScrollView { height = 20, Text { tostring(n) } } }
                end } }
            end,
        })");
    renderCollecting(4);
    const int steady = imgui::windowCount();
    int most = steady;
    for (int i = 0; i < 120; ++i) {
        run("s.cols = " + std::to_string(2 + (i % 5)));
        renderCollecting(1);
        most = std::max(most, imgui::windowCount());
    }
    renderCollecting(3);
    // Without the deletion: ~2 windows per card for every regrouping (thousands). With it, the windows of the cards in
    // view now and of the ones dropped in the last frames.
    EXPECT_LE(most, 4 * steady);
    EXPECT_LE(imgui::windowCount(), 2 * steady);
    EXPECT_EQ(windows::pendingCount(), 0U);
    EXPECT_TRUE(luaui::errors().empty());
}

TEST_F(OwnedWindowsTest, AHiddenLiveElementKeepsItsWindow) {
    run(R"(
        s = state { shown = true }
        root = Column {
            Column { visible = function() return s.shown end,
                     ScrollView { id = "sv", height = 50, Column { height = 400 } } },
        })");
    renderCollecting(3);
    const int shown = imgui::windowCount();
    run("s.shown = false");
    renderCollecting(20);
    EXPECT_EQ(imgui::windowCount(), shown) << "a live, hidden ScrollView lost its window";
    run("s.shown = true");
    renderCollecting(2);
    EXPECT_EQ(imgui::windowCount(), shown);
}

TEST_F(OwnedWindowsTest, ADeadElementsWindowGoesOnceItIsNoLongerDrawn) {
    run(R"(
        s = state { on = true }
        root = Column { If { condition = function() return s.on end, Card { width = 50, height = 50 } } })");
    renderCollecting(3);
    const int with = imgui::windowCount();
    run("s.on = false"); // If keeps its branch: drop the element itself
    run("root = Column {}");
    renderCollecting(3);
    EXPECT_EQ(imgui::windowCount(), with - 1);
}

// ------------------------------------------------------------------ imgui::discardWindows

TEST_F(OwnedWindowsTest, DiscardDeletesAChildWindowWithTheChildWindowsUnderIt) {
    m_h.start();
    ImGuiID outer = 0;
    ImGuiID inner = 0;
    for (int f = 0; f < 2; ++f) {
        beginFrame();
        ImGui::BeginChild("outer", {100, 100});
        outer = ImGui::GetCurrentWindow()->ID;
        ImGui::BeginChild("inner", {50, 50});
        inner = ImGui::GetCurrentWindow()->ID;
        ImGui::EndChild();
        ImGui::EndChild();
        endFrame();
    }
    ImGuiWindow* host = ImGui::FindWindowByName("##host");
    ASSERT_NE(host, nullptr);
    const int before = imgui::windowCount();

    ImGuiID ids[] = {outer};
    int count = 1;
    EXPECT_EQ(imgui::discardWindows(ids, &count), 0) << "drawn in the last frame: kept";
    EXPECT_EQ(count, 1);

    for (int f = 0; f < 2; ++f) {
        beginFrame(); // no longer submitted
        endFrame();
    }
    EXPECT_EQ(imgui::discardWindows(ids, &count), 2);
    EXPECT_EQ(count, 0);
    EXPECT_EQ(imgui::windowCount(), before - 2);
    EXPECT_EQ(ImGui::FindWindowByID(outer), nullptr);
    EXPECT_EQ(ImGui::FindWindowByID(inner), nullptr);
    for (ImGuiWindow* w : host->DC.ChildWindows)
        EXPECT_NE(w->ID, outer);

    // The host keeps working; the same label makes a new window.
    beginFrame();
    ImGui::BeginChild("outer", {100, 100});
    ImGui::EndChild();
    endFrame();
    EXPECT_NE(ImGui::FindWindowByID(outer), nullptr);
}

TEST_F(OwnedWindowsTest, DiscardKeepsAFocusedWindowUntilFocusMoves) {
    m_h.start();
    ImGuiID child = 0;
    for (int f = 0; f < 2; ++f) {
        beginFrame();
        ImGui::BeginChild("focused", {100, 100});
        child = ImGui::GetCurrentWindow()->ID;
        ImGui::EndChild();
        endFrame();
    }
    for (int f = 0; f < 3; ++f) {
        beginFrame();
        endFrame();
    }
    // Focused (what a click inside it leaves until focus moves on), though no longer drawn.
    ImGuiContext& g = *ImGui::GetCurrentContext();
    g.NavWindow = ImGui::FindWindowByID(child);
    ASSERT_NE(g.NavWindow, nullptr);
    ImGuiID ids[] = {child};
    int count = 1;
    EXPECT_EQ(imgui::discardWindows(ids, &count), 0);
    EXPECT_EQ(count, 1);

    g.NavWindow = ImGui::FindWindowByName("##host");
    EXPECT_EQ(imgui::discardWindows(ids, &count), 1);
    EXPECT_EQ(count, 0);
}

TEST_F(OwnedWindowsTest, DiscardDropsUnknownIdsAndKeepsADrawnTopLevelWindow) {
    m_h.start();
    for (int f = 0; f < 3; ++f) {
        beginFrame();
        endFrame();
    }
    ImGuiWindow* host = ImGui::FindWindowByName("##host");
    ASSERT_NE(host, nullptr);
    ImGuiID ids[] = {host->ID, 12345};
    int count = 2;
    EXPECT_EQ(imgui::discardWindows(ids, &count), 0);
    EXPECT_EQ(count, 1) << "the host is drawn: kept to try again; the unknown ID dropped";
    EXPECT_NE(ImGui::FindWindowByName("##host"), nullptr);
}

TEST_F(OwnedWindowsTest, DiscardDeletesATopLevelWindowAndThePopupOpenedFromIt) {
    m_h.start();
    ImGuiID top = 0;
    ImGuiID popup = 0;
    for (int f = 0; f < 3; ++f) {
        beginFrame();
        endFrame();
        ImGui::GetIO().DeltaTime = 1.0f / 60.0f;
        ImGui::NewFrame();
        ImGui::Begin("top", nullptr, ImGuiWindowFlags_NoSavedSettings);
        top = ImGui::GetCurrentWindow()->ID;
        ImGui::BeginChild("inside", {50, 50});
        ImGui::EndChild();
        if (f == 0) ImGui::OpenPopup("pop");
        if (ImGui::BeginPopup("pop")) {
            popup = ImGui::GetCurrentWindow()->ID;
            if (f == 2) ImGui::CloseCurrentPopup();
            ImGui::EndPopup();
        }
        ImGui::End();
        ImGui::Render();
    }
    for (int f = 0; f < 3; ++f) {
        beginFrame(); // neither is submitted any more
        endFrame();
    }
    ASSERT_NE(popup, 0U);
    const int before = imgui::windowCount();
    ImGuiID ids[] = {top, popup};
    int count = 2;
    EXPECT_EQ(imgui::discardWindows(ids, &count), 3) << "the window, its child window and the popup";
    EXPECT_EQ(count, 0);
    EXPECT_EQ(imgui::windowCount(), before - 3);
    EXPECT_EQ(ImGui::FindWindowByID(top), nullptr);
    EXPECT_EQ(ImGui::FindWindowByID(popup), nullptr);
    beginFrame(); // the context keeps working
    endFrame();
}

// ------------------------------------------------------------------ what dead elements leave in ImGui

namespace {

/// What ImGui keeps by ID, summed over the context.
struct ImGuiState {
    int windows = 0;    ///< g.Windows
    int focusOrder = 0; ///< g.WindowsFocusOrder (root windows)
    int tables = 0;     ///< alive in g.Tables
    int storage = 0;    ///< entries in all windows' state storage
    friend bool operator==(const ImGuiState&, const ImGuiState&) = default;
};

ImGuiState imguiState() {
    const ImGuiContext& g = *ImGui::GetCurrentContext();
    ImGuiState s{g.Windows.Size, g.WindowsFocusOrder.Size, g.Tables.GetAliveCount(), 0};
    for (const ImGuiWindow* w : g.Windows)
        s.storage += w->StateStorage.Data.Size;
    return s;
}

std::string describe(const ImGuiState& s) {
    return std::format("windows {} (roots {}), tables {}, storage entries {}", s.windows, s.focusOrder, s.tables,
                       s.storage);
}

/// A design and an element made again on every generation.
struct Churn {
    const char* design;
    const char* element;
};

class DeadElementStateTest : public ::testing::TestWithParam<Churn> {
protected:
    void TearDown() override {
        setTheme(Theme{});
        applyPendingTheme();
    }
    void run(std::string_view code) { ASSERT_EQ(m_h.run(code), ""); }
    void renderCollecting(int frames) {
        for (int i = 0; i < frames; ++i) {
            run("collectgarbage(); collectgarbage()");
            m_h.renderFrame("root");
        }
    }
    test::HeadlessFrame m_h{test::HeadlessFrame::Options{.builtins = true}};
};

} // namespace

// Four of the element, built again (new instances, new IDs) 40 times: what ImGui keeps for them (their windows,
// popups and Windows, tables, state storage entries) is no more than after the first build. Before: each dead
// TextField, SpinBox, ComboBox, Button with a menu or ColorPicker left a state storage entry in its window (the field's
// focus flag, the anchored popup's slots); each TextArea a child window and an entry; each Table a child window and an
// ImGuiTable; each Grid an ImGuiTable; each Window its top-level window (~9 KB of draw buffers) and its place in the
// focus order; each open Dialog its popup window.
TEST_P(DeadElementStateTest, ElementsBuiltAgainLeaveNothingBehind) {
    const Churn& c = GetParam();
    run(std::format(R"(theme {{ design = "{}" }})", c.design));
    applyPendingTheme();
    run(std::format(R"(
        s = state {{ gen = 0 }}
        root = Column {{
            Repeater {{
                model = function() local t = {{}} for i = 1, 4 do t[i] = {{ s.gen, i }} end return t end,
                delegate = function(item) return {} end,
            }},
        }})",
                    c.element));
    renderCollecting(6);
    const ImGuiState steady = imguiState();
    for (int i = 0; i < 40; ++i) {
        run("s.gen = s.gen + 1");
        renderCollecting(2);
    }
    renderCollecting(4);
    EXPECT_EQ(imguiState(), steady) << "after: " << describe(imguiState()) << "\nbefore: " << describe(steady);
    EXPECT_EQ(windows::pendingCount(), 0U);
    EXPECT_TRUE(luaui::errors().empty());
}

INSTANTIATE_TEST_SUITE_P(
    Elements, DeadElementStateTest,
    ::testing::Values(Churn{"material", R"(TextField { width = 100 })"},
                      Churn{"material", R"(TextField { width = 100, echoMode = "password" })"},
                      Churn{"material", R"(TextArea { height = 60 })"}, Churn{"material", R"(SpinBox { value = 1 })"},
                      Churn{"material", R"(ComboBox { model = { "a", "b" } })"},
                      Churn{"material", R"(Button { "b", menu = Menu { MenuItem { "m" } } })"},
                      Churn{"material", R"(ColorPicker { })"}, Churn{"material", R"(DatePicker { })"},
                      Churn{"material", R"(TimePicker { editable = false })"}, Churn{"material", R"(Calendar { })"},
                      Churn{"material", R"(Table { columns = { "A", "B" }, rows = { { "1", "2" } } })"},
                      Churn{"material", R"(Table { height = 40, outlined = false, columns = { "A" },
                                                   rows = { { "1" }, { "2" }, { "3" }, { "4" } } })"},
                      Churn{"material", R"(Grid { columns = 2, Text { "a" }, Text { "b" } })"},
                      Churn{"material", R"(TreeNode { "t", Text { "x" } })"},
                      Churn{"material", R"(Window { title = "W" .. item[2], Text { "x" } })"},
                      Churn{"material", R"(Dialog { open = true, title = "T", Text { "x" } })"},
                      Churn{"fluent", R"(TextField { width = 100 })"}, Churn{"fluent", R"(TextArea { height = 60 })"},
                      Churn{"fluent", R"(ComboBox { model = { "a", "b" } })"},
                      Churn{"fluent", R"(DatePicker { })"}, Churn{"fluent", R"(TimePicker { })"},
                      Churn{"fluent", R"(Calendar { })"},
                      Churn{"fluent", R"(Button { "b", menu = Menu { MenuItem { "m" } } })"},
                      Churn{"fluent", R"(Table { columns = { "A", "B" }, rows = { { "1", "2" } } })"},
                      Churn{"fluent", R"(Window { title = "W" .. item[2], Text { "x" } })"},
                      Churn{"fluent", R"(Dialog { open = true, title = "T", Text { "x" } })"}));

// The opt-in exception to "a new element never inherits a dead one's state" (architecture.md, Element identity): over
// a hot reload, an element with `keepUiState` and an `id` takes its predecessor's UI state. As values (a scroll offset,
// an open state): the new element makes IDs of its own, and the old one's windows and storage entries go as every dead
// element's do. 40 reloads leave ImGui as the first ones did, and the state is still carried at the end.
TEST(DeadElementStateCarveOutTest, KeptUiStateIsHandedOverAsValues) {
    test::HeadlessFrame h{test::HeadlessFrame::Options{.builtins = true}};
    const std::string script = R"(
        sv = ScrollView { id = "sv", keepUiState = true, height = 60,
                          Repeater { model = 20, delegate = function(_, i) return Text { "r" .. i } end } }
        root = Column {
            sv,
            TreeNode { "t", id = "tree", keepUiState = true, expanded = true, Text { "x" } },
            Repeater { model = 3, delegate = function()
                return ScrollView { id = "row", keepUiState = true, height = 30, Text { "x" }, Text { "y" } } end },
        })";
    const auto reload = [&] {
        ASSERT_EQ(h.reload(script), "");
        for (int i = 0; i < 3; ++i) {
            ASSERT_EQ(h.run("collectgarbage(); collectgarbage()"), "");
            h.renderFrame("root");
        }
    };
    reload();
    ASSERT_EQ(h.run("sv:scrollTo(nil, 30)"), "");
    h.renderFrames("root", 4);
    reload();
    reload();
    const ImGuiState steady = imguiState();
    for (int i = 0; i < 40; ++i)
        reload();
    EXPECT_EQ(imguiState(), steady) << "after: " << describe(imguiState()) << "\nbefore: " << describe(steady);
    EXPECT_EQ(windows::pendingCount(), 0U);
    EXPECT_EQ(h.run("assert(math.abs(sv.contentY - 30) < 1, sv.contentY)"), "");
    EXPECT_TRUE(luaui::errors().empty());
}

// A menu opened from a button that is then built again: the menu's popup window goes with the dead button (it was a
// new window for every button that ever opened its menu).
TEST_F(OwnedWindowsTest, AnOpenedMenuGoesWithItsButton) {
    run(R"(
        s = state { gen = 0 }
        local items = {}
        root = Column { Repeater {
            model = function()
                if not items[s.gen] then items = { [s.gen] = { { s.gen } } } end -- one item table per generation
                return items[s.gen]
            end,
            delegate = function() return Button { "More", menu = Menu { MenuItem { "One" } } } end,
        } })");
    renderCollecting(3);
    const int closed = imgui::windowCount();
    m_h.click("root", 20, 20, 3); // opens the menu: its popup window
    EXPECT_GT(imgui::windowCount(), closed);
    for (int i = 0; i < 10; ++i) {
        run("s.gen = s.gen + 1"); // a new button; the open menu closes with the old one
        renderCollecting(3);
        m_h.click("root", 20, 20, 3);
    }
    run("s.gen = s.gen + 1");
    renderCollecting(4);
    EXPECT_LE(imgui::windowCount(), closed + 1) << "at most the last menu, until its button's window is collected";
    renderCollecting(4);
    EXPECT_EQ(imgui::windowCount(), closed);
    EXPECT_TRUE(luaui::errors().empty());
}

// A TextField's state storage entries stay while it lives, hidden or not; only a dead one's go.
TEST_F(OwnedWindowsTest, ALiveFieldKeepsItsStorage) {
    run(R"(
        s = state { shown = true }
        field = TextField { width = 100 }
        root = Column { Column { visible = function() return s.shown end, field } })");
    renderCollecting(3);
    const int with = imguiState().storage;
    run("s.shown = false");
    renderCollecting(5);
    EXPECT_EQ(imguiState().storage, with);
    run("field = nil; root = Column {}");
    renderCollecting(4);
    EXPECT_LT(imguiState().storage, with);
}

// Windows docked into a DockSpace, built again: a dead Window leaves its dock node's tab (ImGui undocks a window that
// isn't submitted), then goes like any other.
TEST_F(OwnedWindowsTest, DockedWindowsBuiltAgainGo) {
    ImGui::GetIO().ConfigFlags |= ImGuiConfigFlags_DockingEnable;
    run(R"(
        s = state { gen = 0 }
        local items = {}
        root = ApplicationWindow {
            padding = 0, scrollable = false,
            DockSpace { id = "ds", name = "main", layout = { split = "left", "a", "b" } },
            Repeater {
                model = function()
                    if not items[s.gen] then items = { [s.gen] = { { s.gen, "a" }, { s.gen, "b" } } } end
                    return items[s.gen]
                end,
                delegate = function(item) return Window { title = item[2] .. item[1], dock = item[2], Text { "x" } } end,
            },
        })");
    renderCollecting(6);
    const int steady = imgui::windowCount();
    for (int i = 0; i < 20; ++i) {
        run("s.gen = s.gen + 1");
        renderCollecting(3);
    }
    renderCollecting(6);
    EXPECT_EQ(imgui::windowCount(), steady);
    EXPECT_EQ(windows::pendingCount(), 0U);
    EXPECT_TRUE(luaui::errors().empty());
    ImGui::GetIO().ConfigFlags &= ~ImGuiConfigFlags_DockingEnable;
}
