// UI state across a hot reload (imlui.types.carried_ui_states, the DSL's "UI state across a hot reload"): an element
// with an `id` takes its predecessor's scroll position (ScrollView, ListView), open state (TreeNode) or selected tab
// (TabBar), matched by a key made of its id and its scope path: by default for those types, for another one with
// `keepUiState = true`. Without an id, or with `keepUiState = false`, nothing carries; another type, other tabs, a duplicate key, a fresh or a failed reload carry nothing either, and
// what no element takes is dropped a few frames after the load.
#include <gtest/gtest.h>

import std;

import imgui;
import imlui.lua.errors;
import imlui.types.carried_ui_states;
import imlui.types.ui_state;
import imlui.ui.elements.list_view;
import imlui.ui.elements.scroll_view;
import imlui.features.table.tree_node;
import imlui.test.headless_frame;

using namespace imlui;

namespace {

/// A ScrollView 100 tall over 30 rows of text (taller than it), with `props` (`id`, `keepUiState`, ...).
std::string scrollView(std::string_view name, std::string_view props, std::string_view type = "ScrollView") {
    return std::format("{} = {} {{ {} height = 100, Repeater {{ model = 30, delegate = function(_, i) "
                       "return Text {{ 'row ' .. i }} end }} }}\n",
                       name, type, props);
}

class ReloadUiStateTest : public ::testing::Test {
protected:
    void TearDown() override {
        CarriedUiStates::drop();
        luaui::clearErrors();
    }
    /// Loads `code` as a hot reload does (the first one starts the harness) and renders a few frames.
    void load(std::string_view code, std::string_view root = "root") {
        ASSERT_EQ(m_h.reload(code), "");
        m_h.renderFrames(root, 4);
    }
    void run(std::string_view code) { ASSERT_EQ(m_h.run(code), ""); }
    float scrollY(std::string_view name) { return m_h.instance<ScrollView>(name)->scroll().y; }
    /// Scrolls the ScrollView `name` to 40dp down, and renders until it is there.
    void scrollDown(std::string_view name) {
        run(std::string{name} + ":scrollTo(nil, 40)");
        m_h.renderFrames("root", 4);
        ASSERT_GT(scrollY(name), 10.0f);
    }

    test::HeadlessFrame m_h{test::HeadlessFrame::Options{.builtins = true}};
};

} // namespace

TEST_F(ReloadUiStateTest, AScrollViewKeepsItsScroll) {
    const std::string script = scrollView("sv", "id = 'sv', keepUiState = true,") + "root = Column { sv }";
    load(script);
    scrollDown("sv");
    const float before = scrollY("sv");
    const ScrollView* old = m_h.instance<ScrollView>("sv");
    ASSERT_EQ(m_h.reload(script), "");
    m_h.renderFrame("root");
    EXPECT_NE(m_h.instance<ScrollView>("sv"), old); // a new element, with its own ImGui IDs
    // On the new view's first frame already: its window took the scroll (told to the script once it did).
    run("assert(sv.contentY and math.abs(sv.contentY - 40) < 1, tostring(sv.contentY))");
    m_h.renderFrames("root", 3);
    EXPECT_NEAR(scrollY("sv"), before, 0.5f);
    run("assert(math.abs(sv.contentY - 40) < 1, sv.contentY)"); // told to the script once it settled
    // Carried again from the new element on the next reload.
    load(script);
    EXPECT_NEAR(scrollY("sv"), before, 0.5f);
    EXPECT_EQ(CarriedUiStates::pendingCount(), 0u);
    EXPECT_TRUE(luaui::errors().empty());
}

TEST_F(ReloadUiStateTest, AnIdIsEnoughAndFalseOptsOut) {
    // A ScrollView, ListView, TreeNode or TabBar with an id keeps its UI state by default.
    {
        const std::string script = scrollView("sv", "id = 'sv',") + "root = Column { sv }";
        load(script);
        scrollDown("sv");
        const float before = scrollY("sv");
        load(script);
        EXPECT_NEAR(scrollY("sv"), before, 0.5f);
    }
    // Without an id there's nothing to match it by; `keepUiState = false` opts out.
    for (const char* props : {"keepUiState = true,", "id = 'sv', keepUiState = false,"}) {
        const std::string script = scrollView("sv", props) + "root = Column { sv }";
        load(script);
        scrollDown("sv");
        load(script);
        EXPECT_EQ(scrollY("sv"), 0.0f) << props;
    }
}

TEST_F(ReloadUiStateTest, ElementsWithoutAUiStateDontRegisterByDefault) {
    // A Text or a Button with an id saves no UI state: no key unless the script asks for one.
    load("t = Text { 'a', id = 't' }\nb = Button { 'b', id = 'b' }\nroot = Column { t, b }");
    run("local m = ui.__memory(); assert(m.uiStateKeys == 0, m.uiStateKeys)");
    load("t = Text { 'a', id = 't', keepUiState = true }\nroot = Column { t }");
    run("local m = ui.__memory(); assert(m.uiStateKeys == 1, m.uiStateKeys)");
}

TEST_F(ReloadUiStateTest, ATreeNodeKeepsItsOpenState) {
    // Opened by its first script's `expanded`, it stays open under a script whose `expanded` is false: the open state
    // it had is written back to `expanded`, as a toggle by the user is.
    const auto script = [](bool expanded, bool keep) {
        return std::format("t = TreeNode {{ 'Files', expanded = {}, {} Text {{ 'a' }} }}\nroot = Column {{ t }}",
                           expanded, keep ? "id = 't', keepUiState = true," : "");
    };
    const auto open = [&] { return m_h.instance<TreeNode>("t")->saveUiState().value_or(UiState{}).open; };
    load(script(true, true));
    EXPECT_EQ(open(), true);
    load(script(false, true));
    EXPECT_EQ(open(), true);
    // Without the flag it starts as its props say.
    load(script(true, false));
    load(script(false, false));
    EXPECT_EQ(open(), false);
}

TEST_F(ReloadUiStateTest, ATabBarKeepsItsTabWhileItsTabsAreTheSame) {
    const auto script = [](std::string_view third) {
        return std::format("restored = nil\n"
                           "tabs = TabBar {{ id = 'tabs', keepUiState = true, "
                           "onCurrentIndexChanged = function(_, i) restored = i end, "
                           "Tab {{ title = 'A', Text {{ 'a' }} }}, "
                           "Tab {{ title = 'B', Text {{ 'b' }} }}, Tab {{ title = '{}', Text {{ 'c' }} }} }}\n"
                           "root = Column {{ tabs }}",
                           third);
    };
    load(script("C"));
    run("tabs.currentIndex = 3");
    m_h.renderFrames("root", 2);
    load(script("C"));
    run("assert(tabs.currentIndex == 3, tostring(tabs.currentIndex))");
    // Written back as a pick is: with its change signal.
    run("assert(restored == 3, tostring(restored))");
    // Other tabs: the index would select another page, so it starts as the script says.
    load(script("Renamed"));
    run("assert((tabs.currentIndex or 1) == 1, tostring(tabs.currentIndex))");
}

TEST_F(ReloadUiStateTest, AnotherTypeUnderTheKeyStartsFresh) {
    load(scrollView("sv", "id = 'sv', keepUiState = true,") + "root = Column { sv }");
    scrollDown("sv");
    // A ListView (of its own children) now: a ScrollView's state, but not this type's.
    load(scrollView("sv", "id = 'sv', keepUiState = true,", "ListView") + "root = Column { sv }");
    EXPECT_EQ(scrollY("sv"), 0.0f);
    EXPECT_EQ(CarriedUiStates::pendingCount(), 0u);
}

TEST_F(ReloadUiStateTest, AListViewKeepsItsFirstItemInView) {
    const std::string script = "list = ListView { id = 'list', keepUiState = true, height = 120, model = 200,\n"
                               "  delegate = function(_, i) return Text { 'row ' .. i } end }\nroot = Column { list }";
    load(script);
    run("list:positionViewAtIndex(57)");
    m_h.renderFrames("root", 8);
    run("assert(list.firstVisibleIndex == 57, list.firstVisibleIndex)");
    const float before = m_h.instance<ListView>("list")->scroll().y;
    load(script);
    m_h.renderFrames("root", 8);
    run("assert(list.firstVisibleIndex == 57, list.firstVisibleIndex)");
    EXPECT_NEAR(m_h.instance<ListView>("list")->scroll().y, before, 1.0f);
}

TEST_F(ReloadUiStateTest, DelegatesWithTheSameIdKeepTheirOwn) {
    // Each row's ScrollView has the id `sv` in its own delegate scope: the key tells them apart by the row.
    const std::string script = "rows = {}\nroot = Column { Repeater { id = 'rep', model = 3, delegate = function(_, i)\n"
                               "  rows[i] = " +
                               scrollView("_", "id = 'sv', keepUiState = true,").substr(4) +
                               "  return rows[i] end } }";
    load(script);
    run("rows[2]:scrollTo(nil, 20); rows[3]:scrollTo(nil, 45)");
    m_h.renderFrames("root", 4);
    run("assert((rows[1].contentY or 0) == 0 and math.abs(rows[2].contentY - 20) < 1 and "
        "math.abs(rows[3].contentY - 45) < 1)");
    load(script);
    run("assert((rows[1].contentY or 0) == 0, rows[1].contentY)\n"
        "assert(math.abs(rows[2].contentY - 20) < 1, rows[2].contentY)\n"
        "assert(math.abs(rows[3].contentY - 45) < 1, rows[3].contentY)");
}

TEST_F(ReloadUiStateTest, ADuplicateKeyKeepsOnlyTheFirst) {
    // Two instances of a component without an id: their ScrollViews have the same key. The first one built keeps its
    // state, the second doesn't (logged).
    const std::string script = "local Comp = ui.component(function() return " +
                               scrollView("_", "id = 'sv', keepUiState = true,").substr(4) +
                               " end)\na = Comp {}\nb = Comp {}\nroot = Column { a, b }";
    load(script);
    run("a:scrollTo(nil, 30); b:scrollTo(nil, 30)");
    m_h.renderFrames("root", 4);
    load(script);
    run("assert(math.abs(a.contentY - 30) < 1, a.contentY); assert((b.contentY or 0) == 0, b.contentY)");
    // The same by default (no keepUiState), without the warning: two instances of a component are common.
    const std::string byDefault = "local Comp = ui.component(function() return " +
                                  scrollView("_", "id = 'sv',").substr(4) + " end)\na = Comp {}\nb = Comp {}\nroot = Column { a, b }";
    load(byDefault);
    run("a:scrollTo(nil, 30); b:scrollTo(nil, 30)");
    m_h.renderFrames("root", 4);
    load(byDefault);
    run("assert(math.abs(a.contentY - 30) < 1, a.contentY); assert((b.contentY or 0) == 0, b.contentY)");
    // With an id each, each keeps its own.
    const std::string named = "local Comp = ui.component(function() return " +
                              scrollView("_", "id = 'sv', keepUiState = true,").substr(4) +
                              " end)\na = Comp { id = 'one' }\nb = Comp { id = 'two' }\nroot = Column { a, b }";
    load(named);
    run("a:scrollTo(nil, 30); b:scrollTo(nil, 15)");
    m_h.renderFrames("root", 4);
    load(named);
    run("assert(math.abs(a.contentY - 30) < 1, a.contentY); assert(math.abs(b.contentY - 15) < 1, b.contentY)");
}

TEST_F(ReloadUiStateTest, AFreshReloadCarriesNothing) {
    const std::string script = scrollView("sv", "id = 'sv', keepUiState = true,") + "root = Column { sv }";
    load(script);
    scrollDown("sv");
    run("ui.reload { fresh = true }");
    load(script);
    EXPECT_EQ(scrollY("sv"), 0.0f);
}

TEST_F(ReloadUiStateTest, AFailedReloadLeavesTheOldElementAsItWas) {
    const std::string script = scrollView("sv", "id = 'sv', keepUiState = true,") + "root = Column { sv }";
    load(script);
    scrollDown("sv");
    const float before = scrollY("sv");
    const ScrollView* old = m_h.instance<ScrollView>("sv");
    // The new script builds its element (which takes the state) and then fails: the old one stays, scrolled.
    EXPECT_NE(m_h.reload(script + "\nerror('broken')"), "");
    EXPECT_EQ(CarriedUiStates::pendingCount(), 0u);
    m_h.renderFrames("root", 3);
    EXPECT_EQ(m_h.instance<ScrollView>("sv"), old);
    EXPECT_NEAR(scrollY("sv"), before, 0.5f);
    // The next good reload still carries it.
    load(script);
    EXPECT_NEAR(scrollY("sv"), before, 0.5f);
}

TEST_F(ReloadUiStateTest, WhatNoElementTakesIsDropped) {
    load(scrollView("sv", "id = 'sv', keepUiState = true,") + "root = Column { sv }");
    scrollDown("sv");
    ASSERT_EQ(m_h.reload("root = Column { Text { 'no scroll view' } }"), "");
    EXPECT_EQ(CarriedUiStates::pendingCount(), 1u);
    m_h.renderFrames("root", 3);
    EXPECT_EQ(CarriedUiStates::pendingCount(), 0u);
}

TEST_F(ReloadUiStateTest, TheKeysAreCountedAndGoWithTheirElements) {
    load(scrollView("sv", "id = 'sv', keepUiState = true,") + "root = Column { sv }");
    run("local m = ui.__memory(); assert(m.uiStateKeys == 1, m.uiStateKeys)");
    run("root = Column {}; sv = nil; collectgarbage(); collectgarbage()");
    m_h.renderFrame("root");
    run("collectgarbage(); collectgarbage(); local m = ui.__memory(); assert(m.uiStateKeys == 0, m.uiStateKeys)");
}
