// The common pointer props, kept by the renderer on every visual element that asks: `pressed` (two-way, opt-in, like
// `hovered`), `onPressedChanged(self, pressed)`, and `onClicked(self, x, y)` on the types that don't declare their own.
// A press goes to the innermost element under the pointer that takes it: a control inside (a Button, a Slider) or a
// nested element with its own press keeps it from the outer one. Renders headless ImGui frames
// (tests/support/headless_frame.cppm) with the mouse, a finger and keys injected through `native`.
#include <gtest/gtest.h>

import std;

import imgui;
import imlui.lua.errors;
import imlui.theme.dpi;
import imlui.types.element;
import imlui.types.frame;
import imlui.types.type_builder;
import imlui.runtime.frame_request;
import imlui.input.pointer_input;
import imlui.types.props;
import imlui.runtime.touch_scroll;
import imlui.test.headless_frame;
import imlui.test.last_item_probe;

using namespace imlui;

namespace {

/// A plain w x h element that takes no input of its own (an ImGui::Dummy), and records where it was placed and the
/// visual props it rendered with.
class Pad final : public Element {
public:
    static void declare(TypeBuilder<Pad>& type) {
        type.property("w", &Pad::w, &Pad::setW).property("h", &Pad::h, &Pad::setH);
    }
    void render(Frame& frame) override {
        look = visualProps(frame.node());
        min = ImGui::GetCursorScreenPos();
        ImGui::Dummy({m_w, m_h});
    }
    [[nodiscard]] float w() const { return m_w; }
    void setW(float w) { m_w = w; }
    [[nodiscard]] float h() const { return m_h; }
    void setH(float h) { m_h = h; }

    VisualProps look;
    ImVec2 min{};

private:
    float m_w = 100.0f;
    float m_h = 40.0f;
};

class PointerPropsTest : public ::testing::Test {
protected:
    void SetUp() override {
        pointer::reset();
        touch::reset();
        m_h.registerType<Pad>("Pad");
        m_h.registerType<test::LastItemProbe>("Last");
        luaui::clearErrors();
    }
    void TearDown() override {
        pointer::reset();
        touch::reset();
        EXPECT_TRUE(luaui::errors().empty()) << luaui::errors().front();
    }
    void run(std::string_view code) { ASSERT_EQ(m_h.run(code), "") << code; }
    void check(std::string_view condition) {
        EXPECT_EQ(m_h.run(std::format("assert({0}, [[failed: {0}]])", condition)), "");
    }
    void frames(int n = 1) { m_h.renderFrames("root", n); }
    /// The mouse to (x, y), `down` pressed or released (or neither), then one frame.
    void mouse(float x, float y, std::optional<bool> down = std::nullopt) {
        run(std::format("native.injectMouse({}, {}{})", x, y, down ? (*down ? ", true" : ", false") : ""));
        frames();
    }
    void click(ImVec2 at) {
        mouse(at.x, at.y);
        mouse(at.x, at.y, true);
        mouse(at.x, at.y, false);
        frames();
    }
    Pad& pad(std::string_view name = "p") {
        Pad* p = m_h.instance<Pad>(name);
        EXPECT_NE(p, nullptr) << name;
        static Pad none;
        return p ? *p : none;
    }
    test::LastItemProbe& last(std::string_view name) {
        test::LastItemProbe* p = m_h.instance<test::LastItemProbe>(name);
        EXPECT_NE(p, nullptr) << name;
        static test::LastItemProbe none;
        return p ? *p : none;
    }
    static ImVec2 plus(ImVec2 a, float x, float y) { return {a.x + x, a.y + y}; }

    test::HeadlessFrame m_h{test::HeadlessFrame::Options{.builtins = true}};
};

} // namespace

// `pressed = false` asks for it: true from the frame the button goes down on the element, also while it is dragged
// out, false on the release; onPressedChanged runs once per change.
TEST_F(PointerPropsTest, PressedWhileHeldAndOncePerChange) {
    run(R"(
        changes = {}
        root = Column { Pad { id = "p", pressed = false,
                              onPressedChanged = function(self, v) changes[#changes + 1] = v end },
                        Pad { id = "below", h = 200 } })");
    frames(2);
    const ImVec2 at = plus(pad().min, 20.0f, 10.0f);
    mouse(at.x, at.y);
    check("p.pressed == false and #changes == 0");
    mouse(at.x, at.y, true);
    check("p.pressed == true and #changes == 1 and changes[1] == true");
    frames(3);
    mouse(at.x, at.y + 100.0f); // dragged out, still held
    check("p.pressed == true and #changes == 1");
    mouse(at.x, at.y + 100.0f, false);
    check("p.pressed == false and #changes == 2 and changes[2] == false");
    frames(3);
    check("#changes == 2");
}

// One element table in two places is one element, pressed while either copy is: a copy that isn't (a disabled one)
// doesn't undo it, whichever copy comes first and whichever is pressed. (It did: `pressed` flipped twice a frame while
// held, onPressedChanged ran on each flip, and each asked for a frame.)
TEST_F(PointerPropsTest, AnElementInTwoPlacesIsPressedWhileEitherCopyIs) {
    struct Case {
        const char* name;
        bool pressFirst;
        const char* disabled; // "first", "second" or "" (none)
    };
    for (const Case& c :
         {Case{"a", true, ""}, Case{"b", false, ""}, Case{"c", false, "first"}, Case{"d", true, "second"}}) {
        SCOPED_TRACE(std::format("press the {} copy, disabled: '{}'", c.pressFirst ? "first" : "second", c.disabled));
        const std::string first = std::format("first_{}", c.name), second = std::format("second_{}", c.name);
        run(std::format(R"(
            changes = {{}}
            inTwo = Pad {{ pressed = false, onPressedChanged = function(self, v) changes[#changes + 1] = v end }}
            root = Column {{ spacing = 0,
                Last {{ id = "{}", enabled = {}, inTwo }},
                Last {{ id = "{}", enabled = {}, inTwo }},
                Pad {{ id = "below_{}", h = 200 }} }})",
                        first, std::string_view{c.disabled} == "first" ? "false" : "true", second,
                        std::string_view{c.disabled} == "second" ? "false" : "true", c.name));
        frames(3);
        ASSERT_GT(last(second).min().y, last(first).min().y);
        const ImVec2 at = last(c.pressFirst ? first : second).center();
        mouse(at.x, at.y);
        check("inTwo.pressed == false and #changes == 0");
        mouse(at.x, at.y, true);
        check("inTwo.pressed == true and #changes == 1 and changes[1] == true");
        for (int i = 0; i < 10; ++i) {
            frames();
            check("inTwo.pressed == true and #changes == 1");
        }
        mouse(at.x, at.y + 100.0f); // dragged out, still held
        check("inTwo.pressed == true and #changes == 1");
        mouse(at.x, at.y + 100.0f, false);
        check("inTwo.pressed == false and #changes == 2 and changes[2] == false");
        frames(5);
        check("inTwo.pressed == false and #changes == 2");
    }
}

// onClicked on an element type that declares none: press and release on its rect, with the position in dp relative
// to the element; a release outside cancels it.
TEST_F(PointerPropsTest, ClickedWithPositionAndCanceledOutside) {
    run(R"(
        clicks = {}
        root = Column { Pad { id = "p", onClicked = function(self, x, y) clicks[#clicks + 1] = { x, y } end },
                        Pad { id = "below", h = 200 } })");
    frames(2);
    const ImVec2 at = plus(pad().min, 30.0f, 12.0f);
    click(at);
    check("#clicks == 1");
    const float s = dpiScale();
    check(
        std::format("math.abs(clicks[1][1] - {}) < 1e-3 and math.abs(clicks[1][2] - {}) < 1e-3", 30.0f / s, 12.0f / s));
    mouse(at.x, at.y, true);
    mouse(at.x, at.y + 100.0f);
    mouse(at.x, at.y + 100.0f, false);
    frames();
    check("#clicks == 1");
    // Out and back in before the release: a click, as a button does.
    mouse(at.x, at.y, true);
    mouse(at.x, at.y + 100.0f);
    mouse(at.x, at.y);
    mouse(at.x, at.y, false);
    check("#clicks == 2");
}

// A Button inside a clickable Card takes the press: the Card neither presses nor clicks. The Card's own padding does.
TEST_F(PointerPropsTest, AnInnerButtonWins) {
    run(R"(
        cardClicks, btnClicks, cardPressed = 0, 0, false
        root = Column { Last { id = "c", Card { id = "card", width = 300, pressed = false,
                                   onPressedChanged = function(self, v) if v then cardPressed = true end end,
                                   onClicked = function() cardClicks = cardClicks + 1 end,
                                   Last { id = "b", Button { id = "button", "Inside", pressed = false,
                                                             onClicked = function() btnClicks = btnClicks + 1 end } } } },
                        Pad { id = "below", h = 200 } })");
    frames(3);
    const ImVec2 b = last("b").center();
    mouse(b.x, b.y);
    mouse(b.x, b.y, true);
    check("button.pressed == true and card.pressed == false");
    mouse(b.x, b.y, false);
    frames();
    check("btnClicks == 1 and cardClicks == 0 and not cardPressed");
    const ImVec2 pad = {last("c").max().x - 4.0f, last("c").max().y - 4.0f};
    click(pad);
    check("btnClicks == 1 and cardClicks == 1 and cardPressed");
}

// A clickable Card inside another: the inner one takes the press over its rect, the outer one elsewhere.
TEST_F(PointerPropsTest, ANestedClickableCardWins) {
    run(R"(
        outer, inner = 0, 0
        root = Column { Last { id = "o", Card { width = 300, onClicked = function() outer = outer + 1 end,
                                   Last { id = "i", Card { onClicked = function() inner = inner + 1 end,
                                                           Text { "Inner" } } } } },
                        Pad { id = "below", h = 200 } })");
    frames(3);
    click(last("i").center());
    check("inner == 1 and outer == 0");
    click({last("o").max().x - 4.0f, last("o").max().y - 4.0f});
    check("inner == 1 and outer == 1");
}

// A Slider in a clickable Card: dragging it moves the slider and doesn't click the card.
TEST_F(PointerPropsTest, AnInnerSliderWins) {
    run(R"(
        s, card = state { v = 0 }, 0
        root = Column { Card { width = 300, onClicked = function() card = card + 1 end,
                               Last { id = "sl", Slider { value = bind(s, "v"), width = 200 } } },
                        Pad { id = "below", h = 200 } })");
    frames(3);
    const test::LastItemProbe& sl = last("sl");
    const float y = sl.center().y;
    mouse(sl.min().x + 150.0f, y);
    mouse(sl.min().x + 150.0f, y, true);
    mouse(sl.min().x + 160.0f, y);
    mouse(sl.min().x + 160.0f, y, false);
    frames();
    check("s.v > 0.5 and card == 0");
}

// Types with their own onClicked keep it: a Button's gets no position and fires once, a Canvas's gets its own.
TEST_F(PointerPropsTest, OwnOnClickedIsUnchanged) {
    run(R"(
        btn, canvas = {}, {}
        root = Column { Last { id = "b", Button { "B", onClicked = function(self, ...) btn[#btn + 1] = select('#', ...) end } },
                        Last { id = "cv", Canvas { height = 50, onClicked = function(self, x, y) canvas[#canvas + 1] = x end } },
                        Pad { id = "below", h = 200 } })");
    frames(3);
    click(last("b").center());
    check("#btn == 1 and btn[1] == 0");
    click(plus(last("cv").min(), 10.0f, 10.0f));
    check(std::format("#canvas == 1 and math.abs(canvas[1] - {}) < 1e-3", 10.0f / dpiScale()));
}

// `enabled = false` (its own or an ancestor's) takes no press and no click.
TEST_F(PointerPropsTest, DisabledDoesntPress) {
    run(R"(
        clicks = 0
        root = Column { spacing = 0,
            Pad { id = "p", enabled = false, pressed = false, onClicked = function() clicks = clicks + 1 end },
            Column { enabled = false, Pad { id = "q", pressed = false, onClicked = function() clicks = clicks + 1 end } },
            Pad { id = "below", h = 200 } })");
    frames(2);
    for (const char* name : {"p", "q"}) {
        const ImVec2 at = plus(pad(name).min, 10.0f, 10.0f);
        mouse(at.x, at.y);
        mouse(at.x, at.y, true);
        check(std::format("{}.pressed == false", name));
        mouse(at.x, at.y, false);
        frames();
    }
    check("clicks == 0");
}

// An element that plays its `exit` is inert: no press, no click.
TEST_F(PointerPropsTest, InertWhileExitingDoesntPress) {
    run(R"(
        s, clicks = state { on = true }, 0
        root = Column { Pad { id = "p", visible = function() return s.on end, exit = { opacity = 0 },
                              transition = { opacity = 500 }, pressed = false,
                              onClicked = function() clicks = clicks + 1 end },
                        Pad { id = "below", h = 200 } })");
    frames(2);
    const ImVec2 at = plus(pad().min, 10.0f, 10.0f);
    click(at);
    check("clicks == 1");
    run("s.on = false");
    frames();
    ASSERT_TRUE(pad().look.exiting);
    mouse(at.x, at.y);
    mouse(at.x, at.y, true);
    check("p.pressed == false");
    mouse(at.x, at.y, false);
    frames();
    check("clicks == 1");
}

// A bind() gets the write.
TEST_F(PointerPropsTest, BindGetsTheWrite) {
    run(R"(
        s = state { down = false }
        root = Column { Pad { id = "p", pressed = bind(s, "down") }, Pad { id = "below", h = 200 } })");
    frames(2);
    const ImVec2 at = plus(pad().min, 10.0f, 10.0f);
    mouse(at.x, at.y);
    mouse(at.x, at.y, true);
    check("s.down == true");
    mouse(at.x, at.y, false);
    check("s.down == false");
}

// A function binding keeps its own value; the handler hears of each change once, against the state last given.
TEST_F(PointerPropsTest, AFunctionBindingHearsOfEachChangeOnce) {
    run(R"(
        changes = {}
        root = Column { Pad { id = "p", pressed = function() return false end,
                              onPressedChanged = function(self, v) changes[#changes + 1] = v end },
                        Pad { id = "below", h = 200 } })");
    frames(2);
    const ImVec2 at = plus(pad().min, 10.0f, 10.0f);
    mouse(at.x, at.y);
    mouse(at.x, at.y, true);
    frames(5);
    check("#changes == 1 and changes[1] == true");
    mouse(at.x, at.y, false);
    frames(5);
    check("#changes == 2 and changes[2] == false");
}

// `pressed` read by a `scale` binding with a `transition`: the scale eases to its pressed value, and back.
TEST_F(PointerPropsTest, PressedDrivesAnEasedScale) {
    run(R"(
        p = Pad { id = "p", pressed = false, scale = function() return p.pressed and 0.5 or 1 end,
                  transition = { scale = { duration = 250, easing = "linear" } } }
        root = Column { p, Pad { id = "below", h = 200 } })");
    frames(2);
    const ImVec2 at = plus(pad().min, 50.0f, 20.0f);
    mouse(at.x, at.y);
    mouse(at.x, at.y, true);
    frames(3);
    EXPECT_LT(pad().look.scaleX, 1.0f);
    EXPECT_GT(pad().look.scaleX, 0.5f);
    frames(30); // still held: hit-testing stays on the laid-out rect, so the shrunk drawing keeps the press
    EXPECT_FLOAT_EQ(pad().look.scaleX, 0.5f);
    check("p.pressed == true");
    mouse(at.x, at.y, false);
    frames(3);
    EXPECT_GT(pad().look.scaleX, 0.5f);
    frames(30);
    EXPECT_FLOAT_EQ(pad().look.scaleX, 1.0f);
}

// A touch drag that a scroll view takes doesn't click (nor stays pressed); a tap does.
TEST_F(PointerPropsTest, ATouchScrollDoesntClick) {
    run(R"(
        clicks, pressedSeen = {}, false
        local items = {}
        for i = 1, 20 do
            items[i] = Pad { w = 300, h = 50, pressed = false,
                             onPressedChanged = function(self, v) if v then pressedSeen = true end end,
                             onClicked = function() clicks[i] = (clicks[i] or 0) + 1 end }
        end
        root = ScrollView { id = "view", height = 200, spacing = 0, Column { spacing = 0, table.unpack(items) } })");
    frames(2);
    const auto touchAt = [&](std::string_view phase, float x, float y) {
        run(std::format("native.injectTouch(1, '{}', {}, {})", phase, x, y));
    };
    touchAt("down", 100.0f, 150.0f);
    frames(2);
    for (int i = 1; i <= 10; ++i) {
        touchAt("move", 100.0f, 150.0f - 10.0f * static_cast<float>(i));
        frames();
    }
    frames(10);
    touchAt("up", 100.0f, 50.0f);
    frames(3);
    run("n = 0; for _, c in pairs(clicks) do n = n + c end");
    check("n == 0");
    run("pressedNow = false; for _, item in ipairs(view[1]) do if item.pressed then pressedNow = true end end");
    check("not pressedNow");
    EXPECT_FALSE(touch::scrolling());

    run("clicks = {}");
    touchAt("down", 100.0f, 30.0f);
    frames(2);
    touchAt("up", 100.0f, 30.0f);
    frames(2);
    run("n = 0; for _, c in pairs(clicks) do n = n + c end");
    check("n == 1");
}

// A later Box layer over a clickable element keeps the pointer: its button clicks, the element under it doesn't.
TEST_F(PointerPropsTest, AnUpperBoxLayerKeepsThePointer) {
    run(R"(
        lower, top = 0, 0
        root = Column { Box { width = 300, height = 200,
                              Card { width = 300, height = 200, onClicked = function() lower = lower + 1 end },
                              Last { id = "t", anchor = "center",
                                     Button { "Top", onClicked = function() top = top + 1 end } } },
                        Pad { id = "below", h = 200 } })");
    for (int i = 0; i < 5; ++i)
        frames();
    click(last("t").center());
    check("top == 1 and lower == 0");
}

// Keyboard: Tab reaches an element with a common onClicked, and Space clicks it at its center.
TEST_F(PointerPropsTest, SpaceClicksAFocusedClickableElement) {
    run(R"(
        clicks = {}
        root = Column { Pad { id = "p", w = 100, h = 40,
                              onClicked = function(self, x, y) clicks[#clicks + 1] = { x, y } end } })");
    frames(2);
    for (const char* key : {"Tab", "Space"}) {
        run(std::format(R"(ui.native.injectKey("{0}", true); ui.native.injectKey("{0}", false))", key));
        frames(4);
    }
    check("#clicks == 1");
    const float s = dpiScale();
    check(
        std::format("math.abs(clicks[1][1] - {}) < 1e-3 and math.abs(clicks[1][2] - {}) < 1e-3", 50.0f / s, 20.0f / s));
}

// A click gives the clicked element the keyboard focus, as it does a Button. ImGui's first Tab after the mouse
// (no nav cursor shown) shows the cursor on the focused item, so Space then clicks the same one; the next Tab goes on
// to the one after it.
TEST_F(PointerPropsTest, AClickFocusesTheElementAsItDoesAButton) {
    for (const bool buttons : {true, false}) {
        SCOPED_TRACE(buttons ? "Button" : "onClicked");
        const char* tag = buttons ? "b" : "c";
        run(std::format(R"(
            clicked = ""
            local function item(name)
                local onClicked = function() clicked = clicked .. name end
                return Last {{ id = "{0}" .. name,
                              {1} and Button {{ name, onClicked = onClicked }}
                                  or Card {{ width = 100, height = 40, onClicked = onClicked }} }}
            end
            root = Column {{ item("a"), item("b"), item("c") }})",
                        tag, buttons ? "true" : "false"));
        frames(3);
        click(last(std::format("{}a", tag)).center());
        check(R"(clicked == "a")");
        const auto press = [&](const char* key) {
            run(std::format(R"(ui.native.injectKey("{0}", true); ui.native.injectKey("{0}", false))", key));
            frames(4);
        };
        press("Tab");
        press("Space");
        check(R"(clicked == "aa")");
        press("Tab");
        press("Space");
        check(R"(clicked == "aab")");
    }
}

// A Table row inside a clickable Card is clicked, not the card: the row's Selectable allows overlap, and ImGui would
// let the card's press item, submitted later, take the hover from it (the row was then never hovered again).
TEST_F(PointerPropsTest, ATableRowInAClickableCardIsClicked) {
    run(R"(
        card, row = 0, 0
        root = Column { Card { width = 300, onClicked = function() card = card + 1 end,
                               Last { id = "t", Table { columns = { "a" }, rows = { { "1" }, { "2" } },
                                                        onRowClicked = function(_, r) row = r end } } },
                        Pad { id = "below", h = 200 } })");
    frames(3);
    const test::LastItemProbe& t = last("t");
    click({(t.min().x + t.max().x) * 0.5f, t.max().y - 10.0f});
    check("row == 2 and card == 0");
}

// An element that stops rendering while it is pressed (hidden, or hidden by its own onPressedChanged) is released:
// `pressed` goes false (a bind() writes its source) and onPressedChanged(false) runs, as on a release.
TEST_F(PointerPropsTest, ItIsReleasedWhenItStopsRenderingMidPress) {
    for (const bool byHandler : {false, true}) {
        SCOPED_TRACE(byHandler ? "hidden by its handler" : "hidden");
        run(std::format(R"(
            s = state {{ locked = false, talking = false }}
            log = {{}}
            root = Column {{ Pad {{ id = "{0}", pressed = bind(s, "talking"),
                                   visible = function() return not s.locked end,
                                   onPressedChanged = function(_, v)
                                       log[#log + 1] = tostring(v)
                                       if {1} and v then s.locked = true end
                                   end }},
                            Pad {{ h = 200 }} }})",
                        byHandler ? "ph" : "p", byHandler ? "true" : "false"));
        frames(2);
        const ImVec2 at = plus(pad(byHandler ? "ph" : "p").min, 10.0f, 10.0f);
        mouse(at.x, at.y);
        mouse(at.x, at.y, true);
        check("s.talking == true");
        if (!byHandler) run("s.locked = true");
        frames(3);
        check("s.talking == false");
        check(R"(table.concat(log, ",") == "true,false")");
        mouse(at.x, at.y, false);
        frames(2);
        check(R"(table.concat(log, ",") == "true,false")");
    }
}

// An element that stops asking for `pressed` while held and keeps rendering is forgotten: when it stops rendering
// later, nothing writes `pressed = false` onto it or calls onPressedChanged.
TEST_F(PointerPropsTest, ItIsForgottenWhenItStopsAskingMidPress) {
    run(R"(
        s = state { shown = true }
        log = {}
        root = Column { Pad { id = "p", pressed = false, visible = function() return s.shown end,
                              onPressedChanged = function(_, v) log[#log + 1] = tostring(v) end },
                        Pad { h = 200 } })");
    frames(2);
    const ImVec2 at = plus(pad().min, 10.0f, 10.0f);
    mouse(at.x, at.y);
    mouse(at.x, at.y, true);
    check("p.pressed == true");
    run("handler = p.onPressedChanged; p.pressed = nil; p.onPressedChanged = nil");
    frames(2); // still held, rendered, no longer asking
    run("p.onPressedChanged = handler; s.shown = false"); // a handler again, but it no longer renders
    frames(3);
    check("p.pressed == nil");
    check(R"(table.concat(log, ",") == "true")");
    mouse(at.x, at.y, false);
    frames(2);
    check(R"(table.concat(log, ",") == "true")");
}

// A press on a TextField's padding inside a clickable Card is the field's: the card isn't pressed or clicked.
TEST_F(PointerPropsTest, APressOnATextFieldsPaddingIsntTheCards) {
    run(R"(
        card = 0
        root = Column { Card { width = 300, onClicked = function() card = card + 1 end,
                               Last { id = "f", TextField { label = "Name", width = 260 } } },
                        Pad { id = "below", h = 200 } })");
    frames(3);
    const test::LastItemProbe& f = last("f");
    click({f.min().x + 4.0f, (f.min().y + f.max().y) * 0.5f}); // left of the input, in the container's padding
    check("card == 0");
}

// Disabled, or starting its exit, while held, an element is released, also with the pointer outside its rect.
TEST_F(PointerPropsTest, DisabledOrExitingMidPressIsReleased) {
    for (const bool exits : {false, true}) {
        SCOPED_TRACE(exits ? "exiting" : "disabled");
        run(std::format(R"(
            s = state {{ off = false }}
            root = Column {{ Pad {{ id = "{0}", pressed = false, {1} }},
                            Pad {{ h = 200 }} }})",
                        exits ? "pe" : "p", exits ? "visible = function() return not s.off end, exit = { opacity = 0 }, "
                                "transition = { opacity = 2000 }"
                              : "enabled = function() return not s.off end"));
        const char* name = exits ? "pe" : "p";
        frames(2);
        const ImVec2 at = plus(pad(name).min, 10.0f, 10.0f);
        mouse(at.x, at.y);
        mouse(at.x, at.y, true);
        check(std::format("{}.pressed == true", name));
        mouse(at.x, at.y + 100.0f); // dragged out, still down
        check(std::format("{}.pressed == true", name));
        run("s.off = true");
        frames(3);
        check(std::format("{}.pressed == false", name));
        mouse(at.x, at.y + 100.0f, false);
        frames(2);
    }
}

// A clickable element focused with Tab shows its `tooltip`, as a hovered one does.
TEST_F(PointerPropsTest, AFocusedClickableElementShowsItsTooltip) {
    run(R"(root = Column { Pad { id = "p", tooltip = "Hint", onClicked = function() end } })");
    const auto tooltipShown = [] {
        for (const ImGuiWindow* w : ImGui::GetCurrentContext()->Windows)
            if ((w->Flags & ImGuiWindowFlags_Tooltip) != 0 && w->Active) return true;
        return false;
    };
    frames(2);
    EXPECT_FALSE(tooltipShown());
    run(R"(ui.native.injectKey("Tab", true); ui.native.injectKey("Tab", false))");
    frames(90);
    EXPECT_TRUE(tooltipShown());
}

// A press on an element with `pressed` only (no common onClicked, so not a Tab stop) leaves the keyboard focus where
// it was: on the Button clicked before, which the next Tab shows and Space clicks.
TEST_F(PointerPropsTest, APressedOnlyPressKeepsTheKeyboardFocus) {
    run(R"(
        clicked = ""
        local function b(name)
            return Last { id = name, Button { name, onClicked = function() clicked = clicked .. name end } }
        end
        root = Column { b("a"), b("b"), Pad { id = "p", pressed = false }, Pad { id = "below", h = 200 } })");
    frames(3);
    click(last("b").center());
    click(plus(pad().min, 10.0f, 10.0f));
    check(R"(clicked == "b")");
    for (const char* key : {"Tab", "Space"}) {
        run(std::format(R"(ui.native.injectKey("{0}", true); ui.native.injectKey("{0}", false))", key));
        frames(4);
    }
    check(R"(clicked == "bb")");
}

// Without any of the props, nothing is written and nothing changes.
TEST_F(PointerPropsTest, NoPropsNoChange) {
    run(R"(root = Column { Pad { id = "p" }, Last { id = "b", Button { id = "btn", "B" } },
                           Pad { id = "below", h = 200 } })");
    frames(2);
    click(plus(pad().min, 10.0f, 10.0f));
    click(last("b").center());
    check("rawget(p, 'pressed') == nil and rawget(btn, 'pressed') == nil");
}

// A button that disables itself when clicked (imlui-steam's Refresh, disabled while it scans) keeps its tooltip on every
// frame: pressed, released, disabled and enabled again. ImGui's tooltip delay follows the item's ID, which a group's
// changes with what is active in it; the tooltip blinked out for a frame on the press and on the first disabled one.
TEST_F(PointerPropsTest, ATooltipStaysWhileItsButtonIsPressedAndDisablesItself) {
    for (const char* design : {"material", "fluent"}) {
        SCOPED_TRACE(design);
        run(std::format(R"(theme {{ design = "{0}" }}
            s = state {{ busy = false }}
            root = Column {{ Last {{ id = "{0}", IconButton {{ icon = "refresh", tooltip = "Scan again",
                enabled = function() return not s.busy end,
                onClicked = function() s.busy = true end }} }} }})", design));
        const auto shown = [] {
            for (const ImGuiWindow* w : ImGui::GetCurrentContext()->Windows)
                if ((w->Flags & ImGuiWindowFlags_Tooltip) != 0 && w->Active) return true;
            return false;
        };
        frames(3);
        const ImVec2 at = last(design).center();
        mouse(at.x, at.y);
        frames(90);
        ASSERT_TRUE(shown());
        std::string trace;
        mouse(at.x, at.y, true);
        trace += shown() ? '1' : '0';
        mouse(at.x, at.y, false);
        trace += shown() ? '1' : '0';
        check("s.busy == true");
        for (int i = 0; i < 30; ++i) {
            frames();
            trace += shown() ? '1' : '0';
        }
        run("s.busy = false");
        for (int i = 0; i < 30; ++i) {
            frames();
            trace += shown() ? '1' : '0';
        }
        EXPECT_EQ(trace, std::string(trace.size(), '1')) << "a 0 is a frame without the tooltip";
        mouse(at.x + 400.0f, at.y + 400.0f);
        frames(5);
        EXPECT_FALSE(shown());
    }
}

// A tooltip without a text (a binding that returns nil or "") isn't shown, and shows once there is one.
TEST_F(PointerPropsTest, AnEmptyTooltipIsNotShown) {
    for (const char* design : {"material", "fluent"}) {
        SCOPED_TRACE(design);
        run(std::format(R"(theme {{ design = "{0}" }}
            s = state {{ tip = false }}
            root = Column {{ Last {{ id = "{0}",
                Button {{ "Hover", tooltip = function() return s.tip or nil end }} }} }})",
                                 design));
        const auto shown = [] {
            return std::ranges::any_of(ImGui::GetCurrentContext()->Windows, [](const ImGuiWindow* w) {
                return (w->Flags & ImGuiWindowFlags_Tooltip) != 0 && w->Active;
            });
        };
        frames(3);
        const ImVec2 at = last(design).center();
        mouse(at.x, at.y);
        frames(90);
        EXPECT_FALSE(shown());
        run("s.tip = ''");
        frames(90);
        EXPECT_FALSE(shown());
        run("s.tip = 'A tip'");
        frames(90);
        EXPECT_TRUE(shown());
        mouse(at.x + 400.0f, at.y + 400.0f);
        frames(5);
    }
}

// A tooltip is placed at its element, not at the mouse: centered on it, 4dp above it, where it stays while the mouse
// moves over the element; below it when the window has no room above (an element at the window's top).
TEST_F(PointerPropsTest, ATooltipIsPlacedAtItsElementNotAtTheMouse) {
    for (const char* design : {"material", "fluent"}) {
        SCOPED_TRACE(design);
        run(std::format(R"(theme {{ design = "{0}" }}
            root = Column {{ Last {{ id = "top_{0}", Button {{ "Top", tooltip = "At the top" }} }},
                            Pad {{ h = 200 }},
                            Last {{ id = "mid_{0}", Button {{ "A wider button here", tooltip = "Placed above" }} }} }})",
                                 design));
        const auto tip = []() -> const ImGuiWindow* {
            for (const ImGuiWindow* w : ImGui::GetCurrentContext()->Windows)
                if ((w->Flags & ImGuiWindowFlags_Tooltip) != 0 && w->Active) return w;
            return nullptr;
        };
        frames(3);
        const test::LastItemProbe& mid = last(std::string{"mid_"} + design);
        const ImVec2 lo = mid.min(), hi = mid.max();
        mouse(lo.x + 5.0f, lo.y + 5.0f);
        frames(90);
        const ImGuiWindow* w = tip();
        ASSERT_NE(w, nullptr);
        const ImVec2 at = w->Pos;
        EXPECT_NEAR(w->Pos.y + w->Size.y, lo.y - dp(4), 1.5f); // above, 4dp away
        EXPECT_NEAR(w->Pos.x + w->Size.x * 0.5f, (lo.x + hi.x) * 0.5f, 1.5f); // centered
        mouse(hi.x - 5.0f, hi.y - 5.0f); // the mouse moves over the element: the tooltip stays
        frames(3);
        ASSERT_NE(tip(), nullptr);
        EXPECT_EQ(tip()->Pos.x, at.x);
        EXPECT_EQ(tip()->Pos.y, at.y);

        const test::LastItemProbe& top = last(std::string{"top_"} + design);
        mouse(top.min().x + 5.0f, top.min().y + 5.0f);
        frames(90);
        ASSERT_NE(tip(), nullptr);
        EXPECT_NEAR(tip()->Pos.y, top.max().y + dp(4), 1.5f); // no room above: below
        mouse(hi.x + 600.0f, hi.y + 600.0f);
        frames(5);
    }
}
