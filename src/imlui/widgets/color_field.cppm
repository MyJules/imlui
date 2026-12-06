// Color field: swatch + hex value that opens a color picker popup.
export module imlui.widgets.color_field;

import std;

import imgui;
import imlui.runtime.owned_windows;
import imlui.color;
import imlui.controls;
import imlui.theme.dpi;
import imlui.theme.scheme;
import imlui.theme.typography;
import imlui.widgets.common;
import imlui.widgets.anchored_popup;
import imlui.widgets.field;
import imlui.widgets.nested_controls;
import imlui.runtime.layout_box;

export namespace imlui::md {

/// Color swatch + hex, opening a picker popup. `c` is edited in place. Returns true when it changed.
/// `fieldOptions.required` adds the asterisk to the label; `horizontal` doesn't apply (the label is in the field).
bool colorField(const char* id, Color* c, std::string_view label, bool alpha, float width = 0.0f,
                const FieldOptions& fieldOptions = {});
/// The size of colorField() with the same color, label, `width` (resolved like itemWidth()) and field options.
[[nodiscard]] ImVec2 colorFieldSize(Color c, std::string_view label, float width = 0.0f,
                                    const FieldOptions& fieldOptions = {});

/// Applies the text of a color field's hex box to `*c`. While the user types (`final` false) only a complete
/// "#RRGGBB" or "#RRGGBBAA" counts, so "#123" on the way to "#123456" isn't taken for #112233 (nor "#1234" for an
/// RGBA color); when the edit ends (`final`: Enter, or the box lost focus) the short "#RGB" and "#RGBA" count too. An
/// alpha ("#RGBA", "#RRGGBBAA") is kept only with `alpha`, else the color is opaque. Returns whether `text` was taken.
bool applyHexInput(Color* c, std::string_view text, bool final, bool alpha);

/// The hex box under the picker, drawn by the skin: textField()'s parameters but the ID ("##hex").
using HexField = std::function<TextFieldResult(std::string& value, const TextFieldOptions& o)>;
/// A color field's flyout content, shared by the skins: ImGui's color picker `width` wide and, under it, the hex box
/// (`hexField`, editing by applyHexInput()). `hex` is toHex(*c) on the way in, and is kept so when the picker
/// changes the color. Call it inside the open popup. Returns whether `*c` changed.
bool colorPickerBody(Color* c, std::string& hex, bool alpha, float width, const HexField& hexField);

} // namespace imlui::md

module :private;

namespace imlui::md {

namespace {

/// colorFieldSize() for a color whose toHex() is `hex`.
ImVec2 colorFieldSizeOf(std::string_view hex, std::string_view label, float width) {
    const float natural = dp(8) + dp(40) + dp(16) +
                          std::max(measure(TextStyle::BodyLarge, hex).x, measure(TextStyle::BodySmall, label).x) +
                          dp(16) + dp(24) + dp(16);
    return {itemWidth(width, natural), controlHeight(16)};
}

/// The hex box being edited, and its text. The box's buffer is made from the color each frame, so a short form
/// typed but not applied yet ("#123") is kept here until the edit ends. One box at a time has the keyboard.
struct HexEdit {
    ImGuiID id = 0;
    std::string text;
};
HexEdit hexEdit;

} // namespace

ImVec2 colorFieldSize(Color c, std::string_view label, float width, const FieldOptions& fieldOptions) {
    return colorFieldSizeOf(toHex(c), field::requiredLabel(label, fieldOptions.required), width);
}

bool applyHexInput(Color* c, std::string_view text, bool final, bool alpha) {
    const bool hash = text.starts_with('#');
    const std::size_t digits = text.size() - (hash ? 1 : 0);
    if (!final && digits != 6 && digits != 8) return false;
    // The field holds hex digits only, so typing them without the '#' a color spec needs is fine here.
    const auto parsed = hash ? parseHex(text) : parseHex("#" + std::string{text});
    if (!parsed) return false;
    // #RGBA / #RRGGBBAA parse with an alpha, which only an alpha picker keeps.
    *c = alpha ? *parsed : parsed->withAlpha(1.0f);
    return true;
}

bool colorPickerBody(Color* c, std::string& hex, bool alpha, float width, const HexField& hexField) {
    const Color before = *c;
    // The popup takes its content's width: a fill in it doesn't read the popup's width.
    layout::pushBox(layout::shrinkToFitBox(width, width));
    float v[4] = {c->r, c->g, c->b, c->a};
    ImGui::SetNextItemWidth(width);
    ImGuiColorEditFlags fl = ImGuiColorEditFlags_NoSidePreview | ImGuiColorEditFlags_NoSmallPreview |
                             ImGuiColorEditFlags_NoLabel | ImGuiColorEditFlags_PickerHueBar |
                             ImGuiColorEditFlags_NoInputs;
    if (alpha)
        fl |= ImGuiColorEditFlags_AlphaBar;
    else
        fl |= ImGuiColorEditFlags_NoAlpha;
    if (ImGui::ColorPicker4("##pick", v, fl)) {
        *c = {v[0], v[1], v[2], alpha ? v[3] : 1.0f};
        hex = toHex(*c);
    }
    ImGui::Dummy({0, dp(4)});
    TextFieldOptions o;
    o.label = "Hex";
    o.outlined = true;
    o.width = width;
    o.leadingIcon = "tag";
    const ImGuiID id = ImGui::GetID("##hex");
    std::string buf = hex; // fits the small-string buffer
    const TextFieldResult r = hexField(buf, o);
    if (r.changed) {
        hexEdit.id = id;
        hexEdit.text = buf;
        applyHexInput(c, buf, false, alpha);
    }
    if (r.accepted || r.committed) {
        // The box's buffer holds what it was given this frame; the text typed is the last edit's.
        applyHexInput(c, hexEdit.id == id ? std::string_view{hexEdit.text} : std::string_view{buf}, true, alpha);
        hexEdit.id = 0;
    }
    layout::popBox();
    return *c != before;
}

bool colorField(const char* id, Color* c, std::string_view rawLabel, bool alpha, float width,
                const FieldOptions& fieldOptions) {
    const Scheme& s = scheme();
    const std::string label = field::requiredLabel(rawLabel, fieldOptions.required);
    std::string hex = toHex(*c);
    const ImVec2 size = colorFieldSizeOf(hex, label, width);
    const float w = size.x, h = size.y;
    ImGui::PushID(id);
    ImVec2 p = ImGui::GetCursorScreenPos();
    const bool clicked = navButton("##swatch", {w, h});
    const bool dis = itemDisabled();
    const bool hov = ImGui::IsItemHovered(), act = ImGui::IsItemActive();
    const ImGuiID iid = ImGui::GetItemID();
    const bool focused = focusVisible();
    if (clicked) ImGui::OpenPopup("##picker");
    const bool open = ImGui::IsPopupOpen("##picker");

    ImDrawList* dl = ImGui::GetWindowDrawList();
    const float rnd = dp(shape().medium);
    // strokeWidth, inputUnderlineWidth while open (unless inputUnderline is off).
    const float th = open ? focusedIndicatorWidth(strokeWidth()) : strokeWidth();
    if (th > 0)
        strokeRoundRect(dl, p, {p.x + w, p.y + h}, rnd,
                        dis ? disabledContainer() : (open ? s.primary : s.outlineVariant), th);
    if (!dis) drawStateLayer(dl, {p, {p.x + w, p.y + h}, rnd}, s.onSurface, {iid, hov, act, focused});
    const float dy = (h - dp(56)) * 0.5f; // the content is centered: Material's 56dp field, moved
    const ImVec2 sw{p.x + dp(8), p.y + dy + dp(8)};
    fillRoundRect(dl, sw, {sw.x + dp(40), sw.y + dp(40)}, dp(shape().small), c->withAlpha(1.0f));
    strokeRoundRect(dl, sw, {sw.x + dp(40), sw.y + dp(40)}, dp(shape().small), s.outlineVariant, dp(1));
    const float tx = sw.x + dp(40) + dp(16);
    if (!label.empty()) {
        drawText(dl, TextStyle::BodySmall, {tx, p.y + dy + dp(9)}, dis ? disabledContent() : s.onSurfaceVariant, label);
        drawText(dl, TextStyle::BodyLarge, {tx, p.y + dy + dp(26)}, dis ? disabledContent() : s.onSurface, hex);
    } else {
        drawTextV(dl, TextStyle::BodyLarge, tx, p.y + h * 0.5f, dis ? disabledContent() : s.onSurface, hex);
    }
    drawIcon(dl, "palette", {p.x + w - dp(16) - dp(12), p.y + h * 0.5f}, 24.0f,
             dis ? disabledContent() : s.onSurfaceVariant);
    if (focused) focusRing(dl, p, {p.x + w, p.y + h}, rnd);

    bool changed = false;
    // Picker (240dp) + 16dp padding on each side: the width assumed before the first open.
    const AnchoredPopup anchored = placeAnchoredPopup("##picker", p, {p.x + w, p.y + h}, dp(240) + dp(32), dp(4));
    ImGui::PushStyleColor(ImGuiCol_PopupBg, s.surfaceContainerHigh.vec4());
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, {dp(16), dp(16)});
    ImGui::PushStyleVar(ImGuiStyleVar_PopupRounding, dp(shape().large));
    ImGui::PushStyleVar(ImGuiStyleVar_PopupBorderSize, 0.0f);
    const bool popup = ImGui::BeginPopup("##picker", ImGuiWindowFlags_NoMove);
    if (popup) windows::note(); // the picker's window, the element's
    ImGui::PopStyleVar(3);
    ImGui::PopStyleColor();
    trackAnchoredPopup(anchored, popup);
    if (popup) {
        // The hex box is the skin's text field (NestedControls): a skin overriding textField() restyles it.
        changed = colorPickerBody(c, hex, alpha, dp(240), [](std::string& value, const TextFieldOptions& o) {
            return NestedControls::current().textField("##hex", value, o);
        });
        ImGui::EndPopup();
    }
    ImGui::PopID();
    return changed;
}

} // namespace imlui::md
