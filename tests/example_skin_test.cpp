// The "flat" example skin (tests/example_skin/flat_skin.cppm): a design added from outside the library, through the
// public API alone. Registered by name and picked with `theme { design = "flat" }`; its Design's seed, tokens, type
// ramp, fonts, icons and ImGui style take effect; the controls it overrides draw at the size they measure, the others
// stay Material's (with its tokens); and switching material -> flat -> fluent -> flat at run time leaves nothing
// growing.
#include <gtest/gtest.h>

import std;

import imgui;
import imlui;
import imlui.skin.material;
import example.flat_skin;
import imlui.test.headless_frame;
import imlui.test.skin_conformance;

using namespace imlui;

namespace {

/// A size as a pair, which GoogleTest compares and prints (ImVec2 has no operator==).
std::pair<float, float> xy(ImVec2 v) { return {v.x, v.y}; }

/// The measured and the drawn size agree, but for float rounding (ImGui keeps an item as its corners).
void expectSameSize(std::pair<float, float> measured, std::pair<float, float> drawn) {
    EXPECT_NEAR(measured.first, drawn.first, 1e-3f);
    EXPECT_NEAR(measured.second, drawn.second, 1e-3f);
}

/// Draws what the test sets (`body`) through the active skin, in the element tree's window.
class Composite final : public Element {
public:
    static void declare(TypeBuilder<Composite>&) {}
    std::optional<ImVec2> intrinsicSize(const Frame&, float) override { return ImVec2{1.0f, 1.0f}; }
    void render(Frame&) override {
        if (body) body(skin());
    }

    static inline std::function<void(const Skin&)> body;
};

/// Records where it renders: a 1px item.
class Spot final : public Element {
public:
    static void declare(TypeBuilder<Spot>&) {}
    std::optional<ImVec2> intrinsicSize(const Frame&, float) override { return ImVec2{1.0f, 1.0f}; }
    void render(Frame&) override {
        m_pos = ImGui::GetCursorScreenPos();
        ImGui::Dummy({1.0f, 1.0f});
    }
    [[nodiscard]] ImVec2 pos() const { return m_pos; }

private:
    ImVec2 m_pos{};
};

class ExampleSkinTest : public ::testing::Test {
protected:
    ExampleSkinTest() {
        example::registerFlatSkin();
        m_h.registerType<Spot>("Spot");
        m_h.registerType<Composite>("Composite");
    }
    ~ExampleSkinTest() override {
        Composite::body = nullptr;
        setZoom(1.0f);
        setTheme(Theme{});
        applyPendingTheme();
    }

    void SetUp() override { applyTheme("theme {}"); }
    void run(std::string_view code) { ASSERT_EQ(m_h.run(code), ""); }
    /// Applies the theme the script set, between frames, as the Engine does.
    void applyTheme(std::string_view code) {
        run(code);
        ASSERT_TRUE(applyPendingTheme());
    }
    /// The x distance from Spot `a`'s item to Spot `b`'s, less `a`'s 1px: what lies between them.
    float between(std::string_view a, std::string_view b) {
        return m_h.instance<Spot>(b)->pos().x - m_h.instance<Spot>(a)->pos().x - 1.0f;
    }
    /// Runs `body` inside the next frame, in the element tree's window (a size function resolves widths in the
    /// layout box, so it needs one), and returns what it returned.
    template <class F>
    auto inFrame(F body) {
        std::optional<std::invoke_result_t<F, const Skin&>> result;
        Composite::body = [&](const Skin& s) {
            if (!result) result = body(s);
        };
        m_h.renderFrame("root");
        Composite::body = nullptr;
        return *result;
    }
    /// In a frame: what `measure` returns, and the size of the last item `draw` submitted after it.
    std::pair<std::pair<float, float>, std::pair<float, float>>
    measuredAndDrawn(const std::function<ImVec2(const Skin&)>& measure, const std::function<void(const Skin&)>& draw) {
        return inFrame([&](const Skin& s) {
            const ImVec2 measured = measure(s);
            draw(s);
            return std::pair{xy(measured), xy(ImGui::GetItemRectSize())};
        });
    }

    test::HeadlessFrame m_h{test::HeadlessFrame::Options{.builtins = true}};
};

// "flat" runs the skin conformance suite too (Skins/SkinConformanceTest.<Test>/flat) and the leak suite's design churn.
const bool flatInConformanceSuite = test::addConformanceSkin(
    {.name = std::string{example::flatDesignName}, .design = example::flatDesign(), .factory = example::makeFlatSkin});

} // namespace

// registerFlatSkin() is all it takes: the name is a skin and a design, and a Lua theme selects it.
TEST_F(ExampleSkinTest, RegisteredByNameAndSelectedFromLua) {
    EXPECT_TRUE(hasSkin("flat"));
    EXPECT_TRUE(hasDesign("flat"));
    EXPECT_TRUE(std::ranges::contains(skinNames(), std::string{"flat"}));
    EXPECT_EQ(skin().name(), "material");

    applyTheme(R"(theme { design = "flat" })");
    EXPECT_TRUE(luaui::errors().empty());
    EXPECT_EQ(theme().design, "flat");
    EXPECT_EQ(skin().name(), "flat");
    EXPECT_NE(dynamic_cast<const example::FlatSkin*>(&skin()), nullptr);
}

// Every Design field takes effect under `design = "flat"`, and goes again under Material.
TEST_F(ExampleSkinTest, ItsDesignTakesEffect) {
    applyTheme(R"(theme { design = "flat", tokens = { gap = 6 } })");
    // Seed: the theme's, as it set none; the skin's accent is its key color.
    EXPECT_EQ(toHex(theme().seed), "#E8590C");
    EXPECT_EQ(keyColor(theme()), theme().seed);
    // Tokens, with the theme's overrides over them.
    const SkinTokens& k = skin().tokens();
    EXPECT_EQ(k.controlRadius, 0.0f);
    EXPECT_EQ(k.overlayRadius, 0.0f);
    EXPECT_EQ(k.density, 0.875f);
    EXPECT_EQ(k.iconSize, 16.0f);
    EXPECT_EQ(k.gap, 6.0f);
    EXPECT_EQ(k, designTokens(theme()));
    // Type ramp.
    EXPECT_FLOAT_EQ(fontSize(TextStyle::BodyMedium), 13.0f);
    EXPECT_FLOAT_EQ(fontSize(TextStyle::LabelLarge), 13.0f);
    EXPECT_EQ(textStyleInfo(TextStyle::LabelLarge).weight, Weight::Regular);
    EXPECT_FLOAT_EQ(fontSize(TextStyle::TitleLarge), textStyleInfo(TextStyle::TitleLarge, material::typeScale()).size);
    // Fonts.
    EXPECT_EQ(designFonts(theme()).regular, "imlui:/fonts/Selawik-Regular.ttf");
    EXPECT_EQ(designFonts(theme()).medium, "imlui:/fonts/Selawik-Semibold.ttf");
    // Icons: its pack first (Material's, for the Material controls it keeps), a name only another pack has from that.
    EXPECT_EQ(activeIconPack(), "material");
    EXPECT_EQ(iconGlyph("close").pack, "material");
    EXPECT_EQ(iconGlyph("close").code, iconPackCode("material", "close"));
    EXPECT_FALSE(iconGlyph("close").centered);
    EXPECT_EQ(iconGlyph("dismiss").pack, "fluent");
    EXPECT_TRUE(iconGlyph("dismiss").centered);
    // ImGui style: square, 1px borders (the headless DPI scale is 1).
    const ImGuiStyle& st = ImGui::GetStyle();
    EXPECT_EQ(st.FrameRounding, 0.0f);
    EXPECT_EQ(st.PopupRounding, 0.0f);
    EXPECT_EQ(st.ScrollbarRounding, 0.0f);
    EXPECT_EQ(st.FrameBorderSize, 1.0f);
    EXPECT_EQ(skin().scrollViewRounding(), 0.0f);

    // A theme's own seed still wins, and the accent follows it.
    applyTheme(R"(theme { design = "flat", seed = "#006A6A" })");
    EXPECT_EQ(toHex(keyColor(theme())), "#006A6A");

    // Back to Material: its type scale, its icon pack, its tokens.
    applyTheme("theme {}");
    EXPECT_EQ(typeScale(), material::typeScale());
    EXPECT_EQ(activeIconPack(), "material");
    EXPECT_GT(skin().tokens().controlRadius, 0.0f);
}

// Each control the skin overrides draws exactly the size it measures, in light and dark, with and without a label.
TEST_F(ExampleSkinTest, OverriddenControlsDrawWhatTheyMeasure) {
    run(R"(root = Column { Composite {} })");
    for (const char* mode :
         {R"(theme { design = "flat", dark = false })", R"(theme { design = "flat", dark = true })"}) {
        SCOPED_TRACE(mode);
        applyTheme(mode);
        for (const ButtonVariant v : {ButtonVariant::Filled, ButtonVariant::Tonal, ButtonVariant::Outlined,
                                      ButtonVariant::Text, ButtonVariant::Elevated, ButtonVariant::Fab}) {
            const auto [measured, drawn] =
                measuredAndDrawn([&](const Skin& s) { return s.buttonSize("Save", v, {}, "check"); },
                                 [&](const Skin& s) { s.button("Save", v, {}, "check"); });
            expectSameSize(measured, drawn);
        }
        const auto [wide, wideDrawn] =
            measuredAndDrawn([](const Skin& s) { return s.buttonSize("Wide", ButtonVariant::Filled, {200, 0}, ""); },
                             [](const Skin& s) { s.button("Wide", ButtonVariant::Filled, {200, 0}, ""); });
        expectSameSize(wide, wideDrawn);
        EXPECT_EQ(wide.first, 200.0f);
        for (const char* label : {"Check", "##nolabel"}) {
            SCOPED_TRACE(label);
            bool v = true;
            for (const bool mixed : {false, true}) {
                const auto [box, boxDrawn] = measuredAndDrawn([&](const Skin& s) { return s.checkboxSize(label); },
                                                              [&](const Skin& s) { s.checkbox(label, &v, mixed); });
                expectSameSize(box, boxDrawn);
            }
            const auto [track, trackDrawn] = measuredAndDrawn([&](const Skin& s) { return s.switchSize(label); },
                                                              [&](const Skin& s) { s.switchToggle(label, &v, false); });
            expectSameSize(track, trackDrawn);
        }
        const auto [line, lineDrawn] = measuredAndDrawn([](const Skin& s) { return s.dividerSize(300); },
                                                        [](const Skin& s) { s.divider(0, 0, 300); });
        expectSameSize(line, lineDrawn);
        // A card: Material's child window, painted flat, its begin and end balanced.
        inFrame([](const Skin& s) {
            s.beginCard("card", CardVariant::Elevated, 200, 8, 0, std::nullopt, -1);
            ImGui::TextUnformatted("inside");
            s.endCard();
            return true;
        });
        EXPECT_TRUE(luaui::errors().empty());
    }
}

// In a layout: the Button and the Checkbox take the flat sizes; a RadioButton, which FlatSkin doesn't override, is
// Material's under the flat tokens, exactly what the base class measures.
TEST_F(ExampleSkinTest, TheOthersFallBackToMaterial) {
    run(R"(
        a, b, c, d, e, f = Spot {}, Spot {}, Spot {}, Spot {}, Spot {}, Spot {}
        root = Column { Row { spacing = 0, a, Button { "OK" }, b },
                        Row { spacing = 0, c, Checkbox { "Check" }, d },
                        Row { spacing = 0, e, RadioButton { "Pick" }, f }, Composite {} })");
    m_h.renderFrames("root", 2);
    const float materialButton = between("a", "b");

    applyTheme(R"(theme { design = "flat" })");
    m_h.renderFrames("root", 2);
    struct Sizes {
        float button;
        std::pair<float, float> fab, fabMaterial;
        float checkbox, radio, radioMaterial;
        std::pair<float, float> field, fieldMaterial;
    };
    const Sizes z = inFrame([](const Skin& s) {
        const MaterialSkin material; // the base class: Material, with the same design tokens
        return Sizes{s.buttonSize("OK", ButtonVariant::Filled, {}, "").x,
                     xy(s.buttonSize("", ButtonVariant::Fab, {}, "add")),
                     xy(material.buttonSize("", ButtonVariant::Fab, {}, "add")),
                     s.checkboxSize("Check").x,
                     s.radioSize("Pick").x,
                     material.radioSize("Pick").x,
                     xy(s.textFieldSize({})),
                     xy(material.textFieldSize({}))};
    });
    EXPECT_FLOAT_EQ(between("a", "b"), z.button);
    EXPECT_NE(between("a", "b"), materialButton);
    EXPECT_NE(z.fab, z.fabMaterial); // FlatSkin draws the FAB too: a square control, not Material's 56dp
    EXPECT_FLOAT_EQ(between("c", "d"), z.checkbox);
    EXPECT_FLOAT_EQ(between("e", "f"), z.radioMaterial);
    EXPECT_EQ(z.radio, z.radioMaterial);
    EXPECT_EQ(z.field, z.fieldMaterial);
    EXPECT_TRUE(luaui::errors().empty());
}

// A click toggles the flat checkbox; sizes scale with the zoom (dp).
TEST_F(ExampleSkinTest, ClicksAndDpi) {
    applyTheme(R"(theme { design = "flat" })");
    run(R"(root = Column { Composite {} })");
    bool on = false;
    ImVec2 center{};
    Composite::body = [&](const Skin& s) {
        s.checkbox("Check", &on, false);
        center = {(ImGui::GetItemRectMin().x + ImGui::GetItemRectMax().x) * 0.5f,
                  (ImGui::GetItemRectMin().y + ImGui::GetItemRectMax().y) * 0.5f};
    };
    m_h.renderFrames("root", 2);
    m_h.click("root", center.x, center.y, 2);
    EXPECT_TRUE(on);
    m_h.click("root", center.x, center.y, 2);
    EXPECT_FALSE(on);
    Composite::body = nullptr;

    const auto height = [](const Skin& s) { return s.buttonSize("OK", ButtonVariant::Filled, {}, "").y; };
    const float at1 = inFrame(height);
    setZoom(2.0f);
    const float at2 = inFrame(height);
    EXPECT_FLOAT_EQ(at2, 2.0f * at1);
}

// material -> flat -> fluent -> flat over and over: each switch picks the design's skin, the layout follows, and after
// a warm-up no count of ImGui, imlui or Lua grows.
TEST_F(ExampleSkinTest, SwitchingDesignsAtRunTimeLeavesNothingGrowing) {
    run(R"(
        a, b = Spot {}, Spot {}
        root = ApplicationWindow { Column {
            Row { spacing = 0, a, Button { "OK" }, b },
            Checkbox { "Check" }, Switch { "Switch" }, RadioButton { "Pick" }, Slider {}, TextField {},
            Divider {}, Card { Text { "In a card" } } } })");
    constexpr std::array designs{"material", "flat", "fluent", "flat"};
    std::map<std::string, float, std::less<>> widths;
    const auto cycle = [&] {
        for (const char* design : designs) {
            applyTheme(std::format(R"(theme {{ design = "{}" }})", design));
            ASSERT_EQ(skin().name(), design);
            m_h.renderFrames("root", 2);
            const float w = between("a", "b");
            const auto [it, added] = widths.try_emplace(design, w);
            EXPECT_FLOAT_EQ(it->second, w) << design; // the same layout each time a design comes back
        }
    };
    const auto sample = [&] {
        run("collectgarbage(); collectgarbage()");
        std::map<std::string, double, std::less<>> counts;
        for (const MemoryCounter& c : memoryCounters(memoryStats(m_h.state())))
            counts[c.name] = c.value;
        return counts;
    };
    for (int i = 0; i < 5; ++i)
        cycle();
    const auto before = sample();
    for (int i = 0; i < 30; ++i)
        cycle();
    const auto after = sample();
    EXPECT_NE(widths["flat"], widths["material"]);
    EXPECT_NE(widths["flat"], widths["fluent"]);
    for (const char* name : {"imgui.windows", "imgui.fonts", "imgui.textures", "imgui.openPopups", "imlui.elements",
                             "imlui.scriptObjects", "lua.registryRefs"}) {
        ASSERT_TRUE(before.contains(name)) << name;
        EXPECT_LE(after.at(name), before.at(name)) << name;
    }
    // Counts that move a little with what the last frames touched: bounded, not growing per cycle.
    EXPECT_LE(after.at("imgui.bakedFonts"), before.at("imgui.bakedFonts") + 8) << "baked fonts";
    EXPECT_LE(after.at("imgui.storageEntries"), before.at("imgui.storageEntries") + 16) << "window storage";
    EXPECT_TRUE(luaui::errors().empty());
}
