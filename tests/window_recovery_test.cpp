// window_recovery_test.cpp: what platform::SdlWindow keeps when its lost renderer starts again (simulateDeviceLoss): how
// many tries it has left, the keyboard of the field being edited, and no button or key held that was released
// meanwhile. The smoke tests (smoke.device_*) have the whole app. Opens a hidden window with a renderer: label `gl`.
#include <gtest/gtest.h>

import std;

import imgui;
import imlui.platform.sdl_window;
import imlui.test.window_events;
import imlui.widgets.text_editor;

using imlui::platform::GraphicsApi;
using Window = imlui::platform::SdlWindow;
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

    /// A frame with a text field when `field`: it has the keyboard focus.
    void frame(bool field = false) {
        m_window.pollEvents();
        m_window.beginFrame();
        if (field) {
            ImGui::Begin("window");
            if (ImGui::GetActiveID() == 0) ImGui::SetKeyboardFocusHere();
            imlui::widgets::textEditor("field", m_text, 0.0f);
            ImGui::End();
        }
        m_window.endFrame(0.0f, 0.0f, 0.0f);
    }

    /// Waits until the renderer runs again, or the window gives up.
    void waitForRenderer() {
        const auto deadline = std::chrono::steady_clock::now() + 30s;
        while (m_window.background() && !m_window.shouldClose() && std::chrono::steady_clock::now() < deadline)
            (void)m_window.waitEvents(0.05);
    }

    Window m_window;
    std::string m_text; ///< the field's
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

// The new ImGui backend knows nothing of the field being edited, and ImGui only tells it of changes: it is told again.
TEST_F(WindowRecoveryTest, AFieldBeingEditedKeepsItsKeyboard) {
    for (int i = 0; i < 4; ++i)
        frame(true);
    ASSERT_TRUE(ImGui::GetIO().WantTextInput);
    m_window.simulateDeviceLoss();
    ASSERT_FALSE(m_window.background());
    imlui::test::watchTextInput();
    frame(true);
    EXPECT_EQ(imlui::test::textInputCalls().calls, 1);
    EXPECT_TRUE(imlui::test::textInputCalls().wanted);
    frame(true);
    EXPECT_EQ(imlui::test::textInputCalls().calls, 1); // once
}

// The field loses the focus after the loss: the text input stops, though the new backend didn't start it.
TEST_F(WindowRecoveryTest, AFieldLeftAfterTheLossStopsTheTextInput) {
    for (int i = 0; i < 4; ++i)
        frame(true);
    if (!imlui::test::textInputActive()) imlui::test::startTextInput(); // a window in the background: not the field's
    m_window.simulateDeviceLoss();
    ASSERT_FALSE(m_window.background());
    EXPECT_TRUE(imlui::test::textInputActive());
    frame(); // the field is gone
    frame();
    EXPECT_FALSE(imlui::test::textInputActive());
}

// No backend takes the events of a pause between two tries: what is released in one isn't held for good.
TEST_F(WindowRecoveryTest, NothingStaysHeldAfterAPause) {
    imlui::test::pushMouseButton(true, 20.0f, 20.0f);
    imlui::test::pushKeyA(true);
    for (int i = 0; i < 4; ++i)
        frame();
    ASSERT_TRUE(ImGui::IsMouseDown(0));
    ASSERT_TRUE(ImGui::IsKeyDown(ImGuiKey_A));
    m_window.simulateDeviceLoss(1);
    ASSERT_TRUE(m_window.background());
    imlui::test::pushMouseButton(false, 20.0f, 20.0f);
    imlui::test::pushKeyA(false);
    waitForRenderer();
    ASSERT_FALSE(m_window.background());
    frame();
    EXPECT_FALSE(ImGui::IsMouseDown(0));
    EXPECT_FALSE(ImGui::IsKeyDown(ImGuiKey_A));
    // And the next press counts.
    imlui::test::pushMouseButton(true, 30.0f, 20.0f);
    for (int i = 0; i < 3; ++i)
        frame();
    EXPECT_TRUE(ImGui::IsMouseDown(0));
}

namespace {

/// How often the renderer of a window with `api` starts again when its app leaves the screen and comes back, and SDL
/// says that the context was made again. Nothing when no such window opens.
std::optional<int> restartsOfAReturn(GraphicsApi api) {
    Window window;
    if (!window.create({.title = "imlui window return test", .width = 200, .height = 100, .visible = false}) ||
        !window.open(api) || window.rendererInfo()->fallback)
        return std::nullopt;
    int restarts = 0;
    window.setRendererResetCallback([&] { ++restarts; });
    const auto frame = [&] {
        window.pollEvents();
        window.beginFrame();
        window.endFrame(0.0f, 0.0f, 0.0f);
    };
    frame();
    window.simulateLifecycle(Window::Lifecycle::Background);
    window.simulateLifecycle(Window::Lifecycle::Foreground);
    imlui::test::pushContextReset();
    frame();
    frame();
    EXPECT_FALSE(window.background());
    return restarts;
}

} // namespace

// SDL says it at every return on Android, also of a window that has no OpenGL context. SDL_GPU's device is fine then,
// and its whole renderer started again each time, with every image and glyph.
TEST(WindowReturnTest, AnSdlGpuRendererGoesOn) {
    const std::optional<int> restarts = restartsOfAReturn(GraphicsApi::Gpu);
    if (!restarts) GTEST_SKIP() << "no SDL_GPU device";
    EXPECT_EQ(*restarts, 0);
}

// The new context has none of the renderer's textures and buffers.
TEST(WindowReturnTest, AnOpenGLRendererStartsAgain) {
    const std::optional<int> restarts = restartsOfAReturn(GraphicsApi::OpenGL);
    ASSERT_TRUE(restarts);
    EXPECT_EQ(*restarts, 1);
}

// The first frame on Android's new surface can be lost with OpenGL ES, and a page that doesn't move draws no other by
// itself: it stayed black. One more, and then the app rests.
TEST(WindowReturnTest, AStillPageOfOpenGLIsDrawnOnceMore) {
    Window window;
    ASSERT_TRUE(window.create({.title = "imlui window return test", .width = 200, .height = 100, .visible = false}));
    ASSERT_TRUE(window.open(GraphicsApi::OpenGL));
    const auto frame = [&] {
        window.beginFrame();
        window.endFrame(0.0f, 0.0f, 0.0f);
    };
    for (int i = 0; i < 3; ++i) { // the new window's own events
        (void)window.waitEvents(0.05);
        frame();
    }
    ASSERT_EQ(window.waitEvents(0.0), Window::Received::Nothing);
    window.simulateLifecycle(Window::Lifecycle::Background);
    window.simulateLifecycle(Window::Lifecycle::Foreground);
    EXPECT_EQ(window.waitEvents(0.0), Window::Received::Input);
    frame();
    EXPECT_EQ(window.waitEvents(0.0), Window::Received::Input);
    frame();
    EXPECT_EQ(window.waitEvents(0.0), Window::Received::Nothing);
}
