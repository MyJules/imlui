// MenuBar: the window menu bar (ApplicationWindow / Window `menuBar`), as a typed element.
module;

export module imlui.ui.elements.menu_bar;

import imgui;
import imlui.types.element;
import imlui.types.frame;
import imlui.types.type_builder;

export namespace imlui {

/// The current window's ImGui menu bar, with its children (Menus) in it. No props of its own. Non-visual: it draws in
/// the window's menu bar, not in the content, so it isn't a layout item there (a group around it would end on the
/// content's first line and push the content down by the item spacing).
class MenuBar final : public Element {
public:
    static void declare(TypeBuilder<MenuBar>& type);

    void render(Frame& frame) override;
};

} // namespace imlui

module :private;

namespace imlui {

void MenuBar::declare(TypeBuilder<MenuBar>& type) {
    type.doc("A window's menu bar: give it as `ApplicationWindow.menuBar` or `Window.menuBar`. Its children are "
             "`Menu`s, shown as titles that open their menus. Non-visual: it takes no space in the window's content.")
        .nonVisual();
}

void MenuBar::render(Frame& frame) {
    if (ImGui::BeginMenuBar()) {
        frame.renderChildren();
        ImGui::EndMenuBar();
    }
}

} // namespace imlui
