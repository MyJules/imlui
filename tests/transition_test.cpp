// Tests for the common `transition` prop (imlui.types.transition): the visual props, `width` / `height` and a typed
// element's float and double properties eased towards what they resolve to, frame by frame. Renders headless ImGui
// frames (tests/support/headless_frame.cppm) 1/64 s apart, so a tween's elapsed time adds up exactly.
#include <gtest/gtest.h>

import std;

import imgui;
import imlui.color;
import imlui.lua.errors;
import imlui.lua.node;
import imlui.theme.dpi;
import imlui.types.element;
import imlui.types.frame;
import imlui.types.type_builder;
import imlui.ui.elements.card;
import imlui.ui.elements.progress_bar;
import imlui.ui.elements.slider;
import imlui.ui.elements.text;
import imlui.runtime.frame_request;
import imlui.types.props;
import imlui.types.transition;
import imlui.runtime.animation;
import imlui.test.headless_frame;
import imlui.theme.theme;

using namespace imlui;

namespace {

constexpr float dt = 1.0f / 64.0f;

/// A visual element that records, each frame it renders, what the common readers give it: its visual props, its
/// `width` (read twice, as a layout's passes would) and `height`, and where it was placed. It has a declared `value`
/// (a double) that a test can make it set and write back during a render, like a widget the user moved, and counts
/// the reads of it (the sync reads it to compare, so a sync that skips it doesn't).
class Probe final : public Element {
public:
    static void declare(TypeBuilder<Probe>& type) {
        type.property("value", &Probe::value, &Probe::setValue)
            .property("count", &Probe::count, &Probe::setCount)
            .property("step", &Probe::step, &Probe::setStep)
            .animatable(false)
            .method("poke", &Probe::poke)
            .signal("onMoved");
    }
    void render(Frame& frame) override {
        const luaui::Node& node = frame.node();
        look = visualProps(node);
        width = sizeProp(node, "width");
        widthAgain = sizeProp(node, "width");
        height = sizeProp(node, "height");
        top = ImGui::GetCursorScreenPos().y;
        if (m_write) {
            m_value = *m_write;
            m_write.reset();
            notify("value");
            emit("onMoved");
        }
        rendered = m_value;
        ImGui::Dummy({width > 0.0f ? width : 10.0f, height > 0.0f ? height : 10.0f});
    }
    [[nodiscard]] double value() const {
        ++reads;
        return m_value;
    }
    void setValue(double value) { m_value = value; }
    [[nodiscard]] int count() const { return m_count; }
    void setCount(int count) { m_count = count; }
    [[nodiscard]] double step() const { return m_step; }
    void setStep(double step) { m_step = step; }
    void poke() { ++pokes; }
    /// Sets `value` to `v` in the next render and writes it back (notify), then emits onMoved.
    void writeOnRender(double v) { m_write = v; }

    VisualProps look;
    float width = 0.0f;
    float widthAgain = 0.0f;
    float height = 0.0f;
    float top = 0.0f;      ///< the y it was placed at
    double rendered = 0.0; ///< `value` as the last render saw it
    mutable int reads = 0; ///< value() calls
    int pokes = 0;

private:
    double m_value = 0.0;
    int m_count = 0;
    double m_step = 1.0;
    std::optional<double> m_write;
};

/// An element with a declared `width` (a double, as Window and ModalNavigationDrawer have) that also reads the common
/// `width` through sizeProp: the two readers of one name.
class WideProbe final : public Element {
public:
    static void declare(TypeBuilder<WideProbe>& type) {
        type.property("width", &WideProbe::width, &WideProbe::setWidth);
    }
    void render(Frame& frame) override {
        common = sizeProp(frame.node(), "width");
        ImGui::Dummy({10.0f, 10.0f});
    }
    [[nodiscard]] double width() const { return m_width; }
    void setWidth(double width) { m_width = width; }

    float common = 0.0f; ///< what sizeProp() read

private:
    double m_width = 0.0;
};

class TransitionTest : public ::testing::Test {
protected:
    void SetUp() override {
        m_h.registerType<Probe>("Probe");
        m_h.registerType<WideProbe>("WideProbe");
        luaui::clearErrors();
    }
    void TearDown() override {
        transition::setMinSweepForTesting(0);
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
    EXPECT_FLOAT_EQ(looks[15].opacity, 0.5f);                                                // 0.25 s of 0.5 s
    EXPECT_FLOAT_EQ(looks[7].offsetY, 40.0f * motion::ease(motion::Easing::OutCubic, 0.5f)); // 0.125 s of 0.25 s: eased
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
    EXPECT_FLOAT_EQ(look.opacity, 1.0f - motion::ease(motion::Easing::Standard, 0.5f));
    EXPECT_FLOAT_EQ(look.scaleX, 1.0f + motion::ease(motion::Easing::Standard, 0.25f));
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
    run("s.w = 'fill'");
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
            Probe { id = "fill", width = "fill" } })");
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

// An overshoot doesn't carry a type's own number below 0 when it moves between values of 0 or more: a Grid's spacing
// eased from 100 down to 4 by `outBack` held 0 instead of reaching -5.6 (and reporting it), then came back to 4. A
// move to a negative target still overshoots it. Found by the randomized leak suite (churn seed 27).
TEST_F(TransitionTest, AnOvershootStaysAtZeroOrMore) {
    run(R"(
        s = state { v = 100 }
        root = Column { Probe { id = "p", value = function() return s.v end,
                                transition = { value = { duration = 300, easing = "outBack" } } } })");
    frames(2);
    run("s.v = 4");
    double lowest = 100.0;
    bool belowTarget = false;
    for (int i = 0; i < 40; ++i) {
        frame();
        lowest = std::min(lowest, probe().rendered);
        belowTarget = belowTarget || probe().rendered < 4.0;
    }
    EXPECT_EQ(lowest, 0.0); // it overshot, and held 0
    EXPECT_TRUE(belowTarget);
    EXPECT_EQ(probe().rendered, 4.0);
    // Down to a negative target, the overshoot goes past it.
    run("s.v = -4");
    lowest = 4.0;
    for (int i = 0; i < 40; ++i) {
        frame();
        lowest = std::min(lowest, probe().rendered);
    }
    EXPECT_LT(lowest, -4.0);
    EXPECT_EQ(probe().rendered, -4.0);
}

// A static field (a plain value) eases when it is assigned, and keeps syncing while it moves although static
// properties are skipped otherwise; once it settles, its sync goes back to the skip (Box::animating is empty: the
// instance's value isn't read any more). An integer property doesn't animate (the entry for it is reported).
TEST_F(TransitionTest, StaticPropertyKeepsMovingUntilItSettles) {
    m_expectErrors = true;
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
    const int reads = probe().reads;
    frames(5);
    EXPECT_EQ(probe().reads, reads); // the static skip again
    ASSERT_EQ(luaui::errors().size(), 1u);
    EXPECT_NE(luaui::errors()[0].find("Probe.transition.count: "), std::string::npos) << luaui::errors()[0];
    // Assigned again long after the animation was swept from the store: it moves from what the instance holds.
    frames(motion::animateKeepFrames + 70);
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

// A typed property eased to a large value settles there and stops asking for frames, and its sync goes back to the
// static skip: the instance's value isn't read any more (the sync of a moving property reads it each frame). Near a
// large target a spring's step was below a float's resolution, so it stood a hair off the target forever, synced and
// asking for frames.
TEST_F(TransitionTest, LargeTypedValuesSettle) {
    run(R"(root = Column { Probe { id = "p", value = 0, transition = { value = { spring = true } } } })");
    frames(2);
    for (const char* target : {"300", "1000", "1e5", "0.5"}) {
        run(std::string{"p.value = "} + target);
        const int n = framesUntilIdle();
        EXPECT_LT(n, 300) << target;
        EXPECT_EQ(probe().rendered, std::stod(target)) << target;
        const int reads = probe().reads;
        EXPECT_FALSE(frame()) << target;
        frames(3);
        EXPECT_EQ(probe().reads, reads) << target; // not synced: back to the static skip
    }
}

// A double beyond a float's range: the move goes as far as a float can, then the property holds the target itself.
TEST_F(TransitionTest, ValuesBeyondAFloatsRangeSettle) {
    const std::vector<std::pair<std::string, std::string>> specs{{"tweened", "0.25"}, {"sprung", "{ spring = true }"}};
    for (const auto& [id, spec] : specs) {
        run("root = Column { Probe { id = '" + id + "', value = 0, transition = { value = " + spec + " } } }");
        frames(2);
        for (const char* target : {"1e300", "-1e300", "5"}) {
            run(id + ".value = " + target);
            int n = 0;
            for (bool asked = true; asked && n < 300; ++n) {
                asked = frame();
                EXPECT_TRUE(std::isfinite(probe(id).rendered)) << spec << " " << target;
            }
            EXPECT_LT(n, 300) << spec << " " << target;
            EXPECT_EQ(probe(id).rendered, std::stod(target)) << spec;
        }
    }
}

// A widget that set its value itself (a plain field written back), and a handler of its that changes the target before
// a sync saw it (it rounds what the user picked): the move starts from what the widget holds, not from the value the
// sync last eased.
TEST_F(TransitionTest, RetargetAfterAWidgetsChangeStartsFromTheWidgetsValue) {
    run(R"(root = Column { Probe { id = "p", value = 0, onMoved = function(self) self.value = 1 end,
                                   transition = { value = { duration = 500, easing = "linear" } } } })");
    frames(2);
    probe().writeOnRender(0.9);
    frame();
    EXPECT_EQ(probe().rendered, 0.9);
    frame();
    EXPECT_GT(probe().rendered, 0.9); // (a step or two along the 500 ms from 0.9)
    EXPECT_LE(probe().rendered, 0.9 + 0.2 / 32.0 + 1e-6);
    frames(31);
    EXPECT_EQ(probe().rendered, 1.0);
}

// A `transition` binding that calls a method of another element (which syncs it, looking its transitions up) while
// the cache sweeps: the entry the outer lookup holds must survive (it was a use-after-free).
TEST_F(TransitionTest, ReentrantLookupDuringASweep) {
    transition::setMinSweepForTesting(2);
    run(R"(
        s = state { on = false }
        root = Column {
            Probe { id = "a", opacity = function() return s.on and 1 or 0 end,
                    transition = function() q:poke(); return { opacity = { duration = 500, easing = "linear" } } end },
            Probe { id = "q", value = function() return s.on and 1 or 0 end } })");
    frames(2);
    run("s.on = true");
    frames(16);
    EXPECT_GT(probe("q").pokes, 0);
    EXPECT_NEAR(probe("a").look.opacity, 0.5f, 1e-5f);
}

// A child whose height eases inside a Card: the Card's size follows it frame by frame and still fits it once it
// settles. (The layout cache stops asking for frames for a size that mismatches on many frames in a row; the frame the
// animation settled on was the last mismatch, so the Card stayed one step behind.)
TEST_F(TransitionTest, ContainerFitsAnEasedSizeOnceItSettles) {
    run(R"(
        s = state { h = 20 }
        root = Column { spacing = 0,
            Card { Probe { id = "p", height = function() return s.h end,
                           transition = { height = { duration = 300, easing = "linear" } } } },
            Probe { id = "after" } })");
    frames(5);
    const float gap = probe("after").top - probe("p").height;
    run("s.h = 120");
    framesUntilIdle();
    EXPECT_EQ(probe("p").height, dp(120.0f));
    const float settled = probe("after").top;
    frames(3); // nothing moved, but a stale layout would move now
    EXPECT_EQ(probe("after").top, settled);
    EXPECT_FLOAT_EQ(settled - probe("p").height, gap);
}

// An infinite size is capped (sizeProp) with a transition for it too: from the first frame, and eased to from another
// size (it was about 0, and stayed at the size before).
TEST_F(TransitionTest, AnInfiniteSizeEasesToTheCap) {
    run(R"(
        s = state { open = false }
        root = Column { Probe { id = "p", width = math.huge, transition = { width = 200, height = 200 },
                                height = function() return s.open and math.huge or 100 end } })");
    frames(2);
    EXPECT_FLOAT_EQ(probe().width, 1e7f);
    EXPECT_EQ(probe().height, dp(100.0f));
    run("s.open = true");
    frames(2);
    EXPECT_GT(probe().height, dp(100.0f));
    EXPECT_LT(probe().height, 1e7f);
    framesUntilIdle();
    EXPECT_FLOAT_EQ(probe().height, 1e7f);
    run("s.open = false");
    framesUntilIdle();
    EXPECT_EQ(probe().height, dp(100.0f));
}

// A declared `width` and the common `width` (sizeProp) are two readers of one name: they ease apart, each with an id of
// its own (they shared one, and reset each other's value every frame).
TEST_F(TransitionTest, DeclaredAndCommonPropsOfOneNameEaseApart) {
    run(R"(
        s = state { w = 100 }
        root = Column { WideProbe { id = "w", width = function() return s.w end,
                                    transition = { width = { duration = 250, easing = "linear" } } } })");
    frames(2);
    run("s.w = 200");
    frames(8);
    EXPECT_NEAR(m_h.instance<WideProbe>("w")->width(), 150.0, 1e-4);
    EXPECT_NEAR(m_h.instance<WideProbe>("w")->common, dp(150.0f), 0.01f);
    EXPECT_LT(framesUntilIdle(), 12);
    EXPECT_EQ(m_h.instance<WideProbe>("w")->width(), 200.0);
    EXPECT_NE(transition::propId(7, "width"), transition::typedPropId(7, "width"));
}

// A size that goes to fill drops its animation, so the next fixed size jumps; also when the transitions cache swept the
// element's table just before (it was looked up on the frame before only). (`q`'s transition: a table without one
// gets no entry in the cache, so it makes no lookup that sweeps.)
TEST_F(TransitionTest, FillDropsTheSizeAnimationAfterASweep) {
    run(R"(
        s = state { w = 100, x = 0 }
        root = Column {
            Probe { id = "q", value = function() return s.x end, transition = { value = 100 } },
            Probe { id = "p", width = function() return s.w end, transition = { width = 250 } } })");
    frames(3);
    transition::setMinSweepForTesting(1); // the next lookup sweeps
    run("s.w = 'fill'; s.x = 1");
    frame();
    EXPECT_EQ(probe().width, -1.0f);
    transition::setMinSweepForTesting(0);
    run("s.w = 300");
    frame();
    EXPECT_EQ(probe().width, dp(300.0f)); // not eased from 100
}

// `spring = false` is a tween whatever else the entry says; a spring's `duration` is reported (it has none); a huge
// duration is cut to 60 s.
TEST_F(TransitionTest, SpecParsing) {
    m_expectErrors = true;
    run(R"(
        s = state { on = false }
        root = Column { Probe { id = "p",
            opacity = function() return s.on and 1 or 0 end,
            offsetX = function() return s.on and 100 or 0 end,
            offsetY = function() return s.on and 100 or 0 end,
            scale = function() return s.on and 2 or 1 end,
            transition = { opacity = { spring = false, stiffness = 300, easing = "linear" },
                           offsetX = { spring = true, duration = 300 },
                           offsetY = { duration = 1e12, easing = "linear" },
                           scale = 1e15 } } })");
    frames(2);
    run("s.on = true");
    frames(8);
    const VisualProps look = probe().look;
    EXPECT_FLOAT_EQ(look.opacity, 8.0f / 64.0f / 0.2f); // a 200 ms linear tween
    EXPECT_GT(look.offsetX, 0.0f);                      // the spring
    EXPECT_NEAR(look.offsetY, 100.0f * 8.0f / 64.0f / 60.0f, 1e-3f);
    EXPECT_NEAR(look.scaleX, 1.0f + motion::ease(motion::Easing::Standard, 8.0f / 64.0f / 60.0f), 1e-5f);
    frames(5);
    const std::vector<std::string> errors = luaui::errors();
    ASSERT_EQ(errors.size(), 1u);
    EXPECT_NE(errors[0].find("Probe.transition.offsetX.duration: "), std::string::npos) << errors[0];
}

// A property declared animatable(false) (a step, an index, an interval) never eases: `default` skips it, and an
// explicit entry for it is reported once. Neither does an integer property, which an entry is reported for too.
TEST_F(TransitionTest, NonAnimatablePropertiesDontEase) {
    m_expectErrors = true;
    run(R"(
        root = Column {
            Probe { id = "p", step = 1, count = 0, value = 0, transition = { default = 500 } },
            Probe { id = "q", step = 1, transition = { step = 200, count = 300 } },
            Slider { id = "slider", min = 0, max = 10, value = 5, transition = { default = 500 } } })");
    frames(2);
    run("p.step = 5; p.value = 10; q.step = 7; slider.max = 100; slider.min = 2");
    frames(3);
    EXPECT_EQ(probe().step(), 5.0);
    EXPECT_GT(probe().rendered, 0.0); // `value` does ease
    EXPECT_LT(probe().rendered, 10.0);
    EXPECT_EQ(probe("q").step(), 7.0);
    ASSERT_NE(m_h.instance<Slider>("slider"), nullptr);
    EXPECT_EQ(m_h.instance<Slider>("slider")->max(), 100.0);
    EXPECT_EQ(m_h.instance<Slider>("slider")->min(), 2.0);
    frames(5);
    std::vector<std::string> errors = luaui::errors();
    ASSERT_EQ(errors.size(), 2u);
    std::ranges::sort(errors);
    EXPECT_NE(errors[0].find("Probe.transition.count: "), std::string::npos) << errors[0];
    EXPECT_NE(errors[1].find("Probe.transition.step: "), std::string::npos) << errors[1];
}

// A color property eases channel by channel: a role, a hex or a table, to another. `default` covers it too. The
// instance holds the eased color; the table keeps the target.
TEST_F(TransitionTest, ColorPropertyEases) {
    run(R"(
        s = state { on = false }
        root = Column {
            Text { id = "t", text = "x", color = function() return s.on and "#ff0000" or "#0000ff" end,
                   transition = { color = { duration = 500, easing = "linear" } } },
            Text { id = "u", text = "y", color = function() return s.on and { 1, 1, 1, 0 } or "#000000" end,
                   transition = { default = 500 } } })");
    frames(2);
    const auto color = [&](std::string_view name) { return m_h.instance<Text>(name)->color().value_or(Color{}); };
    EXPECT_EQ(color("t"), (Color{0.0f, 0.0f, 1.0f, 1.0f}));
    run("s.on = true");
    frames(16);
    EXPECT_NEAR(color("t").r, 0.5f, 1e-5f);
    EXPECT_NEAR(color("t").b, 0.5f, 1e-5f);
    EXPECT_EQ(color("t").a, 1.0f);
    const float standard = motion::ease(motion::Easing::Standard, 0.5f);
    EXPECT_NEAR(color("u").g, standard, 1e-5f);
    EXPECT_NEAR(color("u").a, 1.0f - standard, 1e-5f);
    EXPECT_LT(framesUntilIdle(), 20);
    EXPECT_EQ(color("t"), (Color{1.0f, 0.0f, 0.0f, 1.0f}));
    EXPECT_EQ(color("u"), (Color{1.0f, 1.0f, 1.0f, 0.0f}));
}

// A theme change doesn't animate: every color jumps to the new theme's, with a transition or not. A color change
// after it eases again.
TEST_F(TransitionTest, ThemeChangeMakesColorsJump) {
    run(R"(
        s = state { role = "primary" }
        root = Column { Text { id = "t", text = "x", color = function() return s.role end,
                               transition = { color = 500 } } })");
    frames(2);
    const Theme before = theme();
    Theme other = before;
    other.scheme.primary = Color{0.9f, 0.2f, 0.1f, 1.0f};
    setTheme(other);
    ASSERT_TRUE(applyPendingTheme());
    const bool asked = frame();
    EXPECT_EQ(m_h.instance<Text>("t")->color(), theme().scheme.primary);
    EXPECT_FALSE(asked);
    run(R"(s.role = "error")");
    frame();
    const Color mid = m_h.instance<Text>("t")->color().value_or(Color{});
    EXPECT_NE(mid, theme().scheme.error);
    EXPECT_NE(mid, theme().scheme.primary);
    setTheme(before);
    ASSERT_TRUE(applyPendingTheme());
    frame();
    EXPECT_EQ(m_h.instance<Text>("t")->color(), theme().scheme.error); // mid-move: jumps to the new theme's too
    EXPECT_FALSE(frame());
}

// A color the widget holds already is taken at once, and an unset one (nil: the theme's default) jumps: there is no
// color to ease from.
TEST_F(TransitionTest, UnsetColorJumps) {
    run(R"(
        s = state { c = nil }
        root = Column { Text { id = "t", text = "x", color = function() return s.c end,
                               transition = { color = 500 } } })");
    frames(2);
    EXPECT_FALSE(m_h.instance<Text>("t")->color().has_value());
    run(R"(s.c = "#808080")");
    EXPECT_FALSE(frame());
    EXPECT_EQ(m_h.instance<Text>("t")->color(), parseHex("#808080"));
    run("s.c = nil");
    EXPECT_FALSE(frame());
    EXPECT_FALSE(m_h.instance<Text>("t")->color().has_value());
}

// A `transition` added to an element whose sizes were read without one eases its next fixed size; going to fill then
// drops the animation (no other element eased a size, the early-outs of the reads must not miss it), so the next fixed
// size jumps. Elements without a `transition` leave no entry in the cache.
TEST_F(TransitionTest, ASizeTransitionAddedLaterEasesAndDrops) {
    run(R"(
        s = state { w = 100 }
        p = Probe { id = "p", width = function() return s.w end }
        root = Column { p, Probe { id = "q", width = 50 }, Probe { id = "r", width = "fill" } })");
    frames(2);
    EXPECT_EQ(probe().width, dp(100.0f));
    EXPECT_EQ(transition::cacheEntries(), 0u);
    run(R"(p.transition = { width = { duration = 250, easing = "linear" } })");
    frame(); // (the first frame a transition sees a prop shows its value)
    run("s.w = 200");
    frames(8);
    EXPECT_FLOAT_EQ(probe().width, dp(150.0f));
    EXPECT_EQ(transition::cacheEntries(), 1u);
    frames(8);
    EXPECT_EQ(probe().width, dp(200.0f));
    run("s.w = 'fill'");
    frame();
    EXPECT_EQ(probe().width, -1.0f);
    run("s.w = 300");
    frame();
    EXPECT_EQ(probe().width, dp(300.0f)); // not eased from 200
    run("s.w = 100");
    frame();
    EXPECT_GT(probe().width, dp(100.0f)); // eased again
    EXPECT_LT(probe().width, dp(300.0f));
}

// An optional number property eases between two values like any number: a Card's `rounding` (std::optional<float>)
// and `spacing` (std::optional<double>), by name or by `default`, with no "doesn't animate" report. To or from unset
// (the type's default) it jumps: there is no number to ease from, or to.
TEST_F(TransitionTest, OptionalNumberPropertyEasesBetweenValues) {
    run(R"(
        s = state { r = 4, gap = nil }
        root = Column {
            Card { id = "c", rounding = function() return s.r end, spacing = function() return s.gap end,
                   transition = { rounding = { duration = 500, easing = "linear" }, default = 500 },
                   Text { "a" }, Text { "b" } } })");
    frames(2);
    const auto card = [&] { return m_h.instance<Card>("c"); };
    ASSERT_NE(card(), nullptr);
    EXPECT_EQ(card()->rounding(), 4.0f);
    run("s.r = 20");
    frames(16);
    ASSERT_TRUE(card()->rounding().has_value());
    EXPECT_NEAR(*card()->rounding(), 12.0f, 1e-4f); // halfway, linear
    EXPECT_LT(framesUntilIdle(), 40);
    EXPECT_EQ(card()->rounding(), 20.0f);
    // Unset -> set: jumps.
    run("s.gap = 10");
    EXPECT_TRUE(frame()); // the Card fits its content's new height on the next frame
    EXPECT_EQ(card()->spacing(), 10.0);
    EXPECT_FALSE(frame());
    // Set -> set: eases (by `default`).
    run("s.gap = 30");
    EXPECT_TRUE(frame());
    ASSERT_TRUE(card()->spacing().has_value());
    EXPECT_GT(*card()->spacing(), 10.0);
    EXPECT_LT(*card()->spacing(), 30.0);
    EXPECT_LT(framesUntilIdle(), 40);
    EXPECT_EQ(card()->spacing(), 30.0);
    // Set -> unset: jumps, also mid-move.
    run("s.r = 0");
    frame();
    run("s.r = nil");
    EXPECT_FALSE(frame());
    EXPECT_FALSE(card()->rounding().has_value());
    // And back: jumps to the value, then eases from it.
    run("s.r = 8");
    EXPECT_FALSE(frame());
    EXPECT_EQ(card()->rounding(), 8.0f);
}
