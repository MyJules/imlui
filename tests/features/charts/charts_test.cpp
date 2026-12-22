// The charts feature, alone (imlui_add_feature_tests: the core and this feature, under Material and Fluent): the Plot
// element registered with the program's types and its Lua name, the looks found per skin (Material's and Fluent's own,
// a skin built on one of them inheriting it, a skin with neither drawing the neutral look, an app's own registered
// look), the neutral look drawing under both skins, and the feature's tokens (`charts.lineWidth`, ...) taken by a theme
// while the feature is linked, and what a chart keeps between frames (ChartCache: the same drawing, no stale one). That
// each skin's look draws every chart footprint-exact and balanced is the skin test kit's
// (imlui_feature_charts_tests_skins).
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
    /// A vertex as drawn: position, uv, color.
    using Vertex = std::tuple<float, float, float, float, ImU32>;
    /// The vertices drawing `body` in a frame added to the window's draw list, to compare two drawings.
    std::vector<Vertex> drawnVertices(const std::function<void()>& body) {
        std::vector<Vertex> out;
        ChartsCall::body = [&] {
            ImDrawList* dl = ImGui::GetWindowDrawList();
            const int before = dl->VtxBuffer.Size;
            body();
            for (int i = before; i < dl->VtxBuffer.Size; ++i) {
                const ImDrawVert& v = dl->VtxBuffer[i];
                out.emplace_back(v.pos.x, v.pos.y, v.uv.x, v.uv.y, v.col);
            }
        };
        EXPECT_EQ(m_h.run("call = ChartsCall {}"), "");
        m_h.renderFrame("call");
        ChartsCall::body = nullptr;
        return out;
    }
    /// The active look's chart of `values` with `o`, as vertices.
    std::vector<Vertex> chart(const std::vector<float>& values, const charts::ChartOptions& o) {
        return drawnVertices([&] { charts::chartLook().chart("##cached", values, o); });
    }
    /// Moves the mouse off every chart: no hover readout.
    static void noHover() {
        ImGui::GetIO().AddMousePosEvent(-std::numeric_limits<float>::max(), -std::numeric_limits<float>::max());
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

// A look registered while its skin is active is drawn with from then on, and after a switch away and back: what
// lookOf() keeps between calls goes with a registration or a skin change.
TEST_F(ChartsTest, ALookRegisteredForTheActiveSkinTakesEffect) {
    registerSkinBase("charts_test_again", "material");
    registerSkin("charts_test_again", Design{designFor("material")},
                 [] { return std::make_unique<MaterialSkin>(); });
    applyTheme(R"(theme { design = "charts_test_again" })");
    EXPECT_NE(dynamic_cast<const charts::MaterialChartLook*>(&charts::chartLook()), nullptr) << "the base's";
    EXPECT_EQ(dynamic_cast<const AppChartLook*>(&charts::chartLook()), nullptr);
    registerLook("charts", "charts_test_again", [] { return std::make_unique<AppChartLook>(); });
    EXPECT_NE(dynamic_cast<const AppChartLook*>(&charts::chartLook()), nullptr);
    applyTheme(R"(theme { design = "fluent" })");
    EXPECT_NE(dynamic_cast<const charts::FluentChartLook*>(&charts::chartLook()), nullptr);
    applyTheme(R"(theme { design = "charts_test_again" })");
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

// A chart with a cache (a Plot's, ChartOptions::cache) draws what one without it draws, and reads its values once: the
// next frame with the same data, size and range reads none of them again (a long series costs its width, not its
// length).
TEST_F(ChartsTest, ACachedChartDrawsTheSameWithoutReadingItsValuesAgain) {
    noHover();
    for (const std::string_view design : {"material", "fluent"}) {
        applyTheme(std::format(R"(theme {{ design = "{}" }})", design));
        for (const bool bars : {false, true}) {
            std::vector<float> values(bars ? 2000 : 200000);
            for (std::size_t i = 0; i < values.size(); ++i)
                values[i] = std::sin(static_cast<float>(i) * 0.001f) + (i % 7 == 0 ? 0.5f : 0.0f);
            charts::ChartOptions o;
            o.bars = bars;
            o.title = "Cached";
            const std::vector<Vertex> plain = chart(values, o);
            ASSERT_FALSE(plain.empty());
            charts::ChartCache cache;
            o.cache = &cache;
            EXPECT_EQ(chart(values, o), plain) << design << (bars ? " bars" : " lines");
            const std::uint64_t scans = cache.scans;
            EXPECT_GT(scans, 0u);
            EXPECT_EQ(chart(values, o), plain) << design << (bars ? " bars" : " lines");
            EXPECT_EQ(cache.scans, scans) << design << (bars ? " bars" : " lines");
        }
    }
}

// A cache never draws stale: new values (their generation bumped), another width, another range or kind each draw
// what a chart without a cache draws with them.
TEST_F(ChartsTest, ACachedChartFollowsItsValuesWidthAndRange) {
    noHover();
    std::vector<float> values(5000);
    for (std::size_t i = 0; i < values.size(); ++i)
        values[i] = std::sin(static_cast<float>(i) * 0.01f);
    charts::ChartCache cache;
    charts::ChartOptions o;
    o.cache = &cache;
    const auto expectFresh = [&](std::string_view step) {
        charts::ChartOptions without = o;
        without.cache = nullptr;
        const std::vector<Vertex> expected = chart(values, without);
        EXPECT_EQ(chart(values, o), expected) << step;
        return expected;
    };
    const std::vector<Vertex> first = expectFresh("first");
    std::uint64_t scans = cache.scans;
    for (float& v : values)
        v = -3.0f * v + 1.0f;
    ++cache.data;
    EXPECT_NE(expectFresh("new values"), first);
    EXPECT_GT(cache.scans, scans);
    scans = cache.scans;
    o.width = 200.0f;
    expectFresh("narrower");
    EXPECT_GT(cache.scans, scans) << "a narrower line picks its points again";
    o.autoRange = false;
    o.min = -1.0f;
    o.max = 1.0f;
    expectFresh("a fixed range");
    o.max = 6.0f;
    expectFresh("another fixed range");
    o.autoRange = true;
    expectFresh("the automatic range again");
    o.bars = true;
    expectFresh("bars");
    o.width = -1.0f;
    expectFresh("bars, wider");
}

// The data a chart draws specially, with a cache as without: none, one value, all alike, gaps (NaN, infinities), no
// finite value at all, a fixed range of no span.
TEST_F(ChartsTest, ACachedChartDrawsEdgeDataAsBefore) {
    noHover();
    constexpr float nan = std::numeric_limits<float>::quiet_NaN(), inf = std::numeric_limits<float>::infinity();
    const std::vector<std::vector<float>> series{
        {}, {5.0f}, {3.0f, 3.0f, 3.0f}, {nan, 1.0f, inf, 2.0f, -inf, 4.0f, 3.0f}, {1.0f, nan, 2.0f, nan, 3.0f},
        {nan, nan}, {inf, -inf}, {-3e38f, 3e38f},
    };
    for (const bool bars : {false, true})
        for (const bool fixed : {false, true})
            for (const std::vector<float>& values : series) {
                charts::ChartOptions o;
                o.bars = bars;
                if (fixed) { // min == max: the chart widens it as it always has
                    o.autoRange = false;
                    o.min = o.max = 2.0f;
                }
                const std::vector<Vertex> plain = chart(values, o);
                charts::ChartCache cache;
                o.cache = &cache;
                EXPECT_EQ(chart(values, o), plain) << values.size() << (bars ? " bars" : " lines");
                const std::uint64_t scans = cache.scans;
                EXPECT_EQ(chart(values, o), plain) << values.size() << (bars ? " bars" : " lines") << ", again";
                EXPECT_EQ(cache.scans, scans);
            }
}

// A Plot keeps its cache while the property sync finds its values unchanged (it calls setValues() only for a list that
// differs), and draws anew when they change.
TEST_F(ChartsTest, APlotReadsItsValuesOnlyWhenTheyChange) {
    run(R"(
        function series(k)
            local t = {}
            for i = 1, 20000 do t[i] = math.sin(i * 0.001 * k) end
            return t
        end
        s = state { values = series(1) }
        root = Column { Plot { id = "p", height = 100, values = function() return s.values end },
                        Plot { id = "q", height = 100, values = series(3) } })");
    m_h.renderFrames("root", 2);
    const Plot* plot = m_h.instance<Plot>("p");
    const Plot* still = m_h.instance<Plot>("q");
    ASSERT_NE(plot, nullptr);
    ASSERT_NE(still, nullptr);
    const std::uint64_t scans = plot->chartCache().scans, stillScans = still->chartCache().scans;
    EXPECT_GT(scans, 0u);
    EXPECT_GT(stillScans, 0u);
    m_h.renderFrames("root", 3);
    EXPECT_EQ(plot->chartCache().scans, scans) << "a bound list that doesn't change";
    EXPECT_EQ(still->chartCache().scans, stillScans) << "a plain list";
    const std::uint64_t data = plot->chartCache().data;
    run("s.values = series(2)");
    m_h.renderFrames("root", 2);
    EXPECT_GT(plot->chartCache().data, data);
    EXPECT_GT(plot->chartCache().scans, scans);
    EXPECT_EQ(still->chartCache().scans, stillScans);
    EXPECT_TRUE(luaui::errors().empty());
}
