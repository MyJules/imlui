// The Fluent inputs (group B): TextField / TextArea (TextBox), SpinBox (NumberBox), ComboBox (ComboBox) and
// ColorPicker (a color drop-down) under `theme { design = "fluent" }`. Their sizes follow the tokens (density
// included), fixed and fill widths resolve, and typing, stepping, picking and the disabled state work through injected
// input exactly as under Material.
#include <gtest/gtest.h>

import std;

import imgui;
import imlui.color;
import imlui.controls;
import imlui.lua.errors;
import imlui.skin.fluent.colors;
import imlui.skin;
import imlui.skin.fluent;
import imlui.skin.fluent.common;
import imlui.skin.fluent.inputs;
import imlui.theme.dpi;
import imlui.theme.theme;
import imlui.theme.typography;
import imlui.types.element;
import imlui.types.frame;
import imlui.types.type_builder;
import imlui.widgets.common;
import imlui.test.headless_frame;
import imlui.test.last_item_probe;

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

using Probe = test::LastItemProbe;

class FluentInputsTest : public ::testing::Test {
protected:
    FluentInputsTest() {
        m_h.registerType<Spot>("Spot");
        m_h.registerType<Probe>("Probe");
    }
    ~FluentInputsTest() override {
        setTheme(Theme{});
        applyPendingTheme();
    }

    void SetUp() override { applyTheme(R"(theme { design = "fluent" })"); }
    void run(std::string_view code) { ASSERT_EQ(m_h.run(code), ""); }
    void applyTheme(std::string_view code) {
        run(code);
        ASSERT_TRUE(applyPendingTheme());
    }
    void frames(int n = 1) { m_h.renderFrames("root", n); }
    void click(float x, float y) { m_h.click("root", x, y); }
    [[nodiscard]] Probe& probe() { return *m_h.instance<Probe>("root"); }
    /// The x distance from Spot `a`'s item to Spot `b`'s, less `a`'s 1px.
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

    [[nodiscard]] static fluent::Look fluentLook() {
        const auto* f = dynamic_cast<const FluentSkin*>(&skin());
        EXPECT_NE(f, nullptr);
        return f->look();
    }

    test::HeadlessFrame m_h{test::HeadlessFrame::Options{.builtins = true}};
};

/// A label's height (v9's Field): 2dp, a body line of at least 20dp, 4dp; the spacings times the density.
float header(float density = 1.0f) { return std::max(linePixels(TextStyle::BodyMedium), dp(20)) + dp(6.0f * density); }
/// A hint's height: 2dp and a caption line of at least 16dp.
float description() { return dp(2) + std::max(linePixels(TextStyle::BodySmall), dp(16)); }

/// Whether the last frame drew anything in exactly `color` (a glyph's vertices carry the text color).
bool drewColor(Color color) {
    const ImU32 col = color.u32();
    for (const ImGuiWindow* w : ImGui::GetCurrentContext()->Windows)
        for (const ImDrawVert& v : w->DrawList->VtxBuffer)
            if (v.col == col) return true;
    return false;
}

} // namespace

TEST_F(FluentInputsTest, TextFieldSizesFollowTheTokens) {
    ASSERT_EQ(skin().name(), "fluent");
    const ImVec2 plain = laidOut(R"(TextField { width = 300 })");
    EXPECT_FLOAT_EQ(plain.x, 300.0f);
    EXPECT_FLOAT_EQ(plain.y, dp(32));
    // The label is a header above the box, the supporting text a description below it.
    EXPECT_FLOAT_EQ(laidOut(R"(TextField { width = 300, label = "Name" })").y, header() + dp(32));
    EXPECT_FLOAT_EQ(laidOut(R"(TextField { width = 300, supportingText = "Help" })").y, dp(32) + description());
    // Icons and the password toggle stay inside the box.
    EXPECT_FLOAT_EQ(laidOut(R"(TextField { width = 300, icon = "search", trailingIcon = "clear" })").y, dp(32));
    EXPECT_FLOAT_EQ(laidOut(R"(TextField { width = 300, password = true })").y, dp(32));

    applyTheme(R"(theme { design = "fluent", tokens = { controlHeight = 40, density = 1.5 } })");
    EXPECT_FLOAT_EQ(laidOut(R"(TextField { width = 300 })").y, dp(60));
    EXPECT_FLOAT_EQ(laidOut(R"(TextField { width = 300, label = "Name" })").y, header(1.5f) + dp(60));
    EXPECT_TRUE(luaui::errors().empty());
}

TEST_F(FluentInputsTest, TextFieldWidthsResolve) {
    // An unset width fills (the TextField element passes -1), a fixed one wins.
    run(R"(
        a, b = Spot {}, Spot {}
        root = Row { spacing = 0, width = 500, a, TextField {}, b })");
    frames(2);
    EXPECT_FLOAT_EQ(across("a", "b"), 498.0f);
    EXPECT_FLOAT_EQ(laidOut(R"(TextField { width = 150 })").x, 150.0f);
    // Narrower than its insets: the input keeps a pixel at its inset (paddingX, the icon, the gap), like Material's,
    // and doesn't stretch over its siblings to the available width.
    EXPECT_LE(laidOut(R"(TextField { width = 10, icon = "search", trailingIcon = "clear" })").x,
              dp(12 + 20 + 8) + 1.0f);
    EXPECT_TRUE(luaui::errors().empty());
}

// A TextArea's height is the header and the box together (120dp by default), like Material's container.
TEST_F(FluentInputsTest, TextAreaHeight) {
    EXPECT_FLOAT_EQ(laidOut(R"(TextArea { width = 300 })").y, dp(120));
    EXPECT_FLOAT_EQ(laidOut(R"(TextArea { width = 300, label = "Notes" })").y, dp(120));
    EXPECT_FLOAT_EQ(laidOut(R"(TextArea { width = 300, height = 200 })").y, 200.0f);
    // Never shorter than a single-line box.
    EXPECT_FLOAT_EQ(laidOut(R"(TextArea { width = 300, height = 10 })").y, dp(32));
    EXPECT_TRUE(luaui::errors().empty());
}

TEST_F(FluentInputsTest, TextFieldTypingWritesBackAndEmitsChangedAndAccepted) {
    run(R"(
        s = state { t = "" }
        log = {}
        root = Probe { TextField { text = bind(s, "t"), width = 300, label = "Name", placeholderText = "Type",
                                   onTextChanged = function(_, t) log[#log + 1] = "changed " .. t end,
                                   onAccepted = function(_, t) log[#log + 1] = "accepted " .. t end } })");
    frames(2);
    const ImVec2 a = probe().min(), b = probe().max();
    EXPECT_FLOAT_EQ(b.y - a.y, header() + dp(32));
    click((a.x + b.x) * 0.5f, b.y - dp(16)); // the box's middle
    ImGui::GetIO().AddInputCharacter('h');
    ImGui::GetIO().AddInputCharacter('i');
    frames(3);
    run(R"(assert(s.t == "hi", s.t))");
    run(R"(assert(log[#log] == "changed hi", tostring(log[#log])))");
    run(R"(assert(#log == 1, table.concat(log, ",")))");
    run(R"(ui.native.injectKey("Enter", true); ui.native.injectKey("Enter", false))");
    frames(3);
    run(R"(assert(log[#log] == "accepted hi", tostring(log[#log])))");
    EXPECT_TRUE(luaui::errors().empty());
}

TEST_F(FluentInputsTest, TextFieldClickInTheBoxFocusesTheInput) {
    run(R"(
        s = state { t = "" }
        root = Probe { TextField { text = bind(s, "t"), width = 300 } })");
    frames(2);
    const ImVec2 a = probe().min();
    click(a.x + 150.0f, a.y + 2.0f); // above the input's line, inside the box
    frames();
    ImGui::GetIO().AddInputCharacter('o');
    ImGui::GetIO().AddInputCharacter('k');
    frames(3);
    run(R"(assert(s.t == "ok", s.t))");
}

TEST_F(FluentInputsTest, TextFieldTrailingButtonEmitsTrailingClicked) {
    run(R"(
        clicks = 0
        s = state { t = "" }
        root = Probe { TextField { text = bind(s, "t"), trailingIcon = "clear", width = 300,
                                   onTrailingClicked = function() clicks = clicks + 1 end } })");
    frames(2);
    const ImVec2 a = probe().min(), b = probe().max();
    // The inner button, around the icon: paddingX - 2dp from the box's right edge to the 20dp icon.
    click(b.x - dp(10) - dp(10), (a.y + b.y) * 0.5f);
    run(R"(assert(clicks == 1, clicks))");
    // It doesn't focus the input.
    ImGui::GetIO().AddInputCharacter('x');
    frames(3);
    run(R"(assert(s.t == "", s.t))");
}

TEST_F(FluentInputsTest, DisabledTextFieldDoesntReact) {
    run(R"(
        s = state { t = "" }
        root = Probe { TextField { text = bind(s, "t"), width = 300, enabled = false } })");
    frames(2);
    click(probe().center().x, probe().center().y);
    frames();
    ImGui::GetIO().AddInputCharacter('x');
    frames(3);
    run(R"(assert(s.t == "", s.t))");
}

TEST_F(FluentInputsTest, SpinBoxSizes) {
    const ImVec2 plain = laidOut(R"(SpinBox {})");
    EXPECT_FLOAT_EQ(plain.x, dp(200)); // md's natural width
    EXPECT_FLOAT_EQ(plain.y, dp(32));
    EXPECT_FLOAT_EQ(laidOut(R"(SpinBox { label = "Count" })").y, header() + dp(32));
    EXPECT_FLOAT_EQ(laidOut(R"(SpinBox { width = 120 })").x, 120.0f);
    EXPECT_FLOAT_EQ(laidOut(R"(SpinBox { variant = "outlined" })").y, dp(32)); // one Fluent look
    applyTheme(R"(theme { design = "fluent", tokens = { controlHeight = 36, density = 0.5 } })");
    EXPECT_FLOAT_EQ(laidOut(R"(SpinBox {})").y, dp(18));
    EXPECT_TRUE(luaui::errors().empty());
}

TEST_F(FluentInputsTest, SpinBoxStepsAndClamps) {
    run(R"(
        s = state { v = 4 }
        got = nil
        root = Probe { SpinBox { value = bind(s, "v"), min = 3, max = 5, stepSize = 2,
                                 onValueChanged = function(_, v) got = v end } })");
    frames(2);
    const ImVec2 a = probe().min(), b = probe().max();
    // v9's SpinButton: a 24dp column at the right edge, the increment button over the decrement one.
    const float x = b.x - fluent::spinButtonWidth(fluentLook()) * 0.5f;
    const float inc = a.y + (b.y - a.y) * 0.25f, dec = b.y - (b.y - a.y) * 0.25f;
    click(x, inc); // 4 + 2, clamped to 5
    run(R"(assert(s.v == 5 and math.type(s.v) == "integer", tostring(s.v)))");
    run(R"(assert(got == 5, tostring(got)))");
    click(x, inc); // disabled at `to`
    run(R"(assert(s.v == 5, tostring(s.v)))");
    click(x, dec); // 5 - 2, clamped to 3
    run(R"(assert(s.v == 3, tostring(s.v)))");
    click(x, dec); // disabled at `from`
    run(R"(assert(s.v == 3, tostring(s.v)))");
}

// stepSize is checked: a negative step is its magnitude (the up button still goes up), 0 or NaN steps by 1.
TEST_F(FluentInputsTest, SpinBoxStepSizeIsChecked) {
    run(R"(
        s = state { v = 4 }
        box = SpinBox { value = bind(s, "v"), min = 0, max = 10, stepSize = -2 }
        root = Probe { box })");
    frames(2);
    const ImVec2 a = probe().min(), b = probe().max();
    // v9's SpinButton: a 24dp column at the right edge, the increment button over the decrement one.
    const float x = b.x - fluent::spinButtonWidth(fluentLook()) * 0.5f;
    const float inc = a.y + (b.y - a.y) * 0.25f, dec = b.y - (b.y - a.y) * 0.25f;
    click(x, inc);
    run(R"(assert(s.v == 6, tostring(s.v)))");
    run("box.stepSize = 0/0");
    click(x, dec);
    run(R"(assert(s.v == 5, tostring(s.v)))");
    run("box.stepSize = 0");
    click(x, dec);
    run(R"(assert(s.v == 4, tostring(s.v)))");
    EXPECT_TRUE(luaui::errors().empty());
}

TEST_F(FluentInputsTest, SpinBoxTyping) {
    run(R"(
        s = state { v = 3 }
        root = Probe { SpinBox { value = bind(s, "v") } })");
    frames(2);
    const ImVec2 a = probe().min();
    click(a.x + 40.0f, a.y + dp(16)); // into the number, which selects it all
    ImGui::GetIO().AddInputCharacter('7');
    frames(2);
    run(R"(ui.native.injectKey("Enter", true); ui.native.injectKey("Enter", false))");
    frames(3);
    run(R"(assert(s.v == 7, tostring(s.v)))");
}

TEST_F(FluentInputsTest, DisabledSpinBoxDoesntReact) {
    run(R"(
        s = state { v = 1 }
        root = Probe { SpinBox { value = bind(s, "v"), enabled = false } })");
    frames(2);
    const ImVec2 a = probe().min(), b = probe().max();
    click(b.x - dp(12), a.y + (b.y - a.y) * 0.25f); // the increment button
    run(R"(assert(s.v == 1, tostring(s.v)))");
}

TEST_F(FluentInputsTest, ComboBoxSizes) {
    const ImVec2 plain = laidOut(R"(ComboBox { options = { "a", "b" } })");
    EXPECT_FLOAT_EQ(plain.x, dp(240)); // md's natural width
    EXPECT_FLOAT_EQ(plain.y, dp(32));
    EXPECT_FLOAT_EQ(laidOut(R"(ComboBox { options = { "a" }, label = "Pick" })").y, header() + dp(32));
    EXPECT_FLOAT_EQ(laidOut(R"(ComboBox { options = { "a" }, supportingText = "Help" })").y, dp(32) + description());
    EXPECT_FLOAT_EQ(laidOut(R"(ComboBox { options = { "a" }, width = 100 })").x, 100.0f);
    applyTheme(R"(theme { design = "fluent", tokens = { controlHeight = 40 } })");
    EXPECT_FLOAT_EQ(laidOut(R"(ComboBox { options = { "a" } })").y, dp(40));
    EXPECT_TRUE(luaui::errors().empty());
}

TEST_F(FluentInputsTest, ComboBoxPickingAnItemWritesBackAndEmitsValueChanged) {
    run(R"(
        s = state { i = 1 }
        got = nil
        root = Probe { ComboBox { options = { { "a", value = 1 }, { "b", value = 2 }, { "c", value = 3 } },
                                  value = bind(s, "i"),
                                  onValueChanged = function(self, v) got = v .. " " .. self.options[v][1] end } })");
    frames(2);
    const ImVec2 a = probe().min(), b = probe().max();
    click((a.x + b.x) * 0.5f, (a.y + b.y) * 0.5f); // opens the flyout
    frames(3);                                     // laid out hidden on its first frame
    // The flyout opens 4dp below the box; its rows (controlHeight, 2dp apart) start 4dp inside it: the second row's
    // middle.
    const float rowH = dp(32);
    const float second =
        b.y + dp(fluent::flyoutGap) + dp(fluent::listboxPadding) + rowH * 1.5f + dp(fluent::listboxRowGap);
    click(a.x + 40.0f, second);
    run(R"(assert(s.i == 2 and math.type(s.i) == "integer", tostring(s.i)))");
    run(R"(assert(got == "2 b", tostring(got)))");
    // Picking the current item again changes nothing.
    run("got = nil");
    click((a.x + b.x) * 0.5f, (a.y + b.y) * 0.5f);
    frames(3);
    click(a.x + 40.0f, second);
    run(R"(assert(s.i == 2 and got == nil, tostring(s.i) .. " " .. tostring(got)))");
    EXPECT_TRUE(luaui::errors().empty());
}

TEST_F(FluentInputsTest, DisabledComboBoxDoesntOpen) {
    run(R"(
        s = state { i = 1 }
        root = Probe { ComboBox { options = { { "a", value = 1 }, { "b", value = 2 }, { "c", value = 3 } },
                                  value = bind(s, "i"), enabled = false } })");
    frames(2);
    const ImVec2 a = probe().min(), b = probe().max();
    click((a.x + b.x) * 0.5f, (a.y + b.y) * 0.5f);
    frames(3);
    EXPECT_FALSE(ImGui::IsPopupOpen("", ImGuiPopupFlags_AnyPopup));
    click(a.x + 40.0f, b.y + dp(fluent::flyoutGap) + dp(fluent::listboxPadding) + dp(32) * 1.5f);
    run(R"(assert(s.i == 1, tostring(s.i)))");
}

TEST_F(FluentInputsTest, ColorPickerSizes) {
    const ImVec2 plain = laidOut(R"(ColorPicker { color = "#336699" })");
    // paddingX, the swatch, a gap, the hex, a gap, the chevron, paddingX - 2dp (v9's Dropdown).
    const float natural = dp(12) + (dp(32) - 2.0f * dp(fluent::swatchInset)) + dp(8) +
                          draw::measure(fluent::bodyStyle, "#336699").x + dp(8) + dp(20) + dp(10);
    EXPECT_FLOAT_EQ(plain.x, natural);
    EXPECT_FLOAT_EQ(plain.y, dp(32));
    EXPECT_FLOAT_EQ(laidOut(R"(ColorPicker { color = "#336699", label = "Seed" })").y, header() + dp(32));
    EXPECT_FLOAT_EQ(laidOut(R"(ColorPicker { color = "#336699", width = 300 })").x, 300.0f);
    applyTheme(R"(theme { design = "fluent", tokens = { density = 2 } })");
    EXPECT_FLOAT_EQ(laidOut(R"(ColorPicker { color = "#336699" })").y, dp(64));
    EXPECT_TRUE(luaui::errors().empty());
}

TEST_F(FluentInputsTest, ColorPickerPickingWritesBackHex) {
    run(R"(
        s = state { c = "#FFFFFF" }
        got = nil
        root = Probe { ColorPicker { color = bind(s, "c"), onColorChanged = function(_, hex) got = hex end } })");
    frames(2);
    const ImVec2 a = probe().min(), b = probe().max();
    click((a.x + b.x) * 0.5f, (a.y + b.y) * 0.5f); // opens the flyout
    frames(3);
    // The saturation/value square starts 16dp inside the flyout, which opens 4dp below the field.
    const float pad = dp(fluent::pickerPadding);
    click(a.x + pad + 100.0f, b.y + dp(fluent::flyoutGap) + pad + 100.0f);
    run(R"(assert(type(s.c) == "string" and s.c:match("^#%x%x%x%x%x%x$") and s.c ~= "#FFFFFF", tostring(s.c)))");
    run(R"(assert(got == s.c, tostring(got)))");
    EXPECT_TRUE(luaui::errors().empty());
}

TEST_F(FluentInputsTest, DisabledColorPickerDoesntOpen) {
    run(R"(
        s = state { c = "#FFFFFF" }
        root = Probe { ColorPicker { color = bind(s, "c"), enabled = false } })");
    frames(2);
    const ImVec2 a = probe().min(), b = probe().max();
    click((a.x + b.x) * 0.5f, (a.y + b.y) * 0.5f);
    frames(3);
    EXPECT_FALSE(ImGui::IsPopupOpen("", ImGuiPopupFlags_AnyPopup));
    run(R"(assert(s.c == "#FFFFFF", tostring(s.c)))");
}

// v9's focus underline: a 2dp line scaled from the middle (scaleX 0 -> 1), growing in in durationNormal (200ms) and
// shrinking out in durationUltraFast (50ms).
TEST_F(FluentInputsTest, UnderlineGrowsFromTheMiddleAndBack) {
    using fluent::underlineSpan;
    EXPECT_EQ(underlineSpan(100.0f, 300.0f, 0.0f), (std::pair{200.0f, 200.0f}));
    EXPECT_EQ(underlineSpan(100.0f, 300.0f, 0.5f), (std::pair{150.0f, 250.0f}));
    EXPECT_EQ(underlineSpan(100.0f, 300.0f, 1.0f), (std::pair{100.0f, 300.0f}));
    EXPECT_EQ(underlineSpan(100.0f, 300.0f, 2.0f), (std::pair{100.0f, 300.0f}));
    EXPECT_FLOAT_EQ(fluent::underlineGrowSeconds, 0.2f);
    EXPECT_FLOAT_EQ(fluent::underlineShrinkSeconds, 0.05f);

    // In 10ms frames: starts hidden, grows over 200ms, is whole from then on; shrinks over 50ms.
    const auto frame = [](bool focused) {
        ImGui::GetIO().DeltaTime = 0.01f;
        ImGui::NewFrame();
        const float v = fluent::underlineProgress(77, focused);
        ImGui::Render();
        return v;
    };
    EXPECT_FLOAT_EQ(frame(false), 0.0f);
    const float first = frame(true);
    EXPECT_GT(first, 0.0f);
    EXPECT_LT(first, 0.5f);
    float v = first;
    for (int i = 1; i < 19; ++i) {
        const float next = frame(true);
        EXPECT_GE(next, v) << i;
        v = next;
    }
    EXPECT_LT(v, 1.0f);
    EXPECT_FLOAT_EQ(frame(true), 1.0f); // 200ms
    EXPECT_FLOAT_EQ(frame(true), 1.0f);
    const float shrinking = frame(false);
    EXPECT_GT(shrinking, 0.0f);
    EXPECT_LT(shrinking, 1.0f);
    for (int i = 1; i < 4; ++i)
        frame(false);
    // 50ms (curveAccelerateMid ends steeply: the clock's float sum lands a hair short of it), then at rest.
    EXPECT_NEAR(frame(false), 0.0f, 1e-3f);
    EXPECT_FLOAT_EQ(frame(false), 0.0f);
}

// v9's required Label: a colorPaletteRedForeground3 asterisk after the label of every field (none without a label,
// neutralForegroundDisabled when disabled); the field keeps its size.
TEST_F(FluentInputsTest, RequiredFieldsMarkTheirLabel) {
    const Color red = fluentLook().colors.paletteRedForeground3;
    EXPECT_EQ(toHex(fluent::colorsFor(fluent::webBrandKey, false).paletteRedForeground3), "#D13438");
    EXPECT_EQ(toHex(fluent::colorsFor(fluent::webBrandKey, true).paletteRedForeground3), "#E37D80");
    EXPECT_FLOAT_EQ(laidOut(R"(TextField { width = 300, label = "Name", required = true })").y, header() + dp(32));
    EXPECT_TRUE(drewColor(red));
    laidOut(R"(TextField { width = 300, label = "Name" })");
    EXPECT_FALSE(drewColor(red));
    laidOut(R"(TextField { width = 300, required = true })");
    EXPECT_FALSE(drewColor(red));
    laidOut(R"(TextField { width = 300, label = "Name", required = true, enabled = false })");
    EXPECT_FALSE(drewColor(red));
    for (const char* field : {R"(TextArea { width = 300, label = "Notes", required = true })",
                              R"(SpinBox { label = "Count", required = true })",
                              R"(ComboBox { options = { "a" }, label = "Pick", required = true })",
                              R"(ColorPicker { color = "#336699", label = "Seed", required = true })"}) {
        laidOut(field);
        EXPECT_TRUE(drewColor(red)) << field;
    }
    // Above the box, the asterisk widens a color field whose label is its widest part.
    const char* longLabel = R"(ColorPicker { color = "#336699", label = "The color everything else is made from" )";
    EXPECT_FLOAT_EQ(laidOut(std::string{longLabel} + ", required = true }").x,
                    laidOut(std::string{longLabel} + "}").x + dp(4) + draw::measure(fluent::bodyStyle, "*").x);
    EXPECT_TRUE(luaui::errors().empty());
}

// labelPosition = "side", v9's horizontal Field: the label in a column a third of the width, the control and the
// hint in the rest, no header above. The natural width is the control's and the column.
TEST_F(FluentInputsTest, SideLabelsGoInAColumn) {
    EXPECT_FLOAT_EQ(fluent::horizontalLabelFraction, 0.33f);
    const ImVec2 tf = laidOut(R"(TextField { width = 300, label = "Name", labelPosition = "side" })");
    EXPECT_FLOAT_EQ(tf.x, 300.0f);
    EXPECT_FLOAT_EQ(tf.y, dp(32));
    EXPECT_FLOAT_EQ(
        laidOut(R"(TextField { width = 300, label = "Name", labelPosition = "side", supportingText = "Help" })").y,
        dp(32) + description());
    EXPECT_FLOAT_EQ(laidOut(R"(TextArea { width = 300, label = "Notes", labelPosition = "side" })").y, dp(120));
    EXPECT_FLOAT_EQ(laidOut(R"(ComboBox { options = { "a" }, label = "Pick", labelPosition = "side" })").x,
                    std::round(dp(240) / 0.67f));
    EXPECT_FLOAT_EQ(laidOut(R"(ComboBox { options = { "a" }, label = "Pick", labelPosition = "side" })").y, dp(32));
    EXPECT_FLOAT_EQ(laidOut(R"(SpinBox { label = "Count", labelPosition = "side" })").x, std::round(dp(200) / 0.67f));
    EXPECT_FLOAT_EQ(laidOut(R"(SpinBox { label = "Count", labelPosition = "side" })").y, dp(32));
    const fluent::FieldBox box = fluent::fieldBox(fluentLook(), 300.0f, "Name", {.labelPosition = LabelPosition::Side});
    EXPECT_FLOAT_EQ(box.labelW, 99.0f);
    EXPECT_FLOAT_EQ(box.controlW, 201.0f);
    EXPECT_FLOAT_EQ(box.headerH, 0.0f);
    // Without a label the column stays, so such fields line up.
    EXPECT_FLOAT_EQ(fluent::fieldBox(fluentLook(), 300.0f, "", {.labelPosition = LabelPosition::Side}).labelW, 99.0f);
    EXPECT_FLOAT_EQ(laidOut(R"(ColorPicker { color = "#336699", label = "Seed", labelPosition = "side" })").y, dp(32));
    EXPECT_FLOAT_EQ(laidOut(R"(DatePicker { width = 300, label = "Day", labelPosition = "side" })").y, dp(32));
    EXPECT_FLOAT_EQ(laidOut(R"(TimePicker { width = 300, label = "At", labelPosition = "side" })").y, dp(32));
    EXPECT_FLOAT_EQ(laidOut(R"(TextField { width = 300, label = "Name", labelPosition = "top" })").y,
                    header() + dp(32));

    // A click in the label's column doesn't focus the input; one in the box does.
    run(R"(
        s = state { t = "" }
        root = Probe { TextField { text = bind(s, "t"), width = 300, label = "Name", labelPosition = "side" } })");
    frames(2);
    const ImVec2 a = probe().min();
    click(a.x + 20.0f, a.y + dp(16));
    frames();
    ImGui::GetIO().AddInputCharacter('x');
    frames(3);
    run(R"(assert(s.t == "", s.t))");
    click(a.x + 99.0f + 50.0f, a.y + dp(16));
    frames();
    ImGui::GetIO().AddInputCharacter('o');
    ImGui::GetIO().AddInputCharacter('k');
    frames(3);
    run(R"(assert(s.t == "ok", s.t))");
    EXPECT_TRUE(luaui::errors().empty());
}

// Material's label is in the field: `labelPosition` doesn't change it, `required` puts the asterisk in the label.
TEST_F(FluentInputsTest, MaterialFieldsTakeTheFieldProps) {
    applyTheme(R"(theme { design = "material" })");
    const ImVec2 plain = laidOut(R"(TextField { width = 300, label = "Name" })");
    const ImVec2 side = laidOut(R"(TextField { width = 300, label = "Name", labelPosition = "side" })");
    EXPECT_FLOAT_EQ(side.x, plain.x);
    EXPECT_FLOAT_EQ(side.y, plain.y);
    EXPECT_FLOAT_EQ(laidOut(R"(SpinBox { label = "Count", labelPosition = "side", required = true })").x,
                    laidOut(R"(SpinBox { label = "Count" })").x);
    EXPECT_GT(laidOut(R"(ColorPicker { color = "#336699", label = "A long label for a color", required = true })").x,
              laidOut(R"(ColorPicker { color = "#336699", label = "A long label for a color" })").x);
    EXPECT_TRUE(luaui::errors().empty());
}

// v9's Field: the label above (2dp, a 20dp line, 4dp), the hint below (2dp, a 16dp line); the Dropdown's chevron
// inset, and the listbox's padding and gaps.
TEST_F(FluentInputsTest, FieldAndListboxMetrics) {
    const fluent::Look look = fluentLook();
    EXPECT_FLOAT_EQ(fluent::headerHeight(look, ""), 0.0f);
    EXPECT_FLOAT_EQ(fluent::headerHeight(look, "Name"), dp(26));
    EXPECT_FLOAT_EQ(fluent::descriptionHeight(""), 0.0f);
    EXPECT_FLOAT_EQ(fluent::descriptionHeight("Help"), dp(18));
    EXPECT_FLOAT_EQ(fluent::flyoutRowHeight(look), dp(32));
    EXPECT_FLOAT_EQ(fluent::spinButtonWidth(look), dp(24));
    EXPECT_FLOAT_EQ(fluent::listboxPadding, 4.0f);
    EXPECT_FLOAT_EQ(fluent::listboxRowGap, 2.0f);
    // The small size preset: 24dp controls, 18dp spin buttons.
    applyTheme(R"(theme { design = "fluent", tokens = { controlHeight = 24, paddingX = 8, iconSize = 16 } })");
    EXPECT_FLOAT_EQ(fluent::spinButtonWidth(fluentLook()), dp(18));
    EXPECT_FLOAT_EQ(laidOut(R"(TextField { width = 200 })").y, dp(24));
}
