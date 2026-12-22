// RadioGroup: a column (or row) of Material 3 radio buttons for a list of options, as a typed element.
export module imlui.ui.elements.radio_group;

import std;

import imgui;
import imlui.widgets;
import imlui.skin;
import imlui.types.element;
import imlui.types.frame;
import imlui.types.type_builder;
import imlui.types.props;
import imlui.ui.enum_names;
export import imlui.ui.choice_option;

export namespace imlui {

/// A list of radio buttons, one per option.
///
/// Props:   options = {}, value = nil, orientation = "vertical" ("horizontal")
/// Signals: onValueChanged(self, value) when another option is picked
/// Two-way: value
class RadioGroup final : public Element {
public:
    static void declare(TypeBuilder<RadioGroup>& type);

    void render(Frame& frame) override;
    /// Its radio buttons, stacked (or side by side when horizontal).
    [[nodiscard]] std::optional<ImVec2> intrinsicSize(const Frame& frame, float maxWidth) override;

    [[nodiscard]] const std::vector<ChoiceOption>& options() const;
    void setOptions(std::vector<ChoiceOption> options);
    /// The selected option's value; nullopt (nil) or a value no option has selects none.
    [[nodiscard]] const std::optional<ChoiceValue>& value() const;
    void setValue(std::optional<ChoiceValue> value);
    [[nodiscard]] Orientation orientation() const;
    void setOrientation(Orientation orientation);

private:
    std::vector<ChoiceOption> m_options;
    std::vector<std::string> m_labelIds; ///< each option's `text###r`, rebuilt with the options
    std::optional<ChoiceValue> m_value;
    Orientation m_orientation = Orientation::Vertical;
};

} // namespace imlui

module :private;

namespace imlui {

void RadioGroup::declare(TypeBuilder<RadioGroup>& type) {
    type.doc("A list of radio buttons, one per option; the one whose value is `value` (two-way) is selected.\n"
             "Natural size: the buttons stacked (40dp each in Material, 32dp in Fluent, a row in a terminal), or side "
             "by side 16dp apart when `orientation = \"horizontal\"`.")
        .property("options", &RadioGroup::options, &RadioGroup::setOptions)
        .doc("The options: each a string (its text and its value) or `{ \"Text\", value = v }`. A radio button shows "
             "no icon: an option's `icon` is not drawn.")
        .property("value", &RadioGroup::value, &RadioGroup::setValue)
        .doc("**Two-way.** The selected option's value (the first option with it). nil, or a value no option has: "
             "no button is selected.")
        .property("orientation", &RadioGroup::orientation, &RadioGroup::setOrientation)
        .doc("`\"vertical\"` (default): the options in a column. `\"horizontal\"`: in a row, 16dp apart.");
}

void RadioGroup::render(Frame& frame) {
    const int cur = indexOfValue(m_options, m_value);
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, {ImGui::GetStyle().ItemSpacing.x, 0});
    // The handler may replace the options (a sync while it runs): the bound is read again for every item.
    for (int i = 0; i < static_cast<int>(m_options.size()); ++i) {
        if (m_orientation == Orientation::Horizontal && i > 0) ImGui::SameLine(0, frame.dp(16));
        ImGui::PushID(i);
        const auto idx = static_cast<std::size_t>(i);
        const std::string& label = m_labelIds[idx];
        if (skin().radio(label.c_str(), cur == i) && cur != i &&
            m_value != m_options[idx].value) { // not a later option with the same value
            m_value = m_options[idx].value;
            notify("value"); // onValueChanged(value)
        }
        ImGui::PopID();
    }
    ImGui::PopStyleVar();
}

const std::vector<ChoiceOption>& RadioGroup::options() const { return m_options; }
void RadioGroup::setOptions(std::vector<ChoiceOption> options) {
    m_options = std::move(options);
    m_labelIds.clear();
    m_labelIds.reserve(m_options.size());
    for (const ChoiceOption& o : m_options)
        m_labelIds.push_back(Frame::labelId(o.text, "r"));
}
const std::optional<ChoiceValue>& RadioGroup::value() const { return m_value; }
void RadioGroup::setValue(std::optional<ChoiceValue> value) { m_value = std::move(value); }
Orientation RadioGroup::orientation() const { return m_orientation; }
void RadioGroup::setOrientation(Orientation orientation) { m_orientation = orientation; }

std::optional<ImVec2> RadioGroup::intrinsicSize(const Frame& frame, float) {
    // render() in numbers: the buttons with no vertical item spacing (ImGui starts each line on a whole pixel), or
    // side by side 16dp apart.
    ImVec2 size{0.0f, 0.0f};
    float y = 0.0f;
    for (std::size_t i = 0; i < m_options.size(); ++i) {
        const ImVec2 radio = skin().radioSize(m_labelIds[i].c_str());
        if (m_orientation == Orientation::Horizontal) {
            size.x += (i > 0 ? frame.dp(16) : 0.0f) + radio.x;
            size.y = std::max(size.y, radio.y);
        } else {
            size.x = std::max(size.x, radio.x);
            size.y = y + radio.y;
            y = std::trunc(y + radio.y);
        }
    }
    return size;
}

} // namespace imlui
