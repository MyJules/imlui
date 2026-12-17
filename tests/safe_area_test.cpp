// The safe area (imlui.runtime.safe_area): insets set without a device (native.injectSafeArea) inset the main
// viewport's work rect; an ApplicationWindow lays its content out inside it while its background goes edge to edge
// (unless `safeArea = false`); a NavigationBar along its bottom edge owns the bottom inset (its background goes on
// under the system bar, its destinations stay above) and snackbars sit above it, under both designs; a TopAppBar along
// its top edge reaches under the status bar; dialogs center in it. Also the touch mouse leaving when the finger lifts
// (imlui.platform.pointer_events): the tap still clicks, and nothing stays hovered.
#include <gtest/gtest.h>

import std;

import imgui;
import lua;
import imlui.lua.errors;
import imlui.input.pointer_input;
import imlui.runtime.safe_area;
import imlui.runtime.touch_scroll;
import imlui.testing.headless_frame;

using namespace imlui;

namespace {

constexpr float displayW = 400.0f, displayH = 800.0f;

/// The safe area the tests inject: a status bar, a gesture bar and a cutout on the left, in dp (the DPI scale is 1).
constexpr float insetTop = 40.0f, insetBottom = 24.0f, insetLeft = 16.0f;

/// An ImU32 color of the draw lists (ABGR) from 0xRRGGBB.
constexpr ImU32 rgb(std::uint32_t c) { return 0xFF000000u | ((c & 0xFFu) << 16) | (c & 0xFF00u) | ((c >> 16) & 0xFFu); }

/// The bounds of some vertices. A filled rect's anti-aliased edges put them half a pixel out: compared within 1.
struct Extent {
    float minX = 1e9f, minY = 1e9f, maxX = -1e9f, maxY = -1e9f;
    [[nodiscard]] bool found() const { return maxX >= minX; }
};

class SafeAreaTest : public ::testing::Test {
protected:
    void SetUp() override {
        luaui::clearErrors();
        pointer::reset();
        touch::reset();
    }
    void TearDown() override {
        injectSafeArea(std::nullopt);
        pointer::reset();
        touch::reset();
        EXPECT_TRUE(luaui::errors().empty()) << luaui::errors().front();
    }

    void run(const std::string& code) { ASSERT_EQ(m_h.run(code), "") << code; }
    void frames(int n = 1) { m_h.renderFrames("root", n); }
    double number(const std::string& expr) {
        EXPECT_EQ(m_h.run("_G.__result = " + expr), "") << expr;
        lua::State* state = m_h.state();
        lua::getglobal(state, "__result");
        const double v = lua::tonumber(state, -1);
        lua::pop(state);
        return v;
    }
    /// Where the vertices of color `col` went in the last frame's draw data (every list, the background one too).
    Extent extentOf(ImU32 col) {
        Extent e;
        for (const auto& [c, pts] : m_vertices) {
            if (c != col) continue;
            for (const ImVec2& p : pts) {
                e.minX = std::min(e.minX, p.x);
                e.minY = std::min(e.minY, p.y);
                e.maxX = std::max(e.maxX, p.x);
                e.maxY = std::max(e.maxY, p.y);
            }
        }
        return e;
    }
    /// The snackbar's window (its rect), or nullopt when there is none shown.
    std::optional<std::pair<ImVec2, ImVec2>> snackbarWindow() {
        for (ImGuiWindow* w : ImGui::GetCurrentContext()->Windows) {
            if (!w->WasActive || std::string_view{w->Name}.find("snackbar") == std::string_view::npos) continue;
            return std::pair{w->Pos, ImVec2{w->Pos.x + w->Size.x, w->Pos.y + w->Size.y}};
        }
        return std::nullopt;
    }

    /// The vertices of the last frame by color, clipped to their draw command's clip rect (what shows).
    std::map<ImU32, std::vector<ImVec2>> m_vertices;
    imlui::testing::HeadlessFrame m_h{imlui::testing::HeadlessFrame::Options{
        .width = displayW,
        .height = displayH,
        .builtins = true,
        .rootWindow = false,
        .overlays = true,
        .afterRender =
            [this] {
                m_vertices.clear();
                const ImDrawData* data = ImGui::GetDrawData();
                for (const ImDrawList* list : data->CmdLists) {
                    for (const ImDrawCmd& cmd : list->CmdBuffer) {
                        for (unsigned i = 0; i < cmd.ElemCount; ++i) {
                            const ImDrawVert& v = list->VtxBuffer[static_cast<int>(
                                list->IdxBuffer[static_cast<int>(cmd.IdxOffset + i)] + cmd.VtxOffset)];
                            const ImVec2 p{std::clamp(v.pos.x, cmd.ClipRect.x, cmd.ClipRect.z),
                                           std::clamp(v.pos.y, cmd.ClipRect.y, cmd.ClipRect.w)};
                            m_vertices[v.col].push_back(p);
                        }
                    }
                }
            },
    }};
};

/// A phone app: a page that fills what the NavigationBar leaves, the bar at the bottom, a snackbar on demand.
constexpr std::string_view phoneApp = R"(
    page = Column { height = "fill", Text { "Page" } }
    nav = NavigationBar { color = "#123456",
        NavigationItem { "One", icon = "home", selected = true }, NavigationItem { "Two", icon = "list" } }
    root = ApplicationWindow { padding = 0, spacing = 0, scrollable = false, color = "#204060",
        Column { height = "fill", spacing = 0, page, nav } })";

} // namespace

TEST_F(SafeAreaTest, ADesktopHasNoInsets) {
    run(std::string{phoneApp});
    frames(3);
    EXPECT_EQ(safeAreaInsets(), SafeInsets{});
    EXPECT_EQ(number("ui.safeArea().top + ui.safeArea().right + ui.safeArea().bottom + ui.safeArea().left"), 0.0);
    const ImGuiViewport* vp = ImGui::GetMainViewport();
    EXPECT_EQ(vp->WorkPos.x, vp->Pos.x);
    EXPECT_EQ(vp->WorkPos.y, vp->Pos.y);
    EXPECT_EQ(vp->WorkSize.x, vp->Size.x);
    EXPECT_EQ(vp->WorkSize.y, vp->Size.y);
    // The bar at the window's bottom; its background no further.
    EXPECT_EQ(number("ui.rectOf(nav).y + ui.rectOf(nav).height"), displayH);
    const Extent bar = extentOf(rgb(0x123456));
    ASSERT_TRUE(bar.found());
    EXPECT_NEAR(bar.maxY, displayH, 1.0f);
}

TEST_F(SafeAreaTest, InjectedInsetsAreReadBackInDpAndClearedByNil) {
    run(std::string{phoneApp});
    run(std::format("native.injectSafeArea({}, 0, {}, {})", insetTop, insetBottom, insetLeft));
    frames(2);
    EXPECT_EQ(number("ui.safeArea().top"), insetTop);
    EXPECT_EQ(number("ui.safeArea().right"), 0.0);
    EXPECT_EQ(number("ui.safeArea().bottom"), insetBottom);
    EXPECT_EQ(number("ui.safeArea().left"), insetLeft);
    EXPECT_EQ(number("safeArea().top"), insetTop); // the global, as windowSize()
    run("native.injectSafeArea(nil)");
    frames(2);
    EXPECT_EQ(safeAreaInsets(), SafeInsets{});
}

// The content keeps inside the safe area; the window's background still fills the whole window.
TEST_F(SafeAreaTest, ApplicationWindowLaysItsContentOutInsideTheSafeArea) {
    run(std::string{phoneApp});
    run(std::format("native.injectSafeArea({}, 0, {}, {})", insetTop, insetBottom, insetLeft));
    frames(3);
    EXPECT_EQ(number("ui.rectOf(page).y"), insetTop);
    EXPECT_EQ(number("ui.rectOf(page).x"), insetLeft);
    EXPECT_EQ(number("ui.rectOf(nav).x"), insetLeft);
    EXPECT_EQ(number("ui.rectOf(nav).width"), displayW - insetLeft);
    EXPECT_EQ(number("ui.rectOf(nav).y + ui.rectOf(nav).height"), displayH - insetBottom);
    const Extent bg = extentOf(rgb(0x204060));
    ASSERT_TRUE(bg.found());
    EXPECT_NEAR(bg.minX, 0.0f, 1.0f);
    EXPECT_NEAR(bg.minY, 0.0f, 1.0f);
    EXPECT_NEAR(bg.maxX, displayW, 1.0f);
    EXPECT_NEAR(bg.maxY, displayH, 1.0f);
}

// A bottom NavigationBar owns the bottom inset: its background reaches the window's bottom (and the left edge, past the
// cutout's inset), while it is laid out above the inset.
TEST_F(SafeAreaTest, BottomNavigationBarBackgroundGoesUnderTheSystemBar) {
    run(std::string{phoneApp});
    run(std::format("native.injectSafeArea({}, 0, {}, {})", insetTop, insetBottom, insetLeft));
    frames(3);
    const Extent bar = extentOf(rgb(0x123456));
    ASSERT_TRUE(bar.found());
    EXPECT_NEAR(bar.maxY, displayH, 1.0f);
    EXPECT_NEAR(bar.minX, 0.0f, 1.0f);
    EXPECT_NEAR(bar.maxX, displayW, 1.0f);
    const auto navHeight = static_cast<float>(number("ui.rectOf(nav).height"));
    EXPECT_NEAR(bar.minY, displayH - insetBottom - navHeight, 1.0f);
}

// A NavigationBar that isn't along the safe area's bottom (here: padding below it) keeps its background to itself.
TEST_F(SafeAreaTest, NavigationBarAwayFromTheEdgeDoesNotBleed) {
    run(R"(
        nav = NavigationBar { color = "#123456", NavigationItem { "One", icon = "home" } }
        root = ApplicationWindow { padding = 0, scrollable = false,
            Column { height = "fill", spacing = 0, paddingBottom = 30, Column { height = "fill" }, nav } })");
    run(std::format("native.injectSafeArea({}, 0, {}, 0)", insetTop, insetBottom));
    frames(3);
    const Extent bar = extentOf(rgb(0x123456));
    ASSERT_TRUE(bar.found());
    EXPECT_NEAR(bar.maxY, displayH - insetBottom - 30.0f, 1.0f);
}

TEST_F(SafeAreaTest, SafeAreaFalseLetsTheContentCoverTheWholeWindow) {
    run(R"(
        page = Column { height = "fill", Text { "Page" } }
        root = ApplicationWindow { padding = 0, scrollable = false, safeArea = false, page })");
    run(std::format("native.injectSafeArea({}, 0, {}, {})", insetTop, insetBottom, insetLeft));
    frames(3);
    EXPECT_EQ(number("ui.rectOf(page).y"), 0.0);
    EXPECT_EQ(number("ui.rectOf(page).x"), 0.0);
    EXPECT_EQ(number("ui.rectOf(page).height"), displayH);
    EXPECT_EQ(number("ui.safeArea().top"), insetTop); // the insets are still there for the app to use
}

TEST_F(SafeAreaTest, TopAppBarBackgroundGoesUnderTheStatusBar) {
    run(R"(
        bar = TopAppBar { title = "Title", color = "#654321" }
        root = ApplicationWindow { padding = 0, scrollable = false, Column { spacing = 0, bar } })");
    run(std::format("native.injectSafeArea({}, 0, {}, 0)", insetTop, insetBottom));
    frames(3);
    EXPECT_EQ(number("ui.rectOf(bar).y"), insetTop);
    const Extent bar = extentOf(rgb(0x654321));
    ASSERT_TRUE(bar.found());
    EXPECT_NEAR(bar.minY, 0.0f, 1.0f);
}

// The snackbar sits above a bottom NavigationBar, not over it, inside the safe area; under Material and Fluent.
TEST_F(SafeAreaTest, SnackbarSitsAboveTheBottomNavigationBar) {
    for (const char* design : {"material", "fluent"}) {
        SCOPED_TRACE(design);
        run(std::format("theme {{ design = '{}' }}", design));
        run(std::string{phoneApp});
        for (const bool inset : {false, true}) {
            SCOPED_TRACE(inset ? "with insets" : "without insets");
            if (inset)
                run(std::format("native.injectSafeArea({}, 0, {}, {})", insetTop, insetBottom, insetLeft));
            else
                run("native.injectSafeArea(nil)");
            frames(3);
            run("ui.snackbar('Hello', { body = 'A toast' })");
            frames(30); // slid in
            const auto snack = snackbarWindow();
            ASSERT_TRUE(snack.has_value());
            const float navTop = static_cast<float>(number("ui.rectOf(nav).y"));
            EXPECT_LE(snack->second.y, navTop);
            EXPECT_GT(snack->second.y, navTop - 40.0f); // just above it, not somewhere else
            EXPECT_GE(snack->first.y, inset ? insetTop : 0.0f);
            EXPECT_GE(snack->first.x, inset ? insetLeft : 0.0f);
            run("ui.__overlays[1].shownAt = -1"); // gone again
            frames(20);
        }
    }
}

// Without a bottom NavigationBar, a snackbar sits above the safe area's bottom.
TEST_F(SafeAreaTest, SnackbarKeepsAboveTheBottomInset) {
    run(R"(root = ApplicationWindow { Text { "Hi" } })");
    run(std::format("native.injectSafeArea({}, 0, {}, 0)", insetTop, insetBottom));
    frames(2);
    run("ui.snackbar('Hello')");
    frames(30);
    const auto snack = snackbarWindow();
    ASSERT_TRUE(snack.has_value());
    EXPECT_LE(snack->second.y, displayH - insetBottom);
    EXPECT_GT(snack->second.y, displayH - insetBottom - 40.0f);
}

// ------------------------------------------------------------------ touch: nothing hovered once the finger lifts

TEST_F(SafeAreaTest, ALiftedFingerClicksAndLeavesNothingHovered) {
    run(R"(
        clicks, hovered = 0, false
        root = ApplicationWindow { Button { "Tap me", id = "b",
            onClicked = function() clicks = clicks + 1 end,
            onHoveredChanged = function(_, v) hovered = v end } })");
    frames(3);
    const double x = number("ui.rectOf(b).x + 10"), y = number("ui.rectOf(b).y + 10");
    run(std::format("native.injectTouch(1, 'down', {}, {})", x, y));
    frames(3);
    EXPECT_EQ(number("hovered and 1 or 0"), 1.0); // hovered while the finger is down
    run(std::format("native.injectTouch(1, 'up', {}, {})", x, y));
    frames(3);
    EXPECT_EQ(number("clicks"), 1.0);             // the release was handled where the finger was
    EXPECT_LT(ImGui::GetIO().MousePos.x, -1e30f); // then the mouse left (no position)
    EXPECT_EQ(number("hovered and 1 or 0"), 0.0);
}

// A mouse stays where it is after its button goes up: it still hovers what it is over.
TEST_F(SafeAreaTest, AMouseKeepsHoveringAfterAClick) {
    run(R"(
        clicks, hovered = 0, false
        root = ApplicationWindow { Button { "Click me", id = "b",
            onClicked = function() clicks = clicks + 1 end,
            onHoveredChanged = function(_, v) hovered = v end } })");
    frames(3);
    const double x = number("ui.rectOf(b).x + 10"), y = number("ui.rectOf(b).y + 10");
    run(std::format("native.injectMouse({}, {})", x, y));
    frames(2);
    run(std::format("native.injectMouse({}, {}, true)", x, y));
    frames(2);
    run(std::format("native.injectMouse({}, {}, false)", x, y));
    frames(3);
    EXPECT_EQ(number("clicks"), 1.0);
    EXPECT_GT(ImGui::GetIO().MousePos.x, -1e30f);
    EXPECT_EQ(number("hovered and 1 or 0"), 1.0);
}
