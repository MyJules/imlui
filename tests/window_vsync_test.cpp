// window_vsync_test.cpp: when platform::SdlWindow pauses vsync for the frames it renders from inside an event poll
// (refreshDuringEvents): only for a live resize, which renders several, not for the single frame of a window shown
// again. On SDL_GPU each pause switches the present mode twice, and its Direct3D 12 and Vulkan drivers wait for the GPU
// and rebuild the swapchain for each. Opens a window with SDL_GPU: label `gl`.
#include <gtest/gtest.h>

import std;

import imlui.platform.sdl_window;
import imlui.test.window_events;

using imlui::platform::GraphicsApi;
using Window = imlui::platform::SdlWindow;
using namespace std::chrono_literals;

namespace {

class WindowVsyncTest : public ::testing::Test {
protected:
    void SetUp() override {
        ASSERT_TRUE(
            m_window.create({.title = "imlui window vsync test", .width = 300, .height = 200, .visible = false}));
        ASSERT_TRUE(m_window.open(GraphicsApi::Gpu));
        m_window.setRefreshCallback([this] {
            ++m_refreshes;
            frame();
        });
        m_window.show();
        settle();
    }

    void frame() {
        m_window.beginFrame();
        m_window.endFrame(0.2f, 0.3f, 0.4f);
    }

    /// Frames for a while, as an app's loop renders them: the events of the window shown (or hidden) come meanwhile.
    void settle() {
        const auto until = std::chrono::steady_clock::now() + 300ms;
        while (std::chrono::steady_clock::now() < until) {
            (void)m_window.waitEvents(0.01);
            frame();
        }
    }

    Window m_window;
    int m_refreshes = 0;
};

} // namespace

// Showing a window renders a frame from inside the poll (its first paint): vsync stays on for it, so the swapchain
// isn't rebuilt twice each time the window comes back.
TEST_F(WindowVsyncTest, ShowingTheWindowKeepsVsync) {
    const int pauses = m_window.vsyncPauses();
    const int refreshes = m_refreshes;
    for (int i = 0; i < 4; ++i) {
        imlui::test::setWindowShown(false);
        settle();
        imlui::test::setWindowShown(true);
        settle();
    }
    EXPECT_EQ(m_window.vsyncPauses(), pauses);
#if defined(_WIN32)
    EXPECT_GE(m_refreshes - refreshes, 4); // each show's first paint, from inside the poll (and any repaint DWM asks)
#else
    (void)refreshes; // elsewhere the first paint may come from the queue: no frame from inside the poll
#endif
}

// A live resize renders a frame for each step from inside the one poll: vsync is paused from the second on, once for
// the whole drag, and back when the poll returns.
TEST_F(WindowVsyncTest, ALiveResizePausesVsyncOnce) {
    if (!imlui::test::resizeInNextPoll(4)) GTEST_SKIP() << "no way to resize from inside a poll here";
    const int pauses = m_window.vsyncPauses();
    const int refreshes = m_refreshes;
    (void)m_window.waitEvents(0.1);
    EXPECT_EQ(m_refreshes - refreshes, 4); // a frame for each step: the content keeps up with the edge
    EXPECT_EQ(m_window.vsyncPauses(), pauses + 1);
    // A single step (a size the app sets, another monitor's scale): one frame, with vsync.
    ASSERT_TRUE(imlui::test::resizeInNextPoll(1));
    (void)m_window.waitEvents(0.1);
    EXPECT_EQ(m_refreshes - refreshes, 5);
    EXPECT_EQ(m_window.vsyncPauses(), pauses + 1);
}

// A frame rendered from inside the poll lays out in the window's new size: SDL says it before it has the safe area of
// that size, and the old one's made an inset of what the window grew by, an empty strip at its right in a live resize.
TEST_F(WindowVsyncTest, AGrowingWindowHasNoSafeAreaInsets) {
    std::vector<float> insets;
    m_window.setRefreshCallback([&] {
        insets.push_back(m_window.safeArea().right);
        frame();
    });
    if (!imlui::test::resizeInNextPoll(3)) GTEST_SKIP() << "no way to resize from inside a poll here";
    (void)m_window.waitEvents(0.1);
    EXPECT_EQ(insets, (std::vector<float>{0.0f, 0.0f, 0.0f}));
}
