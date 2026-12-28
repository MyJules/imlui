// Material's submenu rows: a plain one (a Menu inside a menu) is a MenuItem's row with a trailing arrow, where a
// `split` one has it: the same height, label, state layers and disabled look, and as wide as its label needs. And a
// submenu's surface is its menu's, at every level: the shadow under it, no border. Read from the vertices drawn. Where
// the submenus open is MenuScaleTest.* (menu_scale_test.cpp).
#include <gtest/gtest.h>

import std;

import imgui;
import lua;
import imlui.color;
import imlui.draw.primitives;
import imlui.lua.errors;
import imlui.skin.material.common;
import imlui.test.headless_frame;
import imlui.theme.dpi;
import imlui.theme.scheme;
import imlui.theme.theme;
import imlui.theme.typography;
import imlui.widgets.theme_access;

using namespace imlui;

namespace {

constexpr std::string_view checkRow = R"(MenuItem { "Check", checked = true })";
constexpr ImU32 alphaMask = 0xFF000000; ///< ImU32's alpha, its top byte

/// A menu with a MenuItem, a plain and a split submenu of the same title, and a disabled submenu.
class MaterialMenuTest : public ::testing::Test {
protected:
    void SetUp() override {
        luaui::clearErrors();
        run("theme { design = 'material' }");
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
    /// Opens a menu of `rows` at `zoom`.
    void show(float zoom, std::string_view rows) {
        setZoom(zoom);
        setTheme(theme());
        applyPendingTheme();
        run("root = nil; collectgarbage()"); // the last menu's elements, and their ids
        run(std::format(R"(root = Window {{ title = "Window", x = 0, y = 0, width = 500, height = 500,
                               Button {{ id = "button", "Open", menu = Menu {{ {} }} }} }})",
                        rows));
        frames(3);
        const ImVec2 at = rect("button").GetCenter();
        m_h.click("root", at.x, at.y, 5);
        ASSERT_NE(open(0), nullptr);
    }
    /// Opens the menu at `zoom`, its rows titled `title`; `checks`: with a checkable row after them.
    void openMenu(float zoom, std::string_view title, bool checks) {
        ASSERT_NO_FATAL_FAILURE(show(zoom, std::format(R"(
            MenuItem {{ id = "item", "{0}" }},
            Menu {{ id = "sub", title = "{0}", MenuItem {{ id = "inner", "One" }}, MenuItem {{ "Two" }} }},
            Menu {{ id = "split", title = "{0}", split = true, MenuItem {{ "One" }} }},
            Menu {{ id = "off", title = "{0}", enabled = false, MenuItem {{ "One" }} }},
            {1})",
                                                       title, checks ? checkRow : "")));
        move({1190.0f, 1190.0f}); // over no row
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
    void press(ImGuiKey key) {
        for (const bool down : {true, false}) {
            ImGui::GetIO().AddKeyEvent(key, down);
            frames(3);
        }
    }
    static const ImGuiWindow* open(int depth) {
        const auto& popups = ImGui::GetCurrentContext()->OpenPopupStack;
        return depth < popups.Size ? popups[depth].Window : nullptr;
    }
    /// What the menu draws in `color` in the row `row`, relative to its top left corner; empty when nothing.
    static std::optional<ImRect> drawn(const ImRect& row, Color color) {
        const ImU32 want = color.u32();
        std::optional<ImRect> out;
        for (const ImDrawVert& v : open(0)->DrawList->VtxBuffer) {
            if (v.col != want || v.pos.y < row.Min.y || v.pos.y > row.Max.y) continue;
            const ImVec2 p{v.pos.x - row.Min.x, v.pos.y - row.Min.y};
            if (out)
                out->Add(p);
            else
                out = ImRect{p, p};
        }
        return out;
    }
    static void expectSame(const std::optional<ImRect>& a, const std::optional<ImRect>& b) {
        ASSERT_TRUE(a && b);
        EXPECT_NEAR(a->Min.x, b->Min.x, 1.0f);
        EXPECT_NEAR(a->Min.y, b->Min.y, 1.0f);
        EXPECT_NEAR(a->Max.x, b->Max.x, 1.0f);
        EXPECT_NEAR(a->Max.y, b->Max.y, 1.0f);
    }
    /// What `list` draws of a shadow, in pixels; empty when nothing.
    static std::optional<ImRect> shadowIn(const ImDrawList& list) {
        const ImU32 rgb = widgets::scheme().shadow.u32() & ~alphaMask;
        std::optional<ImRect> out;
        for (const ImDrawVert& v : list.VtxBuffer) {
            const ImU32 alpha = v.col & alphaMask;
            if ((v.col & ~alphaMask) != rgb || alpha == 0 || alpha == alphaMask) continue;
            if (out)
                out->Add(v.pos);
            else
                out = ImRect{v.pos, v.pos};
        }
        return out;
    }
    /// The menu `depth` has the shadow of a level 2 surface, drawn by its own window before anything else, on the whole
    /// screen; and the first menu's border, corners and color.
    static void expectSurface(int depth) {
        SCOPED_TRACE(depth);
        const ImGuiWindow* menu = open(depth);
        ASSERT_NE(menu, nullptr);
        const ImDrawList& list = *menu->DrawList;
        const auto shadow = shadowIn(list);
        ASSERT_TRUE(shadow) << "no shadow";
        const ImRect rect = menu->Rect();
        const ImVec4 reach = draw::shadowReach(2.0f);
        EXPECT_NEAR(rect.Min.x - shadow->Min.x, reach.x, 1.0f);
        EXPECT_NEAR(shadow->Max.x - rect.Max.x, reach.z, 1.0f);
        EXPECT_NEAR(shadow->Max.y - rect.Max.y, reach.w, 1.0f);
        const ImDrawCmd& first = list.CmdBuffer.front();
        const ImU32 color =
            list.VtxBuffer[static_cast<int>(first.VtxOffset + list.IdxBuffer[static_cast<int>(first.IdxOffset)])].col;
        EXPECT_EQ(color & ~alphaMask, widgets::scheme().shadow.u32() & ~alphaMask);
        EXPECT_LE(first.ClipRect.x, 0.0f);
        EXPECT_GE(first.ClipRect.z, 1200.0f);
        const ImU32 surface = widgets::scheme().surfaceContainer.u32();
        EXPECT_TRUE(std::ranges::any_of(list.VtxBuffer, [&](const ImDrawVert& v) { return v.col == surface; }));
        EXPECT_EQ(menu->WindowBorderSize, 0.0f);
        EXPECT_FLOAT_EQ(menu->WindowRounding, dp(widgets::shape().extraSmall));
    }
    /// A state layer of `opacity` covers the whole row `row`.
    static void expectLayer(const ImRect& row, float opacity) {
        const auto layer = drawn(row, widgets::scheme().onSurface.withAlpha(opacity));
        ASSERT_TRUE(layer) << "no state layer";
        EXPECT_NEAR(layer->Min.x, 0.0f, 1.0f);
        EXPECT_NEAR(layer->Min.y, 0.0f, 1.0f);
        EXPECT_NEAR(layer->Max.x, row.GetWidth(), 1.0f);
        EXPECT_NEAR(layer->Max.y, row.GetHeight(), 1.0f);
    }

    test::HeadlessFrame m_h{test::HeadlessFrame::Options{.width = 1200.0f, .height = 1200.0f, .builtins = true}};
};

} // namespace

TEST_F(MaterialMenuTest, ASubmenusRowIsAMenuItemsWithASplitOnesArrow) {
    const Scheme& s = widgets::scheme();
    for (const bool checks : {false, true})
        for (const float zoom : {0.75f, 1.0f, 1.25f, 1.5f, 2.0f}) {
            SCOPED_TRACE(std::format("{}, {}", zoom, checks ? "checks" : "no checks"));
            ASSERT_NO_FATAL_FAILURE(openMenu(zoom, "Recent", checks));
            const ImRect item = rect("item"), sub = rect("sub"), split = rect("split");
            EXPECT_NEAR(sub.GetHeight(), md::controlHeight(8), 1.0f);
            EXPECT_NEAR(sub.GetHeight(), item.GetHeight(), 1.0f);
            EXPECT_NEAR(sub.GetWidth(), item.GetWidth(), 1.0f);
            EXPECT_NEAR(sub.Min.y, item.Max.y, 1.0f);
            EXPECT_NEAR(split.Min.y, sub.Max.y, 1.0f);
            expectSame(drawn(sub, s.onSurface), drawn(item, s.onSurface));
            const auto arrow = drawn(sub, s.onSurfaceVariant);
            expectSame(arrow, drawn(split, s.onSurfaceVariant));
            // The 24dp arrow, the row's padding from its end and in its middle.
            EXPECT_NEAR(arrow->GetCenter().x, sub.GetWidth() - md::controlPadding(12) - dp(12), dp(3));
            EXPECT_NEAR(arrow->GetCenter().y, sub.GetHeight() * 0.5f, dp(3));
            press(ImGuiKey_Escape);
            ASSERT_EQ(open(0), nullptr);
        }
}

// The menu is as wide as the longest row: its padding, the label, and the arrow.
TEST_F(MaterialMenuTest, ALongTitleSizesTheMenu) {
    constexpr std::string_view title = "A title that is a good deal longer than the least width of a row";
    for (const bool checks : {false, true})
        for (const float zoom : {0.75f, 1.0f, 2.0f}) {
            SCOPED_TRACE(std::format("{}, {}", zoom, checks ? "checks" : "no checks"));
            ASSERT_NO_FATAL_FAILURE(show(zoom, std::format(R"(Menu {{ id = "sub", title = "{}", MenuItem {{ "One" }} }},
                                                              MenuItem {{ "Short" }}, {})",
                                                           title, checks ? checkRow : "")));
            const float pad = md::controlPadding(12);
            const float want =
                pad + (checks ? dp(36) : 0.0f) + draw::measure(TextStyle::BodyLarge, title).x + pad + dp(24) + pad;
            EXPECT_NEAR(rect("sub").GetWidth(), want, 1.0f);
            EXPECT_NEAR(open(0)->Size.x, want, 1.0f);
            press(ImGuiKey_Escape);
            ASSERT_EQ(open(0), nullptr);
        }
}

TEST_F(MaterialMenuTest, ItsStateLayersAreAMenuItems) {
    openMenu(1.0f, "Recent", false);
    const Scheme& s = widgets::scheme();
    const float hover = md::look().hoverOpacity, pressed = md::look().pressedOpacity;
    const ImRect sub = rect("sub");
    EXPECT_FALSE(drawn(sub, s.onSurface.withAlpha(hover)));

    move(sub.GetCenter());
    frames(30);
    ASSERT_NE(open(1), nullptr);
    expectLayer(sub, hover);
    // Pressed.
    ImGui::GetIO().AddMouseButtonEvent(ImGuiMouseButton_Left, true);
    frames(2);
    expectLayer(sub, pressed);
    ImGui::GetIO().AddMouseButtonEvent(ImGuiMouseButton_Left, false);
    frames(2);
    expectLayer(sub, hover);
    // Open, it keeps the layer while the pointer is in the submenu, pressed there too.
    move(rect("inner").GetCenter());
    frames(10);
    ASSERT_NE(open(1), nullptr);
    expectLayer(sub, hover);
    ImGui::GetIO().AddMouseButtonEvent(ImGuiMouseButton_Left, true);
    frames(2);
    expectLayer(sub, hover);
}

// The arrow keys: the row's focus ring, Right opens the submenu, Left closes it and gives the focus back.
TEST_F(MaterialMenuTest, TheKeyboardFocusesOpensAndCloses) {
    openMenu(1.0f, "Recent", false);
    const Color ring = widgets::scheme().secondary;
    const ImRect sub = rect("sub");
    for (int i = 0; i < 3 && !drawn(sub, ring); ++i)
        press(ImGuiKey_DownArrow);
    ASSERT_TRUE(drawn(sub, ring)) << "no focus ring";
    expectLayer(sub, md::look().hoverOpacity); // ImGui's highlight, as a MenuItem's
    EXPECT_EQ(open(1), nullptr);
    press(ImGuiKey_RightArrow);
    ASSERT_NE(open(1), nullptr);
    EXPECT_NEAR(open(1)->Pos.y, sub.Min.y, 1.0f);
    expectLayer(sub, md::look().hoverOpacity);
    press(ImGuiKey_LeftArrow);
    EXPECT_EQ(open(1), nullptr);
    ASSERT_NE(open(0), nullptr);
    EXPECT_TRUE(drawn(sub, ring));
}

TEST_F(MaterialMenuTest, ADisabledOneIsDimAndStaysClosed) {
    openMenu(1.0f, "Recent", false);
    const Scheme& s = widgets::scheme();
    const ImRect off = rect("off"), sub = rect("sub");
    EXPECT_NEAR(off.GetHeight(), sub.GetHeight(), 1.0f);
    EXPECT_FALSE(drawn(off, s.onSurface));
    EXPECT_FALSE(drawn(off, s.onSurfaceVariant));
    const auto dim = drawn(off, md::disabledContent());
    ASSERT_TRUE(dim);
    EXPECT_NEAR(dim->Min.x, drawn(sub, s.onSurface)->Min.x, 1.0f);        // the label
    EXPECT_NEAR(dim->Max.x, drawn(sub, s.onSurfaceVariant)->Max.x, 1.0f); // the arrow
    move(off.GetCenter());
    frames(30);
    EXPECT_EQ(open(1), nullptr);
    EXPECT_FALSE(drawn(off, s.onSurface.withAlpha(md::look().hoverOpacity)));
}

// Material 3's menu is a level 2 surface, a sub-menu's too: a menu bar's menu and each submenu draw its shadow, as the
// Button's menu has it from the button's window, and none has a border.
TEST_F(MaterialMenuTest, ASubmenuIsASurfaceLikeItsMenu) {
    constexpr std::string_view rows = R"(MenuItem { "Open" }, Menu { id = "sub", title = "Recent", MenuItem { "One" },
        Menu { id = "deep", title = "Deeper", MenuItem { "Two" } } })";
    for (const bool bar : {false, true})
        for (const float zoom : {0.75f, 1.0f, 2.0f}) {
            SCOPED_TRACE(std::format("{} at {}", bar ? "bar" : "button", zoom));
            ASSERT_NO_FATAL_FAILURE(show(zoom, rows));
            if (bar) {
                press(ImGuiKey_Escape);
                run("root = nil; collectgarbage()");
                run(std::format(R"(root = Window {{ title = "Bar", x = 0, y = 0, width = 500, height = 500,
                                       menuBar = MenuBar {{ Menu {{ title = "File", {} }} }} }})",
                                rows));
                frames(3);
                const ImGuiWindow* window = nullptr;
                for (const ImGuiWindow* w : ImGui::GetCurrentContext()->Windows)
                    if (w->Active && (w->Flags & ImGuiWindowFlags_MenuBar) != 0) window = w;
                ASSERT_NE(window, nullptr);
                const ImRect title = window->MenuBarRect();
                m_h.click("root", title.Min.x + dp(24), title.GetCenter().y, 5);
                ASSERT_NE(open(0), nullptr);
                expectSurface(0);
            }
            move(rect("sub").GetCenter());
            frames(30);
            ASSERT_NO_FATAL_FAILURE(expectSurface(1));
            move(rect("deep").GetCenter());
            frames(30);
            ASSERT_NO_FATAL_FAILURE(expectSurface(2));
            move({1190.0f, 1190.0f}); // over no row, which would open its submenu again
            for (int i = 0; i < 3; ++i)
                press(ImGuiKey_Escape);
            ASSERT_EQ(open(0), nullptr);
        }
}
