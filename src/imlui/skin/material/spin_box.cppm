// Material spin box: a text field with step buttons, around the core's spin box logic (imlui.widgets.spin_box).
export module imlui.skin.material.spin_box;

import std;

import imgui;
import imlui.color;
import imlui.controls;
import imlui.input.keyboard;
import imlui.runtime.owned_windows;
import imlui.skin.material.field;
import imlui.theme.dpi;
import imlui.theme.typography;
import imlui.skin.material.common;
import imlui.widgets.field;
import imlui.skin.material.nested_controls;
import imlui.widgets.slider;
import imlui.widgets.spin_box;

export namespace imlui::md {

/// Numeric field with decrement / increment icon buttons. Returns true when the value changed.
/// `fieldOptions.required` adds the asterisk to the label; `horizontal` doesn't apply (the label is in the field).
bool spinBox(const char* id, double* v, double vmin, double vmax, double step, int decimals, std::string_view label,
             float width = 0.0f, bool outlined = false, const FieldOptions& fieldOptions = {});
/// The size of spinBox() with the same `label` and `width` (resolved like itemWidth(): 0 is the natural 200dp).
[[nodiscard]] ImVec2 spinBoxSize(std::string_view label, float width, bool outlined);

} // namespace imlui::md

module :private;

namespace imlui::md {

namespace {

/// The input's top in a spin box `h` tall, for a `lineH` line.
float spinInputY(std::string_view label, bool outlined, float h, float lineH) {
    // Under a filled field's floating label: a 24dp line 8dp above the bottom, closer in a shorter field
    // (field::filledLayout).
    if (label.empty() || outlined) return (h - lineH) * 0.5f;
    if (h >= dp(56)) return h - dp(32) + (dp(24) - lineH) * 0.5f;
    return field::filledLayout(h).lineCenter - lineH * 0.5f;
}

} // namespace

ImVec2 spinBoxSize(std::string_view label, float width, bool outlined) {
    const float w = layout::itemWidth(width == 0.0f ? dp(200) : width, dp(200));
    const float h = controlHeight(16);
    const float lineH = linePixels(TextStyle::BodyLarge); // GetFontSize() inside pushFont(BodyLarge), without the push
    // The container, and the input on its line (taller only with a large font).
    return {w, std::max(h, spinInputY(label, outlined, h, lineH) + lineH)};
}

bool spinBox(const char* id, double* v, double vmin, double vmax, double step, int decimals, std::string_view label,
             float width, bool outlined, const FieldOptions& fieldOptions) {
    const float w = spinBoxSize(label, width, outlined).x;
    const float h = controlHeight(16);
    ImGui::PushID(id);
    ImGui::BeginGroup();
    widgets::field::FieldFrame f;
    f.p = ImGui::GetCursorScreenPos();
    f.w = w;
    f.h = h;
    f.outlined = outlined;
    f.inputX = f.p.x + controlPadding(16);
    // The steppers are the skin's icon buttons (NestedControls): a skin overriding iconButton() restyles them.
    const NestedControls& nested = NestedControls::current();
    const ImVec2 stepper = nested.iconButtonSize();
    const float buttons = 2.0f * stepper.x; // decrement, increment
    // At least a pixel, also in a box narrower than its insets: ImGui takes a width <= 0 as "the available width minus
    // that", which would stretch the input past the box, over its siblings.
    f.inputW = std::max(1.0f, w - controlPadding(16) - buttons);
    const double old = *v;
    int steps = 0;
    // The input's focus from the last frame: the container is drawn before the input, to stay under its text.
    field::drawFieldBackground(f, widgets::spinBoxFocused(), widgets::field::containerHovered(f),
                               widgets::field::scopeDisabled());

    pushFont(TextStyle::BodyLarge);
    const float lineH = linePixels(TextStyle::BodyLarge);
    const float inputY = spinInputY(label, outlined, h, lineH);
    const float margin = widgets::field::inputMargin(h, inputY, TextStyle::BodyLarge);
    ImGui::SetCursorScreenPos({f.inputX, f.p.y + inputY - margin});
    ImGui::PushStyleColor(ImGuiCol_FrameBg, Color{0, 0, 0, 0}.vec4());
    ImGui::PushStyleColor(ImGuiCol_FrameBgHovered, Color{0, 0, 0, 0}.vec4());
    ImGui::PushStyleColor(ImGuiCol_FrameBgActive, Color{0, 0, 0, 0}.vec4());
    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, {0, margin});
    const widgets::SpinBoxInput in = widgets::spinBoxInput(v, decimals, f.inputW);
    ImGui::PopStyleVar();
    ImGui::PopStyleColor(3);
    ImGui::PopFont();

    field::drawFieldDecor(f, field::requiredLabel(label, fieldOptions.required), in.active, in.hovered, true, false,
                          in.disabled, {}, {}, ImGui::GetID("##lbl"), false);
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, {0, 0});
    ImGui::SetCursorScreenPos({f.p.x + w - buttons - dp(2), f.p.y + (h - stepper.y) * 0.5f});
    // BeginDisabled() only when disabled: BeginDisabled(false) still counts on ImGui's disabled stack, which an
    // exiting element's inert scope reads (inertOnly) to keep its controls from looking disabled.
    const bool atMin = *v <= vmin, atMax = *v >= vmax;
    if (atMin) ImGui::BeginDisabled();
    if (nested.iconButton("##dec", "remove", IconButtonVariant::Standard, false, false, {})) steps = -1;
    if (atMin) ImGui::EndDisabled();
    ImGui::SameLine(0, 0);
    if (atMax) ImGui::BeginDisabled();
    if (nested.iconButton("##inc", "add", IconButtonVariant::Standard, false, false, {})) steps = 1;
    if (atMax) ImGui::EndDisabled();
    ImGui::PopStyleVar();
    const bool changed = widgets::spinBoxApply(v, old, steps, step, vmin, vmax);

    ImGui::SetCursorScreenPos(f.p);
    ImGui::Dummy({w, h});
    ImGui::EndGroup();
    ImGui::PopID();
    return changed;
}

} // namespace imlui::md
