// Material color field: a field showing the color and its hex value, with the core's picker (imlui.widgets.color_field)
// in an anchored popup.
export module imlui.skin.material.color_field;

import std;

import imgui;
import imlui.color;
import imlui.controls;
import imlui.runtime.layout_box;
import imlui.runtime.owned_windows;
import imlui.skin.material.field;
import imlui.theme.dpi;
import imlui.theme.scheme;
import imlui.theme.typography;
import imlui.widgets.anchored_popup;
import imlui.widgets.color_field;
import imlui.skin.material.common;
import imlui.widgets.field;
import imlui.skin.material.nested_controls;

export namespace imlui::md {

/// Color swatch + hex, opening a picker popup. `c` is edited in place. Returns true when it changed.
/// `fieldOptions.required` adds the asterisk to the label; `horizontal` doesn't apply (the label is in the field).
bool colorField(const char* id, Color* c, std::string_view label, bool alpha, float width = 0.0f,
                const FieldOptions& fieldOptions = {});
/// The size of colorField() with the same color, label, `width` (resolved like itemWidth()) and field options.
[[nodiscard]] ImVec2 colorFieldSize(Color c, std::string_view label, float width = 0.0f,
                                    const FieldOptions& fieldOptions = {});

} // namespace imlui::md

module :private;

namespace imlui::md {

namespace {

/// colorFieldSize() for a color whose toHex() is `hex`.
ImVec2 colorFieldSizeOf(std::string_view hex, std::string_view label, float width) {
    const float natural =
        dp(8) + dp(40) + dp(16) +
        std::max(draw::measure(TextStyle::BodyLarge, hex).x, draw::measure(TextStyle::BodySmall, label).x) + dp(16) +
        dp(24) + dp(16);
    return {layout::itemWidth(width, natural), controlHeight(16)};
}

} // namespace

ImVec2 colorFieldSize(Color c, std::string_view label, float width, const FieldOptions& fieldOptions) {
    return colorFieldSizeOf(toHex(c), field::requiredLabel(label, fieldOptions.required), width);
}

bool colorField(const char* id, Color* c, std::string_view rawLabel, bool alpha, float width,
                const FieldOptions& fieldOptions) {
    const Scheme& s = widgets::scheme();
    const std::string label = field::requiredLabel(rawLabel, fieldOptions.required);
    std::string hex = toHex(*c);
    const ImVec2 size = colorFieldSizeOf(hex, label, width);
    const float w = size.x, h = size.y;
    ImGui::PushID(id);
    ImVec2 p = ImGui::GetCursorScreenPos();
    const bool clicked = widgets::navButton("##swatch", {w, h});
    const bool dis = widgets::itemDisabled();
    const bool hov = ImGui::IsItemHovered(), act = ImGui::IsItemActive();
    const ImGuiID iid = ImGui::GetItemID();
    const bool focused = widgets::focusVisible();
    if (clicked) ImGui::OpenPopup("##picker");
    const bool open = ImGui::IsPopupOpen("##picker");

    ImDrawList* dl = ImGui::GetWindowDrawList();
    const float rnd = dp(widgets::shape().medium);
    // strokeWidth, inputUnderlineWidth while open (unless inputUnderline is off).
    const float th = open ? focusedIndicatorWidth(strokeWidth()) : strokeWidth();
    if (th > 0)
        draw::strokeRoundRect(dl, p, {p.x + w, p.y + h}, rnd,
                              dis ? md::disabledContainer() : (open ? s.primary : s.outlineVariant), th);
    if (!dis) drawStateLayer(dl, {p, {p.x + w, p.y + h}, rnd}, s.onSurface, {iid, hov, act, focused});
    const float dy = (h - dp(56)) * 0.5f; // the content is centered: Material's 56dp field, moved
    const ImVec2 sw{p.x + dp(8), p.y + dy + dp(8)};
    draw::fillRoundRect(dl, sw, {sw.x + dp(40), sw.y + dp(40)}, dp(widgets::shape().small), c->withAlpha(1.0f));
    draw::strokeRoundRect(dl, sw, {sw.x + dp(40), sw.y + dp(40)}, dp(widgets::shape().small), s.outlineVariant, dp(1));
    const float tx = sw.x + dp(40) + dp(16);
    // The label and the hex end 16dp before the palette icon, cut with an ellipsis in a field narrower than they are.
    const float room = p.x + w - dp(16) - dp(24) - dp(16) - tx;
    if (!label.empty()) {
        // A cut label keeps its asterisk (field::fitLabel()).
        const std::string shown = field::fitLabel(font(TextStyle::BodySmall), fontPixels(TextStyle::BodySmall),
                                                  rawLabel, fieldOptions.required, room);
        if (!shown.empty())
            draw::drawText(dl, TextStyle::BodySmall, {tx, p.y + dy + dp(9)},
                           dis ? md::disabledContent() : s.onSurfaceVariant, shown);
        draw::drawTextFit(dl, TextStyle::BodyLarge, {tx, p.y + dy + dp(26)}, room,
                          dis ? md::disabledContent() : s.onSurface, hex);
    } else {
        draw::drawTextFit(dl, TextStyle::BodyLarge, {tx, draw::textTop(TextStyle::BodyLarge, p.y + h * 0.5f)}, room,
                          dis ? md::disabledContent() : s.onSurface, hex);
    }
    draw::drawIcon(dl, "palette", {p.x + w - dp(16) - dp(12), p.y + h * 0.5f}, 24.0f,
                   dis ? md::disabledContent() : s.onSurfaceVariant);
    if (focused) focusRing(dl, p, {p.x + w, p.y + h}, rnd);

    bool changed = false;
    // Picker (240dp) + 16dp padding on each side: the width assumed before the first open.
    const widgets::AnchoredPopup anchored =
        widgets::placeAnchoredPopup("##picker", p, {p.x + w, p.y + h}, dp(240) + dp(32), dp(4));
    ImGui::PushStyleColor(ImGuiCol_PopupBg, s.surfaceContainerHigh.vec4());
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, {dp(16), dp(16)});
    ImGui::PushStyleVar(ImGuiStyleVar_PopupRounding, dp(widgets::shape().large));
    ImGui::PushStyleVar(ImGuiStyleVar_PopupBorderSize, surfaceOutline());
    const bool popup = ImGui::BeginPopup("##picker", ImGuiWindowFlags_NoMove);
    if (popup) windows::note(); // the picker's window, the element's
    ImGui::PopStyleVar(3);
    ImGui::PopStyleColor();
    widgets::trackAnchoredPopup(anchored, popup);
    if (popup) {
        // The hex box is the skin's text field (NestedControls): a skin overriding textField() restyles it.
        changed = widgets::colorPickerBody(c, hex, alpha, dp(240), [](std::string& value, const TextFieldOptions& o) {
            return NestedControls::current().textField("##hex", value, o);
        });
        ImGui::EndPopup();
    }
    ImGui::PopID();
    return changed;
}

} // namespace imlui::md
