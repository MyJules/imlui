// Pen and touch input, driven by native.injectTouch and native.injectPen through the headless frame harness: touch
// drags scrolling a ScrollView and a ListView (the item under the finger losing the press), the fling after a fast
// release, a tap still clicking, a Slider in a scroll view not following a scrolling drag, the mouse and the pen not
// scrolling, a Canvas's pointer events from the mouse, the pen (pressure, tilt, eraser, barrel, every sample of a
// frame) and fingers, its two-finger gesture and its claim on the fingers that draw, native.pen() and
// native.touches(), and imlui.input.pointer_input's pen samples and frame boundaries.
#include <gtest/gtest.h>

import std;

import imgui;
import lua;
import imlui.lua.errors;
import imlui.lua.native;
import imlui.theme.dpi;
import imlui.types.element;
import imlui.types.frame;
import imlui.types.type_builder;
import imlui.ui.elements.list_view;
import imlui.ui.elements.scroll_view;
import imlui.ui.elements.slider;
import imlui.runtime.frame_request;
import imlui.input.pointer_input;
import imlui.runtime.touch_scroll;
import imlui.test.headless_frame;
import imlui.test.last_item_probe;

using namespace imlui;

namespace {

using Probe = test::LastItemProbe;

class PointerTest : public ::testing::Test {
protected:
    void SetUp() override {
        pointer::reset();
        touch::reset();
        m_h.registerType<Probe>("Probe");
    }
    void TearDown() override {
        pointer::reset();
        touch::reset();
    }

    void run(const std::string& code) { ASSERT_EQ(m_h.run(code), "") << code; }
    void check(const std::string& condition) {
        ASSERT_EQ(m_h.run("assert(" + condition + ", 'failed: ' .. [[" + condition + "]])"), "");
    }
    void frames(int n = 1) { m_h.renderFrames("root", n); }
    void touchAt(int id, std::string_view phase, float x, float y) {
        run(std::format("native.injectTouch({}, '{}', {}, {})", id, phase, x, y));
    }
    /// A finger down at (x, y), then moved by (dx, dy) a frame for `steps` frames, held still for `still` frames and
    /// lifted.
    void drag(float x, float y, float dx, float dy, int steps, int still = 0) {
        touchAt(1, "down", x, y);
        frames(2); // the touch moves ImGui's mouse there on one frame, presses on the next
        for (int i = 1; i <= steps; ++i) {
            touchAt(1, "move", x + dx * static_cast<float>(i), y + dy * static_cast<float>(i));
            frames();
        }
        frames(still);
        touchAt(1, "up", x + dx * static_cast<float>(steps), y + dy * static_cast<float>(steps));
        frames();
    }
    void pen(float x, float y, const std::string& opts = "") {
        run(std::format("native.injectPen({}, {}{})", x, y, opts.empty() ? "" : ", " + opts));
    }
    [[nodiscard]] Probe& probe(const char* name = "probe") { return *m_h.instance<Probe>(name); }

    test::HeadlessFrame m_h{test::HeadlessFrame::Options{.builtins = true}};
};

/// A ScrollView 200 high over 40 buttons of 50dp, each counting its clicks in `clicks[i]`.
constexpr std::string_view scrollOfButtons = R"(
    clicks = {}
    local items = {}
    for i = 1, 40 do
        items[i] = Button { "Item " .. i, width = 300, height = 50,
                            onClicked = function() clicks[i] = (clicks[i] or 0) + 1 end }
    end
    root = ScrollView { id = "view", height = 200, spacing = 0, Column { spacing = 0, table.unpack(items) } })";

} // namespace

// ------------------------------------------------------------------ touch scrolling

// A finger dragged up scrolls the content with it; the button it pressed loses the press and doesn't click.
TEST_F(PointerTest, TouchDragScrollsAScrollViewAndCancelsThePress) {
    run(std::string{scrollOfButtons});
    frames(2);
    ScrollView* view = m_h.instance<ScrollView>("view");
    ASSERT_NE(view, nullptr);
    drag(100.0f, 150.0f, 0.0f, -10.0f, 10, 10); // held still before lifting: no fling
    frames(3);
    // The first move past the slop starts the scroll; every move after it moves the content as much.
    EXPECT_NEAR(view->scroll().y, 90.0f, 1.0f);
    run("n = 0; for _, c in pairs(clicks) do n = n + c end");
    check("n == 0");
    EXPECT_FALSE(touch::scrolling());
    EXPECT_TRUE(luaui::errors().empty());
}

// A tap (no move past the slop) clicks the button under it, as a mouse click does.
TEST_F(PointerTest, TouchTapOnAScrollViewClicks) {
    run(std::string{scrollOfButtons});
    frames(2);
    touchAt(1, "down", 100.0f, 30.0f);
    frames(2);
    touchAt(1, "move", 103.0f, 32.0f); // within the slop
    frames();
    touchAt(1, "up", 103.0f, 32.0f);
    frames(2);
    check("clicks[1] == 1");
    EXPECT_FLOAT_EQ(m_h.instance<ScrollView>("view")->scroll().y, 0.0f);
}

// A new Lua state (a reload) forgets the injected finger and pen. When that load fails, the old state keeps running,
// so what they held down is let go too: ImGui's left button mustn't stay pressed for it.
TEST_F(PointerTest, ANewStateLetsGoOfInjectedButtons) {
    run("root = Column { Text { 'x' } }");
    frames(2);
    const auto newState = [] {
        luaui::NativeHooks hooks;
        lua::State* state = lua::newstate();
        lua::openlibs(state);
        luaui::registerNative(state, &hooks);
        lua::close(state); // its load failed
    };
    touchAt(1, "down", 10.0f, 10.0f);
    frames(2);
    ASSERT_TRUE(ImGui::IsMouseDown(0));
    newState();
    frames();
    EXPECT_FALSE(ImGui::IsMouseDown(0)) << "the finger's press";
    touchAt(1, "up", 10.0f, 10.0f); // the old state's lift: nothing to let go any more
    frames();
    EXPECT_FALSE(ImGui::IsMouseDown(0));

    pen(10.0f, 10.0f, "{ down = true }");
    frames(2);
    ASSERT_TRUE(ImGui::IsMouseDown(0));
    newState();
    frames();
    EXPECT_FALSE(ImGui::IsMouseDown(0)) << "the pen's press";
    pen(10.0f, 10.0f, "{ proximity = false }");
    frames();
}

// Lifted while moving, the content keeps going, slows down and stops, asking for frames meanwhile.
TEST_F(PointerTest, TouchFlingKeepsScrollingAndStops) {
    run(std::string{scrollOfButtons});
    frames(2);
    ScrollView* view = m_h.instance<ScrollView>("view");
    drag(100.0f, 180.0f, 0.0f, -10.0f, 8);
    const float released = view->scroll().y;
    EXPECT_TRUE(touch::scrolling());
    frames(30); // past the input's settle period: the fling asks for its frames itself
    EXPECT_GT(view->scroll().y, released + 50.0f);
    EXPECT_EQ(secondsUntilFrame(), 0.0);
    float last = view->scroll().y;
    int frame = 0;
    for (; frame < 600 && touch::scrolling(); ++frame) {
        frames();
        EXPECT_GE(view->scroll().y, last); // never back
        last = view->scroll().y;
    }
    EXPECT_LT(frame, 600);
    // The finger's speed over its last tenth of a second (five moves of 10 px and the still frame it lifted on: 500
    // px/s), decaying by e every third of a second until 10 px/s: 500 / 3 - 10 / 3, about 163 px in all.
    EXPECT_NEAR(last - released, 163.0f, 15.0f);
    frames(2);
    EXPECT_FLOAT_EQ(view->scroll().y, last);
}

// A new press stops a fling where it is.
TEST_F(PointerTest, TouchPressStopsAFling) {
    run(std::string{scrollOfButtons});
    frames(2);
    ScrollView* view = m_h.instance<ScrollView>("view");
    drag(100.0f, 180.0f, 0.0f, -10.0f, 8);
    frames(5);
    ASSERT_TRUE(touch::scrolling());
    touchAt(2, "down", 100.0f, 100.0f);
    frames(2);
    EXPECT_FALSE(touch::scrolling());
    const float stopped = view->scroll().y;
    frames(5);
    EXPECT_FLOAT_EQ(view->scroll().y, stopped);
    touchAt(2, "up", 100.0f, 100.0f);
    frames();
}

// A ListView scrolls by touch like the ScrollView it extends, building what comes into view.
TEST_F(PointerTest, TouchDragScrollsAListView) {
    run(R"(
        made = {}
        root = ListView { id = "list", height = 200, spacing = 0, model = 1000,
                          delegate = function(i) made[i] = Button { "Row " .. i, width = 300, height = 40 }
                                                 return made[i] end })");
    frames(3);
    ListView* list = m_h.instance<ListView>("list");
    ASSERT_NE(list, nullptr);
    drag(100.0f, 190.0f, 0.0f, -15.0f, 11, 10);
    frames(2);
    EXPECT_NEAR(list->scroll().y, 150.0f, 1.0f);
    check("made[10] ~= nil");
}

// Inside a vertical list a vertical drag over a slider scrolls and leaves the value; a horizontal one drags it; a tap
// sets it, on release.
TEST_F(PointerTest, SliderInAScrollViewWaitsForTheTouchToDecide) {
    run(R"(
        s = state { v = 0 }
        local rows = { Probe { id = "probe", Slider { value = bind(s, "v"), from = 0, to = 100, width = 300 } } }
        for i = 1, 30 do rows[#rows + 1] = Spacer { height = 40 } end
        root = ScrollView { id = "view", height = 200, spacing = 0, Column { spacing = 0, table.unpack(rows) } })");
    frames(3);
    const ImVec2 a = probe().min(), b = probe().max();
    const float cy = (a.y + b.y) * 0.5f;
    ScrollView* view = m_h.instance<ScrollView>("view");

    // Down a little to the right of the middle, then up: a scroll.
    drag(a.x + 200.0f, cy, 1.0f, -6.0f, 5, 10);
    check("s.v == 0");
    EXPECT_GT(view->scroll().y, 10.0f);

    // Back to the top, then across: the slider follows the finger.
    run("s.v = 0");
    frames();
    drag(a.x + 50.0f, cy - view->scroll().y, 30.0f, 0.0f, 5);
    frames();
    check("s.v > 50");
    EXPECT_GT(view->scroll().y, 10.0f); // the scroll stayed where it was

    // A tap sets the value where it lands, on release.
    run("s.v = 0");
    frames();
    const float y = cy - view->scroll().y;
    touchAt(1, "down", a.x + 150.0f, y);
    frames(3);
    check("s.v == 0"); // held: a scroll view may still take it
    touchAt(1, "up", a.x + 150.0f, y);
    frames(2);
    check("s.v > 40 and s.v < 60");
}

// The mouse and the pen don't drag-scroll: they press and drag what is under them.
TEST_F(PointerTest, MouseAndPenDontDragScroll) {
    run(std::string{scrollOfButtons});
    frames(2);
    ScrollView* view = m_h.instance<ScrollView>("view");
    run("native.injectMouse(100, 150)");
    frames();
    run("native.injectMouse(100, 150, true)");
    frames();
    for (int i = 1; i <= 8; ++i) {
        run(std::format("native.injectMouse(100, {})", 150 - 10 * i));
        frames();
    }
    run("native.injectMouse(100, 70, false)");
    frames(2);
    EXPECT_FLOAT_EQ(view->scroll().y, 0.0f);

    pen(100.0f, 150.0f);
    frames();
    pen(100.0f, 150.0f, "{ down = true }");
    frames();
    for (int i = 1; i <= 8; ++i) {
        pen(100.0f, 150.0f - 10.0f * static_cast<float>(i));
        frames();
    }
    pen(100.0f, 70.0f, "{ down = false }");
    frames(2);
    EXPECT_FLOAT_EQ(view->scroll().y, 0.0f);
    EXPECT_FALSE(touch::scrolling());
}

// The pen is a pointer for ordinary widgets: it drags a slider and clicks a button.
TEST_F(PointerTest, PenDrivesOrdinaryWidgets) {
    run(R"(
        s = state { v = 0, clicks = 0 }
        root = Column {
            Probe { id = "probe", Slider { value = bind(s, "v"), from = 0, to = 100, width = 300 } },
            Probe { id = "button", Button { "Go", onClicked = function() s.clicks = s.clicks + 1 end } },
        })");
    frames(2);
    const ImVec2 a = probe().min(), b = probe().max();
    const float cy = (a.y + b.y) * 0.5f;
    pen(a.x + 20.0f, cy);
    frames();
    pen(a.x + 20.0f, cy, "{ down = true, pressure = 0.4 }");
    frames();
    pen(b.x - 2.0f, cy, "{ pressure = 0.6 }");
    frames();
    pen(b.x - 2.0f, cy, "{ down = false }");
    frames(2);
    check("s.v > 95");
    EXPECT_EQ(ImGui::GetIO().MouseSource, ImGuiMouseSource_Pen);

    const ImVec2 c = probe("button").center();
    pen(c.x, c.y);
    frames();
    pen(c.x, c.y, "{ down = true }");
    frames();
    pen(c.x, c.y, "{ down = false }");
    frames(2);
    check("s.clicks == 1");
}

// ------------------------------------------------------------------ Canvas pointer events

namespace {

/// A Canvas that records its pointer events in `log` ("pressed pen 0.50", ...) and keeps the last event table of
/// each kind (`pressed`, `moved`, `released`) and the gestures in `gestures`.
constexpr std::string_view loggingCanvas = R"(
    log, gestures = {}, {}
    local function note(kind)
        return function(_, e)
            _ENV[kind] = e
            log[#log + 1] = string.format("%s %s %d %.2f", kind, e.pointer, e.id, e.pressure)
        end
    end
    canvas = Canvas { height = 300, onPointerPressed = note("pressed"), onPointerMoved = note("moved"),
                      onPointerReleased = note("released"),
                      onGesture = function(_, g) gestures[#gestures + 1] = g end })";

} // namespace

// A mouse press, drag and release on the canvas, relative to it in dp.
TEST_F(PointerTest, CanvasMouseStroke) {
    run(std::string{loggingCanvas} + "\nroot = Probe { id = 'probe', canvas }");
    frames(2);
    const ImVec2 a = probe().min();
    run(std::format("native.injectMouse({}, {})", a.x + 10.0f, a.y + 20.0f));
    frames();
    run(std::format("native.injectMouse({}, {}, true)", a.x + 10.0f, a.y + 20.0f));
    frames();
    run(std::format("native.injectMouse({}, {})", a.x + 30.0f, a.y + 25.0f));
    frames();
    run(std::format("native.injectMouse({}, {}, false)", a.x + 30.0f, a.y + 25.0f));
    frames();
    check("#log == 3");
    check("log[1] == 'pressed mouse 0 1.00' and log[2] == 'moved mouse 0 1.00' and log[3] == 'released mouse 0 0.00'");
    check("pressed.x == 10 and pressed.y == 20 and moved.x == 30 and moved.y == 25");
}

// A pen stroke: every sample of a frame, with its pressure, tilt, eraser and barrel button.
TEST_F(PointerTest, CanvasPenStrokeWithPressureAndTilt) {
    run(std::string{loggingCanvas} + "\nroot = Probe { id = 'probe', canvas }");
    frames(2);
    const ImVec2 a = probe().min();
    const auto at = [&](float x, float y) { return std::pair{a.x + x, a.y + y}; };
    auto [x0, y0] = at(40.0f, 40.0f);
    pen(x0, y0); // hovering
    frames();
    check("#log == 0");
    pen(x0, y0, "{ down = true, pressure = 0.25, tiltX = 30, tiltY = -10, rotation = 90 }");
    frames();
    check("log[1] == 'pressed pen 0 0.25'");
    check("pressed.x == 40 and pressed.y == 40 and pressed.tiltX == 30 and pressed.tiltY == -10");
    check("pressed.rotation == 90 and not pressed.eraser and not pressed.barrel");
    // Three updates in one frame: three moves, in order.
    auto [x1, y1] = at(50.0f, 40.0f);
    pen(x1, y1, "{ pressure = 0.5 }");
    auto [x2, y2] = at(60.0f, 42.0f);
    pen(x2, y2, "{ pressure = 0.75, barrel = true }");
    auto [x3, y3] = at(70.0f, 44.0f);
    pen(x3, y3, "{ pressure = 1 }");
    frames();
    check("#log == 4");
    check("log[2] == 'moved pen 0 0.50' and log[3] == 'moved pen 0 0.75' and log[4] == 'moved pen 0 1.00'");
    check("moved.x == 70 and moved.y == 44 and moved.barrel");
    pen(x3, y3, "{ down = false }");
    frames();
    check("log[5] == 'released pen 0 0.00'");
    // The eraser end.
    pen(x0, y0, "{ down = true, eraser = true, barrel = false, pressure = 0.5 }");
    frames();
    check("pressed.eraser and log[6] == 'pressed pen 0 0.50'");
    pen(x0, y0, "{ down = false, proximity = false }");
    frames();
    check("released.pointer == 'pen' and #log == 7");
    check("native.pen() == nil");
}

// A pen that goes down beside the canvas and moves onto it isn't the canvas's stroke.
TEST_F(PointerTest, CanvasPenStrokeMustStartOnIt) {
    run(std::string{loggingCanvas} + "\nroot = Column { Spacer { height = 100 }, Probe { id = 'probe', canvas } }");
    frames(2);
    const ImVec2 a = probe().min();
    pen(a.x + 40.0f, a.y - 50.0f);
    frames();
    pen(a.x + 40.0f, a.y - 50.0f, "{ down = true }");
    frames();
    pen(a.x + 40.0f, a.y + 50.0f);
    frames();
    pen(a.x + 40.0f, a.y + 50.0f, "{ down = false }");
    frames();
    check("#log == 0");
}

// Two fingers: each one's events with its id, and the gesture of their spread, turn and move.
TEST_F(PointerTest, CanvasFingersAndGesture) {
    run(std::string{loggingCanvas} + "\nroot = Probe { id = 'probe', canvas }");
    frames(2);
    const ImVec2 a = probe().min();
    touchAt(7, "down", a.x + 100.0f, a.y + 100.0f);
    frames(2);
    touchAt(8, "down", a.x + 200.0f, a.y + 100.0f);
    frames();
    check("log[1] == 'pressed touch 7 1.00' and log[2] == 'pressed touch 8 1.00'");
    run("local t = native.touches(); assert(#t == 2 and t[1].id == 7 and t[2].id == 8, #t)");
    check("#gestures == 0");
    // Apart: the spread grows by half.
    touchAt(8, "move", a.x + 250.0f, a.y + 100.0f);
    frames();
    check("#gestures == 1");
    check("math.abs(gestures[1].scale - 1.5) < 1e-6 and gestures[1].dx == 25 and gestures[1].dy == 0");
    check("gestures[1].fingers == 2 and gestures[1].x == 175 and gestures[1].y == 100");
    // A quarter turn clockwise around the first finger.
    touchAt(8, "move", a.x + 100.0f, a.y + 250.0f);
    frames();
    check("math.abs(gestures[2].rotation - 90) < 1e-4 and math.abs(gestures[2].scale - 1) < 1e-6");
    touchAt(8, "up", a.x + 100.0f, a.y + 250.0f);
    touchAt(7, "up", a.x + 100.0f, a.y + 100.0f);
    frames(2);
    check("log[#log] == 'released touch 7 0.00' and log[#log - 1] == 'released touch 8 0.00'");
    check("#native.touches() == 0");
}

// A canvas that handles pointers keeps the finger drawing on it: the scroll view around it doesn't scroll.
TEST_F(PointerTest, CanvasInAScrollViewKeepsItsFinger) {
    run(std::string{loggingCanvas} + R"(
        root = ScrollView { id = "view", height = 200, Column { Probe { id = 'probe', canvas }, Spacer { height = 600 } } })");
    frames(3);
    const ImVec2 a = probe().min();
    drag(a.x + 100.0f, a.y + 150.0f, 0.0f, -10.0f, 8);
    frames(2);
    EXPECT_FLOAT_EQ(m_h.instance<ScrollView>("view")->scroll().y, 0.0f);
    check("log[1] == 'pressed touch 1 1.00' and released ~= nil and released.y == 70");
    run("n = 0; for _, l in ipairs(log) do if l:find('^moved') then n = n + 1 end end");
    check("n == 8");
}

// The painter has the pointer's kind and the pen's state.
TEST_F(PointerTest, PainterSeesThePen) {
    run(R"(
        seen = {}
        root = Probe { id = "probe", Canvas { height = 100, onPaint = function(_, p)
            seen = { pointer = p.pointer, pressure = p.pressure, tiltX = p.tiltX, eraser = p.eraser, barrel = p.barrel }
        end } })");
    frames(2);
    check("seen.pointer == 'mouse' and seen.pressure == 0");
    const ImVec2 c = probe().center();
    pen(c.x, c.y, "{ down = true, pressure = 0.5, tiltX = -20, barrel = true }");
    frames();
    check("seen.pointer == 'pen' and seen.pressure == 0.5 and seen.tiltX == -20 and seen.barrel and not seen.eraser");
    run("p = native.pen()");
    check(std::format("p.down and p.pressure == 0.5 and p.x == {} and p.y == {} and p.barrel", c.x / dpiScale(),
                      c.y / dpiScale()));
    pen(c.x, c.y, "{ down = false }");
    frames();
}

// ------------------------------------------------------------------ the tooling and the input queue

TEST_F(PointerTest, InjectionChecksItsArguments) {
    EXPECT_NE(m_h.run("native.injectTouch('a', 'down', 1, 2)").find("finger id"), std::string::npos);
    EXPECT_NE(m_h.run("native.injectTouch(1, 'press', 1, 2)").find("unknown phase 'press'"), std::string::npos);
    EXPECT_NE(m_h.run("native.injectTouch(1, 'down')").find("position"), std::string::npos);
    EXPECT_NE(m_h.run("native.injectPen(1)").find("position"), std::string::npos);
    EXPECT_NE(m_h.run("native.injectPen(1, 2, 3)").find("options must be a table"), std::string::npos);
}

// One pen update is one sample (its motion and axes together, the contact last), whatever order its events come in;
// what is fed between frames is the next frame's.
TEST_F(PointerTest, PenSamplesFollowUpdatesAndFrames) {
    run("root = Column {}");
    frames();
    pointer::penMotion(10.0f, 10.0f, 1); // hovering: a hover sample, unless this update is the contact's
    pointer::penAxis(pointer::PenAxis::Pressure, 0.3f, 1);
    pointer::penTouch(true, false, 1); // the contact, last of its update
    pointer::penMotion(12.0f, 10.0f, 2);
    pointer::penAxis(pointer::PenAxis::Pressure, 0.4f, 2);
    pointer::penAxis(pointer::PenAxis::TiltX, 5.0f, 2);
    pointer::penMotion(14.0f, 10.0f, 3);
    pointer::penAxis(pointer::PenAxis::Pressure, 0.5f, 3); // waits for the next update or the frame
    EXPECT_TRUE(pointer::penSamples().empty());            // the last frame's: nothing
    frames();
    const std::span<const pointer::PenSample> samples = pointer::penSamples();
    ASSERT_EQ(samples.size(), 3u);
    EXPECT_EQ(samples[0].phase, pointer::PenPhase::Down);
    EXPECT_FLOAT_EQ(samples[0].state.pressure, 0.3f);
    EXPECT_FLOAT_EQ(samples[0].state.x, 10.0f);
    EXPECT_EQ(samples[1].phase, pointer::PenPhase::Move);
    EXPECT_FLOAT_EQ(samples[1].state.pressure, 0.4f);
    EXPECT_FLOAT_EQ(samples[1].state.tiltX, 5.0f);
    EXPECT_EQ(samples[2].phase, pointer::PenPhase::Move);
    EXPECT_FLOAT_EQ(samples[2].state.x, 14.0f);
    EXPECT_FLOAT_EQ(samples[2].state.pressure, 0.5f);
    EXPECT_TRUE(pointer::pen().down);
    EXPECT_FLOAT_EQ(pointer::lastPenDown().x, 10.0f);

    // The lift comes first in its update: the motion after it is a hover sample.
    pointer::penTouch(false, false, 4);
    pointer::penMotion(20.0f, 10.0f, 4);
    frames();
    ASSERT_EQ(pointer::penSamples().size(), 2u);
    EXPECT_EQ(pointer::penSamples()[0].phase, pointer::PenPhase::Up);
    EXPECT_FLOAT_EQ(pointer::penSamples()[0].state.x, 14.0f);
    EXPECT_EQ(pointer::penSamples()[1].phase, pointer::PenPhase::Hover);
    EXPECT_FLOAT_EQ(pointer::penSamples()[1].state.x, 20.0f);
    EXPECT_FALSE(pointer::pen().down);
    EXPECT_FLOAT_EQ(pointer::pen().x, 20.0f);
    frames();
    EXPECT_TRUE(pointer::penSamples().empty());

    // Fingers and the system pinch.
    pointer::touch(pointer::TouchPhase::Down, 3, 5.0f, 6.0f, 0.5f);
    pointer::pinch(1.25f);
    pointer::pinch(2.0f);
    frames();
    ASSERT_EQ(pointer::fingers().size(), 1u);
    EXPECT_FLOAT_EQ(pointer::fingers()[0].pressure, 0.5f);
    EXPECT_FLOAT_EQ(pointer::pinchScale(), 2.5f);
    pointer::touch(pointer::TouchPhase::Cancel, 3, 5.0f, 6.0f, 0.0f);
    frames();
    EXPECT_TRUE(pointer::fingers().empty());
    EXPECT_FLOAT_EQ(pointer::pinchScale(), 1.0f);
}

// Frames on which nothing asked for the input: their samples are gone, as ImGui's own events would be, and only leave
// their state. They used to be the first asking frame's, all of them.
TEST_F(PointerTest, SamplesOfFramesNobodyAskedInLeaveOnlyTheirState) {
    run("root = Column {}");
    frames();
    pointer::penMotion(10.0f, 10.0f, 1);
    pointer::penTouch(true, false, 1);
    pointer::touch(pointer::TouchPhase::Down, 1, 5.0f, 5.0f, 1.0f);
    pointer::touch(pointer::TouchPhase::Down, 2, 6.0f, 6.0f, 1.0f);
    pointer::pinch(3.0f);
    frames();
    pointer::penMotion(12.0f, 10.0f, 2);
    pointer::touch(pointer::TouchPhase::Up, 1, 5.0f, 5.0f, 0.0f);
    pointer::pinch(2.0f);
    frames(3);
    pointer::penMotion(14.0f, 10.0f, 3); // the asking frame's own
    pointer::touch(pointer::TouchPhase::Move, 2, 7.0f, 7.0f, 1.0f);
    pointer::pinch(1.25f);
    frames();
    ASSERT_EQ(pointer::penSamples().size(), 1u);
    EXPECT_EQ(pointer::penSamples()[0].phase, pointer::PenPhase::Move);
    EXPECT_FLOAT_EQ(pointer::penSamples()[0].state.x, 14.0f);
    EXPECT_TRUE(pointer::pen().down);
    EXPECT_FLOAT_EQ(pointer::lastPenDown().x, 10.0f);
    ASSERT_EQ(pointer::touchSamples().size(), 1u);
    EXPECT_EQ(pointer::touchSamples()[0].id, 2u);
    ASSERT_EQ(pointer::fingers().size(), 1u);
    EXPECT_FLOAT_EQ(pointer::fingers()[0].x, 7.0f);
    EXPECT_FLOAT_EQ(pointer::pinchScale(), 1.25f);

    // An update that waited for the next one (or a frame) is its own frame's too, and the state has it.
    pointer::penMotion(16.0f, 10.0f, 4);
    frames(2);
    EXPECT_TRUE(pointer::penSamples().empty());
    EXPECT_FLOAT_EQ(pointer::pen().x, 16.0f);

    // More than the queue keeps while nobody asks: the lift dropped from it still counts.
    pointer::touch(pointer::TouchPhase::Up, 2, 7.0f, 7.0f, 0.0f);
    pointer::touch(pointer::TouchPhase::Down, 3, 1.0f, 1.0f, 1.0f);
    for (std::size_t i = 0; i < pointer::maxPending; ++i)
        pointer::touch(pointer::TouchPhase::Move, 3, static_cast<float>(i), 1.0f, 1.0f);
    frames(2);
    EXPECT_TRUE(pointer::touchSamples().empty());
    ASSERT_EQ(pointer::fingers().size(), 1u);
    EXPECT_EQ(pointer::fingers()[0].id, 3u);
}

// A canvas that comes into view gets nothing of the stroke drawn there before, and a zoomable view no earlier pinch.
TEST_F(PointerTest, ACanvasThatAppearsGetsNoEarlierInput) {
    run(std::string{loggingCanvas} + R"(
        s = state { shown = false, zoom = 1 }
        canvas.visible = function() return s.shown end
        root = Probe { id = 'probe', Column { spacing = 0, height = 600, canvas,
            ScrollView { height = 200, zoomable = true, zoom = bind(s, "zoom"), visible = function() return s.shown end,
                         Spacer { height = 1000 } } } })");
    frames(2);
    const ImVec2 a = probe().min();
    for (const float y : {50.0f, 400.0f}) { // over the canvas, then over the view
        run("s.shown = false");
        frames(2);
        for (int stroke = 0; stroke < 3; ++stroke) {
            pen(a.x + 10.0f, a.y + y, "{ down = true, pressure = 0.5 }");
            frames();
            pen(a.x + 30.0f, a.y + y, "{ down = true, pressure = 0.5 }");
            frames();
            pen(a.x + 40.0f, a.y + y, "{ down = false }");
            frames();
        }
        pointer::pinch(2.0f);
        frames(2);
        run("s.shown = true");
        frames(3);
        check("#log == 0 and #gestures == 0 and s.zoom == 1");
    }
    // What comes while they are there counts.
    pointer::pinch(2.0f);
    frames(2);
    check("s.zoom == 2");
    pen(a.x + 10.0f, a.y + 50.0f, "{ down = true, pressure = 0.5 }");
    frames(2);
    pen(a.x + 10.0f, a.y + 50.0f, "{ down = false }");
    frames(2);
    check("#log == 2");
}

// A canvas hidden in the middle of a stroke, the pen and the fingers lifted and down again elsewhere before it shows:
// the stroke is over, and the new press isn't the canvas's. It went on from the new place, as both were down again.
TEST_F(PointerTest, AHiddenCanvasEndsAStrokeLiftedMeanwhile) {
    run(std::string{loggingCanvas} + R"(
        s = state { shown = true }
        canvas.visible = function() return s.shown end
        root = Probe { id = 'probe', Column { spacing = 0, height = 600, canvas } })");
    frames(2);
    const ImVec2 a = probe().min();
    const auto hideFor = [&](const std::function<void()>& meanwhile) {
        run("s.shown = false");
        frames(2);
        meanwhile();
        run("s.shown = true");
    };
    pen(a.x + 10.0f, a.y + 50.0f);
    frames();
    pen(a.x + 10.0f, a.y + 50.0f, "{ down = true, pressure = 0.5 }");
    frames(2);
    check("#log == 1 and log[1] == 'pressed pen 0 0.50'");
    hideFor([&] {
        pen(a.x + 10.0f, a.y + 50.0f, "{ down = false }");
        frames();
        pen(a.x + 10.0f, a.y + 500.0f, "{ down = true, pressure = 0.5 }");
        frames();
    });
    pen(a.x + 60.0f, a.y + 60.0f, "{ pressure = 0.75 }"); // onto the canvas, on the frame it shows
    frames(3);
    pen(a.x + 70.0f, a.y + 60.0f);
    frames();
    check("#log == 2 and log[2] == 'released pen 0 0.00'");
    pen(a.x + 70.0f, a.y + 60.0f, "{ down = false, proximity = false }");
    frames(2);
    check("#log == 2");

    // Held all along, the stroke goes on.
    pen(a.x + 10.0f, a.y + 50.0f, "{ down = true, pressure = 0.5 }");
    frames(2);
    hideFor([&] { frames(); });
    pen(a.x + 20.0f, a.y + 50.0f);
    frames();
    pen(a.x + 20.0f, a.y + 50.0f, "{ down = false, proximity = false }");
    frames(2);
    check("#log == 5 and log[3] == 'pressed pen 0 0.50' and log[4] == 'moved pen 0 0.50'");
    check("log[5] == 'released pen 0 0.00'");

    // The fingers (systems use an id again).
    run("log = {}");
    touchAt(1, "down", a.x + 100.0f, a.y + 100.0f);
    frames(2);
    touchAt(2, "down", a.x + 200.0f, a.y + 100.0f);
    frames();
    check("#log == 2");
    hideFor([&] {
        touchAt(1, "up", a.x + 100.0f, a.y + 100.0f);
        touchAt(2, "up", a.x + 200.0f, a.y + 100.0f);
        frames(2);
        touchAt(1, "down", a.x + 100.0f, a.y + 500.0f);
        touchAt(2, "down", a.x + 200.0f, a.y + 500.0f);
        frames(2);
    });
    touchAt(2, "move", a.x + 250.0f, a.y + 100.0f);
    frames(2);
    touchAt(2, "move", a.x + 260.0f, a.y + 100.0f);
    frames();
    check("#log == 4 and #gestures == 0");
    check("log[3] == 'released touch 1 0.00' and log[4] == 'released touch 2 0.00'");
    touchAt(1, "up", a.x + 100.0f, a.y + 500.0f);
    touchAt(2, "up", a.x + 260.0f, a.y + 100.0f);
    frames(2);
    check("#log == 4");
}

namespace {

/// Scrolls the window it renders in to `y` with ImGui::SetScrollY when `y` >= 0, as a ListView's anchor correction or
/// positionViewAtIndex does: ImGui applies it as the window begins on the next frame.
class ScrollSetter final : public Element {
public:
    static void declare(TypeBuilder<ScrollSetter>& type) {
        type.property("y", &ScrollSetter::y, &ScrollSetter::setY).nonVisual();
    }
    void render(Frame&) override {
        if (m_y >= 0.0f) ImGui::SetScrollY(m_y);
    }
    [[nodiscard]] float y() const { return m_y; }
    void setY(float y) { m_y = y; }

private:
    float m_y = -1.0f;
};

} // namespace

// The content moving the scroll during a touch drag (a ListView correcting for rows measured at another height than
// estimated, positionViewAtIndex) isn't undone by the drag: the finger's delta adds to where the content scrolled.
TEST_F(PointerTest, TouchDragComposesWithTheContentsOwnScroll) {
    m_h.registerType<ScrollSetter>("ScrollSetter");
    run(std::string{scrollOfButtons} + R"(
        jump = state { y = -1 }
        table.insert(root, 1, ScrollSetter { y = function() return jump.y end }))");
    frames(2);
    ScrollView* view = m_h.instance<ScrollView>("view");
    ASSERT_NE(view, nullptr);
    touchAt(1, "down", 100.0f, 150.0f);
    frames(2);
    float y = 150.0f;
    for (int i = 0; i < 4; ++i) {
        y -= 10.0f;
        touchAt(1, "move", 100.0f, y);
        frames();
    }
    ASSERT_TRUE(touch::scrolling());
    const float before = view->scroll().y;
    EXPECT_GT(before, 10.0f);
    run("jump.y = 1000");
    y -= 10.0f;
    touchAt(1, "move", 100.0f, y);
    frames(); // the content asks for 1000 (taken as the window begins on the next frame)
    run("jump.y = -1");
    y -= 10.0f;
    touchAt(1, "move", 100.0f, y);
    frames();
    EXPECT_NEAR(view->scroll().y, 1010.0f, 1.0f);
    touchAt(1, "up", 100.0f, y);
    frames();
    EXPECT_TRUE(luaui::errors().empty());
}
