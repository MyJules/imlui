// Slider: the Material 3 slider, as a typed element.
export module imlui.ui.elements.slider;

import std;

import imgui;
import imlui.controls;
import imlui.skin;
import imlui.types.element;
import imlui.types.frame;
import imlui.types.lua_convert;
import imlui.types.lua_function;
import imlui.types.type_builder;

export namespace imlui {

/// A Material slider with a value label while dragging.
///
/// Props:   value = 0, min = 0, max = 1, stepSize = 0 (continuous), format = unset
/// Raw:     width
/// Signals: onReleased(self, value) (only when the value changed during the drag or click); onValueChanged(self, value)
///          while the user moves it
/// Two-way: value (written only when the user moves the slider: an untouched value keeps its exact double)
///
/// `format` is a printf format, or a function(value) that returns the label; it defaults to "%.0f" for stepSize >= 1,
/// else "%.2f"; an invalid format is reported once and replaced (Skin::slider).
class Slider final : public Element {
public:
    /// `format`: a printf format, or a function of the value that returns the label.
    using Format = std::optional<std::variant<std::string, LuaFunction>>;

    static void declare(TypeBuilder<Slider>& type);

    void render(Frame& frame) override;
    /// Its natural 200dp, a fixed width, or a fill of `maxWidth`; 44dp high.
    [[nodiscard]] std::optional<ImVec2> intrinsicSize(const Frame& frame, float maxWidth) override;

    [[nodiscard]] double value() const;
    void setValue(double value);
    [[nodiscard]] double min() const;
    void setMin(double min);
    [[nodiscard]] double max() const;
    void setMax(double max);
    [[nodiscard]] double stepSize() const;
    void setStepSize(double step);
    /// How the value label reads; unset picks a printf format from stepSize.
    [[nodiscard]] const Format& format() const;
    void setFormat(Format format);

private:
    double m_value = 0.0;
    double m_min = 0.0;
    double m_max = 1.0;
    double m_stepSize = 0.0;
    Format m_format;
    double m_pressValue = 0.0; ///< the value when the current drag or click started
    bool m_held = false;       ///< a drag or click started and its end wasn't told yet
};

} // namespace imlui

module :private;

namespace imlui {

void Slider::declare(TypeBuilder<Slider>& type) {
    type.doc("A slider for `value` (two-way) in `min`..`max`; a value label shows above the handle while you drag. "
             "`value` is written back only when the user moves the slider, so a bound `0.1` stays `0.1`.\n"
             "Natural size: fills the width (`width`, raw); 44dp high in Material, 32dp in Fluent, one row in a "
             "terminal.");
    type.fillsWidth(); // an unset width fills
    type.property("value", &Slider::value, &Slider::setValue)
        .doc("**Two-way.** The value (default 0). A stepped value is `min + k * stepSize` without binary noise, at "
             "most the last whole step in the range; with an integral `stepSize` it is an integer.")
        .property("min", &Slider::min, &Slider::setMin)
        .animatable(false)
        .doc("The low end of the range (default 0). An empty (`min >= max`) or non-finite range leaves `value` "
             "alone.")
        .property("max", &Slider::max, &Slider::setMax)
        .animatable(false)
        .doc("The high end of the range (default 1).")
        .property("stepSize", &Slider::stepSize, &Slider::setStepSize)
        .animatable(false)
        .doc("The step; `0` (default, or below, or not finite): continuous. Tick marks show with at "
             "most 40 steps, where they are at least 4dp apart.")
        .property("format", &Slider::format, &Slider::setFormat)
        .doc("The value label: a printf format with exactly one `%f`, `%e` or `%g` conversion (plus any `%%`), an "
             "invalid one reported once and replaced by `\"%.2f\"`; or `function(value) return text end`, called "
             "while the label shows (never a binding; an error is reported and the unset format shows). Unset: "
             "`\"%.0f\"` when `stepSize >= 1`, else `\"%.2f\"`.")
        .signal<double>("onReleased", {"value"})
        .doc("Called when the handle is released after the drag or click changed the value, with the final "
             "`value`. A drag that ends because the slider is disabled counts; one hidden while it is held tells "
             "when it shows again.");
}

void Slider::render(Frame& frame) {
    double v = m_value;
    ValueFormat format{m_stepSize >= 1.0 ? "%.0f" : "%.2f"};
    // A copy of what is given: a function that sets the slider's own `format` mustn't end the one that runs.
    const Format given = m_format;
    if (given) {
        if (const auto* text = std::get_if<std::string>(&*given))
            format.printf = text->c_str();
        else if (const LuaFunction& label = std::get<LuaFunction>(*given))
            format.text = [&label](double value) { return label.call<std::string>(value); };
    }
    const bool changed = skin().slider("##slider", &v, m_min, m_max, m_stepSize, frame.size("width"), format);
    if (ImGui::IsItemActivated()) {
        m_pressValue = m_value;
        m_held = true;
    }
    if (changed) {
        m_value = v;
        notify("value"); // onValueChanged(value)
    }
    // Not IsItemDeactivated(): a slider hidden while it is held isn't there on the frame ImGui lets go of it.
    if (m_held && !ImGui::IsItemActive()) {
        m_held = false;
        if (m_value != m_pressValue) emit("onReleased", m_value);
    }
}

double Slider::value() const { return m_value; }
void Slider::setValue(double value) { m_value = value; }
double Slider::min() const { return m_min; }
void Slider::setMin(double min) { m_min = min; }
double Slider::max() const { return m_max; }
void Slider::setMax(double max) { m_max = max; }
double Slider::stepSize() const { return m_stepSize; }
void Slider::setStepSize(double step) { m_stepSize = step; }
const Slider::Format& Slider::format() const { return m_format; }
void Slider::setFormat(Format format) { m_format = std::move(format); }

std::optional<ImVec2> Slider::intrinsicSize(const Frame& frame, float maxWidth) {
    return skin().sliderSize(frame.widthIn(maxWidth));
}

} // namespace imlui
