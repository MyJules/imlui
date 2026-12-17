// The Fluent toggles and selection controls (group A): Checkbox, RadioButton, Switch, Chip, SegmentedButton and
// IconButton under design "fluent" take Fluent's sizes from the tokens (and the family's constants), resolve a fixed
// width, map the Material variants as documented, and click like the Material ones (disabled ones don't react).
#include <gtest/gtest.h>

import std;

import imgui;
import imlui.controls;
import imlui.lua.errors;
import imlui.skin.fluent.colors;
import imlui.skin;
import imlui.skin.fluent;
import imlui.skin.fluent.chip;
import imlui.skin.fluent.common;
import imlui.skin.fluent.icon_button;
import imlui.skin.fluent.segmented;
import imlui.skin.fluent.toggles;
import imlui.theme.dpi;
import imlui.theme.theme;
import imlui.types.element;
import imlui.types.frame;
import imlui.types.type_builder;
import imlui.skin.material.button;
import imlui.widgets.common;
import imlui.skin.material.selection;
import imlui.test.headless_frame;
import imlui.skin.material;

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

class FluentTogglesTest : public ::testing::Test {
protected:
    FluentTogglesTest() { m_h.registerType<Spot>("Spot"); }
    ~FluentTogglesTest() override {
        setTheme(Theme{});
        applyPendingTheme();
    }

    void SetUp() override { applyTheme(R"(theme { design = "fluent" })"); }
    void run(std::string_view code) { ASSERT_EQ(m_h.run(code), ""); }
    void applyTheme(std::string_view code) {
        run(code);
        ASSERT_TRUE(applyPendingTheme());
    }
    float across(std::string_view a, std::string_view b) {
        return m_h.instance<Spot>(b)->pos().x - m_h.instance<Spot>(a)->pos().x - 1.0f;
    }
    float down(std::string_view a, std::string_view b) {
        return m_h.instance<Spot>(b)->pos().y - m_h.instance<Spot>(a)->pos().y - 1.0f;
    }
    /// An element's width and height as laid out: between Spots in a Row and in a Column.
    ImVec2 laidOut(std::string_view element) {
        run(std::format(R"(
            a, b, c, d = Spot {{}}, Spot {{}}, Spot {{}}, Spot {{}}
            root = Column {{ spacing = 0, Row {{ spacing = 0, a, {0}, b }}, c, {0}, d }})",
                        element));
        m_h.renderFrames("root", 2);
        return {across("a", "b"), down("c", "d")};
    }
    /// Renders `elements` in a Column after Spot `a`, each preceded by a Spot (`s1`, `s2`, ...).
    void column(std::string_view elements) {
        run(std::format("root = Column {{ spacing = 0, {} }}", elements));
        m_h.renderFrames("root", 2);
    }
    /// Clicks `dx` pixels right of Spot `spot`, `dy` below it (from the Spot's own pixel).
    void clickAfter(std::string_view spot, float dx, float dy) {
        const ImVec2 at = m_h.instance<Spot>(spot)->pos();
        m_h.click("root", at.x + dx, at.y + 1.0f + dy, 2);
    }
    void check(std::string_view lua) { EXPECT_EQ(m_h.run(lua), "") << lua; }
    [[nodiscard]] static fluent::Look look() {
        const auto* f = dynamic_cast<const FluentSkin*>(&skin());
        EXPECT_NE(f, nullptr);
        return f->look();
    }

    test::HeadlessFrame m_h{test::HeadlessFrame::Options{.builtins = true}};
};

float textW(std::string_view s) { return draw::measure(fluent::bodyStyle, s).x; }

} // namespace

TEST_F(FluentTogglesTest, MarkSizesFollowTheTokens) {
    // v9's medium marks: a 16dp box and circle, a 40 x 20dp track with a 14dp thumb, a 10dp radio dot.
    EXPECT_FLOAT_EQ(fluent::markDp(look()), 16.0f);
    EXPECT_FLOAT_EQ(fluent::switchTrackDp(look()).x, 40.0f);
    EXPECT_FLOAT_EQ(fluent::switchTrackDp(look()).y, 20.0f);
    EXPECT_FLOAT_EQ(fluent::switchThumbDp(look()), 14.0f);
    EXPECT_FLOAT_EQ(fluent::radioDotDp(look()), 10.0f);
    EXPECT_FLOAT_EQ(fluent::markLabelSpacing(look()), dp(12));

    // v9's layout: 8dp, the mark, 12dp, the label, 8dp; without a label 8dp on both sides (a 32dp square).
    const ImVec2 cb = laidOut(R"(Checkbox { text = "Go" })");
    EXPECT_FLOAT_EQ(cb.y, dp(32));
    EXPECT_FLOAT_EQ(cb.x, dp(8 + 16 + 12 + 8) + textW("Go"));
    const ImVec2 bare = laidOut(R"(Checkbox {})");
    EXPECT_FLOAT_EQ(bare.x, dp(32));
    EXPECT_FLOAT_EQ(bare.y, dp(32));
    const ImVec2 rb = laidOut(R"(RadioButton { text = "Go" })");
    EXPECT_FLOAT_EQ(rb.x, cb.x);
    EXPECT_FLOAT_EQ(rb.y, dp(32));
    const ImVec2 sw = laidOut(R"(Switch { text = "Go" })");
    EXPECT_FLOAT_EQ(sw.x, dp(8 + 40 + 12 + 8) + textW("Go"));
    EXPECT_FLOAT_EQ(sw.y, dp(32));

    applyTheme(R"(theme { design = "fluent", tokens = { controlHeight = 40 } })");
    EXPECT_FLOAT_EQ(laidOut(R"(Checkbox { text = "Go" })").y, dp(40));
    EXPECT_FLOAT_EQ(laidOut(R"(Switch { text = "Go" })").y, dp(40));

    // Density scales the height and the spacings, not the mark.
    applyTheme(R"(theme { design = "fluent", tokens = { controlHeight = 30, density = 2 } })");
    const ImVec2 dense = laidOut(R"(RadioButton { text = "Go" })");
    EXPECT_FLOAT_EQ(dense.y, dp(60));
    EXPECT_FLOAT_EQ(dense.x, dp(16 + 16 + 24 + 16) + textW("Go"));
    // The large preset (iconSize 24): v9's large 20dp checkbox; the switch's track 48 x 24dp.
    applyTheme(R"(theme { design = "fluent", tokens = { controlHeight = 40, paddingX = 16, iconSize = 24 } })");
    EXPECT_FLOAT_EQ(fluent::markDp(look()), 20.0f);
    EXPECT_FLOAT_EQ(laidOut(R"(Switch {})").x, dp(8 + 48 + 8));
    // The height is at least the mark.
    applyTheme(R"(theme { design = "fluent", tokens = { controlHeight = 10 } })");
    EXPECT_FLOAT_EQ(laidOut(R"(Checkbox {})").y, dp(16));
    EXPECT_TRUE(luaui::errors().empty());
}

// v9's colors: a checked checkbox's check and a checked switch's thumb are neutralForegroundInverted, a checked
// toggle button's rest fill is its family's Selected fill.
TEST_F(FluentTogglesTest, CheckedColorsAreV9s) {
    using fluent::Fill, fluent::State;
    const fluent::Look l = look();
    const fluent::Colors& c = l.colors;
    EXPECT_EQ(fluent::accentToggleGlyph(l, State::Rest), c.neutralForegroundInverted);
    EXPECT_EQ(fluent::accentToggleGlyph(l, State::Disabled), c.neutralForegroundDisabled);
    EXPECT_EQ(fluent::accentToggleFill(l, State::Hover), c.compoundBrandBackgroundHover);
    EXPECT_EQ(fluent::toggleColors(l, Fill::Standard, State::Rest).fill, c.neutralBackground1Selected);
    EXPECT_EQ(fluent::toggleColors(l, Fill::Standard, State::Rest).stroke, c.neutralStroke1);
    EXPECT_EQ(fluent::toggleColors(l, Fill::Standard, State::Hover).fill, c.neutralBackground1Hover);
    EXPECT_EQ(fluent::toggleColors(l, Fill::Accent, State::Rest).fill, c.brandBackgroundSelected);
    EXPECT_EQ(fluent::toggleColors(l, Fill::Accent, State::Pressed).fill, c.brandBackgroundPressed);
    EXPECT_EQ(fluent::toggleColors(l, Fill::Subtle, State::Rest).fill, c.subtleBackgroundSelected);
    EXPECT_EQ(fluent::toggleColors(l, Fill::Subtle, State::Rest).text, c.neutralForeground2Hover);
    EXPECT_EQ(fluent::toggleColors(l, Fill::Standard, State::Disabled).fill, c.neutralBackgroundDisabled);
}

TEST_F(FluentTogglesTest, MarksToggleOnClicksAndNotWhenDisabled) {
    run(R"(
        s = state { cb = false, off = false, sw = false, swOff = true, r1 = false }
        s1, s2, s3, s4, s5 = Spot {}, Spot {}, Spot {}, Spot {}, Spot {})");
    column(R"(
        s1, Checkbox { text = "A", checked = bind(s, "cb") },
        s2, Checkbox { text = "B", checked = bind(s, "off"), enabled = false },
        s3, Switch { text = "C", checked = bind(s, "sw") },
        s4, Switch { text = "D", checked = bind(s, "swOff"), enabled = false },
        s5, RadioButton { text = "E", checked = bind(s, "r1") })");
    const float h = dp(32);
    for (const char* spot : {"s1", "s2", "s3", "s4", "s5"})
        clickAfter(spot, dp(10), h * 0.5f);
    check(R"(assert(s.cb == true and s.off == false, tostring(s.cb) .. " " .. tostring(s.off)))");
    check(R"(assert(s.sw == true and s.swOff == true, tostring(s.sw) .. " " .. tostring(s.swOff)))");
    check(R"(assert(s.r1 == true, tostring(s.r1)))");
    // Clicking the label toggles too: the whole item is the hit area.
    clickAfter("s1", dp(8 + 16 + 12) + 2.0f, h * 0.5f);
    check(R"(assert(s.cb == false, tostring(s.cb)))");
    EXPECT_TRUE(luaui::errors().empty());
}

// v9's InteractionTag: filter and input filled tags, suggestion and assist outline tags, a selected tag brand (never
// an assist chip).
TEST_F(FluentTogglesTest, ChipsAreTags) {
    using fluent::TagAppearance, fluent::State;
    EXPECT_EQ(fluent::chipAppearance(ChipVariant::Filter), TagAppearance::Filled);
    EXPECT_EQ(fluent::chipAppearance(ChipVariant::Input), TagAppearance::Filled);
    EXPECT_EQ(fluent::chipAppearance(ChipVariant::Suggestion), TagAppearance::Outline);
    EXPECT_EQ(fluent::chipAppearance(ChipVariant::Assist), TagAppearance::Outline);
    EXPECT_TRUE(fluent::chipShowsSelected(ChipVariant::Filter, true));
    EXPECT_FALSE(fluent::chipShowsSelected(ChipVariant::Filter, false));
    EXPECT_FALSE(fluent::chipShowsSelected(ChipVariant::Assist, true));
    const fluent::Look l = look();
    const fluent::Colors& c = l.colors;
    EXPECT_EQ(fluent::tagColors(l, TagAppearance::Filled, false, State::Rest).fill, c.neutralBackground3);
    EXPECT_EQ(fluent::tagColors(l, TagAppearance::Filled, false, State::Hover).fill, c.neutralBackground3Hover);
    EXPECT_EQ(fluent::tagColors(l, TagAppearance::Filled, false, State::Rest).text, c.neutralForeground2);
    EXPECT_EQ(fluent::tagColors(l, TagAppearance::Outline, false, State::Rest).fill.a, 0.0f);
    EXPECT_EQ(fluent::tagColors(l, TagAppearance::Outline, false, State::Rest).stroke, c.neutralStroke1);
    EXPECT_EQ(fluent::tagColors(l, TagAppearance::Filled, true, State::Rest).fill, c.brandBackground);
    EXPECT_EQ(fluent::tagColors(l, TagAppearance::Filled, true, State::Rest).stroke, c.brandStroke1);
    EXPECT_EQ(fluent::tagColors(l, TagAppearance::Outline, true, State::Pressed).fill, c.brandBackgroundPressed);
    EXPECT_EQ(fluent::tagColors(l, TagAppearance::Filled, false, State::Disabled).fill, c.neutralBackgroundDisabled);
    EXPECT_EQ(fluent::tagColors(l, TagAppearance::Outline, false, State::Disabled).stroke, c.neutralStrokeDisabled);

    // v9's medium tag: 7dp, (the 20dp icon, 4dp), 2dp, the label, 2dp, 7dp; the selection doesn't change the size.
    EXPECT_FLOAT_EQ(fluent::tagPadding(l), dp(7));
    const ImVec2 tag = laidOut(R"(Chip { "Tag" })");
    EXPECT_FLOAT_EQ(tag.y, dp(32));
    EXPECT_FLOAT_EQ(tag.x, textW("Tag") + dp(7 + 2 + 2 + 7));
    EXPECT_FLOAT_EQ(laidOut(R"(Chip { "Tag", checked = true })").x, tag.x);
    EXPECT_FLOAT_EQ(laidOut(R"(Chip { "Tag", icon = "add" })").x, tag.x + dp(20) + dp(4));
    applyTheme(R"(theme { design = "fluent", tokens = { controlHeight = 36, paddingX = 4 } })");
    const ImVec2 small = laidOut(R"(Chip { "Tag", variant = "assist" })");
    EXPECT_FLOAT_EQ(small.y, dp(36));
    EXPECT_FLOAT_EQ(small.x, textW("Tag") + dp(3 + 2 + 2 + 3));

    // A filter chip toggles; disabled it doesn't.
    applyTheme(R"(theme { design = "fluent" })");
    run(R"(s = state { on = false, off = false }; s1, s2 = Spot {}, Spot {})");
    column(
        R"(s1, Chip { "One", checked = bind(s, "on") }, s2, Chip { "Two", checked = bind(s, "off"), enabled = false })");
    clickAfter("s1", 4.0f, dp(16));
    clickAfter("s2", 4.0f, dp(16));
    check(R"(assert(s.on == true and s.off == false, tostring(s.on) .. " " .. tostring(s.off)))");
    EXPECT_TRUE(luaui::errors().empty());
}

// v9's mixed Checkbox: the same size as the others, a click from mixed checks it.
TEST_F(FluentTogglesTest, MixedCheckboxIsCheckedByAClick) {
    EXPECT_FLOAT_EQ(laidOut(R"(Checkbox { text = "Go", checked = "mixed" })").x,
                    laidOut(R"(Checkbox { text = "Go" })").x);
    run(R"(s = state { cb = "mixed", off = "mixed" }; s1, s2 = Spot {}, Spot {})");
    column(R"(s1, Checkbox { text = "A", checked = bind(s, "cb") },
              s2, Checkbox { text = "B", checked = bind(s, "off"), enabled = false })");
    clickAfter("s1", dp(10), dp(16));
    clickAfter("s2", dp(10), dp(16));
    check(R"(assert(s.cb == true and s.off == "mixed", tostring(s.cb) .. " " .. tostring(s.off)))");
    EXPECT_TRUE(luaui::errors().empty());
}

// v9's InteractionTag with an InteractionTagSecondary: the primary's right padding 8dp, then the 32dp dismiss button
// (1dp border, 5dp, the 20dp icon, 5dp, 1dp). A click there dismisses; a click on the rest is the tag's.
TEST_F(FluentTogglesTest, DismissibleTagHasADismissButton) {
    const fluent::Look l = look();
    EXPECT_FLOAT_EQ(fluent::tagDismissWidth(l), dp(32));
    const float tag = laidOut(R"(Chip { "Tag" })").x;
    const ImVec2 dismissible = laidOut(R"(Chip { "Tag", dismissible = true })");
    EXPECT_FLOAT_EQ(dismissible.x, tag + dp(1) + dp(32));
    EXPECT_FLOAT_EQ(dismissible.y, dp(32));
    EXPECT_FLOAT_EQ(laidOut(R"(Chip { "Tag", dismissible = true, icon = "add" })").x, dismissible.x + dp(24));

    run(R"(s = state { on = false, dismissed = 0, clicks = 0 }; s1, s2 = Spot {}, Spot {})");
    column(R"(s1, Chip { "One", dismissible = true, checked = bind(s, "on"),
                         onClicked = function() s.clicks = s.clicks + 1 end,
                         onDismissed = function() s.dismissed = s.dismissed + 1 end },
              s2, Chip { "Two", dismissible = true, enabled = false,
                         onDismissed = function() s.dismissed = s.dismissed + 100 end })");
    const float w = textW("One") + dp(7 + 2 + 2 + 8 + 32);
    clickAfter("s1", w - dp(16), dp(16)); // the dismiss icon
    check(R"(assert(s.dismissed == 1 and s.clicks == 0 and s.on == false, s.dismissed .. " " .. s.clicks))");
    clickAfter("s1", 4.0f, dp(16));
    check(R"(assert(s.dismissed == 1 and s.clicks == 1 and s.on == true, s.dismissed .. " " .. s.clicks))");
    clickAfter("s2", textW("Two") + dp(7 + 2 + 2 + 8 + 16), dp(16)); // disabled: nothing
    check(R"(assert(s.dismissed == 1, s.dismissed))");
    EXPECT_TRUE(luaui::errors().empty());
}

TEST_F(FluentTogglesTest, SegmentedSizesAndSelection) {
    const ImVec2 seg = laidOut(R"(SegmentedButton { options = { "Day", "Week", "Month" } })");
    const auto strongW = [](std::string_view t) { return draw::measure(fluent::strongStyle, t).x; };
    const float widest = std::max({strongW("Day"), strongW("Week"), strongW("Month")});
    EXPECT_FLOAT_EQ(seg.y, dp(32));
    // Joined toggle buttons: each paddingX, an icon's room, 6dp, the widest Semibold label, paddingX.
    EXPECT_NEAR(seg.x, 3.0f * (widest + dp(20) + dp(6) + 2.0f * dp(12)), 0.01f);
    EXPECT_FLOAT_EQ(laidOut(R"(SegmentedButton { options = { "A", "B" }, width = 300 })").x, 300.0f);
    applyTheme(R"(theme { design = "fluent", tokens = { controlHeight = 44 } })");
    EXPECT_FLOAT_EQ(laidOut(R"(SegmentedButton { options = { "A", "B" } })").y, dp(44));

    // A click on the third segment selects it (two-way) and reports its value; disabled nothing changes.
    applyTheme(R"(theme { design = "fluent" })");
    run(R"(
        s = state { i = 1, j = 1 }
        abc = { { "A", value = 1 }, { "B", value = 2 }, { "C", value = 3 } }
        picked = nil
        s1, s2 = Spot {}, Spot {})");
    column(R"(
        s1, SegmentedButton { options = abc, width = 300, value = bind(s, "i"),
                              onValueChanged = function(self, v) picked = v .. self.options[v][1] end },
        s2, SegmentedButton { options = abc, width = 300, value = bind(s, "j"), enabled = false })");
    clickAfter("s1", 250.0f, dp(16));
    clickAfter("s2", 250.0f, dp(16));
    check(R"(assert(s.i == 3 and picked == "3C" and s.j == 1, s.i .. " " .. tostring(picked) .. " " .. s.j))");
    // Clicking the selected segment again changes nothing.
    run("picked = nil");
    clickAfter("s1", 250.0f, dp(16));
    check(R"(assert(s.i == 3 and picked == nil, s.i .. " " .. tostring(picked)))");
    EXPECT_TRUE(luaui::errors().empty());
}

// standard -> subtle; filled -> accent (an unselected toggle: standard); tonal, outlined -> standard. A checked
// toggle draws its family's toggleColors(). A controlHeight square.
TEST_F(FluentTogglesTest, IconButtonVariantsAndSize) {
    using fluent::Fill;
    EXPECT_EQ(fluent::iconButtonFill(IconButtonVariant::Standard, false, false), Fill::Subtle);
    EXPECT_EQ(fluent::iconButtonFill(IconButtonVariant::Standard, true, true), Fill::Subtle);
    EXPECT_EQ(fluent::iconButtonFill(IconButtonVariant::Filled, false, false), Fill::Accent);
    EXPECT_EQ(fluent::iconButtonFill(IconButtonVariant::Filled, true, true), Fill::Accent);
    EXPECT_EQ(fluent::iconButtonFill(IconButtonVariant::Filled, true, false), Fill::Standard);
    for (const IconButtonVariant v : {IconButtonVariant::Tonal, IconButtonVariant::Outlined}) {
        EXPECT_EQ(fluent::iconButtonFill(v, false, false), Fill::Standard);
        EXPECT_EQ(fluent::iconButtonFill(v, true, false), Fill::Standard);
        EXPECT_EQ(fluent::iconButtonFill(v, true, true), Fill::Standard);
    }

    const ImVec2 ib = laidOut(R"(IconButton { "menu" })");
    EXPECT_FLOAT_EQ(ib.x, dp(32));
    EXPECT_FLOAT_EQ(ib.y, dp(32));
    for (const char* variant : {"filled", "tonal", "outlined"})
        EXPECT_FLOAT_EQ(laidOut(std::format(R"(IconButton {{ "menu", variant = "{}" }})", variant)).x, dp(32));
    applyTheme(R"(theme { design = "fluent", tokens = { controlHeight = 20, density = 2 } })");
    EXPECT_FLOAT_EQ(laidOut(R"(IconButton { "menu" })").y, dp(40));
    EXPECT_FLOAT_EQ(fluent::iconButtonSize(look()).x, dp(40));

    // A toggle flips `checked`; clicks are reported; disabled nothing happens.
    applyTheme(R"(theme { design = "fluent" })");
    run(R"(s = state { on = false }; clicks = 0; s1, s2 = Spot {}, Spot {})");
    column(R"(
        s1, IconButton { "star", checked = bind(s, "on"), onClicked = function() clicks = clicks + 1 end },
        s2, IconButton { "star", enabled = false, onClicked = function() clicks = clicks + 10 end })");
    clickAfter("s1", dp(16), dp(16));
    clickAfter("s2", dp(16), dp(16));
    check(R"(assert(s.on == true and clicks == 1, tostring(s.on) .. " " .. clicks))");
    EXPECT_TRUE(luaui::errors().empty());
}

// Material keeps its own sizes: the Fluent functions only draw under design "fluent".
TEST_F(FluentTogglesTest, MaterialKeepsItsSizes) {
    applyTheme(R"(theme { design = "material" })");
    EXPECT_FLOAT_EQ(laidOut(R"(Checkbox { text = "Go" })").y, md::checkboxSize("Go").y);
    EXPECT_FLOAT_EQ(laidOut(R"(IconButton { "menu" })").x, md::iconButtonSize().x);
    EXPECT_FLOAT_EQ(laidOut(R"(Chip { "Tag" })").x, md::chipSize("Tag", false).x);
    EXPECT_FLOAT_EQ(laidOut(R"(Chip { "Tag", dismissible = true })").x,
                    md::chipSize("Tag", false, ChipVariant::Filter, {}, true).x);
}
