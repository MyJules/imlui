// Selection in rows and navigation items (lists, menus, navigation panes): the highlight's insets, the selected
// colors and the selection indicator.
export module imlui.skin.fluent.rows;

import std;

import imgui;
import imlui.color;
import imlui.skin.fluent.colors;
import imlui.skin.fluent.control_colors;
import imlui.skin.fluent.look;
import imlui.skin.fluent.state;
import imlui.theme.dpi;
import imlui.draw.primitives;

export namespace imlui::fluent {

/// A row-like item's highlight lies inside its row, `plateInsetX` dp from its sides and `plateInsetY` dp from its top
/// and bottom (WinUI's ListViewItem, MenuFlyoutItem and NavigationViewItem margins).
inline constexpr float plateInsetX = 4.0f;
inline constexpr float plateInsetY = 2.0f;
/// The selection indicator: a pill 3dp thick and 16dp long, 10dp while its item is pressed.
inline constexpr float indicatorThickness = 3.0f;
inline constexpr float indicatorLength = 16.0f;
inline constexpr float indicatorPressedLength = 10.0f;

/// A selected subtle item's colors (a list row, a navigation item) in `state`: subtleBackgroundSelected at rest (and
/// disabled, so the selection still shows), subtleBackgroundHover hovered, subtleBackgroundPressed pressed.
[[nodiscard]] ControlColors selectedColors(const Look& look, State state);
/// A subtle item's colors in `state`, `selected` (0..1, an animated selection) of the way from the unselected ones
/// to selectedColors().
[[nodiscard]] ControlColors rowColors(const Look& look, State state, float selected);
/// Draws the selection indicator centered on `c`, `length` pixels long (indicatorLength in dp at full size),
/// vertical (at a row's left edge) or horizontal (under a selector bar item), in compoundBrandStroke
/// (neutralForegroundDisabled when `disabled`).
void drawIndicator(ImDrawList* dl, ImVec2 c, float length, bool vertical, bool disabled, const Look& look);

} // namespace imlui::fluent

module :private;

namespace imlui::fluent {

namespace {

constexpr Color rowsClear{0, 0, 0, 0};

} // namespace

ControlColors selectedColors(const Look& look, State state) {
    const Colors& c = look.colors;
    switch (state) {
    case State::Rest: return {c.subtleBackgroundSelected, rowsClear, rowsClear, c.neutralForeground1};
    case State::Hover: return {c.subtleBackgroundHover, rowsClear, rowsClear, c.neutralForeground1};
    case State::Pressed: return {c.subtleBackgroundPressed, rowsClear, rowsClear, c.neutralForeground1};
    case State::Disabled: return {c.subtleBackgroundSelected, rowsClear, rowsClear, c.neutralForegroundDisabled};
    }
    return {c.subtleBackgroundSelected, rowsClear, rowsClear, c.neutralForeground1};
}

ControlColors rowColors(const Look& look, State state, float selected) {
    ControlColors c = controlColors(look, Fill::Subtle, state);
    if (selected <= 0.0f) return c;
    const ControlColors s = selectedColors(look, state);
    const float t = std::min(selected, 1.0f);
    // The unselected fill is transparent at rest: fade the selected one in by its alpha, not toward its hue.
    c.fill = c.fill.a > 0 ? mix(c.fill, s.fill, t) : s.fill.withAlpha(s.fill.a * t);
    c.text = s.text;
    return c;
}

void drawIndicator(ImDrawList* dl, ImVec2 c, float length, bool vertical, bool disabled, const Look& look) {
    if (length < 1.0f) return;
    const float th = std::max(1.0f, std::round(dp(indicatorThickness)));
    const ImVec2 half = vertical ? ImVec2{th * 0.5f, length * 0.5f} : ImVec2{length * 0.5f, th * 0.5f};
    draw::fillRoundRect(dl, {c.x - half.x, c.y - half.y}, {c.x + half.x, c.y + half.y}, th * 0.5f,
                        disabled ? look.colors.neutralForegroundDisabled : look.colors.compoundBrandStroke);
}

} // namespace imlui::fluent
