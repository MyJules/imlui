// The Fluent controls at Fluent 2's three sizes (the small, medium and large token presets of docs/theming.md), in
// light and dark: the controls a form puts in one row (a button, a text box, a spin box, a combo box, a color field, a
// segmented button, a tag, an icon button, a toggle button) are one height at each size, and so are their labeled
// fields; the icons follow the preset's iconSize. Also the segmented button's selection, which must show in both
// modes.
#include <gtest/gtest.h>

import std;

import imgui;
import imlui.color;
import imlui.skin.fluent.colors;
import imlui.skin;
import imlui.skin.fluent;
import imlui.skin.fluent.common;
import imlui.skin.fluent.segmented;
import imlui.theme.dpi;
import imlui.theme.theme;
import imlui.theme.typography;
import imlui.types.element;
import imlui.types.frame;
import imlui.types.type_builder;
import imlui.test.headless_frame;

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

struct Preset {
    const char* name;
    const char* tokens;
    float controlHeight; ///< dp
    float iconSize;      ///< dp
};
constexpr std::array presets{
    Preset{"small", "{ controlHeight = 24, paddingX = 8, iconSize = 16 }", 24.0f, 16.0f},
    Preset{"medium", "{}", 32.0f, 20.0f},
    Preset{"large", "{ controlHeight = 40, paddingX = 16, iconSize = 24 }", 40.0f, 24.0f},
};

/// The controls of one form row, without and with a label.
constexpr std::array rowControls{
    R"(Button { "Button" })",
    R"(Button { "Secondary", variant = "outlined", icon = "add" })",
    R"(Button { "", icon = "edit", variant = "outlined" })",
    R"(TextField { text = "Text", width = 150 })",
    R"(TextField { text = "Text", leadingIcon = "search", width = 150 })",
    R"(SpinBox { value = 3, width = 110 })",
    R"(ComboBox { model = { "Alpha", "Beta" }, currentIndex = 1, width = 140 })",
    R"(ColorPicker { color = "#0F6CBD" })",
    R"(DatePicker { date = "2026-12-18", width = 150 })",
    R"(TimePicker { time = "09:30", width = 120, editable = false })",
    R"(SegmentedButton { model = { "A", "B" }, currentIndex = 1 })",
    R"(Chip { "Chip" })",
    R"(Chip { "Filter", checked = true })",
    R"(IconButton { "delete", variant = "outlined" })",
    R"(IconButton { "star", checked = true })",
};
constexpr std::array labeledControls{
    R"(TextField { label = "Name", text = "Text", width = 150 })",
    R"(SpinBox { label = "Count", value = 3, width = 110 })",
    R"(ComboBox { label = "Pick", model = { "Alpha", "Beta" }, currentIndex = 1, width = 140 })",
    R"(ColorPicker { label = "Color", color = "#0F6CBD" })",
    R"(DatePicker { label = "Date", date = "2026-12-18", width = 150 })",
};

/// WCAG's relative luminance and contrast ratio.
float luminance(Color c) {
    const auto lin = [](float v) { return v <= 0.04045f ? v / 12.92f : std::pow((v + 0.055f) / 1.055f, 2.4f); };
    return 0.2126f * lin(c.r) + 0.7152f * lin(c.g) + 0.0722f * lin(c.b);
}
float contrast(Color a, Color b) {
    const float la = luminance(a), lb = luminance(b);
    return (std::max(la, lb) + 0.05f) / (std::min(la, lb) + 0.05f);
}

class FluentPresetsTest : public ::testing::Test {
protected:
    FluentPresetsTest() { m_h.registerType<Spot>("Spot"); }
    ~FluentPresetsTest() override {
        setTheme(Theme{});
        applyPendingTheme();
    }

    void run(std::string_view code) { ASSERT_EQ(m_h.run(code), ""); }
    void applyTheme(const Preset& p, bool dark) {
        run(std::format(R"(theme {{ design = "fluent", dark = {}, tokens = {} }})", dark ? "true" : "false", p.tokens));
        ASSERT_TRUE(applyPendingTheme());
    }
    /// `element`'s laid-out height between two Spots in a Column. In a Row, a Spot after it is centered on the same
    /// height (the row aligns its children by their intrinsic sizes, which must be what they draw).
    float laidOutHeight(std::string_view element) {
        run(std::format(R"(
            a, b, c = Spot {{}}, Spot {{}}, Spot {{}}
            root = Column {{ spacing = 0, a, {0}, b, Row {{ spacing = 0, {0}, c }} }})",
                        element));
        m_h.renderFrames("root", 3);
        const float top = m_h.instance<Spot>("a")->pos().y;
        const float h = m_h.instance<Spot>("b")->pos().y - top - 1.0f;
        const float rowTop = m_h.instance<Spot>("b")->pos().y + 1.0f;
        EXPECT_NEAR(m_h.instance<Spot>("c")->pos().y - rowTop, (h - 1.0f) * 0.5f, 1.0f) << element << " in a Row";
        return h;
    }

    test::HeadlessFrame m_h{test::HeadlessFrame::Options{.builtins = true}};
};

} // namespace

// At each size and in both modes, every control of a form row is the preset's controlHeight high, and every labeled
// field the label's header plus that.
TEST_F(FluentPresetsTest, ARowOfControlsIsOneHeightAtEachPreset) {
    for (const Preset& p : presets) {
        for (const bool dark : {false, true}) {
            applyTheme(p, dark);
            const std::string at = std::format("{} {}", p.name, dark ? "dark" : "light");
            for (const char* control : rowControls)
                EXPECT_FLOAT_EQ(laidOutHeight(control), dp(p.controlHeight)) << control << " at " << at;
            const float field = laidOutHeight(labeledControls[0]);
            EXPECT_GT(field, dp(p.controlHeight)) << at;
            for (const char* control : labeledControls)
                EXPECT_FLOAT_EQ(laidOutHeight(control), field) << control << " at " << at;
        }
    }
}

// The icons inside controls follow the preset (v9's 16, 20 and 24dp), and the control heights the tokens.
TEST_F(FluentPresetsTest, TheTokensFollowThePreset) {
    for (const Preset& p : presets) {
        applyTheme(p, false);
        const fluent::Look look{skin().tokens(), fluent::themeColors()};
        EXPECT_FLOAT_EQ(fluent::iconSize(look), p.iconSize) << p.name;
        EXPECT_FLOAT_EQ(fluent::controlHeight(look), dp(p.controlHeight)) << p.name;
        // Under "fluent" itself, the skin draws with the design's tokens (designTokens()), which are fluent::tokens()
        // with the theme's: what it drew before it took a Fluent-based design's tokens.
        EXPECT_EQ(skin().tokens(), designTokens(theme())) << p.name;
        EXPECT_EQ(skin().tokens(), fluent::tokensFor(theme())) << p.name;
        EXPECT_EQ(fluent::themeTokens(), fluent::tokensFor(theme())) << p.name;
    }
}

// The selected segment shows in both modes: its label Semibold in neutralForeground1 where the others are Regular in
// neutralForeground2, and a compoundBrandStroke indicator with at least 3:1 contrast (WCAG's non-text contrast)
// against the segment's fill.
TEST_F(FluentPresetsTest, TheSelectedSegmentStandsOut) {
    for (const bool dark : {false, true}) {
        applyTheme(presets[1], dark);
        const fluent::Look look{skin().tokens(), fluent::themeColors()};
        const fluent::SegmentColors on = fluent::segmentColors(look, fluent::State::Rest, true);
        const fluent::SegmentColors off = fluent::segmentColors(look, fluent::State::Rest, false);
        EXPECT_NE(on.style, off.style) << dark;
        EXPECT_EQ(on.box.text, look.colors.neutralForeground1) << dark;
        EXPECT_EQ(off.box.text, look.colors.neutralForeground2) << dark;
        EXPECT_EQ(off.indicator.a, 0.0f) << dark;
        EXPECT_EQ(on.indicator, look.colors.compoundBrandStroke) << dark;
        EXPECT_GE(contrast(on.indicator, on.box.fill), 3.0f) << dark;
        EXPECT_GE(contrast(on.indicator, off.box.fill), 3.0f) << dark;
        // Hovered and pressed, the selected segment keeps its indicator.
        for (const fluent::State s : {fluent::State::Hover, fluent::State::Pressed})
            EXPECT_GE(contrast(fluent::segmentColors(look, s, true).indicator, on.box.fill), 3.0f) << dark;
    }
}

// The type scales' line heights: multi-line text (line breaks or wrapping) spaces its lines by them (Fluent 2's body1
// 20dp for 14dp text, caption1 16dp for 12dp; Material 3's bodyLarge 24dp for 16dp), and one line stays its font's
// height.
TEST_F(FluentPresetsTest, MultiLineTextTakesTheDesignsLineHeights) {
    applyTheme(presets[1], false);
    EXPECT_FLOAT_EQ(lineAdvance(TextStyle::BodyMedium), dp(20));
    EXPECT_FLOAT_EQ(lineAdvance(TextStyle::BodySmall), dp(16));
    EXPECT_FLOAT_EQ(lineAdvance(TextStyle::TitleLarge), dp(28));
    EXPECT_FLOAT_EQ(lineAdvance(TextStyle::DisplayLarge), dp(92));
    const float one = laidOutHeight(R"(Text { "One line" })");
    EXPECT_FLOAT_EQ(one, linePixels(TextStyle::BodyLarge));
    EXPECT_FLOAT_EQ(laidOutHeight(R"(Text { "One\nTwo\nThree", style = "bodyMedium" })"),
                    linePixels(TextStyle::BodyMedium) + 2.0f * dp(20));
    EXPECT_FLOAT_EQ(laidOutHeight(R"(Text { "One\nTwo", style = "bodySmall" })"),
                    linePixels(TextStyle::BodySmall) + dp(16));
    // Wrapped: the same advance per line, the lines ImGui would wrap at.
    const float wrapped = laidOutHeight(
        R"(Column { width = 120, Text { "A paragraph long enough to wrap over several lines here", wrap = true, style = "bodyMedium" } })");
    const float lines = (wrapped - linePixels(TextStyle::BodyMedium)) / dp(20) + 1.0f;
    EXPECT_GE(lines, 3.0f);
    EXPECT_FLOAT_EQ(lines, std::round(lines));

    // Material 3's.
    run(R"(theme { design = "material" })");
    ASSERT_TRUE(applyPendingTheme());
    EXPECT_FLOAT_EQ(lineAdvance(TextStyle::BodyMedium), dp(20));
    EXPECT_FLOAT_EQ(lineAdvance(TextStyle::BodyLarge), dp(24));
    EXPECT_FLOAT_EQ(lineAdvance(TextStyle::DisplayLarge), dp(64));
    EXPECT_FLOAT_EQ(laidOutHeight(R"(Text { "One line" })"), linePixels(TextStyle::BodyLarge));
    EXPECT_FLOAT_EQ(laidOutHeight(R"(Text { "One\nTwo\nThree", style = "bodyMedium" })"),
                    linePixels(TextStyle::BodyMedium) + 2.0f * dp(20));
}
