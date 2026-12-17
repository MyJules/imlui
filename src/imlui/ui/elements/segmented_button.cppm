// SegmentedButton: the Material 3 single-select segmented button, as a typed element.
export module imlui.ui.elements.segmented_button;

import std;

import imgui;
import imlui.widgets;
import imlui.skin;
import imlui.types.element;
import imlui.types.frame;
import imlui.types.type_builder;
import imlui.types.props;
import imlui.theme.icons;
export import imlui.ui.choice_option;

export namespace imlui {

/// A Material segmented button from a list of options.
///
/// Props:   options = {}, value = nil
/// Raw:     width
/// Signals: onValueChanged(self, value) when another segment is picked
/// Two-way: value
class SegmentedButton final : public Element {
public:
    static void declare(TypeBuilder<SegmentedButton>& type);

    void render(Frame& frame) override;
    /// Its segments (each as wide as the widest label), or its `width`; none without items.
    [[nodiscard]] std::optional<ImVec2> intrinsicSize(const Frame& frame, float maxWidth) override;

    [[nodiscard]] const std::vector<ChoiceOption>& options() const;
    void setOptions(std::vector<ChoiceOption> options);
    /// The selected segment's value; nullopt (nil) or a value no option has selects none.
    [[nodiscard]] const std::optional<ChoiceValue>& value() const;
    void setValue(std::optional<ChoiceValue> value);

private:
    std::vector<ChoiceOption> m_options;
    std::vector<std::string> m_texts; ///< the options' texts, as the skin takes them
    std::optional<ChoiceValue> m_value;
};

} // namespace imlui

module :private;

namespace imlui {

void SegmentedButton::declare(TypeBuilder<SegmentedButton>& type) {
    type.doc("A row of joined buttons, one per option; the segment whose value is `value` (two-way) is selected and "
             "shows a check.\n"
             "Natural size: every segment as wide as the widest label, 40dp high in Material, 32dp in Fluent, one row "
             "in a terminal; `width` (raw) sizes the whole.")
        .property("options", &SegmentedButton::options, &SegmentedButton::setOptions)
        .doc("The segments: each a string (its text and its value) or `{ \"Text\", value = v, icon = \"name\" }`. An "
             "option's icon shows on its segment while it isn't selected (the selected one shows a check).")
        .property("value", &SegmentedButton::value, &SegmentedButton::setValue)
        .doc("**Two-way.** The selected segment's value (the first option with it). nil, or a value no option has: "
             "no segment is selected.");
}

void SegmentedButton::render(Frame& frame) {
    int cur = indexOfValue(m_options, m_value);
    // The app's icon names, through the theme's `icons` map.
    std::vector<std::string> icons;
    if (std::ranges::any_of(m_options, [](const ChoiceOption& o) { return !o.icon.empty(); })) {
        icons.reserve(m_options.size());
        for (const ChoiceOption& o : m_options)
            icons.emplace_back(appIcon(o.icon));
    }
    if (skin().segmented("##seg", m_texts, &cur, frame.size("width"), icons) && cur >= 0 &&
        cur < static_cast<int>(m_options.size()) &&
        m_value != m_options[static_cast<std::size_t>(cur)].value) { // not a later option with the same value
        m_value = m_options[static_cast<std::size_t>(cur)].value;
        notify("value"); // onValueChanged(value)
    }
}

const std::vector<ChoiceOption>& SegmentedButton::options() const { return m_options; }
void SegmentedButton::setOptions(std::vector<ChoiceOption> options) {
    m_options = std::move(options);
    m_texts.clear();
    for (const ChoiceOption& o : m_options)
        m_texts.push_back(o.text);
}
const std::optional<ChoiceValue>& SegmentedButton::value() const { return m_value; }
void SegmentedButton::setValue(std::optional<ChoiceValue> value) { m_value = std::move(value); }

std::optional<ImVec2> SegmentedButton::intrinsicSize(const Frame& frame, float maxWidth) {
    if (m_texts.empty()) return ImVec2{0.0f, 0.0f}; // draws nothing: the renderer measures it as zero
    return skin().segmentedSize(m_texts, frame.widthIn(maxWidth));
}

} // namespace imlui
