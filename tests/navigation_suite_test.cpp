// NavigationSuite (imlui.ui.elements.navigation_suite): the layout it picks by the size class of its width (a bar when
// compact, a rail from medium up, a permanent drawer from `drawerFrom` up, `layout` forcing one), where it puts the
// content and the navigation on a phone in portrait and in landscape (with the safe area's insets: the bar owns the
// bottom one, the rail and the drawer the left one) and on a desktop, the `current` write-back, clicks on the
// destinations in every layout, the snackbar above the bar only, and both designs. The on-screen keyboard slides over
// a bottom bar (the suite's and a NavigationBar at the bottom of a Column): the bar shows what the keyboard leaves of
// it, and the content shrinks only once the bar is covered.
#include <gtest/gtest.h>

import std;

import imgui;
import lua;
import imlui.input.keyboard;
import imlui.input.text_edit_state;
import imlui.lua.errors;
import imlui.runtime.safe_area;
import imlui.ui.size_class;
import imlui.ui.elements.navigation_suite;
import imlui.testing.headless_frame;

using namespace imlui;

namespace {

/// An ImU32 color of the draw lists (ABGR) from 0xRRGGBB.
constexpr ImU32 rgb(std::uint32_t c) { return 0xFF000000u | ((c & 0xFFu) << 16) | (c & 0xFF00u) | ((c >> 16) & 0xFFu); }

/// The bounds of some vertices. A filled rect's anti-aliased edges put them half a pixel out: compared within 1.
struct Extent {
    float minX = 1e9f, minY = 1e9f, maxX = -1e9f, maxY = -1e9f;
    [[nodiscard]] bool found() const { return maxX >= minX; }
};

/// A phone-style app: a page that fills what the navigation leaves, three destinations, the navigation in #123456.
constexpr std::string_view suiteApp = R"(
    s = state { page = 1, changes = {} }
    page = Column { width = "fill", height = "fill", Text { "Page" } }
    local function dest(i, name, icon)
        return NavigationItem { name, id = "d" .. i, icon = icon,
            selected = function() return s.page == i end, onClicked = function() s.page = i end }
    end
    suite = NavigationSuite { color = "#123456", content = page,
        onCurrentChanged = function(_, layout) s.changes[#s.changes + 1] = layout end,
        dest(1, "One", "home"), dest(2, "Two", "list"), dest(3, "Three", "info") }
    root = ApplicationWindow { padding = 0, spacing = 0, scrollable = false, suite })";

class NavigationSuiteTest : public ::testing::Test {
protected:
    void SetUp() override {
        luaui::clearErrors();
        keyboard::reset();
    }
    void TearDown() override {
        keyboard::reset();
        injectSafeArea(std::nullopt);
        EXPECT_TRUE(luaui::errors().empty()) << luaui::errors().front();
    }

    void run(const std::string& code) { ASSERT_EQ(m_h.run(code), "") << code; }
    void frames(int n = 3) { m_h.renderFrames("root", n); }
    /// The display at `width` x `height` (dp, the DPI scale is 1) with the safe area's insets (dp).
    void phone(float width, float height, float top, float right, float bottom, float left) {
        m_h.setSize(width, height);
        run(std::format("native.injectSafeArea({}, {}, {}, {})", top, right, bottom, left));
        frames();
    }
    double number(const std::string& expr) {
        EXPECT_EQ(m_h.run("_G.__result = " + expr), "") << expr;
        lua::State* state = m_h.state();
        lua::getglobal(state, "__result");
        const double v = lua::tonumber(state, -1);
        lua::pop(state);
        return v;
    }
    float rect(const std::string& id, const char* field) {
        return static_cast<float>(number(std::format("ui.rectOf({}).{}", id, field)));
    }
    std::string string(const std::string& expr) {
        EXPECT_EQ(m_h.run("_G.__result = tostring(" + expr + ")"), "") << expr;
        lua::State* state = m_h.state();
        lua::getglobal(state, "__result");
        std::string v{lua::tostring(state, -1)};
        lua::pop(state);
        return v;
    }
    /// A click in the middle of element `id`'s rect.
    void click(const std::string& id) {
        m_h.click("root", rect(id, "x") + rect(id, "width") * 0.5f, rect(id, "y") + rect(id, "height") * 0.5f, 3);
    }
    /// Where the vertices of color `col` went in the last frame's draw data (every list), clipped to their command's
    /// clip rect (what shows).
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

    std::map<ImU32, std::vector<ImVec2>> m_vertices;
    imlui::testing::HeadlessFrame m_h{imlui::testing::HeadlessFrame::Options{
        .width = 1280.0f,
        .height = 800.0f,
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

} // namespace

TEST(NavigationSuiteLayout, AutoPicksByTheSizeClass) {
    using L = NavigationSuite::Layout;
    EXPECT_EQ(NavigationSuite::resolve(L::Auto, SizeClass::Compact, std::nullopt), L::Bar);
    EXPECT_EQ(NavigationSuite::resolve(L::Auto, SizeClass::Medium, std::nullopt), L::Rail);
    EXPECT_EQ(NavigationSuite::resolve(L::Auto, SizeClass::Expanded, std::nullopt), L::Rail);
    EXPECT_EQ(NavigationSuite::resolve(L::Auto, SizeClass::ExtraLarge, std::nullopt), L::Rail);
    EXPECT_EQ(NavigationSuite::resolve(L::Auto, SizeClass::Expanded, SizeClass::Large), L::Rail);
    EXPECT_EQ(NavigationSuite::resolve(L::Auto, SizeClass::Large, SizeClass::Large), L::Drawer);
    EXPECT_EQ(NavigationSuite::resolve(L::Auto, SizeClass::ExtraLarge, SizeClass::Large), L::Drawer);
    // A drawer from "compact" up: still a bar on a phone (a drawer there is a modal one, the app's).
    EXPECT_EQ(NavigationSuite::resolve(L::Auto, SizeClass::Compact, SizeClass::Compact), L::Bar);
    // A forced layout wins whatever the width.
    EXPECT_EQ(NavigationSuite::resolve(L::Rail, SizeClass::Compact, std::nullopt), L::Rail);
    EXPECT_EQ(NavigationSuite::resolve(L::Bar, SizeClass::ExtraLarge, SizeClass::Medium), L::Bar);
    EXPECT_EQ(NavigationSuite::resolve(L::Drawer, SizeClass::Compact, std::nullopt), L::Drawer);
}

// A phone in portrait (gesture navigation): a bottom bar that owns the bottom inset, the content above it.
TEST_F(NavigationSuiteTest, PortraitPhoneShowsABottomBarBelowTheContent) {
    run(std::string{suiteApp});
    phone(411, 914, 48, 0, 24, 0);
    EXPECT_EQ(string("suite.current"), "bar");
    EXPECT_EQ(rect("page", "y"), 48.0f);
    EXPECT_EQ(rect("page", "x"), 0.0f);
    EXPECT_EQ(rect("page", "width"), 411.0f);
    // The destinations share the bar's width, along the safe area's bottom.
    EXPECT_NEAR(rect("d2", "x"), 137.0f, 1.0f);
    EXPECT_EQ(rect("d1", "y") + rect("d1", "height"), 914.0f - 24.0f);
    // The page ends where the bar starts.
    EXPECT_EQ(rect("page", "y") + rect("page", "height"), rect("d1", "y"));
    // The bar's background goes on under the gesture bar.
    const Extent bar = extentOf(rgb(0x123456));
    ASSERT_TRUE(bar.found());
    EXPECT_NEAR(bar.maxY, 914.0f, 1.0f);
    EXPECT_NEAR(bar.minY, rect("d1", "y"), 1.0f);
}

// A phone in landscape, a cutout on the left and three-button navigation on the right: a rail left of the content.
// The rail's background reaches under the cutout and the status bar; its destinations and the content stay inside.
TEST_F(NavigationSuiteTest, LandscapePhoneShowsARailThatOwnsTheLeftInset) {
    run(std::string{suiteApp});
    phone(914, 411, 24, 48, 0, 48);
    EXPECT_EQ(string("suite.current"), "rail");
    EXPECT_EQ(rect("page", "x"), 48.0f + 80.0f);
    EXPECT_EQ(rect("page", "y"), 24.0f);
    EXPECT_EQ(rect("page", "x") + rect("page", "width"), 914.0f - 48.0f);
    EXPECT_EQ(rect("page", "y") + rect("page", "height"), 411.0f);
    EXPECT_GE(rect("d1", "x"), 48.0f);
    EXPECT_LE(rect("d1", "x") + rect("d1", "width"), 48.0f + 80.0f);
    EXPECT_GT(rect("d2", "y"), rect("d1", "y")); // stacked
    const Extent rail = extentOf(rgb(0x123456));
    ASSERT_TRUE(rail.found());
    EXPECT_NEAR(rail.minX, 0.0f, 1.0f);
    EXPECT_NEAR(rail.minY, 0.0f, 1.0f);
    EXPECT_NEAR(rail.maxX, 48.0f + 80.0f, 1.0f);
    EXPECT_NEAR(rail.maxY, 411.0f, 1.0f);
}

// A desktop window: a rail by default, the permanent drawer with `drawerFrom`, the destinations in drawer style.
TEST_F(NavigationSuiteTest, DesktopShowsARailOrADrawerFromItsSizeClass) {
    run(std::string{suiteApp});
    frames();
    EXPECT_EQ(string("suite.current"), "rail");
    EXPECT_EQ(rect("page", "x"), 80.0f);
    run("suite.drawerFrom = 'large'");
    frames();
    EXPECT_EQ(string("suite.current"), "drawer");
    EXPECT_EQ(rect("page", "x"), 360.0f);
    EXPECT_EQ(rect("page", "width"), 1280.0f - 360.0f);
    EXPECT_EQ(rect("d1", "x"), 12.0f);
    EXPECT_EQ(rect("d1", "width"), 360.0f - 24.0f);
    EXPECT_EQ(rect("d2", "y"), rect("d1", "y") + rect("d1", "height")); // drawer items stack without gaps
    run("suite.drawerWidth = 300");
    frames();
    EXPECT_EQ(rect("page", "x"), 300.0f);
    // Expanded (< 1200dp) isn't large: the rail again.
    m_h.setSize(1000, 800);
    frames();
    EXPECT_EQ(string("suite.current"), "rail");
}

// `layout` forces one whatever the width; a name it doesn't know is reported.
TEST_F(NavigationSuiteTest, LayoutForcesOne) {
    run(std::string{suiteApp});
    phone(411, 914, 0, 0, 0, 0);
    run("suite.layout = 'rail'");
    frames();
    EXPECT_EQ(string("suite.current"), "rail");
    EXPECT_EQ(rect("page", "x"), 80.0f);
    run("suite.layout = 'drawer'");
    frames();
    EXPECT_EQ(string("suite.current"), "drawer");
    EXPECT_EQ(rect("page", "x"), std::floor(411.0f * 0.5f)); // at most half the width
    m_h.setSize(1280, 800);
    run("suite.layout = 'bar'");
    frames();
    EXPECT_EQ(string("suite.current"), "bar");
    run("suite.layout = 'sideways'");
    frames(1);
    ASSERT_FALSE(luaui::errors().empty());
    EXPECT_NE(luaui::errors().front().find("sideways"), std::string::npos) << luaui::errors().front();
    luaui::clearErrors();
    run("suite.layout = 'auto'");
    frames();
}

// A rotation: `current` is written back with onCurrentChanged, the selection stays, the content is the same element.
TEST_F(NavigationSuiteTest, RotationSwitchesTheLayoutAndKeepsTheSelection) {
    run(std::string{suiteApp});
    phone(411, 914, 48, 0, 24, 0);
    click("d2");
    EXPECT_EQ(number("s.page"), 2.0);
    phone(914, 411, 24, 48, 0, 48);
    EXPECT_EQ(string("suite.current"), "rail");
    EXPECT_EQ(number("s.page"), 2.0);
    click("d3");
    EXPECT_EQ(number("s.page"), 3.0);
    phone(411, 914, 48, 0, 24, 0);
    EXPECT_EQ(string("suite.current"), "bar");
    EXPECT_EQ(string("table.concat(s.changes, ',')"), "bar,rail,bar");
    run("suite.drawerFrom = 'medium'");
    phone(914, 411, 24, 48, 0, 48);
    EXPECT_EQ(string("suite.current"), "drawer");
    click("d1");
    EXPECT_EQ(number("s.page"), 1.0);
}

// The content is clipped to its rect: what overflows it doesn't take the bar's clicks.
TEST_F(NavigationSuiteTest, OverflowingContentDoesNotTakeTheNavigationsClicks) {
    run(R"(
        s = state { page = 1, under = 0 }
        root = ApplicationWindow { padding = 0, spacing = 0, scrollable = false,
            NavigationSuite {
                content = Column { spacing = 0, Spacer { height = 840 },
                    Button { "Under", id = "under", width = 400, height = 200,
                             onClicked = function() s.under = s.under + 1 end } },
                NavigationItem { "One", id = "d1", icon = "home", onClicked = function() s.page = 1 end },
                NavigationItem { "Two", id = "d2", icon = "list", onClicked = function() s.page = 2 end } } })");
    phone(411, 914, 0, 0, 0, 0);
    click("d2");
    EXPECT_EQ(number("s.page"), 2.0);
    EXPECT_EQ(number("s.under"), 0.0);
}

// The snackbar sits above the bar in the bar layout, and above the safe area's bottom in the rail layout; under
// Material and Fluent, and the rail's background in the rail layout comes from the skin.
TEST_F(NavigationSuiteTest, SnackbarSitsAboveTheBarOnlyInBothDesigns) {
    run(std::string{suiteApp});
    for (const char* design : {"material", "fluent"}) {
        SCOPED_TRACE(design);
        run(std::format("theme {{ design = '{}' }}", design));
        for (const bool portrait : {true, false}) {
            SCOPED_TRACE(portrait ? "portrait" : "landscape");
            if (portrait)
                phone(411, 914, 48, 0, 24, 0);
            else
                phone(914, 411, 24, 48, 16, 48);
            run("ui.snackbar('Hello', { body = 'A toast' })");
            frames(30); // slid in
            const auto snack = snackbarWindow();
            ASSERT_TRUE(snack.has_value());
            const float bottom = portrait ? rect("d1", "y") : 411.0f - 16.0f;
            EXPECT_LE(snack->second.y, bottom);
            EXPECT_GT(snack->second.y, bottom - 40.0f);
            run("ui.__overlays[1].shownAt = -1"); // gone again
            frames(20);
        }
    }
}

// The page is a child: its `parent` is the suite.
TEST_F(NavigationSuiteTest, TheContentsParentIsTheSuite) {
    run(suiteApp.data());
    run("assert(page.parent == suite); assert(page[1].parent == page)");
}

// ---- the on-screen keyboard over a bottom bar

namespace {

/// Fields `f1` to `f12` (56dp each, 8dp apart) in a ScrollView `view` that fills what it is given.
constexpr std::string_view formPage = R"(
    local fields = {}
    for i = 1, 12 do
        fields[i] = TextField { label = "Field " .. i }
        _G["f" .. i] = fields[i]
    end
    view = ScrollView { width = "fill", height = "fill", spacing = 8, table.unpack(fields) })";

/// A phone in portrait: 411 x 914dp, the status bar 48dp, the gesture bar 24dp. The bar is 80dp high.
constexpr float phoneH = 914.0f, gestureBar = 24.0f, barH = 80.0f;
constexpr float safeBottom = phoneH - gestureBar;

/// A text input is being edited.
[[nodiscard]] bool editing() { return imlui::text_edit::editing(ImGui::GetActiveID()); }

} // namespace

// The suite's bar: the keyboard covers it from its bottom up before the content moves; once it is up the bar is gone
// and the content ends at the keyboard's top; the field being edited stays in view above it; down again, all is back.
TEST_F(NavigationSuiteTest, TheKeyboardSlidesOverTheBar) {
    run(std::string{formPage});
    run(R"(
        s = state { page = 1 }
        suite = NavigationSuite { color = "#123456", content = view,
            NavigationItem { "One", id = "d1", icon = "home", onClicked = function() s.page = 1 end },
            NavigationItem { "Two", id = "d2", icon = "list", onClicked = function() s.page = 2 end } }
        root = ApplicationWindow { padding = 0, spacing = 0, scrollable = false, suite })");
    phone(411, phoneH, 48, 0, gestureBar, 0);
    const auto viewBottom = [&] { return rect("view", "y") + rect("view", "height"); };
    ASSERT_EQ(string("suite.current"), "bar");
    EXPECT_EQ(viewBottom(), safeBottom - barH);
    EXPECT_EQ(rect("d1", "y") + rect("d1", "height"), safeBottom);
    Extent bar = extentOf(rgb(0x123456));
    ASSERT_TRUE(bar.found());
    EXPECT_NEAR(bar.minY, safeBottom - barH, 1.0f);
    EXPECT_NEAR(bar.maxY, phoneH, 1.0f); // under the gesture bar

    // The keyboard 40dp above the safe area's bottom: the bar's bottom 40dp are under it, the content doesn't move.
    run(std::format("native.injectKeyboard({})", gestureBar + 40.0f));
    frames();
    EXPECT_EQ(viewBottom(), safeBottom - barH);
    EXPECT_EQ(rect("d1", "y"), safeBottom - barH); // the destinations keep their place
    bar = extentOf(rgb(0x123456));
    ASSERT_TRUE(bar.found());
    EXPECT_NEAR(bar.minY, safeBottom - barH, 1.0f);
    EXPECT_NEAR(bar.maxY, safeBottom - 40.0f, 1.0f); // not down into the keyboard

    // Up: the bar is covered, the content ends at the keyboard's top.
    constexpr float keyboardH = 320.0f;
    run(std::format("native.injectKeyboard({})", keyboardH));
    frames();
    EXPECT_EQ(viewBottom(), phoneH - keyboardH);
    EXPECT_FALSE(extentOf(rgb(0x123456)).found());

    // A field near the bottom, tapped: it is scrolled into view above the keyboard.
    run("native.injectKeyboard(nil)");
    frames();
    click("f11");
    ASSERT_TRUE(editing());
    run(std::format("native.injectKeyboard({})", keyboardH));
    frames(4);
    ASSERT_TRUE(editing());
    EXPECT_LE(rect("f11", "y") + rect("f11", "height"), phoneH - keyboardH + 0.5f);
    EXPECT_GE(rect("f11", "y"), 48.0f);

    // Down: the bar is back.
    run("native.injectKeyboard(nil)");
    frames();
    EXPECT_EQ(viewBottom(), safeBottom - barH);
    EXPECT_EQ(rect("d1", "y") + rect("d1", "height"), safeBottom);
    bar = extentOf(rgb(0x123456));
    ASSERT_TRUE(bar.found());
    EXPECT_NEAR(bar.maxY, phoneH, 1.0f);
}

// A NavigationBar at the bottom of a Column that fills the window: the same, the bar laid out at the height it shows.
// A snackbar sits above what shows of the bar, and above the keyboard once the bar is covered.
TEST_F(NavigationSuiteTest, TheKeyboardSlidesOverANavigationBarInAColumn) {
    run(std::string{formPage});
    run(R"(
        root = ApplicationWindow { padding = 0, spacing = 0, scrollable = false,
            Column { width = "fill", height = "fill", spacing = 0, view,
                NavigationBar { id = "bar", color = "#123456",
                    NavigationItem { "One", id = "d1", icon = "home" },
                    NavigationItem { "Two", id = "d2", icon = "list" } } } })");
    phone(411, phoneH, 48, 0, gestureBar, 0);
    const auto viewBottom = [&] { return rect("view", "y") + rect("view", "height"); };
    EXPECT_EQ(viewBottom(), safeBottom - barH);
    EXPECT_EQ(rect("bar", "y"), safeBottom - barH);
    EXPECT_EQ(rect("bar", "height"), barH);

    run(std::format("native.injectKeyboard({})", gestureBar + 30.0f));
    frames();
    EXPECT_EQ(viewBottom(), safeBottom - barH);
    EXPECT_EQ(rect("bar", "y"), safeBottom - barH);
    EXPECT_EQ(rect("bar", "height"), barH - 30.0f);
    EXPECT_EQ(rect("d1", "y"), safeBottom - barH);
    Extent bar = extentOf(rgb(0x123456));
    ASSERT_TRUE(bar.found());
    EXPECT_NEAR(bar.maxY, safeBottom - 30.0f, 1.0f);
    run("ui.snackbar('Hello')");
    frames(30);
    auto snack = snackbarWindow();
    ASSERT_TRUE(snack.has_value());
    EXPECT_LE(snack->second.y, safeBottom - barH);
    EXPECT_GT(snack->second.y, safeBottom - barH - 40.0f);

    constexpr float keyboardH = 320.0f;
    run(std::format("native.injectKeyboard({})", keyboardH));
    frames();
    EXPECT_EQ(viewBottom(), phoneH - keyboardH);
    EXPECT_EQ(rect("bar", "height"), 0.0f);
    EXPECT_FALSE(extentOf(rgb(0x123456)).found());
    snack = snackbarWindow();
    ASSERT_TRUE(snack.has_value());
    EXPECT_LE(snack->second.y, phoneH - keyboardH);
    EXPECT_GT(snack->second.y, phoneH - keyboardH - 40.0f);
    run("ui.__overlays[1].shownAt = -1");
    frames(20);

    run("native.injectKeyboard(nil)");
    frames();
    EXPECT_EQ(viewBottom(), safeBottom - barH);
    EXPECT_EQ(rect("bar", "height"), barH);
    click("f11");
    ASSERT_TRUE(editing());
    run(std::format("native.injectKeyboard({})", keyboardH));
    frames(4);
    ASSERT_TRUE(editing());
    EXPECT_LE(rect("f11", "y") + rect("f11", "height"), phoneH - keyboardH + 0.5f);
}

// A desktop has no keyboard: a bar at the bottom of a Column is as it was; and a NavigationBar that isn't along the
// safe area's bottom (here at the top of the page) keeps its height while the keyboard is up.
TEST_F(NavigationSuiteTest, ABarAwayFromTheBottomIsLeftAlone) {
    run(R"(
        root = ApplicationWindow { padding = 0, spacing = 0, scrollable = false,
            Column { width = "fill", height = "fill", spacing = 0,
                NavigationBar { id = "bar", NavigationItem { "One", icon = "home" } },
                Column { id = "page", width = "fill", height = "fill", Text { "Page" } } } })");
    phone(411, phoneH, 48, 0, gestureBar, 0);
    EXPECT_EQ(rect("bar", "height"), barH);
    run("native.injectKeyboard(320)");
    frames();
    EXPECT_EQ(rect("bar", "height"), barH);
    EXPECT_EQ(rect("page", "y") + rect("page", "height"), phoneH - 320.0f);
}
