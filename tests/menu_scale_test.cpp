// A menu is as wide as its rows, and a submenu opens at its edge, whatever the scale is and was: a menu with a
// submenu's row kept the width it once had (at a larger zoom, or another menu's, whose window ImGui reuses), and the
// submenu opened at that far edge. In a menu bar, under a Button and as a contextMenu, with a split row too, under
// both designs. The terminal's is TerminalMenu.* (tests/terminal/skin_test.cpp).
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
        run(std::format(R"(
            local function rows(name)
                return MenuItem {{ id = name .. "Row", "Add to the list...", keys = "Ctrl+Shift+O" }},
                    Menu {{ id = name .. "Sub", title = "Recent", split = {}, MenuItem {{ "One" }}, MenuItem {{ "Two" }} }},
                    Divider {{}},
                    MenuItem {{ "Exit" }}
            end
            local function menu(name, title)
                local row, sub, line, last = rows(name)
                return Menu {{ title = title, row, sub, line, last }}
            end
            root = Window {{ title = "Window", x = 500, y = 0, width = 700, height = 700,
                menuBar = MenuBar {{
                    menu("bar", "File"),
                    Menu {{ title = "View", MenuItem {{ "A row that is a good deal longer than all the others are" }},
                           Menu {{ title = "More", MenuItem {{ "Three" }} }} }},
                }},
                Button {{ id = "button", "Open", menu = menu("button") }},
                Text {{ id = "area", "Right click", contextMenu = menu("context") }},
            }})",
                        std::get<1>(GetParam())));
        frames(3);
    }
    void TearDown() override {
        EXPECT_TRUE(luaui::errors().empty()) << luaui::errors().front();
        setZoom(1.0f);
        setTheme(Theme{});
        applyPendingTheme();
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
    /// The open menu `kind` is as wide as its rows, and its submenu, opened by its row, overlaps its side by ImGui's
    /// overlap and starts at the row.
    void expectFits(std::string_view kind, bool left = false) {
        ASSERT_NE(open(0), nullptr);
        const std::string name{kind};
        const ImRect row = rect(name + "Row");
        EXPECT_NEAR(open(0)->Size.x, row.GetWidth(), 1.0f);
        const ImRect sub = rect(name + "Sub");
        EXPECT_NEAR(sub.GetWidth(), row.GetWidth(), 1.0f);
        move({row.Min.x + 20.0f, row.GetCenter().y});
        move({sub.Max.x - 12.0f * dpiScale(), sub.GetCenter().y}); // a split row's trigger is at its right
        frames(30);
        ASSERT_NE(open(1), nullptr) << "the submenu didn't open";
        const ImRect menu = open(0)->Rect(), child = open(1)->Rect();
        EXPECT_NEAR(menu.GetWidth(), row.GetWidth(), 1.0f);
        const float overlap = ImGui::GetStyle().ItemInnerSpacing.x;
        if (left)
            EXPECT_NEAR(child.Max.x, menu.Min.x + overlap, 1.5f);
        else
            EXPECT_NEAR(child.Min.x, menu.Max.x - overlap, 1.5f);
        EXPECT_NEAR(child.Min.y, sub.Min.y, sub.GetHeight() * 0.5f);
    }

    test::HeadlessFrame m_h{
        test::HeadlessFrame::Options{.width = 1800.0f, .height = 1200.0f, .builtins = true}};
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

INSTANTIATE_TEST_SUITE_P(Designs, MenuScaleTest,
                         ::testing::Combine(::testing::Values("material", "fluent"), ::testing::Bool()), paramName);
