// RadioButton: the Material 3 radio button with an optional label, as a typed element.
// Buttons sharing a `group` value act as one group (imlui.ui.radio_peers): a click unchecks the other members through
// their bindings.
export module imlui.ui.elements.radio_button;

import std;

import imgui;
import imlui.widgets;
import imlui.skin;
import imlui.lua.node;
import imlui.types.element;
import imlui.types.frame;
import imlui.types.type_builder;
import imlui.types.type_info;
import imlui.ui.radio_peers;

export namespace imlui {

/// A Material radio button with a label. Clicking it sets `checked`; RadioButtons with the same Lua-side `group`
/// uncheck each other.
///
/// Props:   text = "" (positional), checked = false
/// Raw:     group (read by the Lua constructor)
/// Signals: onClicked(self)
/// Two-way: checked
class RadioButton final : public Element {
public:
    static void declare(TypeBuilder<RadioButton>& type);

    void render(Frame& frame) override;
    /// The ring and its label.
    [[nodiscard]] std::optional<ImVec2> intrinsicSize(const Frame& frame, float maxWidth) override;

    [[nodiscard]] const std::string& text() const;
    void setText(std::string text);
    [[nodiscard]] bool checked() const;
    void setChecked(bool checked);

private:
    std::string m_text;
    std::string m_labelId = Frame::labelId("", "rb"); ///< `m_text###rb`, rebuilt when it changes
    bool m_checked = false;
};

} // namespace imlui

module :private;

namespace imlui {

void RadioButton::declare(TypeBuilder<RadioButton>& type) {
    type.doc("A radio button with an optional label. A click sets `checked` to `true` (two-way); only a `group` sets "
             "it back to `false`. Or derive `checked` from state and set that state in `onClicked`.\n"
             "`RadioButton { \"Small\" }` sets `text`. Natural size: the ring and its label, 40dp high in Material, "
             "32dp in Fluent, one row in a terminal.")
        .property("text", &RadioButton::text, &RadioButton::setText)
        .doc("The label. The positional value: `RadioButton { \"Small\" }`.")
        .property("checked", &RadioButton::checked, &RadioButton::setChecked)
        .doc("**Two-way.** Set to `true` when clicked; a click on another button of the `group` sets it to `false`.")
        .defaultProperty("text")
        .signal<>("onClicked")
        .doc("Called when the button is clicked (after `checked` and the group were updated).");
    type.rawProperty("group", "string|number|boolean|table", RawRead::ValueOnly)
        .doc("Lua side, read when the element is created. The RadioButtons with the same `group` value act as one: a "
             "click writes `checked = false` to the others (through their `bind`s; a function binding is left alone).");
}

void RadioButton::render(Frame& frame) {
    const std::string& label = m_labelId;
    if (skin().radio(label.c_str(), m_checked)) {
        m_checked = true;
        notify("checked");
        uncheckRadioPeers(frame.node());
        emit("onClicked");
    }
}

const std::string& RadioButton::text() const { return m_text; }
void RadioButton::setText(std::string text) {
    m_text = std::move(text);
    m_labelId = Frame::labelId(m_text, "rb");
}
bool RadioButton::checked() const { return m_checked; }
void RadioButton::setChecked(bool checked) { m_checked = checked; }

std::optional<ImVec2> RadioButton::intrinsicSize(const Frame&, float) { return skin().radioSize(m_labelId.c_str()); }

} // namespace imlui
