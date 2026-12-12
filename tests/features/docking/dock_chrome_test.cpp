// The docking feature's dock look (imlui.features.docking.dock_chrome, the skins' DockLooks): Material's and Fluent's
// metrics, the ImGui style under them (an 8dp gap, no overline, no close-all button), and through the headless frame
// harness what the pass draws: a pane per area, ImGui's tabs made transparent and drawn by the look, the selected tab's
// indicator along the bottom of its tab, nothing in the gaps (the background shows), a hovered splitter's handle, and a
// window's tab the look's from the frame after it docks.
#include <gtest/gtest.h>

import std;

import imgui;
import imlui.color;
import imlui.lua.errors;
import imlui.skin.fluent.colors;
import imlui.skin;
import imlui.skin.fluent;
import imlui.theme.dpi;
import imlui.theme.scheme;
import imlui.theme.theme;
import imlui.features.docking.dock_chrome;
import imlui.features.docking.dock_space;
import imlui.features.docking.look;
import imlui.features.docking.neutral;
import imlui.ui.elements.window;
import imlui.test.headless_frame;

using namespace imlui;

namespace {

bool sameColor(Color a, Color b) {
    return std::fabs(a.r - b.r) < 1e-4f && std::fabs(a.g - b.g) < 1e-4f && std::fabs(a.b - b.b) < 1e-4f &&
           std::fabs(a.a - b.a) < 1e-4f;
}

class DockChromeTest : public ::testing::Test {
protected:
    void SetUp() override { ImGui::GetIO().ConfigFlags |= ImGuiConfigFlags_DockingEnable; }
    void TearDown() override {
        setTheme(Theme{});
        applyPendingTheme();
    }
    void run(std::string_view code) { ASSERT_EQ(m_h.run(code), ""); }
    void useDesign(std::string_view design, bool dark) {
        Theme t;
        t.design = std::string{design};
        t.dark = dark;
        t.scheme = generateScheme(t.seed, dark);
        setTheme(std::move(t));
        applyPendingTheme();
    }
    DockSpace* space(const char* name) { return m_h.instance<DockSpace>(name); }
    ImGuiDockNode* areaNode(const char* name, std::string_view area) {
        for (const auto& [n, id] : space(name)->areas())
            if (n == area) return ImGui::DockBuilderGetNode(id);
        return nullptr;
    }

    test::HeadlessFrame m_h{test::HeadlessFrame::Options{.builtins = true}};
};

constexpr std::string_view editor = R"(
    root = Column {
        DockSpace { id = "ds", name = "editor", layout = { split = "left", ratio = 0.3, "side", "main" } },
        Window { id = "scene", title = "Scene", dock = "side" },
        Window { id = "assets", title = "Assets", dock = "side" },
        Window { id = "view", title = "View", dock = "editor" },
    })";

} // namespace

TEST_F(DockChromeTest, MaterialIsThePaneLayout) {
    useDesign("material", true);
    const docking::DockChrome c = docking::dockLook().chrome();
    const Scheme& s = theme().scheme;
    EXPECT_TRUE(sameColor(c.pane, s.surfaceContainerLow)); // a Window's background
    EXPECT_TRUE(sameColor(c.pane, skin().windowChrome().background));
    EXPECT_FLOAT_EQ(c.paneRounding, dp(12));
    EXPECT_TRUE(sameColor(c.background, s.surface)); // the app's background: ImGui's WindowBg under Material
    EXPECT_FALSE(c.dockSpace.has_value());           // a DockSpace shows the app's background
    EXPECT_TRUE(sameColor(c.divider, s.outlineVariant));
    EXPECT_FLOAT_EQ(c.dividerSize, std::max(1.0f, std::round(dp(1))));
    // Secondary tabs: a straight primary line under the whole tab.
    EXPECT_TRUE(sameColor(c.indicator, s.primary));
    EXPECT_FLOAT_EQ(c.indicatorSize, std::round(dp(2)));
    EXPECT_FLOAT_EQ(c.indicatorInset, 0.0f);
    EXPECT_FLOAT_EQ(c.indicatorRounding, 0.0f);
    EXPECT_TRUE(sameColor(c.handleActive, s.primary));
    EXPECT_GT(c.handleSize, 0.0f);
    EXPECT_GT(c.handleActiveLength, c.handleLength);
}

TEST_F(DockChromeTest, FluentIsATabListOnPanes) {
    useDesign("fluent", false);
    const docking::DockChrome c = docking::dockLook().chrome();
    const fluent::Colors f = fluent::colorsFor(theme());
    EXPECT_TRUE(sameColor(c.pane, f.neutralBackground1));
    EXPECT_TRUE(sameColor(c.pane, skin().windowChrome().background));
    EXPECT_FLOAT_EQ(c.paneRounding, dp(8)); // borderRadiusXLarge, a Window's
    // The panes lie on neutralBackground3, a step under the app's neutralBackground2, in a DockSpace too.
    EXPECT_TRUE(sameColor(c.background, f.neutralBackground3));
    ASSERT_TRUE(c.dockSpace.has_value());
    EXPECT_TRUE(sameColor(*c.dockSpace, f.neutralBackground3));
    EXPECT_FLOAT_EQ(c.dividerSize, 0.0f);
    EXPECT_TRUE(sameColor(c.indicator, f.compoundBrandStroke));
    EXPECT_FLOAT_EQ(c.indicatorSize, std::round(dp(3)));
    EXPECT_FLOAT_EQ(c.indicatorInset, dp(12));
    EXPECT_FLOAT_EQ(c.indicatorRounding, c.indicatorSize * 0.5f);
    EXPECT_TRUE(sameColor(c.handleActive, f.compoundBrandStroke));
}

TEST_F(DockChromeTest, TheStyleHasAnEightDpGapAndNoTabOverline) {
    for (const char* design : {"material", "fluent"}) {
        useDesign(design, true);
        const ImGuiStyle& st = ImGui::GetStyle();
        EXPECT_FLOAT_EQ(st.DockingSeparatorSize, std::trunc(dp(8))) << design;
        EXPECT_FLOAT_EQ(st.TabBarOverlineSize, 0.0f) << design;
        EXPECT_FALSE(st.DockingNodeHasCloseButton) << design;
        EXPECT_EQ(st.WindowMenuButtonPosition, ImGuiDir_None) << design;
    }
}

TEST_F(DockChromeTest, TheIndicatorLiesAlongTheBottomOfTheTab) {
    docking::DockChrome c;
    c.indicatorSize = 2.0f;
    c.indicatorInset = 0.0f;
    ImRect r = dock_chrome::indicatorRect({100, 20}, {180, 52}, c);
    EXPECT_FLOAT_EQ(r.Min.x, 100.0f);
    EXPECT_FLOAT_EQ(r.Max.x, 180.0f);
    EXPECT_FLOAT_EQ(r.Min.y, 50.0f);
    EXPECT_FLOAT_EQ(r.Max.y, 52.0f);
    // Fluent's inset, at most a quarter of a narrow tab.
    c.indicatorSize = 3.0f;
    c.indicatorInset = 12.0f;
    r = dock_chrome::indicatorRect({100, 20}, {180, 52}, c);
    EXPECT_FLOAT_EQ(r.Min.x, 112.0f);
    EXPECT_FLOAT_EQ(r.Max.x, 168.0f);
    EXPECT_FLOAT_EQ(r.Min.y, 49.0f);
    r = dock_chrome::indicatorRect({100, 20}, {120, 52}, c);
    EXPECT_FLOAT_EQ(r.Min.x, 105.0f);
    EXPECT_FLOAT_EQ(r.Max.x, 115.0f);
}

TEST_F(DockChromeTest, TheHostColorsAreTransparentWhileImGuiDrawsADockSpace) {
    // The gaps (WindowBg under a splitter, Border at rest), the tab bar row (TitleBg*) and its line, an empty area.
    for (const ImGuiCol c : {ImGuiCol_WindowBg, ImGuiCol_Border, ImGuiCol_ResizeGripHovered, ImGuiCol_ResizeGripActive,
                             ImGuiCol_TitleBg, ImGuiCol_TitleBgActive, ImGuiCol_TabSelected, ImGuiCol_DockingEmptyBg})
        EXPECT_NE(std::ranges::find(dock_chrome::hostColors, c), dock_chrome::hostColors.end()) << c;
    useDesign("material", true);
    ImGui::NewFrame();
    ImGui::Begin("host test");
    dock_chrome::pushHostStyle();
    for (const ImGuiCol c : dock_chrome::hostColors)
        EXPECT_EQ(ImGui::GetStyle().Colors[c].w, 0.0f) << c;
    EXPECT_EQ(ImGui::GetStyle().TabBarBorderSize, 0.0f);
    dock_chrome::popHostStyle();
    EXPECT_GT(ImGui::GetStyle().Colors[ImGuiCol_WindowBg].w, 0.0f);
    ImGui::End();
    ImGui::Render();
}

TEST_F(DockChromeTest, TheSkinDrawsTheTabsAndTheSelectedOnesIndicator) {
    useDesign("material", true);
    run(editor);
    m_h.renderFrames("root", 4);
    EXPECT_TRUE(luaui::errors().empty());
    EXPECT_TRUE(dock_chrome::installed());
    const ImGuiDockNode* side = areaNode("ds", "side");
    ASSERT_NE(side, nullptr);
    ASSERT_EQ(side->Windows.Size, 2);
    // ImGui's own tabs are transparent (labels included): the skin draws them.
    for (const ImGuiWindow* w : side->Windows) {
        EXPECT_TRUE(dock_chrome::drawsTab(w->ID)) << w->Name;
        EXPECT_EQ(w->DockStyle.Colors[0], 0u) << w->Name; // ImGuiWindowDockStyleCol_Text
    }
    const docking::DockChrome c = docking::dockLook().chrome();
    const dock_chrome::AreaLook look = dock_chrome::areaLook(*side, c);
    EXPECT_FLOAT_EQ(look.pane.Min.x, side->Pos.x);
    EXPECT_FLOAT_EQ(look.pane.Max.y, side->Pos.y + side->Size.y);
    ASSERT_EQ(look.tabs.size(), 2u);
    const auto selected = std::ranges::find_if(look.tabs, [](const docking::DockTab& t) { return t.selected; });
    ASSERT_NE(selected, look.tabs.end());
    EXPECT_EQ(std::ranges::count_if(look.tabs, [](const docking::DockTab& t) { return t.selected; }), 1);
    EXPECT_FALSE(selected->label.empty());
    // The tabs sit at the top of the pane, inside it.
    EXPECT_FLOAT_EQ(selected->min.y, side->Pos.y);
    EXPECT_GT(selected->max.y, selected->min.y);
    EXPECT_GE(selected->min.x, side->Pos.x);
    // The indicator: under the selected tab's whole width (Material's secondary tabs), along its bottom.
    ASSERT_TRUE(look.indicator.has_value());
    EXPECT_FLOAT_EQ(look.indicator->Min.x, selected->min.x);
    EXPECT_FLOAT_EQ(look.indicator->Max.x, selected->max.x);
    EXPECT_FLOAT_EQ(look.indicator->Max.y, selected->max.y);
    EXPECT_FLOAT_EQ(look.indicator->GetHeight(), c.indicatorSize);
    // The divider under the bar spans the pane.
    ASSERT_TRUE(look.divider.has_value());
    EXPECT_FLOAT_EQ(look.divider->Min.x, look.pane.Min.x);
    EXPECT_FLOAT_EQ(look.divider->Max.x, look.pane.Max.x);
    EXPECT_FLOAT_EQ(look.divider->Max.y, selected->max.y);
    // The label lies inside the tab's padding.
    EXPECT_GT(selected->labelMin, selected->min.x);
    EXPECT_LT(selected->labelMax, selected->max.x);
}

TEST_F(DockChromeTest, TheGapBetweenAreasIsTheBackground) {
    useDesign("material", true);
    run(editor);
    m_h.renderFrames("root", 4);
    const ImGuiDockNode* side = areaNode("ds", "side");
    ASSERT_NE(side, nullptr);
    const ImGuiDockNode* split = side->ParentNode;
    ASSERT_NE(split, nullptr);
    const ImRect gap = dock_chrome::splitterRect(*split);
    EXPECT_FLOAT_EQ(gap.GetWidth(), ImGui::GetStyle().DockingSeparatorSize);
    EXPECT_FLOAT_EQ(gap.Min.x, side->Pos.x + side->Size.x);
    // Nothing is drawn in the middle of the gap: no vertex of the host's draw list lies there (the panes' edges, with
    // their anti-aliased fringe, stay a pixel away from its middle).
    const ImGuiWindow* host = split->HostWindow;
    ASSERT_NE(host, nullptr);
    const float mid = gap.GetCenter().x;
    int inGap = 0;
    for (const ImDrawVert& v : host->DrawList->VtxBuffer)
        if (std::fabs(v.pos.x - mid) < gap.GetWidth() * 0.5f - 1.5f && v.pos.y > gap.Min.y && v.pos.y < gap.Max.y &&
            (v.col >> imgui::colAlphaShift) != 0)
            ++inGap;
    EXPECT_EQ(inGap, 0);
}

// Under Fluent a DockSpace paints neutralBackground3 under its areas: the panes stand out from the app's
// neutralBackground2 (light: white on #F5F5F5, not on #FAFAFA).
TEST_F(DockChromeTest, AFluentDockSpaceLiesOnNeutralBackground3) {
    useDesign("fluent", false);
    run(editor);
    for (const bool dark : {false, true}) {
        useDesign("fluent", dark);
        m_h.renderFrames("root", 4);
        const ImGuiDockNode* side = areaNode("ds", "side");
        ASSERT_NE(side, nullptr);
        // The root node (the DockSpace's rect) is filled with it, corner to corner.
        const ImGuiDockNode* root = side->ParentNode;
        ASSERT_TRUE(root->IsDockSpace());
        const ImU32 under = fluent::colorsFor(theme()).neutralBackground3.u32();
        const ImVec2 a = root->Pos, b{root->Pos.x + root->Size.x, root->Pos.y + root->Size.y};
        bool topLeft = false, bottomRight = false;
        for (const ImDrawVert& v : root->HostWindow->DrawList->VtxBuffer) {
            if (v.col != under) continue;
            topLeft |= std::fabs(v.pos.x - a.x) <= 1.0f && std::fabs(v.pos.y - a.y) <= 1.0f;
            bottomRight |= std::fabs(v.pos.x - b.x) <= 1.0f && std::fabs(v.pos.y - b.y) <= 1.0f;
        }
        EXPECT_TRUE(topLeft && bottomRight) << (dark ? "dark" : "light");
        EXPECT_TRUE(luaui::errors().empty());
    }
}

TEST_F(DockChromeTest, AHoveredSplitterShowsItsHandle) {
    useDesign("material", true);
    run(editor);
    m_h.renderFrames("root", 3);
    const ImGuiDockNode* side = areaNode("ds", "side");
    ASSERT_NE(side, nullptr);
    const ImGuiDockNode* split = side->ParentNode;
    ASSERT_NE(split, nullptr);
    const ImRect gap = dock_chrome::splitterRect(*split);
    ImGui::GetIO().AddMousePosEvent(gap.GetCenter().x, gap.GetCenter().y);
    m_h.renderFrames("root", 6);
    const ImGuiContext& g = *ImGui::GetCurrentContext();
    // The ID the pass computes is the one ImGui hovers.
    EXPECT_EQ(g.HoveredId, dock_chrome::splitterId(*split));
    const docking::DockChrome c = docking::dockLook().chrome();
    const ImRect handle = dock_chrome::handleRect(*split, false, c);
    EXPECT_FLOAT_EQ(handle.GetWidth(), c.handleSize);
    EXPECT_FLOAT_EQ(handle.GetHeight(), c.handleLength);
    EXPECT_FLOAT_EQ(handle.GetCenter().x, gap.GetCenter().x);
    EXPECT_FLOAT_EQ(handle.GetCenter().y, gap.GetCenter().y);
    EXPECT_FLOAT_EQ(dock_chrome::handleRect(*split, true, c).GetHeight(), c.handleActiveLength);
}

TEST_F(DockChromeTest, AWindowsTabIsTheSkinsFromTheFrameAfterItDocks) {
    useDesign("material", true);
    run(R"(
        s = state { shown = false }
        root = Column {
            DockSpace { id = "ds", visible = function() return s.shown end, layout = { split = "right", "later", nil } },
            Window { id = "w", title = "W", dock = "later", width = 100, height = 80 },
        })");
    m_h.renderFrames("root", 3);
    const Window* w = m_h.instance<Window>("w");
    ASSERT_NE(w, nullptr);
    EXPECT_FALSE(w->docked());
    const ImGuiWindow* imguiWindow = nullptr;
    for (const ImGuiWindow* iw : ImGui::GetCurrentContext()->Windows)
        if (std::string_view{iw->Name}.starts_with("W###")) imguiWindow = iw;
    ASSERT_NE(imguiWindow, nullptr);
    // Floating: its tab colors are left to ImGui (a docking preview draws its tab with them while it is dragged).
    EXPECT_FALSE(dock_chrome::drawsTab(imguiWindow->ID));
    // Its Begin docks it on the DockSpace's first frame: its tab is drawn first on the next frame, transparent, and
    // the skin draws it.
    run("s.shown = true");
    m_h.renderFrame("root");
    EXPECT_TRUE(w->docked());
    EXPECT_TRUE(dock_chrome::drawsTab(imguiWindow->ID));
    EXPECT_EQ(imguiWindow->DockStyle.Colors[0], 0u);
}
