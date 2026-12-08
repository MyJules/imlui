// window_recovery_test.cpp: what platform::Window keeps when its lost renderer starts again (simulateDeviceLoss): how
// many tries it has left. The smoke tests (smoke.device_*) have the whole app. Opens a hidden window with a renderer: label `gl`.
#include <gtest/gtest.h>

import std;

import imgui;
import imlui.platform.window;

using imlui::platform::GraphicsApi;
using imlui::platform::Window;
using namespace std::chrono_literals;

namespace {

class WindowRecoveryTest : public ::testing::Test {
protected:
    void SetUp() override {
        ASSERT_TRUE(
            m_window.create({.title = "imlui window recovery test", .width = 200, .height = 100, .visible = false}));
        ASSERT_TRUE(m_window.open(GraphicsApi::OpenGL));
        frame();
        frame();
    }

    void frame() {
        m_window.pollEvents();
        m_window.beginFrame();
        m_window.endFrame(0.0f, 0.0f, 0.0f);
    }

    /// Waits until the renderer runs again, or the window gives up.
    void waitForRenderer() {
        const auto deadline = std::chrono::steady_clock::now() + 30s;
        while (m_window.background() && !m_window.shouldClose() && std::chrono::steady_clock::now() < deadline)
            (void)m_window.waitEvents(0.05);
    }

    Window m_window;
};

} // namespace

// Phones take the context each time the app leaves the screen: any number of short visits is no loss at once after a
// start. The eighth closed the app.
TEST_F(WindowRecoveryTest, EachVisitOfAPhonesAppStartsTheCountAgain) {
    for (int visit = 0; visit < Window::maxRecoveries + 3; ++visit) {
        m_window.simulateLifecycle(Window::Lifecycle::Background);
        m_window.simulateLifecycle(Window::Lifecycle::Foreground);
        m_window.simulateDeviceLoss();
        waitForRenderer();
        ASSERT_FALSE(m_window.shouldClose()) << "visit " << visit;
        frame();
    }
}

// An app that draws nothing for a while after its renderer started again has recovered too: the next loss starts from
// zero, with the short pauses. It went on counting, as only a frame looked at the time.
TEST_F(WindowRecoveryTest, AnIdleAppRecoversToo) {
    m_window.simulateDeviceLoss(3); // back at the fourth try
    waitForRenderer();
    ASSERT_FALSE(m_window.background());
    frame();
    std::this_thread::sleep_for(10100ms);
    m_window.simulateDeviceLoss(1);
    const auto lost = std::chrono::steady_clock::now();
    waitForRenderer();
    ASSERT_FALSE(m_window.background());
    EXPECT_LT(std::chrono::steady_clock::now() - lost,
              2s); // the pause after the first try: 0.25 s; after the fifth: 4 s
}

// A renderer lost again as soon as it draws, each time: the window gives up.
TEST_F(WindowRecoveryTest, LostAtOnceEachTimeGivesUp) {
    int losses = 0;
    for (; losses <= Window::maxRecoveries && !m_window.shouldClose(); ++losses) {
        m_window.simulateDeviceLoss();
        waitForRenderer();
        if (!m_window.shouldClose()) frame();
    }
    EXPECT_TRUE(m_window.shouldClose());
    EXPECT_EQ(losses, Window::maxRecoveries + 1);
}
