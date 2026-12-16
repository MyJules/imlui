// Fluent motion (imlui.skin.fluent.motion): Fluent 2's duration and curve tokens as v9 has them, the cubic-bezier
// tween they drive (start and end values at the v9 durations), the controls' state fade, and the surfaces' enter
// and exit motion: a flyout's fade and slide, a dialog's fade and scale in and out, the drawer's slide, the toast's
// fade.
#include <gtest/gtest.h>

import std;

import imgui;
import imlui.color;
import imlui.skin;
import imlui.skin.fluent;
import imlui.skin.fluent.common;
import imlui.skin.fluent.motion;
import imlui.theme.dpi;
import imlui.theme.theme;
import imlui.runtime.animation;
import imlui.widgets.theme_access;
import imlui.test.headless_frame;

using namespace imlui;
namespace motion = fluent::motion;

namespace {

constexpr float step = 0.01f; // 10ms frames

class FluentMotionTest : public ::testing::Test {
protected:
    ~FluentMotionTest() override {
        setTheme(Theme{});
        applyPendingTheme();
    }
    void SetUp() override {
        ASSERT_EQ(m_h.run(R"(theme { design = "fluent" })"), "");
        ASSERT_TRUE(applyPendingTheme());
    }
    void run(std::string_view code) { ASSERT_EQ(m_h.run(code), ""); }

    /// One bare ImGui frame of `dt` seconds running `body`.
    template <class F>
    static auto frame(F&& body, float dt = step) {
        ImGui::GetIO().DeltaTime = dt;
        ImGui::NewFrame();
        auto v = body();
        ImGui::Render();
        return v;
    }

    /// The largest vertex alpha (0..255) of `window`'s draw list.
    static unsigned maxAlpha(const ImGuiWindow& window) {
        unsigned a = 0;
        for (const ImDrawVert& v : window.DrawList->VtxBuffer)
            a = std::max(a, static_cast<unsigned>(v.col >> 24));
        return a;
    }
    /// The active window whose name contains `part`, or nullptr.
    static const ImGuiWindow* activeWindow(std::string_view part) {
        for (const ImGuiWindow* w : ImGui::GetCurrentContext()->Windows)
            if (std::string_view{w->Name}.find(part) != std::string_view::npos && w->Active) return w;
        return nullptr;
    }

    test::HeadlessFrame m_h{test::HeadlessFrame::Options{.deltaTime = step, .builtins = true}};
};

} // namespace

// The tokens are v9's (packages/tokens/src/global/durations.ts and curves.ts).
TEST_F(FluentMotionTest, TokensAreV9s) {
    EXPECT_FLOAT_EQ(fluent::motion::durationUltraFast, 0.05f);
    EXPECT_FLOAT_EQ(fluent::motion::durationFaster, 0.1f);
    EXPECT_FLOAT_EQ(fluent::motion::durationFast, 0.15f);
    EXPECT_FLOAT_EQ(fluent::motion::durationNormal, 0.2f);
    EXPECT_FLOAT_EQ(fluent::motion::durationGentle, 0.25f);
    EXPECT_FLOAT_EQ(fluent::motion::durationSlow, 0.3f);
    EXPECT_FLOAT_EQ(fluent::motion::durationSlower, 0.4f);
    EXPECT_FLOAT_EQ(fluent::motion::durationUltraSlow, 0.5f);
    EXPECT_EQ(fluent::motion::curveEasyEase, (imlui::motion::CubicBezier{0.33f, 0.0f, 0.67f, 1.0f}));
    EXPECT_EQ(fluent::motion::curveDecelerateMid, (imlui::motion::CubicBezier{0.0f, 0.0f, 0.0f, 1.0f}));
    EXPECT_EQ(fluent::motion::curveDecelerateMax, (imlui::motion::CubicBezier{0.1f, 0.9f, 0.2f, 1.0f}));
    EXPECT_EQ(fluent::motion::curveAccelerateMid, (imlui::motion::CubicBezier{1.0f, 0.0f, 1.0f, 1.0f}));
    EXPECT_EQ(fluent::motion::curveAccelerateMin, (imlui::motion::CubicBezier{0.8f, 0.0f, 0.78f, 1.0f}));
    EXPECT_EQ(fluent::motion::curveLinear, (imlui::motion::CubicBezier{0.0f, 0.0f, 1.0f, 1.0f}));
}

// A cubic-bezier runs from 0 to 1: linear is the identity, easy-ease symmetric, decelerate early and accelerate late.
TEST_F(FluentMotionTest, CubicBezierCurves) {
    for (const imlui::motion::CubicBezier& c :
         {fluent::motion::curveEasyEase, fluent::motion::curveDecelerateMid, fluent::motion::curveAccelerateMid,
          fluent::motion::curveDecelerateMax, fluent::motion::curveLinear}) {
        EXPECT_FLOAT_EQ(imlui::motion::ease(c, 0.0f), 0.0f);
        EXPECT_FLOAT_EQ(imlui::motion::ease(c, 1.0f), 1.0f);
        EXPECT_FLOAT_EQ(imlui::motion::ease(c, -1.0f), 0.0f);
        EXPECT_FLOAT_EQ(imlui::motion::ease(c, 2.0f), 1.0f);
        EXPECT_FLOAT_EQ(imlui::motion::ease(c, std::numeric_limits<float>::quiet_NaN()), 0.0f);
        float last = 0.0f;
        for (int i = 1; i <= 20; ++i) {
            const float v = imlui::motion::ease(c, static_cast<float>(i) / 20.0f);
            EXPECT_GE(v, last - 1e-5f);
            last = v;
        }
    }
    EXPECT_NEAR(imlui::motion::ease(fluent::motion::curveLinear, 0.3f), 0.3f, 1e-4f);
    EXPECT_NEAR(imlui::motion::ease(fluent::motion::curveEasyEase, 0.5f), 0.5f, 1e-4f);
    EXPECT_NEAR(imlui::motion::ease(fluent::motion::curveEasyEase, 0.25f) +
                    imlui::motion::ease(fluent::motion::curveEasyEase, 0.75f),
                1.0f, 1e-4f);
    EXPECT_GT(imlui::motion::ease(fluent::motion::curveDecelerateMid, 0.25f), 0.6f);
    EXPECT_LT(imlui::motion::ease(fluent::motion::curveAccelerateMid, 0.5f), 0.2f);
}

// tween() along a curve: starts at its target, then moves to a new one in exactly the duration (here each of v9's),
// following the curve on the way; a changed curve on the way doesn't jump.
TEST_F(FluentMotionTest, TweenAlongACurveTakesTheDuration) {
    struct Case {
        float seconds;
        imlui::motion::CubicBezier curve;
    };
    ImGuiID id = 100;
    for (const Case& c : {Case{fluent::motion::durationFaster, fluent::motion::curveEasyEase},
                          Case{fluent::motion::durationNormal, fluent::motion::curveEasyEase},
                          Case{fluent::motion::durationGentle, fluent::motion::curveDecelerateMid},
                          Case{fluent::motion::durationSlow, fluent::motion::curveDecelerateMax},
                          Case{fluent::motion::durationSlower, fluent::motion::curveDecelerateMid}}) {
        ++id;
        EXPECT_FLOAT_EQ(frame([&] { return imlui::motion::tween(id, 0.0f, c.seconds, c.curve); }), 0.0f);
        const int frames = static_cast<int>(std::lround(c.seconds / step));
        float v = 0.0f;
        for (int i = 1; i < frames; ++i) {
            v = frame([&] { return imlui::motion::tween(id, 10.0f, c.seconds, c.curve); });
            if (i == frames / 2)
                EXPECT_NEAR(v, 10.0f * imlui::motion::ease(c.curve, static_cast<float>(i) * step / c.seconds), 0.05f)
                    << c.seconds;
        }
        EXPECT_LT(v, 10.0f) << c.seconds;
        // At the duration (the float clock may land a hair short: one more frame), then at rest there.
        v = frame([&] { return imlui::motion::tween(id, 10.0f, c.seconds, c.curve); });
        if (v != 10.0f) v = frame([&] { return imlui::motion::tween(id, 10.0f, c.seconds, c.curve); });
        EXPECT_FLOAT_EQ(v, 10.0f) << c.seconds;
        EXPECT_FLOAT_EQ(frame([&] { return imlui::motion::tween(id, 10.0f, c.seconds, c.curve); }), 10.0f);
    }

    // Half way in along decelerate, out along accelerate: no jump where the curve changes.
    const ImGuiID d = 500;
    frame([&] { return imlui::motion::tween(d, 0.0f, 0.25f, fluent::motion::curveDecelerateMid); });
    float before = 0.0f;
    for (int i = 0; i < 5; ++i)
        before = frame([&] { return imlui::motion::tween(d, 1.0f, 0.25f, fluent::motion::curveDecelerateMid); });
    const float after = frame([&] { return imlui::motion::tween(d, 0.0f, 0.25f, fluent::motion::curveAccelerateMin); });
    EXPECT_LE(after, before);
    EXPECT_GT(after, before - 0.1f);
}

// A control's hover fades in over durationFaster along curveEasyEase (half way at 50ms), its press too; disabled is at
// rest at once; the colors blend by the fade.
TEST_F(FluentMotionTest, ControlStateFadesOverDurationFaster) {
    const ImGuiID id = 900;
    using fluent::State;
    EXPECT_FLOAT_EQ(frame([&] { return fluent::fadeState(id, State::Rest).hover; }), 0.0f);
    float hover = 0.0f;
    for (int i = 0; i < 5; ++i)
        hover = frame([&] { return fluent::fadeState(id, State::Hover).hover; });
    EXPECT_NEAR(hover, 0.5f, 0.02f); // 50ms of 100, easy-ease's midpoint
    for (int i = 0; i < 6; ++i)
        hover = frame([&] { return fluent::fadeState(id, State::Hover).hover; });
    EXPECT_FLOAT_EQ(hover, 1.0f);
    const fluent::StateFade pressed = frame([&] { return fluent::fadeState(id, State::Pressed); });
    EXPECT_FLOAT_EQ(pressed.hover, 1.0f);
    EXPECT_GT(pressed.pressed, 0.0f);
    EXPECT_LT(pressed.pressed, 1.0f);
    const fluent::StateFade off = frame([&] { return fluent::fadeState(id, State::Disabled); });
    EXPECT_FLOAT_EQ(off.hover, 0.0f);
    EXPECT_FLOAT_EQ(off.pressed, 0.0f);

    const Color rest{1, 0, 0, 1}, hov{0, 1, 0, 1}, prs{0, 0, 1, 1};
    EXPECT_EQ(fluent::blend(rest, hov, prs, {}), rest);
    EXPECT_EQ(fluent::blend(rest, hov, prs, {1.0f, 0.0f}), hov);
    EXPECT_EQ(fluent::blend(rest, hov, prs, {1.0f, 1.0f}), prs);
    const Color half = fluent::blend(rest, hov, prs, {0.5f, 0.0f});
    EXPECT_NEAR(half.r, 0.5f, 1e-5f);
    EXPECT_NEAR(half.g, 0.5f, 1e-5f);
}

// A flyout slides in from its anchor's side.
TEST_F(FluentMotionTest, FlyoutSlidesFromItsAnchor) {
    const ImVec2 a{100, 100}, b{200, 130};
    const auto is = [](ImVec2 v, float x, float y) { return v.x == x && v.y == y; };
    EXPECT_TRUE(is(fluent::flyoutSlideOffset({100, 134}, {300, 300}, a, b, 10.0f), 0.0f, -10.0f)); // below
    EXPECT_TRUE(is(fluent::flyoutSlideOffset({100, 20}, {300, 96}, a, b, 10.0f), 0.0f, 10.0f));    // above
    EXPECT_TRUE(is(fluent::flyoutSlideOffset({204, 90}, {400, 300}, a, b, 10.0f), -10.0f, 0.0f));  // right
    EXPECT_TRUE(is(fluent::flyoutSlideOffset({0, 90}, {96, 300}, a, b, 10.0f), 10.0f, 0.0f));      // left
}

// A surface's enter motion fades, moves and scales what its window drew, from the frame it appears; at the duration
// it is where it was drawn, opaque.
TEST_F(FluentMotionTest, SurfaceEnterMotion) {
    const auto drawn = [](float dt) {
        return frame(
            [] {
                ImGui::SetNextWindowPos({100, 100});
                ImGui::SetNextWindowSize({200, 100});
                ImGui::Begin("surface", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoBackground);
                fluent::beginSurfaceMotion({.seconds = fluent::motion::durationSlower,
                                            .curve = fluent::motion::curveDecelerateMid,
                                            .offset = {0.0f, -10.0f},
                                            .scale = 0.5f});
                const float t = fluent::surfaceProgress();
                ImGui::GetWindowDrawList()->AddRectFilled({100, 100}, {300, 200}, 0xFF0000FFu);
                fluent::endSurfaceMotion();
                const ImDrawList& dl = *ImGui::GetWindowDrawList();
                const ImDrawVert& v = dl.VtxBuffer[dl.VtxBuffer.Size - 4]; // the rect's top-left
                const auto r = std::tuple{t, v.pos, v.col >> 24};
                ImGui::End();
                return r;
            },
            dt);
    };
    const auto [t0, pos0, alpha0] = drawn(step);
    EXPECT_GT(t0, 0.0f);
    EXPECT_LT(t0, 1.0f);
    // Scaled about the window's center (200, 150) by 0.5 + 0.5 t, then 10 (1 - t) higher.
    const float s0 = 0.5f + 0.5f * t0;
    EXPECT_NEAR(pos0.x, 200.0f - 100.0f * s0, 0.01f);
    EXPECT_NEAR(pos0.y, 150.0f - 50.0f * s0 - 10.0f * (1.0f - t0), 0.01f);
    EXPECT_NEAR(static_cast<float>(alpha0), 255.0f * t0, 1.0f);
    for (int i = 0; i < 40; ++i)
        drawn(step);
    const auto [t1, pos1, alpha1] = drawn(step);
    EXPECT_FLOAT_EQ(t1, 1.0f);
    EXPECT_FLOAT_EQ(pos1.x, 100.0f);
    EXPECT_FLOAT_EQ(pos1.y, 100.0f);
    EXPECT_EQ(alpha1, 255u);
}

// A Dialog fades and grows in over durationGentle; the drawer slides in over durationGentle and out again; the toast
// takes durationSlower each way.
TEST_F(FluentMotionTest, ContainersEnterAtV9sDurations) {
    run(R"(
        s = state { open = false, drawer = false }
        root = Column { Dialog { title = "Motion", open = bind(s, "open"), Text { "Body" } },
                        ModalNavigationDrawer { open = bind(s, "drawer"), width = 300, Text { "Pane" } } })");
    m_h.renderFrames("root", 2);
    run("s.open = true");
    m_h.renderFrames("root", 3);
    const ImGuiWindow* dlg = activeWindow("Motion");
    ASSERT_NE(dlg, nullptr);
    EXPECT_LT(maxAlpha(*dlg), 255u); // fading in
    m_h.renderFrames("root", 26);    // past 250ms
    dlg = activeWindow("Motion");
    ASSERT_NE(dlg, nullptr);
    EXPECT_EQ(maxAlpha(*dlg), 255u);
    run("s.open = false; s.drawer = true");
    m_h.renderFrames("root", 3);
    const ImGuiWindow* sheet = activeWindow("##sheet");
    ASSERT_NE(sheet, nullptr);
    EXPECT_LT(sheet->Pos.x, 0.0f); // sliding in
    m_h.renderFrames("root", 25);
    sheet = activeWindow("##sheet");
    ASSERT_NE(sheet, nullptr);
    EXPECT_FLOAT_EQ(sheet->Pos.x, 0.0f);
    run("s.drawer = false");
    m_h.renderFrames("root", 3);
    sheet = activeWindow("##sheet");
    ASSERT_NE(sheet, nullptr);
    EXPECT_LT(sheet->Pos.x, 0.0f); // sliding out
    m_h.renderFrames("root", 28);
    EXPECT_EQ(activeWindow("##sheet"), nullptr);

    const Skin::SnackbarTiming toast = skin().snackbarTiming();
    EXPECT_DOUBLE_EQ(toast.enterSeconds, static_cast<double>(fluent::motion::durationSlower));
    EXPECT_DOUBLE_EQ(toast.exitSeconds, static_cast<double>(fluent::motion::durationSlower));
}

// A surface's exit runs its progress back from where it is to 0 along the exit curve, inert meanwhile; one that enters
// again moves back from where its exit got to.
TEST_F(FluentMotionTest, SurfaceExitMotion) {
    const auto drawn = [](bool exiting) {
        return frame([exiting] {
            ImGui::SetNextWindowPos({100, 100});
            ImGui::SetNextWindowSize({200, 100});
            ImGui::Begin("leaving", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoBackground);
            const fluent::EnterMotion in{.seconds = fluent::motion::durationGentle,
                                         .curve = fluent::motion::curveDecelerateMid,
                                         .offset = {},
                                         .scale = fluent::motion::dialogOutScale};
            if (exiting)
                fluent::beginSurfaceExit(in, {});
            else
                fluent::beginSurfaceMotion(in);
            const auto r = std::pair{fluent::surfaceProgress(), widgets::inertDepth()};
            fluent::endSurfaceMotion();
            const std::size_t after = widgets::inertDepth();
            ImGui::End();
            EXPECT_EQ(after, 0u);
            return r;
        });
    };
    for (int i = 0; i < 30; ++i)
        drawn(false);
    EXPECT_FLOAT_EQ(drawn(false).first, 1.0f);
    const auto [t0, inert0] = drawn(true);
    EXPECT_LT(t0, 1.0f);
    EXPECT_GT(t0, 0.9f); // accelerating: slow at first
    EXPECT_EQ(inert0, 1u);
    float t = t0;
    for (int i = 0; i < 10; ++i) {
        const float next = drawn(true).first;
        EXPECT_LT(next, t);
        t = next;
    }
    const float back = drawn(false).first; // in again, from where it is
    EXPECT_GT(back, t);
    EXPECT_LT(back, 1.0f);
    for (int i = 0; i < 30; ++i)
        drawn(true);
    EXPECT_FLOAT_EQ(drawn(true).first, 0.0f);
}

// A Dialog leaves as v9's DialogSurfaceMotion: `open = false` is written back (onOpenChanged) at once, then it fades
// and shrinks out over durationGentle, drawn but inert (its actions take no click), its backdrop fading with it; then
// it is gone. Opened again while it leaves, it comes back from where it was.
TEST_F(FluentMotionTest, DialogExitsAtV9sDuration) {
    run(R"(
        s = state { open = true }
        closed, clicks = 0, 0
        root = Column { Dialog { title = "Leaving", open = bind(s, "open"),
                                 onOpenChanged = function() closed = closed + 1 end, Text { "Body" },
                                 actions = { Button { "OK", onClicked = function() clicks = clicks + 1 end } } } })");
    m_h.renderFrames("root", 30);
    const ImGuiWindow* dlg = activeWindow("Leaving");
    ASSERT_NE(dlg, nullptr);
    EXPECT_EQ(maxAlpha(*dlg), 255u);
    const ImU32 backdrop = dlg->DC.ModalDimBgColor;
    // The OK button: the last item, at the bottom right inside the 24dp padding.
    const ImVec2 ok{dlg->Pos.x + dlg->Size.x - dp(24) - dp(10), dlg->Pos.y + dlg->Size.y - dp(24) - dp(10)};
    m_h.click("root", ok.x, ok.y, 2);
    run("assert(clicks == 1, 'clicks ' .. clicks)");

    run(R"(ui.native.injectKey("Escape", true); ui.native.injectKey("Escape", false))");
    m_h.renderFrames("root", 3);
    run("assert(s.open == false and closed == 1, 'open ' .. tostring(s.open) .. ', closed ' .. closed)");
    dlg = activeWindow("Leaving");
    ASSERT_NE(dlg, nullptr); // still drawn
    const unsigned early = maxAlpha(*dlg);
    EXPECT_LT(early, 255u);
    EXPECT_GT(early, 0u);
    EXPECT_LT(dlg->DC.ModalDimBgColor >> 24, backdrop >> 24); // the backdrop fades too
    m_h.click("root", ok.x, ok.y, 2);                         // inert
    run("assert(clicks == 1, 'clicks ' .. clicks)");
    m_h.renderFrames("root", 2);
    dlg = activeWindow("Leaving");
    ASSERT_NE(dlg, nullptr);
    EXPECT_LT(maxAlpha(*dlg), early);

    // Opened again on the way out: back in from where it was, and it stays.
    run("s.open = true");
    m_h.renderFrames("root", 30);
    dlg = activeWindow("Leaving");
    ASSERT_NE(dlg, nullptr);
    EXPECT_EQ(maxAlpha(*dlg), 255u);
    EXPECT_EQ(dlg->DC.ModalDimBgColor >> 24, backdrop >> 24);

    // Closed from Lua: the same exit, gone after 250ms.
    run("s.open = false");
    m_h.renderFrames("root", 20);
    ASSERT_NE(activeWindow("Leaving"), nullptr);
    m_h.renderFrames("root", 8);
    EXPECT_EQ(activeWindow("Leaving"), nullptr);
    run("assert(closed == 1, 'closed ' .. closed)"); // a close from Lua is no close by the dialog
}
