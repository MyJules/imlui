// surface_claim_test.cpp: SDL_GPU's claim of a window whose surface goes at any moment (imlui.platform.surface_claim),
// on a stand-in for SDL and Android. It does with the surface what SDL 3.4.20's Vulkan driver does, so a surface
// destroyed twice, which ends an app on Android, is a failure here.
#include <gtest/gtest.h>

import std;

import imlui.platform.surface_claim;

using imlui::platform::SurfaceClaim;

namespace {

/// The window, its surfaces and what SDL_GPU does with them. The surface goes, and a new one comes, before the steps
/// asked for: between any two calls, as Android's other thread does it.
class FakeSdl {
public:
    /// Before step `goes` the window loses its surface, and before step `comes` it has another. SDL is told `late`
    /// steps after the surface went.
    FakeSdl(int goes, int comes, int late = 0) : m_goes{goes}, m_comes{comes}, m_late{late} {}

    SurfaceClaim::Calls calls() {
        return {.source = [this] { return step(), m_window; },
                .takesPictures = [this](void* source) { return step(), source == m_alive; },
                .claim = [this] { return claim(); },
                .release = [this] { release(); }};
    }

    /// SDL_WaitAndAcquireGPUSwapchainTexture(): whether there is an image.
    bool acquire() {
        step();
        EXPECT_TRUE(m_claimed);
        if (m_surfaceLost) { // makes a new surface: destroys the old one, and keeps its handle when there is no window
            destroySurface();
            step();
            if (!m_window || m_window != m_alive) return false;
            makeSurface();
            m_surfaceLost = false;
        }
        step();
        if (m_surfaceOf != m_alive) m_surfaceLost = true;
        return !m_surfaceLost;
    }
    /// SDL_SubmitGPUCommandBuffer(), which shows the image: SDL tells nobody when the surface went before.
    void submit(bool image) {
        step();
        if (!image) return;
        if (m_surfaceOf != m_alive)
            m_surfaceLost = true;
        else
            ++shown;
    }

    int shown = 0;
    int destroyedTwice = 0;
    int steps = 0;

private:
    void step() {
        ++steps;
        if (steps == m_goes) m_alive = nullptr;
        if (steps == m_goes + m_late) m_window = nullptr;
        if (steps == m_comes) m_window = m_alive = &m_windows.emplace_back();
    }
    bool claim() {
        step();
        EXPECT_FALSE(m_claimed);
        if (!m_window || m_window != m_alive) return false;
        makeSurface();
        step();
        if (m_surfaceOf != m_alive) return destroySurface(), false; // no swapchain on it
        m_surfaceLost = false;
        return m_claimed = true;
    }
    void release() {
        step();
        EXPECT_TRUE(m_claimed);
        destroySurface();
        m_claimed = false;
    }
    void makeSurface() {
        m_surfaceOf = m_window;
        m_surfaceThere = true;
    }
    void destroySurface() {
        if (!std::exchange(m_surfaceThere, false)) ++destroyedTwice;
    }

    int m_goes, m_comes, m_late;
    std::deque<char> m_windows{1};
    void* m_window = &m_windows.front(); ///< what SDL has as the window's
    void* m_alive = m_window;            ///< what still takes pictures
    void* m_surfaceOf = nullptr;
    bool m_surfaceThere = false; ///< the handle SDL has is a surface
    bool m_surfaceLost = false;  ///< SDL makes a new one at the next acquire()
    bool m_claimed = false;
};

/// The renderer's frame (GpuBackend::present()).
void frame(FakeSdl& sdl, SurfaceClaim& claim) {
    if (claim.lost()) claim.release();
    if (!claim.held() && !claim.take()) return;
    const bool image = sdl.acquire();
    sdl.submit(image);
    if (!image) claim.release();
}

} // namespace

TEST(SurfaceClaim, ASurfaceThatGoesAtAnyMomentIsDestroyedOnceAndTheNextOneShows) {
    constexpr int frames = 12;
    FakeSdl undisturbed{0, 0};
    SurfaceClaim whole{undisturbed.calls()};
    for (int i = 0; i < frames; ++i)
        frame(undisturbed, whole);
    ASSERT_EQ(undisturbed.shown, frames);
    for (int goes = 1; goes < undisturbed.steps / 2; ++goes)
        for (const auto [away, late] :
             std::views::cartesian_product(std::views::iota(1, 30), std::views::iota(0, 12))) {
            if (late >= away) continue;
            SCOPED_TRACE(std::format("gone before step {}, SDL told {} later, another {} later", goes, late, away));
            FakeSdl sdl{goes, goes + away, late};
            int shownAtLast = 0;
            {
                SurfaceClaim claim{sdl.calls()};
                for (int i = 0; i < 40; ++i) {
                    const int before = sdl.shown;
                    frame(sdl, claim);
                    shownAtLast = sdl.shown - before;
                }
                claim.release();
            }
            EXPECT_EQ(sdl.destroyedTwice, 0);
            EXPECT_EQ(shownAtLast, 1);
        }
}

TEST(SurfaceClaim, TheEndAfterASurfaceThatDoesNotComeBackDestroysItOnce) {
    for (int goes = 1; goes < 720; ++goes) {
        SCOPED_TRACE(goes);
        FakeSdl sdl{goes / 12, 0, goes % 12};
        SurfaceClaim claim{sdl.calls()};
        for (int i = 0; i < 20; ++i)
            frame(sdl, claim);
        claim.release();
        claim.release(); // nothing is held any more
        EXPECT_EQ(sdl.destroyedTwice, 0);
        EXPECT_FALSE(claim.held());
    }
}

/// The stand-in is worth something: without the look before each frame, as imlui did it, it finds the crash.
TEST(SurfaceClaim, TheFakeDestroysASurfaceTwiceWhenAskedForAnotherImage) {
    FakeSdl sdl{6, 0};
    SurfaceClaim claim{sdl.calls()};
    ASSERT_TRUE(claim.take());
    for (int i = 0; i < 4; ++i)
        sdl.submit(sdl.acquire());
    claim.release();
    EXPECT_GT(sdl.destroyedTwice, 0);
}
