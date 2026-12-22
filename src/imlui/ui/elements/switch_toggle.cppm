// Switch: the Material 3 switch with an optional label, as a typed element.
export module imlui.ui.elements.switch_toggle;

import std;

import imgui;
import imlui.widgets;
import imlui.skin;
import imlui.types.element;
import imlui.types.frame;
import imlui.types.type_builder;

export namespace imlui {

/// A Material switch with a label. (`switch` is a C++ keyword and can't be a module name segment, hence the
/// module name switch_toggle.)
///
/// Props:   text = "" (positional), checked = false, showIcons = true
/// Two-way: checked (a click's new value also reaches onCheckedChanged(self, checked))
class Switch final : public Element {
public:
    static void declare(TypeBuilder<Switch>& type);

    void render(Frame& frame) override;
    /// The track and its label.
    [[nodiscard]] std::optional<ImVec2> intrinsicSize(const Frame& frame, float maxWidth) override;

    [[nodiscard]] const std::string& text() const;
    void setText(std::string text);
    [[nodiscard]] bool checked() const;
    void setChecked(bool checked);
    [[nodiscard]] bool showIcons() const; ///< the check / close icons in the handle
    void setShowIcons(bool showIcons);

private:
    std::string m_text;
    std::string m_labelId = Frame::labelId("", "sw"); ///< `m_text###sw`, rebuilt when it changes
    bool m_checked = false;
    bool m_showIcons = true;
};

} // namespace imlui

module :private;

namespace imlui {

void Switch::declare(TypeBuilder<Switch>& type) {
    type.doc("A switch with an optional label. A click toggles `checked` (two-way).\n"
             "`Switch { \"Wi-Fi\" }` sets `text`.\n"
             "Natural size: the track and its label, 40dp high in Material, 32dp in Fluent, one row in a terminal.")
        .property("text", &Switch::text, &Switch::setText)
        .doc("The label. The positional value: `Switch { \"Wi-Fi\" }`.")
        .property("checked", &Switch::checked, &Switch::setChecked)
        .doc("**Two-way.** Whether the switch is on. A click's new value reaches `onCheckedChanged(self, checked)`.")
        .property("showIcons", &Switch::showIcons, &Switch::setShowIcons)
        .doc("Shows the check / close icons in the handle (default `true`).")
        .defaultProperty("text");
}

void Switch::render(Frame&) {
    const std::string& label = m_labelId;
    bool v = m_checked;
    if (skin().switchToggle(label.c_str(), &v, m_showIcons)) {
        m_checked = v;
        notify("checked");
    }
}

const std::string& Switch::text() const { return m_text; }
void Switch::setText(std::string text) {
    m_text = std::move(text);
    m_labelId = Frame::labelId(m_text, "sw");
}
bool Switch::checked() const { return m_checked; }
void Switch::setChecked(bool checked) { m_checked = checked; }
bool Switch::showIcons() const { return m_showIcons; }
void Switch::setShowIcons(bool showIcons) { m_showIcons = showIcons; }

std::optional<ImVec2> Switch::intrinsicSize(const Frame&, float) { return skin().switchSize(m_labelId.c_str()); }

} // namespace imlui
