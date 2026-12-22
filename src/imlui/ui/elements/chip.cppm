// Chip: the Material 3 chip (filter, assist, suggestion, input), as a typed element.
export module imlui.ui.elements.chip;

import std;

import imgui;
import imlui.controls;
import imlui.skin;
import imlui.types.element;
import imlui.types.frame;
import imlui.types.type_builder;
import imlui.ui.enum_names;
import imlui.theme.icons;

export namespace imlui {

/// A 32dp Material chip. A filter chip is checkable when `checked` is present in the element table (as an
/// IconButton's and a MenuItem's are); a click then flips it.
///
/// Props:   text = "" (positional), checked = false, variant = "filter" ("assist", "suggestion", "input"), icon = "",
///          dismissible = false
/// Signals: onClicked(self), onDismissed(self)
/// Two-way: checked (checkable filter chips; the new value also reaches onCheckedChanged(self, checked))
///
/// `dismissible` adds a dismiss button at the end (Material's input chip's remove icon, Fluent's
/// InteractionTagSecondary): a click on it, or Delete / Backspace on the focused chip, emits `onDismissed`. The chip
/// doesn't hide itself: the handler removes it (from the model it was made from, say).
class Chip final : public Element {
public:
    static void declare(TypeBuilder<Chip>& type);

    void render(Frame& frame) override;
    /// Its label, icon and padding.
    [[nodiscard]] std::optional<ImVec2> intrinsicSize(const Frame& frame, float maxWidth) override;

    [[nodiscard]] const std::string& text() const;
    void setText(std::string text);
    [[nodiscard]] bool checked() const;
    void setChecked(bool checked);
    [[nodiscard]] ChipVariant variant() const;
    void setVariant(ChipVariant variant);
    [[nodiscard]] const std::string& icon() const; ///< optional leading Material icon
    void setIcon(std::string icon);
    [[nodiscard]] bool dismissible() const;
    void setDismissible(bool dismissible);

private:
    std::string m_text;
    std::string m_labelId = Frame::labelId("", "chip"); ///< `m_text###chip`, rebuilt when it changes
    bool m_checked = false;
    ChipVariant m_variant = ChipVariant::Filter;
    std::string m_icon;
    bool m_dismissible = false;
};

} // namespace imlui

module :private;

namespace imlui {

void Chip::declare(TypeBuilder<Chip>& type) {
    type.doc("A chip: a small choice, filter or action. A `\"filter\"` chip with `checked` in the table (any value, "
             "even a binding that returns `nil`) toggles it on a click (two-way) and shows a check while selected; "
             "the other variants, and a filter chip without `checked`, only report clicks.\n"
             "`Chip { \"lua\" }` sets `text`. Natural size: its label, icon and padding, 32dp high (one row in a "
             "terminal).")
        .property("text", &Chip::text, &Chip::setText)
        .doc("The label. The positional value: `Chip { \"lua\" }`.")
        .property("checked", &Chip::checked, &Chip::setChecked)
        .doc("The selected state. **Two-way** on a `\"filter\"` chip: present at all, it makes the chip checkable, "
             "and a click flips it (`onCheckedChanged(self, checked)` gets the new value). A function binding keeps "
             "it: the chip then shows what the function returns.")
        .property("variant", &Chip::variant, &Chip::setVariant)
        .doc("`\"filter\"` (default), `\"assist\"`, `\"suggestion\"` or `\"input\"`.")
        .property("icon", &Chip::icon, &Chip::setIcon)
        .doc("A leading icon's name; `\"\"` for none.")
        .property("dismissible", &Chip::dismissible, &Chip::setDismissible)
        .doc(
            "Adds a dismiss button at the end (a remove icon). Clicking it, or Delete / Backspace on the focused chip, "
            "emits `onDismissed`; the chip stays until the handler removes it. Default `false`.")
        .defaultProperty("text")
        .signal<>("onClicked")
        .doc("Called when the chip is clicked (after a checkable chip flipped `checked`), for every variant.")
        .signal<>("onDismissed")
        .doc("Called when a `dismissible` chip's dismiss button is clicked, or Delete / Backspace is pressed on it.");
}

void Chip::render(Frame& frame) {
    const std::string& label = m_labelId;
    const bool v = m_checked;
    const ChipResult res = skin().chip(label.c_str(), v, m_variant, appIcon(m_icon), m_dismissible);
    if (res.clicked) {
        // Presence, not value, as an IconButton's: `checked = function() return nil end` is still checkable.
        if (m_variant == ChipVariant::Filter && frame.node().has("checked")) {
            m_checked = !v;
            notify("checked");
        }
        emit("onClicked");
    }
    if (res.dismissed) emit("onDismissed");
}

const std::string& Chip::text() const { return m_text; }
void Chip::setText(std::string text) {
    m_text = std::move(text);
    m_labelId = Frame::labelId(m_text, "chip");
}
bool Chip::checked() const { return m_checked; }
void Chip::setChecked(bool checked) { m_checked = checked; }
ChipVariant Chip::variant() const { return m_variant; }
void Chip::setVariant(ChipVariant variant) { m_variant = variant; }
const std::string& Chip::icon() const { return m_icon; }
void Chip::setIcon(std::string icon) { m_icon = std::move(icon); }
bool Chip::dismissible() const { return m_dismissible; }
void Chip::setDismissible(bool dismissible) { m_dismissible = dismissible; }

std::optional<ImVec2> Chip::intrinsicSize(const Frame&, float) {
    return skin().chipSize(m_labelId.c_str(), m_checked, m_variant, appIcon(m_icon), m_dismissible);
}

} // namespace imlui
