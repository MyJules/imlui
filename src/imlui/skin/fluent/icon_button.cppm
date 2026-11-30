// Fluent icon buttons: Fluent UI React v9's icon-only Button and ToggleButton (a controlHeight square, v9's iconOnly
// sizes: 32dp at medium, the iconSize icon centered), for every IconButtonVariant.
//
//   standard            -> subtle (transparent at rest; the icon turns brand on hover and press); a checked toggle is
//                          a checked subtle ToggleButton (subtleBackgroundSelected)
//   filled              -> primary (accent); a toggle is secondary unchecked and a checked primary ToggleButton
//                          (brandBackgroundSelected) checked
//   tonal, outlined     -> secondary (standard); a checked toggle is a checked secondary ToggleButton
//                          (neutralBackground1Selected inside neutralStroke1)
//
// `tint` colors the icon unless disabled. Same return value as md::iconButton (clicked); the element flips a toggle.
export module imlui.skin.fluent.icon_button;

import std;

import imgui;
import imlui.color;
import imlui.controls;
import imlui.skin.fluent.button;
import imlui.skin.fluent.common;
import imlui.theme.fluent_colors;
import imlui.widgets.button;
import imlui.widgets.common;

export namespace imlui::fluent {

/// An icon button (md::iconButton's parameters); returns whether it was clicked.
bool iconButton(const Look& look, const char* id, std::string_view iconName, IconButtonVariant variant, bool toggle,
                bool selected, std::optional<Color> tint);
/// The size iconButton() takes: controlHeight square.
[[nodiscard]] ImVec2 iconButtonSize(const Look& look);
/// The fill family an icon button draws with (a checked toggle draws that family's toggleColors()).
[[nodiscard]] Fill iconButtonFill(IconButtonVariant variant, bool toggle, bool selected);

} // namespace imlui::fluent

module :private;

namespace imlui::fluent {

Fill iconButtonFill(IconButtonVariant variant, bool toggle, bool selected) {
    switch (variant) {
    case IconButtonVariant::Standard: return Fill::Subtle;
    case IconButtonVariant::Filled: return toggle && !selected ? Fill::Standard : Fill::Accent;
    case IconButtonVariant::Tonal:
    case IconButtonVariant::Outlined: return Fill::Standard;
    }
    return Fill::Subtle;
}

ImVec2 iconButtonSize(const Look& look) {
    const float h = controlHeight(look);
    return {h, h};
}

bool iconButton(const Look& look, const char* id, std::string_view iconName, IconButtonVariant variant, bool toggle,
                bool selected, std::optional<Color> tint) {
    const ImVec2 size = iconButtonSize(look);
    const ImVec2 p = ImGui::GetCursorScreenPos();
    const bool clicked = invisibleButton(id, size);
    const ItemState item = itemState();
    const State state = stateOf(item);
    const Fill fill = iconButtonFill(variant, toggle, selected);
    const bool checked = toggle && selected;
    const auto colorsOf = [&](State s) { return checked ? toggleColors(look, fill, s) : controlColors(look, fill, s); };
    const ControlColors c = fadedColors(item.id, state, colorsOf);
    Color icon = fill == Fill::Subtle && !checked
                     ? fadedColors(item.id, state, [&](State s) { return subtleIconColor(look, s, colorsOf(s).text); })
                     : c.text;
    if (tint && state != State::Disabled) icon = *tint;

    ImDrawList* dl = ImGui::GetWindowDrawList();
    const ImVec2 q{p.x + size.x, p.y + size.y};
    const float radius = controlRadius(look);
    drawControl(dl, p, q, radius, c, strokeWidth(look));
    md::drawIcon(dl, iconName, {std::round((p.x + q.x) * 0.5f), std::round((p.y + q.y) * 0.5f)}, iconSize(look), icon);
    if (item.focused) drawButtonFocus(dl, look, p, q, radius, fill, item.hovered);
    return clicked;
}

} // namespace imlui::fluent
