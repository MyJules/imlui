// Shared plumbing of text-field-like controls (text field, dropdown, spin box):
// container, floating label, icons, indicator and supporting text.
export module imlui.widgets.field;

import std;

import imgui;
import imlui.color;
import imlui.theme.dpi;
import imlui.theme.scheme;
import imlui.theme.typography;
import imlui.theme.icons;
import imlui.widgets.common;

export namespace imlui::widgets::field {

/// Geometry of a field container.
struct FieldFrame {
    ImVec2 p; ///< top-left of the container
    float w = 0, h = 0;
    float inputX = 0; ///< where content starts
    float inputW = 0; ///< content width
    bool outlined = false;
};






/// True inside ImGui::BeginDisabled() (usable before the item is submitted): the disabled item flag, not the style
/// alpha, which a theme may lower (Alpha) or leave at 1 when disabled (DisabledAlpha).
[[nodiscard]] bool scopeDisabled();

/// True when the mouse is over the field's container in its window or a child of it (a multiline input), and not
/// under a popup or another window, nor while another item is held: the field's hover before its input is submitted.
[[nodiscard]] bool containerHovered(const FieldFrame& f);


/// The margin a single-line input keeps above and below its line (as its FramePadding), its top that much higher: ImGui
/// clips the text to the input, and letters reach outside their line (lineOverhang()). As much of it as a container `h`
/// tall leaves around the line at `inputY`.
[[nodiscard]] float inputMargin(float h, float inputY, TextStyle style);

/// ImGui InputText resize callback for a `std::string*` passed as user data.
int inputResizeCallback(ImGuiInputTextCallbackData* data);

} // namespace imlui::widgets::field

module :private;

namespace imlui::widgets::field {

bool scopeDisabled() {
    return (ImGui::GetCurrentContext()->CurrentItemFlags & ImGuiItemFlags_Disabled) != 0 && !inertOnly();
}

bool containerHovered(const FieldFrame& f) {
    // Child windows (a multiline input) count, but not popups opened from this window (a menu over the field).
    return ImGui::IsWindowHovered(ImGuiHoveredFlags_ChildWindows | ImGuiHoveredFlags_NoPopupHierarchy) &&
           ImGui::IsMouseHoveringRect(f.p, {f.p.x + f.w, f.p.y + f.h});
}

float inputMargin(float h, float inputY, TextStyle style) {
    const float room = std::floor(std::min(inputY, h - inputY - linePixels(style)));
    return std::clamp(room, 0.0f, lineOverhang(style));
}

int inputResizeCallback(ImGuiInputTextCallbackData* data) {
    if (data->EventFlag == ImGuiInputTextFlags_CallbackResize) {
        auto* str = static_cast<std::string*>(data->UserData);
        str->resize(static_cast<std::size_t>(data->BufTextLen));
        data->Buf = str->data();
    }
    return 0;
}

} // namespace imlui::widgets::field
