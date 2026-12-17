// MenuItem: one menu row, as a typed element. Items sharing a `group` value act as one radio group
// (imlui.ui.radio_peers), with the RadioButtons of that group.
export module imlui.ui.elements.menu_item;

import std;

import imlui.controls;
import imlui.input.key_chord;
import imlui.input.key_label;
import imlui.lua.errors;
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
/// Props:   text = "" (positional), icon = "", keys = "", supportingText = "", checked = false
/// Raw:     group (read by the Lua constructor)
/// Signals: onClicked(self) (by the mouse, a touch or the keyboard; after a checkable item's `checked` was written)
/// Two-way: checked (checkable items)
///
/// An item that has a `checked` prop at all (a value, a binding or a bind()) or a `group` is checkable: it shows a
/// check mark while checked and keeps the menu open when chosen. A `checked` item toggles; a `group` item (a radio
/// item) is set, and the other members of its group are unchecked. Other items close the menu. While any item of a
/// menu is checkable, every item of it keeps the checkmark slot (Material: the icon slot), so labels line up. The
/// icon slot is reserved when the item has an `icon` prop. `keys` is a chord ("Ctrl+O"), shown as keyLabel() labels
/// it where the app runs; it binds nothing (a Shortcut element does), and one it can't read is reported.
class MenuItem final : public Element {
public:
    static void declare(TypeBuilder<MenuItem>& type);

    void render(Frame& frame) override;

    [[nodiscard]] const std::string& text() const;
    void setText(std::string text);
    [[nodiscard]] const std::string& icon() const;
    void setIcon(std::string icon);
    /// The chord shown at the end, as written ("Ctrl+S").
    [[nodiscard]] const std::string& keys() const;
    /// Reads the chord; one it can't read is reported and shows nothing.
    void setKeys(std::string keys);
    /// `keys` as the last frame showed them, labelled where the app runs ("Ctrl+S", "⌘S"); "" for none.
    [[nodiscard]] const std::string& shownKeys() const;
    /// A second line under the label.
    [[nodiscard]] const std::string& supportingText() const;
    void setSupportingText(std::string text);
    [[nodiscard]] bool checked() const;
    void setChecked(bool checked);

private:
    std::string m_text;
    std::string m_icon;
    std::string m_keys;
    std::optional<ShortcutInput> m_chord; ///< `keys` read
    std::string m_shownKeys;
    std::string m_supportingText;
    bool m_checked = false;
};

} // namespace imlui

module :private;

namespace imlui {

void MenuItem::declare(TypeBuilder<MenuItem>& type) {
    type.doc("One row of a `Menu`: a leading icon, a `bodyLarge` label (and a `supportingText` line under it) and its "
             "`keys` at the end. Choosing it closes the menu, except for a checkable item (one with a `checked` prop "
             "or a `group`).\n"
             "`MenuItem { \"Open\", keys = \"Ctrl+O\" }` sets `text`.")
        .property("text", &MenuItem::text, &MenuItem::setText)
        .doc("The label (`bodyLarge`). The positional value: `MenuItem { \"Open\" }`.")
        .property("icon", &MenuItem::icon, &MenuItem::setIcon)
        .doc("A leading icon name. Having the prop at all (even `\"\"`) reserves the icon slot, so labels line up.")
        .property("keys", &MenuItem::keys, &MenuItem::setKeys)
        .doc("A key chord written as a `Shortcut`'s (`\"Ctrl+S\"`), shown at the end of the row as the user presses it "
             "where the app runs (as `keyLabel()` labels it: `⌘S` on a Mac). Display only: it binds nothing, a "
             "`Shortcut` element does. A chord it can't read is reported.")
        .property("supportingText", &MenuItem::supportingText, &MenuItem::setSupportingText)
        .doc("A second line under the label, in secondary text (Fluent: caption, neutralForeground3; Material: "
             "`bodyMedium`, onSurfaceVariant). The row grows by its line.")
        .property("checked", &MenuItem::checked, &MenuItem::setChecked)
        .doc("**Two-way.** Having the prop at all (a value, a binding or a `bind(...)`) makes the item checkable: it "
             "shows a check mark while checked (Fluent: in the menu's checkmark slot; Material: in the icon slot, "
             "instead of `icon`), toggles on click (a `group` item is set instead) and keeps the menu open. While "
             "any item of a menu is checkable, every item of it keeps that slot.")
        .signal<>("onClicked")
        .doc("Called when the item is chosen, by a click, a tap or Enter or Space (after a checkable item toggled "
             "`checked`). It has no `x`, `y`, unlike the common `onClicked`.")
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
    m_shownKeys = m_chord ? keyLabel(*m_chord, currentKeyLabelOptions(frame.characters())) : "";
    const MenuItemOptions o{.label = m_text,
                            .icon = appIcon(m_icon),
                            .keys = m_shownKeys,
                            .supporting = m_supportingText,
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
        emit("onClicked");
    }
}

const std::string& MenuItem::text() const { return m_text; }
void MenuItem::setText(std::string text) { m_text = std::move(text); }
const std::string& MenuItem::icon() const { return m_icon; }
void MenuItem::setIcon(std::string icon) { m_icon = std::move(icon); }
const std::string& MenuItem::keys() const { return m_keys; }

void MenuItem::setKeys(std::string keys) {
    m_keys = std::move(keys);
    m_chord.reset();
    if (m_keys.empty()) return; // none: nothing to report
    auto input = tryParseShortcut(m_keys);
    if (!input) {
        luaui::reportError(std::format("MenuItem.keys: '{}': {}", m_keys, input.error()));
        return;
    }
    m_chord = *input;
}

const std::string& MenuItem::shownKeys() const { return m_shownKeys; }
const std::string& MenuItem::supportingText() const { return m_supportingText; }
void MenuItem::setSupportingText(std::string text) { m_supportingText = std::move(text); }
bool MenuItem::checked() const { return m_checked; }
void MenuItem::setChecked(bool checked) { m_checked = checked; }

} // namespace imlui
