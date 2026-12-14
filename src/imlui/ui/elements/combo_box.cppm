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

export namespace imlui {

/// A Material exposed dropdown menu.
///
/// Props:   model = {}, icons = {}, currentIndex = 1 (1-based), label = "", leadingIcon = "", supportingText = "",
///          variant = "filled" ("outlined"), error = false, required = false, horizontal = false
/// Raw:     width
/// Signals: onActivated(self, index, text)
/// Two-way: currentIndex
class ComboBox final : public Element {
public:
    static void declare(TypeBuilder<ComboBox>& type);

    void render(Frame& frame) override;
    /// Its width (natural 240dp, fixed, or a fill of `maxWidth`), the field and its supporting text.
    [[nodiscard]] std::optional<ImVec2> intrinsicSize(const Frame& frame, float maxWidth) override;

    [[nodiscard]] const std::vector<std::string>& model() const;
    void setModel(std::vector<std::string> model);
    [[nodiscard]] const std::vector<std::string>& icons() const;
    void setIcons(std::vector<std::string> icons);
    /// 1-based, like Lua sequences.
    [[nodiscard]] int currentIndex() const;
    void setCurrentIndex(int index);
    [[nodiscard]] const std::string& label() const;
    void setLabel(std::string label);
    [[nodiscard]] const std::string& leadingIcon() const;
    void setLeadingIcon(std::string icon);
    [[nodiscard]] const std::string& supportingText() const;
    void setSupportingText(std::string text);
    [[nodiscard]] FieldVariant variant() const;
    void setVariant(FieldVariant variant);
    [[nodiscard]] bool error() const;
    void setError(bool error);
    [[nodiscard]] bool required() const;
    void setRequired(bool required);
    [[nodiscard]] bool horizontal() const;
    void setHorizontal(bool horizontal);

private:
    std::vector<std::string> m_model;
    std::vector<std::string> m_icons;
    int m_currentIndex = 1;
    std::string m_label;
    std::string m_leadingIcon;
    std::string m_supportingText;
    FieldVariant m_variant = FieldVariant::Filled;
    bool m_error = false;
    FieldOptions m_field;
};

} // namespace imlui

module :private;

namespace imlui {

void ComboBox::declare(TypeBuilder<ComboBox>& type) {
    type.doc("A field with a list to choose from: it shows the selected option of `model`, `currentIndex` (1-based, "
             "two-way), and opens the menu of options below it.\n"
             "Natural size: 240dp wide (`width`, raw); 56dp high in Material; 32dp in Fluent and one row in a "
             "terminal, with a line above for a `label`, plus a line for the supporting text.")
        .property("model", &ComboBox::model, &ComboBox::setModel)
        .doc("The options.")
        .property("icons", &ComboBox::icons, &ComboBox::setIcons)
        .doc("The options' icon names in the menu, one each.")
        .property("currentIndex", &ComboBox::currentIndex, &ComboBox::setCurrentIndex)
        .doc("**Two-way.** The selected option, 1-based (default 1).")
        .property("label", &ComboBox::label, &ComboBox::setLabel)
        .doc("The floating label.")
        .property("leadingIcon", &ComboBox::leadingIcon, &ComboBox::setLeadingIcon)
        .doc("A leading icon's name; `\"\"` for none.")
        .property("supportingText", &ComboBox::supportingText, &ComboBox::setSupportingText)
        .doc("Helper text below the field.")
        .property("variant", &ComboBox::variant, &ComboBox::setVariant)
        .doc("`\"filled\"` (default) or `\"outlined\"`.")
        .property("error", &ComboBox::error, &ComboBox::setError)
        .doc("The error colors.")
        .property("required", &ComboBox::required, &ComboBox::setRequired)
        .doc("Marks the field as required: an asterisk after the `label` (Fluent: v9's red one). Only the look: "
             "imlui doesn't check the value.")
        .property("horizontal", &ComboBox::horizontal, &ComboBox::setHorizontal)
        .doc("Fluent: the `label` at the left, in a column a third of the field's width, the control and its text "
             "in the rest (v9's horizontal Field). Material keeps its label in the field and ignores it.")
        .signal<int, std::string>("onActivated", {"index", "text"})
        .doc("Called when an option is picked, with its 1-based index and text (after `currentIndex` was written "
             "back).");
}

void ComboBox::render(Frame& frame) {
    DropdownOptions o;
    o.label = m_label;
    o.leadingIcon = appIcon(m_leadingIcon);
    o.supporting = m_supportingText;
    o.outlined = m_variant == FieldVariant::Outlined;
    o.error = m_error;
    o.field = m_field;
    o.width = frame.size("width");
    int cur = indexValue(m_currentIndex) - 1; // no overflow on INT_MIN
    if (skin().dropdown("##dd", m_model, &cur, o, m_icons)) {
        m_currentIndex = cur + 1;
        // Copied before notify(): its handler may replace the model (a method call on the element syncs it).
        const std::string text = m_model[static_cast<std::size_t>(cur)];
        notify("currentIndex");
        emit("onActivated", cur + 1, text);
    }
}

const std::vector<std::string>& ComboBox::model() const { return m_model; }
void ComboBox::setModel(std::vector<std::string> model) { m_model = std::move(model); }
const std::vector<std::string>& ComboBox::icons() const { return m_icons; }
void ComboBox::setIcons(std::vector<std::string> icons) { m_icons = std::move(icons); }
int ComboBox::currentIndex() const { return m_currentIndex; }
void ComboBox::setCurrentIndex(int index) { m_currentIndex = index; }
const std::string& ComboBox::label() const { return m_label; }
void ComboBox::setLabel(std::string label) { m_label = std::move(label); }
const std::string& ComboBox::leadingIcon() const { return m_leadingIcon; }
void ComboBox::setLeadingIcon(std::string icon) { m_leadingIcon = std::move(icon); }
const std::string& ComboBox::supportingText() const { return m_supportingText; }
void ComboBox::setSupportingText(std::string text) { m_supportingText = std::move(text); }
FieldVariant ComboBox::variant() const { return m_variant; }
void ComboBox::setVariant(FieldVariant variant) { m_variant = variant; }
bool ComboBox::error() const { return m_error; }
void ComboBox::setError(bool error) { m_error = error; }
bool ComboBox::required() const { return m_field.required; }
void ComboBox::setRequired(bool required) { m_field.required = required; }
bool ComboBox::horizontal() const { return m_field.horizontal; }
void ComboBox::setHorizontal(bool horizontal) { m_field.horizontal = horizontal; }

std::optional<ImVec2> ComboBox::intrinsicSize(const Frame& frame, float maxWidth) {
    // The options render() draws with: the label too (a Fluent field's header is above the box).
    DropdownOptions o;
    o.label = m_label;
    o.leadingIcon = appIcon(m_leadingIcon);
    o.supporting = m_supportingText;
    o.outlined = m_variant == FieldVariant::Outlined;
    o.error = m_error;
    o.field = m_field;
    o.width = frame.widthIn(maxWidth);
    return skin().dropdownSize(o);
}

} // namespace imlui
