// A menu is as wide as its rows, and a submenu opens at its edge, whatever the scale is and was: a menu with a
// submenu's row kept the width it once had (at a larger zoom, or another menu's, whose window ImGui reuses), and the
// submenu opened at that far edge. In a menu bar, under a Button and as a contextMenu, with a split row too, under
// both designs. And a submenu lies the submenuGap token beside its menu, on either side and at every level, while the
// pointer still gets into it. The third level goes on to the side the second opened at. The terminal's is
// TerminalMenu.* (tests/terminal/skin_test.cpp).
#include <gtest/gtest.h>

import std;

import imgui;
import lua;
import imlui.lua.errors;
import imlui.test.headless_frame;
import imlui.theme.dpi;
import imlui.theme.theme;

using namespace imlui;

namespace {

/// The design, and whether the submenu's row is split.
class MenuScaleTest : public ::testing::TestWithParam<std::tuple<const char*, bool>> {
protected:
    void SetUp() override {
        luaui::clearErrors();
        run(std::format("theme {{ design = '{}' }}", std::get<0>(GetParam())));
        ASSERT_TRUE(applyPendingTheme());
        showAt(500);
    }
    void TearDown() override {
        EXPECT_TRUE(luaui::errors().empty()) << luaui::errors().front();
        setZoom(1.0f);
        setTheme(Theme{});
        applyPendingTheme();
    }

    /// Shows the window with the menus, its left edge at `x` dp.
    void showAt(int x) {
        run("root = nil; collectgarbage()"); // the last one's elements, and their ids
        run(std::format(R"(
            local function rows(name)
                return MenuItem {{ id = name .. "Row", "Add to the list...", keys = "Ctrl+Shift+O" }},
                    Menu {{ id = name .. "Sub", title = "Recent", split = {0}, MenuItem {{ "One" }},
                        Menu {{ id = name .. "Deep", title = "Deeper", split = {0}, MenuItem {{ "Deepest" }} }},
                        MenuItem {{ "Two" }} }},
                    Divider {{}},
                    MenuItem {{ "Exit" }}
            end
            local function menu(name, title)
                local row, sub, line, last = rows(name)
                return Menu {{ title = title, row, sub, line, last }}
            end
            root = Window {{ title = "Window at {1}", x = {1}, y = 0, width = 700, height = 700,
                menuBar = MenuBar {{
                    menu("bar", "File"),
                    Menu {{ title = "View", MenuItem {{ "A row that is a good deal longer than all the others are" }},
                           Menu {{ title = "More", MenuItem {{ "Three" }} }} }},
                }},
                Button {{ id = "button", "Open", menu = menu("button") }},
                Button {{ id = "long", "Long", menu = Menu {{
                    Menu {{ id = "longSub", title = "Recent", split = {0}, MenuItem {{ "One" }} }},
                    MenuItem {{ "1" }}, MenuItem {{ "2" }}, MenuItem {{ "3" }}, MenuItem {{ "4" }}, MenuItem {{ "5" }},
                    MenuItem {{ "6" }}, MenuItem {{ "7" }}, MenuItem {{ "8" }}, MenuItem {{ "9" }} }} }},
                Button {{ id = "wide", "Wide", menu = Menu {{
                    Menu {{ id = "wideSub", title = "Recent", split = {0},
                        Menu {{ id = "wideDeep", title = "Deeper", split = {0},
                            MenuItem {{ "Wider than the room at a side" }} }} }} }} }},
                Text {{ id = "area", "Right click", contextMenu = menu("context") }},
            }})",
                        std::get<1>(GetParam()), x));
        frames(3);
    }
    void run(std::string_view code) { ASSERT_EQ(m_h.run(code), "") << code; }
    void frames(int n) { m_h.renderFrames("root", n); }
    /// Changes the zoom as the Engine does between frames.
    void zoomTo(float zoom) {
        setZoom(zoom);
        setTheme(theme());
        ASSERT_TRUE(applyPendingTheme());
        frames(3);
    }
    /// Sets the submenuGap token, in dp.
    void gapTo(float gap) {
        m_gap = gap;
        run(std::format("theme {{ design = '{}', tokens = {{ submenuGap = {} }} }}", std::get<0>(GetParam()), gap));
        applyPendingTheme();
        frames(3);
    }
    /// Where the element `id` is, in pixels.
    ImRect rect(std::string_view id) {
        EXPECT_EQ(m_h.run(std::format("r = rectOf(ids['{}']); out = r and ('%f %f %f %f'):format(r.x, r.y, r.width, "
                                      "r.height) or ''",
                                      id)),
                  "");
        m_h.pushName("out");
        std::istringstream s{std::string{lua::tostring(m_h.state(), -1)}};
        lua::pop(m_h.state());
        float x = 0, y = 0, w = 0, h = 0;
        EXPECT_TRUE(s >> x >> y >> w >> h) << id << " isn't shown";
        const float scale = dpiScale();
        return {x * scale, y * scale, (x + w) * scale, (y + h) * scale};
    }
    void move(ImVec2 to) {
        ImGui::GetIO().AddMousePosEvent(to.x, to.y);
        frames(2);
    }
    static const ImGuiWindow* open(int depth) {
        const auto& popups = ImGui::GetCurrentContext()->OpenPopupStack;
        return depth < popups.Size ? popups[depth].Window : nullptr;
    }
    void closeAll() {
        // A click in the empty part of the window: the pointer leaves the submenu's row, which would open it again.
        m_h.click("root", 530.0f, 680.0f, 3);
        ASSERT_EQ(open(0), nullptr);
    }
    /// Closes the menus wherever they are, over closeAll()'s place too.
    void escapeAll() {
        move({1790.0f, 1190.0f});
        for (int i = 0; i < 3 && open(0); ++i)
            press(ImGuiKey_Escape);
        ASSERT_EQ(open(0), nullptr);
    }
    void press(ImGuiKey key) {
        for (const bool down : {true, false}) {
            ImGui::GetIO().AddKeyEvent(key, down);
            frames(3);
        }
    }
    /// Opens the menu bar's menu `title`: clicks along the bar until it is the one that opened.
    void openBar(std::string_view title) {
        const ImGuiWindow* window = nullptr;
        for (const ImGuiWindow* w : ImGui::GetCurrentContext()->Windows)
            if (w->Active && (w->Flags & ImGuiWindowFlags_MenuBar) != 0) window = w;
        ASSERT_NE(window, nullptr);
        const ImRect bar = window->MenuBarRect();
        for (float x = bar.Min.x + 8.0f * dpiScale(); x < bar.Max.x; x += 16.0f * dpiScale()) {
            m_h.click("root", x, (bar.Min.y + bar.Max.y) * 0.5f, 3);
            if (open(0) && std::string_view{open(0)->Name}.starts_with(title)) return;
            closeAll();
        }
        FAIL() << title << " didn't open";
    }
    void openMenu(std::string_view kind) {
        if (kind == "bar") return openBar("File");
        const ImVec2 at = rect(kind == "button" ? "button" : "area").GetCenter();
        if (kind == "button") return m_h.click("root", at.x, at.y, 5);
        move(at);
        for (const bool down : {true, false}) {
            ImGui::GetIO().AddMouseButtonEvent(ImGuiMouseButton_Right, down);
            frames(3);
        }
    }
    [[nodiscard]] static bool fluent() { return std::string_view{std::get<0>(GetParam())} == "fluent"; }
    [[nodiscard]] static bool split() { return std::get<1>(GetParam()); }
    /// Points at a submenu's row; a split row's trigger is at its right.
    void hover(const ImRect& row) {
        move({row.Min.x + 20.0f, row.GetCenter().y});
        move({row.Max.x - 12.0f * dpiScale(), row.GetCenter().y});
        frames(30);
    }
    /// The menu at `depth` + 1 lies exactly the gap, in whole pixels, beside the one at `depth`.
    void expectBeside(int depth, bool left = false) const {
        ASSERT_NE(open(depth + 1), nullptr) << "the submenu didn't open";
        const ImRect menu = open(depth)->Rect(), child = open(depth + 1)->Rect();
        const float gap = std::round(dp(m_gap));
        if (left)
            EXPECT_FLOAT_EQ(menu.Min.x - child.Max.x, gap);
        else
            EXPECT_FLOAT_EQ(child.Min.x - menu.Max.x, gap);
    }
    /// The menu at `depth` starts where its design has it, from the row `row` that opened it.
    static void expectTop(int depth, const ImRect& row) {
        const float top = open(depth)->Pos.y;
        if (fluent())
            EXPECT_NEAR(top, row.Min.y + dp(1.0f), 1.0f); // the row's highlight
        else
            EXPECT_NEAR(top, row.Min.y, 1.0f);
    }
    /// Moves the pointer to `to` in steps of `step` pixels, a frame each: a hand's way there.
    void travel(ImVec2 to, float step = 8.0f) {
        const ImVec2 from = ImGui::GetIO().MousePos;
        const float dx = to.x - from.x, dy = to.y - from.y;
        const int steps = static_cast<int>(std::ceil(std::hypot(dx, dy) / step));
        for (int i = 1; i <= steps; ++i) {
            const float t = static_cast<float>(i) / static_cast<float>(steps);
            ImGui::GetIO().AddMousePosEvent(from.x + dx * t, from.y + dy * t);
            frames(1);
        }
    }
    /// The open menu `kind` is as wide as its rows, and its submenu, opened by its row, lies beside it and starts at
    /// the row.
    void expectFits(std::string_view kind, bool left = false) {
        ASSERT_NE(open(0), nullptr);
        const std::string name{kind};
        const ImRect row = rect(name + "Row");
        EXPECT_NEAR(open(0)->Size.x, row.GetWidth(), 1.0f);
        const ImRect sub = rect(name + "Sub");
        EXPECT_NEAR(sub.GetWidth(), row.GetWidth(), 1.0f);
        EXPECT_NEAR(sub.GetHeight(), row.GetHeight(), 1.0f);
        hover(sub);
        ASSERT_NO_FATAL_FAILURE(expectBeside(0, left));
        EXPECT_NEAR(open(0)->Size.x, row.GetWidth(), 1.0f);
        expectTop(1, sub);
        // The third level, beside the second, at whichever side has room.
        const ImRect deep = rect(name + "Deep");
        hover(deep);
        ASSERT_NE(open(2), nullptr) << "the third level didn't open";
        expectBeside(1, open(2)->Pos.x < open(1)->Pos.x);
        expectTop(2, deep);
        for (const int depth : {1, 2}) {
            EXPECT_EQ(open(depth)->WindowBorderSize, open(0)->WindowBorderSize) << depth;
            EXPECT_EQ(open(depth)->WindowRounding, open(0)->WindowRounding) << depth;
        }
    }

    float m_gap = 0.0f; ///< the submenuGap token in effect, dp: both designs' default
    test::HeadlessFrame m_h{test::HeadlessFrame::Options{.width = 1800.0f, .height = 1200.0f, .builtins = true}};
};

std::string paramName(const ::testing::TestParamInfo<MenuScaleTest::ParamType>& info) {
    return std::string{std::get<0>(info.param)} + (std::get<1>(info.param) ? "Split" : "");
}

} // namespace

TEST_P(MenuScaleTest, ASubmenuOpensAtItsMenusEdgeAtEveryScale) {
    for (const std::string_view kind : {"bar", "button", "context"})
        for (const float zoom : {1.0f, 2.0f, 1.0f, 1.5f, 1.25f, 0.75f, 1.0f}) {
            SCOPED_TRACE(std::format("{} at {}", kind, zoom));
            zoomTo(zoom);
            openMenu(kind);
            expectFits(kind);
            closeAll();
        }
}

// The gap is the token's at every scale, level and side, and 0 is edge to edge.
TEST_P(MenuScaleTest, TheGapIsTheTokens) {
    for (const float gap : {0.0f, 10.0f})
        for (const std::string_view kind : {"bar", "button", "context"})
            for (const float zoom : {0.75f, 1.0f, 1.25f, 1.5f, 2.0f})
                for (const bool left : {false, true}) {
                    SCOPED_TRACE(std::format("{} dp, {} at {}, {}", gap, kind, zoom, left ? "left" : "right"));
                    m_h.setSize(1800.0f, 1200.0f);
                    zoomTo(zoom);
                    gapTo(gap);
                    openMenu(kind);
                    ASSERT_NE(open(0), nullptr);
                    if (left) m_h.setSize(open(0)->Rect().Max.x + 20.0f, 1200.0f);
                    frames(3);
                    expectFits(kind, left);
                    m_h.setSize(1800.0f, 1200.0f);
                    escapeAll();
                }
}

TEST_P(MenuScaleTest, AnOpenMenuFollowsTheScale) {
    for (const std::string_view kind : {"bar", "button", "context"}) {
        SCOPED_TRACE(kind);
        zoomTo(2.0f);
        openMenu(kind);
        zoomTo(1.0f);
        expectFits(kind);
        closeAll();
    }
}

// Where the second level had to open at the left, the third goes on to the left, not back over the first menu.
TEST_P(MenuScaleTest, TheThirdLevelGoesOnToTheLeft) {
    for (const float gap : {0.0f, 10.0f})
        for (const std::string_view kind : {"bar", "button", "context"})
            for (const float zoom : {0.75f, 1.0f, 1.25f}) {
                SCOPED_TRACE(std::format("{} dp, {} at {}", gap, kind, zoom));
                m_h.setSize(1800.0f, 1200.0f);
                zoomTo(zoom);
                gapTo(gap);
                openMenu(kind);
                ASSERT_NE(open(0), nullptr);
                m_h.setSize(open(0)->Rect().Max.x + 20.0f, 1200.0f);
                frames(3);
                ASSERT_NO_FATAL_FAILURE(expectFits(kind, true));
                expectBeside(1, true);
                EXPECT_GE(open(2)->Pos.x, 0.0f);
                m_h.setSize(1800.0f, 1200.0f);
                escapeAll();
            }
}

// It turns to the other side only without room at its own: to the right after the left, to the left after the right.
TEST_P(MenuScaleTest, TheThirdLevelTurnsWithoutRoom) {
    openMenu("button");
    ASSERT_NE(open(0), nullptr);
    m_h.setSize(open(0)->Rect().Max.x + 20.0f, 1200.0f);
    frames(3);
    ASSERT_NO_FATAL_FAILURE(expectFits("button", true));
    expectBeside(1, true);
    // The window further to the left: the room at the left of the second level is less than the third's width.
    const int shift = static_cast<int>(open(2)->Pos.x) + 40;
    m_h.setSize(1800.0f, 1200.0f);
    escapeAll();
    showAt(500 - shift);
    openMenu("button");
    ASSERT_NE(open(0), nullptr);
    m_h.setSize(open(0)->Rect().Max.x + 20.0f, 1200.0f);
    frames(3);
    ASSERT_NO_FATAL_FAILURE(expectFits("button", true));
    ASSERT_LT(open(1)->Pos.x, open(2)->Size.x);
    expectBeside(1, false);

    m_h.setSize(1800.0f, 1200.0f);
    escapeAll();
    openMenu("button");
    ASSERT_NO_FATAL_FAILURE(expectFits("button"));
    expectBeside(1, false);
    m_h.setSize(open(1)->Rect().Max.x + 20.0f, 1200.0f);
    frames(3);
    expectBeside(0);
    ASSERT_GE(open(1)->Pos.x, open(2)->Size.x);
    expectBeside(1, true);
}

// The second level turning to the left as the window gets narrower takes the third with it.
TEST_P(MenuScaleTest, AnOpenThirdLevelFollowsItsMenu) {
    openMenu("button");
    ASSERT_NO_FATAL_FAILURE(expectFits("button"));
    expectBeside(1, false);
    m_h.setSize(open(0)->Rect().Max.x + 20.0f, 1200.0f);
    frames(3);
    expectBeside(0, true);
    expectBeside(1, true);
}

// Without room at either side the third level lies over the menus, all of it on the screen.
TEST_P(MenuScaleTest, WithoutRoomAtEitherSideItStaysOnTheScreen) {
    showAt(0);
    const ImVec2 at = rect("wide").GetCenter();
    m_h.click("root", at.x, at.y, 5);
    ASSERT_NE(open(0), nullptr);
    hover(rect("wideSub"));
    ASSERT_NO_FATAL_FAILURE(expectBeside(0));
    const float width = open(1)->Rect().Max.x + 20.0f;
    m_h.setSize(width, 1200.0f);
    frames(3);
    hover(rect("wideDeep"));
    ASSERT_NE(open(2), nullptr);
    ASSERT_LT(open(1)->Pos.x, open(2)->Size.x);
    EXPECT_GE(open(2)->Pos.x, 0.0f);
    EXPECT_LE(open(2)->Rect().Max.x, width);
}

// The menus of a bar share ImGui's window: one after a wider one.
TEST_P(MenuScaleTest, AMenuAfterAWiderOneIsAsWideAsItsRows) {
    openBar("View");
    const float wide = open(0)->Size.x;
    closeAll();
    openBar("File");
    EXPECT_LT(open(0)->Size.x, wide);
    expectFits("bar");
}

TEST_P(MenuScaleTest, WithoutRoomAtTheRightItOpensAtTheLeft) {
    for (const float zoom : {1.0f, 2.0f, 1.0f, 0.75f}) {
        SCOPED_TRACE(zoom);
        m_h.setSize(1800.0f, 1200.0f);
        zoomTo(zoom);
        openMenu("bar");
        const float right = open(0)->Pos.x + rect("barRow").GetWidth();
        m_h.setSize(right + 20.0f, 1200.0f);
        frames(3);
        expectFits("bar", true);
        closeAll();
    }
}

// A menu too long for its eight rows scrolls: its scrollbar is a part of it.
TEST_P(MenuScaleTest, ASubmenuLeavesTheScrollbarFree) {
    for (const float zoom : {1.0f, 1.5f}) {
        SCOPED_TRACE(zoom);
        zoomTo(zoom);
        const ImVec2 at = rect("long").GetCenter();
        m_h.click("root", at.x, at.y, 5);
        ASSERT_NE(open(0), nullptr);
        ASSERT_GT(open(0)->ScrollbarSizes.x, 0.0f);
        hover(rect("longSub"));
        ASSERT_NO_FATAL_FAILURE(expectBeside(0));
        EXPECT_GT(open(0)->ScrollbarSizes.x, 0.0f);
        closeAll();
    }
}

// At the bottom edge a submenu moves up to fit, still beside its menu.
TEST_P(MenuScaleTest, AtTheBottomEdgeItMovesUp) {
    openMenu("bar");
    const ImRect sub = rect("barSub");
    m_h.setSize(1800.0f, open(0)->Rect().Max.y + 8.0f);
    frames(3);
    hover(sub);
    ASSERT_NO_FATAL_FAILURE(expectBeside(0));
    EXPECT_LE(open(1)->Rect().Max.y, ImGui::GetIO().DisplaySize.y);
    EXPECT_LT(open(1)->Pos.y, sub.Min.y);
}

// The pointer crosses the gap, where it is over neither menu, on either side, straight and across the rows below, fast
// and slowly; it may rest there, and go back. (Slowly at a slant across the whole menu, to a submenu at the left, is
// left out: ImGui reads the direction from a frame's whole pixels, and a step of 1 down and 2 aside points past the
// submenu from there, with or without a gap.)
TEST_P(MenuScaleTest, ThePointerCrossesTheGap) {
    const ImGuiContext& g = *ImGui::GetCurrentContext();
    for (const std::string_view kind : {"bar", "button", "context"})
        for (const float gap : {4.0f, 24.0f})
            for (const bool left : {false, true})
                for (const float down : {0.0f, 0.7f})
                    for (const float step : {2.0f, 8.0f}) {
                        if (left && down > 0.0f && step < 8.0f) continue;
                        SCOPED_TRACE(
                            std::format("{}, {} dp, {} to {} by {}", kind, gap, left ? "left" : "right", down, step));
                        m_h.setSize(1800.0f, 1200.0f);
                        gapTo(gap);
                        openMenu(kind);
                        ASSERT_NE(open(0), nullptr);
                        if (left) m_h.setSize(open(0)->Rect().Max.x + 20.0f, 1200.0f);
                        frames(3);
                        const ImRect row = rect(std::string{kind} + "Sub");
                        hover(row);
                        ASSERT_NO_FATAL_FAILURE(expectBeside(0, left));
                        const ImGuiID id = g.OpenPopupStack[1].PopupId;
                        const ImRect menu = open(0)->Rect(), to = open(1)->Rect();
                        const float y = down > 0.0f ? to.Min.y + to.GetHeight() * down : row.GetCenter().y + 1.0f;
                        const auto stillOpen = [&] {
                            return g.OpenPopupStack.Size >= 2 && g.OpenPopupStack[1].PopupId == id;
                        };
                        travel({left ? to.Max.x - 30.0f : to.Min.x + 30.0f, y}, step);
                        frames(30);
                        ASSERT_TRUE(stillOpen()) << "the submenu closed on the way";
                        EXPECT_EQ(g.HoveredWindow, open(1));
                        // Back into the gap, a second there, and on to the row.
                        const float middle = left ? (to.Max.x + menu.Min.x) * 0.5f : (menu.Max.x + to.Min.x) * 0.5f;
                        travel({middle, row.GetCenter().y}, step);
                        frames(60);
                        ASSERT_TRUE(stillOpen()) << "the submenu closed under a pointer at rest in the gap";
                        EXPECT_NE(g.HoveredWindow, open(0));
                        EXPECT_NE(g.HoveredWindow, open(1));
                        EXPECT_EQ(g.HoveredId, 0u) << "what lies under the gap is hovered";
                        travel({left ? menu.Min.x + 20.0f : menu.Max.x - 12.0f, row.GetCenter().y}, step);
                        frames(30);
                        EXPECT_EQ(g.HoveredWindow, open(0));
                        if (!split() || !left) EXPECT_TRUE(stillOpen()); // a split row's left part opens nothing
                        m_h.setSize(1800.0f, 1200.0f);
                        closeAll();
                    }
}

// The gap is beside the menus: a click there closes them.
TEST_P(MenuScaleTest, AClickInTheGapClosesTheMenus) {
    gapTo(24.0f);
    openMenu("bar");
    const ImRect sub = rect("barSub");
    hover(sub);
    ASSERT_NO_FATAL_FAILURE(expectBeside(0));
    m_h.click("root", (open(0)->Rect().Max.x + open(1)->Pos.x) * 0.5f, sub.GetCenter().y, 3);
    EXPECT_EQ(open(0), nullptr);
}

// Edge to edge too, on either side, straight and across the rows below.
TEST_P(MenuScaleTest, ThePointerWalksIntoTheSubmenu) {
    gapTo(0.0f);
    for (const bool left : {false, true})
        for (const float down : {0.5f, 0.7f}) {
            SCOPED_TRACE(std::format("{} to {}", left ? "left" : "right", down));
            m_h.setSize(1800.0f, 1200.0f);
            openMenu("bar");
            if (left) m_h.setSize(open(0)->Rect().Max.x + 20.0f, 1200.0f);
            frames(3);
            hover(rect("barSub"));
            ASSERT_NO_FATAL_FAILURE(expectBeside(0, left));
            const ImGuiID id = ImGui::GetCurrentContext()->OpenPopupStack[1].PopupId;
            const ImRect to = open(1)->Rect();
            const float x = left ? to.Max.x - 30.0f : to.Min.x + 30.0f;
            travel({x, down > 0.5f ? to.Min.y + to.GetHeight() * down : rect("barSub").GetCenter().y + 1.0f});
            frames(30);
            ASSERT_GE(ImGui::GetCurrentContext()->OpenPopupStack.Size, 2) << "the submenu closed on the way";
            EXPECT_EQ(ImGui::GetCurrentContext()->OpenPopupStack[1].PopupId, id);
            EXPECT_EQ(ImGui::GetCurrentContext()->HoveredWindow, open(1));
            m_h.setSize(1800.0f, 1200.0f);
            closeAll();
        }
}

TEST_P(MenuScaleTest, TheArrowKeysOpenAndCloseIt) {
    openMenu("bar");
    const ImRect sub = rect("barSub");
    const auto inSub = [&] {
        const ImGuiContext& g = *ImGui::GetCurrentContext();
        const float y = g.NavWindow ? g.NavWindow->Pos.y + g.NavWindow->NavRectRel[0].GetCenter().y : 0.0f;
        return g.NavWindow == open(0) && y >= sub.Min.y && y <= sub.Max.y;
    };
    for (int i = 0; i < 4 && !inSub(); ++i)
        press(ImGuiKey_DownArrow);
    ASSERT_TRUE(inSub());
    for (int i = 0; i < 2 && !open(1); ++i) // a split row's trigger is a step to the right
        press(ImGuiKey_RightArrow);
    ASSERT_NO_FATAL_FAILURE(expectBeside(0));
    press(ImGuiKey_LeftArrow);
    EXPECT_NE(open(0), nullptr);
    EXPECT_EQ(open(1), nullptr);
}

INSTANTIATE_TEST_SUITE_P(Designs, MenuScaleTest,
                         ::testing::Combine(::testing::Values("material", "fluent"), ::testing::Bool()), paramName);
