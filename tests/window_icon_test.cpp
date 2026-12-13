// window_icon_test.cpp: the native window's icon on Windows (imlui.platform.window_icon, through platform::SdlWindow's
// setIcon). Every script load sets the icon, so it must not leave GDI and USER objects behind (Windows gives a process
// 10000 of each): SDL_SetWindowIcon leaks 3 GDI objects and 1 USER object a call. Opens a hidden window with a
// renderer: label `gl`. windows.h counts the objects and reads the icon back.
#include <gtest/gtest.h>

#if defined(_WIN32)
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>

import std;

import imlui;
import imlui.platform.sdl_window;

using imlui::platform::GraphicsApi;
using Window = imlui::platform::SdlWindow;

namespace {

using Pixel = std::array<std::uint8_t, 4>; ///< red, green, blue, alpha

class WindowIconTest : public ::testing::Test {
protected:
    void SetUp() override {
        const std::string title = std::format("imlui window icon test {}", GetCurrentProcessId());
        ASSERT_TRUE(m_window.create({.title = title, .width = 200, .height = 100, .visible = false}));
        ASSERT_TRUE(m_window.open(GraphicsApi::OpenGL));
        m_hwnd = FindWindowA(nullptr, title.c_str());
        ASSERT_NE(m_hwnd, nullptr);
    }

    /// Sets an icon of `size` x `size` pixels of one color.
    [[nodiscard]] bool setIcon(Pixel color, int size = 48) {
        std::vector<std::uint8_t> rgba;
        for (int i = 0; i < size * size; ++i)
            rgba.insert(rgba.end(), color.begin(), color.end());
        return m_window.setIcon(rgba, size, size);
    }

    /// The window's icon now: `which` is ICON_BIG or ICON_SMALL.
    [[nodiscard]] HICON icon(WPARAM which) const {
        return reinterpret_cast<HICON>(SendMessageW(m_hwnd, WM_GETICON, which, 0));
    }

    /// The GDI and USER objects the process holds.
    [[nodiscard]] static std::pair<int, int> objects() {
        GdiFlush();
        return {static_cast<int>(GetGuiResources(GetCurrentProcess(), GR_GDIOBJECTS)),
                static_cast<int>(GetGuiResources(GetCurrentProcess(), GR_USEROBJECTS))};
    }

    Window m_window;
    HWND m_hwnd = nullptr;
};

/// The size of `icon` and its middle pixel.
std::tuple<int, int, Pixel> read(HICON icon) {
    ICONINFO info{};
    if (!GetIconInfo(icon, &info)) return {};
    BITMAP bitmap{};
    GetObjectW(info.hbmColor, sizeof bitmap, &bitmap);
    BITMAPINFO format{};
    format.bmiHeader.biSize = sizeof format.bmiHeader;
    format.bmiHeader.biWidth = bitmap.bmWidth;
    format.bmiHeader.biHeight = -bitmap.bmHeight; // rows top to bottom
    format.bmiHeader.biPlanes = 1;
    format.bmiHeader.biBitCount = 32;
    format.bmiHeader.biCompression = BI_RGB;
    std::vector<std::uint8_t> bgra(static_cast<std::size_t>(bitmap.bmWidth) * static_cast<std::size_t>(bitmap.bmHeight) * 4);
    HDC screen = GetDC(nullptr);
    GetDIBits(screen, info.hbmColor, 0, static_cast<UINT>(bitmap.bmHeight), bgra.data(), &format, DIB_RGB_COLORS);
    ReleaseDC(nullptr, screen);
    DeleteObject(info.hbmColor);
    DeleteObject(info.hbmMask);
    if (bgra.empty()) return {};
    const std::size_t at = (static_cast<std::size_t>(bitmap.bmHeight / 2) * static_cast<std::size_t>(bitmap.bmWidth) +
                            static_cast<std::size_t>(bitmap.bmWidth / 2)) * 4;
    return {bitmap.bmWidth, bitmap.bmHeight, Pixel{bgra[at + 2], bgra[at + 1], bgra[at], bgra[at + 3]}};
}

/// The colors are the same but for the rounding of the OS's scaling.
bool sameColor(Pixel a, Pixel b) {
    return std::ranges::equal(a, b, [](int x, int y) { return std::abs(x - y) <= 1; });
}

} // namespace

TEST_F(WindowIconTest, ChangingItLeavesNoObjectsBehind) {
    const Pixel red{255, 0, 0, 255}, blue{0, 0, 255, 255};
    for (int i = 0; i < 10; ++i)
        ASSERT_TRUE(setIcon(i % 2 ? red : blue));
    const auto [gdi, user] = objects();
    for (int i = 0; i < 200; ++i)
        ASSERT_TRUE(setIcon(i % 2 ? red : blue));
    const auto [gdiAfter, userAfter] = objects();
    // A few may come from elsewhere in the process (the driver); a leak is 200 of them or more.
    EXPECT_LE(gdiAfter, gdi + 20);
    EXPECT_LE(userAfter, user + 20);
}

TEST_F(WindowIconTest, SetsTheBigAndTheSmallIcon) {
    const Pixel translucent{200, 100, 40, 128};
    ASSERT_TRUE(setIcon(translucent));
    for (const WPARAM which : {WPARAM{ICON_BIG}, WPARAM{ICON_SMALL}}) {
        ASSERT_NE(icon(which), nullptr);
        // As large as the system's icons, the alpha and the colors as they were.
        const auto [width, height, middle] = read(icon(which));
        EXPECT_EQ(width, GetSystemMetrics(SM_CXICON));
        EXPECT_EQ(height, GetSystemMetrics(SM_CYICON));
        EXPECT_TRUE(sameColor(middle, translucent)) << ::testing::PrintToString(middle);
    }
    // A size whose mask rows need padding, and one that isn't square.
    ASSERT_TRUE(setIcon({10, 20, 30, 255}, 33));
    EXPECT_TRUE(sameColor(std::get<2>(read(icon(ICON_BIG))), {10, 20, 30, 255}));
    EXPECT_TRUE(m_window.setIcon(std::vector<std::uint8_t>(17 * 5 * 4, 255), 17, 5));
    EXPECT_FALSE(m_window.setIcon(std::vector<std::uint8_t>(4), 2, 2)); // too few pixels
}

TEST_F(WindowIconTest, AnUnchangedIconIsNotMadeAgain) {
    ASSERT_TRUE(setIcon({255, 0, 0, 255}));
    HICON first = icon(ICON_BIG);
    ASSERT_TRUE(setIcon({255, 0, 0, 255}));
    EXPECT_EQ(icon(ICON_BIG), first);
    ASSERT_TRUE(setIcon({255, 0, 0, 255}, 32)); // the same bytes, fewer of them
    EXPECT_NE(icon(ICON_BIG), first);
}

TEST_F(WindowIconTest, IsFreedWithTheWindowAndSetAgainOnTheNext) {
    ASSERT_TRUE(setIcon({255, 0, 0, 255}));
    HICON old = icon(ICON_BIG);
    ICONINFO info{};
    ASSERT_TRUE(GetIconInfo(old, &info));
    DeleteObject(info.hbmColor);
    DeleteObject(info.hbmMask);
    m_window.destroy();
    EXPECT_FALSE(GetIconInfo(old, &info));

    // Before open(): kept for it. The same pixels as the last window's, which this one hasn't got.
    const std::string title = std::format("imlui window icon test {} again", GetCurrentProcessId());
    ASSERT_TRUE(m_window.create({.title = title, .width = 200, .height = 100, .visible = false}));
    ASSERT_TRUE(setIcon({255, 0, 0, 255}));
    ASSERT_TRUE(m_window.open(GraphicsApi::OpenGL));
    m_hwnd = FindWindowA(nullptr, title.c_str());
    ASSERT_NE(m_hwnd, nullptr);
    ASSERT_NE(icon(ICON_BIG), nullptr);
    EXPECT_TRUE(sameColor(std::get<2>(read(icon(ICON_BIG))), {255, 0, 0, 255}));
}

#endif
