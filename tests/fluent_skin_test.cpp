// The Fluent foundation: design "fluent" resolves FluentSkin, its Button follows the tokens (`theme { tokens = ... }`)
// and maps every Material variant, its colors are Fluent 2's web tokens (webLightTheme / webDarkTheme with the default
// brand, a brand ramp the seed or `primary` restyles), the ImGui style follows the tokens under it, the Material skin's
// chrome hooks give the values the elements always used, and the design switches at runtime both ways.
#include <gtest/gtest.h>

import std;

import imgui;
import imlui.color;
import imlui.skin.material;
import imlui.lua.errors;
import imlui.skin.fluent.colors;
import imlui.skin;
import imlui.skin.fluent;
import imlui.skin.fluent.button;
import imlui.skin.fluent.common;
import imlui.theme.dpi;
import imlui.theme.scheme;
import imlui.theme.skin_tokens;
import imlui.theme.theme;
import imlui.theme.typography;
import imlui.types.element;
import imlui.types.frame;
import imlui.types.type_builder;
import imlui.skin.material.button;
import imlui.widgets.common;
import imlui.test.headless_frame;
import imlui.controls;

using namespace imlui;

namespace {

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

/// Every color of fluent::Colors but the status and shadow structs.
constexpr Color fluent::Colors::* allColors[] = {
    &fluent::Colors::neutralForeground1,
    &fluent::Colors::neutralForeground2,
    &fluent::Colors::neutralForeground2Hover,
    &fluent::Colors::neutralForeground2Pressed,
    &fluent::Colors::neutralForeground2BrandHover,
    &fluent::Colors::neutralForeground2BrandPressed,
    &fluent::Colors::neutralForeground2BrandSelected,
    &fluent::Colors::neutralForeground3,
    &fluent::Colors::neutralForeground3Hover,
    &fluent::Colors::neutralForeground3Pressed,
    &fluent::Colors::neutralForeground4,
    &fluent::Colors::neutralForegroundDisabled,
    &fluent::Colors::neutralForegroundOnBrand,
    &fluent::Colors::neutralForegroundInverted,
    &fluent::Colors::neutralForegroundStaticInverted,
    &fluent::Colors::brandForeground1,
    &fluent::Colors::brandForeground2,
    &fluent::Colors::brandForegroundLink,
    &fluent::Colors::brandForegroundLinkHover,
    &fluent::Colors::brandForegroundLinkPressed,
    &fluent::Colors::compoundBrandForeground1,
    &fluent::Colors::compoundBrandForeground1Hover,
    &fluent::Colors::compoundBrandForeground1Pressed,
    &fluent::Colors::neutralBackground1,
    &fluent::Colors::neutralBackground1Hover,
    &fluent::Colors::neutralBackground1Pressed,
    &fluent::Colors::neutralBackground1Selected,
    &fluent::Colors::neutralBackground2,
    &fluent::Colors::neutralBackground2Hover,
    &fluent::Colors::neutralBackground2Pressed,
    &fluent::Colors::neutralBackground2Selected,
    &fluent::Colors::neutralBackground3,
    &fluent::Colors::neutralBackground3Hover,
    &fluent::Colors::neutralBackground3Pressed,
    &fluent::Colors::neutralBackground3Selected,
    &fluent::Colors::neutralBackground4,
    &fluent::Colors::neutralBackground5,
    &fluent::Colors::neutralBackground6,
    &fluent::Colors::neutralBackgroundInverted,
    &fluent::Colors::neutralBackgroundStatic,
    &fluent::Colors::neutralBackgroundDisabled,
    &fluent::Colors::subtleBackground,
    &fluent::Colors::subtleBackgroundHover,
    &fluent::Colors::subtleBackgroundPressed,
    &fluent::Colors::subtleBackgroundSelected,
    &fluent::Colors::transparentBackground,
    &fluent::Colors::backgroundOverlay,
    &fluent::Colors::brandBackground,
    &fluent::Colors::brandBackgroundHover,
    &fluent::Colors::brandBackgroundPressed,
    &fluent::Colors::brandBackgroundSelected,
    &fluent::Colors::compoundBrandBackground,
    &fluent::Colors::compoundBrandBackgroundHover,
    &fluent::Colors::compoundBrandBackgroundPressed,
    &fluent::Colors::brandBackground2,
    &fluent::Colors::brandBackground2Hover,
    &fluent::Colors::brandBackground2Pressed,
    &fluent::Colors::neutralStrokeAccessible,
    &fluent::Colors::neutralStrokeAccessibleHover,
    &fluent::Colors::neutralStrokeAccessiblePressed,
    &fluent::Colors::neutralStrokeAccessibleSelected,
    &fluent::Colors::neutralStroke1,
    &fluent::Colors::neutralStroke1Hover,
    &fluent::Colors::neutralStroke1Pressed,
    &fluent::Colors::neutralStroke1Selected,
    &fluent::Colors::neutralStroke2,
    &fluent::Colors::neutralStroke3,
    &fluent::Colors::neutralStrokeSubtle,
    &fluent::Colors::neutralStrokeOnBrand,
    &fluent::Colors::neutralStrokeOnBrand2,
    &fluent::Colors::neutralStrokeDisabled,
    &fluent::Colors::brandStroke1,
    &fluent::Colors::brandStroke2,
    &fluent::Colors::compoundBrandStroke,
    &fluent::Colors::compoundBrandStrokeHover,
    &fluent::Colors::compoundBrandStrokePressed,
    &fluent::Colors::transparentStroke,
    &fluent::Colors::strokeFocus1,
    &fluent::Colors::strokeFocus2,
};

/// `hex` ("#RRGGBB") as a Color.
Color hex(std::string_view s) { return *parseHex(s); }

bool inUnitRange(Color c) {
    for (const float v : {c.r, c.g, c.b, c.a})
        if (!(v >= 0.0f && v <= 1.0f)) return false;
    return true;
}

class FluentSkinTest : public ::testing::Test {
protected:
    FluentSkinTest() { m_h.registerType<Spot>("Spot"); }
    ~FluentSkinTest() override {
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
    /// The x distance from Spot `a`'s item to Spot `b`'s, less `a`'s 1px: what lies between them in a Row.
    float across(std::string_view a, std::string_view b) {
        return m_h.instance<Spot>(b)->pos().x - m_h.instance<Spot>(a)->pos().x - 1.0f;
    }
    /// The same in y, in a Column.
    float down(std::string_view a, std::string_view b) {
        return m_h.instance<Spot>(b)->pos().y - m_h.instance<Spot>(a)->pos().y - 1.0f;
    }
    /// A button's width and height as laid out: `button` between Spots in a Row and in a Column.
    ImVec2 laidOut(std::string_view button) {
        run(std::format(R"(
            a, b, c, d = Spot {{}}, Spot {{}}, Spot {{}}, Spot {{}}
            root = Column {{ spacing = 0, Row {{ spacing = 0, a, {0}, b }}, c, {0}, d }})",
                        button));
        m_h.renderFrames("root", 2);
        return {across("a", "b"), down("c", "d")};
    }
    [[nodiscard]] static const FluentSkin& fluentSkin() {
        const auto* f = dynamic_cast<const FluentSkin*>(&skin());
        EXPECT_NE(f, nullptr);
        return *f;
    }

    test::HeadlessFrame m_h{test::HeadlessFrame::Options{.builtins = true}};
};

} // namespace

TEST_F(FluentSkinTest, DesignFluentResolvesTheFluentSkin) {
    EXPECT_TRUE(hasSkin("fluent"));
    EXPECT_EQ(skin().name(), "material");
    EXPECT_EQ(dynamic_cast<const FluentSkin*>(&skin()), nullptr);
    applyTheme(R"(theme { design = "fluent" })");
    EXPECT_TRUE(luaui::errors().empty());
    EXPECT_EQ(theme().design, "fluent");
    EXPECT_EQ(skin().name(), "fluent");
    EXPECT_NE(dynamic_cast<const FluentSkin*>(&skin()), nullptr);
    EXPECT_EQ(skin().tokens(), fluent::tokens());
}

TEST_F(FluentSkinTest, ButtonSizesFollowTheTokens) {
    applyTheme(R"(theme { design = "fluent" })");
    const auto strong = [](std::string_view t) { return draw::measure(fluent::strongStyle, t).x; };
    const ImVec2 ok = laidOut(R"(Button { "OK" })");
    EXPECT_FLOAT_EQ(ok.y, dp(32));
    // v9's medium button: at least 96dp wide; past that paddingX on both sides of the Semibold label.
    EXPECT_FLOAT_EQ(ok.x, dp(96));
    const std::string longLabel = "A rather long button label";
    EXPECT_FLOAT_EQ(laidOut(std::format(R"(Button {{ "{}" }})", longLabel)).x, strong(longLabel) + 2.0f * dp(12));

    applyTheme(R"(theme { design = "fluent", tokens = { controlHeight = 40 } })");
    EXPECT_FLOAT_EQ(skin().tokens().controlHeight, 40.0f);
    EXPECT_FLOAT_EQ(laidOut(R"(Button { "OK" })").y, dp(40));

    applyTheme(R"(theme { design = "fluent", tokens = { controlHeight = 30, density = 2, paddingX = 0 } })");
    const ImVec2 dense = laidOut(R"(Button { "OK" })");
    EXPECT_FLOAT_EQ(dense.y, dp(60));
    EXPECT_FLOAT_EQ(dense.x, dp(60)); // no padding, so no minimum: the label is narrower than the height
    EXPECT_TRUE(luaui::errors().empty());

    // A fixed size wins; an icon adds its size and 6dp.
    applyTheme(R"(theme { design = "fluent" })");
    EXPECT_FLOAT_EQ(laidOut(R"(Button { "OK", width = 150, height = 20 })").x, 150.0f);
    EXPECT_FLOAT_EQ(laidOut(R"(Button { "OK", width = 150, height = 20 })").y, 20.0f);
    EXPECT_FLOAT_EQ(laidOut(std::format(R"(Button {{ "{}", icon = "add" }})", longLabel)).x,
                    strong(longLabel) + dp(20) + dp(6) + 2.0f * dp(12));
    // Icon-only (v9's iconOnly): a controlHeight square.
    const ImVec2 iconOnly = laidOut(R"(Button { "", icon = "add" })");
    EXPECT_FLOAT_EQ(iconOnly.x, dp(32));
    EXPECT_FLOAT_EQ(iconOnly.y, dp(32));
}

// v9's Button metrics: the label in body1Strong (Semibold), 6dp icon spacing, a 96dp minimum width (64dp at the
// small preset, still 96dp at the large one).
TEST_F(FluentSkinTest, ButtonMetricsAreV9s) {
    applyTheme(R"(theme { design = "fluent" })");
    EXPECT_EQ(fluent::strongStyle, TextStyle::LabelLarge);
    EXPECT_EQ(textStyleInfo(fluent::strongStyle).weight, Weight::Medium); // Selawik Semibold under Fluent
    EXPECT_FLOAT_EQ(textStyleInfo(fluent::strongStyle).size, 14.0f);
    EXPECT_FLOAT_EQ(fluent::buttonMinWidth(fluentSkin().look()), dp(96));
    EXPECT_FLOAT_EQ(fluent::buttonIconSpacing(fluentSkin().look()), dp(6));
    applyTheme(R"(theme { design = "fluent", tokens = { controlHeight = 24, paddingX = 8, iconSize = 16 } })");
    EXPECT_FLOAT_EQ(fluent::buttonMinWidth(fluentSkin().look()), dp(64));
    EXPECT_FLOAT_EQ(laidOut(R"(Button { "OK" })").x, dp(64));
    EXPECT_FLOAT_EQ(laidOut(R"(Button { "OK" })").y, dp(24));
    applyTheme(R"(theme { design = "fluent", tokens = { controlHeight = 40, paddingX = 16, iconSize = 24 } })");
    EXPECT_FLOAT_EQ(fluent::buttonMinWidth(fluentSkin().look()), dp(96));

    // A subtle button's icon turns brand on hover and press; a primary button's disabled border is transparent.
    applyTheme(R"(theme { design = "fluent" })");
    const fluent::Look look = fluentSkin().look();
    using fluent::Fill, fluent::State;
    const Color rest = fluent::controlColors(look, Fill::Subtle, State::Rest).text;
    EXPECT_EQ(fluent::subtleIconColor(look, State::Rest, rest), rest);
    EXPECT_EQ(fluent::subtleIconColor(look, State::Hover, rest), look.colors.neutralForeground2BrandHover);
    EXPECT_EQ(fluent::subtleIconColor(look, State::Pressed, rest), look.colors.neutralForeground2BrandPressed);
    EXPECT_EQ(fluent::controlColors(look, Fill::Accent, State::Disabled).stroke.a, 0.0f);
    EXPECT_TRUE(luaui::errors().empty());
}

// filled/tonal -> accent, outlined/elevated -> standard, text -> subtle, fab -> accent and larger.
TEST_F(FluentSkinTest, VariantsMapToFluentFills) {
    EXPECT_EQ(fluent::variantFill(ButtonVariant::Filled), fluent::Fill::Accent);
    EXPECT_EQ(fluent::variantFill(ButtonVariant::Tonal), fluent::Fill::Accent);
    EXPECT_EQ(fluent::variantFill(ButtonVariant::Outlined), fluent::Fill::Standard);
    EXPECT_EQ(fluent::variantFill(ButtonVariant::Elevated), fluent::Fill::Standard);
    EXPECT_EQ(fluent::variantFill(ButtonVariant::Text), fluent::Fill::Subtle);
    EXPECT_EQ(fluent::variantFill(ButtonVariant::Fab), fluent::Fill::Accent);

    applyTheme(R"(theme { design = "fluent" })");
    const fluent::Look look = fluentSkin().look();
    const fluent::Colors& c = look.colors;
    using fluent::Fill, fluent::State;
    // Fluent 2's primary, secondary and subtle buttons (Fluent UI React v9's Button styles).
    EXPECT_EQ(fluent::controlColors(look, Fill::Accent, State::Rest).fill, c.brandBackground);
    EXPECT_EQ(fluent::controlColors(look, Fill::Accent, State::Rest).stroke.a, 0.0f);
    EXPECT_EQ(fluent::controlColors(look, Fill::Accent, State::Rest).text, c.neutralForegroundOnBrand);
    EXPECT_EQ(fluent::controlColors(look, Fill::Accent, State::Hover).fill, c.brandBackgroundHover);
    EXPECT_EQ(fluent::controlColors(look, Fill::Accent, State::Pressed).fill, c.brandBackgroundPressed);
    EXPECT_EQ(fluent::controlColors(look, Fill::Accent, State::Disabled).fill, c.neutralBackgroundDisabled);
    EXPECT_EQ(fluent::controlColors(look, Fill::Standard, State::Rest).fill, c.neutralBackground1);
    EXPECT_EQ(fluent::controlColors(look, Fill::Standard, State::Rest).stroke, c.neutralStroke1);
    EXPECT_EQ(fluent::controlColors(look, Fill::Standard, State::Rest).bottomStroke, c.neutralStroke1);
    EXPECT_EQ(fluent::controlColors(look, Fill::Standard, State::Hover).stroke, c.neutralStroke1Hover);
    EXPECT_EQ(fluent::controlColors(look, Fill::Standard, State::Disabled).text, c.neutralForegroundDisabled);
    EXPECT_EQ(fluent::controlColors(look, Fill::Subtle, State::Rest).fill.a, 0.0f);
    EXPECT_EQ(fluent::controlColors(look, Fill::Subtle, State::Rest).text, c.neutralForeground2);
    EXPECT_EQ(fluent::controlColors(look, Fill::Subtle, State::Hover).fill, c.subtleBackgroundHover);

    // Every variant draws at the control height but the FAB, which is larger; a FAB without a label is square.
    const float h = laidOut(R"(Button { "OK" })").y;
    for (const char* variant : {"tonal", "outlined", "elevated", "text"})
        EXPECT_FLOAT_EQ(laidOut(std::format(R"(Button {{ "OK", variant = "{}" }})", variant)).y, h) << variant;
    EXPECT_FLOAT_EQ(laidOut(R"(Button { "OK", variant = "fab" })").y, h + dp(16));
    const ImVec2 fab = laidOut(R"(Button { "", icon = "add", variant = "fab" })");
    EXPECT_FLOAT_EQ(fab.x, fab.y);
    EXPECT_TRUE(luaui::errors().empty());

    // buttonFill = "outline": the accent fills become an accent outline.
    applyTheme(R"(theme { design = "fluent", tokens = { buttonFill = "outline" } })");
    const fluent::Look outline = fluentSkin().look();
    EXPECT_EQ(fluent::controlColors(outline, Fill::Accent, State::Rest).fill.a, 0.0f);
    EXPECT_EQ(fluent::controlColors(outline, Fill::Accent, State::Rest).stroke, outline.colors.compoundBrandStroke);
    EXPECT_EQ(fluent::controlColors(outline, Fill::Accent, State::Rest).text, outline.colors.brandForeground1);
}

// Clicks and the disabled state go through the Fluent button like through Material's.
TEST_F(FluentSkinTest, ButtonClicksAndDisables) {
    applyTheme(R"(theme { design = "fluent" })");
    run(R"(
        clicks = 0
        a, b = Spot {}, Spot {}
        root = Column { spacing = 0,
            a, Button { "Go", width = 100, onClicked = function() clicks = clicks + 1 end },
            b, Button { "Off", width = 100, enabled = false, onClicked = function() clicks = clicks + 10 end } })");
    m_h.renderFrames("root", 2);
    const float h = dp(32);
    for (const char* spot : {"a", "b"}) {
        const ImVec2 at = m_h.instance<Spot>(spot)->pos();
        m_h.click("root", at.x + 50.0f, at.y + 1.0f + h * 0.5f, 2);
    }
    EXPECT_EQ(m_h.run("assert(clicks == 1, 'clicks: ' .. clicks)"), "");
}

// With Fluent's web brand (#0F6CBD, a Lua theme's seed under design "fluent" when it sets none) the colors are
// webLightTheme's and webDarkTheme's (microsoft/fluentui packages/tokens, commit 8382188).
TEST_F(FluentSkinTest, DefaultBrandColorsAreFluentWebThemes) {
    EXPECT_EQ(fluent::brandRamp(fluent::webBrandKey), fluent::webBrandRamp());
    EXPECT_EQ(toHex(fluent::brandSlot(fluent::webBrandRamp(), 10)), "#061724");
    EXPECT_EQ(toHex(fluent::brandSlot(fluent::webBrandRamp(), 160)), "#EBF3FC");
    EXPECT_EQ(toHex(fluent::grey(14)), "#242424");
    EXPECT_EQ(toHex(fluent::grey(30)), "#4D4D4D");
    EXPECT_EQ(toHex(fluent::grey(98)), "#FAFAFA");

    const fluent::Colors l = fluent::colorsFor(fluent::webBrandKey, false);
    const fluent::Colors d = fluent::colorsFor(fluent::webBrandKey, true);
    // webLightTheme
    for (const auto& [color, expected] : std::initializer_list<std::pair<Color, std::string_view>>{
             {l.neutralForeground1, "#242424"},       {l.neutralForeground2, "#424242"},
             {l.neutralForeground3, "#616161"},       {l.neutralForegroundDisabled, "#BDBDBD"},
             {l.neutralForegroundOnBrand, "#FFFFFF"}, {l.neutralBackground1, "#FFFFFF"},
             {l.neutralBackground1Hover, "#F5F5F5"},  {l.neutralBackground1Pressed, "#E0E0E0"},
             {l.neutralBackground2, "#FAFAFA"},       {l.neutralBackground3, "#F5F5F5"},
             {l.neutralBackground6, "#E6E6E6"},       {l.neutralBackgroundDisabled, "#F0F0F0"},
             {l.subtleBackgroundHover, "#F5F5F5"},    {l.subtleBackgroundPressed, "#E0E0E0"},
             {l.subtleBackgroundSelected, "#EBEBEB"}, {l.neutralStroke1, "#D1D1D1"},
             {l.neutralStroke2, "#E0E0E0"},           {l.neutralStrokeAccessible, "#616161"},
             {l.neutralStrokeDisabled, "#E0E0E0"},    {l.brandBackground, "#0F6CBD"},
             {l.brandBackgroundHover, "#115EA3"},     {l.brandBackgroundPressed, "#0C3B5E"},
             {l.brandBackgroundSelected, "#0F548C"},  {l.brandBackground2, "#EBF3FC"},
             {l.compoundBrandBackground, "#0F6CBD"},  {l.compoundBrandStroke, "#0F6CBD"},
             {l.brandForeground1, "#0F6CBD"},         {l.brandForegroundLink, "#115EA3"},
             {l.brandForegroundLinkHover, "#0F548C"}, {l.strokeFocus2, "#000000"},
             {l.statusDanger.foreground1, "#B10E1C"}, {l.statusSuccess.foreground1, "#0E700E"},
             {l.statusWarning.foreground1, "#BC4B09"}})
        EXPECT_EQ(toHex(color), expected) << "light " << expected;
    EXPECT_EQ(l.subtleBackground.a, 0.0f);
    EXPECT_EQ(l.backgroundOverlay, (Color{0, 0, 0, 0.4f}));
    // webDarkTheme
    for (const auto& [color, expected] :
         std::initializer_list<std::pair<Color, std::string_view>>{{d.neutralForeground1, "#FFFFFF"},
                                                                   {d.neutralForeground2, "#D6D6D6"},
                                                                   {d.neutralForeground3, "#ADADAD"},
                                                                   {d.neutralForegroundDisabled, "#5C5C5C"},
                                                                   {d.neutralBackground1, "#292929"},
                                                                   {d.neutralBackground1Hover, "#3D3D3D"},
                                                                   {d.neutralBackground1Pressed, "#1F1F1F"},
                                                                   {d.neutralBackground2, "#1F1F1F"},
                                                                   {d.neutralBackground3, "#141414"},
                                                                   {d.subtleBackgroundHover, "#383838"},
                                                                   {d.neutralStroke1, "#666666"},
                                                                   {d.neutralStroke2, "#525252"},
                                                                   {d.neutralStrokeAccessible, "#ADADAD"},
                                                                   {d.brandBackground, "#115EA3"},
                                                                   {d.brandBackgroundHover, "#0F6CBD"},
                                                                   {d.brandBackgroundPressed, "#0C3B5E"},
                                                                   {d.compoundBrandBackground, "#479EF5"},
                                                                   {d.compoundBrandStroke, "#479EF5"},
                                                                   {d.brandForeground1, "#479EF5"},
                                                                   {d.brandForegroundLink, "#479EF5"},
                                                                   {d.brandBackground2, "#082338"},
                                                                   {d.strokeFocus2, "#FFFFFF"},
                                                                   {d.statusDanger.foreground1, "#DC626D"}})
        EXPECT_EQ(toHex(color), expected) << "dark " << expected;
    EXPECT_EQ(d.backgroundOverlay, (Color{0, 0, 0, 0.5f}));
    // shadow4: 0 0 2px ambient, 0 2px 4px key; ambient 12% / 24%, key 14% / 28%.
    EXPECT_EQ(l.shadow4, (fluent::Shadow{{0, 0, 0, 0.12f}, 2, {0, 0, 0, 0.14f}, 2, 4}));
    EXPECT_EQ(d.shadow64, (fluent::Shadow{{0, 0, 0, 0.24f}, 8, {0, 0, 0, 0.28f}, 32, 64}));

    int differ = 0;
    for (const auto member : allColors) {
        EXPECT_TRUE(inUnitRange(d.*member));
        EXPECT_TRUE(inUnitRange(l.*member));
        differ += d.*member != l.*member ? 1 : 0;
    }
    EXPECT_GT(differ, 60);

    // A Lua theme with design "fluent" and no seed has the web brand: the skin draws with these.
    applyTheme(R"(theme { design = "fluent", dark = false })");
    EXPECT_EQ(theme().seed, fluent::webBrandKey);
    EXPECT_EQ(fluentSkin().colors(), l);
    applyTheme(R"(theme { design = "fluent" })");
    EXPECT_EQ(fluentSkin().colors(), d);
    // Material keeps its own default seed.
    applyTheme(R"(theme { design = "material" })");
    EXPECT_EQ(toHex(theme().seed), "#6750A4");
}

// The seed (or a `primary` override) restyles the brand ramp: Fluent's lightness ladder at the key's hue and chroma.
// The neutrals stay Fluent's greys.
TEST_F(FluentSkinTest, SeedRestylesTheBrandRamp) {
    const fluent::BrandRamp& web = fluent::webBrandRamp();
    const fluent::BrandRamp orange = fluent::brandRamp(hex("#D83B01"));
    for (std::size_t i = 0; i < orange.size(); ++i) {
        EXPECT_TRUE(inUnitRange(orange[i])) << i;
        EXPECT_NE(orange[i], web[i]) << i;
        // Dark to light, as Fluent's ramp.
        if (i > 0) {
            const auto luma = [](Color c) { return 0.2126f * c.r + 0.7152f * c.g + 0.0722f * c.b; };
            EXPECT_GT(luma(orange[i]), luma(orange[i - 1])) << i;
        }
    }
    // Slot 80 is the key's hue: red dominates.
    const Color key = fluent::brandSlot(orange, 80);
    EXPECT_GT(key.r, key.g);
    EXPECT_GT(key.r, key.b);
    // A grey key gives a grey ramp.
    for (const Color c : fluent::brandRamp(hex("#808080"))) {
        EXPECT_NEAR(c.r, c.g, 0.01f);
        EXPECT_NEAR(c.g, c.b, 0.01f);
    }
    // Teams' brand key (#5B5FC7) comes close to Fluent's own Teams ramp (brandTeams) at the key and the light end.
    const fluent::BrandRamp teams = fluent::brandRamp(hex("#5B5FC7"));
    for (const auto& [slot, expected] :
         {std::pair{80, "#5B5FC7"}, std::pair{140, "#C5CBFA"}, std::pair{160, "#E8EBFA"}}) {
        const Color got = fluent::brandSlot(teams, slot), want = hex(expected);
        EXPECT_NEAR(got.r, want.r, 0.04f) << slot;
        EXPECT_NEAR(got.g, want.g, 0.04f) << slot;
        EXPECT_NEAR(got.b, want.b, 0.04f) << slot;
    }

    // Through a theme: the seed restyles the brand tokens, not the neutrals.
    applyTheme(R"(theme { design = "fluent", dark = false, seed = "#D83B01" })");
    const fluent::Colors& c = fluentSkin().colors();
    const fluent::Colors webLight = fluent::colorsFor(fluent::webBrandKey, false);
    EXPECT_EQ(c.brandBackground, fluent::brandSlot(orange, 80));
    EXPECT_EQ(c.brandBackgroundHover, fluent::brandSlot(orange, 70));
    EXPECT_EQ(c.brandForegroundLink, fluent::brandSlot(orange, 70));
    EXPECT_EQ(c.neutralBackground1, webLight.neutralBackground1);
    EXPECT_EQ(c.neutralForeground1, webLight.neutralForeground1);
    EXPECT_EQ(c.neutralStroke1, webLight.neutralStroke1);
    // A `primary` override is the key instead of the seed.
    applyTheme(R"(theme { design = "fluent", dark = false, colors = { primary = "#FF0000" } })");
    EXPECT_TRUE(luaui::errors().empty());
    EXPECT_EQ(keyColor(theme()), (Color{1, 0, 0, 1}));
    const fluent::Colors& red = fluentSkin().colors();
    EXPECT_EQ(red, fluent::colorsFor(Color{1, 0, 0, 1}, false)); // and the cache followed the theme
    EXPECT_GT(red.brandBackground.r, red.brandBackground.b);
    // The ImGui style takes them too.
    EXPECT_EQ(Color::from(ImGui::GetStyle().Colors[ImGuiCol_TextLink]), red.brandForegroundLink);
}

// Under design "fluent" (preset "material") ImGui's own style follows the tokens and the Fluent colors; the `style`
// and `imgui` overrides still apply after it, and the other presets are untouched.
TEST_F(FluentSkinTest, ImGuiStyleFollowsTheTokens) {
    const ImGuiStyle& st = ImGui::GetStyle();
    const float materialWindow = st.WindowRounding;
    applyTheme(R"(theme { design = "fluent" })");
    // Fluent 2: controls, menus and popovers borderRadiusMedium (4), dialogs and windows borderRadiusXLarge (8).
    EXPECT_FLOAT_EQ(st.FrameRounding, std::trunc(dp(4)));
    EXPECT_FLOAT_EQ(st.PopupRounding, std::trunc(dp(4)));
    EXPECT_FLOAT_EQ(st.WindowRounding, std::trunc(dp(8)));
    EXPECT_NE(st.WindowRounding, materialWindow);
    EXPECT_FLOAT_EQ(st.FrameBorderSize, std::trunc(dp(1)));
    const fluent::Colors& c = fluentSkin().colors();
    EXPECT_EQ(Color::from(st.Colors[ImGuiCol_WindowBg]), c.neutralBackground2);
    EXPECT_EQ(Color::from(st.Colors[ImGuiCol_PopupBg]), c.neutralBackground1);
    EXPECT_EQ(Color::from(st.Colors[ImGuiCol_FrameBg]), c.neutralBackground1);
    EXPECT_EQ(Color::from(st.Colors[ImGuiCol_Border]), c.neutralStroke2);
    EXPECT_EQ(Color::from(st.Colors[ImGuiCol_NavCursor]), c.strokeFocus2);
    EXPECT_EQ(fluentSkin().applicationBackground(), std::optional<Color>{c.neutralBackground2});

    applyTheme(R"(theme { design = "fluent", tokens = { controlRadius = 6, overlayRadius = 0 } })");
    EXPECT_FLOAT_EQ(st.FrameRounding, std::trunc(dp(6)));
    EXPECT_FLOAT_EQ(st.PopupRounding, std::trunc(dp(6)));
    EXPECT_FLOAT_EQ(st.WindowRounding, 0.0f);

    applyTheme(R"(theme { design = "fluent", style = { FrameRounding = 9 }, imgui = { WindowBg = "#123456" } })");
    EXPECT_FLOAT_EQ(st.FrameRounding, std::trunc(dp(9)));
    EXPECT_EQ(toHex(Color::from(st.Colors[ImGuiCol_WindowBg])), "#123456");
    EXPECT_EQ(skin().applicationBackground(), std::nullopt); // the override shows at the root

    applyTheme(R"(theme { design = "fluent", preset = "imgui-light" })");
    ImGuiStyle stock;
    ImGui::StyleColorsLight(&stock);
    EXPECT_EQ(Color::from(st.Colors[ImGuiCol_WindowBg]), Color::from(stock.Colors[ImGuiCol_WindowBg]));
}

// The Material skin's chrome hooks are what the elements used before they asked the skin.
TEST_F(FluentSkinTest, MaterialChromeIsTheElementsOldLook) {
    const MaterialSkin material;
    const Scheme& s = theme().scheme;
    EXPECT_EQ(material.applicationBackground(), std::nullopt);
    const Skin::WindowChrome w = material.windowChrome();
    EXPECT_EQ(w.background, s.surfaceContainerLow);
    EXPECT_EQ(w.titleBar, s.surfaceContainer);
    EXPECT_EQ(w.titleBarActive, s.surfaceContainerHigh);
    EXPECT_EQ(w.border, s.outlineVariant);
    EXPECT_FLOAT_EQ(w.borderSize, dp(1));
    EXPECT_FLOAT_EQ(material.scrollViewRounding(), dp(theme().shape.medium));
    EXPECT_EQ(material.navigationBarColor(), s.surfaceContainer);
    EXPECT_EQ(material.navigationRailColor(), s.surface);
    for (const auto& [name, variant, height] :
         {std::tuple{"small", TopAppBarVariant::Small, 64.0f}, std::tuple{"center", TopAppBarVariant::Center, 64.0f},
          std::tuple{"medium", TopAppBarVariant::Medium, 112.0f},
          std::tuple{"large", TopAppBarVariant::Large, 152.0f}}) {
        const Skin::TopAppBarChrome bar = material.topAppBarChrome(variant);
        EXPECT_FLOAT_EQ(bar.rowHeight, dp(64)) << name;
        EXPECT_FLOAT_EQ(bar.height, dp(height)) << name;
        EXPECT_EQ(bar.title, s.onSurface);
    }
    const Skin::TableChrome table = material.tableChrome();
    EXPECT_EQ(table.border, s.outlineVariant);
    EXPECT_EQ(table.header, s.secondaryContainer);
    EXPECT_EQ(table.selectedText, s.onSecondaryContainer);
    EXPECT_FLOAT_EQ(table.cellPaddingX, dp(16));
    EXPECT_FLOAT_EQ(table.headerHeight, dp(56));
    EXPECT_EQ(material.separatorTextColor(), s.onSurfaceVariant);
    EXPECT_EQ(material.linkColor(), std::nullopt);
}

// material -> fluent -> material at runtime: the layout follows each design's sizes, and comes back to Material's.
TEST_F(FluentSkinTest, SwitchingDesignsAtRuntime) {
    const ImVec2 material = laidOut(R"(Button { "Switch" })");
    applyTheme(R"(theme { design = "fluent" })");
    const ImVec2 fluent = laidOut(R"(Button { "Switch" })");
    EXPECT_NE(fluent.y, material.y);
    EXPECT_NE(fluent.x, material.x);
    applyTheme(R"(theme { design = "material" })");
    EXPECT_EQ(skin().name(), "material");
    const ImVec2 back = laidOut(R"(Button { "Switch" })");
    EXPECT_FLOAT_EQ(back.x, material.x);
    EXPECT_FLOAT_EQ(back.y, material.y);
    // themeState switches too.
    run(R"(ts = themeState { design = "fluent" })");
    ASSERT_TRUE(applyPendingTheme());
    EXPECT_EQ(skin().name(), "fluent");
    run(R"(ts.design = "material")");
    ASSERT_TRUE(applyPendingTheme());
    EXPECT_EQ(skin().name(), "material");
}
