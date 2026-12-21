// The charts feature, alone (imlui_add_feature_tests: the core and this feature, under Material and Fluent): the Plot
// element registered with the program's types and its Lua name, the looks found per skin (Material's and Fluent's own,
// a skin built on one of them inheriting it, a skin with neither drawing the neutral look, an app's own registered
// look), the neutral look drawing under both skins, and the feature's tokens (`charts.lineWidth`, ...) taken by a theme
// while the feature is linked. That each skin's look draws every chart footprint-exact and balanced is the skin test
// kit's (imlui_feature_charts_tests_skins).
#include <gtest/gtest.h>

import std;

import imgui;
import imlui.features.charts.look;
import imlui.features.charts.looks.fluent;
import imlui.features.charts.looks.material;
import imlui.features.charts.neutral;
import imlui.features.charts.plot;
import imlui.features.linked;
import imlui.features.looks;
import imlui.lua.errors;
import imlui.skin;
import imlui.skin.material;
import imlui.test.headless_frame;
import imlui.test.scoped_skins;
import imlui.theme.theme;
import imlui.types.element;
import imlui.types.frame;
import imlui.types.type_builder;

using namespace imlui;

namespace {

/// Runs ChartsCall::body in its frame.
class ChartsCall final : public Element {
public:
    static void declare(TypeBuilder<ChartsCall>&) {}
    void render(Frame&) override {
        if (body) body();
        ImGui::Dummy({1.0f, 1.0f});
    }
    static inline std::function<void()> body;
};

class ChartsTest : public ::testing::Test {
protected:
    ChartsTest() { m_h.registerType<ChartsCall>("ChartsCall"); }
    ~ChartsTest() override {
        ChartsCall::body = nullptr;
        setTheme(Theme{});
        applyPendingTheme();
    }
    void SetUp() override { luaui::clearErrors(); }
    void run(std::string_view code) { ASSERT_EQ(m_h.run(code), ""); }
    void applyTheme(std::string_view code) {
        run(code);
        ASSERT_TRUE(applyPendingTheme());
    }
    /// What drawing `body` in a frame added to the window's draw list (vertices).
    int drawn(const std::function<void()>& body) {
        int vertices = 0;
        ChartsCall::body = [&] {
            ImDrawList* dl = ImGui::GetWindowDrawList();
            const int before = dl->VtxBuffer.Size;
            body();
            vertices = dl->VtxBuffer.Size - before;
        };
        EXPECT_EQ(m_h.run("call = ChartsCall {}"), "");
        m_h.renderFrame("call");
        ChartsCall::body = nullptr;
        return vertices;
    }

    test::ScopedSkins m_skins; ///< the skins and Lua designs the test registers go with it
    test::HeadlessFrame m_h{test::HeadlessFrame::Options{.builtins = true}};
};

/// An app skin's chart look, built on Material's (what a skin deriving from MaterialSkin registers).
class AppChartLook final : public charts::MaterialChartLook {
public:
    [[nodiscard]] charts::ChartTokens tokenDefaults(const Theme&) const override {
        return {.lineWidth = 6.0f, .areaOpacity = 0.0f, .barRadius = 0.0f};
    }
};

} // namespace

TEST_F(ChartsTest, IsLinkedWithItsElementAndLuaName) {
    const LinkedFeature* charts = linkedFeature("charts");
    ASSERT_NE(charts, nullptr);
    EXPECT_NE(charts->registerTypes, nullptr);
    ASSERT_NE(charts->controls, nullptr);
    EXPECT_FALSE(charts->controls().empty());
    EXPECT_TRUE(charts->sampleElements.contains("Plot { id = \"k_Plot\""));
    EXPECT_TRUE(std::ranges::contains(m_h.types().typeNames(), std::string{"Plot"}));
    run(R"(
        assert(ui.Plot ~= nil and Plot ~= nil)
        local found = false
        for _, f in ipairs(features()) do found = found or f == "charts" end
        assert(found, "features() lacks charts")
        root = Column { Plot { id = "p", values = { 3, 1, 4 } } })");
    m_h.renderFrames("root", 2);
    EXPECT_NE(m_h.instance<Plot>("p"), nullptr);
    EXPECT_TRUE(luaui::errors().empty());
}

TEST_F(ChartsTest, MaterialAndFluentHaveTheirOwnLooks) {
    for (const std::string_view skin : {"material", "fluent"}) {
        const LookResolution r = resolveLook("charts", skin);
        EXPECT_EQ(r.source, LookSource::Own) << skin;
        EXPECT_EQ(r.from, skin);
        ASSERT_NE(r.look, nullptr);
    }
    EXPECT_NE(dynamic_cast<const charts::MaterialChartLook*>(resolveLook("charts", "material").look), nullptr);
    EXPECT_NE(dynamic_cast<const charts::FluentChartLook*>(resolveLook("charts", "fluent").look), nullptr);
    // The active skin's: what Plot draws with.
    applyTheme(R"(theme { design = "fluent" })");
    EXPECT_NE(dynamic_cast<const charts::FluentChartLook*>(&charts::chartLook()), nullptr);
    applyTheme(R"(theme { design = "material" })");
    EXPECT_NE(dynamic_cast<const charts::MaterialChartLook*>(&charts::chartLook()), nullptr);
}

// A skin built on another (BASE, or registerSkinBase() for one registered from C++) draws with its base's look until it
// registers its own; one with neither draws the neutral look.
TEST_F(ChartsTest, LooksFallBackAlongTheBaseChainThenToNeutral) {
    registerSkinBase("charts_test_child", "material");
    registerSkinBase("charts_test_grandchild", "charts_test_child");
    const LookResolution child = resolveLook("charts", "charts_test_child");
    EXPECT_EQ(child.source, LookSource::Inherited);
    EXPECT_EQ(child.from, "material");
    const LookResolution grandchild = resolveLook("charts", "charts_test_grandchild");
    EXPECT_EQ(grandchild.source, LookSource::Inherited);
    EXPECT_EQ(grandchild.from, "material");
    EXPECT_EQ(skinBase("charts_test_grandchild"), "charts_test_child");

    const LookResolution none = resolveLook("charts", "charts_test_unrelated");
    EXPECT_EQ(none.source, LookSource::Neutral);
    EXPECT_EQ(none.look, nullptr);
    EXPECT_EQ(lookSourceName(none.source), "neutral");

    // A base that leads back to the skin is ignored: the chain stays as it was.
    registerSkinBase("charts_test_child", "charts_test_grandchild");
    EXPECT_EQ(skinBase("charts_test_child"), "material");
}

// An app's skin registers its own look (a subclass of the base's), which replaces the inherited one.
TEST_F(ChartsTest, AnAppSkinRegistersItsOwnLook) {
    registerSkinBase("charts_test_app", "material");
    registerLook("charts", "charts_test_app", [] { return std::make_unique<AppChartLook>(); });
    const LookResolution r = resolveLook("charts", "charts_test_app");
    EXPECT_EQ(r.source, LookSource::Own);
    EXPECT_NE(dynamic_cast<const AppChartLook*>(r.look), nullptr);

    // Active: the design registered with its skin, Plot drawing with the app's look and its token defaults.
    registerSkin("charts_test_app", Design{designFor("material")},
                 [] { return std::make_unique<MaterialSkin>(); });
    applyTheme(R"(theme { design = "charts_test_app" })");
    EXPECT_EQ(activeSkinName(), "charts_test_app");
    EXPECT_NE(dynamic_cast<const AppChartLook*>(&charts::chartLook()), nullptr);
    EXPECT_FLOAT_EQ(charts::chartLook().tokens().lineWidth, 6.0f);
}

// The neutral look draws through the active skin (its tooltip for the readout) and the shared tokens: a finished
// chart under each skin, hovered too.
TEST_F(ChartsTest, TheNeutralLookDrawsUnderEachSkin) {
    const std::vector<float> values{3, 1, 4, 1, 5, 9, 2, 6};
    for (const std::string_view design : {"material", "fluent"}) {
        applyTheme(std::format(R"(theme {{ design = "{}" }})", design));
        const charts::ChartTokens& t = charts::neutralChartLook().tokens();
        EXPECT_GE(t.lineWidth, 1.0f) << design;
        EXPECT_GT(t.areaOpacity, 0.0f) << design;
        for (const bool bars : {false, true}) {
            charts::ChartOptions o;
            o.bars = bars;
            o.title = "Neutral";
            for (const float x : {5.0f, 120.0f, 300.0f}) {
                ImGui::GetIO().AddMousePosEvent(x, 60.0f);
                EXPECT_GT(drawn([&] { charts::neutralChartLook().chart("##neutral", values, o); }), 0)
                    << design << (bars ? " bars" : " lines");
            }
            // Its item is its size, as every look's (the skin test kit checks the skins' own looks).
            ImVec2 size, item;
            (void)drawn([&] {
                size = charts::neutralChartLook().chartSize(o);
                charts::neutralChartLook().chart("##sized", values, o);
                item = ImGui::GetItemRectSize();
            });
            EXPECT_GT(size.x, 0.0f);
            EXPECT_FLOAT_EQ(item.x, size.x) << design;
            EXPECT_FLOAT_EQ(item.y, size.y) << design;
        }
    }
    EXPECT_TRUE(luaui::errors().empty());
}

// The feature's tokens: a theme sets them while the feature is linked; each look has its own defaults.
TEST_F(ChartsTest, ThemesTakeTheFeaturesTokens) {
    applyTheme(R"(theme { design = "material" })");
    EXPECT_FLOAT_EQ(charts::chartLook().tokens().areaOpacity, 0.28f); // Material's default
    applyTheme(R"(theme { design = "material", tokens = { ["charts.lineWidth"] = 5, ["charts.areaOpacity"] = 0.5 } })");
    EXPECT_FLOAT_EQ(charts::chartLook().tokens().lineWidth, 5.0f);
    EXPECT_FLOAT_EQ(charts::chartLook().tokens().areaOpacity, 0.5f);
    applyTheme(R"(theme { design = "fluent", tokens = { ["charts.barRadius"] = 1 } })");
    EXPECT_FLOAT_EQ(charts::chartLook().tokens().barRadius, 1.0f);
    run(R"(
        local names = {}
        for _, t in ipairs(tokensOf("material")) do names[t.name] = true end
        assert(names["charts.lineWidth"] and names["charts.areaOpacity"] and names["charts.barRadius"],
               "tokensOf lacks the charts' tokens")
    )");
    EXPECT_TRUE(luaui::errors().empty());
}
