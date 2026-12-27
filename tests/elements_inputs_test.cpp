// The typed input elements (Slider, SpinBox, TextField, TextArea, ComboBox, ColorPicker), through the headless
// frame harness: defaults, props reaching the instance, nil resets, two-way write-back through bind() and the
// signals with their arguments, driven by injected mouse, key and text input.
#include <gtest/gtest.h>

import std;

import imgui;
import imlui.lua.errors;
import imlui.color;
import imlui.controls;
import imlui.types.element;
import imlui.types.frame;
import imlui.types.type_builder;
import imlui.types.type_info;
import imlui.ui.elements.slider;
import imlui.ui.elements.spin_box;
import imlui.ui.elements.text_field;
import imlui.ui.elements.text_area;
import imlui.ui.elements.combo_box;
import imlui.features.colorpicker.color_picker;
import imlui.ui.enum_names;
import imlui.runtime.frame_request;
import imlui.test.headless_frame;
import imlui.test.last_item_probe;
import imlui.theme.dpi;
import imlui.widgets.color_field;

using namespace imlui;

namespace {

using Probe = test::LastItemProbe;

class InputsTest : public ::testing::Test {
protected:
    void SetUp() override {
        m_h.registerType<Probe>("Probe");
    }

    void run(const std::string& code) { ASSERT_EQ(m_h.run(code), ""); }
    void frames(int n = 1) { m_h.renderFrames("root", n); }
    /// Moves the mouse to (x, y) and clicks there, a frame for each step.
    void click(float x, float y) { m_h.click("root", x, y); }
    [[nodiscard]] Probe& probe() { return *m_h.instance<Probe>("root"); }
    /// The mouse (`pointer` "mouse") or a finger ("touch") at (x, y), pressed or not, then three frames.
    void pointer(std::string_view kind, float x, float y, bool down) {
        if (kind == "touch")
            run(std::format("native.injectTouch(1, '{}', {}, {})", down ? "move" : "up", x, y));
        else
            run(std::format("native.injectMouse({}, {}, {})", x, y, down));
        frames(3);
    }
    /// A press at `from` by the mouse or a finger, dragged to `to` in steps and let go there.
    void drag(std::string_view kind, ImVec2 from, ImVec2 to) {
        if (kind == "touch") {
            run(std::format("native.injectTouch(1, 'down', {}, {})", from.x, from.y));
            frames(3);
        } else {
            pointer(kind, from.x, from.y, false);
            pointer(kind, from.x, from.y, true);
        }
        constexpr int steps = 4;
        for (int i = 1; i <= steps; ++i) {
            const float t = static_cast<float>(i) / steps;
            pointer(kind, from.x + (to.x - from.x) * t, from.y + (to.y - from.y) * t, true);
        }
        pointer(kind, to.x, to.y, false);
    }
    /// Opens the Material ColorPicker in the probe (a click on its field); returns the picker's top left, 16 dp inside
    /// the popup.
    ImVec2 openColorPicker() {
        frames(2);
        const ImVec2 a = probe().min(), b = probe().max();
        click((a.x + b.x) * 0.5f, (a.y + b.y) * 0.5f);
        frames(3);
        const ImGuiContext& g = *ImGui::GetCurrentContext();
        if (g.OpenPopupStack.Size == 0) {
            ADD_FAILURE() << "the picker didn't open";
            return {};
        }
        const ImVec2 popup = g.OpenPopupStack.back().Window->Pos;
        return {popup.x + dp(16), popup.y + dp(16)};
    }

    test::HeadlessFrame m_h{test::HeadlessFrame::Options{.builtins = true}};
};

} // namespace

// ------------------------------------------------------------------ Slider

TEST_F(InputsTest, SliderDefaultsAndNilReset) {
    run(R"(
        s = state { v = 0.25, to = 4 }
        root = Probe { Slider { id = "slider", value = bind(s, "v"), max = function() return s.to end,
                                stepSize = 0.5, format = "%.1f" } })");
    frames();
    Slider* slider = m_h.instance<Slider>("slider");
    ASSERT_NE(slider, nullptr);
    EXPECT_DOUBLE_EQ(slider->value(), 0.25);
    EXPECT_DOUBLE_EQ(slider->min(), 0.0);
    EXPECT_DOUBLE_EQ(slider->max(), 4.0);
    EXPECT_DOUBLE_EQ(slider->stepSize(), 0.5);
    ASSERT_TRUE(slider->format().has_value());
    EXPECT_EQ(std::get<std::string>(*slider->format()), "%.1f");

    run("s.v = nil; s.to = nil; slider.stepSize = nil; slider.format = nil");
    frames();
    EXPECT_DOUBLE_EQ(slider->value(), 0.0);
    EXPECT_DOUBLE_EQ(slider->max(), 1.0);
    EXPECT_DOUBLE_EQ(slider->stepSize(), 0.0);
    EXPECT_FALSE(slider->format().has_value());
    EXPECT_TRUE(luaui::errors().empty());
}

TEST_F(InputsTest, SliderClickWritesBackAndEmitsValueChangedThenReleased) {
    run(R"(
        s = state { v = 2 }
        log = {}
        root = Probe { Slider { id = "slider", value = bind(s, "v"), min = 0, max = 10, stepSize = 1, width = 300,
                                onValueChanged = function(_, v) log[#log + 1] = "changed " .. v end,
                                onReleased = function(_, v) log[#log + 1] = "released " .. v end } })");
    frames(2);
    const ImVec2 a = probe().min(), b = probe().max();
    EXPECT_NEAR(b.x - a.x, 300.0f, 1.0f);
    click(b.x - 1.0f, (a.y + b.y) * 0.5f);
    // Whole values write back as Lua integers, like the handler did ("10", not "10.0").
    run(R"(assert(s.v == 10 and math.type(s.v) == "integer", tostring(s.v)))");
    run(R"(assert(log[1] == "changed 10", tostring(log[1])))");
    run(R"(assert(log[#log] == "released 10", tostring(log[#log])))");
    EXPECT_DOUBLE_EQ(m_h.instance<Slider>("slider")->value(), 10.0);
}

// A drag gives the same values wherever the layout puts the slider, at half a pixel too: over an 80 dp track every
// tenth is one of them, both ends included. A click gives what a drag to that pixel does.
TEST_F(InputsTest, SliderAtHalfAPixelReachesTheSameValues) {
    for (const char* design : {"material", "fluent"}) {
        for (const float zoom : {1.0f, 1.25f, 1.5f, 2.0f}) {
            for (const float left : {10.0f, 10.5f}) {
                SCOPED_TRACE(std::format("{}, zoom {}, {} px from the left", design, zoom, left));
                run(std::format(R"(
                    theme {{ design = "{}" }}
                    window.zoom = {}
                    s = state {{ v = 0.123 }}
                    root = nil; collectgarbage()
                    root = Row {{ paddingLeft = {},
                                 Probe {{ id = "probe", Slider {{ value = bind(s, "v"), width = 100 }} }} }})",
                                design, zoom, left / zoom));
                frames(3);
                const Probe& slider = *m_h.instance<Probe>("probe");
                const float x0 = slider.min().x + dp(10), y = std::round((slider.min().y + slider.max().y) * 0.5f);
                // Half a pixel for one of the two.
                ASSERT_NEAR(std::fmod(x0, 1.0f), std::fmod(left + dp(10), 1.0f), 0.01f);
                const int first = static_cast<int>(std::floor(x0 + 0.01f)), length = static_cast<int>(dp(80));
                const auto move = [&](int pixel, bool down) {
                    run(std::format("native.injectMouse({}, {}, {})", pixel, y, down));
                    frames();
                };
                move(first, false);
                frames(2);
                for (int i = 0; i <= length; ++i) {
                    move(first + i, true);
                    run(std::format("assert(math.abs(s.v - {0} / {1}) < 1e-6, 'pixel {0} of {1}: ' .. s.v)", i,
                                    length));
                }
                move(first, false);
                m_h.click("root", static_cast<float>(first + length * 3 / 10), y);
                run("assert(math.abs(s.v - 0.3) < 1e-6, 'a click: ' .. s.v)");
            }
        }
    }
    run(R"(window.zoom = 1; theme { design = "material" })");
    frames();
}

// `format` as a function: the label's text, asked for while the label shows only; an error is reported and the unset
// format shows.
TEST_F(InputsTest, SliderFormatTakesAFunction) {
    for (const char* design : {"material", "fluent"}) {
        run(std::format(R"(
            theme {{ design = "{}" }}
            root = nil; collectgarbage()
            s = state {{ v = 65 }}
            asked = {{}}
            root = Probe {{ Slider {{ id = "slider", value = bind(s, "v"), max = 100, stepSize = 1, width = 300,
                                   format = function(v)
                                       asked[#asked + 1] = ("%d:%02d"):format(v // 60, v % 60)
                                       return asked[#asked]
                                   end }} }})",
                        design));
        frames(2);
        run("assert(#asked == 0)"); // no label shows
        const ImVec2 at{(probe().min().x + probe().max().x) * 0.5f, (probe().min().y + probe().max().y) * 0.5f};
        const auto labelVertices = [] {
            return ImGui::GetForegroundDrawList(ImGui::GetMainViewport())->VtxBuffer.Size;
        };
        pointer("mouse", at.x, at.y, false);
        EXPECT_EQ(labelVertices(), 0) << design;
        pointer("mouse", at.x, at.y, true);
        run("assert(s.v == 50 and #asked > 0 and asked[#asked] == '0:50', asked[#asked])");
        EXPECT_GT(labelVertices(), 0) << design;
        run("slider.format = function() error('boom') end"); // reported; the label is still there
        frames(2);
        EXPECT_GT(labelVertices(), 0) << design;
        ASSERT_FALSE(luaui::errors().empty());
        EXPECT_NE(luaui::errors().front().find("boom"), std::string::npos);
        luaui::clearErrors();
        pointer("mouse", at.x, at.y, false);
    }
    run(R"(theme { design = "material" })");
    frames();
}

// A drag ended by the app (the slider disabled or hidden under the finger) is released too; hidden, once it shows again.
TEST_F(InputsTest, SliderInterruptedDragIsReleased) {
    run(R"(
        s = state { v = 0, on = true, shown = true }
        released = {}
        root = Column { Probe { id = "probe", Slider { value = bind(s, "v"), max = 10, stepSize = 1, width = 300,
                    enabled = function() return s.on end, visible = function() return s.shown end,
                    onReleased = function(_, v) released[#released + 1] = v end } } })");
    frames(2);
    const Probe& slider = *m_h.instance<Probe>("probe");
    const ImVec2 a = slider.min(), b = slider.max();
    ImGuiIO& io = ImGui::GetIO();
    const auto press = [&] {
        io.AddMousePosEvent(a.x + 10.0f, (a.y + b.y) * 0.5f);
        frames();
        io.AddMouseButtonEvent(0, true);
        frames(2);
        io.AddMousePosEvent(b.x - 1.0f, (a.y + b.y) * 0.5f);
        frames(2);
        run("assert(s.v == 10 and #released == 0)");
    };
    const auto lift = [&] {
        io.AddMouseButtonEvent(0, false);
        frames(2);
    };
    press();
    run("s.on = false");
    frames(2);
    run("assert(#released == 1 and released[1] == 10, #released)");
    lift();
    run("assert(#released == 1); s.on = true; s.v = 0; released = {}");
    frames(2);

    press();
    run("s.shown = false");
    frames(3);
    lift();
    run("s.shown = true");
    frames(3);
    run("assert(#released == 1 and released[1] == 10, #released)");
}

TEST_F(InputsTest, SliderKeepsExactFractionalValues) {
    run(R"(
        s = state { v = 0.1 }
        root = Probe { Slider { id = "slider", value = bind(s, "v"), min = 0, max = 1, stepSize = 0.1, width = 300 } })");
    frames(2);
    // Rendering doesn't write the value back: the bound 0.1 stays the double 0.1 (not the float 0.10000000149).
    run(R"(assert(s.v == 0.1, string.format("%.17g", s.v)))");
    EXPECT_EQ(m_h.instance<Slider>("slider")->value(), 0.1);

    // A stepped value is vmin + k * step without binary noise: 3 steps of 0.1 are 0.3.
    const ImVec2 a = probe().min(), b = probe().max();
    const float x0 = a.x + 10.0f, x1 = b.x - 10.0f; // the track runs between the handle radii (10 dp)
    click(x0 + 0.3f * (x1 - x0), (a.y + b.y) * 0.5f);
    run(R"(assert(s.v == 0.3, string.format("%.17g", s.v)))");
}

TEST_F(InputsTest, SliderReleasedOnlyAfterAChange) {
    run(R"(
        s = state { v = 2 }
        moved, released = 0, 0
        root = Probe { Slider { value = bind(s, "v"), min = 0, max = 10, stepSize = 1, width = 300,
                                onValueChanged = function() moved = moved + 1 end,
                                onReleased = function(_, v) released = released + 1; last = v end } })");
    frames(2);
    const ImVec2 a = probe().min(), b = probe().max();
    const float x0 = a.x + 10.0f, x1 = b.x - 10.0f, y = (a.y + b.y) * 0.5f;
    click(x0 + 0.2f * (x1 - x0), y); // on the current value: nothing changes
    run(R"(assert(moved == 0 and released == 0, moved .. " " .. released))");
    click(x0 + 0.7f * (x1 - x0), y);
    run(R"(assert(moved == 1 and released == 1 and last == 7 and s.v == 7, moved .. " " .. released))");
}

// A stepped value stays on its steps at the end of the range: range 1, step 0.4 ends at 0.8 (it clamped 1.2 to 1).
TEST_F(InputsTest, SliderStepsStopAtTheLastWholeStep) {
    run(R"(
        s = state { v = 0 }
        root = Probe { Slider { value = bind(s, "v"), min = 0, max = 1, stepSize = 0.4, width = 300 } })");
    frames(2);
    const ImVec2 a = probe().min(), b = probe().max();
    click(b.x - 1.0f, (a.y + b.y) * 0.5f);
    run(R"(assert(s.v == 0.8, string.format("%.17g", s.v)))");
}

// A range that isn't finite can't place the thumb: it is empty, and a click leaves the value alone (it wrote NaN or
// an infinity). A step that isn't finite is continuous (it wrote NaN).
TEST_F(InputsTest, SliderWithANonFiniteRangeOrStepWritesNoNaN) {
    for (const char* range : {"min = -math.huge, max = 1", "min = 0, max = math.huge", "min = 0 / 0, max = 1",
                              "min = 0, max = 0 / 0", "min = -1e308, max = 1e308"}) {
        run(std::string{"s = state { v = 0.5 }; root = Probe { Slider { value = bind(s, 'v'), width = 300, "} +
            range + " } }");
        frames(2);
        const ImVec2 a = probe().min(), b = probe().max();
        click(a.x + 0.7f * (b.x - a.x), (a.y + b.y) * 0.5f);
        EXPECT_EQ(m_h.run("assert(s.v == 0.5, tostring(s.v))"), "") << range;
    }
    for (const char* step : {"math.huge", "0 / 0", "-math.huge"}) {
        run(std::string{"s = state { v = 0 }; root = Probe { Slider { value = bind(s, 'v'), width = 300, "} +
            "min = 0, max = 10, stepSize = " + step + " } }");
        frames(2);
        const ImVec2 a = probe().min(), b = probe().max();
        const float x0 = a.x + 10.0f, x1 = b.x - 10.0f; // the track runs between the handle radii (10 dp)
        click(x0 + 0.7f * (x1 - x0), (a.y + b.y) * 0.5f);
        EXPECT_EQ(m_h.run("assert(math.abs(s.v - 7) < 0.1, tostring(s.v))"), "") << step;
    }
    EXPECT_TRUE(luaui::errors().empty());
}

TEST_F(InputsTest, SliderRecoversFromANaNValue) {
    // A NaN value made animate() store a value that never converged: a frame was requested every frame.
    run(R"(
        s = state { v = 0 / 0 }
        root = Probe { Slider { value = bind(s, "v"), width = 300 } })");
    frames(5);
    EXPECT_EQ(secondsUntilFrame(), __builtin_inf()); // nothing left to animate
    run("s.v = 0.5");
    frames(60); // 1 s at the harness's 60 fps: the handle settles
    EXPECT_EQ(secondsUntilFrame(), __builtin_inf());
    EXPECT_TRUE(luaui::errors().empty());
}

// ------------------------------------------------------------------ SpinBox

TEST_F(InputsTest, SpinBoxPropsAndDefaults) {
    run(R"(root = Probe { SpinBox { id = "spin" }, SpinBox { id = "set", value = 3, min = 1, max = 5, stepSize = 2,
                                                        decimals = 2.9, label = "Count", variant = "outlined" } })");
    frames();
    SpinBox* spin = m_h.instance<SpinBox>("spin");
    EXPECT_DOUBLE_EQ(spin->value(), 0.0);
    EXPECT_DOUBLE_EQ(spin->min(), -1e9);
    EXPECT_DOUBLE_EQ(spin->max(), 1e9);
    EXPECT_DOUBLE_EQ(spin->stepSize(), 1.0);
    EXPECT_EQ(spin->decimals(), 0);
    EXPECT_EQ(spin->label(), "");
    EXPECT_EQ(spin->variant(), FieldVariant::Filled);
    SpinBox* set = m_h.instance<SpinBox>("set");
    EXPECT_DOUBLE_EQ(set->value(), 3.0);
    EXPECT_DOUBLE_EQ(set->min(), 1.0);
    EXPECT_DOUBLE_EQ(set->max(), 5.0);
    EXPECT_DOUBLE_EQ(set->stepSize(), 2.0);
    EXPECT_EQ(set->decimals(), 2); // truncated, like static_cast<int>
    EXPECT_EQ(set->label(), "Count");
    EXPECT_EQ(set->variant(), FieldVariant::Outlined);
}

// decimals is clamped to 0..15: the widget formats with "%.<decimals>f".
TEST_F(InputsTest, SpinBoxDecimalsAreClamped) {
    run("root = Probe { SpinBox { value = 1, decimals = 1e9 } }");
    frames(2);
    run("root = Probe { SpinBox { value = 1, decimals = -5 } }");
    frames(2);
    EXPECT_TRUE(luaui::errors().empty());
}

TEST_F(InputsTest, SpinBoxIncrementWritesBackAndEmitsValueChanged) {
    run(R"(
        s = state { v = 4 }
        got = nil
        root = Probe { SpinBox { value = bind(s, "v"), max = 5, onValueChanged = function(_, v) got = v end } })");
    frames(2);
    const ImVec2 a = probe().min(), b = probe().max();
    EXPECT_NEAR(b.x - a.x, 200.0f, 1.0f); // default width
    // The increment button: 48 dp square, 2 dp from the right edge, vertically centered.
    click(b.x - 2.0f - 24.0f, a.y + 28.0f);
    run(R"(assert(s.v == 5 and math.type(s.v) == "integer", tostring(s.v)))");
    run(R"(assert(got == 5, tostring(got)))");
    // At `max` the increment button is disabled.
    click(b.x - 2.0f - 24.0f, a.y + 28.0f);
    run(R"(assert(s.v == 5, tostring(s.v)))");
}

TEST_F(InputsTest, SpinBoxWithMinAboveMaxDoesntClamp) {
    // min > max is an empty range: std::clamp(v, 5, 1) was undefined behaviour.
    run(R"(
        s = state { v = 3 }
        root = Probe { SpinBox { value = bind(s, "v"), min = 5, max = 1 } })");
    frames(2);
    const ImVec2 a = probe().min();
    click(a.x + 40.0f, a.y + 28.0f); // into the number, which selects it all
    ImGui::GetIO().AddInputCharacter('7');
    frames(2);
    run(R"(ui.native.injectKey("Enter", true); ui.native.injectKey("Enter", false))"); // the number is read now
    frames(3);
    run(R"(assert(s.v == 7, tostring(s.v)))");
}

// The number a spin box shows follows its value and its decimals, each box its own (the text of the boxes not being
// edited is formatted into one buffer they share): copied from the field, as the editing begins.
TEST_F(InputsTest, SpinBoxShowsANewValueAndNewDecimals) {
    run(R"(
        s = state { a = 2.5, b = 7.25, d = 2 }
        root = Column { SpinBox { id = "a", value = bind(s, "a"), decimals = function() return s.d end },
                        SpinBox { id = "b", value = bind(s, "b"), decimals = function() return s.d end } })");
    frames(2);
    const auto shown = [&](std::string_view id) {
        run(std::format("local r = ui.rectOf('{}'); x, y = r.x + 40, r.y + 28", id));
        for (const char* down : {"true", "false"}) {
            run(std::format("ui.native.injectMouse(x, y, {})", down));
            frames(3);
        }
        for (const char* k : {"A", "C"})
            for (const char* down : {"true", "false"}) {
                run(std::format("ui.native.injectKey('{}', {}, true)", k, down));
                frames(2);
            }
        std::string text = test::HeadlessFrame::clipboardText();
        for (const char* down : {"true", "false"}) { // the text it began with put back, and read: the same value
            run(std::format("ui.native.injectKey('Escape', {})", down));
            frames(2);
        }
        return text;
    };
    EXPECT_EQ(shown("a"), "2.50");
    EXPECT_EQ(shown("b"), "7.25");
    run("s.a = 3.3; s.b = 9.04; s.d = 1");
    frames(2);
    EXPECT_EQ(shown("a"), "3.3");
    EXPECT_EQ(shown("b"), "9.0");
    run("s.d = 0; s.a = 12");
    frames(2);
    EXPECT_EQ(shown("a"), "12");
    run(R"(assert(s.a == 12, tostring(s.a)))");
    EXPECT_TRUE(luaui::errors().empty());
}

// ------------------------------------------------------------------ TextField / TextArea

TEST_F(InputsTest, TextFieldPropsAndDefaults) {
    run(R"(root = Probe { TextField { id = "plain" },
                         TextField { id = "set", text = "x", label = "L", placeholderText = "P", icon = "search",
                                     trailingIcon = "clear", supportingText = "S", variant = "outlined",
                                     password = true, readOnly = true, error = true } })");
    frames();
    TextField* plain = m_h.instance<TextField>("plain");
    EXPECT_EQ(plain->text(), "");
    EXPECT_EQ(plain->variant(), FieldVariant::Filled);
    EXPECT_FALSE(plain->password());
    EXPECT_FALSE(plain->readOnly());
    EXPECT_FALSE(plain->error());
    EXPECT_FALSE(plain->multiline());
    TextField* set = m_h.instance<TextField>("set");
    EXPECT_EQ(set->text(), "x");
    EXPECT_EQ(set->label(), "L");
    EXPECT_EQ(set->placeholderText(), "P");
    EXPECT_EQ(set->icon(), "search");
    EXPECT_EQ(set->trailingIcon(), "clear");
    EXPECT_EQ(set->supportingText(), "S");
    EXPECT_EQ(set->variant(), FieldVariant::Outlined);
    EXPECT_TRUE(set->password());
    EXPECT_TRUE(set->readOnly());
    EXPECT_TRUE(set->error());
    EXPECT_TRUE(luaui::errors().empty());
}

// ImGui's input shows a text up to a NUL character, and an edit wrote that over the rest: `text` is cut there when it
// is set, and the script is told. Found by the audit of December 2026.
TEST_F(InputsTest, ATextWithANulCharacterIsCutThereAndReported) {
    run(R"(root = Probe { Column { TextField { id = "field", text = "first\0second" }, TextArea { id = "area" } } })");
    frames();
    EXPECT_EQ(m_h.instance<TextField>("field")->text(), "first");
    EXPECT_TRUE(std::ranges::any_of(luaui::errors(), [](const std::string& e) { return e.contains("NUL character"); }));
    run(R"(area.text = "a\0b")"); // the table keeps what the script wrote; the instance, what the field shows
    frames();
    EXPECT_EQ(m_h.instance<TextArea>("area")->text(), "a");
}

// A variant is one of the FieldVariant names: a typo is reported with the names, and the field keeps its variant.
TEST_F(InputsTest, TextFieldReportsAnUnknownVariant) {
    run(R"(root = Probe { TextField { id = "f", variant = "outlined" } })");
    frames();
    run(R"(f.variant = "outline")");
    frames();
    EXPECT_EQ(m_h.instance<TextField>("f")->variant(), FieldVariant::Outlined);
    ASSERT_EQ(luaui::errors().size(), 1u);
    EXPECT_NE(luaui::errors()[0].find(
                  R"(TextField.variant: FieldVariant ('filled'|'outlined') expected, got string "outline")"),
              std::string::npos)
        << luaui::errors()[0];
}

// labelPosition is "top" (default) or "side", on every labeled field; another name is reported, and the field keeps
// its position. `horizontal` is no prop of a field.
TEST_F(InputsTest, FieldsTakeALabelPosition) {
    run(R"(root = Probe { Column { TextField { id = "f" }, SpinBox { id = "n", labelPosition = "side" },
                                   ComboBox { id = "c", labelPosition = "side" } } })");
    frames();
    EXPECT_EQ(m_h.instance<TextField>("f")->labelPosition(), LabelPosition::Top);
    EXPECT_EQ(m_h.instance<SpinBox>("n")->labelPosition(), LabelPosition::Side);
    EXPECT_EQ(m_h.instance<ComboBox>("c")->labelPosition(), LabelPosition::Side);
    run(R"(f.labelPosition = "side"; assert(f.labelPosition == "side", tostring(f.labelPosition)))");
    frames();
    EXPECT_EQ(m_h.instance<TextField>("f")->labelPosition(), LabelPosition::Side);
    EXPECT_TRUE(luaui::errors().empty());
    for (const char* type :
         {"TextField", "TextArea", "SpinBox", "ComboBox", "ColorPicker", "DatePicker", "TimePicker"}) {
        EXPECT_NE(m_h.types().find(type)->findProperty("labelPosition"), nullptr) << type;
        EXPECT_EQ(m_h.types().find(type)->findProperty("horizontal"), nullptr) << type;
    }
    run(R"(f.labelPosition = "left")");
    frames();
    EXPECT_EQ(m_h.instance<TextField>("f")->labelPosition(), LabelPosition::Side);
    ASSERT_EQ(luaui::errors().size(), 1u);
    EXPECT_NE(luaui::errors()[0].find(
                  R"(TextField.labelPosition: LabelPosition ('top'|'side') expected, got string "left")"),
              std::string::npos)
        << luaui::errors()[0];
}

TEST_F(InputsTest, TextFieldTypingWritesBackAndEmitsChangedAndAccepted) {
    run(R"(
        s = state { t = "" }
        log = {}
        root = Probe { TextField { text = bind(s, "t"), width = 300,
                                   onTextChanged = function(_, t) log[#log + 1] = "changed " .. t end,
                                   onAccepted = function(_, t) log[#log + 1] = "accepted " .. t end } })");
    frames(2);
    const ImVec2 a = probe().min(), b = probe().max();
    click((a.x + b.x) * 0.5f, (a.y + b.y) * 0.5f);
    ImGui::GetIO().AddInputCharacter('h');
    ImGui::GetIO().AddInputCharacter('i');
    frames(3);
    run(R"(assert(s.t == "hi", s.t))");
    run(R"(assert(log[#log] == "changed hi", tostring(log[#log])))");
    run(R"(assert(#log == 1, table.concat(log, ",")))"); // both characters arrived in one frame: one call
    run(R"(ui.native.injectKey("Enter", true); ui.native.injectKey("Enter", false))");
    frames(3);
    run(R"(assert(log[#log] == "accepted hi", tostring(log[#log])))");
}

TEST_F(InputsTest, TextFieldTrailingIconEmitsTrailingClicked) {
    run(R"(
        clicks = 0
        root = Probe { TextField { trailingIcon = "clear", width = 300,
                                   onTrailingClicked = function() clicks = clicks + 1 end } })");
    frames(2);
    const ImVec2 a = probe().min(), b = probe().max();
    click(b.x - 2.0f - 24.0f, (a.y + b.y) * 0.5f);
    run(R"(assert(clicks == 1, clicks))");
}

TEST_F(InputsTest, TextFieldClickInTheContainerFocusesTheInput) {
    run(R"(
        s = state { t = "" }
        root = Probe { TextField { text = bind(s, "t"), width = 300 } })");
    frames(2);
    const ImVec2 a = probe().min();
    // Below the input row (about 20-36 dp of the 56 dp container, without a label), inside the container.
    click(a.x + 150.0f, a.y + 50.0f);
    frames();
    ImGui::GetIO().AddInputCharacter('o');
    ImGui::GetIO().AddInputCharacter('k');
    frames(3);
    run(R"(assert(s.t == "ok", s.t))");
}

TEST_F(InputsTest, TextAreaIsAMultilineTextField) {
    run(R"(
        s = state { t = "first" }
        root = Probe { TextArea { id = "area", text = bind(s, "t"), label = "Notes" } })");
    frames(2);
    TextArea* area = m_h.instance<TextArea>("area");
    ASSERT_NE(area, nullptr);
    EXPECT_TRUE(area->multiline());
    EXPECT_EQ(area->text(), "first");
    EXPECT_EQ(area->label(), "Notes");
    EXPECT_EQ(m_h.instance<TextField>("area"), area); // a TextField too
    EXPECT_NEAR(probe().max().y - probe().min().y, 120.0f, 1.0f); // the multi-line default height
    run(R"(s.t = "second")");
    frames();
    EXPECT_EQ(area->text(), "second");
}

// A TextArea doesn't have the single-line members, which would do nothing on it: the editor doesn't offer them.
TEST_F(InputsTest, TextAreaHasNoSingleLineMembers) {
    const TypeInfo& field = *m_h.types().find("TextField");
    const TypeInfo& area = *m_h.types().find("TextArea");
    for (const char* name : {"placeholderText", "imeAction", "arrowKeys"}) {
        EXPECT_NE(field.findProperty(name), nullptr) << name;
        EXPECT_EQ(area.findProperty(name), nullptr) << name;
    }
    for (const std::string signal : {"onAccepted", "onArrowPressed"}) {
        EXPECT_TRUE(std::ranges::contains(field.signals(), signal)) << signal;
        EXPECT_FALSE(std::ranges::contains(area.signals(), signal)) << signal;
    }
    for (const char* name : {"text", "label", "password", "inputType", "labelPosition"})
        EXPECT_NE(area.findProperty(name), nullptr) << name;
    EXPECT_TRUE(std::ranges::contains(area.signals(), std::string{"onTextChanged"}));
    EXPECT_TRUE(area.fillsWidth(nullptr));
}

// A TextArea wraps its long lines unless `wrap` is false; a single-line field has no `wrap`. A value that isn't a
// boolean goes as any boolean prop's does (readOnly's).
TEST_F(InputsTest, TextAreaWrapsUnlessWrapIsFalse) {
    run(R"(root = Probe { Column { TextArea { id = "a" }, TextArea { id = "b", wrap = false } } })");
    frames();
    EXPECT_TRUE(m_h.instance<TextArea>("a")->wrap());
    EXPECT_FALSE(m_h.instance<TextArea>("b")->wrap());
    EXPECT_EQ(m_h.types().find("TextField")->findProperty("wrap"), nullptr);
    run(R"(a.wrap = false; b.wrap = true; assert(a.wrap == false and b.wrap == true))");
    frames();
    EXPECT_FALSE(m_h.instance<TextArea>("a")->wrap());
    EXPECT_TRUE(m_h.instance<TextArea>("b")->wrap());
    EXPECT_TRUE(luaui::errors().empty());
    run(R"(a.readOnly = "no")");
    frames();
    const std::size_t readOnlyErrors = luaui::errors().size();
    run(R"(a.wrap = "no")");
    frames();
    EXPECT_EQ(m_h.instance<TextArea>("a")->wrap(), m_h.instance<TextArea>("a")->readOnly());
    EXPECT_EQ(luaui::errors().size(), readOnlyErrors * 2);
}

TEST_F(InputsTest, TextFieldFocusTakesTypingAndSelectsTheText) {
    run(R"(
        s = state { t = "old" }
        root = Probe { Button { "first" }, TextField { id = "f", text = bind(s, "t") } })");
    frames(2);
    ImGui::GetIO().AddInputCharacter('x');
    frames();
    run(R"(assert(s.t == "old"))"); // not focused: nothing typed
    run("f:focus()");
    frames(3);
    EXPECT_TRUE(ImGui::IsAnyItemActive());
    ImGui::GetIO().AddInputCharacter('n');
    frames(2);
    run(R"(assert(s.t == "n", s.t))"); // the text was selected: replaced
}

TEST_F(InputsTest, TextFieldFocusShowsATextSetWhileItIsEdited) {
    run(R"(
        s = state { t = "" }
        root = Probe { TextField { id = "f", text = bind(s, "t") } }
        )");
    frames(2);
    run("f:focus()");
    frames(3);
    ImGui::GetIO().AddInputCharactersUTF8("chrome");
    frames(2);
    run(R"(assert(s.t == "chrome", s.t); s.t = ""; f:focus())");
    frames(2);
    ImGui::GetIO().AddInputCharacter('e');
    frames(2);
    run(R"(assert(s.t == "e", s.t))"); // not "chromee"
}

// A handler that rewrites the text while it is typed: the field shows the script's text at once, the caret where it
// was, and doesn't hand its own back as an edit on every frame after.
TEST_F(InputsTest, TextFieldShowsATextTheScriptSetsWhileItIsEdited) {
    run(R"(
        changes = 0
        root = Probe { TextField { id = "f", onTextChanged = function(self, t)
            changes = changes + 1
            self.text = t:upper()
        end } })");
    frames(2);
    run("f:focus()");
    frames(3);
    ImGuiIO& io = ImGui::GetIO();
    io.AddInputCharactersUTF8("ab");
    frames(5);
    run(R"(assert(f.text == "AB", f.text); assert(changes == 1, changes))"); // not again on every idle frame
    io.AddKeyEvent(ImGuiKey_LeftArrow, true);
    frames();
    io.AddKeyEvent(ImGuiKey_LeftArrow, false);
    frames();
    io.AddInputCharacter('x');
    frames(5);
    run(R"(assert(f.text == "AXB", f.text); assert(changes == 2, changes))"); // ImGui's copy is the script's
    EXPECT_EQ(m_h.instance<TextField>("f")->text(), "AXB");
    EXPECT_TRUE(ImGui::IsAnyItemActive()); // still being edited
}

TEST_F(InputsTest, TextFieldArrowKeysGoToTheHandlerAndLeaveTheCaretAndTheFocus) {
    run(R"(
        s = state { t = "" }
        got = {}
        root = Probe { Button { "above" },
                       TextField { id = "f", text = bind(s, "t"), arrowKeys = true,
                                   onArrowPressed = function(_, d) got[#got + 1] = d end },
                       Button { "below" } })");
    frames(2);
    run("f:focus()");
    frames(3);
    ImGuiIO& io = ImGui::GetIO();
    const auto press = [&](std::initializer_list<ImGuiKey> keys) {
        for (const ImGuiKey k : keys)
            io.AddKeyEvent(k, true);
        frames();
        for (const ImGuiKey k : keys)
            io.AddKeyEvent(k, false);
        frames();
    };
    io.AddInputCharactersUTF8("ab");
    frames(2);
    for (const ImGuiKey k : {ImGuiKey_LeftArrow, ImGuiKey_RightArrow, ImGuiKey_LeftArrow, ImGuiKey_DownArrow,
                             ImGuiKey_UpArrow})
        press({k});
    run(R"(assert(table.concat(got, " ") == "left right left down up", table.concat(got, " ")))");
    io.AddInputCharacter('c');
    frames(2);
    run(R"(assert(s.t == "abc", s.t))"); // still focused, the caret still at the end
    press({ImGuiMod_Ctrl, ImGuiKey_LeftArrow}); // a word back: the caret's
    io.AddInputCharacter('x');
    frames(2);
    run(R"(assert(s.t == "xabc", s.t); assert(#got == 5, #got))");
}

TEST_F(InputsTest, TextFieldEscapeEndsTheEditingAndTells) {
    run(R"(
        s = state { t = "before" }
        canceled, shortcuts = 0, 0
        root = Column { Probe { TextField { id = "f", text = bind(s, "t"),
                                            onCanceled = function() canceled = canceled + 1 end } },
                        Shortcut { "Escape", onActivated = function() shortcuts = shortcuts + 1 end } })");
    frames(2);
    run("f:focus()");
    frames(3);
    ImGuiIO& io = ImGui::GetIO();
    io.AddInputCharactersUTF8("x");
    frames(2);
    run(R"(assert(s.t == "x", s.t))");
    const auto escape = [&] {
        io.AddKeyEvent(ImGuiKey_Escape, true);
        frames();
        io.AddKeyEvent(ImGuiKey_Escape, false);
        frames(2);
    };
    escape();
    run(R"(assert(s.t == "before", s.t); assert(canceled == 1 and shortcuts == 0, canceled .. " " .. shortcuts))");
    escape(); // not edited any more: the app's
    run(R"(assert(canceled == 1 and shortcuts == 1, canceled .. " " .. shortcuts))");
}

TEST_F(InputsTest, TextFieldArrowKeysStayTheCaretsByDefault) {
    run(R"(
        s = state { t = "" }
        n = 0
        root = Probe { TextField { id = "f", text = bind(s, "t"), onArrowPressed = function() n = n + 1 end } })");
    frames(2);
    run("f:focus()");
    frames(3);
    ImGuiIO& io = ImGui::GetIO();
    io.AddInputCharactersUTF8("ab");
    frames(2);
    io.AddKeyEvent(ImGuiKey_LeftArrow, true);
    frames();
    io.AddKeyEvent(ImGuiKey_LeftArrow, false);
    frames();
    io.AddInputCharacter('x');
    frames(2);
    run(R"(assert(s.t == "axb" and n == 0, s.t))");
}

// ------------------------------------------------------------------ ComboBox

TEST_F(InputsTest, ComboBoxPropsAndDefaults) {
    run(R"(root = Probe { ComboBox { id = "plain" },
                         ComboBox { id = "set", options = { "a", { "B", value = 2, icon = "home" } }, value = 2,
                                    label = "L", icon = "search", supportingText = "S", variant = "outlined",
                                    error = true } })");
    frames();
    ComboBox* plain = m_h.instance<ComboBox>("plain");
    EXPECT_TRUE(plain->options().empty());
    EXPECT_FALSE(plain->value().has_value());
    EXPECT_EQ(plain->variant(), FieldVariant::Filled);
    EXPECT_FALSE(plain->error());
    ComboBox* set = m_h.instance<ComboBox>("set");
    ASSERT_EQ(set->options().size(), 2u);
    EXPECT_EQ(set->options()[0], (ChoiceOption{.text = "a", .value = {std::string{"a"}}, .icon = ""}));
    EXPECT_EQ(set->options()[1], (ChoiceOption{.text = "B", .value = {std::int64_t{2}}, .icon = "home"}));
    EXPECT_EQ(set->value(), ChoiceValue{std::int64_t{2}});
    EXPECT_EQ(set->label(), "L");
    EXPECT_EQ(set->icon(), "search");
    EXPECT_EQ(set->supportingText(), "S");
    EXPECT_EQ(set->variant(), FieldVariant::Outlined);
    EXPECT_TRUE(set->error());
    EXPECT_TRUE(luaui::errors().empty());
}

TEST_F(InputsTest, ComboBoxPickingAnItemWritesBackAndEmitsValueChanged) {
    run(R"(
        s = state { size = "s" }
        got = nil
        root = Probe { ComboBox { options = { { "Small", value = "s" }, { "Medium", value = "m" }, "Large" },
                                  value = bind(s, "size"),
                                  onValueChanged = function(self, v) got = v .. " " .. tostring(s.size) end } })");
    frames(2);
    const ImVec2 a = probe().min(), b = probe().max();
    click((a.x + b.x) * 0.5f, (a.y + b.y) * 0.5f); // opens the menu
    frames(3);                                     // laid out hidden on its first frame
    // Menu items are 48 dp tall below the field, after a small gap and 8 dp of padding: the second one.
    click(a.x + 40.0f, b.y + 84.0f);
    run(R"(assert(s.size == "m", tostring(s.size)))");
    run(R"(assert(got == "m m", tostring(got)))");
}

// A handler that replaces the options (empty here) while the menu is open doesn't break the pick or the next frame.
TEST_F(InputsTest, ComboBoxHandlerMayReplaceTheOptions) {
    run(R"(
        s = state { v = "a" }
        got = nil
        root = Probe { ComboBox { options = { "a", "b", "c" }, value = bind(s, "v"),
                                  onValueChanged = function(self, v)
                                      got = v
                                      self.options = {}
                                  end } })");
    frames(2);
    const ImVec2 a = probe().min(), b = probe().max();
    click((a.x + b.x) * 0.5f, (a.y + b.y) * 0.5f); // opens the menu
    frames(3);
    click(a.x + 40.0f, b.y + 84.0f); // the second item
    run(R"(assert(got == "b", tostring(got)))");
    frames(2); // the empty options render
    EXPECT_TRUE(luaui::errors().empty());
}

// ------------------------------------------------------------------ ColorPicker

TEST_F(InputsTest, ColorPickerPropsAndDefaults) {
    run(R"(
        s = state { c = "#336699" }
        root = Probe { ColorPicker { id = "plain" }, ColorPicker { id = "set", color = bind(s, "c"), label = "Seed",
                                                                  alpha = true } })");
    frames();
    ColorPicker* plain = m_h.instance<ColorPicker>("plain");
    EXPECT_FALSE(plain->color().has_value()); // shown as white
    EXPECT_FALSE(plain->alpha());
    ColorPicker* set = m_h.instance<ColorPicker>("set");
    ASSERT_TRUE(set->color().has_value());
    EXPECT_EQ(toHex(*set->color()), "#336699");
    EXPECT_EQ(set->label(), "Seed");
    EXPECT_TRUE(set->alpha());
}

TEST_F(InputsTest, ColorPickerPickingWritesBackHexAndEmitsColorChanged) {
    run(R"(
        s = state { c = "#FFFFFF" }
        got = nil
        root = Probe { ColorPicker { color = bind(s, "c"), onColorChanged = function(_, hex) got = hex; calls = (calls or 0) + 1 end } })");
    frames(2);
    const ImVec2 a = probe().min(), b = probe().max();
    click((a.x + b.x) * 0.5f, (a.y + b.y) * 0.5f); // opens the picker
    frames(3);
    // The saturation/value square starts 16 dp inside the popup, which opens 4 dp below the field.
    click(a.x + 16.0f + 100.0f, b.y + 4.0f + 16.0f + 100.0f);
    run(R"(assert(type(s.c) == "string" and s.c:match("^#%x%x%x%x%x%x$") and s.c ~= "#FFFFFF", tostring(s.c)))");
    run(R"(assert(got == s.c, tostring(got)))");
    run(R"(assert(calls == 1, calls))"); // once per pick
}

// imlui's picker (widgets::colorPicker): a press on the square picks the saturation (across) and the value (down) in
// the hue, and a drag goes on picking, clamped to the square, by the mouse or a finger. Through black and back the
// hue is the one picked, not black's (none: red).
TEST_F(InputsTest, ColorPickerSquarePicksByAPressAndADrag) {
    for (const std::string_view kind : {"mouse", "touch"}) {
        SCOPED_TRACE(kind);
        run(R"(
            s = state { c = "#3366CC" }
            calls = 0
            root = Probe { ColorPicker { color = bind(s, "c"), onColorChanged = function() calls = calls + 1 end } })");
        const ImVec2 o = openColorPicker();
        const widgets::ColorPickerLayout l = widgets::colorPickerLayout(dp(240), false);
        const ImVec2 middle{o.x + l.square * 0.5f, o.y + l.square * 0.5f};
        drag(kind, middle, {o.x + l.square + 30.0f, o.y - 30.0f}); // past the top right: clamped to it
        run(R"(assert(s.c == "#0055FF", s.c))");                   // the hue (220°) at its fullest
        drag(kind, {o.x + l.square - 2.0f, o.y + 2.0f}, {o.x - 30.0f, o.y + l.square + 30.0f});
        run(R"(assert(s.c == "#000000", s.c))");
        drag(kind, {o.x + 2.0f, o.y + l.square - 2.0f}, {o.x + l.square, o.y});
        run(R"(assert(s.c == "#0055FF", s.c))"); // black's hue was the one picked
        run("assert(calls > 2, calls)");
        // Let go, the pointer moving over the square changes nothing.
        run("calls = 0");
        pointer(kind, middle.x, middle.y, false);
        run(R"(assert(s.c == "#0055FF" and calls == 0, s.c))");
        EXPECT_TRUE(luaui::errors().empty());
    }
}

// A finger dragged on the picker in a page that scrolls picks: the drag is the picker's, not the scroll view's under
// its popup (which took it and scrolled the page, the color left as it was).
TEST_F(InputsTest, AFingerDragsThePickerInAPageThatScrolls) {
    run(R"(
        s = state { c = "#3366CC" }
        root = Probe { ScrollView { height = 400, ColorPicker { color = bind(s, "c") }, Spacer { height = 2000 } } })");
    frames(2);
    const ImVec2 a = probe().min();
    click(a.x + 60.0f, a.y + 20.0f); // the field, at the page's top
    frames(3);
    const ImGuiContext& g = *ImGui::GetCurrentContext();
    ASSERT_GT(g.OpenPopupStack.Size, 0) << "the picker didn't open";
    const ImVec2 o{g.OpenPopupStack.back().Window->Pos.x + dp(16), g.OpenPopupStack.back().Window->Pos.y + dp(16)};
    const widgets::ColorPickerLayout l = widgets::colorPickerLayout(dp(240), false);
    drag("touch", {o.x + l.square * 0.5f, o.y + l.square * 0.5f}, {o.x + l.square - 1.0f, o.y});
    run(R"(assert(s.c == "#0055FF", s.c))"); // the square's top right
    const float x = o.x + l.hueX + l.bar * 0.5f;
    drag("touch", {x, o.y + l.square * 0.5f}, {x, o.y - 20.0f}); // the hue bar, along the page's scroll
    run(R"(assert(s.c == "#FF0000", s.c))");
    EXPECT_EQ(g.OpenPopupStack.Size, 1); // the popup stayed where it was, open
}

// The hue bar: red at the top, round the hues to red at the bottom; the saturation and the value stay. ImGui takes
// the mouse at whole pixels.
TEST_F(InputsTest, ColorPickerHueBarPicksTheHue) {
    run(R"(
        s = state { c = "#3366CC" }
        root = Probe { ColorPicker { color = bind(s, "c") } })");
    const ImVec2 o = openColorPicker();
    const widgets::ColorPickerLayout l = widgets::colorPickerLayout(dp(240), false);
    const float x = o.x + l.hueX + l.bar * 0.5f;
    drag("mouse", {x, o.y + l.square * 0.25f}, {x, o.y - 20.0f}); // past the top: hue 0
    run(R"(assert(s.c == "#CC3333", s.c))");
    constexpr float down = 94.0f; // about half way: cyan
    drag("mouse", {x, o.y}, {x, o.y + down});
    Color picked{0, 0, 0, 1};
    ImGui::ColorConvertHSVtoRGB(down / (l.square - 1.0f), 0.75f, 0.8f, picked.r, picked.g, picked.b);
    run(std::format(R"(assert(s.c == "{}", s.c))", toHex(picked)));
    EXPECT_EQ(toHex(picked).substr(0, 3), "#33"); // cyan's red
}

// The alpha bar, with `alpha`: opaque at the top, clear at the bottom, the color kept.
TEST_F(InputsTest, ColorPickerAlphaBarPicksTheAlpha) {
    run(R"(
        s = state { c = "#3366CC" }
        root = Probe { ColorPicker { color = bind(s, "c"), alpha = true } })");
    const ImVec2 o = openColorPicker();
    const widgets::ColorPickerLayout l = widgets::colorPickerLayout(dp(240), true);
    EXPECT_LT(l.square, widgets::colorPickerLayout(dp(240), false).square); // room for the second bar
    const float x = o.x + l.alphaX + l.bar * 0.5f;
    drag("mouse", {x, o.y}, {x, o.y + l.square + 20.0f}); // past the bottom: clear
    run(R"(assert(s.c == "#3366CC00", s.c))");
    constexpr float down = 47.0f; // about a quarter of the way down
    drag("mouse", {x, o.y + l.square - 1.0f}, {x, o.y + down});
    const Color picked = parseHex("#3366CC")->withAlpha(1.0f - down / (l.square - 1.0f));
    run(std::format(R"(assert(s.c == "{}", s.c))", toHex(picked)));
}

// A color's place on the square picks that color again (within a pixel's step): the cursor's saturation and value
// are the color's.
TEST_F(InputsTest, ColorPickerPicksBackTheColorItShows) {
    run(R"(
        function near(a, b)
            for i = 2, 6, 2 do
                if math.abs(tonumber(a:sub(i, i + 1), 16) - tonumber(b:sub(i, i + 1), 16)) > 2 then return false end
            end
            return true
        end)");
    for (const std::string_view hex : {"#336699", "#C0FFEE", "#804020", "#FFFFFF"}) {
        SCOPED_TRACE(hex);
        run(std::format(R"(
            s = state {{ c = "{}" }}
            root = Probe {{ ColorPicker {{ color = bind(s, "c") }} }})",
                        hex));
        const ImVec2 o = openColorPicker();
        const widgets::ColorPickerLayout l = widgets::colorPickerLayout(dp(240), false);
        const Color c = *parseHex(hex);
        float h = 0, sat = 0, v = 0;
        ImGui::ColorConvertRGBtoHSV(c.r, c.g, c.b, h, sat, v);
        const ImVec2 at{o.x + std::round(sat * (l.square - 1.0f)), o.y + std::round((1.0f - v) * (l.square - 1.0f))};
        pointer("mouse", at.x, at.y, false);
        pointer("mouse", at.x, at.y, true);
        pointer("mouse", at.x, at.y, false);
        run(std::format(R"(assert(near(s.c, "{}"), s.c))", hex));
        click(1.0f, 1.0f); // closes the popup
        frames(3);
    }
}

TEST_F(InputsTest, ColorPickerWithoutAlphaKeepsHexInputOpaque) {
    run(R"(
        s = state { c = "#FFFFFF" }
        root = Probe { ColorPicker { color = bind(s, "c") } })");
    frames(2);
    const ImVec2 a = probe().min(), b = probe().max();
    click((a.x + b.x) * 0.5f, (a.y + b.y) * 0.5f); // opens the picker
    frames(3);
    // The popup opens 4 dp below the field with 16 dp of padding. The picker's square is 240 dp less the hue bar
    // (a frame height wide, plus the inner spacing), then a 4 dp gap and the 56 dp hex field.
    const ImGuiStyle& style = ImGui::GetStyle();
    const float square = 240.0f - (ImGui::GetFrameHeight() + style.ItemInnerSpacing.x);
    const float hexTop = b.y + 4.0f + 16.0f + square + style.ItemSpacing.y + 4.0f + style.ItemSpacing.y;
    click(a.x + 16.0f + 120.0f, hexTop + 28.0f);
    run(R"(ui.native.injectKey("A", true, true); ui.native.injectKey("A", false))");
    frames(3);
    for (const char ch : std::string_view{"#11223380"})
        ImGui::GetIO().AddInputCharacter(static_cast<unsigned>(ch));
    frames(3);
    run(R"(assert(s.c == "#112233", tostring(s.c)))");
}
