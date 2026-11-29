// Tests for the animation core (imlui.widgets.animation): animate(), tween(), spring() and animateColor() called in
// ImGui frames of the headless harness's context, each test choosing its frame rate.
#include <gtest/gtest.h>

import std;

import imgui;
import imlui.ui.frame_request;
import imlui.widgets.animation;
import imlui.test.headless_frame;

using namespace imlui;

namespace {

class AnimationTest : public ::testing::Test {
protected:
    /// One ImGui frame `dt` seconds after the last: `body` runs inside it. Returns whether the frame asked for another
    /// (the requests start empty, so only the body's count).
    template <class F>
    bool frame(float dt, F&& body) {
        ImGui::GetIO().DeltaTime = dt;
        clearFrameRequests();
        ImGui::NewFrame();
        std::forward<F>(body)();
        ImGui::Render();
        return secondsUntilFrame() == 0.0;
    }

    /// Frames at `hz` for `seconds`, the first one moving `call`'s value from where it rests; returns the last value.
    template <class F>
    float runFor(float hz, float seconds, F&& call) {
        float v = 0.0f;
        const int frames = static_cast<int>(std::lround(seconds * hz));
        for (int i = 0; i < frames; ++i)
            frame(1.0f / hz, [&] { v = call(); });
        return v;
    }

    test::HeadlessFrame m_h; ///< the ImGui context, per test (the store starts empty in each)
};

} // namespace

// The first call starts at the target: nothing animates on appear, and nothing asks for a frame.
TEST_F(AnimationTest, FirstCallStartsAtTheTarget) {
    EXPECT_FALSE(frame(1.0f / 60.0f, [] {
        EXPECT_EQ(md::animate(1, 0.7f), 0.7f);
        EXPECT_EQ(md::tween(2, 40.0f, 0.3f, md::Easing::OutCubic), 40.0f);
        EXPECT_EQ(md::spring(3, -5.0f), -5.0f);
        const ImVec4 c = md::animateColor(4, {0.1f, 0.2f, 0.3f, 0.4f});
        EXPECT_EQ(c.x, 0.1f);
        EXPECT_EQ(c.w, 0.4f);
    }));
}

// Exponential smoothing closes the same share per second at any frame rate, and the 60 Hz speeds keep their feel:
// a 60 Hz frame closes speed/60 of the distance, as before.
TEST_F(AnimationTest, AnimateIsFrameRateIndependent) {
    std::vector<float> after;
    ImGuiID id = 10;
    for (float hz : {30.0f, 60.0f, 144.0f}) {
        frame(1.0f / hz, [&] { md::animate(id, 0.0f, 8.0f); });
        after.push_back(runFor(hz, 0.5f, [&] { return md::animate(id, 1.0f, 8.0f); }));
        ++id;
    }
    for (float v : after)
        EXPECT_NEAR(v, after[1], 1e-4f);
    EXPECT_NEAR(after[1], 1.0f - std::pow(1.0f - 8.0f / 60.0f, 30.0f), 1e-4f);
    // Every widget's speed: one 60 Hz frame closes speed/60.
    frame(1.0f / 60.0f, [] { md::animate(20, 0.0f, 14.0f); });
    frame(1.0f / 60.0f, [] { EXPECT_NEAR(md::animate(20, 1.0f, 14.0f), 14.0f / 60.0f, 1e-5f); });
}

// Steady frames slower than 30 Hz take their real time step: at 10 Hz the value is where 60 Hz has it after the same
// time, not three times behind (the 1/30 s cap is only for the first step after the value rested).
TEST_F(AnimationTest, SlowSteadyFramesAreNotSlowedDown) {
    frame(0.1f, [] { md::animate(1, 0.0f, 4.0f); });
    const float slow = runFor(10.0f, 0.5f, [] { return md::animate(1, 1.0f, 4.0f); });
    frame(1.0f / 60.0f, [] { md::animate(2, 0.0f, 4.0f); });
    const float fast = runFor(60.0f, 0.5f, [] { return md::animate(2, 1.0f, 4.0f); });
    // The first 10 Hz step is capped at 1/30 s (the value had rested): 0.4 s plus 1/30 instead of 0.5 s.
    const float rate = -60.0f * std::log1p(-4.0f / 60.0f);
    EXPECT_NEAR(slow, 1.0f - std::exp(-rate * (0.4f + 1.0f / 30.0f)), 1e-4f);
    EXPECT_GT(slow, fast - 0.1f);
}

// The first step after an idle wait is capped, so a transition starting then doesn't jump to its end.
TEST_F(AnimationTest, TheStepAfterRestIsCapped) {
    frame(1.0f / 60.0f, [] { md::animate(1, 0.0f, 14.0f); });
    float v = 0.0f;
    frame(5.0f, [&] { v = md::animate(1, 1.0f, 14.0f); }); // the app slept 5 s
    EXPECT_LT(v, 0.5f);
    float t = 0.0f;
    frame(1.0f / 60.0f, [] { md::tween(2, 0.0f, 1.0f, md::Easing::Linear); });
    frame(5.0f, [&] { t = md::tween(2, 1.0f, 1.0f, md::Easing::Linear); });
    EXPECT_NEAR(t, 1.0f / 30.0f, 1e-5f);
}

TEST_F(AnimationTest, EasingsRunFromZeroToOne) {
    for (const auto& [easing, name] : md::easingNames) {
        EXPECT_TRUE(md::easingByName(name) == easing) << name;
        EXPECT_EQ(md::ease(easing, 0.0f), 0.0f) << name;
        EXPECT_NEAR(md::ease(easing, 1.0f), 1.0f, 1e-6f) << name;
        EXPECT_NEAR(md::ease(easing, 0.999f), 1.0f, 0.01f) << name;
        EXPECT_EQ(md::ease(easing, std::numeric_limits<float>::quiet_NaN()), 0.0f) << name;
        EXPECT_EQ(md::ease(easing, 2.0f), 1.0f) << name;
    }
    EXPECT_FALSE(md::easingByName("OutCubic").has_value());
    EXPECT_FLOAT_EQ(md::ease(md::Easing::Linear, 0.25f), 0.25f);
    EXPECT_FLOAT_EQ(md::ease(md::Easing::OutCubic, 0.5f), 0.875f);
    EXPECT_FLOAT_EQ(md::ease(md::Easing::InOutQuad, 0.5f), 0.5f);
    EXPECT_GT(md::ease(md::Easing::OutBack, 0.7f), 1.0f);   // overshoots
    EXPECT_GT(md::ease(md::Easing::Standard, 0.5f), 0.75f); // fast start, long settle
}

// A tween reaches its target at its duration, along its curve, and stops asking for frames there. The frames are
// 1/64 s apart, so the elapsed time adds up exactly.
TEST_F(AnimationTest, TweenReachesItsTargetAtItsDuration) {
    constexpr float dt = 1.0f / 64.0f;
    frame(dt, [] { md::tween(1, 0.0f, 0.5f, md::Easing::OutCubic); });
    std::vector<float> values;
    std::vector<bool> requested;
    for (int i = 0; i < 32; ++i)
        requested.push_back(frame(dt, [&] { values.push_back(md::tween(1, 100.0f, 0.5f, md::Easing::OutCubic)); }));
    EXPECT_FLOAT_EQ(values[15], 100.0f * md::ease(md::Easing::OutCubic, 0.5f)); // 0.25 s: eased, not linear
    EXPECT_GT(values[15], 80.0f);
    EXPECT_LT(values[30], 100.0f);
    EXPECT_TRUE(requested[30]);
    EXPECT_EQ(values[31], 100.0f); // 0.5 s
    EXPECT_FALSE(requested[31]);
    // A new target restarts from where it is, for the whole duration.
    float mid = 0.0f, retargeted = 0.0f;
    for (int i = 0; i < 16; ++i)
        frame(dt, [&] { mid = md::tween(1, 0.0f, 0.5f, md::Easing::Linear); });
    EXPECT_FLOAT_EQ(mid, 50.0f); // halfway back
    frame(dt, [&] { retargeted = md::tween(1, 100.0f, 0.5f, md::Easing::Linear); });
    EXPECT_FLOAT_EQ(retargeted, 50.0f + 50.0f / 32.0f);
}

// A spring settles on its target, at rest, and then stops asking for frames; an underdamped one overshoots first.
TEST_F(AnimationTest, SpringSettlesAndStopsRequestingFrames) {
    for (float damping : {1.0f, 0.4f}) {
        const ImGuiID id = damping == 1.0f ? 1u : 2u;
        frame(1.0f / 60.0f, [&] { md::spring(id, 0.0f, 170.0f, damping); });
        float peak = 0.0f, v = 0.0f;
        int frames = 0;
        for (bool moving = true; moving && frames < 600; ++frames) {
            moving = frame(1.0f / 60.0f, [&] { v = md::spring(id, 1.0f, 170.0f, damping); });
            peak = std::max(peak, v);
        }
        EXPECT_LT(frames, 180) << damping; // within 3 s
        EXPECT_EQ(v, 1.0f) << damping;
        if (damping < 1.0f)
            EXPECT_GT(peak, 1.1f);
        else
            EXPECT_LE(peak, 1.0f + md::fractionEpsilon);
        EXPECT_FALSE(frame(1.0f / 60.0f, [&] { md::spring(id, 1.0f, 170.0f, damping); }));
    }
}

// A stiff spring stays bounded at a long time step (the substeps), and gets to the same place at any frame rate.
TEST_F(AnimationTest, SpringIsStableAtLargeSteps) {
    frame(1.0f / 60.0f, [] { md::spring(1, 0.0f, 5000.0f, 0.3f); });
    for (int i = 0; i < 20; ++i)
        frame(0.25f, [] {
            const float v = md::spring(1, 1.0f, 5000.0f, 0.3f);
            EXPECT_TRUE(std::isfinite(v));
            EXPECT_LT(std::fabs(v), 3.0f);
        });
    frame(0.25f, [] { EXPECT_EQ(md::spring(1, 1.0f, 5000.0f, 0.3f), 1.0f); });
    std::vector<float> after;
    ImGuiID id = 10;
    for (float hz : {30.0f, 60.0f, 144.0f}) {
        frame(1.0f / hz, [&] { md::spring(id, 0.0f, 170.0f, 0.5f); });
        after.push_back(runFor(hz, 0.5f, [&] { return md::spring(id, 1.0f, 170.0f, 0.5f); }));
        ++id;
    }
    for (float v : after)
        EXPECT_NEAR(v, after[1], 0.01f);
}

// A NaN target would never converge: every kind keeps its value and asks for no frame, and a finite target later
// moves on from there.
TEST_F(AnimationTest, NaNTargetIsIgnored) {
    const float nan = std::numeric_limits<float>::quiet_NaN();
    frame(1.0f / 60.0f, [] {
        md::animate(1, 0.5f);
        md::tween(2, 0.5f, 0.2f);
        md::spring(3, 0.5f);
    });
    for (int i = 0; i < 3; ++i)
        EXPECT_FALSE(frame(1.0f / 60.0f, [&] {
            EXPECT_EQ(md::animate(1, nan), 0.5f);
            EXPECT_EQ(md::tween(2, nan, 0.2f), 0.5f);
            EXPECT_EQ(md::spring(3, nan), 0.5f);
            EXPECT_EQ(md::animateColor(4, {nan, nan, nan, nan}).x, 0.0f); // nothing stored yet
        }));
    EXPECT_TRUE(frame(1.0f / 60.0f, [] { EXPECT_GT(md::animate(1, 1.0f), 0.5f); }));
    frame(1.0f / 60.0f, [] { EXPECT_EQ(md::animateColor(4, {1.0f, 0.0f, 0.0f, 1.0f}).x, 1.0f); });
}

// animateColor() moves each channel on its own, as animate() would.
TEST_F(AnimationTest, AnimateColorMovesEachChannel) {
    frame(1.0f / 60.0f, [] { md::animateColor(1, {0.0f, 1.0f, 0.5f, 1.0f}); });
    ImVec4 c;
    EXPECT_TRUE(frame(1.0f / 60.0f, [&] { c = md::animateColor(1, {1.0f, 0.0f, 0.5f, 0.0f}); }));
    EXPECT_NEAR(c.x, 14.0f / 60.0f, 1e-5f);
    EXPECT_NEAR(c.y, 1.0f - 14.0f / 60.0f, 1e-5f);
    EXPECT_EQ(c.z, 0.5f);
    EXPECT_NEAR(c.w, 1.0f - 14.0f / 60.0f, 1e-5f);
}

// An id asked for by another kind starts over where it is, at rest: no jump, no velocity or tween carried over.
TEST_F(AnimationTest, AnotherKindResetsTheValue) {
    frame(1.0f / 60.0f, [] { md::spring(1, 0.0f); });
    for (int i = 0; i < 5; ++i)
        frame(1.0f / 60.0f, [] { md::spring(1, 1.0f); });
    float before = 0.0f, after = 0.0f;
    frame(1.0f / 60.0f, [&] { before = md::spring(1, 1.0f); });
    frame(1.0f / 60.0f, [&] { after = md::tween(1, 1.0f, 1.0f, md::Easing::Linear); });
    EXPECT_NEAR(after, before + (1.0f - before) / 60.0f, 1e-5f); // 1/60 s of a 1 s tween from where it was
}

// A value asked for again in a frame doesn't step again (a layout reads a size on each of its passes): every kind
// moves at the frame rate, however often it is read. A different target in between is taken for the next step.
TEST_F(AnimationTest, AskedTwiceInAFrameStepsOnce) {
    constexpr float dt = 1.0f / 64.0f;
    frame(dt, [] {
        md::animate(1, 0.0f);
        md::tween(2, 0.0f, 0.5f, md::Easing::Linear);
        md::spring(3, 0.0f);
    });
    float once = 0.0f, twice = 0.0f;
    frame(dt, [&] {
        once = md::tween(2, 1.0f, 0.5f, md::Easing::Linear);
        twice = md::tween(2, 1.0f, 0.5f, md::Easing::Linear);
    });
    EXPECT_FLOAT_EQ(once, 1.0f / 32.0f);
    EXPECT_EQ(twice, once);
    frame(dt, [&] {
        const float a = md::animate(1, 1.0f);
        EXPECT_EQ(md::animate(1, 1.0f), a);
        EXPECT_NEAR(a, 14.0f / 60.0f * 60.0f / 64.0f, 0.02f);
        const float s = md::spring(3, 1.0f);
        EXPECT_EQ(md::spring(3, 1.0f), s);
        EXPECT_FLOAT_EQ(md::tween(2, 1.0f, 0.5f, md::Easing::Linear), 2.0f / 32.0f);
        // Retargeted after its step: no step now, a restart from here on the next frame.
        EXPECT_FLOAT_EQ(md::tween(2, 0.0f, 0.5f, md::Easing::Linear), 2.0f / 32.0f);
    });
    float back = 0.0f;
    EXPECT_TRUE(frame(dt, [&] { back = md::tween(2, 0.0f, 0.5f, md::Easing::Linear); }));
    EXPECT_FLOAT_EQ(back, 2.0f / 32.0f * (1.0f - 1.0f / 32.0f));
    // Another kind in the same frame resets the value where it is, without a step.
    float before = 0.0f, after = 0.0f;
    frame(dt, [&] {
        before = md::tween(2, 0.0f, 0.5f, md::Easing::Linear);
        after = md::spring(2, 1.0f);
    });
    EXPECT_EQ(after, before);
}

// jumpTo() puts a value at rest without easing; forget() drops it, so the next call starts at its target.
TEST_F(AnimationTest, JumpToAndForget) {
    constexpr float dt = 1.0f / 64.0f;
    frame(dt, [] { md::tween(1, 0.0f, 0.5f, md::Easing::Linear); });
    EXPECT_FALSE(frame(dt, [] {
        md::jumpTo(1, 0.75f);
        EXPECT_TRUE(md::hasValue(1));
    }));
    frame(dt, [] { EXPECT_EQ(md::tween(1, 0.75f, 0.5f, md::Easing::Linear), 0.75f); });
    frame(dt, [] { EXPECT_FLOAT_EQ(md::tween(1, 0.0f, 0.5f, md::Easing::Linear), 0.75f * (1.0f - 1.0f / 32.0f)); });
    frame(dt, [] {
        md::forget(1);
        EXPECT_FALSE(md::hasValue(1));
        EXPECT_EQ(md::tween(1, 5.0f, 0.5f, md::Easing::Linear), 5.0f);
    });
}
