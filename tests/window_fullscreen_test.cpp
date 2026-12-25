// window_fullscreen_test.cpp: fullscreen on Windows, a window without its frame over the whole display
// (imlui.platform.windowed_fullscreen, through platform::SdlWindow), and a window that takes no focus
// (Window::Config::activate). Opens windows, without the focus and over the display for a moment each: label `gl`.
// windows.h reads back what the window became.
#include <gtest/gtest.h>

#if defined(_WIN32)
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>

import std;

import imlui.platform.sdl_window;

using imlui::platform::GraphicsApi;
using imlui::platform::graphicsApiName;
using Window = imlui::platform::SdlWindow;

namespace {

/// By the renderer, and with the OS's title bar (true) and without.
class WindowFullscreenTest : public ::testing::TestWithParam<std::tuple<GraphicsApi, bool>> {
protected:
    void SetUp() override {
        const std::string title = std::format("imlui window fullscreen test {}", GetCurrentProcessId());
        ASSERT_TRUE(
            m_window.create({.title = title, .width = 300, .height = 200, .visible = false, .activate = false}));
        m_window.setTitleBar(framed());
        ASSERT_TRUE(m_window.open(renderer()));
        if (m_window.rendererInfo()->api != renderer()) GTEST_SKIP() << "no " << graphicsApiName(renderer());
        m_hwnd = FindWindowA(nullptr, title.c_str());
        ASSERT_NE(m_hwnd, nullptr);
        m_window.center();
    }

    [[nodiscard]] static GraphicsApi renderer() { return std::get<0>(GetParam()); }
    [[nodiscard]] static bool framed() { return std::get<1>(GetParam()); }

    void show() {
        m_window.show();
        frame();
    }
    /// The events so far, and a frame.
    void frame() {
        (void)m_window.waitEvents(0.0);
        EXPECT_NE(GetForegroundWindow(), m_hwnd);
        if (m_someoneActive) EXPECT_NE(GetForegroundWindow(), nullptr); // nor taken from the user's window alone
        m_window.beginFrame();
        m_window.endFrame(0.2f, 0.3f, 0.4f);
    }

    [[nodiscard]] RECT rect() const {
        RECT rect{};
        GetWindowRect(m_hwnd, &rect);
        return rect;
    }
    [[nodiscard]] RECT display() const {
        MONITORINFO info{};
        info.cbSize = sizeof info;
        GetMonitorInfoW(MonitorFromWindow(m_hwnd, MONITOR_DEFAULTTONEAREST), &info);
        return info.rcMonitor;
    }
    [[nodiscard]] LONG frameStyle() const {
        return GetWindowLongW(m_hwnd, GWL_STYLE) & (WS_CAPTION | WS_THICKFRAME | WS_SYSMENU | WS_MAXIMIZEBOX);
    }

    void expectCovers() const {
        const RECT all = display(), window = rect();
        RECT content{};
        GetClientRect(m_hwnd, &content);
        EXPECT_EQ(std::tuple(window.left, window.top, window.right, window.bottom),
                  std::tuple(all.left, all.top, all.right, all.bottom));
        EXPECT_EQ(std::pair(content.right, content.bottom),
                  std::pair(window.right - window.left, window.bottom - window.top)); // no frame
        EXPECT_EQ(m_window.size(), std::pair(static_cast<int>(content.right), static_cast<int>(content.bottom)));
        EXPECT_EQ(frameStyle(), 0);
        EXPECT_TRUE(m_window.fullscreen());
        EXPECT_FALSE(m_window.maximized());
    }

    Window m_window;
    HWND m_hwnd = nullptr;
    const bool m_someoneActive = GetForegroundWindow() != nullptr; ///< not in a locked session
};

} // namespace

TEST_P(WindowFullscreenTest, CoversTheDisplayAndComesBack) {
    show();
    const RECT before = rect();
    const LONG style = frameStyle();
    const auto size = m_window.size();
    m_window.setFullscreen(true);
    frame();
    expectCovers();
    m_window.keepInWorkArea(); // the Engine does it for a new size: not to this one
    SetWindowPos(m_hwnd, nullptr, 40, 40, 300, 200, SWP_NOZORDER | SWP_NOACTIVATE);
    frame();
    expectCovers();
    m_window.setFullscreen(false);
    frame();
    const RECT after = rect();
    EXPECT_TRUE(EqualRect(&before, &after));
    EXPECT_EQ(frameStyle(), style);
    EXPECT_EQ(m_window.size(), size);
    EXPECT_FALSE(m_window.fullscreen());
}

TEST_P(WindowFullscreenTest, AMaximizedWindowIsMaximizedAgain) {
    show();
    const RECT normal = rect();
    m_window.maximize();
    frame();
    ASSERT_TRUE(m_window.maximized());
    const RECT maximized = rect();
    m_window.setFullscreen(true);
    frame();
    expectCovers();
    m_window.setFullscreen(false);
    frame();
    EXPECT_TRUE(m_window.maximized());
    RECT after = rect();
    EXPECT_TRUE(EqualRect(&maximized, &after));
    m_window.restore();
    frame();
    after = rect();
    EXPECT_TRUE(EqualRect(&normal, &after));
}

TEST_P(WindowFullscreenTest, ASizeSetMeanwhileIsTheOneItComesBackTo) {
    show();
    m_window.setFullscreen(true);
    m_window.setSize(420, 260);
    frame();
    expectCovers();
    m_window.setFullscreen(false);
    frame();
    EXPECT_EQ(m_window.size(), std::pair(420, 260));
}

TEST_P(WindowFullscreenTest, MaximizedMeanwhileItComesBackMaximized) {
    show();
    m_window.setFullscreen(true);
    m_window.maximize();
    frame();
    expectCovers();
    m_window.setFullscreen(false);
    frame();
    EXPECT_TRUE(m_window.maximized());
}

TEST_P(WindowFullscreenTest, MinimizedAndBackItStillCovers) {
    show();
    m_window.setFullscreen(true);
    frame();
    ShowWindow(m_hwnd, SW_SHOWMINNOACTIVE);
    (void)m_window.waitEvents(0.0);
    EXPECT_TRUE(m_window.minimized());
    ShowWindow(m_hwnd, SW_SHOWNOACTIVATE);
    frame();
    expectCovers();
}

// A window without a title bar keeps the styles Windows animates, snaps and shows the system menu by
// (SdlWindow::openWith): ImGui's backend has SDL set others from the window's first change of state on.
TEST_P(WindowFullscreenTest, MinimizedAndBackItKeepsItsStyles) {
    show();
    const RECT before = rect();
    const LONG style = frameStyle();
    EXPECT_EQ(style, WS_CAPTION | WS_THICKFRAME | WS_SYSMENU | WS_MAXIMIZEBOX);
    ShowWindow(m_hwnd, SW_SHOWMINNOACTIVE);
    (void)m_window.waitEvents(0.0);
    EXPECT_TRUE(m_window.minimized());
    EXPECT_EQ(frameStyle(), style);
    ShowWindow(m_hwnd, SW_SHOWNOACTIVATE);
    frame();
    EXPECT_EQ(frameStyle(), style);
    m_window.maximize();
    frame();
    EXPECT_EQ(frameStyle(), style);
    m_window.restore();
    frame();
    EXPECT_EQ(frameStyle(), style);
    const RECT after = rect();
    EXPECT_TRUE(EqualRect(&before, &after));
}

// A script may write window.fullscreen from a timer while the window is minimized.
TEST_P(WindowFullscreenTest, ChangedWhileMinimizedItShowsOnceItIsBack) {
    show();
    const RECT before = rect();
    const LONG style = frameStyle();
    const auto setMinimized = [this](bool fullscreen) {
        ShowWindow(m_hwnd, SW_SHOWMINNOACTIVE);
        (void)m_window.waitEvents(0.0);
        m_window.setFullscreen(fullscreen);
        (void)m_window.waitEvents(0.0);
        EXPECT_TRUE(m_window.minimized());
    };
    const auto bringBack = [this] {
        ShowWindow(m_hwnd, SW_SHOWNOACTIVATE);
        frame();
    };
    setMinimized(true);
    bringBack();
    expectCovers();
    setMinimized(false);
    bringBack();
    const RECT after = rect();
    EXPECT_TRUE(EqualRect(&before, &after));
    EXPECT_EQ(frameStyle(), style);

    m_window.maximize();
    frame();
    m_window.setFullscreen(true);
    setMinimized(false);
    // Read, not brought back: Windows activates a window it maximizes from minimized.
    WINDOWPLACEMENT placement{};
    placement.length = sizeof placement;
    GetWindowPlacement(m_hwnd, &placement);
    EXPECT_NE(placement.flags & WPF_RESTORETOMAXIMIZED, 0u);
}

// ApplicationWindow { maximized = true, fullscreen = true } of a host that shows its window later.
TEST_P(WindowFullscreenTest, AskedForWhileHiddenItComesWithTheWindow) {
    m_window.maximize();
    m_window.setFullscreen(true);
    EXPECT_TRUE(m_window.fullscreen());
    EXPECT_FALSE(IsWindowVisible(m_hwnd));
    show();
    expectCovers();
    m_window.setFullscreen(false);
    frame();
    EXPECT_TRUE(m_window.maximized());
}

INSTANTIATE_TEST_SUITE_P(Renderers, WindowFullscreenTest,
                         ::testing::Combine(::testing::Values(GraphicsApi::OpenGL, GraphicsApi::Direct3D12),
                                            ::testing::Bool()),
                         [](const auto& info) {
                             return std::format("{}{}", graphicsApiName(std::get<0>(info.param)),
                                                std::get<1>(info.param) ? "Framed" : "Frameless");
                         });

#endif
