// Touch follow-ups to pointer_input_test.cpp, driven the same way (native.injectTouch, native.injectPen and
// native.injectMouse through the headless frame harness): nested scroll views handing a drag and a fling on to the one
// around them at their end, the overscroll at a view's ends (its rubber band, bound, spring back and fling bounce, and
// how it draws: stretched, shifted or not at all), a zoomable ScrollView's pinch (two fingers and the system's) and
// Ctrl + wheel zoom (native.injectKey, native.injectMouse's wheel), and a Canvas's hover events and the pen's other
// axes.
#include <gtest/gtest.h>

import std;

import imgui;
import lua;
import imlui.lua.errors;
import imlui.theme.dpi;
import imlui.theme.theme;
import imlui.types.element;
import imlui.types.frame;
import imlui.types.type_builder;
import imlui.ui.elements.scroll_view;
import imlui.runtime.frame_request;
import imlui.input.pointer_input;
import imlui.runtime.touch_scroll;
import imlui.test.headless_frame;
import imlui.test.last_item_probe;

using namespace imlui;

namespace {

using Probe = test::LastItemProbe;

/// Draws a 10 x 10 square where it is laid out and remembers its first vertex, so a test sees where its drawing went
/// (after a transform) against where it was laid out.
class DrawMarker final : public Element {
public:
    static void declare(TypeBuilder<DrawMarker>&) {}
    void render(Frame&) override {
        m_list = ImGui::GetWindowDrawList();
        m_vertex = m_list->VtxBuffer.Size;
        m_laidOut = ImGui::GetCursorScreenPos();
        m_list->AddRectFilled(m_laidOut, {m_laidOut.x + 10.0f, m_laidOut.y + 10.0f}, 0xFFFFFFFFu);
        ImGui::Dummy({10.0f, 10.0f});
    }
    /// Where it was laid out on the last frame (its top-left corner).
    [[nodiscard]] ImVec2 laidOut() const { return m_laidOut; }
    /// Where its top-left corner was drawn (valid until the next frame begins).
    [[nodiscard]] ImVec2 drawn() const { return m_list->VtxBuffer.Data[m_vertex].pos; }

private:
    ImDrawList* m_list = nullptr;
    int m_vertex = 0;
    ImVec2 m_laidOut{};
};

class TouchGestureTest : public ::testing::Test {
protected:
    void SetUp() override {
        pointer::reset();
        touch::reset();
        m_h.registerType<Probe>("Probe");
        m_h.registerType<DrawMarker>("DrawMarker");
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
    /// Finger 1 down at (x, y), moved by (dx, dy) a frame for `steps` frames, held still for `still` frames; lifted
    /// unless `lift` is false.
    void drag(float x, float y, float dx, float dy, int steps, int still = 0, bool lift = true) {
        touchAt(1, "down", x, y);
        frames(2); // the touch moves ImGui's mouse there on one frame, presses on the next
        for (int i = 1; i <= steps; ++i) {
            touchAt(1, "move", x + dx * static_cast<float>(i), y + dy * static_cast<float>(i));
            frames();
        }
        frames(still);
        if (!lift) return;
        touchAt(1, "up", x + dx * static_cast<float>(steps), y + dy * static_cast<float>(steps));
        frames();
    }
    /// Holds Ctrl down (and Alt with it when `alt`), or lets go of both; one frame.
    void ctrl(bool down, bool alt = false) {
        run(std::format("native.injectKey('Ctrl', {}, {}, false, {})", down, down, alt));
        frames();
    }
    /// The mouse to (x, y), then `notches` of the wheel there (positive: up), each followed by one frame.
    void wheel(float x, float y, float notches) {
        run(std::format("native.injectMouse({}, {})", x, y));
        frames();
        run(std::format("native.injectMouse({}, {}, nil, {})", x, y, notches));
        frames();
    }
    void pen(float x, float y, const std::string& opts = "") {
        run(std::format("native.injectPen({}, {}{})", x, y, opts.empty() ? "" : ", " + opts));
    }
    [[nodiscard]] ScrollView& view(const char* id) {
        ScrollView* v = m_h.instance<ScrollView>(id);
        EXPECT_NE(v, nullptr) << id;
        return *v;
    }
    /// Frames until the overscroll of `id` (a view's touch ID) is gone, at most `limit`; how many it took.
    int settle(ImGuiID id, int limit = 240) {
        int n = 0;
        for (; n < limit && (touch::overscroll(id).x != 0.0f || touch::overscroll(id).y != 0.0f); ++n)
            frames();
        return n;
    }

    test::HeadlessFrame m_h{test::HeadlessFrame::Options{.builtins = true}};
};

/// An outer ScrollView 300 high: a 100dp spacer, an inner ScrollView 150 high over 300dp of content (it scrolls 150),
/// and 600dp more.
constexpr std::string_view nested = R"(
    root = ScrollView { id = "outer", height = 300, spacing = 0, Column { spacing = 0,
        Spacer { height = 100 },
        ScrollView { id = "inner", height = 150, spacing = 0, Column { spacing = 0, Spacer { height = 300 } } },
        Spacer { height = 600 } } })";

/// A ScrollView 200 high over 1000dp, with a DrawMarker at its top.
constexpr std::string_view marked = R"(
    root = ScrollView { id = "view", height = 200, spacing = 0, overscroll = mode,
                        Column { spacing = 0, DrawMarker { id = "marker" }, Spacer { height = 1000 } } })";

} // namespace

// ------------------------------------------------------------------ nested scrolling

// A drag on the inner view scrolls it to its end, then the outer one with the rest; dragged back, the inner one moves
// first again.
TEST_F(TouchGestureTest, NestedViewHandsTheDragOnAtItsEnd) {
    run(std::string{nested});
    frames(3);
    ScrollView& outer = view("outer");
    ScrollView& inner = view("inner");
    // On the inner view (y 100..250): 30 moves of 10 up, the first one taking the slop.
    drag(100.0f, 240.0f, 0.0f, -10.0f, 30, 10, false);
    EXPECT_NEAR(inner.scroll().y, 150.0f, 1.0f);
    EXPECT_NEAR(outer.scroll().y, 140.0f, 1.0f);
    // Back down by 100: the inner view takes it all.
    for (int i = 1; i <= 10; ++i) {
        touchAt(1, "move", 100.0f, -60.0f + 10.0f * static_cast<float>(i));
        frames();
    }
    frames(10);
    EXPECT_NEAR(inner.scroll().y, 50.0f, 1.0f);
    EXPECT_NEAR(outer.scroll().y, 140.0f, 1.0f);
    touchAt(1, "up", 100.0f, 40.0f);
    frames(3);
    EXPECT_FALSE(touch::scrolling());
    EXPECT_TRUE(luaui::errors().empty());
}

// A fling on the inner view that reaches its end goes on in the outer one.
TEST_F(TouchGestureTest, NestedViewHandsTheFlingOn) {
    run(std::string{nested});
    frames(3);
    ScrollView& outer = view("outer");
    ScrollView& inner = view("inner");
    drag(100.0f, 240.0f, 0.0f, -20.0f, 6); // 100 px of drag, released fast
    EXPECT_LT(inner.scroll().y, 150.0f);
    EXPECT_FLOAT_EQ(outer.scroll().y, 0.0f);
    for (int i = 0; i < 600 && touch::scrolling(); ++i)
        frames();
    EXPECT_FALSE(touch::scrolling());
    EXPECT_NEAR(inner.scroll().y, 150.0f, 1.0f);
    EXPECT_GT(outer.scroll().y, 50.0f);
}

// A view that doesn't scroll along the drag isn't part of the chain: a horizontal view inside a vertical one passes a
// vertical drag on whole (as before), and nothing overscrolls on it.
TEST_F(TouchGestureTest, OnlyViewsAlongTheDragJoinTheChain) {
    run(R"(
        root = ScrollView { id = "outer", height = 300, spacing = 0, Column { spacing = 0,
            ScrollView { id = "inner", height = 100, width = 200, spacing = 0, Row { Spacer { width = 600, height = 50 } } },
            Spacer { height = 800 } } })");
    frames(3);
    drag(100.0f, 90.0f, 0.0f, -10.0f, 6, 10);
    EXPECT_NEAR(view("outer").scroll().y, 50.0f, 1.0f);
    EXPECT_FLOAT_EQ(view("inner").scroll().x, 0.0f);
}

// ------------------------------------------------------------------ overscroll

// Pulled down at the top: the view shows a rubber-banded pull, never past its limit, and springs back when the finger
// lifts (asking for its frames). The content doesn't scroll.
TEST_F(TouchGestureTest, OverscrollPullsAndSpringsBack) {
    run("mode = nil\n" + std::string{marked});
    frames(3);
    drag(100.0f, 20.0f, 0.0f, 10.0f, 6, 0, false);
    const ImGuiID id = touch::owner();
    ASSERT_NE(id, 0u);
    const float limit = touch::overscrollLimit(200.0f);
    EXPECT_FLOAT_EQ(limit, 30.0f); // 15% of 200 px, below 48dp
    const float small = touch::overscroll(id).y;
    EXPECT_LT(small, -5.0f); // 50 px of pull, shown less
    EXPECT_GT(small, -50.0f * touch::overscrollResistance);
    for (int i = 7; i <= 60; ++i) {
        touchAt(1, "move", 100.0f, 20.0f + 10.0f * static_cast<float>(i));
        frames();
    }
    const float far = touch::overscroll(id).y;
    EXPECT_LT(far, small);
    EXPECT_GT(far, -limit);
    EXPECT_FLOAT_EQ(view("view").scroll().y, 0.0f);
    // Dragged back up a little: the pull gives first, the content stays.
    touchAt(1, "move", 100.0f, 560.0f);
    frames();
    EXPECT_GT(touch::overscroll(id).y, far);
    EXPECT_FLOAT_EQ(view("view").scroll().y, 0.0f);
    touchAt(1, "up", 100.0f, 560.0f);
    frames(20); // past the input's settle period: the spring asks for its frames itself
    EXPECT_EQ(secondsUntilFrame(), 0.0);
    EXPECT_LT(settle(id), 60); // about a third of a second
    EXPECT_FLOAT_EQ(touch::overscroll(id).y, 0.0f);
    EXPECT_FALSE(touch::scrolling()); // a release while pulled doesn't fling
    EXPECT_FLOAT_EQ(view("view").scroll().y, 0.0f);
}

// The pull is drawn: Material (the default skin) stretches the content from the pulled end, whose edge stays put.
TEST_F(TouchGestureTest, OverscrollStretchesByDefault) {
    run("mode = nil\n" + std::string{marked});
    frames(3);
    drag(100.0f, 60.0f, 0.0f, 10.0f, 12, 0, false);
    const float pulled = -touch::overscroll(touch::owner()).y;
    ASSERT_GT(pulled, 5.0f);
    const DrawMarker& marker = *m_h.instance<DrawMarker>("marker");
    EXPECT_FLOAT_EQ(marker.drawn().x, marker.laidOut().x);
    EXPECT_GE(marker.drawn().y, marker.laidOut().y);
    EXPECT_LT(marker.drawn().y, marker.laidOut().y + pulled);
    touchAt(1, "up", 100.0f, 180.0f);
    frames();
}

// "bounce" shifts the content by the pull; "none" leaves it where it is laid out.
TEST_F(TouchGestureTest, OverscrollBounceShifts) {
    run("mode = 'bounce'\n" + std::string{marked});
    frames(3);
    drag(100.0f, 60.0f, 0.0f, 10.0f, 12, 0, false);
    const float pulled = -touch::overscroll(touch::owner()).y;
    ASSERT_GT(pulled, 5.0f);
    const DrawMarker& marker = *m_h.instance<DrawMarker>("marker");
    EXPECT_FLOAT_EQ(marker.drawn().x, marker.laidOut().x);
    EXPECT_NEAR(marker.drawn().y, marker.laidOut().y + pulled, 0.01f);
    touchAt(1, "up", 100.0f, 180.0f);
    frames();
}

TEST_F(TouchGestureTest, OverscrollNoneDrawsNothing) {
    run("mode = 'none'\n" + std::string{marked});
    frames(3);
    drag(100.0f, 60.0f, 0.0f, 10.0f, 12, 0, false);
    EXPECT_LT(touch::overscroll(touch::owner()).y, -5.0f); // still kept: only not drawn
    const DrawMarker& marker = *m_h.instance<DrawMarker>("marker");
    EXPECT_FLOAT_EQ(marker.drawn().y, marker.laidOut().y);
    EXPECT_FLOAT_EQ(view("view").scroll().y, 0.0f);
    touchAt(1, "up", 100.0f, 180.0f);
    frames();
}

// The Fluent skin bounces.
TEST_F(TouchGestureTest, FluentBounces) {
    run("theme { design = 'fluent' }");
    ASSERT_TRUE(applyPendingTheme());
    run("mode = nil\n" + std::string{marked});
    frames(3);
    drag(100.0f, 60.0f, 0.0f, 10.0f, 12, 0, false);
    const float pulled = -touch::overscroll(touch::owner()).y;
    const DrawMarker& marker = *m_h.instance<DrawMarker>("marker");
    const float drawn = marker.drawn().y, laidOut = marker.laidOut().y;
    touchAt(1, "up", 100.0f, 180.0f);
    frames();
    setTheme(Theme{});
    applyPendingTheme();
    ASSERT_GT(pulled, 5.0f);
    EXPECT_NEAR(drawn, laidOut + pulled, 0.01f);
}

// The stretch keeps the pulled edge and stretches the rest away from it: a marker further from the top moves further.
TEST_F(TouchGestureTest, OverscrollStretchesFromThePulledEdge) {
    run(R"(
        root = ScrollView { id = "view", height = 200, spacing = 0, Column { spacing = 0,
            Spacer { height = 20 }, DrawMarker { id = "near" }, Spacer { height = 100 }, DrawMarker { id = "far" },
            Spacer { height = 1000 } } })");
    frames(3);
    drag(100.0f, 60.0f, 0.0f, 10.0f, 12, 0, false);
    const float pulled = -touch::overscroll(touch::owner()).y;
    ASSERT_GT(pulled, 5.0f);
    const DrawMarker& nearMarker = *m_h.instance<DrawMarker>("near");
    const DrawMarker& farMarker = *m_h.instance<DrawMarker>("far");
    const float nearMove = nearMarker.drawn().y - nearMarker.laidOut().y;
    const float farMove = farMarker.drawn().y - farMarker.laidOut().y;
    EXPECT_GT(nearMove, 0.0f);
    EXPECT_GT(farMove, nearMove);
    // Scaled about the view's top by 1 + pulled / height: 110 px further down moves 110 * pulled / 200 more.
    EXPECT_NEAR(farMove - nearMove, (farMarker.laidOut().y - nearMarker.laidOut().y) * pulled / 200.0f, 0.05f);
    touchAt(1, "up", 100.0f, 180.0f);
    frames();
}

// At the end of the content the pull is the other way: positive, past the end.
TEST_F(TouchGestureTest, OverscrollAtTheEnd) {
    run("mode = nil\n" + std::string{marked});
    frames(3);
    drag(100.0f, 190.0f, 0.0f, -40.0f, 30, 0, false); // 1160 px up: past the 810 px of range
    const ImGuiID id = touch::owner();
    EXPECT_NEAR(view("view").scroll().y, 810.0f, 1.0f);
    EXPECT_GT(touch::overscroll(id).y, 5.0f);
    touchAt(1, "up", 100.0f, 190.0f - 1200.0f);
    frames();
    settle(id);
    EXPECT_NEAR(view("view").scroll().y, 810.0f, 1.0f);
}

// A fling that reaches the end bounces: the view is pulled past it for a moment, at most half the limit, then comes
// back.
TEST_F(TouchGestureTest, FlingIntoTheEndBounces) {
    run("mode = nil\n" + std::string{marked});
    frames(3);
    drag(100.0f, 190.0f, 0.0f, -30.0f, 18); // 510 px of the 810, released at 1800 px/s: about 600 more
    const ImGuiID id = touch::owner();
    ASSERT_TRUE(touch::scrolling());
    float peak = 0.0f;
    for (int i = 0; i < 600 && (touch::scrolling() || touch::overscroll(id).y != 0.0f); ++i) {
        frames();
        peak = std::max(peak, touch::overscroll(id).y);
    }
    EXPECT_NEAR(view("view").scroll().y, 810.0f, 1.0f);
    EXPECT_GT(peak, 1.0f);
    EXPECT_LE(peak, touch::overscrollLimit(200.0f) * 0.5f + 0.01f);
    EXPECT_FLOAT_EQ(touch::overscroll(id).y, 0.0f);
}

// The mouse wheel and a mouse drag never overscroll.
TEST_F(TouchGestureTest, MouseDoesntOverscroll) {
    run("mode = nil\n" + std::string{marked});
    frames(3);
    run("native.injectMouse(100, 100, nil, 5)"); // the wheel, up at the top
    frames(3);
    const DrawMarker& marker = *m_h.instance<DrawMarker>("marker");
    EXPECT_FLOAT_EQ(marker.drawn().y, marker.laidOut().y);
    EXPECT_EQ(touch::owner(), 0u);
}

// ------------------------------------------------------------------ pinch-to-zoom

namespace {

/// A zoomable ScrollView 300 high: a 300 x 1000dp block scaled by the zoom, a button at its top.
constexpr std::string_view zoomable = R"(
    s = state { zoom = 1, changes = 0, clicks = 0 }
    sv = ScrollView { id = "view", height = 300, spacing = 0, zoomable = true, zoom = bind(s, "zoom"),
                      maxZoom = 3, onZoomChanged = function() s.changes = s.changes + 1 end,
        Column { spacing = 0,
            Button { "Tap", width = 200, height = 60, onClicked = function() s.clicks = s.clicks + 1 end },
            Spacer { width = function() return 300 * s.zoom end, height = function() return 1000 * s.zoom end } } }
    root = Probe { id = "probe", sv })";

} // namespace

// Two fingers spreading on a zoomable view zoom it about their center: the content point between them stays there.
// The button the first finger pressed doesn't click.
TEST_F(TouchGestureTest, PinchZoomsAScrollView) {
    run(std::string{zoomable});
    frames(3);
    touchAt(1, "down", 100.0f, 30.0f);
    frames(2);
    touchAt(2, "down", 200.0f, 30.0f);
    frames();
    // Apart, about their center (150, 30): the mean distance from it goes from 50 to 100.
    touchAt(1, "move", 50.0f, 30.0f);
    touchAt(2, "move", 250.0f, 30.0f);
    frames();
    check("math.abs(s.zoom - 2) < 1e-6 and s.changes == 1");
    frames(5);
    // The content point under the center stays under it: scrolled by its distance from the content's top, times
    // 2 - 1.
    const float top = m_h.instance<Probe>("probe")->min().y;
    EXPECT_NEAR(view("view").scroll().y, 30.0f - top, 1.0f);
    // Past maxZoom: clamped.
    touchAt(1, "move", 0.0f, 30.0f);
    touchAt(2, "move", 400.0f, 30.0f);
    frames();
    check("s.zoom == 3");
    touchAt(2, "up", 400.0f, 30.0f);
    touchAt(1, "up", 0.0f, 30.0f);
    frames(3);
    check("s.clicks == 0");
    EXPECT_FALSE(touch::scrolling());
    EXPECT_EQ(touch::owner(), 0u);
    EXPECT_TRUE(luaui::errors().empty());
}

// Two fingers moving together pan the zoomable view; a view that isn't zoomable ignores the second finger.
TEST_F(TouchGestureTest, TwoFingersPanAndOnlyZoomableViewsZoom) {
    run(std::string{zoomable});
    frames(3);
    touchAt(1, "down", 100.0f, 200.0f);
    frames(2);
    touchAt(2, "down", 200.0f, 200.0f);
    frames();
    touchAt(1, "move", 100.0f, 150.0f);
    touchAt(2, "move", 200.0f, 150.0f);
    frames(5);
    check("s.zoom == 1");
    EXPECT_NEAR(view("view").scroll().y, 50.0f, 1.0f);
    touchAt(2, "up", 200.0f, 150.0f);
    touchAt(1, "up", 100.0f, 150.0f);
    frames(2);

    run("sv.zoomable = false");
    frames();
    touchAt(1, "down", 100.0f, 200.0f);
    frames(2);
    touchAt(2, "down", 200.0f, 200.0f);
    frames();
    touchAt(2, "move", 300.0f, 200.0f);
    frames(2);
    check("s.zoom == 1 and s.changes == 0");
    touchAt(2, "up", 300.0f, 200.0f);
    touchAt(1, "up", 100.0f, 200.0f);
    frames(2);
}

// A trackpad's system pinch over a zoomable view zooms it about the mouse.
TEST_F(TouchGestureTest, SystemPinchZoomsAboutTheMouse) {
    run(std::string{zoomable});
    frames(3);
    run("native.injectMouse(100, 100)");
    frames(2);
    pointer::pinch(1.5f);
    frames(5);
    check("math.abs(s.zoom - 1.5) < 1e-6");
    const float top = m_h.instance<Probe>("probe")->min().y;
    EXPECT_NEAR(view("view").scroll().y, (100.0f - top) * 0.5f, 1.0f); // the point under the mouse stays
}

// A canvas with gesture handlers inside a zoomable view keeps its fingers: the view doesn't zoom.
TEST_F(TouchGestureTest, CanvasInAZoomableViewKeepsItsPinch) {
    run(R"(
        s = state { zoom = 1, gestures = 0 }
        root = ScrollView { id = "view", height = 300, zoomable = true, zoom = bind(s, "zoom"),
            Column { Canvas { height = 200, onGesture = function() s.gestures = s.gestures + 1 end },
                     Spacer { height = 1000 } } })");
    frames(3);
    touchAt(1, "down", 100.0f, 100.0f);
    frames(2);
    touchAt(2, "down", 200.0f, 100.0f);
    frames();
    touchAt(2, "move", 300.0f, 100.0f);
    frames(2);
    check("s.zoom == 1 and s.gestures > 0");
    touchAt(2, "up", 300.0f, 100.0f);
    touchAt(1, "up", 100.0f, 100.0f);
    frames(2);
}

// Only the fingers that landed on the view pinch it: a second finger below it, on the window, doesn't zoom it; a
// third one on the view then pinches with the first.
TEST_F(TouchGestureTest, PinchCountsOnlyFingersOnTheView) {
    run(std::string{zoomable});
    frames(3);
    const float bottom = m_h.instance<Probe>("probe")->max().y;
    touchAt(1, "down", 100.0f, 200.0f);
    frames(2);
    touchAt(2, "down", 200.0f, bottom + 100.0f);
    frames();
    touchAt(2, "move", 400.0f, bottom + 150.0f);
    frames(2);
    check("s.zoom == 1 and s.changes == 0");
    touchAt(3, "down", 200.0f, 200.0f);
    frames();
    touchAt(3, "move", 300.0f, 200.0f); // their spread from the center grows from 50 to 100
    frames();
    check("math.abs(s.zoom - 2) < 1e-6");
    touchAt(3, "up", 300.0f, 200.0f);
    touchAt(2, "up", 400.0f, bottom + 150.0f);
    touchAt(1, "up", 100.0f, 200.0f);
    frames(3);
    check("s.clicks == 0");
}

// A view hidden during a pinch, the fingers lifted and down again beside it before it shows: they aren't on it any
// more.
TEST_F(TouchGestureTest, AHiddenViewForgetsTheFingersLiftedMeanwhile) {
    run(std::string{zoomable} + " s.shown = true; sv.visible = function() return s.shown end");
    frames(3);
    const float below = m_h.instance<Probe>("probe")->max().y + 100.0f;
    touchAt(1, "down", 100.0f, 200.0f);
    frames(2);
    touchAt(2, "down", 200.0f, 200.0f);
    frames(2);
    run("s.shown = false");
    frames(2);
    touchAt(1, "up", 100.0f, 200.0f);
    touchAt(2, "up", 200.0f, 200.0f);
    frames(3);
    touchAt(1, "down", 100.0f, below);
    touchAt(2, "down", 200.0f, below);
    frames(2);
    run("s.shown = true");
    frames(2);
    touchAt(2, "move", 300.0f, below);
    frames(2);
    check("s.zoom == 1 and s.changes == 0");
    touchAt(2, "up", 300.0f, below);
    touchAt(1, "up", 100.0f, below);
    frames(2);
}

// A trackpad's pinch goes to the innermost element under the mouse that handles it: a Canvas with onGesture inside a
// zoomable view gets it and the view doesn't zoom; beside the canvas the view zooms.
TEST_F(TouchGestureTest, SystemPinchGoesToACanvasUnderTheMouse) {
    run(R"(
        s = state { zoom = 1, scale = 1 }
        root = ScrollView { id = "view", height = 400, spacing = 0, zoomable = true, zoom = bind(s, "zoom"),
            Column { spacing = 0, Probe { id = "probe", Canvas { height = 200,
                                      onGesture = function(_, g) s.scale = s.scale * g.scale end } },
                     Spacer { height = 1000 } } })");
    frames(3);
    const ImVec2 c = m_h.instance<Probe>("probe")->center();
    run(std::format("native.injectMouse({}, {})", c.x, c.y));
    frames(2);
    pointer::pinch(1.5f);
    frames(3);
    check("s.zoom == 1 and math.abs(s.scale - 1.5) < 1e-6");
    // Below the canvas: the view's.
    run(std::format("native.injectMouse({}, {})", c.x, m_h.instance<Probe>("probe")->max().y + 50.0f));
    frames(2);
    pointer::pinch(2.0f);
    frames(3);
    check("s.zoom == 2 and math.abs(s.scale - 1.5) < 1e-6");
}

// Of nested zoomable views, the inner one under the mouse takes a trackpad's pinch.
TEST_F(TouchGestureTest, SystemPinchGoesToTheInnerZoomableView) {
    run(R"(
        s = state { outer = 1, inner = 1 }
        root = ScrollView { id = "outer", height = 400, spacing = 0, zoomable = true, zoom = bind(s, "outer"),
            Column { spacing = 0,
                ScrollView { id = "inner", height = 200, spacing = 0, zoomable = true, zoom = bind(s, "inner"),
                             Column { Spacer { height = 600 } } },
                Spacer { height = 1000 } } })");
    frames(3);
    run("native.injectMouse(100, 100)");
    frames(2);
    pointer::pinch(1.5f);
    frames(3);
    check("s.inner == 1.5 and s.outer == 1");
}

// ------------------------------------------------------------------ Ctrl + wheel zoom

// Ctrl + the wheel over a zoomable view zooms it about the mouse: wheelZoomStep per notch up, its inverse per notch
// down, a fraction of a notch as that power; the content point under the mouse stays there; the view doesn't scroll
// with the wheel meanwhile.
TEST_F(TouchGestureTest, CtrlWheelZoomsAboutTheMouse) {
    run(std::string{zoomable});
    frames(3);
    const float top = m_h.instance<Probe>("probe")->min().y;
    ctrl(true);
    wheel(100.0f, 100.0f, 1.0f);
    EXPECT_TRUE(touch::wheelZoomClaimed()); // the app's Shortcut on "Ctrl+WheelUp" leaves it
    check("math.abs(s.zoom - 1.2) < 1e-5 and s.changes == 1");
    frames(5);
    EXPECT_NEAR(view("view").scroll().y, (100.0f - top) * 0.2f, 1.0f); // the point under the mouse stays
    frames();
    EXPECT_FALSE(touch::wheelZoomClaimed()); // only on the wheel's frame
    // A notch down undoes it (the scroll back to the top).
    wheel(100.0f, 100.0f, -1.0f);
    check("math.abs(s.zoom - 1) < 1e-5 and s.changes == 2");
    frames(5);
    EXPECT_NEAR(view("view").scroll().y, 0.0f, 1.0f);
    // Half a notch (a high-resolution wheel, a touchpad).
    wheel(100.0f, 100.0f, 0.5f);
    check(std::format("math.abs(s.zoom - {}) < 1e-5", std::sqrt(touch::wheelZoomStep)));
    frames(5);
    // Zoomed out from there about a point lower down: the content point under it stays.
    const float before = view("view").scroll().y;
    wheel(100.0f, 250.0f, -2.0f);
    check(std::format("math.abs(s.zoom - {}) < 1e-5", std::pow(touch::wheelZoomStep, -1.5f)));
    frames(5);
    const float k = 1.0f / (touch::wheelZoomStep * touch::wheelZoomStep);
    EXPECT_NEAR(view("view").scroll().y, std::max(0.0f, (before + 250.0f - top) * k - (250.0f - top)), 1.0f);
    ctrl(false);
    check("s.clicks == 0");
    EXPECT_TRUE(luaui::errors().empty());
}

// Ctrl + wheel keeps the zoom within minZoom..maxZoom.
TEST_F(TouchGestureTest, CtrlWheelZoomIsClamped) {
    run(std::string{zoomable});
    frames(3);
    ctrl(true);
    wheel(100.0f, 100.0f, 20.0f);
    check("s.zoom == 3"); // maxZoom
    wheel(100.0f, 100.0f, 1.0f);
    check("s.zoom == 3 and s.changes == 1"); // at the end: no change
    wheel(100.0f, 100.0f, -40.0f);
    check("s.zoom == 0.5"); // minZoom
    ctrl(false);
}

// While Ctrl is held the wheel scrolls neither the zoomable view nor the view around it; without Ctrl it scrolls as
// usual and doesn't zoom. Ctrl + Alt (AltGr) doesn't zoom.
TEST_F(TouchGestureTest, CtrlWheelDoesntScroll) {
    run(R"(
        s = state { zoom = 1 }
        root = ScrollView { id = "outer", height = 300, spacing = 0, Column { spacing = 0,
            ScrollView { id = "inner", height = 200, spacing = 0, zoomable = true, zoom = bind(s, "zoom"),
                         Column { spacing = 0, Spacer { height = function() return 600 * s.zoom end } } },
            Spacer { height = 1000 } } })");
    frames(3);
    ctrl(true);
    wheel(100.0f, 150.0f, -3.0f); // zooms out
    frames(3);
    EXPECT_NEAR(view("inner").scroll().y, 0.0f, 0.5f);
    EXPECT_NEAR(view("outer").scroll().y, 0.0f, 0.5f);
    check("s.zoom < 1");
    run("s.zoom = 1");
    frames(2);
    // Ctrl + Alt: no zoom (and no scroll).
    ctrl(true, true);
    wheel(100.0f, 150.0f, -1.0f);
    frames(3);
    check("s.zoom == 1");
    EXPECT_FALSE(touch::wheelZoomClaimed());
    EXPECT_NEAR(view("inner").scroll().y, 0.0f, 0.5f);
    // Without Ctrl: the wheel scrolls the inner view, the zoom stays.
    ctrl(false);
    wheel(100.0f, 150.0f, -1.0f);
    frames(3);
    EXPECT_GT(view("inner").scroll().y, 10.0f);
    check("s.zoom == 1");
}

// Of nested zoomable views, the inner one under the mouse takes Ctrl + wheel; beside it the outer one zooms.
TEST_F(TouchGestureTest, CtrlWheelGoesToTheInnerZoomableView) {
    run(R"(
        s = state { outer = 1, inner = 1 }
        turned = 0
        root = ScrollView { id = "outer", height = 400, spacing = 0, zoomable = true, zoom = bind(s, "outer"),
            Column { spacing = 0,
                ScrollView { id = "inner", height = 200, spacing = 0, zoomable = true, zoom = bind(s, "inner"),
                             Column { Spacer { height = 600 } } },
                Spacer { height = 1000 },
                Shortcut { "Ctrl+WheelUp", onActivated = function() turned = turned + 1 end } } })");
    frames(3);
    ctrl(true);
    wheel(100.0f, 100.0f, 1.0f);
    check("math.abs(s.inner - 1.2) < 1e-5 and s.outer == 1");
    wheel(100.0f, 300.0f, 1.0f); // below the inner view
    check("math.abs(s.inner - 1.2) < 1e-5 and math.abs(s.outer - 1.2) < 1e-5");
    frames(3);
    check("turned == 0"); // the views took both
    ctrl(false);
}

// Over a view that isn't zoomable, Ctrl + wheel is as before: no zoom, no scroll, and no view takes it (the app's
// Shortcut does).
TEST_F(TouchGestureTest, CtrlWheelOverAViewThatIsntZoomable) {
    run(std::string{zoomable});
    run("sv.zoomable = false");
    run(R"(turned = 0
        root = Column { spacing = 0, root,
                        Shortcut { "Ctrl+WheelDown", onActivated = function() turned = turned + 1 end } })");
    frames(3);
    ctrl(true);
    wheel(100.0f, 100.0f, -1.0f);
    EXPECT_FALSE(touch::wheelZoomClaimed());
    frames(3);
    check("turned == 1");
    check("s.zoom == 1 and s.changes == 0");
    EXPECT_NEAR(view("view").scroll().y, 0.0f, 0.5f);
    ctrl(false);
}

// ------------------------------------------------------------------ Canvas hover and pen axes

namespace {

constexpr std::string_view hoverCanvas = R"(
    log = {}
    local function note(kind)
        return function(_, e)
            _ENV[kind] = e
            log[#log + 1] = kind .. " " .. e.pointer
        end
    end
    root = Column { Spacer { height = 100 }, Probe { id = "probe", Canvas { height = 200,
        onPointerHovered = note("hovered"), onPointerLeft = note("left"), onPointerPressed = note("pressed"),
        onPointerReleased = note("released") } } })";

} // namespace

// The pen in range over the canvas: every hover sample is onPointerHovered (with its distance), a press ends the
// hover without a leave, and moving off the canvas or out of range is onPointerLeft.
TEST_F(TouchGestureTest, CanvasPenHover) {
    run(std::string{hoverCanvas});
    frames(2);
    const ImVec2 a = m_h.instance<Probe>("probe")->min();
    pen(a.x + 10.0f, a.y - 50.0f, "{ distance = 0.9 }"); // in range, above the spacer
    frames();
    check("#log == 0");
    pen(a.x + 10.0f, a.y + 10.0f, "{ distance = 0.5 }");
    pen(a.x + 20.0f, a.y + 10.0f, "{ distance = 0.4 }");
    frames();
    check("#log == 2 and log[1] == 'hovered pen' and log[2] == 'hovered pen'");
    check("hovered.x == 20 and hovered.y == 10 and math.abs(hovered.distance - 0.4) < 1e-6 and hovered.pressure == 0");
    pen(a.x + 20.0f, a.y + 10.0f, "{ down = true, distance = 0 }");
    frames();
    check("log[3] == 'pressed pen'");
    pen(a.x + 20.0f, a.y + 10.0f, "{ down = false }");
    frames();
    check("log[4] == 'released pen'");
    pen(a.x + 25.0f, a.y + 10.0f, "{ distance = 0.2 }");
    frames();
    check("log[5] == 'hovered pen'");
    pen(a.x + 25.0f, a.y - 50.0f);
    frames();
    check("log[6] == 'left pen' and #log == 6");
    pen(a.x + 25.0f, a.y + 10.0f);
    frames();
    check("log[7] == 'hovered pen'");
    pen(a.x + 25.0f, a.y + 10.0f, "{ proximity = false }");
    frames();
    check("log[8] == 'left pen' and #log == 8");
}

// The mouse over the canvas without a button: onPointerHovered as it moves, onPointerLeft as it goes; a press is a
// stroke, not a leave.
TEST_F(TouchGestureTest, CanvasMouseHover) {
    run(std::string{hoverCanvas});
    frames(2);
    const ImVec2 a = m_h.instance<Probe>("probe")->min();
    run(std::format("native.injectMouse({}, {})", a.x + 10.0f, a.y + 10.0f));
    frames(2);
    check("#log == 1 and log[1] == 'hovered mouse' and hovered.x == 10");
    frames(2);
    check("#log == 1"); // still: no more
    run(std::format("native.injectMouse({}, {})", a.x + 30.0f, a.y + 10.0f));
    frames();
    check("#log == 2 and hovered.x == 30");
    run(std::format("native.injectMouse({}, {}, true)", a.x + 30.0f, a.y + 10.0f));
    frames();
    check("log[3] == 'pressed mouse' and #log == 3");
    run(std::format("native.injectMouse({}, {}, false)", a.x + 30.0f, a.y + 10.0f));
    frames(2);
    check("log[4] == 'released mouse' and log[5] == 'hovered mouse'");
    run(std::format("native.injectMouse({}, {})", a.x + 30.0f, a.y - 50.0f));
    frames();
    check("log[6] == 'left mouse' and #log == 6");
}

// The pen's distance, slider and barrel (tangential) pressure, in pointer events, the painter and native.pen().
TEST_F(TouchGestureTest, PenAxes) {
    run(R"(
        seen = {}
        root = Probe { id = "probe", Canvas { height = 100,
            onPointerPressed = function(_, e) pressed = e end,
            onPaint = function(_, p) seen = { distance = p.distance, slider = p.slider, tp = p.tangentialPressure,
                                              rotation = p.rotation } end } })");
    frames(2);
    const ImVec2 c = m_h.instance<Probe>("probe")->center();
    pen(c.x, c.y, "{ distance = 0.375, slider = 0.25, tangentialPressure = 0.75, rotation = 45 }");
    frames();
    check("seen.distance == 0.375 and seen.slider == 0.25 and seen.tp == 0.75 and seen.rotation == 45");
    run("p = native.pen()");
    check("p.distance == 0.375 and p.slider == 0.25 and p.tangentialPressure == 0.75 and not p.down");
    pen(c.x, c.y, "{ down = true, distance = 0, slider = 0.5 }");
    frames();
    check("pressed.pointer == 'pen' and pressed.distance == 0 and pressed.slider == 0.5");
    check("pressed.tangentialPressure == 0.75 and pressed.rotation == 45");
    pen(c.x, c.y, "{ down = false, proximity = false }");
    frames();
}

// The pen's hover moves are samples now: one per update, in order, the contact's own update not one of them.
TEST_F(TouchGestureTest, PenHoverSamples) {
    run("root = Column {}");
    frames();
    pointer::penMotion(10.0f, 10.0f, 1);
    pointer::penAxis(pointer::PenAxis::Distance, 0.5f, 1);
    pointer::penMotion(12.0f, 10.0f, 2);
    pointer::penAxis(pointer::PenAxis::Slider, 0.25f, 3);
    pointer::penMotion(14.0f, 10.0f, 4); // the contact's own update
    pointer::penTouch(true, false, 4);
    frames();
    const std::span<const pointer::PenSample> samples = pointer::penSamples();
    ASSERT_EQ(samples.size(), 4u);
    EXPECT_EQ(samples[0].phase, pointer::PenPhase::Hover);
    EXPECT_FLOAT_EQ(samples[0].state.distance, 0.5f);
    EXPECT_EQ(samples[1].phase, pointer::PenPhase::Hover);
    EXPECT_FLOAT_EQ(samples[1].state.x, 12.0f);
    EXPECT_EQ(samples[2].phase, pointer::PenPhase::Hover);
    EXPECT_FLOAT_EQ(samples[2].state.slider, 0.25f);
    EXPECT_EQ(samples[3].phase, pointer::PenPhase::Down);
    EXPECT_FLOAT_EQ(samples[3].state.x, 14.0f);
    pointer::penTouch(false, false, 5);
    pointer::penProximity(false);
    frames();
}
