// The Material skin is token-driven: its tokens() are Material 3's metrics with the theme's `tokens` overrides (the
// overlay radius following `shape.extraLarge`), every md:: widget it forwards to draws with them, the defaults are
// Material 3's own sizes, a Skin subclass overriding tokens() restyles the Material controls, and an md:: call outside
// a skin keeps Material's defaults whatever the theme overrides.
#include <gtest/gtest.h>

import std;

import imgui;
import imlui.color;
import imlui.controls;
import imlui.lua.errors;
import imlui.skin;
import imlui.theme.dpi;
import imlui.theme.skin_tokens;
import imlui.theme.theme;
import imlui.theme.typography;
import imlui.widgets;
import imlui.test.headless_frame;

using namespace imlui;

namespace {

/// A Material skin with its own tokens: what a subclass overriding tokens() gets.
class RoomySkin final : public Skin {
public:
    [[nodiscard]] const SkinTokens& tokens() const override { return m_tokens; }

private:
    SkinTokens m_tokens = [] {
        SkinTokens t = materialTokens();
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
            z.chip = sk.chipSize("Chip", false, ChipVariant::Filter, {});
            z.segmented = sk.segmentedSize(items, 0.0f);
            TextFieldOptions field;
            field.label = "Label";
            ListItemOptions item, item2;
            item.headline = item2.headline = "Item";
            item2.supporting = "More";
            z.textField = sk.textFieldSize(field);
            z.dropdown = sk.dropdownSize(DropdownOptions{});
            z.spinBox = sk.spinBoxSize("Count", 0.0f, false);
            z.listItem = sk.listItemSize(item);
            z.listItem2 = sk.listItemSize(item2);
            z.expander = sk.expanderSize({}, -1.0f);
            z.tabs = sk.tabsSize(tabs, false, -1.0f);
            z.stackedTabs = sk.tabsSize(iconTabs, false, -1.0f);
            z.navigationItem = sk.navigationItemSize(-1.0f);
            z.colorField = sk.colorFieldSize(Color{0, 0, 0, 1}, "Color", 0.0f);
        });
        return z;
    }

    test::HeadlessFrame m_h{test::HeadlessFrame::Options{.builtins = true}};
};

} // namespace

// Without overrides the Material skin's tokens are Material 3's metrics; its overlay radius is the shape scale's
// extraLarge (a dialog's corners), which a theme's `shape` sets as before.
TEST_F(MaterialTokensTest, DefaultsAreMaterial3sMetrics) {
    EXPECT_EQ(skin().tokens(), materialTokens());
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

    applyTheme(R"(theme { shape = { extraLarge = 20 } })");
    EXPECT_FLOAT_EQ(skin().tokens().overlayRadius, 20.0f);
    applyTheme(R"(theme { shape = { extraLarge = 20 }, tokens = { overlayRadius = 6 } })");
    EXPECT_FLOAT_EQ(skin().tokens().overlayRadius, 6.0f);
    EXPECT_TRUE(luaui::errors().empty());
}

// The defaults give the sizes Material always had.
TEST_F(MaterialTokensTest, DefaultSizesAreMaterials) {
    const Sizes z = sizes(skin());
    EXPECT_FLOAT_EQ(z.button.y, dp(40));
    EXPECT_FLOAT_EQ(z.button.x, std::max(md::measure(TextStyle::LabelLarge, "OK").x + 2.0f * dp(24), dp(48)));
    EXPECT_FLOAT_EQ(z.iconButton.x, dp(48));
    EXPECT_FLOAT_EQ(z.checkbox.y, dp(40));
    EXPECT_FLOAT_EQ(z.chip.y, dp(32));
    EXPECT_FLOAT_EQ(z.chip.x, md::measure(TextStyle::LabelLarge, "Chip").x + 2.0f * dp(16));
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
    EXPECT_FLOAT_EQ(z.button.x, std::max(md::measure(TextStyle::LabelLarge, "OK").x + 2.0f * dp(12), dp(56)));
    EXPECT_FLOAT_EQ(z.iconButton.x, dp(56));
    EXPECT_FLOAT_EQ(z.checkbox.y, dp(48));
    EXPECT_FLOAT_EQ(z.chip.y, dp(28));
    EXPECT_FLOAT_EQ(z.chip.x, md::measure(TextStyle::LabelLarge, "Chip").x + 2.0f * dp(8)); // 16dp at paddingX 24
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
    SkinTokens t = materialTokens();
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
    EXPECT_EQ(md::tokens(), materialTokens());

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
        SkinTokens t = materialTokens();
        t.buttonFill = fill;
        md::pushTokens(t);
        bool fillColor = false;
        frame([&] {
            ImDrawList* dl = ImGui::GetWindowDrawList();
            const int before = dl->VtxBuffer.Size;
            md::button("OK", ButtonVariant::Tonal);
            const ImU32 container = md::col(md::scheme().secondaryContainer);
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
    EXPECT_EQ(md::tokens(), materialTokens());
    ImVec2 direct, skinned;
    frame([&] {
        direct = md::buttonSize("OK");
        skinned = skin().buttonSize("OK", ButtonVariant::Filled, {0, 0}, {});
    });
    EXPECT_FLOAT_EQ(direct.y, dp(40));
    EXPECT_FLOAT_EQ(skinned.y, dp(50));
}
