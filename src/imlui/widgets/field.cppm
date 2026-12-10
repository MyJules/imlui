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

export namespace imlui::md::field {

/// Geometry of a field container.
struct FieldFrame {
    ImVec2 p; ///< top-left of the container
    float w = 0, h = 0;
    float inputX = 0; ///< where content starts
    float inputW = 0; ///< content width
    bool outlined = false;
};

/// Where a filled single-line field puts its floating label and its line of text, from the container's top.
struct FilledLayout {
    float labelTop = 0;   ///< the floated label's top (bodySmall)
    float lineCenter = 0; ///< the center of the text's line under it
    /// False when the field is too short to hold both: the label then shows only at rest (an empty, unfocused field,
    /// like a placeholder) and fades out instead of floating, and the text is centered as in a field without a label.
    bool floats = true;
};

/// The floating label's and the text's places in a filled field `h` tall. From Material's 56dp up: the label 8dp
/// below the top, the text's 24dp line 8dp above the bottom (the label's height doesn't matter). Shorter (a small
/// `controlHeight` token, `density` < 1): the label's and the text's glyphs keep their sizes, and the space left
/// (28dp at 56dp: 8dp above the label, 8dp between, 12dp below the text) shrinks in the same proportions, so they
/// never overlap. Below about 2dp between them the label doesn't float (`floats` false).
[[nodiscard]] FilledLayout filledLayout(float h);

/// Draws the container, label, icons and indicator of a text-field-like
/// control. `focused` drives the active colors, `filled` = has content.
void drawFieldDecor(const FieldFrame& f, std::string_view label, bool focused, bool hovered, bool filled, bool error,
                    bool dis, std::string_view leadingIcon, std::string_view trailingIcon, ImGuiID animId,
                    bool multiline);

/// Container of a filled field. Drawn *before* the input so text stays on top.
void drawFieldBackground(const FieldFrame& f, bool focused, bool hovered, bool dis);

/// Supporting / error text below a field of width `w` whose bottom-left is `at`.
void drawSupporting(ImVec2 at, float w, std::string_view text, bool error, bool dis);

/// True inside ImGui::BeginDisabled() (usable before the item is submitted): the disabled item flag, not the style
/// alpha, which a theme may lower (Alpha) or leave at 1 when disabled (DisabledAlpha).
[[nodiscard]] bool scopeDisabled();

/// True when the mouse is over the field's container in its window or a child of it (a multiline input), and not
/// under a popup or another window, nor while another item is held: the field's hover before its input is submitted.
[[nodiscard]] bool containerHovered(const FieldFrame& f);

/// A Material field's label with its required marker: `label` followed by an asterisk (Material 3's "Label*") when
/// `required`; `label` as it is otherwise, or when it is empty (no label, no marker).
[[nodiscard]] std::string requiredLabel(std::string_view label, bool required);

/// The margin a single-line input keeps above and below its line (as its FramePadding), its top that much higher: ImGui
/// clips the text to the input, and letters reach outside their line (lineOverhang()). As much of it as a container `h`
/// tall leaves around the line at `inputY`.
[[nodiscard]] float inputMargin(float h, float inputY, TextStyle style);

/// ImGui InputText resize callback for a `std::string*` passed as user data.
int inputResizeCallback(ImGuiInputTextCallbackData* data);

} // namespace imlui::md::field

module :private;

namespace imlui::md::field {

FilledLayout filledLayout(float h) {
    FilledLayout l;
    if (h >= dp(56)) {
        // Material's own geometry, as it always was: the same expressions, so the default is the same to the bit.
        l.labelTop = dp(8);
        l.lineCenter = h - dp(20);
        return l;
    }
    const float small = fontPixels(TextStyle::BodySmall), big = linePixels(TextStyle::BodyLarge);
    // The free space split as at 56dp with the default fonts: 8 above the label, 8 between, 12 below the text.
    const float slack = h - small - big;
    const float gap = slack * (2.0f / 7.0f);
    if (gap < dp(2)) {
        l.floats = false;
        l.labelTop = (h - small) * 0.5f;
        l.lineCenter = h * 0.5f;
        return l;
    }
    l.labelTop = gap;
    l.lineCenter = gap + small + gap + big * 0.5f;
    return l;
}

void drawFieldDecor(const FieldFrame& f, std::string_view label, bool focused, bool hovered, bool filled, bool error,
                    bool dis, std::string_view leadingIcon, std::string_view trailingIcon, ImGuiID animId,
                    bool multiline) {
    const Scheme& s = scheme();
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const ImVec2 p = f.p, q{p.x + f.w, p.y + f.h};
    const float rnd = dp(shape().extraSmall);
    const Color accent = error ? s.error : s.primary;
    const float labelT = animate(animId, (focused || filled) ? 1.0f : 0.0f, 18.0f);

    if (!f.outlined) {
        // The active indicator: 1dp at rest, inputUnderlineWidth focused (unless inputUnderline is off).
        float lineH = focused ? focusedIndicatorWidth(dp(1)) : dp(1);
        Color lc = dis ? s.onSurface.withAlpha(0.38f)
                       : (focused || error ? accent : (hovered ? s.onSurface : s.onSurfaceVariant));
        fillRoundRect(dl, {p.x, q.y - lineH}, q, 0.0f, lc);
    }

    // Label: floats from the middle (bodyLarge) to the top (bodySmall).
    float labelGapX0 = 0, labelGapX1 = 0;
    if (!label.empty()) {
        const float big = fontPixels(TextStyle::BodyLarge), small = fontPixels(TextStyle::BodySmall);
        // A filled field too short for a floating label keeps it at rest and fades it out instead (filledLayout).
        const FilledLayout filledAt = filledLayout(f.h);
        const bool floats = f.outlined || multiline || filledAt.floats;
        const float size = floats ? big + (small - big) * labelT : big;
        ImFont* fnt = font(TextStyle::BodyLarge);
        // At rest in a multiline field: in the middle of the input's first line.
        const float firstLine = dp(16) + (multilinePixels(TextStyle::BodyLarge) - big) * 0.5f;
        const float restY = multiline ? p.y + firstLine : p.y + (f.h - big) * 0.5f;
        const float topY = f.outlined ? p.y - small * 0.5f : p.y + (multiline ? dp(8) : filledAt.labelTop);
        const float y = floats ? restY + (topY - restY) * labelT : restY;
        float x = f.inputX;
        if (f.outlined && labelT > 0.0f) x = f.inputX + ((p.x + controlPadding(16)) - f.inputX) * labelT;
        Color lc = dis ? s.onSurface.withAlpha(0.38f) : (error ? s.error : (focused ? s.primary : s.onSurfaceVariant));
        if (!floats) lc = lc.withAlpha(lc.a * (1.0f - labelT));
        float tw = fnt->CalcTextSizeA(size, hugeExtent, 0.0f, label.data(), label.data() + label.size()).x;
        if (f.outlined && labelT > 0.0f) {
            labelGapX0 = x - dp(4);
            labelGapX1 = x + tw + dp(4);
        }
        dl->AddText(fnt, size, {x, y}, col(lc), label.data(), label.data() + label.size());
    }

    // strokeWidth at rest, inputUnderlineWidth focused (unless inputUnderline is off); 0: no outline.
    const float th = !f.outlined ? 0.0f : (focused ? focusedIndicatorWidth(strokeWidth()) : strokeWidth());
    if (th > 0.0f) {
        Color bc = dis ? s.onSurface.withAlpha(0.12f)
                       : (error ? s.error : (focused ? s.primary : (hovered ? s.onSurface : s.outline)));
        if (labelGapX1 > labelGapX0) {
            // Border with a notch where the floating label sits.
            dl->PushClipRect({p.x - dp(4), p.y - dp(4)}, {labelGapX0, q.y + dp(4)}, true);
            strokeRoundRect(dl, p, q, rnd, bc, th);
            dl->PopClipRect();
            dl->PushClipRect({labelGapX1, p.y - dp(4)}, {q.x + dp(4), q.y + dp(4)}, true);
            strokeRoundRect(dl, p, q, rnd, bc, th);
            dl->PopClipRect();
            dl->PushClipRect({labelGapX0, p.y + dp(6)}, {labelGapX1, q.y + dp(4)}, true);
            strokeRoundRect(dl, p, q, rnd, bc, th);
            dl->PopClipRect();
        } else {
            strokeRoundRect(dl, p, q, rnd, bc, th);
        }
    }

    const Color ic = dis ? s.onSurface.withAlpha(0.38f) : s.onSurfaceVariant;
    if (showsIcon(leadingIcon))
        drawIcon(dl, leadingIcon, {p.x + dp(12) + dp(12), p.y + (multiline ? dp(28) : f.h * 0.5f)}, 24.0f, ic);
    if (showsIcon(trailingIcon))
        drawIcon(dl, trailingIcon, {q.x - dp(12) - dp(12), p.y + (multiline ? dp(28) : f.h * 0.5f)}, 24.0f,
                 error && !dis ? s.error : ic);
}

void drawFieldBackground(const FieldFrame& f, bool focused, bool hovered, bool dis) {
    if (f.outlined) return;
    const Scheme& s = scheme();
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const ImVec2 q{f.p.x + f.w, f.p.y + f.h};
    const float rnd = dp(shape().extraSmall);
    fillRoundRect(dl, f.p, q, rnd, dis ? s.onSurface.withAlpha(0.04f) : s.surfaceContainerHighest,
                  ImDrawFlags_RoundTop);
    if (hovered && !focused && !dis) fillRoundRect(dl, f.p, q, rnd, s.onSurface.withAlpha(0.08f), ImDrawFlags_RoundTop);
}

void drawSupporting(ImVec2 at, float w, std::string_view text, bool error, bool dis) {
    if (text.empty()) return;
    const Scheme& s = scheme();
    ImDrawList* dl = ImGui::GetWindowDrawList();
    Color c = dis ? s.onSurface.withAlpha(0.38f) : (error ? s.error : s.onSurfaceVariant);
    dl->PushClipRect(at, {at.x + w, at.y + dp(20)}, true);
    drawText(dl, TextStyle::BodySmall, {at.x + controlPadding(16), at.y + dp(4)}, c, text);
    dl->PopClipRect();
}

bool scopeDisabled() {
    return (ImGui::GetCurrentContext()->CurrentItemFlags & ImGuiItemFlags_Disabled) != 0 && !inertOnly();
}

std::string requiredLabel(std::string_view label, bool required) {
    std::string out{label};
    if (required && !label.empty()) out += '*';
    return out;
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

} // namespace imlui::md::field
