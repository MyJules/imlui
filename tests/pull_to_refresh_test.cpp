// Pull to refresh: a ScrollView (or ListView) with onRefresh, pulled down past its top by a finger (native.injectTouch
// through the headless frame harness, as touch_gestures_test.cpp drives it). A pull past the threshold refreshes once
// (writes `refreshing`, calls onRefresh), a short one doesn't; the indicator rests while refreshing and goes when the
// script sets `refreshing` back to false; the wheel and the mouse never refresh; of nested views the outermost one with
// a handler takes the pull; a view without one overscrolls as before; under both designs.
#include <gtest/gtest.h>

import std;

import imgui;
import imlui.lua.errors;
import imlui.skin;
import imlui.theme.dpi;
import imlui.theme.theme;
import imlui.ui.elements.scroll_view;
import imlui.ui.elements.list_view;
import imlui.input.pointer_input;
import imlui.runtime.touch_scroll;
import imlui.test.headless_frame;

using namespace imlui;

namespace {

class PullToRefreshTest : public ::testing::Test {
protected:
    void SetUp() override {
        pointer::reset();
        touch::reset();
        luaui::clearErrors();
    }
    void TearDown() override {
        pointer::reset();
        touch::reset();
        EXPECT_TRUE(luaui::errors().empty()) << luaui::errors().front();
        luaui::clearErrors();
        setTheme(Theme{});
        applyPendingTheme();
    }

    void run(const std::string& code) { ASSERT_EQ(m_h.run(code), "") << code; }
    void check(const std::string& condition) {
        EXPECT_EQ(m_h.run("assert(" + condition + ", 'failed: ' .. [[" + condition + "]])"), "");
    }
    void frames(int n = 1) { m_h.renderFrames("root", n); }
    void touchAt(int id, std::string_view phase, float x, float y) {
        run(std::format("native.injectTouch({}, '{}', {}, {})", id, phase, x, y));
    }
    /// Finger 1 down at (x, y), moved by (dx, dy) a frame for `steps` frames; lifted unless `lift` is false.
    void drag(float x, float y, float dx, float dy, int steps, bool lift = true) {
        touchAt(1, "down", x, y);
        frames(2);
        for (int i = 1; i <= steps; ++i) {
            touchAt(1, "move", x + dx * static_cast<float>(i), y + dy * static_cast<float>(i));
            frames();
        }
        if (!lift) return;
        touchAt(1, "up", x + dx * static_cast<float>(steps), y + dy * static_cast<float>(steps));
        frames();
    }
    [[nodiscard]] ScrollView& view(const char* id) {
        ScrollView* v = m_h.instance<ScrollView>(id);
        EXPECT_NE(v, nullptr) << id;
        return *v;
    }
    /// Frames until the indicator of `id` stops moving (at most `limit`).
    void settle(const char* id, int limit = 240) {
        float last = -1.0f;
        for (int n = 0; n < limit; ++n) {
            frames();
            const float now = view(id).refreshPull();
            if (now == last) return;
            last = now;
        }
    }

    test::HeadlessFrame m_h{test::HeadlessFrame::Options{.builtins = true}};
};

/// A ScrollView 300 high over 1000dp with a refresh handler that counts, `refreshing` bound to s.busy.
constexpr std::string_view page = R"(
    s = state { busy = false }
    refreshes = 0
    root = ScrollView { id = "view", height = 300, spacing = 0, refreshing = bind(s, "busy"),
                        onRefresh = function() refreshes = refreshes + 1 end,
                        Column { spacing = 0, Spacer { height = 1000 } } })";

} // namespace

// Pulled 190 px (95 px of indicator travel, past the 80dp threshold) and let go: refreshing is written and onRefresh
// runs once; the indicator rests at the threshold while it refreshes. Pulled again meanwhile, nothing more happens.
TEST_F(PullToRefreshTest, PullPastTheThresholdRefreshesOnce) {
    run(std::string{page});
    frames(3);
    drag(100.0f, 20.0f, 0.0f, 10.0f, 20, false);
    EXPECT_NEAR(view("view").refreshPull(), 95.0f, 1.0f); // half the finger's travel past the slop
    EXPECT_FLOAT_EQ(view("view").scroll().y, 0.0f);       // the content doesn't move
    EXPECT_EQ(touch::overscroll(touch::owner()).y, 0.0f); // nor stretch
    check("refreshes == 0 and s.busy == false");
    touchAt(1, "up", 100.0f, 220.0f);
    frames();
    check("refreshes == 1 and s.busy == true");
    EXPECT_TRUE(view("view").refreshing());
    settle("view");
    EXPECT_NEAR(view("view").refreshPull(), 80.0f, 0.5f);
    // A second pull while it refreshes: the view isn't pullable now (it overscrolls instead).
    drag(100.0f, 20.0f, 0.0f, 10.0f, 25);
    frames(30);
    check("refreshes == 1 and s.busy == true");
    EXPECT_NEAR(view("view").refreshPull(), 80.0f, 0.5f);
}

// A pull short of the threshold goes back up without refreshing.
TEST_F(PullToRefreshTest, ShortPullDoesNotRefresh) {
    run(std::string{page});
    frames(3);
    drag(100.0f, 20.0f, 0.0f, 10.0f, 12, false);
    EXPECT_NEAR(view("view").refreshPull(), 55.0f, 1.0f);
    touchAt(1, "up", 100.0f, 140.0f);
    frames();
    check("refreshes == 0 and s.busy == false");
    settle("view");
    EXPECT_EQ(view("view").refreshPull(), 0.0f);
}

// Pulled past the threshold and dragged back up short of it before letting go: no refresh (the pull gives first).
TEST_F(PullToRefreshTest, DraggedBackBeforeLettingGoDoesNotRefresh) {
    run(std::string{page});
    frames(3);
    drag(100.0f, 20.0f, 0.0f, 10.0f, 20, false);
    for (int i = 1; i <= 10; ++i) {
        touchAt(1, "move", 100.0f, 220.0f - 10.0f * static_cast<float>(i));
        frames();
    }
    EXPECT_NEAR(view("view").refreshPull(), 45.0f, 1.0f);
    EXPECT_FLOAT_EQ(view("view").scroll().y, 0.0f);
    touchAt(1, "up", 100.0f, 120.0f);
    frames();
    check("refreshes == 0");
}

// The script ends the refresh: the indicator goes back up. Setting `refreshing` from the script brings it down without
// a pull, and without calling onRefresh.
TEST_F(PullToRefreshTest, RefreshingFollowsTheScript) {
    run(std::string{page});
    frames(3);
    drag(100.0f, 20.0f, 0.0f, 10.0f, 20);
    check("refreshes == 1 and s.busy == true");
    settle("view");
    run("s.busy = false");
    settle("view");
    EXPECT_EQ(view("view").refreshPull(), 0.0f);
    EXPECT_FALSE(view("view").refreshing());
    run("s.busy = true");
    frames();
    EXPECT_GT(view("view").refreshPull(), 0.0f);
    EXPECT_LT(view("view").refreshPull(), 80.0f); // on its way down
    settle("view");
    EXPECT_NEAR(view("view").refreshPull(), 80.0f, 0.5f);
    check("refreshes == 1");
}

// The mouse wheel at the top and a mouse drag down never pull.
TEST_F(PullToRefreshTest, WheelAndMouseDoNotRefresh) {
    run(std::string{page});
    frames(3);
    for (int i = 0; i < 5; ++i) {
        run("native.injectMouse(100, 100, nil, 3)");
        frames();
    }
    run("native.injectMouse(100, 20)");
    frames();
    run("native.injectMouse(100, 20, true)");
    frames();
    for (int i = 1; i <= 25; ++i) {
        run(std::format("native.injectMouse(100, {})", 20 + 10 * i));
        frames();
    }
    run("native.injectMouse(100, 270, false)");
    frames(3);
    EXPECT_EQ(view("view").refreshPull(), 0.0f);
    check("refreshes == 0 and s.busy == false");
}

// Nested views with handlers: the outermost one takes the pull, once the inner one (scrolled down first) is at its top.
TEST_F(PullToRefreshTest, NestedViewsTheOutermostRefreshes) {
    run(R"(
        outerHits, innerHits = 0, 0
        root = ScrollView { id = "outer", height = 400, spacing = 0, onRefresh = function() outerHits = outerHits + 1 end,
            Column { spacing = 0,
                Spacer { height = 50 },
                ScrollView { id = "inner", height = 200, spacing = 0, contentY = 60,
                             onRefresh = function() innerHits = innerHits + 1 end,
                             Column { spacing = 0, Spacer { height = 600 } } },
                Spacer { height = 800 } } })");
    frames(6);
    EXPECT_NEAR(view("inner").scroll().y, 60.0f, 1.0f);
    // On the inner view (y 50..250): the first 60 px scroll it to its top, the rest pulls the outer one.
    drag(100.0f, 60.0f, 0.0f, 10.0f, 30, false);
    EXPECT_FLOAT_EQ(view("inner").scroll().y, 0.0f);
    EXPECT_EQ(view("inner").refreshPull(), 0.0f);
    EXPECT_GT(view("outer").refreshPull(), 80.0f);
    touchAt(1, "up", 100.0f, 360.0f);
    frames();
    check("outerHits == 1 and innerHits == 0");
}

// A view whose content fits (it doesn't scroll) still pulls; a view without a handler overscrolls as before.
TEST_F(PullToRefreshTest, ShortContentPullsAndNoHandlerOverscrolls) {
    run(R"(
        hits = 0
        root = Column { spacing = 0,
            ScrollView { id = "short", height = 200, spacing = 0, onRefresh = function() hits = hits + 1 end,
                         Spacer { height = 50 } },
            ScrollView { id = "plain", height = 200, spacing = 0, Column { spacing = 0, Spacer { height = 1000 } } } })");
    frames(3);
    drag(100.0f, 20.0f, 0.0f, 10.0f, 20);
    check("hits == 1");
    drag(100.0f, 230.0f, 0.0f, 10.0f, 6, false);
    EXPECT_EQ(view("plain").refreshPull(), 0.0f);
    EXPECT_LT(touch::overscroll(touch::owner()).y, 0.0f);
    touchAt(1, "up", 100.0f, 290.0f);
    frames();
    check("hits == 1");
}

// A ListView takes the same props (it extends ScrollView).
TEST_F(PullToRefreshTest, ListViewRefreshes) {
    run(R"(
        hits = 0
        items = {}
        for i = 1, 50 do items[i] = "row " .. i end
        root = ListView { id = "list", height = 300, spacing = 0, model = items,
                          onRefresh = function() hits = hits + 1 end,
                          delegate = function(item) return Text { item } end })");
    frames(3);
    drag(100.0f, 20.0f, 0.0f, 10.0f, 20);
    check("hits == 1 and root.refreshing == true");
}

// Under Fluent the indicator is the skin's (a 36dp disc with v9's tiny Spinner); the behaviour is the same.
TEST_F(PullToRefreshTest, FluentRefreshes) {
    run(R"(theme { design = "fluent" })");
    ASSERT_TRUE(applyPendingTheme());
    ASSERT_EQ(skin().name(), "fluent");
    EXPECT_FLOAT_EQ(skin().refreshIndicatorSize(), dp(36.0f));
    run(std::string{page});
    frames(3);
    drag(100.0f, 20.0f, 0.0f, 10.0f, 20);
    check("refreshes == 1 and s.busy == true");
    settle("view");
    EXPECT_NEAR(view("view").refreshPull(), 80.0f, 0.5f);
    run("s.busy = false");
    settle("view");
    EXPECT_EQ(view("view").refreshPull(), 0.0f);
}

// Material's indicator: a 40dp disc.
TEST_F(PullToRefreshTest, MaterialIndicatorSize) {
    ASSERT_EQ(skin().name(), "material");
    EXPECT_FLOAT_EQ(skin().refreshIndicatorSize(), dp(40.0f));
}

// A view that is pullable only (its content fits) doesn't stretch past its bottom when dragged up, nor bounce from a
// fling up: it has nothing to scroll (as on Android). A pullable view that scrolls still stretches at its bottom.
TEST_F(PullToRefreshTest, ContentThatFitsDoesNotStretchUp) {
    run(R"(
        root = Column { spacing = 0,
            ScrollView { id = "short", height = 200, spacing = 0, onRefresh = function() end,
                         Spacer { height = 50 } },
            ScrollView { id = "long", height = 200, spacing = 0, onRefresh = function() end,
                         Column { spacing = 0, Spacer { height = 1000 } } } })");
    frames(3);
    drag(100.0f, 150.0f, 0.0f, -10.0f, 10, false); // dragged up, held
    EXPECT_NE(touch::owner(), 0u); // the view took the drag
    EXPECT_EQ(touch::overscroll(touch::owner()).y, 0.0f);
    EXPECT_EQ(view("short").scroll().y, 0.0f);
    touchAt(1, "up", 100.0f, 50.0f);
    frames(30);
    // A fast flick up: no bounce either.
    drag(100.0f, 190.0f, 0.0f, -40.0f, 4);
    frames();
    EXPECT_EQ(touch::overscroll(touch::owner()).y, 0.0f);
    frames(60);

    // The long one, at its end, still stretches when dragged up further.
    view("long").setContentY(5000.0);
    frames(4);
    drag(100.0f, 390.0f, 0.0f, -10.0f, 10, false);
    EXPECT_GT(touch::overscroll(touch::owner()).y, 0.0f);
    touchAt(1, "up", 100.0f, 290.0f);
    frames();
}
