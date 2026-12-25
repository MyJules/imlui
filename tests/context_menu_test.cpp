// The common contextMenu (Renderer::contextMenu): a right click, a long press of a finger, or the Menu key or
// Shift+F10 on a focused element opens it at the pointer (under the focused item); its items activate, Escape closes
// it; the innermost element with one wins; a ListView row has its own; a selectable Text's own menu keeps working and
// takes contextMenu in place of its default one. Under both designs.
#include <gtest/gtest.h>

import std;

import imgui;
import lua;
import imlui.lua.errors;
import imlui.runtime.frame_request;
import imlui.runtime.touch_scroll;
import imlui.test.headless_frame;
import imlui.theme.dpi;
import imlui.theme.theme;

using namespace imlui;

namespace {

class ContextMenuTest : public ::testing::TestWithParam<const char*> {
protected:
    void SetUp() override {
        luaui::clearErrors();
        run(std::format("theme {{ design = '{}' }}", GetParam()));
        ASSERT_TRUE(applyPendingTheme());
    }
    void TearDown() override {
        EXPECT_TRUE(luaui::errors().empty()) << luaui::errors().front();
        setTheme(Theme{});
        applyPendingTheme();
        touch::reset();
    }

    void run(std::string_view code) { ASSERT_EQ(m_h.run(code), "") << code; }
    void check(std::string_view condition) {
        EXPECT_EQ(m_h.run(std::format("assert({0}, [[failed: {0}]])", condition)), "");
    }
    void frames(int n = 1) { m_h.renderFrames("root", n); }
    void show(std::string_view code) {
        run(code);
        frames(3);
    }
    /// A point `dx`, `dy` dp into the element `id`, in pixels.
    ImVec2 in(std::string_view id, float dx = 5, float dy = 5) {
        EXPECT_EQ(m_h.run(std::format("r = rectOf(ids['{}']); out = r.x .. ' ' .. r.y", id)), "");
        m_h.pushName("out");
        std::istringstream s{std::string{lua::tostring(m_h.state(), -1)}};
        lua::pop(m_h.state());
        float x = 0, y = 0;
        s >> x >> y;
        return {(x + dx) * dpiScale(), (y + dy) * dpiScale()};
    }
    void mouse(ImVec2 p, std::optional<bool> down = std::nullopt) {
        run(std::format("native.injectMouse({}, {}{})", p.x, p.y, down ? (*down ? ", true" : ", false") : ""));
        frames();
    }
    void click(ImVec2 p) {
        mouse(p);
        mouse(p, true);
        mouse(p, false);
        frames(10);
    }
    void rightClick(ImVec2 p) {
        mouse(p);
        ImGui::GetIO().AddMouseButtonEvent(1, true);
        frames();
        ImGui::GetIO().AddMouseButtonEvent(1, false);
        frames(20);
    }
    void key(std::string_view name, bool shift = false) {
        run(std::format("native.injectKey('{}', true, false, {})", name, shift));
        frames(2);
        run(std::format("native.injectKey('{}', false, false, {})", name, shift));
        frames();
        run("native.injectKey('F12', false)"); // the modifiers up
        frames(10);
    }
    [[nodiscard]] static int open() { return ImGui::GetCurrentContext()->OpenPopupStack.Size; }
    [[nodiscard]] static ImVec2 menuPos() { return ImGui::GetCurrentContext()->OpenPopupStack.back().Window->Pos; }
    /// The menu's first item (`n` for a later one: they're a line apart).
    void pick(int n = 0) {
        const ImVec2 p = menuPos();
        click({p.x + dp(30), p.y + dp(24) + static_cast<float>(n) * dp(40)});
    }

    test::HeadlessFrame m_h{test::HeadlessFrame::Options{.width = 800, .height = 600, .builtins = true}};
};

constexpr std::string_view box = R"(
    hits = ""
    local function menu(name)
        return Menu { MenuItem { "Open", onClicked = function() hits = hits .. name end } }
    end
    root = Column { spacing = 20,
        Box { id = "a", width = 200, height = 60, contextMenu = menu("a") },
        Button { id = "b", "Button", contextMenu = menu("b") },
        Box { id = "plain", width = 200, height = 60 } })";

} // namespace

TEST_P(ContextMenuTest, ARightClickOpensItAtThePointerAndAnItemActivates) {
    show(box);
    rightClick(in("plain"));
    EXPECT_EQ(open(), 0);
    const ImVec2 at = in("a", 40, 20);
    rightClick(at);
    ASSERT_EQ(open(), 1);
    EXPECT_NEAR(menuPos().x, at.x, dp(24));
    EXPECT_NEAR(menuPos().y, at.y, dp(24));
    pick();
    check("hits == 'a'");
    EXPECT_EQ(open(), 0);
    // A Button's: a left click is still its own click, the right one its menu.
    rightClick(in("b"));
    ASSERT_EQ(open(), 1);
    pick();
    check("hits == 'ab'");
}

TEST_P(ContextMenuTest, EscapeClosesIt) {
    show(box);
    rightClick(in("a"));
    ASSERT_EQ(open(), 1);
    key("Escape");
    EXPECT_EQ(open(), 0);
    check("hits == ''");
}

TEST_P(ContextMenuTest, TheMenuKeyAndShiftF10OpenTheFocusedElementsMenu) {
    show(box);
    key("Tab"); // the Button: the only focusable one
    key("Menu");
    ASSERT_EQ(open(), 1);
    EXPECT_NEAR(menuPos().x, in("b", 0, 0).x, dp(24)); // under it
    key("Escape");
    EXPECT_EQ(open(), 0);
    key("F10", true);
    ASSERT_EQ(open(), 1);
    key("Enter"); // the menu has the focus: its first item
    frames(10);
    check("hits == 'b'");
    EXPECT_EQ(open(), 0);
    key("F10"); // without Shift: not the menu
    EXPECT_EQ(open(), 0);
}

// The one rule of a key that both a focused element and a Shortcut use: the element's while its focus ring shows.
TEST_P(ContextMenuTest, ItsKeysAreAShortcutsWithoutTheRing) {
    show(R"(
        fired = 0
        root = Column { Shortcut { "Shift+F10", onActivated = function() fired = fired + 1 end },
            Button { id = "b", "Button", contextMenu = Menu { MenuItem { "Open" } } } })");
    key("Tab"); // the Button, with the ring
    key("F10", true);
    EXPECT_EQ(open(), 1);
    check("fired == 0");
    key("Escape");
    ASSERT_EQ(open(), 0);
    click(in("b")); // still the focused one, no ring
    key("F10", true);
    EXPECT_EQ(open(), 0);
    check("fired == 1");
}

TEST_P(ContextMenuTest, TheInnermostElementWithOneWins) {
    show(R"(
        hits = ""
        local function menu(name)
            return Menu { MenuItem { "Open", onClicked = function() hits = hits .. name end } }
        end
        root = Column { id = "outer", padding = 30, width = 300, contextMenu = menu("outer"),
            Box { id = "inner", width = 100, height = 40, contextMenu = menu("inner") },
            Box { id = "none", width = 100, height = 40 },
            Button { id = "button", "A control" } })");
    rightClick(in("inner"));
    ASSERT_EQ(open(), 1);
    pick();
    rightClick(in("none")); // no menu of its own: its parent's
    ASSERT_EQ(open(), 1);
    pick();
    rightClick(in("button")); // a control under the pointer: still its parent's
    ASSERT_EQ(open(), 1);
    pick();
    check("hits == 'innerouterouter'");
}

TEST_P(ContextMenuTest, EachListViewRowHasItsOwn) {
    show(R"(
        deleted = nil
        root = Column {
            ListView { id = "list", width = 300, height = 300, itemHeight = 40, model = { "one", "two", "three" },
                delegate = function(name)
                    return Box { width = 280, height = 40, contextMenu = Menu {
                        MenuItem { "Rename" },
                        MenuItem { "Delete", onClicked = function() deleted = name end } } }
                end } })");
    rightClick(in("list", 20, 60)); // the second row
    ASSERT_EQ(open(), 1);
    pick(1);
    check("deleted == 'two'");
    EXPECT_EQ(open(), 0);
}

TEST_P(ContextMenuTest, ALongPressOfAFingerOpensIt) {
    show(box);
    const ImVec2 p = in("a", 40, 20);
    run(std::format("native.injectTouch(1, 'down', {}, {})", p.x, p.y));
    frames(2);
    EXPECT_EQ(open(), 0);
    m_h.advanceTime(0.6);
    frames(2);
    ASSERT_EQ(open(), 1);
    run(std::format("native.injectTouch(1, 'up', {}, {})", p.x, p.y));
    frames(10);
    EXPECT_EQ(open(), 1); // lifting the finger doesn't pick anything
    check("hits == ''");
}

TEST_P(ContextMenuTest, ASelectableTextsMenuKeepsWorkingAndTakesContextMenu) {
    show(R"(
        hits = ""
        root = Column { id = "outer", contextMenu = Menu { MenuItem { "Outer", onClicked = function() hits = hits .. "o" end } },
            Text { id = "own", "Its own menu", selectable = true,
                   menu = Menu { MenuItem { "Own", onClicked = function() hits = hits .. "m" end } } },
            Text { id = "common", "The common one", selectable = true,
                   contextMenu = Menu { MenuItem { "Common", onClicked = function() hits = hits .. "c" end } } },
            Text { id = "plain", "Not selectable",
                   contextMenu = Menu { MenuItem { "Plain", onClicked = function() hits = hits .. "p" end } } } })");
    for (const char* id : {"own", "common", "plain"}) {
        SCOPED_TRACE(id);
        rightClick(in(id));
        ASSERT_EQ(open(), 1);
        pick();
        EXPECT_EQ(open(), 0);
    }
    check("hits == 'mcp'");
}

// A MenuItem's onClicked is its own (the common one, with x and y, doesn't run as well): one call with `self` alone,
// by the keyboard (Enter, Space), the mouse and a finger, and a checkable item's `checked` is written before it.
TEST_P(ContextMenuTest, AnItemsOnClickedRunsOnceByKeysMouseAndTouch) {
    show(R"(
        s = state { wrap = false }
        log = ""
        root = Column { Button { id = "b", "Button", contextMenu = Menu {
            MenuItem { "Wrap", checked = bind(s, "wrap"), onClicked = function(self, ...)
                assert(self.__type == "MenuItem")
                log = log .. select("#", ...) .. (s.wrap and "+" or "-")
            end } } } })");
    key("Tab"); // the Button
    key("F10", true);
    ASSERT_EQ(open(), 1);
    key("Enter"); // the menu has the focus: its first item
    check("log == '0+'");
    key("Space"); // a checkable item keeps the menu open
    check("log == '0+0-'");
    key("Escape");
    EXPECT_EQ(open(), 0);

    rightClick(in("b"));
    ASSERT_EQ(open(), 1);
    pick();
    check("log == '0+0-0+'");
    key("Escape");
    EXPECT_EQ(open(), 0);

    const ImVec2 at = in("b");
    run(std::format("native.injectTouch(1, 'down', {}, {})", at.x, at.y));
    frames(2);
    m_h.advanceTime(0.6);
    frames(2);
    run(std::format("native.injectTouch(1, 'up', {}, {})", at.x, at.y));
    frames(10);
    ASSERT_EQ(open(), 1);
    const ImVec2 item{menuPos().x + dp(30), menuPos().y + dp(24)};
    run(std::format("native.injectTouch(2, 'down', {}, {})", item.x, item.y));
    frames(2);
    run(std::format("native.injectTouch(2, 'up', {}, {})", item.x, item.y));
    frames(10);
    check("log == '0+0-0+0-'");
}

// On demand, as the Engine renders: a click that opens a menu gets the settle period other input asks for
// (InputKind::Other), in which the menu appears (measured hidden, then shown) and its opening transition ends; then the
// app sleeps, the menu shown where and as big as it stays.
TEST_P(ContextMenuTest, AClickThatOpensItShowsItFullyThenTheAppSleeps) {
    show(box);
    const auto whileRequested = [this] {
        int n = 0;
        for (; n < 200 && secondsUntilFrame() == 0.0; ++n)
            frames();
        return n;
    };
    whileRequested();
    const ImVec2 at = in("a", 40, 20);
    run(std::format("native.injectMouse({}, {})", at.x, at.y));
    whileRequested();
    // The right button as the window passes it on: ImGui's event, and the frames input asks for.
    ImGui::GetIO().AddMouseButtonEvent(1, true);
    requestInputFrames(InputKind::Other);
    whileRequested();
    ImGui::GetIO().AddMouseButtonEvent(1, false);
    requestInputFrames(InputKind::Other);
    EXPECT_LT(whileRequested(), 200) << "the app kept asking for frames";
    EXPECT_TRUE(std::isinf(secondsUntilFrame()));
    ASSERT_EQ(open(), 1);
    const ImGuiWindow* menu = ImGui::GetCurrentContext()->OpenPopupStack.back().Window;
    ASSERT_NE(menu, nullptr);
    EXPECT_FALSE(menu->Hidden);
    EXPECT_GT(menu->Size.x, 0.0f);
    EXPECT_GT(menu->Size.y, 0.0f);
    const ImVec2 pos = menu->Pos, size = menu->Size;
    frames(20);
    ASSERT_EQ(open(), 1);
    EXPECT_EQ(menu->Pos.x, pos.x);
    EXPECT_EQ(menu->Pos.y, pos.y);
    EXPECT_EQ(menu->Size.x, size.x);
    EXPECT_EQ(menu->Size.y, size.y);
}

INSTANTIATE_TEST_SUITE_P(Designs, ContextMenuTest, ::testing::Values("material", "fluent"));
