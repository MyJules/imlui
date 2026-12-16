// ColorPicker: a color field (a swatch and the hex value, opening a picker popup), as a typed element, the colorpicker
// feature's (FEATURES colorpicker). Drawn with the active skin's color field look (colorFieldLook()).
export module imlui.features.colorpicker.color_picker;

import std;

import imgui;
import imlui.color;
import imlui.controls;
import imlui.features.colorpicker.neutral;
import imlui.types.element;
import imlui.types.frame;
import imlui.types.type_builder;
import imlui.ui.enum_names;

export namespace imlui {

/// A color swatch with its hex value that opens a picker popup.
///
/// Props:   color = unset (shows white; any color spec), label = "", alpha = false, required = false,
///          labelPosition = "top" ("side")
/// Raw:     width
/// Signals: onColorChanged(self, hex)
/// Two-way: color (written back as "#RRGGBB[AA]")
class ColorPicker final : public Element {
public:
    static void declare(TypeBuilder<ColorPicker>& type);

    void render(Frame& frame) override;
    /// The swatch field: its width (fixed, a fill of `maxWidth`, or its hex and label) and 56dp.
    [[nodiscard]] std::optional<ImVec2> intrinsicSize(const Frame& frame, float maxWidth) override;

    /// Unset shows white.
    [[nodiscard]] const std::optional<Color>& color() const;
    void setColor(std::optional<Color> color);
    [[nodiscard]] const std::string& label() const;
    void setLabel(std::string label);
    [[nodiscard]] bool alpha() const;
    void setAlpha(bool alpha);
    [[nodiscard]] bool required() const;
    void setRequired(bool required);
    [[nodiscard]] LabelPosition labelPosition() const;
    void setLabelPosition(LabelPosition position);

private:
    std::optional<Color> m_color;
    std::string m_label;
    bool m_alpha = false;
    FieldOptions m_field;
};

} // namespace imlui

module :private;

namespace imlui {

void ColorPicker::declare(TypeBuilder<ColorPicker>& type) {
    type.doc("A color field: a swatch with the hex value of `color` (two-way). Clicking it opens a picker popup with "
             "a hue bar and a hex field.\n"
             "Natural size: as wide as the swatch, hex value and label (`width`, raw); 56dp high in Material; 32dp in "
             "Fluent and one row in a terminal, with a line above for a `label`.")
        .property("color", &ColorPicker::color, &ColorPicker::setColor)
        .doc("**Two-way.** Any color spec; written back as `\"#RRGGBB\"` (`\"#RRGGBBAA\"` with alpha). Unset shows "
             "white.")
        .property("label", &ColorPicker::label, &ColorPicker::setLabel)
        .doc("The field's label.")
        .property("alpha", &ColorPicker::alpha, &ColorPicker::setAlpha)
        .doc("Adds an alpha bar. Without it the color stays opaque, also when the hex field gets an alpha.")
        .property("required", &ColorPicker::required, &ColorPicker::setRequired)
        .doc("Marks the field as required: an asterisk after the `label` (Fluent: v9's red one). Only the look: "
             "imlui doesn't check the value.")
        .property("labelPosition", &ColorPicker::labelPosition, &ColorPicker::setLabelPosition)
        .doc("`\"top\"` (default) or `\"side\"`: Fluent puts the `label` at the left, in a column a third of the "
             "field's width, the control and its text in the rest (v9's horizontal Field). Material keeps its label "
             "in the field and ignores it.")
        .signal<std::string>("onColorChanged", {"hex"})
        .doc("Called on every edit, with the new color as `\"#RRGGBB\"` (`\"#RRGGBBAA\"` with alpha).");
}

void ColorPicker::render(Frame& frame) {
    Color c = m_color.value_or(Color{1, 1, 1, 1});
    if (colorpicker::colorFieldLook().colorField("##cf", &c, m_label, m_alpha, frame.size("width"), m_field)) {
        m_color = c;
        // Writes the color back as "#RRGGBB[AA]" (LuaConvert<Color>) and emits onColorChanged(hex) with it.
        notify("color");
    }
}

const std::optional<Color>& ColorPicker::color() const { return m_color; }
void ColorPicker::setColor(std::optional<Color> color) { m_color = color; }
const std::string& ColorPicker::label() const { return m_label; }
void ColorPicker::setLabel(std::string label) { m_label = std::move(label); }
bool ColorPicker::alpha() const { return m_alpha; }
void ColorPicker::setAlpha(bool alpha) { m_alpha = alpha; }
bool ColorPicker::required() const { return m_field.required; }
void ColorPicker::setRequired(bool required) { m_field.required = required; }
LabelPosition ColorPicker::labelPosition() const { return m_field.labelPosition; }
void ColorPicker::setLabelPosition(LabelPosition position) { m_field.labelPosition = position; }

std::optional<ImVec2> ColorPicker::intrinsicSize(const Frame& frame, float maxWidth) {
    return colorpicker::colorFieldLook().colorFieldSize(m_color.value_or(Color{1, 1, 1, 1}), m_label,
                                                        frame.widthIn(maxWidth), m_field);
}

} // namespace imlui
