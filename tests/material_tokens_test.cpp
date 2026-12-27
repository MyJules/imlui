// The Material skin is token-driven: its tokens() are Material 3's metrics with the theme's `tokens` overrides (the
// overlay radius following `shape.extraLarge`), every md:: widget it forwards to draws with them, the defaults are
// Material 3's own sizes, a Skin subclass overriding tokens() restyles the Material controls, and an md:: call outside
// a skin keeps Material's defaults whatever the theme overrides. Under the "design" preset ImGui's own style follows
// the same tokens, and is the scheme and shape mapping it always was without overrides.
#include <gtest/gtest.h>

import std;

import imgui;
import imlui.color;
import imlui.features.colorpicker.looks.material;
import imlui.controls;
import imlui.lua.errors;
import imlui.skin;
import imlui.theme.dpi;
import imlui.theme.scheme;
import imlui.theme.skin_tokens;
import imlui.theme.style_fields;
import imlui.theme.theme;
import imlui.theme.typography;
import imlui.widgets;
import imlui.test.headless_frame;
import imlui.skin.material;

using namespace imlui;

namespace {

/// A Material skin with its own tokens: what a subclass overriding tokens() gets.
class RoomySkin final : public MaterialSkin {
public:
    [[nodiscard]] const SkinTokens& tokens() const override { return m_tokens; }

private:
    SkinTokens m_tokens = [] {
        SkinTokens t = material::tokens();
        t.controlHeight = 56.0f;
        return t;
    }();
};

/// The sizes of the Material controls that follow the tokens, as `sk` measures them.
struct Sizes {
    ImVec2 button, iconButton, checkbox, chip, segmented, textField, dropdown, spinBox, listItem, listItem2, expander,
        tabs, stackedTabs, navigationItem, colorField;
};

class MaterialTokensTest : public ::testing::Test {
protected:
    ~MaterialTokensTest() override {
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

    /// One ImGui frame: `body` runs inside a full-display window.
    template <class F>
    void frame(F&& body) {
        ImGui::NewFrame();
        ImGui::SetNextWindowPos({0.0f, 0.0f});
        ImGui::SetNextWindowSize(ImGui::GetIO().DisplaySize);
        ImGui::Begin("##tokens", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoSavedSettings);
        std::forward<F>(body)();
        ImGui::End();
        ImGui::Render();
    }

    Sizes sizes(const Skin& sk) {
        Sizes z;
        frame([&] {
            const std::vector<std::string> items{"One", "Two"};
            const std::vector<TabInfo> tabs{{"One", ""}, {"Two", ""}}, iconTabs{{"One", "star"}, {"Two", "home"}};
            z.button = sk.buttonSize("OK", ButtonVariant::Filled, {0, 0}, {});
            z.iconButton = sk.iconButtonSize();
            z.checkbox = sk.checkboxSize("Check");
            z.chip = sk.chipSize("Chip", false, ChipVariant::Filter, {}, false);
            z.segmented = sk.segmentedSize(items, 0.0f);
            TextFieldOptions field;
            field.label = "Label";
            ListItemOptions item, item2;
            item.headline = item2.headline = "Item";
            item2.supporting = "More";
            z.textField = sk.textFieldSize(field);
            z.dropdown = sk.dropdownSize(DropdownOptions{});
            z.spinBox = sk.spinBoxSize("Count", 0.0f, false, {});
            z.listItem = sk.listItemSize(item);
            z.listItem2 = sk.listItemSize(item2);
            z.expander = sk.expanderSize({}, -1.0f);
            z.tabs = sk.tabsSize(tabs, false, -1.0f);
            z.stackedTabs = sk.tabsSize(iconTabs, false, -1.0f);
            z.navigationItem = sk.navigationItemSize(-1.0f);
            // The colorpicker feature's Material look: the active skin's tokens.
            z.colorField = colorpicker::MaterialColorFieldLook{}.colorFieldSize(Color{0, 0, 0, 1}, "Color", 0.0f, {});
        });
        return z;
    }

    test::HeadlessFrame m_h{test::HeadlessFrame::Options{.builtins = true}};
};

} // namespace

// Without overrides the Material skin's tokens are Material 3's metrics; its overlay radius is the shape scale's
// extraLarge (a dialog's corners), which a theme's `shape` sets as before.
TEST_F(MaterialTokensTest, DefaultsAreMaterial3sMetrics) {
    // Its scheme's fills; pressed at its pressedOpacity (TheHoverAndPressedFillsFollowTheStateLayerOpacities).
    SkinTokens drawn = skin().tokens(), expected = schemeTokenColors(material::tokens(), theme().scheme);
    drawn.pressedFill = expected.pressedFill = schemeTokenColor;
    EXPECT_EQ(drawn, expected);
    const SkinTokens& t = skin().tokens();
    EXPECT_FLOAT_EQ(t.controlHeight, 40.0f);
    EXPECT_FLOAT_EQ(t.compactHeight, 32.0f);
    EXPECT_FLOAT_EQ(t.controlRadius, 20.0f);
    EXPECT_FLOAT_EQ(t.overlayRadius, 28.0f);
    EXPECT_FLOAT_EQ(t.strokeWidth, 1.0f);
    EXPECT_FLOAT_EQ(t.focusStrokeWidth, 3.0f);
    EXPECT_FLOAT_EQ(t.focusOffset, 2.0f);
    EXPECT_FLOAT_EQ(t.paddingX, 24.0f);
    EXPECT_FLOAT_EQ(t.iconSize, 18.0f);
    EXPECT_FLOAT_EQ(t.submenuGap, 0.0f);

    applyTheme(R"(theme { shape = { extraLarge = 20 } })");
    EXPECT_FLOAT_EQ(skin().tokens().overlayRadius, 20.0f);
    applyTheme(R"(theme { shape = { extraLarge = 20 }, tokens = { overlayRadius = 6 } })");
    EXPECT_FLOAT_EQ(skin().tokens().overlayRadius, 6.0f);
    EXPECT_TRUE(luaui::errors().empty());
}

// The neutral looks' hover and pressed layers are Material's state layer: onSurface at hoverOpacity and pressedOpacity,
// so `hoverOpacity` restyles a dock tab or a table header as it does Material's controls. A set hoverFill still wins,
// and without a pressedFill of the theme's presses at 1.5 times its alpha; a set pressedFill wins too.
TEST_F(MaterialTokensTest, TheHoverAndPressedFillsFollowTheStateLayerOpacities) {
    const auto alpha = [](Color c) { return static_cast<int>(c.a * 255.0f + 0.5f); };
    const Color onSurface = theme().scheme.onSurface;
    SkinTokens k = designTokens(theme());
    EXPECT_EQ(k.hoverFill, onSurface.withAlpha(0.08f));
    EXPECT_EQ(k.pressedFill.withAlpha(1.0f), onSurface);
    EXPECT_EQ(alpha(k.pressedFill), 25); // 1.25 x the hover's 20/255, as drawn: Material's 10%, as it always pressed

    applyTheme(R"(theme { tokens = { hoverOpacity = 0.12, pressedOpacity = 0.24 } })");
    EXPECT_TRUE(luaui::errors().empty());
    k = designTokens(theme());
    EXPECT_EQ(k.hoverFill, onSurface.withAlpha(0.12f));
    EXPECT_EQ(skin().tokens().hoverFill, k.hoverFill);
    EXPECT_EQ(skin().tokens().pressedFill, k.pressedFill);
    EXPECT_EQ(alpha(k.pressedFill), 62); // twice the hover's 31/255, as drawn

    applyTheme(R"(theme { tokens = { hoverOpacity = 0.12, hoverFill = "#12345640" } })");
    EXPECT_TRUE(luaui::errors().empty());
    k = designTokens(theme());
    EXPECT_EQ(k.hoverFill, *parseHex("#12345640"));
    EXPECT_EQ(k.pressedFill.withAlpha(1.0f), parseHex("#123456").value());
    EXPECT_EQ(alpha(k.pressedFill), 96); // 1.5 x 0x40: the theme's hover, not Material's opacities

    applyTheme(R"(theme { tokens = { hoverFill = "#12345640", pressedFill = "#654321" } })");
    EXPECT_TRUE(luaui::errors().empty());
    EXPECT_EQ(designTokens(theme()).pressedFill, *parseHex("#654321"));
}

// The defaults give the sizes Material always had.
TEST_F(MaterialTokensTest, DefaultSizesAreMaterials) {
    const Sizes z = sizes(skin());
    EXPECT_FLOAT_EQ(z.button.y, dp(40));
    EXPECT_FLOAT_EQ(z.button.x, std::max(draw::measure(TextStyle::LabelLarge, "OK").x + 2.0f * dp(24), dp(48)));
    EXPECT_FLOAT_EQ(z.iconButton.x, dp(48));
    EXPECT_FLOAT_EQ(z.checkbox.y, dp(40));
    EXPECT_FLOAT_EQ(z.chip.y, dp(32));
    EXPECT_FLOAT_EQ(z.chip.x, draw::measure(TextStyle::LabelLarge, "Chip").x + 2.0f * dp(16));
    EXPECT_FLOAT_EQ(z.segmented.y, dp(40));
    EXPECT_FLOAT_EQ(z.textField.y, dp(56));
    EXPECT_FLOAT_EQ(z.dropdown.y, dp(56));
    EXPECT_FLOAT_EQ(z.spinBox.y, dp(56));
    EXPECT_FLOAT_EQ(z.listItem.y, dp(56));
    EXPECT_FLOAT_EQ(z.listItem2.y, dp(72));
    EXPECT_FLOAT_EQ(z.expander.y, dp(48));
    EXPECT_FLOAT_EQ(z.tabs.y, dp(48));
    EXPECT_FLOAT_EQ(z.stackedTabs.y, dp(64));
    EXPECT_FLOAT_EQ(z.navigationItem.y, dp(56));
    EXPECT_FLOAT_EQ(z.colorField.y, dp(56));

    // The pixel metrics the widgets draw with.
    EXPECT_FLOAT_EQ(md::controlRounding(dp(40)), dp(20));
    EXPECT_FLOAT_EQ(md::controlRounding(dp(56)), dp(28)); // full: a taller button stays a pill
    EXPECT_FLOAT_EQ(md::focusRingWidth(), std::max(1.0f, std::round(dp(3))));
    EXPECT_FLOAT_EQ(md::focusRingOffset(), std::round(dp(2)));
    EXPECT_FLOAT_EQ(md::strokeWidth(), dp(1));
    EXPECT_FLOAT_EQ(md::focusedIndicatorWidth(dp(1)), dp(2));
}

// A theme's token overrides restyle the Material controls, as they restyle Fluent's.
TEST_F(MaterialTokensTest, ThemeOverridesRestyleTheMaterialControls) {
    applyTheme(R"(theme { tokens = { controlHeight = 48, compactHeight = 28, paddingX = 12 } })");
    EXPECT_TRUE(luaui::errors().empty());
    EXPECT_FLOAT_EQ(skin().tokens().controlHeight, 48.0f);
    const Sizes z = sizes(skin());
    EXPECT_FLOAT_EQ(z.button.y, dp(48));
    // paddingX on both sides of the label (at least the touch target, controlHeight + 8dp).
    EXPECT_FLOAT_EQ(z.button.x, std::max(draw::measure(TextStyle::LabelLarge, "OK").x + 2.0f * dp(12), dp(56)));
    EXPECT_FLOAT_EQ(z.iconButton.x, dp(56));
    EXPECT_FLOAT_EQ(z.checkbox.y, dp(48));
    EXPECT_FLOAT_EQ(z.chip.y, dp(28));
    EXPECT_FLOAT_EQ(z.chip.x, draw::measure(TextStyle::LabelLarge, "Chip").x + 2.0f * dp(8)); // 16dp at paddingX 24
    EXPECT_FLOAT_EQ(z.segmented.y, dp(48));
    EXPECT_FLOAT_EQ(z.textField.y, dp(64));
    EXPECT_FLOAT_EQ(z.dropdown.y, dp(64));
    EXPECT_FLOAT_EQ(z.spinBox.y, dp(64));
    EXPECT_FLOAT_EQ(z.listItem.y, dp(64));
    EXPECT_FLOAT_EQ(z.listItem2.y, dp(80));
    EXPECT_FLOAT_EQ(z.expander.y, dp(56));
    EXPECT_FLOAT_EQ(z.tabs.y, dp(56));
    EXPECT_FLOAT_EQ(z.stackedTabs.y, dp(72));
    EXPECT_FLOAT_EQ(z.navigationItem.y, dp(64));
    EXPECT_FLOAT_EQ(z.colorField.y, dp(64));

    // density scales the heights (and paddings), not the radii.
    applyTheme(R"(theme { tokens = { density = 0.5 } })");
    EXPECT_FLOAT_EQ(sizes(skin()).button.y, dp(20));
    EXPECT_FLOAT_EQ(sizes(skin()).textField.y, dp(28));
}

// The radius, stroke, focus and indicator tokens, as the widgets read them inside the skin's scope.
TEST_F(MaterialTokensTest, ShapeAndStrokeTokensReachTheWidgets) {
    SkinTokens t = material::tokens();
    t.controlRadius = 4.0f;
    t.strokeWidth = 0.0f;
    t.focusStrokeWidth = 0.0f;
    t.focusOffset = 5.0f;
    t.inputUnderline = false;
    md::pushTokens(t);
    EXPECT_FLOAT_EQ(md::controlRounding(dp(40)), dp(4)); // no longer full
    EXPECT_FLOAT_EQ(md::strokeWidth(), 0.0f);
    EXPECT_FLOAT_EQ(md::focusRingWidth(), 0.0f);
    EXPECT_FLOAT_EQ(md::focusRingOffset(), std::round(dp(5)));
    EXPECT_FLOAT_EQ(md::focusedIndicatorWidth(dp(1)), dp(1)); // inputUnderline off: the rest width
    md::popTokens();
    EXPECT_EQ(md::tokens(), material::tokens());

    // A focus ring of width 0 draws nothing.
    md::pushTokens(t);
    frame([&] {
        ImDrawList* dl = ImGui::GetWindowDrawList();
        const int before = dl->VtxBuffer.Size;
        md::focusRing(dl, {10, 10}, {50, 50}, 4.0f);
        EXPECT_EQ(dl->VtxBuffer.Size, before);
    });
    md::popTokens();
}

// buttonFill "outline": Material's filled and tonal buttons are an accent outline, no fill.
TEST_F(MaterialTokensTest, OutlineButtonFillHasNoContainer) {
    const auto drawn = [&](ButtonFill fill) {
        SkinTokens t = material::tokens();
        t.buttonFill = fill;
        md::pushTokens(t);
        bool fillColor = false;
        frame([&] {
            ImDrawList* dl = ImGui::GetWindowDrawList();
            const int before = dl->VtxBuffer.Size;
            md::button("OK", ButtonVariant::Tonal);
            const ImU32 container = widgets::col(widgets::scheme().secondaryContainer);
            for (int i = before; i < dl->VtxBuffer.Size; ++i)
                fillColor = fillColor || dl->VtxBuffer[i].col == container;
        });
        md::popTokens();
        return fillColor;
    };
    EXPECT_TRUE(drawn(ButtonFill::Filled));
    EXPECT_FALSE(drawn(ButtonFill::Outline));
}

// A Skin subclass overriding tokens() restyles the Material controls it doesn't override.
TEST_F(MaterialTokensTest, ASubclassesTokensRestyleMaterial) {
    const RoomySkin roomy;
    const Sizes z = sizes(roomy);
    EXPECT_FLOAT_EQ(z.button.y, dp(56));
    EXPECT_FLOAT_EQ(z.textField.y, dp(72));
    EXPECT_FLOAT_EQ(sizes(skin()).button.y, dp(40)); // the active skin keeps its own
}

// An md:: call outside a skin (another skin reusing a Material helper) keeps Material's defaults, whatever the theme
// overrides: they are the skin's.
TEST_F(MaterialTokensTest, DirectWidgetCallsKeepTheDefaults) {
    applyTheme(R"(theme { tokens = { controlHeight = 50 } })");
    EXPECT_EQ(md::tokens(), material::tokens());
    ImVec2 direct, skinned;
    frame([&] {
        direct = md::buttonSize("OK");
        skinned = skin().buttonSize("OK", ButtonVariant::Filled, {0, 0}, {});
    });
    EXPECT_FLOAT_EQ(direct.y, dp(40));
    EXPECT_FLOAT_EQ(skinned.y, dp(50));
}

namespace {

/// The "design" preset's geometry before it followed the tokens (dp, before the DPI scale), as `style` overrides:
/// every ImGuiStyle field the preset set that a theme's `style` can.
std::vector<Theme::StyleOverride> materialGeometryBeforeTokens(const Theme& t) {
    const float sp = t.spacing;
    const Theme::Shape& sh = t.shape;
    const auto v = [](float x) { return ImVec2{x, x}; };
    return {
        {"WindowPadding", {sp * 2, sp * 2}}, {"FramePadding", {sp * 1.5f, sp}},
        {"ItemSpacing", {sp, sp}},           {"ItemInnerSpacing", {sp, sp * 0.5f}},
        {"CellPadding", {sp, sp * 0.5f}},    {"IndentSpacing", v(sp * 3)},
        {"ScrollbarSize", v(sp * 1.5f)},     {"GrabMinSize", v(sp * 1.5f)},
        {"WindowRounding", v(sh.large)},     {"ChildRounding", v(sh.medium)},
        {"PopupRounding", v(sh.extraSmall)}, {"FrameRounding", v(sh.extraSmall)},
        {"ScrollbarRounding", v(99.0f)},     {"GrabRounding", v(99.0f)},
        {"TabRounding", v(sh.small)},        {"WindowBorderSize", v(0)},
        {"ChildBorderSize", v(1)},           {"PopupBorderSize", v(0)},
        {"FrameBorderSize", v(0)},           {"TabBorderSize", v(0)},
        {"TabBarBorderSize", v(1)},          {"TabBarOverlineSize", v(0)},
        {"SeparatorTextBorderSize", v(1)},   {"WindowTitleAlign", {0.0f, 0.5f}},
        {"DisabledAlpha", v(0.38f)},
    };
}

/// The ImGuiStyle `t` gives once applied.
ImGuiStyle styleOf(Theme t) {
    setTheme(std::move(t));
    applyPendingTheme();
    return ImGui::GetStyle();
}

/// The fields of `a` and `b` that a theme's `style` can set or the preset sets, and the colors, compared one by one.
void expectSameStyle(const ImGuiStyle& a, const ImGuiStyle& b, std::string_view what) {
    for (const std::string_view name : styleFieldNames()) {
        const ImVec2 x = styleField(a, name), y = styleField(b, name);
        EXPECT_EQ(x.x, y.x) << what << ": " << name;
        EXPECT_EQ(x.y, y.y) << what << ": " << name;
    }
    EXPECT_EQ(a.ScrollbarPadding, b.ScrollbarPadding) << what;
    EXPECT_EQ(a.DockingSeparatorSize, b.DockingSeparatorSize) << what;
    EXPECT_EQ(a.WindowMenuButtonPosition, b.WindowMenuButtonPosition) << what;
    EXPECT_EQ(a.WindowBorderHoverPadding, b.WindowBorderHoverPadding) << what;
    EXPECT_EQ(a.FontScaleMain, b.FontScaleMain) << what;
    for (int i = 0; i < ImGuiCol_COUNT; ++i) {
        const ImVec4 x = a.Colors[i], y = b.Colors[i];
        EXPECT_TRUE(x.x == y.x && x.y == y.y && x.z == y.z && x.w == y.w)
            << what << ": " << ImGui::GetStyleColorName(i);
    }
}

} // namespace

// Without token overrides the "design" preset's ImGuiStyle is, field by field, what it was before it followed the
// tokens, whatever the spacing, shape, font scale and scheme.
TEST_F(MaterialTokensTest, ImGuiStyleWithoutOverridesIsUnchanged) {
    Theme spaced;
    spaced.spacing = 5.0f;
    spaced.shape = {.extraSmall = 2, .small = 6, .medium = 10, .large = 40, .extraLarge = 20};
    spaced.fontScale = 1.5f;
    spaced.dark = false;
    spaced.scheme = generateScheme(spaced.seed, false);
    Theme flat;
    flat.spacing = 0.0f;
    flat.shape = {.extraSmall = 0, .small = 0, .medium = 0, .large = 0, .extraLarge = 0};
    for (const auto& [what, t] :
         {std::pair{"defaults", Theme{}}, std::pair{"spaced", spaced}, std::pair{"flat", flat}}) {
        Theme before = t;
        before.style = materialGeometryBeforeTokens(t);
        expectSameStyle(styleOf(t), styleOf(before), what);
    }
}

// Token overrides restyle ImGui's own style under the "design" preset, relative to Material's values.
TEST_F(MaterialTokensTest, ImGuiStyleFollowsTheTokens) {
    const auto px = [](float v) { return std::trunc(dp(v)); }; // ScaleAllSizes truncates
    const auto line = [](float v) { return std::max(1.0f, std::round(dp(v))); };
    const ImGuiStyle& st = ImGui::GetStyle();

    // controlHeight moves the frame's height (8dp more: 4dp more padding above and below), paddingX scales the
    // horizontal paddings (12dp is half Material's 24dp), gap the inner spacing, strokeWidth Material's lines.
    applyTheme(R"(theme { tokens = { controlHeight = 48, paddingX = 12, gap = 4, strokeWidth = 2 } })");
    EXPECT_TRUE(luaui::errors().empty());
    EXPECT_FLOAT_EQ(st.FramePadding.x, px(6));
    EXPECT_FLOAT_EQ(st.FramePadding.y, px(12));
    EXPECT_FLOAT_EQ(st.CellPadding.x, px(4));
    EXPECT_FLOAT_EQ(st.CellPadding.y, px(4));
    EXPECT_FLOAT_EQ(st.ItemInnerSpacing.x, px(4));
    EXPECT_FLOAT_EQ(st.ItemInnerSpacing.y, px(4));
    EXPECT_FLOAT_EQ(st.ItemSpacing.x, px(8)); // between controls: the theme's spacing
    EXPECT_FLOAT_EQ(st.ChildBorderSize, line(2));
    EXPECT_FLOAT_EQ(st.TabBarBorderSize, line(2));
    EXPECT_FLOAT_EQ(st.SeparatorTextBorderSize, line(2));
    EXPECT_FLOAT_EQ(st.FrameBorderSize, 0.0f); // Material's frames have no outline
    EXPECT_FLOAT_EQ(st.WindowBorderSize, 0.0f);
    // controlRadius 20 is no longer half the height: the frames, grabs and tabs take it, as the buttons do.
    EXPECT_FLOAT_EQ(st.FrameRounding, px(20));
    EXPECT_FLOAT_EQ(st.GrabRounding, px(20));
    EXPECT_FLOAT_EQ(st.TabRounding, px(20));

    // A shorter control (32dp: 4dp less padding), a control radius below full corners, a smaller overlay radius.
    applyTheme(R"(theme { tokens = { controlHeight = 32, controlRadius = 6, overlayRadius = 10, strokeWidth = 0 } })");
    EXPECT_FLOAT_EQ(st.FramePadding.y, px(4));
    EXPECT_FLOAT_EQ(st.FrameRounding, px(6));
    EXPECT_FLOAT_EQ(st.GrabRounding, px(6));
    EXPECT_FLOAT_EQ(st.TabRounding, px(6));
    EXPECT_FLOAT_EQ(st.WindowRounding, px(10)); // shape.large 16, capped
    EXPECT_FLOAT_EQ(st.ChildRounding, px(10));  // shape.medium 12, capped
    EXPECT_FLOAT_EQ(st.PopupRounding, px(4));   // shape.extraSmall, under the cap
    EXPECT_FLOAT_EQ(st.ChildBorderSize, 0.0f);
    EXPECT_FLOAT_EQ(st.TabBarBorderSize, 0.0f);
    EXPECT_FLOAT_EQ(st.SeparatorTextBorderSize, 0.0f);

    // An overlay radius above shape.extraLarge doesn't round the containers further than `shape` does.
    applyTheme(R"(theme { tokens = { overlayRadius = 40 } })");
    EXPECT_FLOAT_EQ(st.WindowRounding, px(16));
    EXPECT_FLOAT_EQ(st.PopupRounding, px(4));

    // density multiplies the paddings and the inner spacing, not the radii and strokes. Full corners (20 of 20dp):
    // the frames, grabs and tabs keep the shape scale's.
    applyTheme(R"(theme { tokens = { density = 0.5 } })");
    EXPECT_FLOAT_EQ(st.FramePadding.x, px(6));
    EXPECT_FLOAT_EQ(st.FramePadding.y, px(4));
    EXPECT_FLOAT_EQ(st.CellPadding.x, px(4));
    EXPECT_FLOAT_EQ(st.CellPadding.y, px(2));
    EXPECT_FLOAT_EQ(st.ItemInnerSpacing.x, px(4));
    EXPECT_FLOAT_EQ(st.FrameRounding, px(4));
    EXPECT_FLOAT_EQ(st.GrabRounding, px(99));
    EXPECT_FLOAT_EQ(st.TabRounding, px(8));
    EXPECT_FLOAT_EQ(st.ChildBorderSize, line(1));
    // A frame's padding never goes negative.
    applyTheme(R"(theme { tokens = { controlHeight = 8 } })");
    EXPECT_FLOAT_EQ(st.FramePadding.y, 0.0f);

    // `style` overrides still win, and the stock presets ignore the tokens.
    applyTheme(R"(theme { tokens = { controlRadius = 6 }, style = { FrameRounding = 9 } })");
    EXPECT_FLOAT_EQ(st.FrameRounding, px(9));
    applyTheme(R"(theme { preset = "imgui-dark", tokens = { controlRadius = 6, paddingX = 48 } })");
    EXPECT_FLOAT_EQ(st.FrameRounding, px(ImGuiStyle{}.FrameRounding));
    EXPECT_FLOAT_EQ(st.FramePadding.x, px(ImGuiStyle{}.FramePadding.x));
}

// A filled field's floating label and its text: Material's places from 56dp up (the same expressions as before, so the
// default field is the same to the bit), closer together in a shorter field without overlapping, and no floating label
// in one too short for both (the text centered instead).
TEST_F(MaterialTokensTest, FilledFieldsPlaceTheLabelAndTextByTheirHeight) {
    const float small = fontPixels(TextStyle::BodySmall), big = linePixels(TextStyle::BodyLarge);
    md::field::FilledLayout l;
    frame([&] { l = md::field::filledLayout(dp(56)); });
    EXPECT_EQ(l.labelTop, dp(8));
    EXPECT_EQ(l.lineCenter, dp(56) - dp(20));
    EXPECT_TRUE(l.floats);
    frame([&] { l = md::field::filledLayout(dp(72)); });
    EXPECT_EQ(l.labelTop, dp(8));
    EXPECT_EQ(l.lineCenter, dp(72) - dp(20));

    // Shorter: the label's glyphs end above the text's, the text inside the field, down to where it stops floating.
    bool stopped = false;
    for (float h = 55.0f; h >= 20.0f; h -= 0.5f) {
        frame([&] { l = md::field::filledLayout(dp(h)); });
        if (!l.floats) {
            stopped = true;
            EXPECT_FLOAT_EQ(l.lineCenter, dp(h) * 0.5f) << h;
            EXPECT_LT(dp(h), small + big + dp(7)) << h; // only once less than 2dp would be left between them
            continue;
        }
        EXPECT_FALSE(stopped) << "floats again at " << h;
        EXPECT_GE(l.labelTop, 0.0f) << h;
        EXPECT_LE(l.labelTop + small + dp(2) - 0.01f, l.lineCenter - big * 0.5f) << h;
        EXPECT_LE(l.lineCenter + big * 0.5f, dp(h)) << h;
        EXPECT_LT(l.lineCenter - big * 0.5f - (l.labelTop + small), dp(8) + 0.01f) << h; // no more than at 56dp
    }
    EXPECT_TRUE(stopped);

    // The case that overlapped: controlHeight 32 at density 0.85, a 40.8dp field. Its label floats, and the text
    // sits on the field (it doesn't make the field taller).
    applyTheme(R"(theme { tokens = { controlHeight = 32, density = 0.85 } })");
    const Sizes z = sizes(skin());
    EXPECT_FLOAT_EQ(z.textField.y, dp(40.8f));
    EXPECT_FLOAT_EQ(z.spinBox.y, dp(40.8f));
    frame([&] { l = md::field::filledLayout(dp(40.8f)); });
    EXPECT_TRUE(l.floats);
    // A field too short for both: no floating label (density 0.6, 28.8dp).
    applyTheme(R"(theme { tokens = { controlHeight = 32, density = 0.6 } })");
    EXPECT_FLOAT_EQ(sizes(skin()).textField.y, dp(28.8f));
    frame([&] { l = md::field::filledLayout(dp(28.8f)); });
    EXPECT_FALSE(l.floats);
    EXPECT_TRUE(luaui::errors().empty());
}
