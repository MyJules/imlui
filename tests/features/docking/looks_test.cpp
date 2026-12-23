// The docking feature, alone (imlui_add_feature_tests: the core and this feature, under Material and Fluent): DockSpace
// registered with the program's types and its Lua name, Windows docking through the feature (imlui.ui.window_docking's
// factory), the dock looks found per skin (Material's and Fluent's own, a skin built on one of them inheriting it, a
// skin with neither drawing the neutral look), and the neutral look complete and drawing under both skins. That each
// skin's look draws its kit tabs and frame balanced is the skin test kit's (imlui_feature_docking_tests_skins).
#include <gtest/gtest.h>

import std;

import imgui;
import imlui.color;
import imlui.features.docking.dock_space;
import imlui.features.docking.look;
import imlui.features.docking.looks.fluent;
import imlui.features.docking.looks.material;
import imlui.features.docking.neutral;
import imlui.features.linked;
import imlui.features.looks;
import imlui.lua.errors;
import imlui.skin;
import imlui.theme.scheme;
import imlui.theme.theme;
import imlui.types.element;
import imlui.types.frame;
import imlui.types.type_builder;
import imlui.ui.elements.window;
import imlui.ui.window_docking;
import imlui.widgets.common;
import imlui.test.headless_frame;

using namespace imlui;

namespace {

/// Runs DockCall::body in its frame.
class DockCall final : public Element {
public:
    static void declare(TypeBuilder<DockCall>&) {}
    void render(Frame&) override {
        if (body) body();
        ImGui::Dummy({1.0f, 1.0f});
    }
    static inline std::function<void()> body;
};

class DockLooksTest : public ::testing::Test {
protected:
    DockLooksTest() { m_h.registerType<DockCall>("DockCall"); }
    ~DockLooksTest() override {
        DockCall::body = nullptr;
        setTheme(Theme{});
        applyPendingTheme();
    }
    void SetUp() override {
        luaui::clearErrors();
        ImGui::GetIO().ConfigFlags |= ImGuiConfigFlags_DockingEnable;
    }
    void run(std::string_view code) { ASSERT_EQ(m_h.run(code), ""); }
    void applyTheme(std::string_view code) {
        run(code);
        ASSERT_TRUE(applyPendingTheme());
    }
    /// The colours of what drawing `body` in a frame added to the window's draw list.
    std::vector<ImU32> drawn(const std::function<void(ImDrawList*, ImVec2)>& body) {
        std::vector<ImU32> colors;
        DockCall::body = [&] {
            ImDrawList* dl = ImGui::GetWindowDrawList();
            const int before = dl->VtxBuffer.Size;
            body(dl, ImGui::GetCursorScreenPos());
            for (int i = before; i < dl->VtxBuffer.Size; ++i)
                colors.push_back(dl->VtxBuffer[i].col & 0x00FFFFFFu);
        };
        EXPECT_EQ(m_h.run("call = DockCall {}"), "");
        m_h.renderFrame("call");
        DockCall::body = nullptr;
        return colors;
    }
    static bool has(const std::vector<ImU32>& colors, Color c) {
        return std::ranges::contains(colors, widgets::col(c) & 0x00FFFFFFu);
    }

    test::HeadlessFrame m_h{test::HeadlessFrame::Options{.builtins = true}};
};

/// Every colour of a chrome is set and every size non-negative, the handle longer dragged.
void expectComplete(const docking::DockChrome& c, std::string_view skin) {
    for (const Color& color : {c.pane, c.background, c.indicator, c.handle, c.handleActive})
        EXPECT_GT(color.a, 0.0f) << skin;
    for (const float v : {c.paneRounding, c.dividerSize, c.indicatorSize, c.indicatorInset, c.indicatorRounding,
                          c.handleSize, c.handleLength, c.handleActiveLength})
        EXPECT_GE(v, 0.0f) << skin;
    EXPECT_GT(c.indicatorSize, 0.0f) << skin;
    EXPECT_GT(c.handleActiveLength, c.handleLength) << skin;
}

} // namespace

TEST_F(DockLooksTest, IsLinkedWithItsElementAndLuaName) {
    const LinkedFeature* docking = linkedFeature("docking");
    ASSERT_NE(docking, nullptr);
    EXPECT_NE(docking->registerTypes, nullptr);
    ASSERT_NE(docking->controls, nullptr);
    EXPECT_EQ(docking->controls().size(), 2u);
    EXPECT_TRUE(docking->sampleElements.contains("DockSpace { id = \"k_DockSpace\""));
    EXPECT_TRUE(std::ranges::contains(m_h.types().typeNames(), std::string{"DockSpace"}));
    // Registering the types gave Windows their docking.
    EXPECT_NE(window_docking::make(this), nullptr);
    run(R"(
        local found = false
        for _, f in ipairs(features()) do found = found or f == "docking" end
        assert(found, "features() lacks docking")
        root = Column {
            DockSpace { id = "ds", name = "editor", height = 200 },
            Window { id = "w", title = "W", dock = "editor" },
        })");
    m_h.renderFrames("root", 4);
    ASSERT_NE(m_h.instance<Window>("w"), nullptr);
    EXPECT_TRUE(m_h.instance<Window>("w")->docked());
    EXPECT_TRUE(luaui::errors().empty());
}

TEST_F(DockLooksTest, MaterialAndFluentHaveTheirOwnLooks) {
    for (const std::string_view skin : {"material", "fluent"}) {
        const LookResolution r = resolveLook("docking", skin);
        EXPECT_EQ(r.source, LookSource::Own) << skin;
        EXPECT_EQ(r.from, skin);
        ASSERT_NE(r.look, nullptr);
    }
    EXPECT_NE(dynamic_cast<const docking::MaterialDockLook*>(resolveLook("docking", "material").look), nullptr);
    EXPECT_NE(dynamic_cast<const docking::FluentDockLook*>(resolveLook("docking", "fluent").look), nullptr);
    applyTheme(R"(theme { design = "fluent" })");
    EXPECT_NE(dynamic_cast<const docking::FluentDockLook*>(&docking::dockLook()), nullptr);
    expectComplete(docking::dockLook().chrome(), "fluent");
    applyTheme(R"(theme { design = "material" })");
    EXPECT_NE(dynamic_cast<const docking::MaterialDockLook*>(&docking::dockLook()), nullptr);
    expectComplete(docking::dockLook().chrome(), "material");
}

TEST_F(DockLooksTest, LooksFallBackAlongTheBaseChainThenToNeutral) {
    registerSkinBase("dock_test_child", "material");
    const LookResolution child = resolveLook("docking", "dock_test_child");
    EXPECT_EQ(child.source, LookSource::Inherited);
    EXPECT_EQ(child.from, "material");
    EXPECT_NE(dynamic_cast<const docking::MaterialDockLook*>(&docking::dockLookOf("dock_test_child")), nullptr);
    EXPECT_EQ(resolveLook("docking", "dock_test_unrelated").source, LookSource::Neutral);
    EXPECT_EQ(&docking::dockLookOf("dock_test_unrelated"), &docking::neutralDockLook());
}

// The neutral look takes the skin's surfaces and roles: the pane is the skin's Window background, the tabs its roles,
// the focus ring the skin's own.
TEST_F(DockLooksTest, TheNeutralLookDrawsUnderEachSkin) {
    for (const std::string_view design : {"material", "fluent"}) {
        applyTheme(std::format(R"(theme {{ design = "{}" }})", design));
        const docking::NeutralDockLook& look = docking::neutralDockLook();
        const docking::DockChrome c = look.chrome();
        expectComplete(c, design);
        EXPECT_EQ(c.pane, skin().windowChrome().background) << design;
        const Scheme& s = widgets::scheme();
        const std::vector<ImU32> tab = drawn([&](ImDrawList* dl, ImVec2 p) {
            docking::DockTab t;
            t.min = p;
            t.max = {p.x + 140.0f, p.y + 32.0f};
            t.label = "Tab";
            t.labelMin = p.x + 8.0f;
            t.labelMax = p.x + 112.0f;
            t.selected = true;
            t.hovered = true;
            t.focused = true;
            t.closeButton = true;
            t.closeMin = {p.x + 116.0f, p.y + 8.0f};
            t.closeMax = {p.x + 132.0f, p.y + 24.0f};
            look.tab(dl, t);
        });
        EXPECT_TRUE(has(tab, s.onSurface)) << design;
        const std::vector<ImU32> frame =
            drawn([&](ImDrawList* dl, ImVec2 p) { look.floatingFrame(dl, p, {p.x + 160.0f, p.y + 120.0f}, 8.0f); });
        EXPECT_FALSE(frame.empty()) << design;
    }
    EXPECT_TRUE(luaui::errors().empty());
}

// A tab's hover and press layers, and its close button's, are the shared `hoverFill` and `pressedFill` tokens: a
// theme's `tokens` restyle them; a tab at rest draws none. An opaque hover fill with no pressed fill of the theme's
// still presses to another color.
TEST_F(DockLooksTest, TheNeutralLookTakesTheHoverAndPressedTokens) {
    const docking::NeutralDockLook& look = docking::neutralDockLook();
    const auto tabDrawn = [&](bool hovered, bool pressed, bool selected) {
        return drawn([&](ImDrawList* dl, ImVec2 p) {
            docking::DockTab t;
            t.min = p;
            t.max = {p.x + 140.0f, p.y + 32.0f};
            t.label = "Tab";
            t.labelMin = p.x + 8.0f;
            t.labelMax = p.x + 132.0f;
            t.selected = selected;
            t.hovered = hovered;
            t.pressed = pressed;
            look.tab(dl, t);
        });
    };
    const auto closeDrawn = [&](bool pressed) {
        return drawn([&](ImDrawList* dl, ImVec2 p) {
            docking::DockTab t;
            t.min = p;
            t.max = {p.x + 140.0f, p.y + 32.0f};
            t.label = "Tab";
            t.labelMin = p.x + 8.0f;
            t.labelMax = p.x + 112.0f;
            t.closeButton = true;
            t.closeMin = {p.x + 116.0f, p.y + 8.0f};
            t.closeMax = {p.x + 132.0f, p.y + 24.0f};
            t.closeHovered = true;
            t.closePressed = pressed;
            look.tab(dl, t);
        });
    };
    const Color hover = *parseHex("#123456"), pressed = *parseHex("#654321");
    applyTheme(R"(theme { design = "material", tokens = { hoverFill = "#123456", pressedFill = "#654321" } })");
    EXPECT_TRUE(has(tabDrawn(true, false, false), hover));
    EXPECT_FALSE(has(tabDrawn(true, false, false), pressed));
    EXPECT_TRUE(has(tabDrawn(true, true, true), pressed)); // the selected tab's too
    EXPECT_FALSE(has(tabDrawn(true, true, true), hover));
    EXPECT_FALSE(has(tabDrawn(false, false, false), hover));
    EXPECT_TRUE(has(closeDrawn(false), hover));
    EXPECT_TRUE(has(closeDrawn(true), pressed));
    EXPECT_EQ(designTokens(theme()).hoverFill, hover);
    EXPECT_EQ(designTokens(theme()).pressedFill, pressed);

    applyTheme(R"(theme { design = "material", tokens = { hoverFill = "#123456" } })");
    const Color derived = designTokens(theme()).pressedFill;
    EXPECT_NE(derived, hover);
    EXPECT_EQ(derived.a, 1.0f);
    EXPECT_TRUE(has(tabDrawn(true, true, false), derived));
    EXPECT_FALSE(has(tabDrawn(true, true, false), hover));
    EXPECT_TRUE(luaui::errors().empty());
}
