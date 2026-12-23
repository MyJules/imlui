// The skin seam (imlui.skin): a C++ skin registered by name and picked with `theme { design = ... }` draws and
// measures the controls it overrides, the others stay Material; an unknown design is reported and keeps Material;
// a design switch takes effect between frames, and layouts follow the new sizes; the controls a Material composite
// nests (a spin box's steppers, a dropdown's rows) are the skin's too.
#include <gtest/gtest.h>

import std;

import imgui;
import imlui.color;
import imlui.controls;
import imlui.features.colorpicker.looks.material;
import imlui.lua.errors;
import imlui.skin;
import imlui.skin.fluent;
import imlui.theme.icons;
import imlui.theme.skin_tokens;
import imlui.theme.theme;
import imlui.theme.typography;
import imlui.types.element;
import imlui.types.frame;
import imlui.types.type_builder;
import imlui.test.headless_frame;
import imlui.test.scoped_skins;
import imlui.skin.material;

using namespace imlui;

namespace {

/// The size the test skin gives every button, in pixels.
constexpr ImVec2 testButton{123.0f, 45.0f};

/// What the test skin was asked to do.
int buttonDraws = 0;
int buttonMeasures = 0;
int brokenImages = 0;
/// The test skin's NavigationBar height, in pixels.
constexpr float testBarHeight = 77.0f;

/// Overrides the button only: every other control falls back to Material.
class TestSkin final : public MaterialSkin {
public:
    [[nodiscard]] std::string_view name() const override { return "test"; }
    bool button(const char*, ButtonVariant, ImVec2, std::string_view) const override {
        ++buttonDraws;
        ImGui::Dummy(testButton);
        return false;
    }
    [[nodiscard]] ImVec2 buttonSize(const char*, ButtonVariant, ImVec2, std::string_view) const override {
        ++buttonMeasures;
        return testButton;
    }
    [[nodiscard]] ImVec2 navigationBarSize(float width) const override { return {width, testBarHeight}; }
    void brokenImage(ImVec2, ImVec2, float) const override { ++brokenImages; }
};

/// The nested controls the NestedSkin was asked for: "iconButton ##dec", "menuItem ##it", ...
std::vector<std::string> nestedCalls;

/// Overrides only the controls the Material composites nest, counting them, and draws them as Material does.
class NestedSkin final : public MaterialSkin {
public:
    [[nodiscard]] std::string_view name() const override { return "nested"; }
    bool iconButton(const char* id, std::string_view iconName, IconButtonVariant variant, bool toggle, bool selected,
                    std::optional<Color> tint) const override {
        nestedCalls.push_back(std::format("iconButton {}", id));
        return MaterialSkin::iconButton(id, iconName, variant, toggle, selected, tint);
    }
    TextFieldResult textField(const char* id, std::string& value, const TextFieldOptions& o) const override {
        nestedCalls.push_back(std::format("textField {}", id));
        return MaterialSkin::textField(id, value, o);
    }
    bool menuItem(const char* id, const MenuItemOptions& o) const override {
        nestedCalls.push_back(std::format("menuItem {} {}", id, o.label));
        return MaterialSkin::menuItem(id, o);
    }
    bool beginAnchoredMenu(const char* popupId, ImVec2 a, ImVec2 b, float minWidth) const override {
        nestedCalls.push_back(std::format("beginAnchoredMenu {}", popupId));
        return MaterialSkin::beginAnchoredMenu(popupId, a, b, minWidth);
    }
};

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

/// Opens the popup `popupId` of the control `id` (under its PushID(id)), unless it is open.
void openPopup(const char* id, const char* popupId) {
    ImGui::PushID(id);
    if (!ImGui::IsPopupOpen(popupId)) ImGui::OpenPopup(popupId);
    ImGui::PopID();
}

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

class SkinTest : public ::testing::Test {
protected:
    SkinTest() {
        registerSkin("test", [] { return std::make_unique<TestSkin>(); });
        registerSkin("nested", [] { return std::make_unique<NestedSkin>(); });
        m_h.registerType<Spot>("Spot");
        m_h.registerType<Composite>("Composite");
        nestedCalls.clear();
        buttonDraws = 0;
        buttonMeasures = 0;
        brokenImages = 0;
    }
    ~SkinTest() override {
        Composite::body = nullptr;
        setTheme(Theme{});
        applyPendingTheme();
    }

    void SetUp() override { applyTheme("theme {}"); } // the default theme's style (its window padding) from the start
    void run(std::string_view code) { ASSERT_EQ(m_h.run(code), ""); }
    /// The x distance from Spot `a`'s item to Spot `b`'s, less `a`'s 1px: what lies between them.
    float between(std::string_view a, std::string_view b) {
        return m_h.instance<Spot>(b)->pos().x - m_h.instance<Spot>(a)->pos().x - 1.0f;
    }
    /// Applies the theme the script set, between frames, as the Engine does.
    void applyTheme(std::string_view code) {
        run(code);
        ASSERT_TRUE(applyPendingTheme());
    }

    test::ScopedSkins m_skins; ///< the skins and Lua designs the test registers go with it
    test::HeadlessFrame m_h{test::HeadlessFrame::Options{.builtins = true}};
};

} // namespace

TEST_F(SkinTest, MaterialIsTheDefault) {
    EXPECT_EQ(Theme{}.design, "material");
    EXPECT_TRUE(hasSkin("material"));
    EXPECT_TRUE(hasSkin("test"));
    EXPECT_TRUE(hasSkin("fluent")); // built in
    EXPECT_FALSE(hasSkin("nope"));
    EXPECT_EQ(skin().name(), "material");
}

// "material" is made from its own class, MaterialSkin, like "fluent" from FluentSkin.
TEST_F(SkinTest, MaterialIsAMaterialSkin) {
    EXPECT_NE(dynamic_cast<const MaterialSkin*>(&skin()), nullptr);
    EXPECT_EQ(MaterialSkin{}.name(), material::designName);
}

// The test skin draws and measures the Button; a Checkbox, which it doesn't override, keeps its Material size.
TEST_F(SkinTest, ARegisteredSkinDrawsTheControlsItOverrides) {
    run(R"(
        a, b, c, d = Spot {}, Spot {}, Spot {}, Spot {}
        root = Column { Row { spacing = 0, a, Button { "OK" }, b },
                        Row { spacing = 0, c, Checkbox { "Check" }, d } })");
    m_h.renderFrames("root", 2);
    const float materialButton = between("a", "b");
    const float materialCheckbox = between("c", "d");
    EXPECT_NE(materialButton, testButton.x);
    EXPECT_EQ(buttonDraws, 0);

    applyTheme(R"(theme { design = "test" })");
    EXPECT_EQ(theme().design, "test");
    EXPECT_EQ(skin().name(), "test");
    m_h.renderFrames("root", 2);
    EXPECT_FLOAT_EQ(between("a", "b"), testButton.x);
    EXPECT_FLOAT_EQ(between("c", "d"), materialCheckbox);
    EXPECT_GT(buttonDraws, 0);
    EXPECT_TRUE(luaui::errors().empty());

    // Back to Material: the same sizes as before.
    applyTheme(R"(theme { design = "material" })");
    buttonDraws = 0;
    m_h.renderFrames("root", 2);
    EXPECT_FLOAT_EQ(between("a", "b"), materialButton);
    EXPECT_EQ(buttonDraws, 0);
}

// The NavigationBar's height and a broken Image's placeholder come from the skin too.
TEST_F(SkinTest, NavigationBarHeightAndBrokenImageComeFromTheSkin) {
    run(R"(
        a, b = Spot {}, Spot {}
        root = Column { spacing = 0, a, NavigationBar { width = 300 }, b, Image { source = "app:/missing.png" } })");
    m_h.renderFrames("root", 2);
    const auto down = [&] { return m_h.instance<Spot>("b")->pos().y - m_h.instance<Spot>("a")->pos().y - 1.0f; };
    const float material = down();
    EXPECT_NE(material, testBarHeight);
    EXPECT_EQ(brokenImages, 0);

    applyTheme(R"(theme { design = "test" })");
    m_h.renderFrames("root", 2);
    EXPECT_FLOAT_EQ(down(), testBarHeight);
    EXPECT_GT(brokenImages, 0);
}

// Layouts that place by sizes (a right-justified Row) use the new skin's on the first frame after the switch.
TEST_F(SkinTest, ADesignSwitchLaysOutAtTheNewSizesOnTheNextFrame) {
    run(R"(
        a, b = Spot {}, Spot {}
        root = Row { justify = "end", width = 400, spacing = 0, a, Button { "OK" }, b })");
    m_h.renderFrames("root", 3);
    const float right = m_h.instance<Spot>("b")->pos().x;
    EXPECT_NE(between("a", "b"), testButton.x);

    applyTheme(R"(theme { design = "test" })");
    m_h.renderFrame("root");
    EXPECT_GT(buttonMeasures, 0);
    EXPECT_FLOAT_EQ(m_h.instance<Spot>("b")->pos().x, right);
    EXPECT_FLOAT_EQ(between("a", "b"), testButton.x);
}

TEST_F(SkinTest, AnUnknownDesignIsReportedAndKeepsMaterial) {
    luaui::clearErrors();
    applyTheme(R"(theme { design = "nope" })");
    ASSERT_EQ(luaui::errors().size(), 1u);
    EXPECT_NE(luaui::errors()[0].find("theme.design: unknown design 'nope'"), std::string::npos) << luaui::errors()[0];
    EXPECT_NE(luaui::errors()[0].find("'material'"), std::string::npos) << luaui::errors()[0];
    EXPECT_EQ(theme().design, "material");
    EXPECT_EQ(skin().name(), "material");

    luaui::clearErrors();
    applyTheme(R"(theme { design = 5 })");
    EXPECT_EQ(luaui::errors().size(), 1u);
    EXPECT_EQ(theme().design, "material");
    luaui::clearErrors();
}

// A Theme built in C++ isn't checked against the registry: an unknown name draws the default design (Material here).
TEST_F(SkinTest, AnUnknownDesignFromCxxDrawsMaterial) {
    Theme t;
    t.design = "nope";
    setTheme(t);
    ASSERT_TRUE(applyPendingTheme());
    EXPECT_EQ(theme().design, "nope");
    EXPECT_EQ(skin().name(), "material");
}

// A registration doesn't switch the skin in the middle of a frame: a theme change between frames applies it.
TEST_F(SkinTest, ARegistrationTakesEffectWithTheNextThemeChange) {
    applyTheme(R"(theme { design = "test" })");
    const Skin* before = &skin();
    registerSkin("test", [] { return std::make_unique<TestSkin>(); });
    EXPECT_EQ(&skin(), before);
    setTheme(theme());
    ASSERT_TRUE(applyPendingTheme());
    EXPECT_NE(&skin(), before);
    EXPECT_EQ(skin().name(), "test");
}

// Replacing the active design's skin takes effect from the next frame without a theme change; registering another
// name leaves the active skin's instance alone.
TEST_F(SkinTest, ARegistrationTakesEffectFromTheNextFrame) {
    applyTheme(R"(theme { design = "test" })");
    run(R"(root = Column { Button { "OK" } })");
    m_h.renderFrames("root", 1);
    const Skin* before = &skin();
    registerSkin("other", [] { return std::make_unique<TestSkin>(); });
    m_h.renderFrames("root", 1);
    EXPECT_EQ(&skin(), before);
    registerSkin("test", [] { return std::make_unique<TestSkin>(); });
    EXPECT_EQ(&skin(), before); // still this frame
    m_h.renderFrames("root", 1);
    EXPECT_NE(&skin(), before);
    EXPECT_EQ(skin().name(), "test");
}

// unregisterSkin() removes a skin, never while a design alias draws with it; a theme naming it then draws with the
// default design's skin from the next frame. Its design stays until unregisterDesign().
TEST_F(SkinTest, AnUnregisteredSkinIsGone) {
    registerSkin("gone", Design{designFor("material")}, [] { return std::make_unique<TestSkin>(); });
    ASSERT_TRUE(registerSkinAlias("goneAlias", "gone"));
    applyTheme(R"(theme { design = "gone" })");
    EXPECT_EQ(skin().name(), "test");

    EXPECT_FALSE(unregisterSkin("gone")); // "goneAlias" draws with it
    EXPECT_TRUE(hasSkin("gone"));
    EXPECT_TRUE(removeSkinAlias("goneAlias"));
    EXPECT_TRUE(unregisterSkin("gone"));
    EXPECT_FALSE(unregisterSkin("gone"));
    EXPECT_FALSE(unregisterSkin("nothing"));
    EXPECT_FALSE(hasSkin("gone"));
    EXPECT_FALSE(skinOf("gone"));
    EXPECT_FALSE(std::ranges::contains(skinNames(), std::string{"gone"}));
    EXPECT_FALSE(std::ranges::contains(designNames(), std::string{"gone"}, &DesignName::name));
    EXPECT_TRUE(hasDesign("gone"));
    EXPECT_EQ(skin().name(), "test"); // still this frame
    run(R"(root = Column {})");
    m_h.renderFrames("root", 1);
    EXPECT_EQ(skin().name(), "material"); // the default design's
    EXPECT_TRUE(unregisterDesign("gone"));
}

// The controls inside a Material composite go through the skin: a skin that overrides iconButton, menuItem and
// textField (and nothing else) is asked for the snackbar's close button, the spin box's steppers, the dropdown's menu
// and rows and (the colorpicker feature's Material look) the color field's hex box, with the IDs the composites always
// gave them.
TEST_F(SkinTest, TheControlsInsideAMaterialCompositeAreTheSkins) {
    const auto drawn = [&](std::function<void(const Skin&)> body) {
        Composite::body = std::move(body);
        nestedCalls.clear();
        m_h.renderFrames("root", 2);
        std::vector<std::string> calls = nestedCalls;
        std::ranges::sort(calls);
        const auto [first, last] = std::ranges::unique(calls);
        calls.erase(first, last);
        return calls;
    };
    run(R"(root = Column { Composite {} })");

    applyTheme(R"(theme { design = "nested" })");
    ASSERT_EQ(skin().name(), "nested");
    double value = 5.0;
    EXPECT_EQ(drawn([&](const Skin& s) { s.spinBox("spin", &value, 0.0, 10.0, 1.0, 0, "Spin", 200.0f, false, {}); }),
              (std::vector<std::string>{"iconButton ##dec", "iconButton ##inc"}));
    const std::vector<std::string> items{"One", "Two"};
    int current = 0;
    DropdownOptions dropdown;
    dropdown.label = "Pick";
    EXPECT_EQ(drawn([&](const Skin& s) {
                  openPopup("drop", "##menu");
                  s.dropdown("drop", items, &current, dropdown, {});
              }),
              (std::vector<std::string>{"beginAnchoredMenu ##menu", "menuItem ##it One", "menuItem ##it Two"}));
    Color color{0.2f, 0.4f, 0.6f, 1.0f};
    EXPECT_EQ(drawn([&](const Skin&) {
                  openPopup("color", "##picker");
                  colorpicker::MaterialColorFieldLook{}.colorField("color", &color, "Color", false, 200.0f, {});
              }),
              (std::vector<std::string>{"textField ##hex"}));
    SnackbarContent snack;
    snack.message = "Saved";
    snack.closeIcon = true;
    EXPECT_EQ(drawn([&](const Skin& s) { s.snackbar(snack, 1.0f); }),
              (std::vector<std::string>{"iconButton ##snack_close"}));
    EXPECT_TRUE(luaui::errors().empty());

    // A composite another skin draws nests that skin's controls, not the active skin's.
    EXPECT_EQ(drawn([&](const Skin&) {
                  MaterialSkin material; // the base class: Material, its nested controls its own
                  material.spinBox("spin", &value, 0.0, 10.0, 1.0, 0, "Spin", 200.0f, false, {});
              }),
              std::vector<std::string>{});
}

// A whole design in one call: registerSkin(name, design, factory). `theme { design = name }` takes its seed, its tokens
// (the base Skin's tokens() included, under the theme's overrides), its type ramp, fonts, icon set and ImGui style; no
// core code knows it by name.
TEST_F(SkinTest, ADesignRegisteredWithItsSkin) {
    Design d;
    d.both.seed = "#123456";
    d.tokens = [](const Theme&) {
        SkinTokens k;
        k.controlHeight = 36.0f;
        return k;
    };
    d.typeScale = material::typeScale();
    d.typeScale[static_cast<std::size_t>(TextStyle::BodyMedium)].size = 15.0f;
    d.fonts.regular = "imlui:/fonts/Selawik-Regular.ttf";
    d.iconPack = "fluent";
    d.imguiStyle = [](const Theme& t, ImGuiStyle& st) {
        material::applyImGuiStyle(t, st);
        st.Colors[ImGuiCol_TextLink] = ImVec4{1, 0, 0, 1};
    };
    registerSkin("designed", d, [] { return std::make_unique<TestSkin>(); });
    EXPECT_TRUE(hasSkin("designed"));
    EXPECT_TRUE(hasDesign("designed"));

    applyTheme(R"(theme { design = "designed", tokens = { gap = 6 } })");
    EXPECT_TRUE(luaui::errors().empty());
    EXPECT_EQ(theme().seed, *parseHex("#123456"));
    EXPECT_FLOAT_EQ(skin().tokens().controlHeight, 36.0f);
    EXPECT_FLOAT_EQ(skin().tokens().gap, 6.0f);
    EXPECT_FLOAT_EQ(fontSize(TextStyle::BodyMedium), 15.0f);
    EXPECT_EQ(designFonts(theme()).regular, "imlui:/fonts/Selawik-Regular.ttf");
    EXPECT_TRUE(designFonts(theme()).medium.empty()); // the built-in face: the default design's (Roboto Medium)
    EXPECT_EQ(activeIconPack(), "fluent");
    EXPECT_EQ(iconGlyph("dismiss").pack, "fluent");
    EXPECT_TRUE(iconGlyph("dismiss").centered);
    EXPECT_EQ(iconGlyph("pets").pack, "material"); // not Fluent's: the next linked pack, Material Icons
    EXPECT_FALSE(iconGlyph("pets").centered);
    EXPECT_EQ(Color::from(ImGui::GetStyle().Colors[ImGuiCol_TextLink]), (Color{1, 0, 0, 1}));
    // A theme's own seed wins over the design's.
    applyTheme(R"(theme { design = "designed", seed = "#006A6A" })");
    EXPECT_EQ(theme().seed, *parseHex("#006A6A"));

    // Registering the design in effect again applies the theme again with it.
    d.typeScale[static_cast<std::size_t>(TextStyle::BodyMedium)].size = 17.0f;
    registerDesign("designed", d);
    ASSERT_TRUE(applyPendingTheme());
    EXPECT_FLOAT_EQ(fontSize(TextStyle::BodyMedium), 17.0f);

    // Back to Material: its type scale, its icon pack.
    applyTheme("theme {}");
    EXPECT_EQ(typeScale(), material::typeScale());
    EXPECT_EQ(activeIconPack(), "material");
}

// A skin registered without a design draws with Material's: tokens, type scale, icons and ImGui style.
TEST_F(SkinTest, ASkinWithoutADesignTakesMaterials) {
    EXPECT_FALSE(hasDesign("test"));
    applyTheme(R"(theme { design = "test" })");
    EXPECT_EQ(&designFor("test"), &designFor("material"));
    EXPECT_EQ(skin().tokens(), designTokens(theme()));
    EXPECT_EQ(skin().tokens().controlHeight, material::tokens().controlHeight);
    EXPECT_EQ(typeScale(), material::typeScale());
    EXPECT_EQ(activeIconPack(), "material");
    EXPECT_EQ(toHex(theme().seed), "#6750A4");
}

// Material is a design like Fluent: the registry registers material::design() under its name, and every part of it is
// set. imlui_tests names it first (imlui_set_skins(imlui_tests material fluent)), so it is the default design. A
// default Design is neutral, no design's data: what the theme layer applies before any design is registered.
TEST_F(SkinTest, MaterialIsARegisteredDesign) {
    EXPECT_EQ(defaultDesign(), material::designName);
    EXPECT_EQ(Theme{}.design, material::designName);
    ASSERT_TRUE(hasDesign(material::designName));
    const Design& d = designFor(material::designName);
    EXPECT_EQ(d.both.seed, toHex(material::seed));
    EXPECT_EQ(d.label, "Material");
    EXPECT_EQ(toHex(material::seed), "#6750A4");
    ASSERT_TRUE(d.tokens);
    Theme t;
    t.shape.extraLarge = 20.0f;
    SkinTokens expected = schemeTokenColors(material::tokens(), t.scheme);
    expected.overlayRadius = 20.0f;
    // Pressed at Material's pressedOpacity, not the scheme's default (MaterialTokensTest checks it).
    expected.pressedFill = t.scheme.onSurface.withAlpha(25.0f / 255.0f);
    const auto samePressed = [](SkinTokens k, Color pressed) {
        EXPECT_NEAR(k.pressedFill.a, pressed.a, 1e-6f);
        EXPECT_EQ(k.pressedFill.withAlpha(pressed.a), pressed);
        k.pressedFill = pressed;
        return k;
    };
    EXPECT_EQ(samePressed(d.tokens(t), expected.pressedFill), expected);
    EXPECT_EQ(samePressed(material::tokensFor(t), expected.pressedFill), expected);
    EXPECT_EQ(d.typeScale, material::typeScale());
    EXPECT_EQ(d.fonts.regular, material::regularFont); // Roboto, in the skin's files
    EXPECT_EQ(d.fonts.medium, material::mediumFont);
    EXPECT_EQ(d.iconPack, "material"); // Material Icons, the icon pack "material"
    EXPECT_TRUE(d.imguiStyle);

    const Design neutral;
    EXPECT_TRUE(neutral.both.seed.empty());
    EXPECT_FALSE(neutral.mode);
    EXPECT_FALSE(neutral.shape);
    EXPECT_FALSE(neutral.spacing);
    EXPECT_TRUE(neutral.fonts.regular.empty());
    EXPECT_TRUE(neutral.icons.empty());
    EXPECT_TRUE(neutral.style.empty());
    EXPECT_FALSE(neutral.tokens);
    EXPECT_EQ(neutral.typeScale, baseTypeScale());
    EXPECT_FALSE(neutral.imguiStyle);
    EXPECT_TRUE(neutral.iconPack.empty());
    for (const TextStyleInfo& style : baseTypeScale()) {
        EXPECT_EQ(style.size, 16.0f) << style.name;
        EXPECT_EQ(textStyleFromName(style.name).has_value(), true) << style.name;
    }
}
