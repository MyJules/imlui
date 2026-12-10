// Common buttons (filled, tonal, outlined, text, elevated, FAB) and icon buttons.
export module imlui.skin.material.button;

import std;

import imgui;
import imlui.color;
import imlui.controls;
import imlui.theme.dpi;
import imlui.theme.scheme;
import imlui.theme.skin_tokens;
import imlui.theme.typography;
import imlui.theme.icons;
import imlui.skin.material.common;

export namespace imlui::md {

/// Common button. `iconName` is an optional leading Material icon.
/// A FAB with an empty label is a regular 56dp FAB, otherwise extended.
bool button(const char* label, ButtonVariant variant = ButtonVariant::Filled, ImVec2 size = {0, 0},
            std::string_view iconName = {});
/// The size button() takes with the same arguments (`size.x` resolved like itemWidth(): fixed, natural, or a fill of
/// the layout box), without drawing it.
[[nodiscard]] ImVec2 buttonSize(const char* label, ButtonVariant variant = ButtonVariant::Filled, ImVec2 size = {0, 0},
                                std::string_view iconName = {});

/// The size of iconButton(): the touch target, controlHeight + 8dp (48dp).
[[nodiscard]] ImVec2 iconButtonSize();

/// Icon button (a controlHeight container, 40dp, with full corners unless controlRadius is smaller; a 48dp touch
/// target). `toggle` enables the
/// selected/unselected look.
bool iconButton(const char* id, std::string_view iconName, IconButtonVariant v = IconButtonVariant::Standard,
                bool toggle = false, bool selected = false, std::optional<Color> tint = std::nullopt);

} // namespace imlui::md

module :private;

namespace imlui::md {

namespace {

/// A button's measurements: its size, and the width of its content (icon, gap, label), centered in it.
struct ButtonLayout {
    std::string_view text;
    bool withIcon = false;
    float iconSz = 0.0f;
    float gap = 0.0f;
    float content = 0.0f;
    float w = 0.0f;
    float h = 0.0f;
};

ButtonLayout buttonLayout(const char* label, ButtonVariant variant, ImVec2 size, std::string_view iconName) {
    ButtonLayout l;
    l.text = widgets::visibleLabel(label);
    const bool fab = variant == ButtonVariant::Fab;
    l.withIcon = showsIcon(iconName);
    // A FAB keeps Material's own metrics but its height (controlHeight + 16dp).
    l.iconSz = fab ? 24.0f : controlIconSize();
    const ImVec2 ts = l.text.empty() ? ImVec2{0, 0} : draw::measure(TextStyle::LabelLarge, l.text);
    l.gap = l.text.empty() || !l.withIcon ? 0.0f : (fab ? dp(12) : controlGap());
    float padL = fab ? dp(16) : controlPadding(variant == ButtonVariant::Text ? 12 : 24), padR = padL;
    if (l.withIcon && !fab && variant != ButtonVariant::Text) padL = controlPadding(16);
    l.content = (l.withIcon ? dp(l.iconSz) : 0.0f) + l.gap + ts.x;
    l.h = size.y > 0 ? size.y : controlHeight(fab ? 16 : 0);
    float natural = l.content + padL + padR;
    if (fab && l.text.empty()) natural = l.h;
    l.w = layout::itemWidth(size.x, std::max(natural, controlHeight(fab ? 16 : 8)));
    return l;
}

} // namespace

ImVec2 buttonSize(const char* label, ButtonVariant variant, ImVec2 size, std::string_view iconName) {
    const ButtonLayout l = buttonLayout(label, variant, size, iconName);
    return {l.w, l.h};
}

ImVec2 iconButtonSize() {
    const float target = controlHeight(8);
    return {target, target};
}

bool button(const char* label, ButtonVariant variant, ImVec2 size, std::string_view iconName) {
    const Scheme& s = widgets::scheme();
    const bool fab = variant == ButtonVariant::Fab;
    const ButtonLayout l = buttonLayout(label, variant, size, iconName);
    const std::string_view text = l.text;
    const bool withIcon = l.withIcon;
    const float iconSz = l.iconSz, gap = l.gap, content = l.content, w = l.w, h = l.h;
    const float rounding = fab ? dp(widgets::shape().large) : controlRounding(h);

    ImVec2 p = ImGui::GetCursorScreenPos();
    bool clicked = widgets::navButton(label, {w, h});
    const bool dis = widgets::itemDisabled();
    ImGuiID id = ImGui::GetItemID();
    bool hov = ImGui::IsItemHovered(), act = ImGui::IsItemActive();
    const bool focused = widgets::focusVisible();

    Color bg{0, 0, 0, 0}, fg = s.primary, border{0, 0, 0, 0};
    float elevation = 0.0f;
    // buttonFill "outline": the accent buttons (filled, tonal) are an accent outline with accent text.
    const bool outlineFill = tokens().buttonFill == ButtonFill::Outline;
    switch (variant) {
    case ButtonVariant::Filled:
        if (outlineFill) {
            border = s.primary;
            fg = s.primary;
        } else {
            bg = s.primary;
            fg = s.onPrimary;
        }
        break;
    case ButtonVariant::Tonal:
        if (outlineFill) {
            border = s.primary;
            fg = s.primary;
        } else {
            bg = s.secondaryContainer;
            fg = s.onSecondaryContainer;
        }
        break;
    case ButtonVariant::Outlined:
        border = s.outline;
        fg = s.primary;
        break;
    case ButtonVariant::Text: break;
    case ButtonVariant::Elevated:
        bg = s.surfaceContainerLow;
        elevation = 1.0f;
        break;
    case ButtonVariant::Fab:
        bg = s.primaryContainer;
        fg = s.onPrimaryContainer;
        elevation = 2.0f;
        break;
    }
    if (dis) {
        fg = widgets::disabledContent();
        if (bg.a > 0) bg = widgets::disabledContainer();
        if (border.a > 0) border = widgets::disabledContainer();
        elevation = 0.0f;
    }

    ImDrawList* dl = ImGui::GetWindowDrawList();
    const ImVec2 q{p.x + w, p.y + h};
    // Material 3: hovering raises a button with a container by one level; Text and Outlined have no surface to lift.
    const bool lifts = !dis && variant != ButtonVariant::Text && variant != ButtonVariant::Outlined &&
                       !(outlineFill && (variant == ButtonVariant::Filled || variant == ButtonVariant::Tonal));
    draw::drawShadow(dl, p, q, rounding, elevation + (hov && lifts ? 1.0f : 0.0f));
    draw::fillRoundRect(dl, p, q, rounding, bg);
    if (!dis) drawStateLayer(dl, {p, q, rounding}, fg, {id, hov, act, focused});
    if (strokeWidth() > 0) draw::strokeRoundRect(dl, p, q, rounding, border, strokeWidth());

    float x = p.x + (w - content) * 0.5f;
    const float cy = p.y + h * 0.5f;
    if (withIcon) {
        draw::drawIcon(dl, iconName, {x + dp(iconSz) * 0.5f, cy}, iconSz, fg);
        x += dp(iconSz) + gap;
    }
    if (!text.empty())
        draw::drawText(dl, TextStyle::LabelLarge, {x, draw::textTop(TextStyle::LabelLarge, cy)}, fg, text);
    if (focused) focusRing(dl, p, q, rounding);
    return clicked;
}

bool iconButton(const char* id, std::string_view iconName, IconButtonVariant v, bool toggle, bool selected,
                std::optional<Color> tint) {
    const Scheme& s = widgets::scheme();
    const float target = iconButtonSize().x, box = controlHeight();
    ImVec2 p = ImGui::GetCursorScreenPos();
    bool clicked = widgets::navButton(id, iconButtonSize());
    const bool dis = widgets::itemDisabled();
    ImGuiID iid = ImGui::GetItemID();
    bool hov = ImGui::IsItemHovered(), act = ImGui::IsItemActive();
    const bool focused = widgets::focusVisible();
    const bool on = !toggle || selected;

    Color bg{0, 0, 0, 0}, fg = s.onSurfaceVariant, border{0, 0, 0, 0};
    switch (v) {
    case IconButtonVariant::Standard: fg = toggle && selected ? s.primary : s.onSurfaceVariant; break;
    case IconButtonVariant::Filled:
        bg = on ? s.primary : s.surfaceContainerHighest;
        fg = on ? s.onPrimary : s.primary;
        break;
    case IconButtonVariant::Tonal:
        bg = on ? s.secondaryContainer : s.surfaceContainerHighest;
        fg = on ? s.onSecondaryContainer : s.onSurfaceVariant;
        break;
    case IconButtonVariant::Outlined:
        if (toggle && selected) {
            bg = s.inverseSurface;
            fg = s.inverseOnSurface;
        } else
            border = s.outline;
        break;
    }
    if (tint) fg = *tint;
    if (dis) {
        fg = widgets::disabledContent();
        if (bg.a > 0) bg = widgets::disabledContainer();
        if (border.a > 0) border = widgets::disabledContainer();
    }
    ImDrawList* dl = ImGui::GetWindowDrawList();
    // Whole-pixel center: the 40dp circle and its 1dp ring then sit symmetrically on the pixel grid.
    const ImVec2 c{std::round(p.x + target * 0.5f), std::round(p.y + target * 0.5f)};
    const float r = box * 0.5f, rounding = controlRounding(box);
    const ImVec2 a{c.x - r, c.y - r}, b{c.x + r, c.y + r};
    // A full corner (the default) is a circle; a smaller controlRadius rounds a square.
    const bool circle = rounding >= r;
    const auto fill = [&](Color color) {
        if (circle)
            draw::fillCircle(dl, c, r, color);
        else
            draw::fillRoundRect(dl, a, b, rounding, color);
    };
    fill(bg);
    if (strokeWidth() > 0) {
        if (circle)
            draw::strokeCircle(dl, c, r, border, strokeWidth());
        else
            draw::strokeRoundRect(dl, a, b, rounding, border, strokeWidth());
    }
    if (!dis) drawStateLayer(dl, {a, b, circle ? r : rounding}, fg, {iid, hov, act, focused});
    draw::drawIcon(dl, iconName, c, 24.0f, fg);
    if (focused) focusRing(dl, a, b, rounding);
    return clicked;
}

} // namespace imlui::md
