// ComboBox: the Material 3 exposed dropdown menu, as a typed element.
export module imlui.ui.elements.combo_box;

import std;

import imgui;
import imlui.controls;
import imlui.skin;
import imlui.types.element;
import imlui.types.frame;
import imlui.types.type_builder;
import imlui.ui.enum_names;
import imlui.types.props;
import imlui.theme.icons;
export import imlui.ui.choice_option;

export namespace imlui {

/// A Material exposed dropdown menu.
///
/// Props:   options = {}, value = nil, label = "", icon = "", supportingText = "",
///          variant = "filled" ("outlined"), error = false, required = false, labelPosition = "top" ("side")
/// Raw:     width
/// Signals: onValueChanged(self, value) when an option is picked
/// Two-way: value
class ComboBox final : public Element {
public:
    static void declare(TypeBuilder<ComboBox>& type);

    void render(Frame& frame) override;
    /// Its width (natural 240dp, fixed, or a fill of `maxWidth`), the field and its supporting text.
    [[nodiscard]] std::optional<ImVec2> intrinsicSize(const Frame& frame, float maxWidth) override;

    [[nodiscard]] const std::vector<ChoiceOption>& options() const;
    void setOptions(std::vector<ChoiceOption> options);
    /// The selected option's value; nullopt (nil) or a value no option has selects nothing.
    [[nodiscard]] const std::optional<ChoiceValue>& value() const;
    void setValue(std::optional<ChoiceValue> value);
    [[nodiscard]] const std::string& label() const;
    void setLabel(std::string label);
    [[nodiscard]] const std::string& icon() const;
    void setIcon(std::string icon);
    [[nodiscard]] const std::string& supportingText() const;
    void setSupportingText(std::string text);
    [[nodiscard]] FieldVariant variant() const;
    void setVariant(FieldVariant variant);
    [[nodiscard]] bool error() const;
    void setError(bool error);
    [[nodiscard]] bool required() const;
    void setRequired(bool required);
    [[nodiscard]] LabelPosition labelPosition() const;
    void setLabelPosition(LabelPosition position);

private:
    std::vector<ChoiceOption> m_options;
    std::vector<std::string> m_texts; ///< the options' texts and icon names, as the skin takes them
    std::vector<std::string> m_icons;
    std::optional<ChoiceValue> m_value;
    std::string m_label;
    std::string m_icon;
    std::string m_supportingText;
    FieldVariant m_variant = FieldVariant::Filled;
    bool m_error = false;
    FieldOptions m_field;
};

} // namespace imlui

module :private;

namespace imlui {

void ComboBox::declare(TypeBuilder<ComboBox>& type) {
    type.doc("A field with a list to choose from: it shows the text of the option whose value is `value` (two-way), "
             "and opens the menu of `options` below it.\n"
             "Natural size: 240dp wide (`width`, raw); 56dp high in Material; 32dp in Fluent and one row in a "
             "terminal, with a line above for a `label`, plus a line for the supporting text.")
        .property("options", &ComboBox::options, &ComboBox::setOptions)
        .doc("The options: each a string (its text and its value) or `{ \"Text\", value = v, icon = \"name\" }`. An "
             "option's icon shows in the menu.")
        .property("value", &ComboBox::value, &ComboBox::setValue)
        .doc("**Two-way.** The selected option's value (the first option with it). nil, or a value no option has: "
             "nothing is selected and the field is empty.")
        .property("label", &ComboBox::label, &ComboBox::setLabel)
        .doc("The floating label.")
        .property("icon", &ComboBox::icon, &ComboBox::setIcon)
        .doc("The icon's name, at the start of the field; `\"\"` for none.")
        .property("supportingText", &ComboBox::supportingText, &ComboBox::setSupportingText)
        .doc("Helper text below the field.")
        .property("variant", &ComboBox::variant, &ComboBox::setVariant)
        .doc("`\"filled\"` (default) or `\"outlined\"`.")
        .property("error", &ComboBox::error, &ComboBox::setError)
        .doc("The error colors.")
        .property("required", &ComboBox::required, &ComboBox::setRequired)
        .doc("Marks the field as required: an asterisk after the `label` (Fluent: v9's red one). Only the look: "
             "imlui doesn't check the value.")
        .property("labelPosition", &ComboBox::labelPosition, &ComboBox::setLabelPosition)
        .doc("`\"top\"` (default) or `\"side\"`: Fluent puts the `label` at the left, in a column a third of the "
             "field's width, the control and its text in the rest (v9's horizontal Field). Material keeps its label "
             "in the field and ignores it.");
}

void ComboBox::render(Frame& frame) {
    DropdownOptions o;
    o.label = m_label;
    o.leadingIcon = appIcon(m_icon);
    o.supporting = m_supportingText;
    o.outlined = m_variant == FieldVariant::Outlined;
    o.error = m_error;
    o.field = m_field;
    o.width = frame.size("width");
    int cur = indexOfValue(m_options, m_value);
    if (skin().dropdown("##dd", m_texts, &cur, o, m_icons) && cur >= 0 && cur < static_cast<int>(m_options.size()) &&
        m_value != m_options[static_cast<std::size_t>(cur)].value) { // not a later option with the same value
        m_value = m_options[static_cast<std::size_t>(cur)].value;
        notify("value"); // onValueChanged(value)
    }
}

const std::vector<ChoiceOption>& ComboBox::options() const { return m_options; }
void ComboBox::setOptions(std::vector<ChoiceOption> options) {
    m_options = std::move(options);
    m_texts.clear();
    m_icons.clear();
    const bool icons = std::ranges::any_of(m_options, [](const ChoiceOption& o) { return !o.icon.empty(); });
    for (const ChoiceOption& o : m_options) {
        m_texts.push_back(o.text);
        if (icons) m_icons.push_back(o.icon);
    }
}
const std::optional<ChoiceValue>& ComboBox::value() const { return m_value; }
void ComboBox::setValue(std::optional<ChoiceValue> value) { m_value = std::move(value); }
const std::string& ComboBox::label() const { return m_label; }
void ComboBox::setLabel(std::string label) { m_label = std::move(label); }
const std::string& ComboBox::icon() const { return m_icon; }
void ComboBox::setIcon(std::string icon) { m_icon = std::move(icon); }
const std::string& ComboBox::supportingText() const { return m_supportingText; }
void ComboBox::setSupportingText(std::string text) { m_supportingText = std::move(text); }
FieldVariant ComboBox::variant() const { return m_variant; }
void ComboBox::setVariant(FieldVariant variant) { m_variant = variant; }
bool ComboBox::error() const { return m_error; }
void ComboBox::setError(bool error) { m_error = error; }
bool ComboBox::required() const { return m_field.required; }
void ComboBox::setRequired(bool required) { m_field.required = required; }
LabelPosition ComboBox::labelPosition() const { return m_field.labelPosition; }
void ComboBox::setLabelPosition(LabelPosition position) { m_field.labelPosition = position; }

std::optional<ImVec2> ComboBox::intrinsicSize(const Frame& frame, float maxWidth) {
    // The options render() draws with: the label too (a Fluent field's header is above the box).
    DropdownOptions o;
    o.label = m_label;
    o.leadingIcon = appIcon(m_icon);
    o.supporting = m_supportingText;
    o.outlined = m_variant == FieldVariant::Outlined;
    o.error = m_error;
    o.field = m_field;
    o.width = frame.widthIn(maxWidth);
    return skin().dropdownSize(o);
}

} // namespace imlui
