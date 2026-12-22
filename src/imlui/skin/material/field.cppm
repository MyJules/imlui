// Material's text-field look: the container, the floating label, the icons, the indicator and the supporting text of
// its text-field-like controls (text field, dropdown, spin box, color field). The input logic is the core's
// (imlui.widgets.field, imlui.widgets.text_field).
export module imlui.skin.material.field;

import std;

import imgui;
import imlui.color;
import imlui.theme.dpi;
import imlui.theme.icons;
import imlui.theme.scheme;
import imlui.theme.typography;
import imlui.text.shaping;
import imlui.skin.material.common;
import imlui.widgets.field;

export namespace imlui::md::field {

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
/// control. `focused` drives the active colors, `filled` = has content. The label, with an asterisk when `required`,
/// has the room from where it is to where the text ends (f.inputX + f.inputW: before a trailing icon, the spin
/// buttons, a dropdown's arrow): a longer one is cut with an ellipsis (fitLabel()), at rest, floating and in between.
/// An outlined field's notch is as wide as the label drawn, inside the field's corners.
void drawFieldDecor(const widgets::field::FieldFrame& f, std::string_view label, bool required, bool focused,
                    bool hovered, bool filled, bool error, bool dis, std::string_view leadingIcon,
                    std::string_view trailingIcon, ImGuiID animId, bool multiline);
/// What drawFieldDecor() draws of `label` (with its asterisk when `required`) in `fnt` at `size` pixels in `room`
/// pixels: requiredLabel() when it fits, else the label cut with an ellipsis (draw::fitText()) followed by the
/// asterisk, which stays; only the asterisk when not even an ellipsis fits before it, nothing when not even that fits.
[[nodiscard]] std::string fitLabel(ImFont* fnt, float size, std::string_view label, bool required, float room);
/// Container of a filled field. Drawn *before* the input so text stays on top.
void drawFieldBackground(const widgets::field::FieldFrame& f, bool focused, bool hovered, bool dis);
/// Supporting / error text below a field of width `w` whose bottom-left is `at`.
void drawSupporting(ImVec2 at, float w, std::string_view text, bool error, bool dis);
/// A Material field's label with its required marker: `label` followed by an asterisk (Material 3's "Label*") when
/// `required`; `label` as it is otherwise, or when it is empty (no label, no marker).
[[nodiscard]] std::string requiredLabel(std::string_view label, bool required);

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

namespace {

/// fitLabel() into `out`, whose capacity a caller keeps from frame to frame (a label that fits then costs no
/// allocation); returns the width of what `out` holds, measured once.
float fitLabelInto(std::string& out, ImFont* fnt, float size, std::string_view label, bool required, float room) {
    out.assign(label);
    if (required && !label.empty()) out += '*';
    if (out.empty()) return 0.0f;
    const float full = text::textExtent(fnt, size, out).x;
    if (full <= room) return full;
    if (!required) {
        out = draw::fitText(fnt, size, label, room);
    } else {
        const float star = text::textExtent(fnt, size, "*").x;
        if (star > room) {
            out.clear();
            return 0.0f;
        }
        out = draw::fitText(fnt, size, label, room - star);
        out += '*';
    }
    return out.empty() ? 0.0f : text::textExtent(fnt, size, out).x;
}

/// The label drawFieldDecor() draws, kept between calls for its capacity.
std::string fieldLabelScratch;

} // namespace

std::string fitLabel(ImFont* fnt, float size, std::string_view label, bool required, float room) {
    std::string out;
    fitLabelInto(out, fnt, size, label, required, room);
    return out;
}

void drawFieldDecor(const widgets::field::FieldFrame& f, std::string_view label, bool required, bool focused,
                    bool hovered, bool filled, bool error, bool dis, std::string_view leadingIcon,
                    std::string_view trailingIcon, ImGuiID animId, bool multiline) {
    const Scheme& s = widgets::scheme();
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const ImVec2 p = f.p, q{p.x + f.w, p.y + f.h};
    const float rnd = dp(widgets::shape().extraSmall);
    const Color accent = error ? s.error : s.primary;
    const float labelT = motion::animate(animId, (focused || filled) ? 1.0f : 0.0f, 18.0f);

    if (!f.outlined) {
        // The active indicator: 1dp at rest, inputUnderlineWidth focused (unless inputUnderline is off).
        float lineH = focused ? focusedIndicatorWidth(dp(1)) : dp(1);
        Color lc = dis ? disabledContent()
                       : (focused || error ? accent : (hovered ? s.onSurface : s.onSurfaceVariant));
        draw::fillRoundRect(dl, {p.x, q.y - lineH}, q, 0.0f, lc);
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
        const float firstLine = dp(16) + (lineAdvance(TextStyle::BodyLarge) - big) * 0.5f;
        const float restY = multiline ? p.y + firstLine : p.y + (f.h - big) * 0.5f;
        const float topY = f.outlined ? p.y - small * 0.5f : p.y + (multiline ? dp(8) : filledAt.labelTop);
        const float y = floats ? restY + (topY - restY) * labelT : restY;
        float x = f.inputX;
        if (f.outlined && labelT > 0.0f) x = f.inputX + ((p.x + controlPadding(16)) - f.inputX) * labelT;
        Color lc = dis ? disabledContent() : (error ? s.error : (focused ? s.primary : s.onSurfaceVariant));
        if (!floats) lc = lc.withAlpha(lc.a * (1.0f - labelT));
        // Its room ends where the text's does (before a trailing icon, the spin buttons, the arrow): a longer label is
        // cut there, at the size it has now, so the cut follows it smoothly while it floats.
        const float tw = fitLabelInto(fieldLabelScratch, fnt, size, label, required, f.inputX + f.inputW - x);
        const std::string& shown = fieldLabelScratch;
        if (f.outlined && labelT > 0.0f && tw > 0.0f) {
            // The notch: around the label drawn, inside the corners.
            labelGapX0 = std::max(x - dp(4), p.x + rnd);
            labelGapX1 = std::min(x + tw + dp(4), q.x - rnd);
        }
        if (!shown.empty()) text::addText(dl, fnt, size, {x, y}, widgets::col(lc), shown);
    }

    // strokeWidth at rest, inputUnderlineWidth focused (unless inputUnderline is off); 0: no outline.
    const float th = !f.outlined ? 0.0f : (focused ? focusedIndicatorWidth(strokeWidth()) : strokeWidth());
    if (th > 0.0f) {
        Color bc = dis ? disabledContainer()
                       : (error ? s.error : (focused ? s.primary : (hovered ? s.onSurface : s.outline)));
        if (labelGapX1 > labelGapX0) {
            // Border with a notch where the floating label sits.
            dl->PushClipRect({p.x - dp(4), p.y - dp(4)}, {labelGapX0, q.y + dp(4)}, true);
            draw::strokeRoundRect(dl, p, q, rnd, bc, th);
            dl->PopClipRect();
            dl->PushClipRect({labelGapX1, p.y - dp(4)}, {q.x + dp(4), q.y + dp(4)}, true);
            draw::strokeRoundRect(dl, p, q, rnd, bc, th);
            dl->PopClipRect();
            dl->PushClipRect({labelGapX0, p.y + dp(6)}, {labelGapX1, q.y + dp(4)}, true);
            draw::strokeRoundRect(dl, p, q, rnd, bc, th);
            dl->PopClipRect();
        } else {
            draw::strokeRoundRect(dl, p, q, rnd, bc, th);
        }
    }

    const Color ic = dis ? disabledContent() : s.onSurfaceVariant;
    if (showsIcon(leadingIcon))
        draw::drawIcon(dl, leadingIcon, {p.x + dp(12) + dp(12), p.y + (multiline ? dp(28) : f.h * 0.5f)}, 24.0f, ic);
    if (showsIcon(trailingIcon))
        draw::drawIcon(dl, trailingIcon, {q.x - dp(12) - dp(12), p.y + (multiline ? dp(28) : f.h * 0.5f)}, 24.0f,
                       error && !dis ? s.error : ic);
}

void drawFieldBackground(const widgets::field::FieldFrame& f, bool focused, bool hovered, bool dis) {
    if (f.outlined) return;
    const Scheme& s = widgets::scheme();
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const ImVec2 q{f.p.x + f.w, f.p.y + f.h};
    const float rnd = dp(widgets::shape().extraSmall);
    draw::fillRoundRect(dl, f.p, q, rnd, dis ? s.onSurface.withAlpha(0.04f) : s.surfaceContainerHighest,
                        ImDrawFlags_RoundTop);
    if (hovered && !focused && !dis)
        draw::fillRoundRect(dl, f.p, q, rnd, s.onSurface.withAlpha(look().hoverOpacity), ImDrawFlags_RoundTop);
}

void drawSupporting(ImVec2 at, float w, std::string_view text, bool error, bool dis) {
    if (text.empty()) return;
    const Scheme& s = widgets::scheme();
    ImDrawList* dl = ImGui::GetWindowDrawList();
    Color c = dis ? disabledContent() : (error ? s.error : s.onSurfaceVariant);
    dl->PushClipRect(at, {at.x + w, at.y + dp(20)}, true);
    draw::drawText(dl, TextStyle::BodySmall, {at.x + controlPadding(16), at.y + dp(4)}, c, text);
    dl->PopClipRect();
}

std::string requiredLabel(std::string_view label, bool required) {
    std::string out{label};
    if (required && !label.empty()) out += '*';
    return out;
}

} // namespace imlui::md::field
