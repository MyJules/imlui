// Fluent buttons: Fluent UI React v9's Button (primary, secondary, subtle), for every ButtonVariant.
//
//   filled, tonal      -> primary (accent; the token buttonFill: filled, or an accent outline)
//   outlined, elevated -> secondary (standard: neutralBackground1 inside a neutralStroke1 border)
//   text               -> subtle (transparent at rest; its icon turns brand on hover and press)
//   fab                -> accent, larger (controlHeight + 16dp, the overlay radius, a 24dp icon); square when it has
//                         no label
//
// v9's medium button: the label in body1Strong (14dp Semibold), paddingX (spacingHorizontalM, 12dp) on each side,
// iconSize (20dp) icons 6dp from the label (spacingHorizontalSNudge: three quarters of `gap`), at least 96dp wide
// (64dp for v9's small size: 8 x paddingX, at most 96dp x density); icon-only, a controlHeight square. Height:
// controlHeight (unless `size.y` is set); `size.x` resolves like layout::itemWidth. Keyboard focus: v9's 2dp
// strokeFocus2 at the edge, and on a primary button a 1dp neutralForegroundOnBrand ring inside it (not while hovered).
// Background, border and colors fade between states over durationFaster along curveEasyEase (v9's transition;
// fadedColors()).
//
// The reference pattern for the Fluent controls (docs/architecture.md, "Adding a Fluent control"): a layout function
// both the draw and the size function use, state from the item, colors from controlColors(), the background from
// drawControl(), the focus rectangle for keyboard focus.
export module imlui.skin.fluent.button;

import std;

import imgui;
import imlui.color;
import imlui.controls;
import imlui.skin.fluent.common;
import imlui.theme.dpi;
import imlui.theme.skin_tokens;
import imlui.theme.typography;
import imlui.widgets.common;

export namespace imlui::fluent {

/// Draws a button (Skin::button's parameters); returns whether it was clicked.
bool button(const Look& look, const char* label, ButtonVariant variant, ImVec2 size, std::string_view iconName);
/// The size button() takes with the same arguments, without drawing it.
[[nodiscard]] ImVec2 buttonSize(const Look& look, const char* label, ButtonVariant variant, ImVec2 size,
                                std::string_view iconName);
/// The fill family a variant maps to.
[[nodiscard]] Fill variantFill(ButtonVariant variant);

/// A labelled button's minimum width in pixels: v9's 96dp (64dp small), as 8 x paddingX, at most 96dp x density.
[[nodiscard]] float buttonMinWidth(const Look& look);
/// The space between a button's icon and its label in pixels: v9's spacingHorizontalSNudge (6dp), three quarters of
/// `gap`.
[[nodiscard]] float buttonIconSpacing(const Look& look);
/// A button's content (icon, spacing, label in `style`): content() with the button's icon spacing.
[[nodiscard]] Content buttonContent(const Look& look, std::string_view text, std::string_view icon,
                                    TextStyle style = strongStyle);
/// Draws a button's content like drawContent(), the icon in `iconColor` (a subtle button's turns brand on hover).
void drawButtonContent(ImDrawList* dl, const Content& c, float x, float cy, Color textColor, Color iconColor,
                       TextStyle style = strongStyle);
/// A subtle (or outline tag's) icon color in `state`: neutralForeground2BrandHover / BrandPressed on hover and press,
/// else `rest`.
[[nodiscard]] Color subtleIconColor(const Look& look, State state, Color rest);
/// Draws v9's focus indicator on a control of `fill` in [a, b]: drawFocusRect(), and on a filled accent control (not
/// hovered) a 1dp neutralForegroundOnBrand ring inside it.
void drawButtonFocus(ImDrawList* dl, const Look& look, ImVec2 a, ImVec2 b, float radius, Fill fill, bool hovered);

} // namespace imlui::fluent

module :private;

namespace imlui::fluent {

namespace {

constexpr float maxMinWidthDp = 96.0f;

struct ButtonLayout {
    Content content;
    float w = 0, h = 0;
    float radius = 0;
};

ButtonLayout buttonLayout(const Look& look, const char* label, ButtonVariant variant, ImVec2 size,
                          std::string_view iconName) {
    const bool fab = variant == ButtonVariant::Fab;
    ButtonLayout l;
    l.content = fab ? content(look, widgets::visibleLabel(label), iconName, strongStyle, iconSize(look) + 4.0f)
                    : buttonContent(look, widgets::visibleLabel(label), iconName);
    l.h = size.y > 0 ? size.y : controlHeight(look) + (fab ? dp(16) : 0.0f);
    float natural = std::max(l.content.width + 2.0f * paddingX(look), l.h);
    if (l.content.text.empty())
        natural = l.h; // icon-only (v9's iconOnly: a controlHeight square), or a FAB without a label
    else if (!fab)
        natural = std::max(natural, buttonMinWidth(look));
    l.w = layout::itemWidth(size.x, natural);
    l.radius = fab ? overlayRadius(look) : controlRadius(look);
    return l;
}

} // namespace

float buttonMinWidth(const Look& look) {
    return std::min(8.0f * paddingX(look), dp(maxMinWidthDp * look.tokens.density));
}

float buttonIconSpacing(const Look& look) { return gap(look) * 0.75f; }

Content buttonContent(const Look& look, std::string_view text, std::string_view icon, TextStyle style) {
    Content c = content(look, text, icon, style);
    if (c.gap > 0) {
        c.width -= c.gap;
        c.gap = buttonIconSpacing(look);
        c.width += c.gap;
    }
    return c;
}

void drawButtonContent(ImDrawList* dl, const Content& c, float x, float cy, Color textColor, Color iconColor,
                       TextStyle style) {
    if (c.iconPx > 0) {
        draw::drawIcon(dl, c.icon, {x + c.iconPx * 0.5f, cy}, c.iconDp, iconColor);
        x += c.iconPx + c.gap;
    }
    if (!c.text.empty()) draw::drawText(dl, style, {x, draw::textTop(style, cy)}, textColor, c.text);
}

Color subtleIconColor(const Look& look, State state, Color rest) {
    switch (state) {
    case State::Hover: return look.colors.neutralForeground2BrandHover;
    case State::Pressed: return look.colors.neutralForeground2BrandPressed;
    case State::Rest:
    case State::Disabled: break;
    }
    return rest;
}

void drawButtonFocus(ImDrawList* dl, const Look& look, ImVec2 a, ImVec2 b, float radius, Fill fill, bool hovered) {
    drawFocusRect(dl, a, b, radius, look);
    // v9's primary button: the focus stroke, then a neutralForegroundOnBrand ring inside it (gone on hover).
    if (fill != Fill::Accent || hovered || look.tokens.buttonFill != ButtonFill::Filled) return;
    if (look.tokens.focusStrokeWidth <= 0 || look.tokens.focusOffset > 0) return;
    const float outer = std::max(1.0f, std::round(dp(look.tokens.focusStrokeWidth)));
    const float inner = std::max(1.0f, std::round(dp(1)));
    draw::strokeRoundRect(dl, {a.x + outer, a.y + outer}, {b.x - outer, b.y - outer}, std::max(0.0f, radius - outer),
                          look.colors.neutralForegroundOnBrand, inner);
}

Fill variantFill(ButtonVariant variant) {
    switch (variant) {
    case ButtonVariant::Filled:
    case ButtonVariant::Tonal:
    case ButtonVariant::Fab: return Fill::Accent;
    case ButtonVariant::Outlined:
    case ButtonVariant::Elevated: return Fill::Standard;
    case ButtonVariant::Text: return Fill::Subtle;
    }
    return Fill::Standard;
}

ImVec2 buttonSize(const Look& look, const char* label, ButtonVariant variant, ImVec2 size, std::string_view iconName) {
    const ButtonLayout l = buttonLayout(look, label, variant, size, iconName);
    return {l.w, l.h};
}

bool button(const Look& look, const char* label, ButtonVariant variant, ImVec2 size, std::string_view iconName) {
    const ButtonLayout l = buttonLayout(look, label, variant, size, iconName);
    const ImVec2 p = ImGui::GetCursorScreenPos();
    const bool clicked = invisibleButton(label, {l.w, l.h});
    const ItemState item = itemState();
    const State state = stateOf(item);
    const Fill fill = variantFill(variant);
    const ControlColors c = fadedColors(item.id, state, [&](State s) { return controlColors(look, fill, s); });
    const Color icon =
        fill == Fill::Subtle
            ? fadedColors(item.id, state,
                          [&](State s) { return subtleIconColor(look, s, controlColors(look, fill, s).text); })
            : c.text;

    ImDrawList* dl = ImGui::GetWindowDrawList();
    const ImVec2 q{p.x + l.w, p.y + l.h};
    drawControl(dl, p, q, l.radius, c, strokeWidth(look));
    drawButtonContent(dl, l.content, p.x + (l.w - l.content.width) * 0.5f, p.y + l.h * 0.5f, c.text, icon);
    if (item.focused) drawButtonFocus(dl, look, p, q, l.radius, fill, item.hovered);
    return clicked;
}

} // namespace imlui::fluent
