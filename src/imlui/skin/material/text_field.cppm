// Material text field (filled or outlined) with floating label, icons and supporting text, around the core's input
// logic (imlui.widgets.text_field).
export module imlui.skin.material.text_field;

import std;

import imgui;
import imlui.color;
import imlui.controls;
import imlui.input.keyboard;
import imlui.runtime.focus_request;
import imlui.runtime.frame_request;
import imlui.runtime.owned_windows;
import imlui.skin.material.field;
import imlui.theme.dpi;
import imlui.theme.icons;
import imlui.theme.scheme;
import imlui.theme.typography;
import imlui.skin.material.common;
import imlui.widgets.field;
import imlui.widgets.text_field;

export namespace imlui::md {

/// Material text field (filled or outlined) with floating label, icons and supporting text.
TextFieldResult textField(const char* id, std::string& value, const TextFieldOptions& o);
/// The size of textField() with the same options (`o.width` resolved like itemWidth()).
[[nodiscard]] ImVec2 textFieldSize(const TextFieldOptions& o);

} // namespace imlui::md

module :private;

namespace imlui::md {

namespace {

/// A text field's measurements.
struct TextFieldLayout {
    float w = 0.0f;
    float h = 0.0f;
    float lineH = 0.0f;  ///< the input's line (bodyLarge; a multiline input's is a line height)
    float inputY = 0.0f; ///< the input's top, from the container's
    bool trail = false;  ///< a trailing icon button (also a password's visibility toggle)
    ImVec2 size;         ///< the whole: the container, what overhangs it (a tall font, a short multiline field), the
                         ///< supporting text below
};

TextFieldLayout textFieldLayout(const TextFieldOptions& o) {
    TextFieldLayout l;
    l.w = layout::itemWidth(o.width, dp(280));
    l.h = o.multiline ? (o.height > 0 ? o.height : dp(120)) : controlHeight(16);
    l.trail = showsIcon(widgets::textFieldTrailingIcon(o, false));
    // GetFontSize() inside the font pushed for the input, without the push.
    l.lineH = o.multiline ? multilinePixels(TextStyle::BodyLarge) : linePixels(TextStyle::BodyLarge);
    const bool hasLabel = !o.label.empty();
    if (o.multiline) l.inputY = (hasLabel && !o.outlined) ? dp(24) : dp(16);
    // Under the floating label: a 24dp line 8dp above the bottom (at 24dp in Material's 56dp field), closer in a
    // shorter field, centered in one too short for a floating label (field::filledLayout).
    else if (hasLabel && !o.outlined && l.h >= dp(56))
        l.inputY = l.h - dp(32) + (dp(24) - l.lineH) * 0.5f;
    else if (hasLabel && !o.outlined)
        l.inputY = field::filledLayout(l.h).lineCenter - l.lineH * 0.5f;
    else
        l.inputY = (l.h - l.lineH) * 0.5f;
    // The items textField() submits: the input (at least a line), the trailing button, the container's dummy and
    // the supporting text's below it. The group takes an item placed inside it down to where ImGui's ItemSize puts
    // the next line (whole pixels: the end plus the item spacing, truncated) less that spacing: the field's top is at
    // a whole pixel (where layouts place it), so an end at a fraction of a pixel counts truncated. (The container's
    // dummy is the group's last item, whose rect counts as it is.)
    const auto inGroup = [](float end, float spacing) { return std::trunc(end + spacing) - spacing; };
    const float spacing = ImGui::GetStyle().ItemSpacing.y;
    // (The margin around a single line, field::inputMargin(), stays inside the container.)
    const float input =
        inGroup(o.multiline ? l.inputY + std::max(l.h - l.inputY - dp(8), l.lineH) : l.inputY + l.lineH, spacing);
    // The button is submitted with no item spacing (textFieldTrailingButton()).
    const float button = l.trail ? inGroup((o.multiline ? dp(4) : (l.h - dp(48)) * 0.5f) + dp(48), 0.0f) : 0.0f;
    l.size = {l.w, std::max({l.h, input, button})};
    if (!o.supporting.empty()) l.size.y = std::max(l.size.y, l.h + dp(20));
    return l;
}

} // namespace

ImVec2 textFieldSize(const TextFieldOptions& o) { return textFieldLayout(o).size; }

TextFieldResult textField(const char* id, std::string& value, const TextFieldOptions& o) {
    const Scheme& s = widgets::scheme();
    TextFieldResult res;
    const TextFieldLayout l = textFieldLayout(o);
    const float w = l.w, h = l.h;
    const bool hasLabel = !o.label.empty();
    const bool lead = showsIcon(o.leadingIcon);
    ImGui::PushID(id);
    widgets::TextFieldState st = widgets::textFieldState();
    // Password fields get a visibility toggle unless another trailing icon was asked for.
    const std::string_view trailing = widgets::textFieldTrailingIcon(o, st.reveal);
    const bool trail = l.trail;

    widgets::field::FieldFrame f;
    f.p = ImGui::GetCursorScreenPos();
    f.w = w;
    f.h = h;
    f.outlined = o.outlined;
    f.inputX = f.p.x + (lead ? dp(52) : controlPadding(16));
    // At least a pixel, also in a field narrower than its insets: ImGui takes a width <= 0 as "the available width
    // minus that", which would stretch the input past the field, over its siblings.
    f.inputW = std::max(1.0f, w - (f.inputX - f.p.x) - (trail ? dp(52) : controlPadding(16)));

    st.boxMin = f.p;
    st.boxMax = {f.p.x + w, f.p.y + h};
    ImGui::BeginGroup();
    field::drawFieldBackground(f, st.focused, widgets::field::containerHovered(f), widgets::field::scopeDisabled());
    // Body text at bodyLarge, vertically placed per variant.
    const float lineH = l.lineH, inputY = l.inputY;
    const float margin = o.multiline ? 0.0f : widgets::field::inputMargin(h, inputY, TextStyle::BodyLarge);
    if (o.multiline)
        pushMultilineFont(TextStyle::BodyLarge);
    else
        pushFont(TextStyle::BodyLarge);

    ImGui::SetCursorScreenPos({f.inputX, f.p.y + inputY - margin});
    ImGui::PushStyleColor(ImGuiCol_FrameBg, Color{0, 0, 0, 0}.vec4());
    ImGui::PushStyleColor(ImGuiCol_FrameBgHovered, Color{0, 0, 0, 0}.vec4());
    ImGui::PushStyleColor(ImGuiCol_FrameBgActive, Color{0, 0, 0, 0}.vec4());
    ImGui::PushStyleColor(ImGuiCol_InputTextCursor, (o.error ? s.error : s.primary).vec4());
    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, {0, margin});
    // A multiline input is at least a line, also in a short field: ImGui takes a height <= 0 as "the available height
    // minus that", which would grow the input to the window's height. With a label, the placeholder shows only while
    // editing (the label sits where it would).
    const float inputH = o.multiline ? std::max(h - inputY - dp(8), lineH) : 0.0f;
    const std::string_view hint =
        (!o.placeholder.empty() && (!hasLabel || st.focused)) ? std::string_view{o.placeholder} : std::string_view{};
    widgets::textFieldInput(st, value, o, {f.inputW, inputH}, hint, res);
    const bool active = st.active, dis = st.disabled;
    bool hovered = st.hovered;
    ImGui::PopStyleVar();
    ImGui::PopStyleColor(4);
    ImGui::PopFont();

    // Clicking anywhere in the container (but the trailing icon) focuses the input, on the next frame.
    const bool claimContainer =
        o.opener != FieldOpener::Button && widgets::textFieldContainerClick(st, f, trail, f.p.x + w - dp(50));
    if (claimContainer) hovered = true;
    if (trail) {
        ImGui::SetCursorScreenPos({f.p.x + w - dp(48) - dp(2), f.p.y + (o.multiline ? dp(4) : (h - dp(48)) * 0.5f)});
        widgets::textFieldTrailingButton(st, o, {dp(48), dp(48)}, res);
    }
    field::drawFieldDecor(f, field::requiredLabel(o.label, o.field.required), active, hovered, !value.empty(), o.error,
                          dis, o.leadingIcon, trailing, ImGui::GetID("##lbl"), o.multiline);
    widgets::textFieldClaimHover(claimContainer);

    ImGui::SetCursorScreenPos(f.p);
    ImGui::Dummy({w, h});
    if (!o.supporting.empty()) {
        ImVec2 sp = ImGui::GetCursorScreenPos();
        field::drawSupporting({f.p.x, f.p.y + h}, w, o.supporting, o.error, dis);
        ImGui::SetCursorScreenPos({sp.x, f.p.y + h});
        ImGui::Dummy({w, dp(20)});
    }
    ImGui::EndGroup();
    ImGui::PopID();
    return res;
}

} // namespace imlui::md
