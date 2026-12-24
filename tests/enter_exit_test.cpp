// Tests for the common `enter` and `exit` props (imlui.types.presence): an element that appears starts its visual props
// at its `enter` values, one that goes (`visible = false`, or taken out of an If, a Loader or a Repeater) keeps
// rendering in its slot, without input, while they move to its `exit` values, and is gone once they settle. Renders
// headless ImGui frames (tests/support/headless_frame.cppm) 1/64 s apart, so a 250 ms linear tween moves 1/16 a frame.
#include <gtest/gtest.h>

import std;

import imgui;
import imlui.lua.errors;
import imlui.types.element;
import imlui.types.frame;
import imlui.types.type_builder;
import imlui.runtime.frame_request;
import imlui.types.presence;
import imlui.types.props;
import imlui.widgets.theme_access;
import imlui.test.headless_frame;
import imlui.test.last_item_probe;

using namespace imlui;

namespace {

constexpr float dt = 1.0f / 64.0f;

/// Renders of every Probe, all frames together: a test resets it and counts the probes a frame rendered.
int probeRenders = 0;

/// A visual element that records, each frame it renders, its visual props, where it was placed, whether its item takes
/// input and looks disabled, and counts its renders and clicks. It is a 100 x 20 px button.
class Probe final : public Element {
public:
    static void declare(TypeBuilder<Probe>&) {}
    void render(Frame& frame) override {
        look = visualProps(frame.node());
        top = ImGui::GetCursorScreenPos().y;
        left = ImGui::GetCursorScreenPos().x;
        if (ImGui::InvisibleButton("hit", {100.0f, 20.0f})) ++clicks;
        flagged = (ImGui::GetItemFlags() & ImGuiItemFlags_Disabled) != 0;
        looksDisabled = widgets::itemDisabled();
        renderedOn = ImGui::GetFrameCount();
        ++renders;
        ++probeRenders;
    }

    VisualProps look;
    float top = 0.0f;
    float left = 0.0f;
    int clicks = 0;
    bool flagged = false;       ///< its item has the disabled flag (takes no input)
    bool looksDisabled = false; ///< widgets::itemDisabled(): it would draw the disabled colors
    int renderedOn = -1;        ///< the last frame it rendered
    int renders = 0;
};

class EnterExitTest : public ::testing::Test {
protected:
    void SetUp() override {
        m_h.registerType<Probe>("Probe");
        m_h.registerType<test::LastItemProbe>("Last");
        luaui::clearErrors();
    }
    void TearDown() override {
        if (m_expectErrors) return;
        EXPECT_TRUE(luaui::errors().empty()) << luaui::errors().front();
    }
    void run(std::string_view code) { ASSERT_EQ(m_h.run(code), ""); }
    /// One frame; returns whether it asked for another.
    bool frame() {
        clearFrameRequests();
        m_h.renderFrame("root");
        return secondsUntilFrame() == 0.0;
    }
    void frames(int n) {
        for (int i = 0; i < n; ++i)
            frame();
    }
    /// Frames until one asks for no other (at most `limit`); returns how many ran.
    int framesUntilIdle(int limit = 2000) {
        int n = 0;
        for (bool asked = true; asked && n < limit; ++n)
            asked = frame();
        return n;
    }
    Probe& probe(std::string_view name = "p") {
        Probe* p = m_h.instance<Probe>(name);
        EXPECT_NE(p, nullptr) << name;
        static Probe none;
        return p ? *p : none;
    }
    /// How many probes one more frame renders.
    int probesNextFrame() {
        probeRenders = 0;
        frame();
        return probeRenders;
    }
    /// Whether the probe rendered on the frame just rendered.
    bool rendered(std::string_view name = "p") { return probe(name).renderedOn == ImGui::GetFrameCount(); }

    test::HeadlessFrame m_h{test::HeadlessFrame::Options{.deltaTime = dt, .builtins = true}};
    bool m_expectErrors = false;
};

/// A linear 250 ms opacity: 1/16 a frame.
constexpr std::string_view linear = R"(transition = { opacity = { duration = 250, easing = "linear" } })";

} // namespace

// Shown again after it was hidden, an element starts at its `enter` values and moves to what its props resolve to:
// `opacity` by its transition, `offsetY` (which `transition` doesn't name) by the default 200 ms tween. Then it rests,
// and asks for no frame.
TEST_F(EnterExitTest, EnterPlaysWhenVisibleTurnsTrue) {
    run(std::string{R"(
        s = state { on = false }
        root = Column { Probe { id = "p", visible = function() return s.on end,
                                enter = { opacity = 0, offsetY = 12 }, )"} +
        std::string{linear} + " } }");
    frames(2);
    EXPECT_FALSE(rendered());
    run("s.on = true");
    frame();
    ASSERT_TRUE(rendered());
    EXPECT_FLOAT_EQ(probe().look.opacity, 1.0f / 16.0f);
    EXPECT_GT(probe().look.offsetY, 0.0f);
    EXPECT_LT(probe().look.offsetY, 12.0f);
    EXPECT_FALSE(probe().look.exiting);
    frames(7);
    EXPECT_FLOAT_EQ(probe().look.opacity, 0.5f);
    frames(8);
    EXPECT_EQ(probe().look.opacity, 1.0f);
    EXPECT_EQ(probe().look.offsetY, 0.0f);
    EXPECT_LE(framesUntilIdle(), 2);
}

// An element's first frame plays its enter too, also on the tree's first frame (the app's start), unless it says
// `enterOnStart = false`; an element that first appears later plays it whatever `enterOnStart` says.
TEST_F(EnterExitTest, EnterPlaysOnFirstShow) {
    run(std::string{R"(
        s = state { late = false }
        root = Column {
            Probe { id = "p", enter = { opacity = 0 }, )"} +
        std::string{linear} + R"( },
            Probe { id = "q", enter = { opacity = 0 }, enterOnStart = false, )" +
        std::string{linear} + R"( },
            Probe { id = "r", visible = function() return s.late end, enter = { opacity = 0 }, enterOnStart = false,
                    )" +
        std::string{linear} + R"( } })");
    frame();
    EXPECT_FLOAT_EQ(probe("p").look.opacity, 1.0f / 16.0f);
    EXPECT_EQ(probe("q").look.opacity, 1.0f);
    EXPECT_FALSE(rendered("r"));
    frames(3);
    run("s.late = true");
    frame();
    EXPECT_FLOAT_EQ(probe("r").look.opacity, 1.0f / 16.0f);
}

// `visible = false` keeps the element rendering in its slot while its props move to the `exit` values; once there, it
// is gone on the next frame (what follows moves up), and nothing asks for frames any more.
TEST_F(EnterExitTest, ExitKeepsRenderingAndThenIsRemoved) {
    run(std::string{R"(
        s = state { on = true }
        root = Column { Probe { id = "p", visible = function() return s.on end, exit = { opacity = 0, scale = 0.5 },
                                )"} +
        std::string{linear} + R"( },
                        Probe { id = "after" } })");
    frames(3);
    const float afterTop = probe("after").top;
    const float pTop = probe("p").top;
    run("s.on = false");
    frame();
    ASSERT_TRUE(rendered());
    EXPECT_TRUE(probe().look.exiting);
    EXPECT_FLOAT_EQ(probe().look.opacity, 15.0f / 16.0f);
    EXPECT_LT(probe().look.scaleX, 1.0f);    // the default tween
    EXPECT_EQ(probe("after").top, afterTop); // the slot stays
    frames(15);
    ASSERT_TRUE(rendered());
    EXPECT_EQ(probe().look.opacity, 0.0f);
    EXPECT_EQ(probe("after").top, afterTop);
    frame();
    EXPECT_FALSE(rendered());
    EXPECT_EQ(probe("after").top, pTop); // collapsed at once
    EXPECT_LE(framesUntilIdle(), 2);
    frames(3);
    EXPECT_FALSE(rendered());
}

// While it exits, the element takes no input (a click on it does nothing) but doesn't look disabled; a disabled child
// in it still does.
TEST_F(EnterExitTest, NoInputWhileExiting) {
    run(R"(
        s = state { on = true }
        root = Column { Probe { id = "p", visible = function() return s.on end, exit = { opacity = 0 },
                                transition = { opacity = 500 } },
                        Column { visible = function() return s.on end, exit = { opacity = 0 },
                                 transition = { opacity = 500 }, Probe { id = "off", enabled = false } } })");
    frames(2);
    const float x = probe().left + 10.0f, y = probe().top + 10.0f;
    m_h.click("root", x, y);
    EXPECT_EQ(probe().clicks, 1);
    EXPECT_FALSE(probe().flagged);
    run("s.on = false");
    frame();
    ASSERT_TRUE(rendered());
    EXPECT_TRUE(probe().flagged);
    EXPECT_FALSE(probe().looksDisabled);
    EXPECT_TRUE(probe("off").looksDisabled);
    m_h.click("root", x, y);
    ASSERT_TRUE(rendered());
    EXPECT_EQ(probe().clicks, 1);
}

// No tooltip shows inside an exiting element: neither its own nor one of an element inside it (whose hover test allows
// disabled items, which the inert scope's are).
TEST_F(EnterExitTest, NoTooltipInsideAnExitingElement) {
    run(R"(
        s = state { on = true }
        root = Column { Column { visible = function() return s.on end, exit = { opacity = 0 },
                                 transition = { opacity = 2000 },
                                 Probe { id = "p", tooltip = "Remove" } },
                        Probe { id = "own", tooltip = "Dismiss", visible = function() return s.on end,
                                exit = { opacity = 0 }, transition = { opacity = 2000 } } })");
    const auto tooltipShown = [] {
        for (const ImGuiWindow* w : ImGui::GetCurrentContext()->Windows)
            if ((w->Flags & ImGuiWindowFlags_Tooltip) != 0 && w->Active) return true;
        return false;
    };
    frames(2);
    for (const char* name : {"p", "own"}) {
        SCOPED_TRACE(name);
        run("s.on = true");
        framesUntilIdle();
        run(std::format("native.injectMouse({}, {})", probe(name).left + 10.0f, probe(name).top + 10.0f));
        frames(60);
        EXPECT_TRUE(tooltipShown()); // shown, it has its tooltip
        run("s.on = false");
        frames(3);
        ASSERT_TRUE(rendered(name)); // exiting
        EXPECT_FALSE(tooltipShown());
        run("native.injectMouse(700, 500)");
        frames(2);
    }
}

// An element that appears together with its nearest ancestor that has an `enter`, while that one enters, doesn't play
// its own enter: on the tree's first frame, in a page a Loader brings in (also a grandchild in an element without an
// enter), and shown with its parent by `visible`. One that appears in a parent already shown plays its own.
TEST_F(EnterExitTest, AChildEnteringWithItsParentDoesntPlayItsOwnEnter) {
    run(R"(
        s = state { page = "one", items = {}, open = true }
        local function fade(t)
            t.enter = { opacity = 0 }
            t.transition = { opacity = { duration = 250, easing = "linear" } }
            return t
        end
        rows = {}
        pages = { one = fade(Column { fade(Probe { id = "a" }) }),
                  two = fade(Column { fade(Probe { id = "b" }), Column { fade(Probe { id = "c" }) } }) }
        root = Column {
            fade(Column { fade(Probe { id = "f" }),
                Repeater { model = function() return s.items end,
                           delegate = function(item) local p = fade(Probe {}); rows[item] = p; return p end } }),
            fade(Column { visible = function() return s.open end, exit = { opacity = 0 }, fade(Probe { id = "v" }) }),
            Loader { item = function() return pages[s.page] end } })");
    frame();
    EXPECT_EQ(probe("f").look.opacity, 1.0f);
    EXPECT_EQ(probe("v").look.opacity, 1.0f);
    EXPECT_EQ(probe("a").look.opacity, 1.0f);
    framesUntilIdle();
    run(R"(s.page = "two")");
    frame();
    ASSERT_TRUE(rendered("b"));
    EXPECT_EQ(probe("b").look.opacity, 1.0f);
    EXPECT_EQ(probe("c").look.opacity, 1.0f);
    framesUntilIdle();
    run("s.open = false");
    framesUntilIdle();
    EXPECT_FALSE(rendered("v"));
    run("s.open = true");
    frame();
    ASSERT_TRUE(rendered("v"));
    EXPECT_EQ(probe("v").look.opacity, 1.0f);
    framesUntilIdle();
    // A row added to the Column, shown already, plays its own enter.
    run(R"(s.items = { "x" })");
    frame();
    run("px = rows.x");
    ASSERT_TRUE(rendered("px"));
    EXPECT_FLOAT_EQ(probe("px").look.opacity, 1.0f / 16.0f);
}

// A focused TextField inside an element that starts its exit stops taking keys: the inert scope releases the active
// item submitted in it (the disabled item flag alone doesn't). Tab doesn't reach a control in an exiting element.
TEST_F(EnterExitTest, AnExitingTextFieldStopsTyping) {
    run(R"(
        s = state { open = true, t = "" }
        clicks = 0
        root = Column { Button { id = "before", "Before" },
                        Column { visible = function() return s.open end, exit = { opacity = 0 },
                                 transition = { opacity = 2000 },
                                 Last { id = "f", TextField { text = bind(s, "t"), width = 300 } },
                                 Button { "Inside", onClicked = function() clicks = clicks + 1 end } } })");
    frames(2);
    test::LastItemProbe* f = m_h.instance<test::LastItemProbe>("f");
    ASSERT_NE(f, nullptr);
    m_h.click("root", f->center().x, f->center().y, 2);
    ImGui::GetIO().AddInputCharacter('h');
    frames(2);
    run(R"(assert(s.t == "h", s.t))");
    run("native.injectMouse(700, 500)"); // typing with the pointer elsewhere (over the field, ImGui would release it)
    frames(2);
    run("s.open = false");
    frame();
    ImGui::GetIO().AddInputCharacter('i');
    frames(2);
    run(R"(assert(s.t == "h", s.t))");
    EXPECT_EQ(ImGui::GetActiveID(), 0u);
    // Tab from the field (or wherever the focus is) doesn't land inside the exiting Column.
    for (const char* key : {"Tab", "Tab", "Space"}) {
        run(std::format(R"(ui.native.injectKey("{0}", true); ui.native.injectKey("{0}", false))", key));
        frames(3);
    }
    run("assert(clicks == 0, clicks)");
}

// An exit starts where a prop is: a prop that `transition` doesn't name, moved after its enter settled (a drag),
// exits from there, not from where the enter left it in the animation store.
TEST_F(EnterExitTest, AnExitStartsWhereAMovedPropIs) {
    run(R"(
        s = state { open = true, dragX = 0 }
        root = Column { Probe { id = "p", visible = function() return s.open end,
                                offsetX = function() return s.dragX end,
                                enter = { offsetX = -40 }, exit = { offsetX = 400, opacity = 0 } } })");
    framesUntilIdle();
    EXPECT_EQ(probe().look.offsetX, 0.0f);
    run("s.dragX = 150");
    frames(3);
    EXPECT_EQ(probe().look.offsetX, 150.0f);
    run("s.open = false");
    frame();
    ASSERT_TRUE(rendered());
    EXPECT_GE(probe().look.offsetX, 150.0f);
    EXPECT_LT(probe().look.offsetX, 400.0f);
}

// Hover doesn't reach an exiting element: `hovered` goes false (with onHoveredChanged) when its exit starts.
TEST_F(EnterExitTest, HoverIsFalseWhileExiting) {
    run(R"(
        s = state { on = true }
        log = {}
        root = Column { Probe { id = "p", hovered = false, visible = function() return s.on end,
                                exit = { opacity = 0 }, transition = { opacity = 2000 },
                                onHoveredChanged = function(_, h) log[#log + 1] = tostring(h) end } })");
    frames(2);
    run(std::format("native.injectMouse({}, {})", probe().left + 10.0f, probe().top + 10.0f));
    frames(2);
    run("assert(p.hovered == true)");
    run("s.on = false");
    frames(2);
    ASSERT_TRUE(rendered());
    run(R"(assert(p.hovered == false and table.concat(log, ",") == "true,false", table.concat(log, ",")))");
}

// BeginDisabled(false) inside an exiting element (a SpinBox's buttons between its bounds) doesn't give its controls
// the disabled look: what the exiting element draws keeps its colors.
TEST_F(EnterExitTest, ASpinBoxKeepsItsLookWhileExiting) {
    run(R"(
        s = state { on = true }
        root = Column { Column { visible = function() return s.on end, exit = { offsetX = 1 },
                                 transition = { offsetX = 2000 },
                                 SpinBox { value = 5, min = 0, max = 10 } } })");
    const auto colors = [] {
        std::multiset<ImU32> out;
        const ImDrawData* d = ImGui::GetDrawData();
        for (const ImDrawList* l : d->CmdLists)
            for (const ImDrawVert& v : l->VtxBuffer)
                if ((v.col >> 24) != 0) out.insert(v.col); // not the antialiasing fringes
        return out;
    };
    frames(3);
    const std::multiset<ImU32> shown = colors();
    run("s.on = false");
    frames(2);
    const std::multiset<ImU32> exiting = colors();
    std::vector<ImU32> diff;
    std::ranges::set_symmetric_difference(shown, exiting, std::back_inserter(diff));
    EXPECT_TRUE(diff.empty()) << std::format("{} colors differ, first {:08x}", diff.size(),
                                             diff.empty() ? 0u : diff[0]);
}

// Taken out of its container and back on the same frame, an element doesn't render inert on it.
TEST_F(EnterExitTest, OutAndBackInTheSameFrameIsntInert) {
    run(R"(
        s = state { flip = false }
        p = Probe { exit = { opacity = 0 }, transition = { opacity = 500 } }
        root = Column { __children = function()
            if s.flip then native.presenceLeave(p); native.presenceReturn(p) end
            return { p }
        end })");
    framesUntilIdle();
    run("s.flip = true");
    frame();
    ASSERT_TRUE(rendered());
    EXPECT_FALSE(probe().look.exiting);
    EXPECT_FALSE(probe().flagged);
}

// `transition = { default = false }` makes the enter and the exit jump, as it makes every other prop.
TEST_F(EnterExitTest, DefaultFalseMakesEnterAndExitJump) {
    run(R"(
        s = state { on = false }
        root = Column { Probe { id = "p", visible = function() return s.on end, enter = { opacity = 0 },
                                exit = { opacity = 0 }, transition = { default = false } } })");
    frames(2);
    run("s.on = true");
    frame();
    ASSERT_TRUE(rendered());
    EXPECT_EQ(probe().look.opacity, 1.0f);
    run("s.on = false");
    frame();
    frame();
    EXPECT_FALSE(rendered());
}

// An exit with nothing to move (bad, reported; or empty) doesn't keep the element an inert frame: it goes at once.
TEST_F(EnterExitTest, AnExitWithNothingToMoveGoesAtOnce) {
    m_expectErrors = true;
    run(R"(
        s = state { on = true }
        root = Column { Probe { id = "p", visible = function() return s.on end, exit = 5 },
                        Probe { id = "q", visible = function() return s.on end, exit = {} } })");
    frames(2);
    run("s.on = false");
    frame();
    EXPECT_FALSE(rendered("p"));
    EXPECT_FALSE(rendered("q"));
}

// Back in its container after its exit ended (on the frame the container would have found it gone), an element plays its
// enter again, from its `enter` values: it doesn't turn around from its `exit` values. (The Column stands in for a
// container, which asks presenceGone on every frame it keeps an exiting child.)
TEST_F(EnterExitTest, BackAfterItsExitEndedPlaysItsEnter) {
    run(std::string{R"(
        p = Probe { enter = { opacity = 0.5 }, exit = { opacity = 0 }, )"} +
        std::string{linear} + R"( }
        away = false
        root = Column { __children = function() if away then native.presenceGone(p) end return { p } end })");
    framesUntilIdle();
    run("assert(native.presenceLeave(p)); away = true");
    frames(20); // the exit ended (16 frames)
    EXPECT_EQ(probe().look.opacity, 0.0f);
    run("native.presenceReturn(p); away = false");
    frame();
    EXPECT_FLOAT_EQ(probe().look.opacity, 0.5f + 1.0f / 32.0f);
}

// `enterOnStart = false` skips the enter on the tree's first frame only: a Repeater row added later plays it.
TEST_F(EnterExitTest, EnterOnStartFalseRowAddedLaterPlays) {
    run(std::string{R"(
        s = state { items = { "a" } }
        rows = {}
        root = Column { Repeater { model = function() return s.items end, key = function(item) return item end,
                                   enter = { opacity = 0 }, enterOnStart = false, )"} +
        std::string{linear} + R"(,
                                   delegate = function(item) local p = Probe {}; rows[item] = p; return p end } })");
    frame();
    run("pa = rows.a");
    EXPECT_EQ(probe("pa").look.opacity, 1.0f);
    framesUntilIdle();
    run(R"(s.items = { "a", "b" })");
    frame();
    run("pb = rows.b");
    ASSERT_TRUE(rendered("pb"));
    EXPECT_FLOAT_EQ(probe("pb").look.opacity, 1.0f / 16.0f);
}

// Shown again mid-exit, the element turns around from where its props are: no jump to its target, nor to `enter`.
TEST_F(EnterExitTest, ReverseMidExit) {
    run(std::string{R"(
        s = state { on = true }
        root = Column { Probe { id = "p", visible = function() return s.on end, enter = { opacity = 0 },
                                exit = { opacity = 0 }, )"} +
        std::string{linear} + " } }");
    framesUntilIdle(); // its enter, on the first frame
    run("s.on = false");
    frames(8);
    EXPECT_FLOAT_EQ(probe().look.opacity, 0.5f);
    run("s.on = true");
    frame();
    ASSERT_TRUE(rendered());
    EXPECT_FALSE(probe().look.exiting);
    EXPECT_GT(probe().look.opacity, 0.5f);
    EXPECT_LT(probe().look.opacity, 0.6f);
    framesUntilIdle();
    EXPECT_EQ(probe().look.opacity, 1.0f);
    EXPECT_TRUE(rendered());
}

// An If's `enter`, `exit` and `transition` apply to its content: it enters when the condition turns true and exits in
// its place when it turns false, then is gone.
TEST_F(EnterExitTest, IfEntersAndExits) {
    run(std::string{R"(
        s = state { open = false }
        root = Column {
            If { condition = function() return s.open end, enter = { opacity = 0 }, exit = { opacity = 0 },
                 )"} +
        std::string{linear} + R"(, Probe { id = "p" } },
            Probe { id = "after" } })");
    frames(2);
    EXPECT_FALSE(rendered());
    const float top = probe("after").top;
    // Given to the child while the If shows it, not before.
    run("assert(rawget(p, 'enter') == nil and rawget(p, 'exit') == nil and rawget(p, 'transition') == nil)");
    run("s.open = true");
    frame();
    run("assert(rawget(p, 'enter') ~= nil and rawget(p, 'exit') ~= nil and rawget(p, 'transition') ~= nil)");
    ASSERT_TRUE(rendered());
    EXPECT_FLOAT_EQ(probe().look.opacity, 1.0f / 16.0f);
    EXPECT_EQ(probe().top, top);
    framesUntilIdle();
    const float below = probe("after").top;
    EXPECT_GT(below, top);
    run("s.open = false");
    frame();
    ASSERT_TRUE(rendered());
    EXPECT_TRUE(probe().look.exiting);
    EXPECT_FLOAT_EQ(probe().look.opacity, 15.0f / 16.0f);
    EXPECT_EQ(probe("after").top, below);
    frames(15);
    EXPECT_TRUE(rendered());
    frame();
    EXPECT_FALSE(rendered());
    EXPECT_EQ(probe("after").top, top);
    EXPECT_LE(framesUntilIdle(), 2);
    // Gone, it is given back what it had.
    run("assert(rawget(p, 'enter') == nil and rawget(p, 'exit') == nil and rawget(p, 'transition') == nil)");
    // Back again: its enter plays.
    run("s.open = true");
    frame();
    EXPECT_FLOAT_EQ(probe().look.opacity, 1.0f / 16.0f);
}

// A Repeater row that the model drops exits where it was, between the rows around it, and the rows after it move up
// once it is gone; a row the model adds enters in its place.
TEST_F(EnterExitTest, RepeaterRowsExitInPlaceAndEnter) {
    run(std::string{R"(
        s = state { items = { "a", "b", "c" } }
        rows = {}
        root = Column {
            Repeater { model = function() return s.items end, key = function(item) return item end,
                       enter = { opacity = 0 }, exit = { opacity = 0 }, )"} +
        std::string{linear} + R"(,
                       delegate = function(item) local p = Probe {}; rows[item] = p; return p end } })");
    framesUntilIdle();
    run("pa, pb, pc = rows.a, rows.b, rows.c");
    const float topA = probe("pa").top, topB = probe("pb").top, topC = probe("pc").top;
    EXPECT_LT(topA, topB);
    EXPECT_LT(topB, topC);
    run(R"(s.items = { "a", "c" })");
    frame();
    ASSERT_TRUE(rendered("pb"));
    EXPECT_TRUE(probe("pb").look.exiting);
    EXPECT_EQ(probe("pb").top, topB); // in its place
    EXPECT_EQ(probe("pc").top, topC);
    frames(15);
    EXPECT_EQ(probe("pb").look.opacity, 0.0f);
    frame();
    EXPECT_FALSE(rendered("pb"));
    EXPECT_EQ(probe("pc").top, topB);
    EXPECT_LE(framesUntilIdle(), 2);
    run(R"(s.items = { "a", "d", "c" })");
    frame();
    run("pd = rows.d");
    ASSERT_TRUE(rendered("pd"));
    EXPECT_EQ(probe("pd").top, topB);
    EXPECT_FLOAT_EQ(probe("pd").look.opacity, 1.0f / 16.0f);
    EXPECT_EQ(probe("pc").top, topC);
}

// Two rows dropped at once, and one of them back before its exit ended: the other exits in its place, and the one back
// turns around in its own.
TEST_F(EnterExitTest, RepeaterRowBackMidExitTurnsAround) {
    run(std::string{R"(
        s = state { items = { "a", "b", "c" } }
        kept = { a = Probe {}, b = Probe {}, c = Probe {} }
        root = Column {
            Repeater { model = function() return s.items end, exit = { opacity = 0 }, )"} +
        std::string{linear} + R"(,
                       delegate = function(item) return kept[item] end } }
        pa, pb, pc = kept.a, kept.b, kept.c)");
    framesUntilIdle();
    const float topB = probe("pb").top, topC = probe("pc").top;
    run(R"(s.items = { "a" })");
    frames(4);
    EXPECT_TRUE(probe("pb").look.exiting);
    EXPECT_EQ(probe("pc").top, topC);
    run(R"(s.items = { "a", "b" })");
    frame();
    EXPECT_FALSE(probe("pb").look.exiting);
    EXPECT_GT(probe("pb").look.opacity, 11.0f / 16.0f);
    EXPECT_LT(probe("pb").look.opacity, 1.0f);
    EXPECT_EQ(probe("pb").top, topB);
    EXPECT_TRUE(probe("pc").look.exiting);
    EXPECT_EQ(probe("pc").top, topC);
    framesUntilIdle();
    EXPECT_TRUE(rendered("pb"));
    EXPECT_FALSE(rendered("pc"));
    EXPECT_EQ(probe("pb").look.opacity, 1.0f);
}

// A Loader that switches items: the old one exits in its slot (before the new one), the new one enters, and once the
// exit ends the new one moves up into the old one's place.
TEST_F(EnterExitTest, LoaderOldItemExitsNewItemEnters) {
    run(std::string{R"(
        s = state { page = "one" }
        pages = { one = Probe {}, two = Probe {} }
        one, two = pages.one, pages.two
        root = Column { Loader { item = function() return pages[s.page] end, enter = { opacity = 0 },
                                 exit = { opacity = 0 }, )"} +
        std::string{linear} + " } }");
    framesUntilIdle();
    const float top = probe("one").top;
    EXPECT_FALSE(rendered("two"));
    run(R"(s.page = "two")");
    frame();
    ASSERT_TRUE(rendered("one"));
    ASSERT_TRUE(rendered("two"));
    EXPECT_TRUE(probe("one").look.exiting);
    EXPECT_FLOAT_EQ(probe("one").look.opacity, 15.0f / 16.0f);
    EXPECT_FLOAT_EQ(probe("two").look.opacity, 1.0f / 16.0f);
    EXPECT_EQ(probe("one").top, top);
    EXPECT_GT(probe("two").top, top);
    frames(16);
    EXPECT_FALSE(rendered("one"));
    EXPECT_EQ(probe("two").top, top);
    EXPECT_LE(framesUntilIdle(), 2);
}

// An exit that never settles on its own (a spring that rings a long time) ends after presence::maxExitSeconds; an
// exiting element that stops being rendered (its parent hidden) is gone at once. Either way the frames stop.
TEST_F(EnterExitTest, FrameRequestsStop) {
    run(R"(
        s = state { on = true, shell = true }
        root = Column {
            Probe { id = "p", visible = function() return s.on end, exit = { offsetY = 100 },
                    transition = { offsetY = { stiffness = 2, damping = 0.05 } } },
            Column { visible = function() return s.shell end,
                     Probe { id = "q", visible = function() return s.on end, exit = { opacity = 0 },
                             transition = { opacity = 5000 } } } })");
    frames(3);
    run("s.on = false");
    frames(2);
    EXPECT_TRUE(rendered("p"));
    EXPECT_TRUE(rendered("q"));
    run("s.shell = false");
    frame();
    EXPECT_FALSE(rendered("q"));
    run("s.shell = true");
    frame();
    EXPECT_FALSE(rendered("q")); // its exit ended while nothing showed it
    const int n = framesUntilIdle();
    const auto seconds = static_cast<double>(n) * static_cast<double>(dt);
    EXPECT_GT(seconds, presence::maxExitSeconds - 0.2);
    EXPECT_LT(seconds, presence::maxExitSeconds + 0.5);
    EXPECT_FALSE(rendered("p"));
}

// A bad `enter` or `exit` is reported once, however often it plays; its good entries still work.
TEST_F(EnterExitTest, BadSpecReportedOnce) {
    m_expectErrors = true;
    run(std::string{R"(
        s = state { on = true }
        root = Column { Probe { id = "p", visible = function() return s.on end,
                                enter = { opacity = 0, width = 10, offsetX = "far" }, exit = 5, )"} +
        std::string{linear} + " } }");
    for (int i = 0; i < 4; ++i) {
        run("s.on = not s.on");
        frames(3);
    }
    std::vector<std::string> errors = luaui::errors();
    ASSERT_EQ(errors.size(), 3u);
    std::ranges::sort(errors);
    EXPECT_NE(errors[0].find("Probe.enter.offsetX: number expected, got string"), std::string::npos) << errors[0];
    EXPECT_NE(errors[1].find("Probe.enter.width: only the visual props"), std::string::npos) << errors[1];
    EXPECT_NE(errors[2].find("Probe.exit: a table of visual prop values expected, got number"), std::string::npos)
        << errors[2];
    // The opacity entry plays: the last toggle showed it, 3 frames in.
    EXPECT_FLOAT_EQ(probe().look.opacity, 3.0f / 16.0f);
}

// Without `enter` and `exit` nothing changes: `visible = false` removes at once, the containers keep no bookkeeping,
// and no state is kept.
TEST_F(EnterExitTest, AbsentChangesNothing) {
    run(R"(
        s = state { on = true, items = { 1, 2 } }
        ifc = If { condition = function() return s.on end, Probe { id = "q" } }
        rep = Repeater { model = function() return s.items end, delegate = function() return Probe {} end }
        root = Column {
            Probe { id = "p", visible = function() return s.on end, opacity = 0.5, transition = { opacity = 200 } },
            ifc, rep, Probe { id = "after" } })");
    frames(3);
    const float top = probe("p").top;
    EXPECT_EQ(probe("p").look.opacity, 0.5f);
    EXPECT_EQ(presence::entries(), 0u);
    run("s.on = false; s.items = { 1 }");
    EXPECT_FALSE(frame());
    EXPECT_FALSE(rendered("p"));
    EXPECT_FALSE(rendered("q"));
    EXPECT_FALSE(probe("p").look.exiting);
    EXPECT_FALSE(frame());
    // p, q and the second row are gone at once: one row before `after`, at the top.
    EXPECT_GT(probe("after").top, top);
    EXPECT_EQ(presence::entries(), 0u);
    run(R"(assert(rawget(ifc, "__presence") == nil and rawget(ifc, "__animates") == nil)
           assert(rawget(rep, "__presence") == nil and rawget(rep, "__animates") == nil))");
}

// An exiting row is kept alive by its container until its exit ends, then collected like any dropped delegate, and
// its state goes with its instance; closing the state mid-exit leaves no state behind either.
TEST_F(EnterExitTest, ExitingTablesLiveUntilGoneThenAreCollected) {
    run(std::string{R"(
        s = state { items = { "a", "b" } }
        weak = setmetatable({}, { __mode = "v" })
        root = Column {
            Repeater { model = function() return s.items end, key = function(item) return item end,
                       exit = { opacity = 0 }, )"} +
        std::string{linear} + R"(,
                       delegate = function(item) local p = Probe {}; weak[item] = p; return p end } })");
    framesUntilIdle();
    const std::size_t withRows = presence::entries();
    EXPECT_GE(withRows, 2u);
    run(R"(s.items = { "a" })");
    frames(4);
    run(R"(collectgarbage(); collectgarbage(); assert(weak.b ~= nil, "collected mid-exit"))");
    run("pb = weak.b");
    EXPECT_TRUE(rendered("pb"));
    run("pb = nil");
    framesUntilIdle();
    frames(2);
    run(R"(collectgarbage(); collectgarbage(); assert(weak.b == nil, "still alive after its exit"))");
    EXPECT_EQ(presence::entries(), withRows - 1);
}

// Closing the Lua state mid-exit (a hot reload, the app quitting) destroys the elements, and their states go with them.
TEST(EnterExitStateTest, ClosingTheStateMidExitLeavesNoState) {
    {
        test::HeadlessFrame h{test::HeadlessFrame::Options{.deltaTime = dt, .builtins = true}};
        h.registerType<Probe>("Probe");
        ASSERT_EQ(h.run(R"(
            s = state { on = true }
            root = Column { Probe { visible = function() return s.on end, exit = { opacity = 0 } } })"),
                  "");
        h.renderFrames("root", 3);
        ASSERT_EQ(h.run("s.on = false"), "");
        h.renderFrame("root");
        EXPECT_EQ(presence::entries(), 1u);
    }
    EXPECT_EQ(presence::entries(), 0u);
}

// A Repeater without a key whose model returns new item tables on every call rebuilds every row on every call: each
// new row replaces the one at its index without an exit and without an enter, so rows don't pile up exiting and the
// frames stop. Only a row whose index went away exits.
TEST_F(EnterExitTest, RepeaterFreshItemsDontExitForever) {
    run(std::string{R"(
        s = state { names = { "a", "b", "c" } }
        root = Column {
            Repeater { enter = { opacity = 0 }, exit = { opacity = 0 }, )"} +
        std::string{linear} + R"(,
                       model = function()
                           local t = {}
                           for i, v in ipairs(s.names) do t[i] = { name = v } end
                           return t
                       end,
                       delegate = function(it) return Probe {} end } })");
    EXPECT_LT(framesUntilIdle(), 40); // the first frame's enter
    EXPECT_EQ(probesNextFrame(), 3);
    EXPECT_EQ(probesNextFrame(), 3);
    EXPECT_FALSE(frame());
    run(R"(s.names = { "a", "b" })");
    EXPECT_EQ(probesNextFrame(), 3); // the third row exits
    const int n = framesUntilIdle();
    EXPECT_GT(n, 10);
    EXPECT_LT(n, 30);
    EXPECT_EQ(probesNextFrame(), 2);
    EXPECT_EQ(probesNextFrame(), 2);
}

// A row taken out exits whenever the collector runs: the list no longer holds it, and what the Repeater showed last is
// held weakly, so a collection in that very call took the row, and it vanished without its exit.
TEST_F(EnterExitTest, ARowTakenOutExitsWhileTheCollectorRuns) {
    run(std::string{R"(
        s = state { names = { "a", "b", "c" } }
        root = Column {
            Repeater { exit = { opacity = 0 }, )"} +
        std::string{linear} + R"(,
                       model = function()
                           local t = {}
                           for i, v in ipairs(s.names) do t[i] = { name = v } end
                           return t
                       end,
                       delegate = function(it) return Probe {} end } })");
    EXPECT_EQ(probesNextFrame(), 3);
    EXPECT_EQ(probesNextFrame(), 3);
    // A whole collection each time the call marks a new row (its rows are new on every call).
    run(R"(
        local set = setmetatable
        function _G.setmetatable(...) collectgarbage() return set(...) end
        s.names = { "a", "b" })");
    EXPECT_EQ(probesNextFrame(), 3);
    EXPECT_GT(framesUntilIdle(), 10);
    EXPECT_EQ(probesNextFrame(), 2);
}

// A Loader whose item function builds a new element on every call: an item replaced on the call right after the one
// that showed it is dropped without an exit, and the new one doesn't enter, so the frames stop.
TEST_F(EnterExitTest, LoaderFreshItemDoesntExitForever) {
    run(std::string{R"(
        root = Column { Loader { enter = { opacity = 0 }, exit = { opacity = 0 }, )"} +
        std::string{linear} + R"(, item = function() return Probe {} end } })");
    EXPECT_LE(framesUntilIdle(), 3);
    EXPECT_EQ(probesNextFrame(), 1);
    EXPECT_EQ(probesNextFrame(), 1);
    EXPECT_FALSE(frame());
}

// A Repeater row that is itself an inline container (an If): the Repeater's enter and exit apply to what it shows, so
// an added row enters, a dropped row exits in its place, and the If itself gets no presence state.
TEST_F(EnterExitTest, InlineRowsEnterAndExit) {
    run(std::string{R"(
        s = state { items = { "a", "b", "c" } }
        rows = {}
        root = Column {
            Repeater { model = function() return s.items end, key = function(item) return item end,
                       enter = { opacity = 0 }, exit = { opacity = 0 }, )"} +
        std::string{linear} + R"(,
                       delegate = function(item)
                           local p = Probe {}
                           rows[item] = p
                           return If { condition = function() return true end, p }
                       end } })");
    frame();
    run("pa, pb, pc = rows.a, rows.b, rows.c");
    EXPECT_FLOAT_EQ(probe("pa").look.opacity, 1.0f / 16.0f);
    framesUntilIdle();
    EXPECT_EQ(presence::entries(), 3u); // the probes', not the Ifs'
    const float topB = probe("pb").top, topC = probe("pc").top;
    run(R"(s.items = { "a", "c" })");
    frame();
    ASSERT_TRUE(rendered("pb"));
    EXPECT_TRUE(probe("pb").look.exiting);
    EXPECT_FLOAT_EQ(probe("pb").look.opacity, 15.0f / 16.0f);
    EXPECT_EQ(probe("pc").top, topC);
    frames(16);
    EXPECT_FALSE(rendered("pb"));
    EXPECT_EQ(probe("pc").top, topB);
    EXPECT_LE(framesUntilIdle(), 2);
    run(R"(s.items = { "a", "d", "c" })");
    frame();
    run("pd = rows.d");
    ASSERT_TRUE(rendered("pd"));
    EXPECT_FLOAT_EQ(probe("pd").look.opacity, 1.0f / 16.0f);
}

// A container gives a child its enter, exit and transition only while it shows it, and takes them back once it is
// gone; the child's own fields stay. A page in a shared table shown by one Loader with an exit, then by one without,
// goes at once from the second. A container's `transition.default` covers only the visual props the enter or exit
// names, not the child's other props.
TEST_F(EnterExitTest, InheritedPropsAreTakenBack) {
    run(R"(
        s = state { a = "one", b = "none" }
        pages = { one = Probe {}, two = Probe { exit = { scale = 0.5 } }, none = false }
        one, two = pages.one, pages.two
        root = Column {
            Loader { item = function() return pages[s.a] end, enter = { opacity = 0 }, exit = { opacity = 0 },
                     transition = { default = { duration = 250, easing = "linear" }, width = 100 } },
            Loader { item = function() return pages[s.b] or nil end } })");
    frames(2);
    run(R"(assert(rawget(one, "exit") ~= nil and rawget(one, "enter") ~= nil)
           local t = rawget(one, "transition")
           assert(t.opacity ~= nil and t.width == nil and t.default == nil and t.scale == nil))");
    framesUntilIdle();
    run(R"(s.a = "two")");
    frame();
    EXPECT_TRUE(probe("one").look.exiting);
    // `two` keeps its own exit, and gets the Loader's enter and a transition for both.
    run(R"(assert(rawget(two, "exit").scale == 0.5 and rawget(two, "enter").opacity == 0)
           local t = rawget(two, "transition")
           assert(t.opacity ~= nil and t.scale ~= nil and t.width == nil))");
    framesUntilIdle();
    EXPECT_FALSE(rendered("one"));
    run(R"(assert(rawget(one, "exit") == nil and rawget(one, "enter") == nil and rawget(one, "transition") == nil))");
    // Shown by the second Loader, which has no exit: it goes at once.
    run(R"(s.b = "one")");
    frames(2);
    EXPECT_TRUE(rendered("one"));
    EXPECT_FALSE(probe("one").look.exiting);
    run(R"(s.b = "none")");
    frame();
    EXPECT_FALSE(rendered("one"));
    EXPECT_FALSE(frame());
}

// An exiting row whose container stops rendering (its parent hidden mid-exit) ends, and is collected even though the
// container is kept and never renders again: a Timer in it stops.
TEST_F(EnterExitTest, ExitingRowOfAHiddenContainerIsCollected) {
    run(R"(
        s = state { items = { "a", "b" }, shell = true }
        weak = setmetatable({}, { __mode = "v" })
        fired = 0
        root = Column {
            Column { visible = function() return s.shell end,
                Repeater { model = function() return s.items end, key = function(item) return item end,
                           exit = { opacity = 0 }, transition = { opacity = 5000 },
                           delegate = function(item)
                               local p = Probe {}
                               weak[item] = p
                               return Column { p, Timer { interval = 10, onTriggered = function()
                                   if item == "b" then fired = fired + 1 end
                               end } }
                           end } } })");
    frames(3);
    run(R"(s.items = { "a" })");
    frames(2);
    run("pb = weak.b");
    ASSERT_TRUE(rendered("pb")); // in its row, which exits
    run("pb = nil");
    run("s.shell = false");
    frames(4);
    run(R"(collectgarbage(); collectgarbage(); assert(weak.b == nil, "still alive"); firedThen = fired)");
    frames(10);
    run(R"(assert(fired == firedThen, "its timer still fires"))");
    run("s.shell = true");
    frame();
    run(R"(assert(weak.a ~= nil and weak.b == nil))");
}

// A key that comes back while its old delegate exits gets a new delegate, which enters after the old one, while the
// old one finishes its exit in its place.
TEST_F(EnterExitTest, KeyBackMidExitGetsANewDelegate) {
    run(std::string{R"(
        s = state { items = { "a", "b", "c" } }
        built = {}
        root = Column {
            Repeater { model = function() return s.items end, key = function(item) return item end,
                       enter = { opacity = 0 }, exit = { opacity = 0 }, )"} +
        std::string{linear} + R"(,
                       delegate = function(item) local p = Probe {}; built[item] = p; return p end } })");
    framesUntilIdle();
    run("pb, pc = built.b, built.c");
    const float topB = probe("pb").top, topC = probe("pc").top;
    run(R"(s.items = { "a", "c" })");
    frames(4);
    EXPECT_TRUE(probe("pb").look.exiting);
    run(R"(s.items = { "a", "b", "c" })");
    frame();
    run(R"(pb2 = built.b; assert(pb2 ~= pb))");
    ASSERT_TRUE(rendered("pb"));
    ASSERT_TRUE(rendered("pb2"));
    EXPECT_TRUE(probe("pb").look.exiting);
    EXPECT_FLOAT_EQ(probe("pb").look.opacity, 11.0f / 16.0f);
    EXPECT_EQ(probe("pb").top, topB);
    EXPECT_FALSE(probe("pb2").look.exiting);
    EXPECT_FLOAT_EQ(probe("pb2").look.opacity, 1.0f / 16.0f);
    EXPECT_GT(probe("pb2").top, topB); // after the old one
    EXPECT_GT(probe("pc").top, topC);
    framesUntilIdle();
    EXPECT_FALSE(rendered("pb"));
    EXPECT_EQ(probe("pb2").top, topB);
    EXPECT_EQ(probe("pc").top, topC);
}

// A Repeater of 1000 rows with an exit, idle: with a model that reports no change (a count, here) a call does no
// per-row work, and with a list (keyed) none beyond the Repeater's own walk of it: as many key calls as without an
// exit, and no delegate built. While a row exits a call allocates nothing. Work is counted (key and delegate calls),
// not timed, so the test doesn't depend on the machine's load.
TEST_F(EnterExitTest, IdleAnimatedRepeaterIsCheap) {
    run(R"(
        local items = {}
        for i = 1, 1000 do items[i] = i end
        s = state { items = items }
        keyCalls, built = { list = 0, listPlain = 0 }, 0
        local function keyOf(name) return function(v) keyCalls[name] = keyCalls[name] + 1; return v end end
        local function delegate() built = built + 1; return Probe {} end
        list = Repeater { model = function() return s.items end, key = keyOf("list"),
                          exit = { opacity = 0 }, transition = { opacity = 5000 }, delegate = delegate }
        listPlain = Repeater { model = function() return s.items end, key = keyOf("listPlain"), delegate = delegate }
        count = Repeater { model = 1000, exit = { opacity = 0 }, delegate = delegate }
        countPlain = Repeater { model = 1000, delegate = delegate }
        root = Column { list, listPlain, count, countPlain }
        -- Calls of __children outside a frame (what a rendered frame pays for the Repeater's children list): the key
        -- calls of `name`'s key function and the delegates built, per call, over `n` calls (10 by default).
        function work(el, name, n)
            n = n or 10
            keyCalls.list, keyCalls.listPlain, built = 0, 0, 0
            for _ = 1, n do el.__children(el) end
            return (name and keyCalls[name] or 0) / n, built / n
        end)");
    frames(2);
    run(R"(
        local k, b = work(count)
        assert(b == 0, "count model: " .. b .. " delegates built per call")
        k, b = work(countPlain)
        assert(b == 0, "plain count model: " .. b .. " delegates built per call")
        local plainKeys
        plainKeys, b = work(listPlain, "listPlain")
        assert(b == 0, "plain list: " .. b .. " delegates built per call")
        k, b = work(list, "list")
        assert(b == 0 and k == plainKeys, ("list: %g keys (%g without an exit), %g built"):format(k, plainKeys, b)))");
    run(R"(local t = {}
           for i = 2, 1000 do t[i - 1] = i end
           s.items = t)");
    frame();
    run(R"(assert(rawget(list, "__presence").exiting == 1))");
    run(R"(
        local plainKeys, b = work(listPlain, "listPlain")
        assert(b == 0)
        collectgarbage(); collectgarbage('stop'); local kb = collectgarbage('count')
        local k
        k, b = work(list, "list", 1000)
        local grew = collectgarbage('count') - kb; collectgarbage('restart')
        assert(grew < 4, "allocated " .. grew .. " KiB")
        assert(b == 0 and k == plainKeys, ("exiting: %g keys (%g without an exit), %g built"):format(k, plainKeys, b)))");
}

// An inline page (an If) in a shared table passes its container's enter and exit on to what it shows; once that
// container stops showing it, they are taken back from its children too (and its tracking with them), so another
// Loader that shows it later gives them its own, or none.
TEST_F(EnterExitTest, AnInlinePageShownByAnotherLoaderPassesOnThatOnesProps) {
    run(std::string{R"(
        s = state { a = "page", b = "none", c = "none", show = true }
        p = Probe {}
        pages = { page = If { condition = function() return s.show end, p }, none = false }
        page = pages.page
        root = Column {
            Loader { item = function() return pages[s.a] or nil end, exit = { opacity = 0 }, )"} +
        std::string{linear} + R"( },
            Loader { item = function() return pages[s.b] or nil end, enter = { opacity = 0 }, )" +
        std::string{linear} + R"( },
            Loader { item = function() return pages[s.c] or nil end } })");
    framesUntilIdle();
    ASSERT_TRUE(rendered());
    run(R"(assert(rawget(p, "exit") ~= nil and rawget(page, "__animates")))");
    // The first Loader lets it go (its exit plays and ends): nothing it gave stays, in the If or in what it showed.
    run(R"(s.a = "none")");
    frame();
    EXPECT_TRUE(probe().look.exiting);
    framesUntilIdle();
    EXPECT_FALSE(rendered());
    run(R"(assert(rawget(p, "exit") == nil and rawget(p, "transition") == nil)
           assert(rawget(page, "exit") == nil and rawget(page, "__animates") == nil and rawget(page, "__presence") == nil))");
    // Shown by the second Loader, which has an enter and no exit: hidden by the If it goes at once, and shown again it
    // plays the second Loader's enter.
    run(R"(s.b = "page")");
    framesUntilIdle();
    ASSERT_TRUE(rendered());
    run(R"(s.show = false)");
    frame();
    EXPECT_FALSE(rendered());
    run(R"(s.show = true)");
    frame();
    ASSERT_TRUE(rendered());
    EXPECT_FLOAT_EQ(probe().look.opacity, 1.0f / 16.0f);
    framesUntilIdle();
    // Then by the third, which has neither: no enter, no exit, no tracking.
    run(R"(s.b = "none")");
    framesUntilIdle();
    run(R"(s.c = "page")");
    framesUntilIdle();
    run(R"(assert(rawget(p, "enter") == nil and rawget(page, "enter") == nil and rawget(page, "__animates") == nil))");
    run(R"(s.show = false)");
    frame();
    EXPECT_FALSE(rendered());
    run(R"(s.show = true)");
    frame();
    ASSERT_TRUE(rendered());
    EXPECT_FLOAT_EQ(probe().look.opacity, 1.0f);
}

// A page kept in a table whose container stops rendering in the middle of its exit (its tab is left) and that another
// place shows from the next frame on: it is shown there, turning around from where it was, with its input. (It stayed
// exiting for good: at its `exit` values, inert, until the first container rendered again.)
TEST_F(EnterExitTest, APageLeftMidExitIsShownElsewhere) {
    int n = 0;
    for (const std::string_view second : {"page", "If { condition = true, page }", "Loader { item = page }"}) {
        SCOPED_TRACE(second);
        const std::string id = std::format("p{}", ++n);
        run(std::format(R"(
            s = state {{ open = true, tab = 1 }}
            local page = Probe {{ id = "{}", exit = {{ opacity = 0 }}, {} }}
            root = Column {{
                Column {{ visible = function() return s.tab == 1 end,
                         If {{ condition = function() return s.open end, page }} }},
                Column {{ visible = function() return s.tab == 2 end, {} }} }})",
                        id, linear, second));
        framesUntilIdle();
        run("s.open = false");
        frames(4);
        ASSERT_TRUE(rendered(id));
        EXPECT_TRUE(probe(id).look.exiting);
        EXPECT_FLOAT_EQ(probe(id).look.opacity, 0.75f);
        run("s.tab = 2");
        for (int i = 1; i <= 4; ++i) {
            frame();
            ASSERT_TRUE(rendered(id));
            EXPECT_FALSE(probe(id).look.exiting);
            EXPECT_FALSE(probe(id).flagged);
            EXPECT_GT(probe(id).look.opacity, 0.75f);
        }
        framesUntilIdle();
        EXPECT_EQ(probe(id).look.opacity, 1.0f);
        // Back in the first tab, where it was taken out: gone, and shown again by its container.
        run("s.tab = 1");
        frame();
        EXPECT_FALSE(rendered(id));
        run("s.open = true");
        framesUntilIdle();
        EXPECT_TRUE(rendered(id));
        EXPECT_EQ(probe(id).look.opacity, 1.0f);
    }
}

// The same, shown elsewhere only some frames after its container stopped rendering: its exit was over by then, so it
// appears like after any other, with its enter.
TEST_F(EnterExitTest, APageLeftMidExitAndShownLaterEnters) {
    run(std::format(R"(
        s = state {{ open = true, tab = 1 }}
        local page = Probe {{ id = "p", enter = {{ opacity = 0 }}, exit = {{ opacity = 0 }}, {} }}
        root = Column {{
            Column {{ visible = function() return s.tab == 1 end,
                     If {{ condition = function() return s.open end, page }} }},
            Column {{ visible = function() return s.tab == 2 end, page }} }})",
                    linear));
    framesUntilIdle();
    run("s.open = false");
    frames(4);
    run("s.tab = 3");
    frames(5);
    EXPECT_FALSE(rendered());
    run("s.tab = 2");
    frame();
    ASSERT_TRUE(rendered());
    EXPECT_FALSE(probe().look.exiting);
    EXPECT_FLOAT_EQ(probe().look.opacity, 1.0f / 16.0f);
    framesUntilIdle();
    EXPECT_EQ(probe().look.opacity, 1.0f);
}

// The children of an inline page that leaves exit together: one whose exit ended first stays at its `exit` values, inert,
// until the last one's did, whatever their order.
TEST_F(EnterExitTest, AnInlinePagesChildrenStayGoneUntilTheLastExitEnds) {
    run(R"(
        s = state { on = true }
        local function fast(id) return Probe { id = id, exit = { opacity = 0 }, transition = { opacity = 100 } } end
        local page = If { condition = true, fast("first"),
                          Probe { id = "slow", exit = { opacity = 0 }, transition = { opacity = 500 } }, fast("last") }
        root = Column { Loader { item = function() return s.on and page or nil end, exit = { opacity = 0 } } })");
    framesUntilIdle();
    run("s.on = false");
    frames(10); // past the fast ones' 100 ms
    for (int i = 0; i < 10; ++i) {
        frame();
        ASSERT_TRUE(rendered("slow"));
        for (const std::string_view id : {"first", "last"}) {
            SCOPED_TRACE(id);
            EXPECT_TRUE(probe(id).look.exiting);
            EXPECT_EQ(probe(id).look.opacity, 0.0f);
        }
    }
    framesUntilIdle();
    EXPECT_EQ(probesNextFrame(), 0);
}
