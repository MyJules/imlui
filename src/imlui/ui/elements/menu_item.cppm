// MenuItem: one menu row, as a typed element. Items sharing a `group` value act as one radio group
// (imlui.ui.radio_peers), with the RadioButtons of that group.
export module imlui.ui.elements.menu_item;

import std;

import imlui.controls;
import imlui.widgets;
import imlui.skin;
import imlui.types.element;
import imlui.types.frame;
import imlui.types.type_builder;
import imlui.types.type_info;
import imlui.ui.radio_peers;
import imlui.theme.icons;

export namespace imlui {

/// One item of a Menu.
///
/// Props:   text = "" (positional), icon = "", shortcut = "", subText = "", checked = false
/// Raw:     group (read by the Lua constructor)
/// Signals: onTriggered(self)
/// Two-way: checked (checkable items)
///
/// An item that has a `checked` prop at all (a value, a binding or a bind()) or a `group` is checkable: it shows a
/// check mark while checked and keeps the menu open when chosen. A `checked` item toggles; a `group` item (a radio
/// item) is set, and the other members of its group are unchecked. Other items close the menu. While any item of a
/// menu is checkable, every item of it keeps the checkmark slot (Material: the icon slot), so labels line up. The
/// icon slot is reserved when the item has an `icon` prop.
class MenuItem final : public Element {
public:
    static void declare(TypeBuilder<MenuItem>& type);

    void render(Frame& frame) override;

    [[nodiscard]] const std::string& text() const;
    void setText(std::string text);
    [[nodiscard]] const std::string& icon() const;
    void setIcon(std::string icon);
    /// Trailing text, e.g. "Ctrl+S".
    [[nodiscard]] const std::string& shortcut() const;
    void setShortcut(std::string shortcut);
    /// A second line under the label.
    [[nodiscard]] const std::string& subText() const;
    void setSubText(std::string subText);
    [[nodiscard]] bool checked() const;
    void setChecked(bool checked);

private:
    std::string m_text;
    std::string m_icon;
    std::string m_shortcut;
    std::string m_subText;
    bool m_checked = false;
};

} // namespace imlui

module :private;

namespace imlui {

void MenuItem::declare(TypeBuilder<MenuItem>& type) {
    type.doc("One row of a `Menu`: a leading icon, a `bodyLarge` label (and a `subText` line under it) and a trailing "
             "shortcut text. Choosing it closes the menu, except for a checkable item (one with a `checked` prop or "
             "a `group`).\n"
             "`MenuItem { \"Open\", shortcut = \"Ctrl+O\" }` sets `text`.")
        .property("text", &MenuItem::text, &MenuItem::setText)
        .doc("The label (`bodyLarge`). The positional value: `MenuItem { \"Open\" }`.")
        .property("icon", &MenuItem::icon, &MenuItem::setIcon)
        .doc("A leading icon name. Having the prop at all (even `\"\"`) reserves the icon slot, so labels line up.")
        .property("shortcut", &MenuItem::shortcut, &MenuItem::setShortcut)
        .doc("Trailing text, e.g. `\"Ctrl+S\"`. Display only: it doesn't bind the key.")
        .property("subText", &MenuItem::subText, &MenuItem::setSubText)
        .doc("A second line under the label, in secondary text (Fluent: caption, neutralForeground3; Material: "
             "`bodyMedium`, onSurfaceVariant). The row grows by its line.")
        .property("checked", &MenuItem::checked, &MenuItem::setChecked)
        .doc("**Two-way.** Having the prop at all (a value, a binding or a `bind(...)`) makes the item checkable: it "
             "shows a check mark while checked (Fluent: in the menu's checkmark slot; Material: in the icon slot, "
             "instead of `icon`), toggles on click (a `group` item is set instead) and keeps the menu open. While "
             "any item of a menu is checkable, every item of it keeps that slot.")
        .signal<>("onTriggered")
        .doc("Called when the item is chosen (after a checkable item toggled `checked`).")
        .defaultProperty("text");
    type.rawProperty("group", "string|number|boolean|table", RawRead::ValueOnly)
        .doc("Lua side, read when the element is created. Makes the item a radio item: choosing it sets `checked` to "
             "`true` and writes `checked = false` to the other MenuItems and RadioButtons with the same `group` value "
             "(through their `bind`s; a function binding is left alone).");
}

void MenuItem::render(Frame& frame) {
    // Whether the props exist at all (not their values) decides checkability and the icon slot.
    const bool radio = inRadioGroup(frame.node());
    const bool checkable = radio || frame.node().has("checked");
    const MenuItemOptions o{.label = m_text,
                            .icon = appIcon(m_icon),
                            .shortcut = m_shortcut,
                            .subText = m_subText,
                            .reserveIcon = frame.node().has("icon"),
                            .checkable = checkable,
                            .checked = m_checked,
                            .selected = false,
                            .closeOnClick = !checkable};
    if (skin().menuItem("##mi", o)) {
        if (radio) {
            m_checked = true;
            notify("checked");
            uncheckRadioPeers(frame.node());
        } else if (checkable) {
            m_checked = !m_checked;
            notify("checked");
        }
        emit("onTriggered");
    }
}

const std::string& MenuItem::text() const { return m_text; }
void MenuItem::setText(std::string text) { m_text = std::move(text); }
const std::string& MenuItem::icon() const { return m_icon; }
void MenuItem::setIcon(std::string icon) { m_icon = std::move(icon); }
const std::string& MenuItem::shortcut() const { return m_shortcut; }
void MenuItem::setShortcut(std::string shortcut) { m_shortcut = std::move(shortcut); }
const std::string& MenuItem::subText() const { return m_subText; }
void MenuItem::setSubText(std::string subText) { m_subText = std::move(subText); }
bool MenuItem::checked() const { return m_checked; }
void MenuItem::setChecked(bool checked) { m_checked = checked; }

} // namespace imlui
