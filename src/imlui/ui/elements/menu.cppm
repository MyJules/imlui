// Menu: a menu-bar menu with Material menu styling, as a typed element. The same element is the popup of a
// `menu` prop (Frame::attachMenu renders its children in an anchored menu).
export module imlui.ui.elements.menu;

import std;

import imgui;
import imlui.controls;
import imlui.skin;
import imlui.types.element;
import imlui.types.frame;
import imlui.types.type_builder;

export namespace imlui {

/// In a MenuBar, a title that opens the children (MenuItems, Dividers, Menus) as a Material menu; inside a menu,
/// a submenu. As a Button's or IconButton's `menu`, the button opens its children (Frame::attachMenu).
///
/// Props:   title = "", split = false
/// Signals: onClicked(self) (a split submenu's label part was chosen)
///
/// A submenu with `split` is a split row (Fluent's MenuSplitGroup): its label part is chosen like a MenuItem
/// (onClicked, the menu closes), and a part after a divider opens the submenu.
class Menu final : public Element {
public:
    /// The menu's minimum width (dp), Material's.
    static constexpr float minWidth = 112.0f;

    static void declare(TypeBuilder<Menu>& type);

    void render(Frame& frame) override;

    [[nodiscard]] const std::string& title() const;
    void setTitle(std::string title);
    [[nodiscard]] bool split() const;
    void setSplit(bool split);

private:
    std::string m_title;
    std::string m_labelId = Frame::labelId("", "menu"); ///< `m_title###menu`, rebuilt when it changes
    bool m_split = false;
};

} // namespace imlui

module :private;

namespace imlui {

void Menu::declare(TypeBuilder<Menu>& type) {
    type.doc("A menu of `MenuItem`s, `Divider`s, nested `Menu`s (submenus), `Repeater`s, ...: in a `MenuBar` a title "
             "that opens it, inside a menu a submenu, and as a `Button`'s or `IconButton`'s `menu` a dropdown under "
             "the button.\n"
             "As wide as its widest row (at least 112dp; a row at least 160dp).")
        .property("title", &Menu::title, &Menu::setTitle)
        .doc("The title in a menu bar, or the submenu's label.")
        .property("split", &Menu::split, &Menu::setSplit)
        .doc("A submenu only: `true` splits its row (Fluent's MenuSplitGroup). The label part is chosen like a "
             "`MenuItem` (`onClicked`, the menu closes); the chevron part after a divider opens the submenu.")
        .signal<>("onClicked")
        .doc("Called when a `split` submenu's label part is chosen, by a click, a tap or Enter or Space. It has no "
             "`x`, `y`, unlike the common `onClicked`.");
}

void Menu::render(Frame& frame) {
    const std::string& label = m_labelId;
    if (!m_split) {
        if (skin().beginMenu(label.c_str(), frame.dp(minWidth))) {
            frame.renderChildren();
            skin().endMenu();
        }
        return;
    }
    const SplitMenuResult r = skin().beginSplitMenu(label.c_str(), frame.dp(minWidth));
    if (r.open) {
        frame.renderChildren();
        skin().endMenu();
    }
    if (r.clicked) emit("onClicked");
}

const std::string& Menu::title() const { return m_title; }
void Menu::setTitle(std::string title) {
    m_title = std::move(title);
    m_labelId = Frame::labelId(m_title, "menu");
}
bool Menu::split() const { return m_split; }
void Menu::setSplit(bool split) { m_split = split; }

} // namespace imlui
