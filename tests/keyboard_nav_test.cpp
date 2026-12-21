// Keyboard navigation through the skins: under Material and under Fluent, Tab reaches the controls and Space or Enter
// activates them (widgets::navButton), and a focused Slider steps with the arrow keys, PageUp/PageDown and Home/End
// (widgets::sliderKeys) while Up/Down still move the focus on. Tab always lands on a control: after an Escape, and when
// the control with the focus is gone (imlui.runtime.tab_focus).
#include <gtest/gtest.h>

import std;

import imlui.lua.errors;
import imlui.theme.theme;
import imlui.test.headless_frame;

using namespace imlui;

namespace {

class KeyboardNavTest : public ::testing::TestWithParam<const char*> {
protected:
    ~KeyboardNavTest() override {
        setTheme(Theme{});
        applyPendingTheme();
    }

    void SetUp() override {
        run(std::format(R"(theme {{ design = "{}" }})", GetParam()));
        ASSERT_TRUE(applyPendingTheme());
    }
    void run(std::string_view code) { ASSERT_EQ(m_h.run(code), ""); }
    void check(std::string_view lua) { EXPECT_EQ(m_h.run(lua), "") << lua; }
    /// Presses and releases `key`, then lets the UI react.
    void press(std::string_view key) {
        run(std::format(R"(ui.native.injectKey("{0}", true); ui.native.injectKey("{0}", false))", key));
        m_h.renderFrames("root", 4);
    }

    void shiftTab() {
        run(R"(ui.native.injectKey("Tab", true, false, true); ui.native.injectKey("Tab", false))");
        m_h.renderFrames("root", 4);
    }
    /// Enter presses the button `name`, "" for none (hit() in `buttons`).
    void expectFocus(std::string_view name) {
        run("hits = ''");
        press("Enter");
        check(std::format("assert(hits == '{}', 'on ' .. hits .. ', not {}')", name, name));
    }
    /// hit(name, props): a button that notes its name in `hits`.
    static constexpr std::string_view buttons = R"(
        function hit(name, props)
            props = props or {}
            props.text, props.onClicked = name, function() hits = hits .. name end
            return Button(props)
        end
    )";

    test::HeadlessFrame m_h{test::HeadlessFrame::Options{.builtins = true}};
};

} // namespace

TEST_P(KeyboardNavTest, TabAndSpaceActivateControls) {
    run(R"(
        clicks, s = 0, state { on = false }
        root = Column {
            Button { "One", onClicked = function() clicks = clicks + 1 end },
            Checkbox { "Two", checked = bind(s, "on") },
            Switch { "Three" } })");
    m_h.renderFrames("root", 2);
    press("Tab"); // the first control
    press("Space");
    check(R"(assert(clicks == 1 and not s.on, clicks .. " " .. tostring(s.on)))");
    press("Tab");
    press("Space");
    check(R"(assert(clicks == 1 and s.on, clicks .. " " .. tostring(s.on)))");
    press("Enter");
    check(R"(assert(not s.on, tostring(s.on)))");
    EXPECT_TRUE(luaui::errors().empty());
}

TEST_P(KeyboardNavTest, FocusedSliderStepsWithKeys) {
    run(R"(
        s, clicks = state { v = 5, w = 0.5 }, 0
        root = Column {
            Slider { value = bind(s, "v"), min = 0, max = 100, stepSize = 1, width = 300 },
            Slider { value = bind(s, "w"), min = 0, max = 1, width = 300 },
            Button { "After", onClicked = function() clicks = clicks + 1 end } })");
    m_h.renderFrames("root", 2);
    press("Tab");
    press("Right");
    check(R"(assert(s.v == 6 and math.type(s.v) == "integer", tostring(s.v)))");
    press("Left");
    press("Left");
    check(R"(assert(s.v == 4, tostring(s.v)))");
    press("PageUp"); // a tenth of the range, in whole steps
    check(R"(assert(s.v == 14, tostring(s.v)))");
    press("PageDown");
    check(R"(assert(s.v == 4, tostring(s.v)))");
    press("End");
    check(R"(assert(s.v == 100, tostring(s.v)))");
    press("Right"); // at the end: stays
    check(R"(assert(s.v == 100, tostring(s.v)))");
    press("Home");
    check(R"(assert(s.v == 0, tostring(s.v)))");
    // Space activates it but doesn't move it (no mouse drag).
    press("Space");
    check(R"(assert(s.v == 0, tostring(s.v)))");

    // Down moves the focus on: to the continuous slider, which steps by a hundredth of its range.
    press("Down");
    press("Right");
    check(R"(assert(s.v == 0 and math.abs(s.w - 0.51) < 1e-9, s.v .. " " .. s.w))");
    press("Down");
    press("Space");
    check(R"(assert(clicks == 1, tostring(clicks)))");
    EXPECT_TRUE(luaui::errors().empty());
}

TEST_P(KeyboardNavTest, DisabledSliderIgnoresKeys) {
    run(R"(
        s = state { v = 5 }
        root = Column {
            Button { "Before" },
            Slider { value = bind(s, "v"), min = 0, max = 10, stepSize = 1, enabled = false } })");
    m_h.renderFrames("root", 2);
    press("Tab");
    press("Tab");
    press("Right");
    press("End");
    check(R"(assert(s.v == 5, tostring(s.v)))");
    EXPECT_TRUE(luaui::errors().empty());
}

// Escape drops the focus: Enter presses nothing. Tab and Shift+Tab go on from where it was.
TEST_P(KeyboardNavTest, TabAfterEscapeGoesOnFromWhereTheFocusWas) {
    run(buttons);
    run(R"(root = Column { hit "a", hit "b", hit "c" })");
    m_h.renderFrames("root", 2);
    press("Escape");
    press("Tab");
    expectFocus("a");
    press("Tab");
    press("Escape");
    expectFocus("");
    press("Tab");
    expectFocus("c");
    press("Escape");
    press("Escape");
    shiftTab();
    expectFocus("b");
}

// The control with the focus is gone, hidden or disabled: Tab starts at the first one, Shift+Tab at the last.
TEST_P(KeyboardNavTest, TabWhenTheFocusedControlIsGone) {
    constexpr std::array<std::pair<std::string_view, std::string_view>, 4> ways{{
        {"a hidden one", "hit('c', { visible = function() return s.on end })"},
        {"a disabled one", "hit('c', { enabled = function() return s.on end })"},
        {"a removed row", "Repeater { model = function() return s.on and { 1 } or {} end, "
                          "delegate = function() return hit 'c' end }"},
        {"a view switched", "If { condition = function() return s.on end, Column { hit 'c' }, "
                            "otherwise = Column { hit 'e' } }"},
    }};
    for (const auto& [what, control] : ways) {
        SCOPED_TRACE(what);
        for (const bool forward : {true, false}) {
            run(buttons);
            run(std::format(R"(
                s = state {{ on = true }}
                root = Column {{ hit "a", hit "b", {}, hit "d" }})",
                            control));
            m_h.renderFrames("root", 2);
            press("UpArrow"); // any focus the last one left
            press("Tab");
            run("hits = ''");
            for (int i = 0; i < 4; ++i) { // to "c"
                press("Enter");
                if (m_h.run("assert(hits:sub(-1) == 'c')").empty()) break;
                press("Tab");
            }
            expectFocus("c");
            run("s.on = false");
            m_h.renderFrames("root", 2);
            expectFocus("");
            if (forward)
                press("Tab");
            else
                shiftTab();
            expectFocus(forward ? "a" : "d");
            press("Tab");
            expectFocus(forward ? "b" : "a"); // and goes on
        }
    }
}

// A scrolling view the focus went into has no control left: Tab goes on after it, in the window around it.
TEST_P(KeyboardNavTest, TabOutOfAViewWithoutControls) {
    run(buttons);
    run(R"(
        s = state { on = true }
        root = Column {
            hit "a",
            ScrollView { height = 80, hit("b", { id = "inside", visible = function() return s.on end }), Text { "Nothing" } },
            hit "c",
        })");
    m_h.renderFrames("root", 2);
    run("ui.ids.inside:focus()");
    m_h.renderFrames("root", 4);
    expectFocus("b");
    run("s.on = false");
    m_h.renderFrames("root", 2);
    press("Tab");
    run("hits = ''");
    press("Enter");
    check("assert(hits == 'a' or hits == 'c', hits)");
}

// After a hot reload the elements are new ones.
TEST_P(KeyboardNavTest, TabAfterAReload) {
    const std::string script = std::string{buttons} + R"(
        theme { design = ")" + GetParam() +
                               R"(" }
        hits = ""
        root = ApplicationWindow { hit "a", hit "b", hit "c" })";
    ASSERT_EQ(m_h.reload(script), "");
    m_h.renderFrames("root", 4);
    press("Tab");
    press("Tab");
    expectFocus("b");
    ASSERT_EQ(m_h.reload(script), "");
    m_h.renderFrames("root", 4);
    press("Tab");
    expectFocus("a");
    press("Tab");
    expectFocus("b");
}

INSTANTIATE_TEST_SUITE_P(Skins, KeyboardNavTest, ::testing::Values("material", "fluent"),
                         [](const ::testing::TestParamInfo<const char*>& info) { return std::string{info.param}; });

// Tab goes through the controls of a scrolling view as through the page's, and on past them; the view scrolls to the
// one with the focus. The view itself is no stop on the way (it was: Enter went into it, and Tab then stayed there).
TEST_P(KeyboardNavTest, TabGoesThroughAViewsControlsAndOnPastThem) {
    run(buttons);
    run(R"(
        root = Column {
            hit "a",
            ScrollView { id = "view", height = 80, contentY = 0, Column { hit "b", Spacer { height = 100 }, hit "c" } },
            hit "d",
        })");
    m_h.renderFrames("root", 2);
    for (const std::string_view name : {"a", "b", "c", "d"}) {
        press("Tab");
        expectFocus(name);
    }
    check("assert(ui.ids.view.contentY > 0, ui.ids.view.contentY)"); // c was brought into view
    shiftTab();
    expectFocus("c");
    shiftTab();
    expectFocus("b");
    check("assert(ui.ids.view.contentY == 0, ui.ids.view.contentY)");
}

// A view with no control in it is a Tab stop, so the keyboard can scroll it: Enter goes into it, then the arrows and
// Page Down scroll it. Tab goes on past it.
TEST_P(KeyboardNavTest, AViewWithoutControlsIsATabStopTheKeysScroll) {
    run(buttons);
    run(R"(
        local lines = {}
        for i = 1, 40 do lines[i] = "line " .. i end
        root = Column {
            hit "a",
            ScrollView { id = "view", height = 80, contentY = 0, Text { table.concat(lines, "\n") } },
            hit "b",
        })");
    m_h.renderFrames("root", 2);
    press("Tab");
    expectFocus("a");
    press("Tab");
    expectFocus(""); // the view
    press("Down");
    press("PageDown");
    check("assert(ui.ids.view.contentY > 0, ui.ids.view.contentY)");
    press("Tab");
    expectFocus("b");
}
