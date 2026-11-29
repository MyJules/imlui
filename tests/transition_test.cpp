// Tests for the common `transition` prop (imlui.ui.transition): the visual props, `width` / `height` and a typed
// element's float and double properties eased towards what they resolve to, frame by frame. Renders headless ImGui
// frames (tests/support/headless_frame.cppm) 1/64 s apart, so a tween's elapsed time adds up exactly.
#include <gtest/gtest.h>

import std;

import imgui;
import imlui.lua.errors;
import imlui.lua.node;
import imlui.theme.dpi;
import imlui.types.element;
import imlui.types.frame;
import imlui.types.type_builder;
import imlui.ui.elements.progress_bar;
import imlui.ui.frame_request;
import imlui.ui.props;
import imlui.ui.transition;
import imlui.widgets.animation;
import imlui.test.headless_frame;

using namespace imlui;

namespace {

constexpr float dt = 1.0f / 64.0f;

/// A visual element that records, each frame it renders, what the common readers give it: its visual props and its
/// `width` (read twice, as a layout's passes would). It has a declared `value` (a double) that a test can make it set
/// and write back during a render, like a widget the user moved.
class Probe final : public Element {
public:
    static void declare(TypeBuilder<Probe>& type) {
        type.property("value", &Probe::value, &Probe::setValue).property("count", &Probe::count, &Probe::setCount);
    }
    void render(Frame& frame) override {
        const luaui::Node& node = frame.node();
        look = visualProps(node);
        width = sizeProp(node, "width");
        widthAgain = sizeProp(node, "width");
        if (m_write) {
            m_value = *m_write;
            m_write.reset();
            notify("value");
        }
        rendered = m_value;
        ImGui::Dummy({width > 0.0f ? width : 10.0f, 10.0f});
    }
    [[nodiscard]] double value() const { return m_value; }
    void setValue(double value) { m_value = value; }
    [[nodiscard]] int count() const { return m_count; }
    void setCount(int count) { m_count = count; }
    /// Sets `value` to `v` in the next render and writes it back (notify).
    void writeOnRender(double v) { m_write = v; }

    VisualProps look;
    float width = 0.0f;
    float widthAgain = 0.0f;
    double rendered = 0.0; ///< `value` as the last render saw it

private:
    double m_value = 0.0;
    int m_count = 0;
    std::optional<double> m_write;
};

class TransitionTest : public ::testing::Test {
protected:
    void SetUp() override {
        m_h.registerType<Probe>("Probe");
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
    Probe& probe(std::string_view name = "p") {
        Probe* p = m_h.instance<Probe>(name);
        EXPECT_NE(p, nullptr) << name;
        static Probe none;
        return p ? *p : none;
    }

    test::HeadlessFrame m_h{test::HeadlessFrame::Options{.deltaTime = dt, .builtins = true}};
    bool m_expectErrors = false;
};

} // namespace

// A tween takes its duration, along its curve: linear opacity reaches half at half the time, an outCubic offset is
// ahead of linear; then both rest on the target and ask for no frame.
TEST_F(TransitionTest, VisualPropsEaseOverTheirDuration) {
    run(R"(
        s = state { on = false }
        root = Column { Probe { id = "p",
            opacity = function() return s.on and 1 or 0 end,
            offsetY = function() return s.on and 40 or 0 end,
            transition = { opacity = { duration = 500, easing = "linear" },
                           offsetY = { duration = 250, easing = "outCubic" } } } })");
    frames(2);
    EXPECT_EQ(probe().look.opacity, 0.0f); // the first frame starts at the target
    run("s.on = true");
    std::vector<VisualProps> looks;
    std::vector<bool> asked;
    for (int i = 0; i < 34; ++i) {
        asked.push_back(frame());
        looks.push_back(probe().look);
    }
    EXPECT_FLOAT_EQ(looks[0].opacity, 1.0f / 32.0f);
    EXPECT_FLOAT_EQ(looks[15].opacity, 0.5f); // 0.25 s of 0.5 s
    EXPECT_FLOAT_EQ(looks[7].offsetY, 40.0f * md::ease(md::Easing::OutCubic, 0.5f)); // 0.125 s of 0.25 s: eased
    EXPECT_GT(looks[7].offsetY, 20.0f);
    EXPECT_EQ(looks[15].offsetY, 40.0f);
    EXPECT_LT(looks[30].opacity, 1.0f);
    EXPECT_TRUE(asked[30]);
    EXPECT_EQ(looks[31].opacity, 1.0f); // 0.5 s
    EXPECT_FALSE(asked[32]);            // settled: nothing moves, no frame asked for
    EXPECT_FALSE(asked[33]);
}

// A number is a duration in ms with the standard easing; `default` covers every animatable prop the table doesn't
// name, and `false` excludes one.
TEST_F(TransitionTest, NumbersDefaultsAndFalse) {
    run(R"(
        s = state { on = false }
        root = Column { Probe { id = "p",
            opacity = function() return s.on and 0 or 1 end,
            scale = function() return s.on and 2 or 1 end,
            offsetX = function() return s.on and 10 or 0 end,
            transition = { default = 500, opacity = 250, offsetX = false } } })");
    frames(2);
    run("s.on = true");
    frames(8);
    const VisualProps look = probe().look;
    EXPECT_FLOAT_EQ(look.opacity, 1.0f - md::ease(md::Easing::Standard, 0.5f));
    EXPECT_FLOAT_EQ(look.scaleX, 1.0f + md::ease(md::Easing::Standard, 0.25f));
    EXPECT_EQ(look.offsetX, 10.0f); // not animated
}

// A spring keeps moving towards the target, overshoots when underdamped, and settles there.
TEST_F(TransitionTest, SpringTransition) {
    run(R"(
        s = state { on = false }
        root = Column { Probe { id = "p",
            offsetY = function() return s.on and 100 or 0 end,
            transition = { offsetY = { stiffness = 300, damping = 0.3 } } } })");
    frames(2);
    run("s.on = true");
    float peak = 0.0f;
    int n = 0;
    for (bool moving = true; moving && n < 600; ++n) {
        moving = frame();
        peak = std::max(peak, probe().look.offsetY);
    }
    EXPECT_LT(n, 400);
    EXPECT_GT(peak, 110.0f); // overshoots
    EXPECT_EQ(probe().look.offsetY, 100.0f);
    // `spring = true`: the default spring, critically damped: no overshoot.
    run(R"(root = Column { Probe { id = "q", offsetY = function() return s.on and 0 or 100 end,
                                   transition = { offsetY = { spring = true } } } })");
    frames(2);
    run("s.on = false");
    frame();
    const float first = probe("q").look.offsetY;
    EXPECT_GT(first, 0.0f);
    EXPECT_LT(first, 100.0f);
    frames(200);
    EXPECT_EQ(probe("q").look.offsetY, 100.0f);
}

// `width` eases between two fixed sizes, the same value on every read of a frame.
TEST_F(TransitionTest, WidthEasesBetweenFixedSizes) {
    run(R"(
        s = state { w = 100 }
        root = Column { Probe { id = "p", width = function() return s.w end,
                                transition = { width = { duration = 250, easing = "linear" } } } })");
    frames(2);
    EXPECT_EQ(probe().width, dp(100.0f));
    run("s.w = 200");
    frames(8);
    EXPECT_FLOAT_EQ(probe().width, dp(150.0f)); // half way at half the time
    EXPECT_EQ(probe().widthAgain, probe().width);
    frames(8);
    EXPECT_EQ(probe().width, dp(200.0f));
}

// A change to or from fill (or auto) jumps: there is no size to ease from, and the fixed size after it starts fresh.
TEST_F(TransitionTest, FillAndAutoJump) {
    run(R"(
        s = state { w = 100 }
        root = Column { Probe { id = "p", width = function() return s.w end, transition = { width = 250 } } })");
    frames(2);
    run("s.w = -1");
    frame();
    EXPECT_EQ(probe().width, -1.0f);
    run("s.w = 300");
    frame();
    EXPECT_EQ(probe().width, dp(300.0f)); // not from 100
    run("s.w = 0");
    frame();
    EXPECT_EQ(probe().width, 0.0f);
    run("s.w = 120");
    frame();
    EXPECT_EQ(probe().width, dp(120.0f));
    run("s.w = 220"); // between two fixed sizes again: eased
    frame();
    EXPECT_GT(probe().width, dp(120.0f));
    EXPECT_LT(probe().width, dp(220.0f));
}

// A Row reads its children's widths on several passes a frame (fills, sizes, render): the animation still steps once
// a frame, so the width follows the tween's curve at the frame rate.
TEST_F(TransitionTest, OneStepPerFrameInARow) {
    run(R"(
        s = state { w = 100 }
        root = Row { spacing = 0,
            Probe { id = "p", width = function() return s.w end,
                    transition = { width = { duration = 500, easing = "linear" } } },
            Probe { id = "fill", fillWidth = true } })");
    frames(2);
    run("s.w = 164");
    for (int i = 1; i <= 8; ++i) {
        frame();
        EXPECT_FLOAT_EQ(probe().width, dp(100.0f + 64.0f * static_cast<float>(i) / 32.0f)) << i;
    }
}

// A typed element's double property eases too: what the instance holds moves, while the table keeps the target.
TEST_F(TransitionTest, TypedPropertyEases) {
    run(R"(
        s = state { v = 0 }
        root = Column { ProgressBar { id = "bar", value = function() return s.v end,
                                      transition = { value = { duration = 500, easing = "linear" } } } })");
    frames(2);
    EXPECT_EQ(m_h.instance<ProgressBar>("bar")->value(), 0.0);
    run("s.v = 1");
    frames(16);
    EXPECT_NEAR(m_h.instance<ProgressBar>("bar")->value(), 0.5, 1e-6);
    frames(16);
    EXPECT_EQ(m_h.instance<ProgressBar>("bar")->value(), 1.0);
}

// A static field (a plain value) eases when it is assigned, and keeps syncing while it moves although static
// properties are skipped otherwise. An integer property doesn't animate.
TEST_F(TransitionTest, StaticPropertyKeepsMovingUntilItSettles) {
    run(R"(root = Column { Probe { id = "p", value = 0, count = 0,
                                   transition = { value = { duration = 500, easing = "linear" }, count = 500 } } })");
    frames(2);
    run("p.value = 10; p.count = 10");
    std::vector<double> seen;
    std::vector<bool> asked;
    for (int i = 0; i < 34; ++i) {
        asked.push_back(frame());
        seen.push_back(probe().rendered);
    }
    EXPECT_NEAR(seen[0], 10.0 / 32.0, 1e-5);
    EXPECT_NEAR(seen[15], 5.0, 1e-5);
    EXPECT_NEAR(seen[30], 10.0 * 31.0 / 32.0, 1e-5);
    EXPECT_EQ(seen[31], 10.0);
    EXPECT_FALSE(asked[33]);
    EXPECT_EQ(probe().count(), 10);
    // Assigned again long after the animation was swept from the store: it moves from what the instance holds.
    frames(md::animateKeepFrames + 70);
    run("p.value = 0");
    frame();
    EXPECT_NEAR(probe().rendered, 10.0 - 10.0 / 32.0, 1e-5);
}

// A two-way bind() that the widget writes is not eased: the widget's value stays, the source gets it, and nothing
// moves after.
TEST_F(TransitionTest, WriteBackIsNotEased) {
    run(R"(
        s = state { v = 0 }
        root = Column { Probe { id = "p", value = bind(s, "v"), transition = { value = 500 } } })");
    frames(2);
    probe().writeOnRender(0.9);
    frame();
    ASSERT_EQ(m_h.run("assert(s.v == 0.9, tostring(s.v))"), "");
    for (int i = 0; i < 3; ++i) {
        EXPECT_FALSE(frame()) << i;
        EXPECT_EQ(probe().rendered, 0.9) << i;
    }
    // A script's write to the source is eased.
    run("s.v = 0.1");
    frame();
    EXPECT_GT(probe().rendered, 0.1);
    EXPECT_LT(probe().rendered, 0.9);
}

// Nothing animates on appear: an element's first frame shows its target, and asks for no frame.
TEST_F(TransitionTest, FirstFrameShowsTheTarget) {
    run(R"(root = Column { Probe { id = "p", opacity = 0.25, width = 80, value = 3,
                                   transition = { default = 500 } } })");
    EXPECT_FALSE(frame());
    EXPECT_EQ(probe().look.opacity, 0.25f);
    EXPECT_EQ(probe().width, dp(80.0f));
    EXPECT_EQ(probe().rendered, 3.0);
}

// A bad easing name, or a bad entry, is reported once, however many frames read it; the other entries work.
TEST_F(TransitionTest, BadEntriesAreReportedOnce) {
    m_expectErrors = true;
    run(R"(
        s = state { on = false }
        root = Column { Probe { id = "p", opacity = function() return s.on and 0 or 1 end,
                                offsetX = function() return s.on and 10 or 0 end,
                                transition = { opacity = { duration = 200, easing = "bouncy" }, offsetX = "slow",
                                               offsetY = 100 } } })");
    frames(10);
    run("s.on = true");
    frames(3);
    std::vector<std::string> errors = luaui::errors();
    ASSERT_EQ(errors.size(), 2u);
    std::ranges::sort(errors); // in the table's order
    EXPECT_NE(errors[0].find("Probe.transition.offsetX: "), std::string::npos) << errors[0];
    EXPECT_NE(errors[1].find("Probe.transition.opacity.easing: "), std::string::npos) << errors[1];
    EXPECT_NE(errors[1].find("'outCubic'"), std::string::npos) << errors[1];
    EXPECT_NE(errors[1].find("\"bouncy\""), std::string::npos) << errors[1];
    EXPECT_EQ(probe().look.opacity, 0.0f); // a bad entry doesn't animate
    EXPECT_EQ(probe().look.offsetX, 10.0f);
}

// Without `transition` the props are what they resolve to, at once, and nothing asks for a frame.
TEST_F(TransitionTest, AbsentChangesNothing) {
    run(R"(
        s = state { on = false }
        root = Column { Probe { id = "p", opacity = function() return s.on and 0.5 or 1 end,
                                width = function() return s.on and 200 or 100 end,
                                value = function() return s.on and 7 or 0 end } })");
    frames(2);
    run("s.on = true");
    EXPECT_FALSE(frame());
    EXPECT_EQ(probe().look.opacity, 0.5f);
    EXPECT_EQ(probe().width, dp(200.0f));
    EXPECT_EQ(probe().rendered, 7.0);
}

// Two elements with the same transition keep their own values: the ids come from each element's identity.
TEST_F(TransitionTest, ElementsDontShareState) {
    run(R"(
        s = state { a = 0, b = 0 }
        root = Column {
            Probe { id = "a", opacity = function() return s.a end, transition = { opacity = 500 } },
            Probe { id = "b", opacity = function() return s.b end, transition = { opacity = 500 } } })");
    frames(2);
    run("s.a = 1");
    frames(8);
    EXPECT_GT(probe("a").look.opacity, 0.0f);
    EXPECT_EQ(probe("b").look.opacity, 0.0f);
    EXPECT_NE(transition::propId(1, "opacity"), transition::propId(2, "opacity"));
    EXPECT_NE(transition::propId(1, "opacity"), transition::propId(1, "offsetX"));
}

// A `transition` binding is read each frame: a new spec applies from the next frame that reads it.
TEST_F(TransitionTest, TransitionBindingChangesTheSpec) {
    run(R"(
        s = state { on = false, slow = true }
        root = Column { Probe { id = "p", opacity = function() return s.on and 1 or 0 end,
                                transition = function() return { opacity = s.slow and 1000 or 0 } end } })");
    frames(2);
    run("s.on = true");
    frame();
    EXPECT_LT(probe().look.opacity, 0.5f);
    run("s.slow = false; s.on = false");
    frame();
    EXPECT_EQ(probe().look.opacity, 0.0f); // duration 0: jumps
}
