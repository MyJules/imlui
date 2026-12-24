// element:focus() (imlui.runtime.focus_request) under Material and under Fluent: which control takes the keyboard
// focus, when, and when none does; and its reading side, the common prop `focused`, whose handler (like `hovered`'s)
// runs at the end of the frame, so it can't move a press of that frame.
#include <gtest/gtest.h>

import std;

import imgui;
import imlui.lua.errors;
import imlui.theme.theme;
import imlui.test.headless_frame;

using namespace imlui;

namespace {

class FocusRequestTest : public ::testing::TestWithParam<const char*> {
protected:
    ~FocusRequestTest() override {
        setTheme(Theme{});
        applyPendingTheme();
    }

    void SetUp() override {
        run(std::format(R"(theme {{ design = "{}" }})", GetParam()));
        ASSERT_TRUE(applyPendingTheme());
        // Says which button was pressed.
        run(R"(
            pressed = ""
            function B(name) return Button { name, id = name, onClicked = function() pressed = pressed .. name end } end)");
    }
    void TearDown() override { EXPECT_TRUE(luaui::errors().empty()); }

    void run(std::string_view code) { ASSERT_EQ(m_h.run(code), "") << code; }
    void frames(int n = 4) { m_h.renderFrames("root", n); }
    void press(std::string_view key) {
        run(std::format(R"(ui.native.injectKey("{0}", true); ui.native.injectKey("{0}", false))", key));
        frames();
    }
    /// Presses Enter: the buttons pressed since the last time must be `want`.
    void enterPresses(std::string_view want) {
        press("Enter");
        run(std::format(R"(assert(pressed == "{}", "pressed: " .. pressed); pressed = "")", want));
    }

    test::HeadlessFrame m_h{test::HeadlessFrame::Options{.builtins = true}};
};

} // namespace

TEST_P(FocusRequestTest, AButtonIsFocusedNotClicked) {
    run(R"(root = Column { B "a", B "b", B "c" })");
    frames();
    enterPresses("");
    run("b:focus()");
    frames();
    run(R"(assert(pressed == "", pressed))");
    enterPresses("b");
    run("c:focus(); a:focus()"); // the last one counts
    frames();
    enterPresses("a");
    press("Tab"); // on from there
    enterPresses("b");
}

TEST_P(FocusRequestTest, SwitchesSlidersAndSpinBoxes) {
    run(R"(
        s = state { on = false, v = 5, n = 1, i = 1 }
        root = Column {
            Switch { "S", id = "sw", checked = bind(s, "on") },
            Slider { id = "sl", value = bind(s, "v"), min = 0, max = 10, stepSize = 1 },
            SpinBox { id = "sp", value = bind(s, "n"), min = 0, max = 100 } })");
    frames();
    run("sw:focus()");
    frames();
    press("Space");
    run("assert(s.on); sl:focus()");
    frames();
    press("Right");
    run("assert(s.v == 6, s.v); sp:focus()");
    frames();
    run(R"(ui.native.injectText("42"))");
    frames();
    press("Enter");
    run("assert(s.n == 42, s.n)");
}

// Also when it is the field edited last, whose caret ImGui would bring back.
TEST_P(FocusRequestTest, ATextFieldIsEditedWithItsTextSelected) {
    run(R"(
        s = state { text = "old" }
        root = Column { TextField { id = "field", text = bind(s, "text") }, B "a" })");
    frames();
    for (const std::string_view typed : {"one", "two", "three"}) {
        run("field:focus()");
        frames();
        run(std::format(R"(ui.native.injectText("{}"))", typed));
        frames();
        press("Enter");
        run(std::format(R"(assert(s.text == "{}", s.text))", typed));
    }
}

// The one being edited stays as it is: the caret, what is typed, and no focus indicator after a click.
TEST_P(FocusRequestTest, TheFieldBeingEditedStaysAsItIs) {
    run(R"(
        s = state { text = "old", n = 12 }
        root = Column { id = "form", SpinBox { id = "number", value = bind(s, "n"), min = 0, max = 10000 },
                        TextField { id = "field", text = bind(s, "text") } })");
    frames();
    run("number:focus()");
    frames();
    press("End");
    run(R"(ui.native.injectText("3"))");
    frames();
    ImGui::SetNavCursorVisible(false);                                        // as a click leaves it
    for (const std::string_view asked : {"number:focus()", "form:focus()"}) { // the form's first control
        run(asked);
        frames();
        EXPECT_FALSE(ImGui::GetCurrentContext()->NavCursorVisible) << asked;
    }
    run(R"(assert(s.n == 12, s.n); ui.native.injectText("4"))"); // still being typed
    frames();
    press("Enter");
    run("assert(s.n == 1234, s.n); field:focus()");
    frames();
    press("End");
    run("field:focus()");
    frames();
    run(R"(ui.native.injectText("er"))");
    frames();
    run(R"(assert(s.text == "older", s.text))");
}

TEST_P(FocusRequestTest, AContainerGivesItToItsFirstControl) {
    run(R"(
        root = Column {
            B "a",
            Column { id = "col", Text "Title", Row { B "b", B "c" } },
            Card { id = "card", Text "In a child window", B "d" },
            ScrollView { id = "view", height = 80, Column { Card { B "e" } } } })");
    frames();
    for (const auto& [id, name] : {std::pair{"col", "b"}, {"card", "d"}, {"view", "e"}}) {
        run(std::format("{}:focus()", id));
        frames();
        enterPresses(name);
    }
}

TEST_P(FocusRequestTest, AClickableElementIsFocusedItself) {
    run(R"(
        root = Column { B "a", Card { id = "card", onClicked = function() pressed = pressed .. "card" end, B "b" } })");
    frames();
    run("card:focus()");
    frames();
    enterPresses("card");
}

TEST_P(FocusRequestTest, WithoutAControlTheFocusStays) {
    run(R"(
        s = state { t = "" }
        root = Column { B "a", Text { "Only text", id = "label" }, Card { id = "card", Text "x" },
                        Button { "off", id = "off", enabled = false }, B "b",
                        TextField { id = "field", text = bind(s, "t") } })");
    frames();
    run("a:focus()");
    frames();
    for (const std::string_view id : {"label", "card", "off"}) {
        run(std::format("{}:focus()", id));
        frames();
        enterPresses("a"); // not b, the control after it
    }
    run("field:focus()");
    frames();
    run("label:focus()");
    frames();
    run(R"(ui.native.injectText("x"))");
    frames();
    run(R"(assert(s.t == "x", s.t))"); // the editing goes on
}

TEST_P(FocusRequestTest, OneThatIsNotShownYetTakesItWhenItShows) {
    run(R"(
        s = state { page = false, off = true }
        root = Column { B "a", Column { visible = function() return s.page end, B "b" } })");
    frames();
    run("a:focus()");
    frames();
    run("b:focus()");
    frames(10);
    enterPresses("a");
    run("s.page = true");
    frames();
    enterPresses("b");
    run("b:focus(); s.page = false; a:focus()"); // another one came after it
    frames();
    run("s.page = true");
    frames();
    enterPresses("a");
}

TEST_P(FocusRequestTest, ADialogsButtonAndWhatIsBehindTheDialog) {
    run(R"(
        s = state { open = false, t = "" }
        root = Column {
            B "a", TextField { id = "field", text = bind(s, "t") },
            Dialog { title = "Sure?", open = bind(s, "open"), Text "Really?", actions = { B "no", B "yes" } } })");
    frames();
    run("s.open = true; yes:focus()");
    frames(30);
    enterPresses("yes");
    run("field:focus()"); // behind the dialog: not yet
    frames();
    enterPresses("yes");
    run("s.open = false");
    // Fluent's fades out first.
    for (int i = 0; i < 40; ++i) {
        std::this_thread::sleep_for(std::chrono::milliseconds{10});
        frames(1);
    }
    run(R"(ui.native.injectText("x"))");
    frames();
    run(R"(assert(s.t == "x", s.t))");
}

TEST_P(FocusRequestTest, OneOutOfViewIsScrolledTo) {
    run(R"(
        rows = {}
        for i = 1, 200 do rows[i] = Button { "Row " .. i, onClicked = function() pressed = pressed .. i end } end
        root = ScrollView { id = "view", height = 200, Column(rows) })");
    frames();
    run(R"(assert(not rectOf(rows[150])); rows[150]:focus())"); // culled
    frames(8);
    run(R"(
        local r, v = rectOf(rows[150]), rectOf(view)
        assert(r and r.y >= v.y and r.y + r.height <= v.y + v.height, r and r.y)
        assert(not rectOf(rows[1])) -- and the others are culled again)");
    enterPresses("150");
}

// Nothing is culled while a request is looked for, but a ListView still builds only its range: not every delegate of
// its model.
TEST_P(FocusRequestTest, AListViewBuildsOnlyItsRangeMeanwhile) {
    run(R"(
        built = 0
        root = Column {
            B "a",
            ListView { height = 200, model = 10000, delegate = function(i)
                built = built + 1
                return Button { "Row " .. i }
            end } })");
    frames();
    run(R"(assert(built > 0 and built < 100, built); built = 0; a:focus())");
    frames(8);
    run(R"(assert(built < 100, built))");
    enterPresses("a");
}

TEST_P(FocusRequestTest, CalledWithoutItsElementItSaysSo) {
    run(R"(
        root = Column { B "a" }
        local ok, why = pcall(a.focus)
        assert(not ok and why:find("use element:focus", 1, true), why))");
}

// `focused` (opt-in, like `hovered`): true while the keyboard focus is on the element's control or inside it, with
// onFocusedChanged(self, focused) once per change; a bind() gets the write.
TEST_P(FocusRequestTest, FocusedTellsWhichFieldHasTheFocus) {
    run(R"(
        s = state { second = false }
        changes = {}
        root = Column {
            TextField { id = "first", text = "", focused = false },
            Column { id = "form", onFocusedChanged = function(_, f) changes[#changes + 1] = tostring(f) end,
                TextField { id = "second", text = "", focused = bind(s, "second") },
                B "ok" },
            B "after" })");
    frames();
    run(R"(assert(not first.focused and not s.second and #changes == 0, "nothing has the focus yet"))");
    run("first:focus()");
    frames();
    run(R"(assert(first.focused and not s.second and form.focused ~= true and #changes == 0, "first"))");
    press("Tab");
    run(R"(assert(not first.focused and s.second and form.focused, "second"))");
    press("Tab"); // the button inside the form: the form keeps it
    run(R"(assert(not s.second and form.focused and table.concat(changes, ",") == "true", table.concat(changes, ",")))");
    press("Tab"); // out of the form
    run(R"(assert(not form.focused and table.concat(changes, ",") == "true,false", table.concat(changes, ",")))");
    // A click into a field: it is typed in, so it has the focus (no ring shows).
    run(R"(
        local r, s = ui.rectOf(first), ui.native.dpiScale()
        cx, cy = (r.x + r.width / 2) * s, (r.y + r.height / 2) * s
        ui.native.injectMouse(cx, cy))");
    frames(1);
    run("ui.native.injectMouse(cx, cy, true)");
    frames(1);
    run("ui.native.injectMouse(cx, cy, false)");
    frames();
    run(R"(assert(first.focused and not form.focused, "clicked"))");
    press("Escape"); // done typing: no key goes there now
    run(R"(assert(not first.focused, "after Escape"))");
}

// A click on another element takes the focus from a field on the frame it goes down. The field's onFocusedChanged hides
// the row it is in and shows a title instead: the box under the pointer moves, but only on the frame after, so the
// press still goes to what was on screen.
TEST_P(FocusRequestTest, AFocusHandlerMovesNothingUnderAPress) {
    run(R"(
        s = state { typing = true }
        presses = 0
        root = Column {
            Row { visible = function() return s.typing end,
                TextField { id = "f", text = "", onFocusedChanged = function(_, on) if not on then s.typing = false end end } },
            Text { "title", visible = function() return not s.typing end },
            Box { id = "box", height = 16, onPressedChanged = function(_, p) if p then presses = presses + 1 end end,
                Text "row" } })");
    frames();
    run("f:focus()");
    frames();
    run(R"(assert(f.focused and s.typing, "typing"))");
    run(R"(
        local r, sc = ui.rectOf(box), ui.native.dpiScale()
        cx, cy = (r.x + r.width / 2) * sc, (r.y + 2) * sc
        ui.native.injectMouse(cx, cy))");
    frames(1);
    run("ui.native.injectMouse(cx, cy, true)");
    frames(1);
    run("ui.native.injectMouse(cx, cy, false)");
    frames();
    run(R"(assert(not s.typing, "the focus left the field"))");
    run(R"(assert(presses == 1, "presses: " .. presses))");
}

// The pointer leaves an element and presses another one on the same frame (a finger, a fast mouse). The first one's
// onHoveredChanged hides a spacer between them: the press still goes to the box that was under the pointer.
TEST_P(FocusRequestTest, AHoverHandlerMovesNothingUnderAPress) {
    run(R"(
        s = state { tall = true }
        presses = 0
        root = Column {
            Box { id = "a", height = 16, onHoveredChanged = function(_, h) if not h then s.tall = false end end, Text "a" },
            Box { height = 24, visible = function() return s.tall end },
            Box { id = "box", height = 16, onPressedChanged = function(_, p) if p then presses = presses + 1 end end,
                Text "row" } })");
    frames();
    run(R"(
        local r, sc = ui.rectOf(a), ui.native.dpiScale()
        ui.native.injectMouse((r.x + 4) * sc, (r.y + 4) * sc))");
    frames();
    run(R"(assert(a.hovered and s.tall, "hovered"))");
    run(R"(
        local r, sc = ui.rectOf(box), ui.native.dpiScale()
        cx, cy = (r.x + r.width / 2) * sc, (r.y + 2) * sc
        ui.native.injectMouse(cx, cy, true))");
    frames(1);
    run("ui.native.injectMouse(cx, cy, false)");
    frames();
    run(R"(assert(not s.tall, "hover left a"))");
    run(R"(assert(presses == 1, "presses: " .. presses))");
}

INSTANTIATE_TEST_SUITE_P(Designs, FocusRequestTest, ::testing::Values("material", "fluent"),
                         [](const auto& info) { return std::string{info.param}; });
