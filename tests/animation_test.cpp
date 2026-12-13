// Tests for the animation core (imlui.runtime.animation): animate(), tween(), spring() and animateColor() called in
// ImGui frames of the headless harness's context, each test choosing its frame rate.
#include <gtest/gtest.h>

import std;

import imgui;
import imlui.runtime.frame_request;
import imlui.runtime.animation;
import imlui.theme.system_colors;
import imlui.theme.theme;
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
        EXPECT_EQ(motion::animate(1, 0.7f), 0.7f);
        EXPECT_EQ(motion::tween(2, 40.0f, 0.3f, motion::Easing::OutCubic), 40.0f);
        EXPECT_EQ(motion::spring(3, -5.0f), -5.0f);
        const ImVec4 c = motion::animateColor(4, {0.1f, 0.2f, 0.3f, 0.4f});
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
        frame(1.0f / hz, [&] { motion::animate(id, 0.0f, 8.0f); });
        after.push_back(runFor(hz, 0.5f, [&] { return motion::animate(id, 1.0f, 8.0f); }));
        ++id;
    }
    for (float v : after)
        EXPECT_NEAR(v, after[1], 1e-4f);
    EXPECT_NEAR(after[1], 1.0f - std::pow(1.0f - 8.0f / 60.0f, 30.0f), 1e-4f);
    // Every widget's speed: one 60 Hz frame closes speed/60.
    frame(1.0f / 60.0f, [] { motion::animate(20, 0.0f, 14.0f); });
    frame(1.0f / 60.0f, [] { EXPECT_NEAR(motion::animate(20, 1.0f, 14.0f), 14.0f / 60.0f, 1e-5f); });
}

// Steady frames slower than 30 Hz take their real time step: at 10 Hz the value is where 60 Hz has it after the same
// time, not three times behind (the 1/30 s cap is only for the first step after the value rested).
TEST_F(AnimationTest, SlowSteadyFramesAreNotSlowedDown) {
    frame(0.1f, [] { motion::animate(1, 0.0f, 4.0f); });
    const float slow = runFor(10.0f, 0.5f, [] { return motion::animate(1, 1.0f, 4.0f); });
    frame(1.0f / 60.0f, [] { motion::animate(2, 0.0f, 4.0f); });
    const float fast = runFor(60.0f, 0.5f, [] { return motion::animate(2, 1.0f, 4.0f); });
    // The first 10 Hz step is capped at 1/30 s (the value had rested): 0.4 s plus 1/30 instead of 0.5 s.
    const float rate = -60.0f * std::log1p(-4.0f / 60.0f);
    EXPECT_NEAR(slow, 1.0f - std::exp(-rate * (0.4f + 1.0f / 30.0f)), 1e-4f);
    EXPECT_GT(slow, fast - 0.1f);
}

// The first step after an idle wait is capped, so a transition starting then doesn't jump to its end.
TEST_F(AnimationTest, TheStepAfterRestIsCapped) {
    frame(1.0f / 60.0f, [] { motion::animate(1, 0.0f, 14.0f); });
    float v = 0.0f;
    frame(5.0f, [&] { v = motion::animate(1, 1.0f, 14.0f); }); // the app slept 5 s
    EXPECT_LT(v, 0.5f);
    float t = 0.0f;
    frame(1.0f / 60.0f, [] { motion::tween(2, 0.0f, 1.0f, motion::Easing::Linear); });
    frame(5.0f, [&] { t = motion::tween(2, 1.0f, 1.0f, motion::Easing::Linear); });
    EXPECT_NEAR(t, 1.0f / 30.0f, 1e-5f);
}

TEST_F(AnimationTest, EasingsRunFromZeroToOne) {
    for (const auto& [easing, name] : motion::easingNames) {
        EXPECT_TRUE(motion::easingByName(name) == easing) << name;
        EXPECT_EQ(motion::ease(easing, 0.0f), 0.0f) << name;
        EXPECT_EQ(motion::ease(easing, 1.0f), 1.0f) << name;
        // The curve itself ends at 1 (ease(1) is 1 by its guard, whatever the curve): no jump on the last frame.
        EXPECT_NEAR(motion::ease(easing, std::nextafter(1.0f, 0.0f)), 1.0f, 1e-5f) << name;
        EXPECT_NEAR(motion::ease(easing, 0.999f), 1.0f, 0.01f) << name;
        EXPECT_EQ(motion::ease(easing, std::numeric_limits<float>::quiet_NaN()), 0.0f) << name;
        EXPECT_EQ(motion::ease(easing, 2.0f), 1.0f) << name;
    }
    EXPECT_FALSE(motion::easingByName("OutCubic").has_value());
    EXPECT_FLOAT_EQ(motion::ease(motion::Easing::Linear, 0.25f), 0.25f);
    EXPECT_FLOAT_EQ(motion::ease(motion::Easing::OutCubic, 0.5f), 0.875f);
    EXPECT_FLOAT_EQ(motion::ease(motion::Easing::InOutQuad, 0.5f), 0.5f);
    EXPECT_GT(motion::ease(motion::Easing::OutBack, 0.7f), 1.0f);   // overshoots
    EXPECT_GT(motion::ease(motion::Easing::Standard, 0.5f), 0.75f); // fast start, long settle
}

// A tween reaches its target at its duration, along its curve, and stops asking for frames there. The frames are
// 1/64 s apart, so the elapsed time adds up exactly.
TEST_F(AnimationTest, TweenReachesItsTargetAtItsDuration) {
    constexpr float dt = 1.0f / 64.0f;
    frame(dt, [] { motion::tween(1, 0.0f, 0.5f, motion::Easing::OutCubic); });
    std::vector<float> values;
    std::vector<bool> requested;
    for (int i = 0; i < 32; ++i)
        requested.push_back(
            frame(dt, [&] { values.push_back(motion::tween(1, 100.0f, 0.5f, motion::Easing::OutCubic)); }));
    EXPECT_FLOAT_EQ(values[15], 100.0f * motion::ease(motion::Easing::OutCubic, 0.5f)); // 0.25 s: eased, not linear
    EXPECT_GT(values[15], 80.0f);
    EXPECT_LT(values[30], 100.0f);
    EXPECT_TRUE(requested[30]);
    EXPECT_EQ(values[31], 100.0f); // 0.5 s
    EXPECT_FALSE(requested[31]);
    // A new target at rest starts from where it is, for the whole duration; one while it moves bends the curve and
    // keeps its progress: half way from 100 to 0 (at 50), a target of 100 again goes on from 50 along the curve from
    // 0 (the start that passes through 50 at half the time) and ends at the first move's end.
    float mid = 0.0f, retargeted = 0.0f;
    for (int i = 0; i < 16; ++i)
        frame(dt, [&] { mid = motion::tween(1, 0.0f, 0.5f, motion::Easing::Linear); });
    EXPECT_FLOAT_EQ(mid, 50.0f); // halfway back
    frame(dt, [&] { retargeted = motion::tween(1, 100.0f, 0.5f, motion::Easing::Linear); });
    EXPECT_FLOAT_EQ(retargeted, 100.0f * 17.0f / 32.0f);
    for (int i = 18; i < 32; ++i)
        EXPECT_TRUE(frame(dt, [&] { motion::tween(1, 100.0f, 0.5f, motion::Easing::Linear); })) << i;
    EXPECT_FALSE(frame(dt, [&] { EXPECT_EQ(motion::tween(1, 100.0f, 0.5f, motion::Easing::Linear), 100.0f); }));
}

// A spring settles on its target, at rest, and then stops asking for frames; an underdamped one overshoots first.
TEST_F(AnimationTest, SpringSettlesAndStopsRequestingFrames) {
    for (float damping : {1.0f, 0.4f}) {
        const ImGuiID id = damping == 1.0f ? 1u : 2u;
        frame(1.0f / 60.0f, [&] { motion::spring(id, 0.0f, 170.0f, damping); });
        float peak = 0.0f, v = 0.0f;
        int frames = 0;
        for (bool moving = true; moving && frames < 600; ++frames) {
            moving = frame(1.0f / 60.0f, [&] { v = motion::spring(id, 1.0f, 170.0f, damping); });
            peak = std::max(peak, v);
        }
        EXPECT_LT(frames, 180) << damping; // within 3 s
        EXPECT_EQ(v, 1.0f) << damping;
        if (damping < 1.0f)
            EXPECT_GT(peak, 1.1f);
        else
            EXPECT_LE(peak, 1.0f + motion::fractionEpsilon);
        EXPECT_FALSE(frame(1.0f / 60.0f, [&] { motion::spring(id, 1.0f, 170.0f, damping); }));
    }
}

// A stiff spring stays bounded at a long time step (the substeps), and gets to the same place at any frame rate.
TEST_F(AnimationTest, SpringIsStableAtLargeSteps) {
    frame(1.0f / 60.0f, [] { motion::spring(1, 0.0f, 5000.0f, 0.3f); });
    for (int i = 0; i < 20; ++i)
        frame(0.25f, [] {
            const float v = motion::spring(1, 1.0f, 5000.0f, 0.3f);
            EXPECT_TRUE(std::isfinite(v));
            EXPECT_LT(std::fabs(v), 3.0f);
        });
    frame(0.25f, [] { EXPECT_EQ(motion::spring(1, 1.0f, 5000.0f, 0.3f), 1.0f); });
    std::vector<float> after;
    ImGuiID id = 10;
    for (float hz : {30.0f, 60.0f, 144.0f}) {
        frame(1.0f / hz, [&] { motion::spring(id, 0.0f, 170.0f, 0.5f); });
        after.push_back(runFor(hz, 0.5f, [&] { return motion::spring(id, 1.0f, 170.0f, 0.5f); }));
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
        motion::animate(1, 0.5f);
        motion::tween(2, 0.5f, 0.2f);
        motion::spring(3, 0.5f);
    });
    for (int i = 0; i < 3; ++i)
        EXPECT_FALSE(frame(1.0f / 60.0f, [&] {
            EXPECT_EQ(motion::animate(1, nan), 0.5f);
            EXPECT_EQ(motion::tween(2, nan, 0.2f), 0.5f);
            EXPECT_EQ(motion::spring(3, nan), 0.5f);
            EXPECT_EQ(motion::animateColor(4, {nan, nan, nan, nan}).x, 0.0f); // nothing stored yet
        }));
    EXPECT_TRUE(frame(1.0f / 60.0f, [] { EXPECT_GT(motion::animate(1, 1.0f), 0.5f); }));
    frame(1.0f / 60.0f, [] { EXPECT_EQ(motion::animateColor(4, {1.0f, 0.0f, 0.0f, 1.0f}).x, 1.0f); });
}

// animateColor() moves each channel on its own, as animate() would.
TEST_F(AnimationTest, AnimateColorMovesEachChannel) {
    frame(1.0f / 60.0f, [] { motion::animateColor(1, {0.0f, 1.0f, 0.5f, 1.0f}); });
    ImVec4 c;
    EXPECT_TRUE(frame(1.0f / 60.0f, [&] { c = motion::animateColor(1, {1.0f, 0.0f, 0.5f, 0.0f}); }));
    EXPECT_NEAR(c.x, 14.0f / 60.0f, 1e-5f);
    EXPECT_NEAR(c.y, 1.0f - 14.0f / 60.0f, 1e-5f);
    EXPECT_EQ(c.z, 0.5f);
    EXPECT_NEAR(c.w, 1.0f - 14.0f / 60.0f, 1e-5f);
}

// Reduced motion, the theme's or the OS's: every kind is at its target in the frame that asks, at rest, and a value
// under way stops there. Once it ends, the next target animates as ever.
TEST_F(AnimationTest, ReducedMotionJumpsToTheTarget) {
    constexpr float dt = 1.0f / 60.0f;
    const Theme before = theme();
    const auto all = [](float target) {
        return std::array{motion::animate(1, target), motion::tween(2, target, 0.5f, motion::Easing::OutCubic),
                          motion::spring(3, target), motion::animateColor(4, {target, 0, 0, 1}).x};
    };
    frame(dt, [&] { all(0.0f); });
    EXPECT_TRUE(frame(dt, [&] { for (const float v : all(1.0f)) EXPECT_LT(v, 1.0f); }));

    setSystemColors({.reducedMotion = true});
    EXPECT_TRUE(motion::reduced());
    EXPECT_FALSE(frame(dt, [&] { for (const float v : all(1.0f)) EXPECT_EQ(v, 1.0f); })) << "at rest";
    EXPECT_FALSE(frame(dt, [&] { for (const float v : all(0.25f)) EXPECT_EQ(v, 0.25f); }));

    Theme t = before;
    t.reducedMotion = false; // the theme's word goes first
    setTheme(t);
    applyPendingTheme();
    EXPECT_FALSE(motion::reduced());
    EXPECT_TRUE(frame(dt, [&] { for (const float v : all(1.0f)) EXPECT_LT(v, 1.0f); }));
    setSystemColors({});
    t.reducedMotion = true;
    setTheme(t);
    applyPendingTheme();
    EXPECT_FALSE(frame(dt, [&] { for (const float v : all(1.0f)) EXPECT_EQ(v, 1.0f); }));
    setTheme(before);
    applyPendingTheme();
}

// An id asked for by another kind starts over where it is, at rest: no jump, no velocity or tween carried over.
TEST_F(AnimationTest, AnotherKindResetsTheValue) {
    frame(1.0f / 60.0f, [] { motion::spring(1, 0.0f); });
    for (int i = 0; i < 5; ++i)
        frame(1.0f / 60.0f, [] { motion::spring(1, 1.0f); });
    float before = 0.0f, after = 0.0f;
    frame(1.0f / 60.0f, [&] { before = motion::spring(1, 1.0f); });
    frame(1.0f / 60.0f, [&] { after = motion::tween(1, 1.0f, 1.0f, motion::Easing::Linear); });
    EXPECT_NEAR(after, before + (1.0f - before) / 60.0f, 1e-5f); // 1/60 s of a 1 s tween from where it was
}

// A value asked for again in a frame doesn't step again (a layout reads a size on each of its passes): every kind
// moves at the frame rate, however often it is read. A different target in between is taken for the next step.
TEST_F(AnimationTest, AskedTwiceInAFrameStepsOnce) {
    constexpr float dt = 1.0f / 64.0f;
    frame(dt, [] {
        motion::animate(1, 0.0f);
        motion::tween(2, 0.0f, 0.5f, motion::Easing::Linear);
        motion::spring(3, 0.0f);
    });
    float once = 0.0f, twice = 0.0f;
    frame(dt, [&] {
        once = motion::tween(2, 1.0f, 0.5f, motion::Easing::Linear);
        twice = motion::tween(2, 1.0f, 0.5f, motion::Easing::Linear);
    });
    EXPECT_FLOAT_EQ(once, 1.0f / 32.0f);
    EXPECT_EQ(twice, once);
    frame(dt, [&] {
        const float a = motion::animate(1, 1.0f);
        EXPECT_EQ(motion::animate(1, 1.0f), a);
        EXPECT_NEAR(a, 14.0f / 60.0f * 60.0f / 64.0f, 0.02f);
        const float s = motion::spring(3, 1.0f);
        EXPECT_EQ(motion::spring(3, 1.0f), s);
        EXPECT_FLOAT_EQ(motion::tween(2, 1.0f, 0.5f, motion::Easing::Linear), 2.0f / 32.0f);
        // Retargeted after its step: no step now; the curve bends towards it from the next frame on (from the start
        // that passes through 2/32 at 2/32 of the time on the way to 0: 1/15).
        EXPECT_FLOAT_EQ(motion::tween(2, 0.0f, 0.5f, motion::Easing::Linear), 2.0f / 32.0f);
    });
    float back = 0.0f;
    EXPECT_TRUE(frame(dt, [&] { back = motion::tween(2, 0.0f, 0.5f, motion::Easing::Linear); }));
    EXPECT_FLOAT_EQ(back, 1.0f / 15.0f * (1.0f - 3.0f / 32.0f));
    // Another kind in the same frame resets the value where it is, without a step.
    float before = 0.0f, after = 0.0f;
    frame(dt, [&] {
        before = motion::tween(2, 0.0f, 0.5f, motion::Easing::Linear);
        after = motion::spring(2, 1.0f);
    });
    EXPECT_EQ(after, before);
}

// jumpTo() puts a value at rest without easing; forget() drops it, so the next call starts at its target.
TEST_F(AnimationTest, JumpToAndForget) {
    constexpr float dt = 1.0f / 64.0f;
    frame(dt, [] { motion::tween(1, 0.0f, 0.5f, motion::Easing::Linear); });
    EXPECT_FALSE(frame(dt, [] {
        motion::jumpTo(1, 0.75f);
        EXPECT_TRUE(motion::hasValue(1));
    }));
    frame(dt, [] { EXPECT_EQ(motion::tween(1, 0.75f, 0.5f, motion::Easing::Linear), 0.75f); });
    frame(dt,
          [] { EXPECT_FLOAT_EQ(motion::tween(1, 0.0f, 0.5f, motion::Easing::Linear), 0.75f * (1.0f - 1.0f / 32.0f)); });
    frame(dt, [] {
        motion::forget(1);
        EXPECT_FALSE(motion::hasValue(1));
        EXPECT_EQ(motion::tween(1, 5.0f, 0.5f, motion::Easing::Linear), 5.0f);
    });
}

// A spring and animate() settle at any magnitude with the fraction's epsilon: near a large target a substep's move is
// below a float's resolution, so the value froze a hair off the target with a velocity above the epsilon, and asked
// for frames forever (0 to 300 stuck at 299.99973).
TEST_F(AnimationTest, SettlesAtLargeMagnitudes) {
    ImGuiID id = 1;
    for (float target : {300.0f, 1000.0f, 5000.0f, 1e5f, -1e5f}) {
        for (int kind = 0; kind < 2; ++kind, ++id) {
            const auto call = [&](float to) {
                return kind == 0 ? motion::spring(id, to, 170.0f, 1.0f, motion::fractionEpsilon)
                                 : motion::animate(id, to, 14.0f, motion::fractionEpsilon);
            };
            frame(1.0f / 60.0f, [&] { call(0.0f); });
            float v = 0.0f;
            int frames = 0;
            for (bool moving = true; moving && frames < 2000; ++frames)
                moving = frame(1.0f / 60.0f, [&] { v = call(target); });
            EXPECT_LT(frames, 600) << target << " kind " << kind;
            EXPECT_EQ(v, target) << target << " kind " << kind;
            EXPECT_FALSE(frame(1.0f / 60.0f, [&] { call(target); })) << target << " kind " << kind;
        }
    }
}

// A damping or stiffness out of any sensible range (their product overflowed to an infinite friction, and the step to
// NaN; a little less and the spring crept, asking for frames for good) still moves the value to its target and settles.
TEST_F(AnimationTest, SpringSettlesWithHugeParameters) {
    constexpr float huge = std::numeric_limits<float>::max();
    ImGuiID id = 1;
    for (const auto& [stiffness, damping] : std::initializer_list<std::pair<float, float>>{{170.0f, huge},
                                                                                           {170.0f, 1e6f},
                                                                                           {170.0f, 100.0f},
                                                                                           {huge, huge},
                                                                                           {huge, 1.0f},
                                                                                           {huge, 0.0f},
                                                                                           {1e12f, 0.5f},
                                                                                           {5000.0f, huge}}) {
        for (const float target : {1.0f, 300.0f}) {
            SCOPED_TRACE(std::format("stiffness {} damping {} target {}", stiffness, damping, target));
            ++id;
            frame(1.0f / 60.0f, [&] { motion::spring(id, 0.0f, stiffness, damping); });
            float v = 0.0f;
            int frames = 0;
            for (bool moving = true; moving && frames < 2000; ++frames) {
                moving = frame(1.0f / 60.0f, [&] { v = motion::spring(id, target, stiffness, damping); });
                ASSERT_TRUE(std::isfinite(v));
                ASSERT_LT(std::fabs(v), 2.5f * target);
            }
            EXPECT_LT(frames, 2000);
            EXPECT_EQ(v, target);
        }
    }
}

// A tween whose target moves every frame (a progress ramp) keeps its progress on a retarget and bends towards the new
// target, so it follows at the same pace at any frame rate. It restarted on every change, which at a high frame rate
// barely moved it (a ramp read 0.93 at 30 Hz and 0.32 at 240 Hz).
TEST_F(AnimationTest, TweenFollowsAMovingTargetAtAnyFrameRate) {
    // (Not OutBack: past its overshoot the curve can't bend, and a new target starts it over: see motion::tween.)
    for (motion::Easing easing :
         {motion::Easing::Standard, motion::Easing::Linear, motion::Easing::OutCubic, motion::Easing::InOutCubic}) {
        std::vector<float> after;
        ImGuiID id = 100u + 10u * static_cast<ImGuiID>(easing);
        for (float hz : {30.0f, 60.0f, 144.0f, 240.0f}) {
            frame(1.0f / hz, [&] { motion::tween(id, 0.0f, 0.3f, easing); });
            float v = 0.0f;
            const int frames = static_cast<int>(std::lround(0.4f * hz));
            for (int i = 1; i <= frames; ++i) {
                const float target = static_cast<float>(i) / hz / 0.5f; // 0 to 1 in 0.5 s: 0.8 at the end
                frame(1.0f / hz, [&] { v = motion::tween(id, target, 0.3f, easing); });
            }
            after.push_back(v);
            ++id;
        }
        for (float v : after)
            EXPECT_NEAR(v, after[1], 0.03f) << static_cast<int>(easing);
        EXPECT_GT(after[1], 0.5f) << static_cast<int>(easing); // following, not stalled
    }
}

// animateColor()'s channels have ids of their own: an adjacent id's channels don't collide with them.
TEST_F(AnimationTest, AnimateColorChannelsOfAdjacentIdsAreApart) {
    frame(1.0f / 60.0f, [] {
        const ImVec4 a = motion::animateColor(10, {0.2f, 0.4f, 0.6f, 0.8f});
        const ImVec4 b = motion::animateColor(11, {0.1f, 0.3f, 0.5f, 0.7f});
        EXPECT_EQ(a.y, 0.4f);
        EXPECT_EQ(b.x, 0.1f);
        EXPECT_EQ(b.y, 0.3f);
    });
}

// Two readers that keep asking for one id with different targets in a frame: the last one's target is taken for the
// next frame, but they don't request frames forever.
TEST_F(AnimationTest, TwoTargetsInAFrameDontRequestFramesForever) {
    for (int kind = 0; kind < 3; ++kind) {
        const ImGuiID id = 20u + static_cast<ImGuiID>(kind);
        const auto call = [&](float to) {
            if (kind == 0) return motion::animate(id, to);
            if (kind == 1) return motion::tween(id, to, 0.2f);
            return motion::spring(id, to);
        };
        int frames = 0;
        for (bool asked = true; asked && frames < 1000; ++frames)
            asked = frame(1.0f / 60.0f, [&] {
                call(0.0f);
                call(1.0f);
            });
        EXPECT_LT(frames, 100) << kind;
    }
    // A target that changes once in between (a handler ran after the first read) still asks for the frame that moves
    // it there.
    for (int kind = 0; kind < 3; ++kind) {
        const ImGuiID id = 30u + static_cast<ImGuiID>(kind);
        const auto call = [&](float to) {
            if (kind == 0) return motion::animate(id, to);
            if (kind == 1) return motion::tween(id, to, 0.2f);
            return motion::spring(id, to);
        };
        frame(1.0f / 60.0f, [&] { call(0.0f); });
        EXPECT_TRUE(frame(1.0f / 60.0f, [&] {
            EXPECT_EQ(call(0.0f), 0.0f);
            EXPECT_EQ(call(0.5f), 0.0f);
        })) << kind;
        float v = 0.0f;
        EXPECT_TRUE(frame(1.0f / 60.0f, [&] { v = call(0.5f); })) << kind;
        EXPECT_GT(v, 0.0f) << kind;
    }
}
