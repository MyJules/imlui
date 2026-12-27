// Which of a menu's rows open and take the keys, under both designs: a disabled submenu (`split` or not, a menu bar's
// title too) stays closed under the pointer, a click and the keyboard, wherever the menu is. The terminal's is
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

class MenuKeysTest : public ::testing::TestWithParam<const char*> {
protected:
    void SetUp() override {
        luaui::clearErrors();
        run(std::format("theme {{ design = '{}' }}", GetParam()));
        ASSERT_TRUE(applyPendingTheme());
    }
    void TearDown() override {
        EXPECT_TRUE(luaui::errors().empty()) << luaui::errors().front();
        setZoom(1.0f);
        setTheme(Theme{});
        applyPendingTheme();
    }

    void run(std::string_view code) { ASSERT_EQ(m_h.run(code), "") << code; }
    void frames(int n) { m_h.renderFrames("root", n); }
    /// Shows `rows` as a menu bar's menu ("bar"), a Button's `menu` ("button") or a contextMenu ("context"), open.
    void openMenu(std::string_view rows, std::string_view kind = "button") {
        run("root = nil; collectgarbage()"); // the last menu's elements, and their ids
        const std::string menu = std::format("Menu {{ title = 'File', {} }}", rows);
        run(std::format("root = Window {{ title = 'Window', x = 0, y = 0, width = 500, height = 500, {} }}",
                        kind == "bar"      ? std::format("menuBar = MenuBar {{ {} }}", menu)
                        : kind == "button" ? std::format("Button {{ id = 'at', 'Open', menu = {} }}", menu)
                                           : std::format("Text {{ id = 'at', 'Open', contextMenu = {} }}", menu)));
        frames(3);
        const ImVec2 at = kind == "bar" ? barTitle(0) : rect("at").GetCenter();
        click(at, kind == "context" ? ImGuiMouseButton_Right : ImGuiMouseButton_Left);
        ASSERT_EQ(depth(), 1) << kind;
        move({1190.0f, 1190.0f}); // over no row
    }
    /// A point in the menu bar's title `n`, each four letters or so.
    ImVec2 barTitle(int n) {
        for (const ImGuiWindow* w : ImGui::GetCurrentContext()->Windows)
            if (w->Active && (w->Flags & ImGuiWindowFlags_MenuBar) != 0) {
                const ImRect bar = w->MenuBarRect();
                return {bar.Min.x + dp(20.0f) + static_cast<float>(n) * dp(45.0f), bar.GetCenter().y};
            }
        ADD_FAILURE() << "no menu bar";
        return {};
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
        frames(3);
    }
    void click(ImVec2 at, ImGuiMouseButton button = ImGuiMouseButton_Left) {
        move(at);
        for (const bool down : {true, false}) {
            ImGui::GetIO().AddMouseButtonEvent(button, down);
            frames(5);
        }
    }
    void press(ImGuiKey key) {
        for (const bool down : {true, false}) {
            ImGui::GetIO().AddKeyEvent(key, down);
            frames(3);
        }
    }
    void closeAll() {
        for (int i = 0; i < 4 && depth() > 0; ++i)
            press(ImGuiKey_Escape);
        ASSERT_EQ(depth(), 0);
    }
    /// How many menus are open, one in the other.
    static int depth() { return ImGui::GetCurrentContext()->OpenPopupStack.Size; }

    /// The one of the rows `ids` that has the focus ring; ">" after it: a split row's arrow part.
    std::string focused(std::initializer_list<std::string_view> ids) {
        const ImGuiContext& g = *ImGui::GetCurrentContext();
        if (!g.NavWindow || g.NavId == 0 || !g.NavCursorVisible) return "none";
        ImRect at = g.NavWindow->NavRectRel[0];
        at.Translate(g.NavWindow->DC.CursorStartPos);
        for (const std::string_view id : ids) {
            const ImRect row = rect(id);
            if (at.GetCenter().y < row.Min.y || at.GetCenter().y > row.Max.y) continue;
            return std::string{id} + (at.Min.x > row.GetCenter().x ? ">" : "");
        }
        return "elsewhere";
    }
    /// Presses `key` until the focus is on `want` (focused()).
    void focus(std::string_view want, std::initializer_list<std::string_view> ids, ImGuiKey key = ImGuiKey_DownArrow) {
        for (int i = 0; i < 12 && focused(ids) != want; ++i)
            press(key);
        ASSERT_EQ(focused(ids), want);
    }

    test::HeadlessFrame m_h{test::HeadlessFrame::Options{.width = 1200.0f, .height = 1200.0f, .builtins = true}};
};

constexpr std::string_view disabledRows = R"(
    MenuItem { id = "a", "One" },
    Menu { id = "off", title = "Off", enabled = false, MenuItem { "In" } },
    Menu { id = "offSplit", title = "Off", split = true, enabled = false,
           onClicked = function() chosen = true end, MenuItem { "In" } },
    MenuItem { id = "b", "Two" })";

} // namespace

TEST_P(MenuKeysTest, ADisabledSubmenuStaysClosedUnderThePointer) {
    for (const std::string_view kind : {"bar", "button", "context"}) {
        SCOPED_TRACE(kind);
        openMenu(disabledRows, kind);
        for (const std::string_view id : {"off", "offSplit"}) {
            const ImRect row = rect(id);
            for (const float x : {row.Min.x + dp(20.0f), row.Max.x - dp(14.0f)}) { // the label, the arrow
                SCOPED_TRACE(std::format("{} at {}", id, x - row.Min.x));
                move({x, row.GetCenter().y});
                frames(40);
                EXPECT_EQ(depth(), 1);
                click({x, row.GetCenter().y});
                frames(10);
                EXPECT_EQ(depth(), 1);
            }
        }
        run("assert(not chosen)");
        closeAll();
    }
}

// The arrows go past it, and one that is disabled as it has the focus doesn't open, not for a frame.
TEST_P(MenuKeysTest, ADisabledSubmenuStaysClosedWithTheKeyboard) {
    openMenu(disabledRows);
    focus("a", {"a", "off", "offSplit", "b"});
    press(ImGuiKey_DownArrow);
    EXPECT_EQ(focused({"a", "off", "offSplit", "b"}), "b");
    press(ImGuiKey_UpArrow);
    EXPECT_EQ(focused({"a", "off", "offSplit", "b"}), "a");
    closeAll();

    for (const std::string_view split : {"false", "true"})
        for (const ImGuiKey key : {ImGuiKey_RightArrow, ImGuiKey_Enter, ImGuiKey_Space}) {
            SCOPED_TRACE(std::format("split {}, key {}", split, static_cast<int>(key)));
            openMenu(std::format(R"(MenuItem {{ id = "a", "One" }},
                Menu {{ id = "sub", title = "Sub", split = {}, onClicked = function() chosen = true end,
                        MenuItem {{ "In" }} }})",
                                 split));
            const std::string_view part = split == "true" ? "sub>" : "sub";
            focus(part, {"a", "sub"});
            run("ids.sub.enabled = false");
            frames(1);
            for (const bool down : {true, false}) {
                ImGui::GetIO().AddKeyEvent(key, down);
                for (int i = 0; i < 4; ++i) {
                    frames(1);
                    EXPECT_EQ(depth(), 1);
                }
            }
            run("assert(not chosen)");
            closeAll();
        }
}

TEST_P(MenuKeysTest, ASubmenuThatIsDisabledWhileOpenCloses) {
    openMenu(R"(Menu { id = "sub", title = "Sub", MenuItem { "In" } }, MenuItem { "One" })");
    move(rect("sub").GetCenter());
    frames(30);
    ASSERT_EQ(depth(), 2);
    run("ids.sub.enabled = false");
    frames(30);
    EXPECT_EQ(depth(), 1);
}

// A menu bar opens the title under the pointer while another of its menus is open, and the one with the focus by Down.
TEST_P(MenuKeysTest, ADisabledTitleOfAMenuBarStaysClosed) {
    for (const bool enabled : {true, false}) {
        SCOPED_TRACE(enabled);
        run("root = nil; collectgarbage()");
        run(std::format(
            R"(root = Window {{ title = "Window", x = 0, y = 0, width = 500, height = 500, menuBar = MenuBar {{
            Menu {{ title = "File", MenuItem {{ "One" }} }},
            Menu {{ title = "Edit", enabled = {}, MenuItem {{ "Two" }} }} }} }})",
            enabled));
        frames(3);
        click(barTitle(1));
        EXPECT_EQ(depth(), enabled ? 1 : 0);
        closeAll();
        click(barTitle(0));
        ASSERT_EQ(depth(), 1);
        const ImGuiID file = ImGui::GetCurrentContext()->OpenPopupStack[0].PopupId;
        move(barTitle(1));
        frames(30);
        ASSERT_EQ(depth(), 1);
        EXPECT_EQ(ImGui::GetCurrentContext()->OpenPopupStack[0].PopupId != file, enabled);
        move({1190.0f, 1190.0f});
        closeAll();
    }
}

INSTANTIATE_TEST_SUITE_P(Designs, MenuKeysTest, ::testing::Values("material", "fluent"),
                         [](const auto& info) { return std::string{info.param}; });
