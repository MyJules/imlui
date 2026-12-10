// The controls an md:: widget draws inside another one: a snackbar's close button, a spin box's steppers, a dropdown's
// menu and rows, a color field's hex box, a date or time popup's actions.
//
// The widgets are below the skins (the skins import them), so a composite can't call skin().iconButton(). It calls
// NestedControls::current() instead: the innermost push()'s controls, else Material's (the md:: widgets). The Skin base
// class pushes itself, behind this interface, around each composite it forwards to md::, so a skin that overrides
// iconButton() restyles the spin box's steppers too, and the composite stays Material around them. A direct md:: call
// outside a skin (another skin reusing an md:: helper) draws Material's nested controls, as it draws Material's tokens.
export module imlui.skin.material.nested_controls;

import std;

import imgui;
import imlui.color;
import imlui.controls;
import imlui.skin.material.button;
import imlui.skin.material.menu;
import imlui.widgets.menu;
import imlui.skin.material.text_field;
import imlui.widgets.text_field;

export namespace imlui::md {

/// The controls a composite md:: widget nests. Each function has the parameters of the Skin function of the same
/// name; the base class's bodies are the md:: widgets (Material).
class NestedControls {
public:
    NestedControls() = default;
    virtual ~NestedControls() = default;
    NestedControls(const NestedControls&) = delete;
    NestedControls& operator=(const NestedControls&) = delete;
    NestedControls(NestedControls&&) = delete;
    NestedControls& operator=(NestedControls&&) = delete;

    virtual bool button(const char* label, ButtonVariant variant, ImVec2 size, std::string_view iconName) const;
    [[nodiscard]] virtual ImVec2 buttonSize(const char* label, ButtonVariant variant, ImVec2 size,
                                            std::string_view iconName) const;
    virtual bool iconButton(const char* id, std::string_view iconName, IconButtonVariant variant, bool toggle,
                            bool selected, std::optional<Color> tint) const;
    [[nodiscard]] virtual ImVec2 iconButtonSize() const;
    virtual TextFieldResult textField(const char* id, std::string& value, const TextFieldOptions& o) const;
    virtual bool menuItem(const char* id, const MenuItemOptions& o) const;
    virtual bool beginAnchoredMenu(const char* popupId, ImVec2 a, ImVec2 b, float minWidth) const;
    virtual void endAnchoredMenu() const;

    /// The nested controls now: the innermost push()'s, else Material's.
    [[nodiscard]] static const NestedControls& current();
    /// Makes `controls` the nested controls until pop(). `controls` must outlive the scope. Main thread only.
    static void push(const NestedControls& controls);
    static void pop();
};

} // namespace imlui::md

module :private;

namespace imlui::md {

namespace {

std::vector<const NestedControls*> stack; // main thread only, like all ImGui code; as deep as the composites nest

} // namespace

bool NestedControls::button(const char* label, ButtonVariant variant, ImVec2 size, std::string_view iconName) const {
    return md::button(label, variant, size, iconName);
}
ImVec2 NestedControls::buttonSize(const char* label, ButtonVariant variant, ImVec2 size,
                                  std::string_view iconName) const {
    return md::buttonSize(label, variant, size, iconName);
}
bool NestedControls::iconButton(const char* id, std::string_view iconName, IconButtonVariant variant, bool toggle,
                                bool selected, std::optional<Color> tint) const {
    return md::iconButton(id, iconName, variant, toggle, selected, tint);
}
ImVec2 NestedControls::iconButtonSize() const { return md::iconButtonSize(); }
TextFieldResult NestedControls::textField(const char* id, std::string& value, const TextFieldOptions& o) const {
    return md::textField(id, value, o);
}
bool NestedControls::menuItem(const char* id, const MenuItemOptions& o) const { return md::menuItem(id, o); }
bool NestedControls::beginAnchoredMenu(const char* popupId, ImVec2 a, ImVec2 b, float minWidth) const {
    return md::beginAnchoredMenu(popupId, a, b, minWidth);
}
void NestedControls::endAnchoredMenu() const { md::endAnchoredMenu(); }

const NestedControls& NestedControls::current() {
    static const NestedControls material;
    return stack.empty() ? material : *stack.back();
}

void NestedControls::push(const NestedControls& controls) { stack.push_back(&controls); }

void NestedControls::pop() {
    if (!stack.empty()) stack.pop_back();
}

} // namespace imlui::md
