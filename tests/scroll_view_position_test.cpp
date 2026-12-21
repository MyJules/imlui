// A ScrollView's scroll position from a script and its scrollbars: the two-way contentX / contentY (dp) following the
// scroll and setting it, scrollTo / scrollToTop / scrollToBottom, clamping, a position set together with a zoom (it
// waits for the content), a position stopping a fling, a ListView's positionViewAtIndex and scrollTo replacing each
// other, and the horizontal scrollbar shown only while the content is wider than the view (never for elements that
// fill the width).
#include <gtest/gtest.h>

import std;

import imgui;
import imlui.lua.errors;
import imlui.theme.dpi;
import imlui.theme.theme;
import imlui.ui.elements.scroll_view;
import imlui.runtime.frame_request;
import imlui.input.pointer_input;
import imlui.runtime.touch_scroll;
import imlui.runtime.clock;
import imlui.controls;
import imlui.ui.scroll_indicator;
import imlui.test.headless_frame;

using namespace imlui;

namespace {

class ScrollPositionTest : public ::testing::Test {
protected:
    void SetUp() override {
        pointer::reset();
        touch::reset();
    }
    void TearDown() override {
        pointer::reset();
        touch::reset();
        setZoom(1.0f); // a test that zooms the app and failed half way
    }

    void run(const std::string& code) { ASSERT_EQ(m_h.run(code), "") << code; }
    void check(const std::string& condition) {
        ASSERT_EQ(m_h.run("assert(" + condition + ", 'failed: ' .. [[" + condition + "]])"), "");
    }
    void frames(int n = 1) { m_h.renderFrames("root", n); }
    [[nodiscard]] ScrollView& view(const char* id = "view") {
        ScrollView* v = m_h.instance<ScrollView>(id);
        EXPECT_NE(v, nullptr) << id;
        return *v;
    }
    /// The ScrollView's child window (the only one in these tests).
    [[nodiscard]] static ImGuiWindow* scrollWindow() {
        for (ImGuiWindow* w : ImGui::GetCurrentContext()->Windows)
            if ((w->Flags & ImGuiWindowFlags_ChildWindow) && w->Active &&
                std::string_view{w->Name}.find("##scroll") != std::string_view::npos &&
                std::string_view{w->Name}.find("##viewOverlay") == std::string_view::npos)
                return w;
        return nullptr;
    }
    test::HeadlessFrame m_h{test::HeadlessFrame::Options{.builtins = true}};
};

/// A ScrollView 200 x 300 over 300 x 1000dp, its position bound to s.x / s.y.
constexpr std::string_view tall = R"(
    s = state { x = 0, y = 0, changes = 0 }
    root = ScrollView { id = "view", width = 300, height = 200, spacing = 0,
                        contentX = bind(s, "x"), contentY = bind(s, "y"),
                        onContentYChanged = function() s.changes = s.changes + 1 end,
        Column { spacing = 0, Spacer { width = 100, height = 1000 } } })";

} // namespace

// The wheel scrolls the view and contentY follows it (bind writes s.y), in dp; told once per change.
TEST_F(ScrollPositionTest, ContentYFollowsTheScroll) {
    run(std::string{tall});
    frames(3);
    check("s.y == 0 and s.changes == 0");
    run("native.injectMouse(100, 100)");
    frames();
    run("native.injectMouse(100, 100, nil, -2)"); // two notches down
    frames(3);
    const float y = view().scroll().y;
    EXPECT_GT(y, 0.0f);
    check(std::format("math.abs(s.y - {}) < 1e-4", y / dp(1.0f)));
    check("s.changes == 1");
    EXPECT_TRUE(luaui::errors().empty());
}

// The same scroll is other dp after the app's zoom (or the DPI) changes: contentX/contentY are told the new values
// (they kept the old ones while the pixels didn't move).
TEST_F(ScrollPositionTest, ContentYFollowsAScaleChange) {
    run(R"(
        s = state { x = 0, y = 0 }
        root = ScrollView { id = "view", width = 300, height = 200, spacing = 0,
                            contentX = bind(s, "x"), contentY = bind(s, "y"),
            Column { spacing = 0, Spacer { width = 1000, height = 1000 } } })");
    frames(3);
    run("s.x = 100; s.y = 120");
    frames(4);
    check("s.x == 100 and s.y == 120");
    for (const float zoom : {2.0f, 1.25f, 1.0f}) {
        setZoom(zoom);
        reapplyTheme();
        frames(4);
        const ImVec2 px = view().scroll();
        EXPECT_GT(px.y, 0.0f);
        check(std::format("math.abs(s.x - {}) < 1e-3", px.x / dp(1.0f)));
        check(std::format("math.abs(s.y - {}) < 1e-3", px.y / dp(1.0f)));
    }
    EXPECT_TRUE(luaui::errors().empty());
}

// Setting contentY (through the bound state, or the prop itself) scrolls there on the next frame; past the end it is
// clamped, and the clamped position is written back; a negative one is 0, NaN is ignored.
TEST_F(ScrollPositionTest, SettingContentYScrollsClamped) {
    run(std::string{tall});
    frames(3);
    run("s.y = 120");
    frames(2);
    EXPECT_FLOAT_EQ(view().scroll().y, std::round(dp(120.0f)));
    check("s.y == 120");
    // Past the end (1000 - 200): at the end once it settled, and s.y says so.
    run("s.y = 5000");
    frames(6);
    const float max = view().scroll().y;
    EXPECT_NEAR(max, dp(800.0f), 1.0f);
    check(std::format("math.abs(s.y - {}) < 1e-4", max / dp(1.0f)));
    frames(2);
    EXPECT_FALSE(frameRequested()); // settled: the bound value agrees, nothing is asked again
    run("s.y = 300.25"); // a fraction of a pixel isn't a change to ask again for either
    frames(3);
    EXPECT_FLOAT_EQ(view().scroll().y, std::round(dp(300.25f)));
    check("s.y == 300.25");
    EXPECT_FALSE(frameRequested());
    run("s.y = -50");
    frames(2);
    EXPECT_FLOAT_EQ(view().scroll().y, 0.0f);
    check("s.y == 0");
    run("s.y = 0/0");
    frames(2);
    EXPECT_FLOAT_EQ(view().scroll().y, 0.0f);
    // Without a binding: the prop itself.
    run(R"(root = ScrollView { id = "plain", height = 200, spacing = 0, Spacer { height = 1000 } })");
    frames(2);
    run("plain.contentY = 300");
    frames(2);
    EXPECT_FLOAT_EQ(view("plain").scroll().y, std::round(dp(300.0f)));
    check("plain.contentY == 300");
    EXPECT_TRUE(luaui::errors().empty());
}

// scrollTo (nil keeps an axis), scrollToTop, scrollToBottom; they work before the first render too.
TEST_F(ScrollPositionTest, ScrollMethods) {
    run(R"(
        root = ScrollView { id = "view", width = 200, height = 200, spacing = 0,
            Column { spacing = 0, Spacer { width = 700, height = 1000 } } }
        view:scrollTo(nil, 100))");
    frames(6); // never rendered: lands once the content is known
    EXPECT_FLOAT_EQ(view().scroll().y, std::round(dp(100.0f)));
    EXPECT_FLOAT_EQ(view().scroll().x, 0.0f);
    run("view:scrollTo(50)");
    frames(2);
    EXPECT_FLOAT_EQ(view().scroll().x, std::round(dp(50.0f)));
    EXPECT_FLOAT_EQ(view().scroll().y, std::round(dp(100.0f)));
    check("view.contentX == 50 and view.contentY == 100");
    run("view:scrollToBottom()");
    frames(6);
    const ImGuiWindow* w = scrollWindow();
    ASSERT_NE(w, nullptr);
    EXPECT_FLOAT_EQ(view().scroll().y, w->ScrollMax.y);
    EXPECT_FLOAT_EQ(view().scroll().x, std::round(dp(50.0f)));
    check(std::format("math.abs(view.contentY - {}) < 1e-4", w->ScrollMax.y / dp(1.0f)));
    run("view:scrollToTop()");
    frames(2);
    EXPECT_FLOAT_EQ(view().scroll().x, 0.0f);
    EXPECT_FLOAT_EQ(view().scroll().y, 0.0f);
    check("view.contentX == 0 and view.contentY == 0");
    EXPECT_TRUE(luaui::errors().empty());
}

// A zoom and a position set together: the position is past last frame's range, and lands once the content grew.
TEST_F(ScrollPositionTest, PositionWithAZoomWaitsForTheContent) {
    run(R"(
        s = state { zoom = 1 }
        root = ScrollView { id = "view", width = 300, height = 300, spacing = 0, zoomable = true,
                            zoom = bind(s, "zoom"), maxZoom = 3,
            Column { spacing = 0, Spacer { width = 100, height = function() return 1000 * s.zoom end } } })");
    frames(3);
    run("s.zoom = 2; view:scrollTo(nil, 1500)"); // the range was 700, it is 1700 at zoom 2
    frames(6);
    EXPECT_FLOAT_EQ(view().scroll().y, std::round(dp(1500.0f)));
    check("view.contentY == 1500");
    EXPECT_TRUE(luaui::errors().empty());
}

// A position set while the view flings stops the fling there.
TEST_F(ScrollPositionTest, SettingThePositionStopsAFling) {
    run(std::string{tall});
    frames(3);
    run("native.injectTouch(1, 'down', 100, 180)");
    frames(2);
    for (int i = 1; i <= 6; ++i) {
        run(std::format("native.injectTouch(1, 'move', 100, {})", 180 - 20 * i));
        frames();
    }
    run("native.injectTouch(1, 'up', 100, 60)");
    frames();
    ASSERT_TRUE(touch::scrolling()); // flinging
    run("view:scrollTo(nil, 10)");
    frames(3);
    EXPECT_FALSE(touch::scrolling());
    EXPECT_FLOAT_EQ(view().scroll().y, std::round(dp(10.0f)));
    frames(10);
    EXPECT_FLOAT_EQ(view().scroll().y, std::round(dp(10.0f))); // nothing moves it on
    check("s.y == 10");
    EXPECT_TRUE(luaui::errors().empty());
}

// On a ListView the last of positionViewAtIndex and scrollTo wins.
TEST_F(ScrollPositionTest, ListViewPositionAndScrollToReplaceEachOther) {
    run(R"(
        root = ListView { id = "view", height = 200, spacing = 0, itemHeight = 20, model = 200,
            delegate = function(i) return Spacer { height = 20 } end })");
    frames(3);
    run("view:positionViewAtIndex(100); view:scrollTo(nil, 40)");
    frames(8);
    EXPECT_FLOAT_EQ(view().scroll().y, std::round(dp(40.0f)));
    run("view:scrollTo(nil, 40); view:positionViewAtIndex(51)");
    frames(8);
    EXPECT_NEAR(view().scroll().y, dp(1000.0f), 1.0f); // item 51's top
    check("math.abs(view.contentY - 1000) < 1");
    EXPECT_TRUE(luaui::errors().empty());
}

// Content wider than the view shows a horizontal scrollbar, and only then; a vertical scrollbar appearing doesn't
// leave one behind.
TEST_F(ScrollPositionTest, HorizontalScrollbarOnlyForWideContent) {
    run(R"(
        s = state { w = 100, h = 100 }
        root = ScrollView { id = "view", width = 300, height = 200, spacing = 0,
            Column { spacing = 0, Spacer { width = function() return s.w end, height = function() return s.h end },
                     Text { "fills" }, Spacer { height = 1 } } })");
    frames(3);
    ImGuiWindow* w = scrollWindow();
    ASSERT_NE(w, nullptr);
    EXPECT_FALSE(w->ScrollbarX);
    EXPECT_FALSE(w->ScrollbarY);
    // Taller: a vertical scrollbar, and no horizontal one once it settled (on the frames it asks for).
    run("s.h = 1000");
    for (int i = 0; i < 10 && frameRequested(); ++i)
        frames();
    frames(2);
    w = scrollWindow();
    EXPECT_TRUE(w->ScrollbarY);
    EXPECT_FALSE(w->ScrollbarX);
    // Wider: a horizontal one, and it scrolls sideways.
    run("s.w = 900");
    frames(3);
    w = scrollWindow();
    EXPECT_TRUE(w->ScrollbarX);
    EXPECT_GT(w->ScrollMax.x, 0.0f);
    run("view:scrollTo(200)");
    frames(2);
    EXPECT_FLOAT_EQ(view().scroll().x, std::round(dp(200.0f)));
    // Narrow again: gone.
    run("s.w = 100");
    frames(3);
    w = scrollWindow();
    EXPECT_FALSE(w->ScrollbarX);
    EXPECT_FLOAT_EQ(view().scroll().x, 0.0f);
    EXPECT_TRUE(luaui::errors().empty());
}

// Content that fills the width never shows a horizontal scrollbar, not for the one frame it is still as wide as the
// room before: a tall page's first frames (the vertical scrollbar takes some), or the view getting narrower.
TEST_F(ScrollPositionTest, NoHorizontalScrollbarWhileTheRoomShrinks) {
    run(R"(
        s = state { view = 300, w = 0 }
        root = ScrollView { id = "view", width = function() return s.view end, height = 200, spacing = 0,
            Card { width = "fill", Text { "fills" } },
            Spacer { width = function() return s.w end, height = 1000 } })");
    const auto shown = [&] {
        frames();
        const ImGuiWindow* w = scrollWindow();
        return w && w->ScrollbarX;
    };
    for (int i = 0; i < 6; ++i)
        EXPECT_FALSE(shown()) << "frame " << i;
    EXPECT_TRUE(scrollWindow()->ScrollbarY);
    for (int width = 290; width >= 200; width -= 10) {
        run(std::format("s.view = {}", width));
        EXPECT_FALSE(shown()) << width;
    }
    // Content that doesn't fit the narrower view still gets one, on the frames the view asks for.
    run("s.w = 180");
    frames(3);
    EXPECT_FALSE(shown());
    run("s.view = 150");
    frames();
    EXPECT_TRUE(frameRequested());
    EXPECT_TRUE(shown());
    EXPECT_TRUE(shown());
    EXPECT_TRUE(luaui::errors().empty());
}

// Elements that fill the width inside a ScrollView keep its content within the view: no horizontal scrollbar, at any
// padding, directly in the view or in a filling Column, under either design, also once the view got narrower and a
// vertical scrollbar appeared. (A labeled Divider didn't: ImGui's SeparatorText reaches the window's work rect, which
// a window that may scroll sideways keeps as wide as last frame's content, so content once that wide stayed so.)
TEST_F(ScrollPositionTest, FillingElementsDontScrollSideways) {
    const std::array<std::string_view, 16> elements{
        R"(Divider { "A" })",
        R"(Divider { "Advanced settings" })",
        R"(Divider {})",
        R"(Divider { orientation = "horizontal" })",
        R"(Divider { inset = 16, insetEnd = 16 })",
        R"(ProgressBar { value = 0.5 })",
        R"(Slider { value = 0.5 })",
        R"(TextField { width = "fill", text = "x" })",
        R"(TextArea { text = "x" })",
        R"(ComboBox { options = { "a", "b" } })",
        R"(Table { columns = { "A", "B" }, rows = { { "1", "2" } } })",
        R"(Grid { columns = 2, Text { "a" }, Text { "b" } })",
        R"(TreeNode { "Files", expanded = true, Text { "a" } })",
        R"(Section { "Advanced", Text { "a" } })",
        R"(ListItem { "Inbox" })",
        R"(TabBar { Tab { title = "A", Text { "a" } }, Tab { title = "B", Text { "b" } } })",
    };
    const auto check = [&](std::string_view element, std::string_view design, float pad, bool inColumn,
                           std::string_view width) {
        const std::string content = inColumn ? std::format(R"(Column {{ width = "fill", {}, Text {{ "x" }} }})", element)
                                             : std::format(R"({}, Text {{ "x" }})", element);
        run(std::format(R"(s = state {{ w = 400, h = 0 }}
            root = ScrollView {{ {}height = 200, padding = {}, {}, Spacer {{ height = function() return s.h end }} }})",
                        width, pad, content));
        frames(3);
        // Narrower, and a vertical scrollbar: the width the content had mustn't hold it there.
        run("s.w = 300; s.h = 400");
        frames(3);
        for (int i = 0; i < 10 && frameRequested(); ++i)
            frames();
        frames(2);
        const ImGuiWindow* w = scrollWindow();
        ASSERT_NE(w, nullptr) << element;
        const std::string what =
            std::format("{} in {} ({}padding {}, {}): content {}, inner {}", element, inColumn ? "a Column" : "the view",
                        width, pad, design, w->ContentSize.x, w->InnerRect.GetWidth());
        EXPECT_FALSE(w->ScrollbarX) << what;
        EXPECT_LE(w->ContentSize.x + w->WindowPadding.x * 2.0f, w->InnerRect.GetWidth() + 0.5f) << what;
        EXPECT_EQ(w->ScrollMax.x, 0.0f) << what;
    };
    for (const std::string_view design : {"material", "fluent"}) {
        run(std::format(R"(theme {{ design = "{}" }})", design));
        applyPendingTheme();
        for (const float pad : {0.0f, 4.0f, 16.0f})
            for (const bool inColumn : {false, true})
                for (const std::string_view width : {"", "width = function() return s.w end, "})
                    for (const std::string_view element : elements)
                        check(element, design, pad, inColumn, width);
    }
    setTheme(Theme{});
    applyPendingTheme();
    EXPECT_TRUE(luaui::errors().empty()) << (luaui::errors().empty() ? "" : luaui::errors().front());
}

namespace {

/// The ScrollView child windows that are laid out (not clipped away), smaller than `maxHeight` pixels.
std::vector<ImGuiWindow*> shownScrollWindows(float maxHeight) {
    std::vector<ImGuiWindow*> out;
    for (ImGuiWindow* w : ImGui::GetCurrentContext()->Windows)
        if ((w->Flags & ImGuiWindowFlags_ChildWindow) && w->Active && !w->Hidden && w->Size.y < maxHeight &&
            std::string_view{w->Name}.find("##scroll") != std::string_view::npos)
            out.push_back(w);
    return out;
}

/// List rows made of small ScrollViews (an app's rounded, colored rows): an icon, a filling Column of two filling
/// Texts, and two fixed-width Texts, in 56dp less 2 x 12dp of padding: the content fills the row exactly. Twelve in a
/// ListView, and one on its own.
constexpr std::string_view listRows = R"(
    s = state { w = 700 }
    local function row(i)
        return ScrollView { height = 56, padding = 12, rounding = 4, color = "onSurface/0.06",
            Row { spacing = 12, Box { width = 32, height = 32 },
                Column { width = "fill", spacing = 0, Text { "Name " .. i, width = "fill" },
                         Text { "D:/Lib", width = "fill", style = "bodySmall" } },
                Text { "3.5 GB", width = 96, align = "end" }, Text { "Yesterday", width = 120, align = "end" } } }
    end
    root = Column { width = function() return s.w end,
        ListView { id = "list", height = 300, spacing = 2, itemHeight = 56, model = 12, delegate = row },
        row(0) })";

} // namespace

// Small ScrollViews as list rows, whose content fills their width and exactly fits their height, show no scrollbar: at
// any app zoom (fractional ones too: the padding is in whole pixels), after zooming in and out, a step at a time or
// several steps on consecutive frames (ImGui's scrollbar "stabilizer" used to keep the horizontal scrollbar that
// toggled on each step for good, and with it a vertical one), and after the rows got narrower. Content wider than the
// view still scrolls sideways after all that.
TEST_F(ScrollPositionTest, ListRowsStayWithoutScrollbarsAcrossZoom) {
    run(std::string{listRows});
    const auto settle = [&] {
        frames(3);
        for (int i = 0; i < 20 && frameRequested(); ++i)
            frames();
        frames(2);
    };
    const auto expectNoScrollbars = [&](std::string_view when) {
        // Not the ListView itself (taller content: it scrolls).
        const std::vector<ImGuiWindow*> rows = shownScrollWindows(dp(100.0f));
        EXPECT_GT(rows.size(), 2u) << when;
        for (const ImGuiWindow* w : rows) {
            const std::string what =
                std::format("{} (zoom {}): {} content {}x{}, inner {}x{}", when, zoom(), w->Name, w->ContentSize.x,
                            w->ContentSize.y, w->InnerRect.GetWidth(), w->InnerRect.GetHeight());
            EXPECT_FALSE(w->ScrollbarX) << what;
            EXPECT_FALSE(w->ScrollbarY) << what;
            EXPECT_LE(w->ContentSize.x + w->WindowPadding.x * 2.0f, w->InnerRect.GetWidth()) << what;
            EXPECT_LE(w->ContentSize.y + w->WindowPadding.y * 2.0f, w->InnerRect.GetHeight()) << what;
            EXPECT_EQ(w->ScrollMax.x, 0.0f) << what;
            EXPECT_EQ(w->ScrollMax.y, 0.0f) << what;
        }
    };
    const auto setAppZoom = [](float z) {
        setZoom(z);
        reapplyTheme();
    };
    settle();
    expectNoScrollbars("at first");
    for (const float z : {1.25f, 1.0f, 0.8f, 1.0f, 1.5f, 1.1f, 0.67f, 1.75f, 0.9f, 1.0f}) {
        setAppZoom(z);
        settle();
        expectNoScrollbars("one step");
    }
    // Ctrl + wheel: a step on each frame.
    for (const std::array<float, 6>& steps :
         {std::array{1.1f, 1.25f, 1.5f, 1.25f, 1.1f, 1.0f}, std::array{0.9f, 0.8f, 0.75f, 0.8f, 0.9f, 1.25f}}) {
        for (const float z : steps) {
            setAppZoom(z);
            frames();
        }
        settle();
        expectNoScrollbars("steps on consecutive frames");
    }
    setAppZoom(1.0f);
    for (const int w : {600, 450, 700, 380, 700}) {
        run(std::format("s.w = {}", w));
        settle();
        expectNoScrollbars(std::format("width {}", w));
    }
    // Wider content still scrolls sideways.
    run(R"(root = ScrollView { height = 56, padding = 12, Row { Box { width = 2000, height = 32 } } })");
    settle();
    const std::vector<ImGuiWindow*> wide = shownScrollWindows(dp(100.0f));
    ASSERT_EQ(wide.size(), 1u);
    EXPECT_TRUE(wide[0]->ScrollbarX);
    EXPECT_GT(wide[0]->ScrollMax.x, 0.0f);
    EXPECT_TRUE(luaui::errors().empty()) << (luaui::errors().empty() ? "" : luaui::errors().front());
}

namespace {

/// The vertices the views' overlays (imlui.ui.view_overlay) drew last frame: the overlay thumb's, in these tests.
int overlayVertices() {
    int n = 0;
    for (const ImGuiWindow* w : ImGui::GetCurrentContext()->Windows)
        if (w->Active && std::string_view{w->Name}.find("##viewOverlay") != std::string_view::npos)
            n += w->DrawList->VtxBuffer.Size;
    return n;
}

/// The vertices on the main viewport's foreground draw list last frame.
int foregroundVertices() { return ImGui::GetForegroundDrawList(ImGui::GetMainViewport())->VtxBuffer.Size; }

} // namespace

// `scrollbars = "overlay"`: no ImGui scrollbar (no gutter), the wheel still scrolls, a thumb shows while the scroll
// changes and is gone once its hold and fade are over; "none" scrolls with nothing shown; "bars" is the default.
TEST_F(ScrollPositionTest, OverlayScrollbarsShowOnlyWhileScrolling) {
    double now = 100.0;
    setClockSource([&] { return now; });
    run(R"(
        s = state { mode = "overlay" }
        root = ScrollView { id = "view", width = 300, height = 200, spacing = 0,
                            scrollbars = function() return s.mode end,
            Column { spacing = 0, Spacer { width = 100, height = 1000 } } })");
    frames(3);
    ImGuiWindow* w = scrollWindow();
    ASSERT_NE(w, nullptr);
    EXPECT_FALSE(w->ScrollbarY);
    EXPECT_EQ(overlayVertices(), 0); // at rest: nothing
    run("native.injectMouse(100, 100)");
    frames();
    run("native.injectMouse(100, 100, nil, -2)");
    frames(2);
    EXPECT_GT(view().scroll().y, 0.0f);
    EXPECT_GT(overlayVertices(), 0); // scrolling: the thumb
    // On a child window of the view, after its content: over the content's own child windows, under the windows over
    // the view (a dialog, a menu, a tooltip). Not on the foreground draw list, over all of them. The view's content
    // size is its content's.
    EXPECT_EQ(foregroundVertices(), 0);
    ASSERT_GT(w->DC.ChildWindows.Size, 0);
    EXPECT_NE(std::string_view{w->DC.ChildWindows.back()->Name}.find("##viewOverlay"), std::string_view::npos);
    EXPECT_NEAR(w->ContentSize.y, dp(1000.0f), 1.0f);
    now += 0.3;
    frames();
    EXPECT_GT(overlayVertices(), 0); // held
    now += 1.0;
    frames();
    EXPECT_EQ(overlayVertices(), 0); // faded out

    run("s.mode = 'none'");
    frames();
    run("native.injectMouse(100, 100, nil, -2)");
    frames(2);
    EXPECT_FALSE(scrollWindow()->ScrollbarY);
    EXPECT_EQ(overlayVertices(), 0);

    run("s.mode = nil");
    frames(2);
    EXPECT_TRUE(scrollWindow()->ScrollbarY); // unset: the default, bars
    setDefaultScrollbars(Scrollbars::Overlay); // what an ApplicationWindow with scrollbars = "overlay" sets
    frames(2);
    EXPECT_FALSE(scrollWindow()->ScrollbarY);
    setDefaultScrollbars(Scrollbars::Bars);
    setClockSource({});
    EXPECT_TRUE(luaui::errors().empty());
}

// The plain wheel over a row that scrolls only sideways scrolls the row (to the right for a notch down), not the page
// around it; at the row's end the wheel goes on to the page. A view that scrolls down too keeps the wheel as it is.
TEST_F(ScrollPositionTest, WheelScrollsASidewaysRow) {
    run(R"(
        root = ScrollView { id = "page", width = 300, height = 200, spacing = 0, scrollbars = "none",
            ScrollView { id = "row", width = 300, height = 60, spacing = 0, scrollbars = "none",
                Row { spacing = 0, Spacer { width = 1000, height = 40 } } },
            Spacer { width = 100, height = 1000 } })");
    frames(3);
    run("native.injectMouse(100, 30)");
    frames();
    run("native.injectMouse(100, 30, nil, -1)"); // a notch down over the row
    frames(3);
    const float x = view("row").scroll().x;
    EXPECT_GT(x, 0.0f);
    EXPECT_EQ(view("page").scroll().y, 0.0f);
    run("native.injectMouse(100, 30, nil, 1)"); // and back up
    frames(3);
    EXPECT_LT(view("row").scroll().x, x);
    EXPECT_EQ(view("page").scroll().y, 0.0f);

    // At the row's end (its position set: no wheel holds the row), a notch down scrolls the page.
    run("native.injectMouse(100, 150)"); // away and back, so ImGui lets go of the row
    frames();
    view("row").setContentX(5000.0);
    frames(3);
    run("native.injectMouse(100, 30)");
    frames();
    const float end = view("row").scroll().x;
    EXPECT_GT(end, 0.0f);
    run("native.injectMouse(100, 30, nil, -1)");
    frames(3);
    EXPECT_EQ(view("row").scroll().x, end);
    EXPECT_GT(view("page").scroll().y, 0.0f);
    EXPECT_TRUE(luaui::errors().empty());
}

// The ApplicationWindow's `scrollbars` are the default of its state's views: a new state (a reload, a test's next
// harness) starts with bars, whatever the one before had.
TEST(ScrollbarsDefaultTest, ANewStateStartsWithBars) {
    const auto scrollWindow = [] {
        for (ImGuiWindow* w : ImGui::GetCurrentContext()->Windows)
            if ((w->Flags & ImGuiWindowFlags_ChildWindow) && w->Active &&
                std::string_view{w->Name}.find("##scroll") != std::string_view::npos &&
                std::string_view{w->Name}.find("##viewOverlay") == std::string_view::npos)
                return w;
        return static_cast<ImGuiWindow*>(nullptr);
    };
    constexpr std::string_view view =
        R"(ScrollView { id = "view", width = 300, height = 200, spacing = 0, Spacer { width = 100, height = 1000 } })";
    {
        test::HeadlessFrame h{test::HeadlessFrame::Options{.builtins = true}};
        ASSERT_EQ(h.run(std::format(R"(root = ApplicationWindow {{ scrollbars = "overlay", {} }})", view)), "");
        h.renderFrames("root", 3);
        ASSERT_NE(scrollWindow(), nullptr);
        EXPECT_FALSE(scrollWindow()->ScrollbarY);
    }
    test::HeadlessFrame next{test::HeadlessFrame::Options{.builtins = true}};
    ASSERT_EQ(next.run(std::format("root = {}", view)), "");
    next.renderFrames("root", 3);
    ASSERT_NE(scrollWindow(), nullptr);
    EXPECT_TRUE(scrollWindow()->ScrollbarY);
}
