// Fluent menus: Fluent 2's Menu (MenuPopover, MenuList, MenuItem, MenuDivider), for md::menuItem,
// md::beginMenu/endMenu and md::beginAnchoredMenu/endAnchoredMenu.
//
// The flyout (MenuPopover): neutralBackground1, the control radius (borderRadiusMedium), no visible border, a
// `shadow16`, 4dp padding above and below the rows (no side padding: the rows are the menu's width, like md's, and
// draw their highlight 5dp inside it, Fluent's 4dp padding inside its 1dp transparent border). At least 138dp wide.
//
// A row (MenuItem): a 32dp item (compactHeight + 8dp, the 8dp scaled by the density) and the list's 2dp gap, so
// menuRowHeight() is 34dp; the item's highlight is the row less 1dp at the top and the bottom and 5dp at the sides,
// with the control radius: transparent at rest, neutralBackground1Hover / Pressed. Inside it 6dp of padding, the icon
// slot (iconSize, 20dp, and 4dp), the label in body text 2dp further, in neutralForeground2 (Hover / Pressed); a
// hovered row's icon turns neutralForeground2BrandSelected. The shortcut (secondary content) in the caption style and
// neutralForeground3, right-aligned 8dp inside the highlight. Disabled: neutralForegroundDisabled.
//
// A submenu's row (a Menu inside a menu) is a row like the others with a chevron (`chevron_right`, 20dp) at its right,
// highlighted while its submenu is open; ImGui's BeginMenu does its behavior (hovering opens it, the arrow keys, the
// child menu's place) under the row, invisible. A menu-bar menu keeps ImGui's title item.
//
// A Divider in a menu is Fluent's MenuDivider (fluent::divider): a 1dp neutralStroke2 line across the whole menu with
// 4dp and the list's gap around it.
//
// The behavior is md's: the same ImGui popups and IDs, ImGui::Selectable rows (closing the menu unless
// `closeOnClick` is false), the same shrink-to-fit menu box (md::pushMenuBox) and the anchored placement (below the
// anchor, kept inside the main viewport; at most 8 rows high, then scrolling).
export module imlui.skin.fluent.menu;

import std;

import imgui;
import imlui.runtime.owned_windows;
import imlui.color;
import imlui.skin.fluent.common;
import imlui.theme.dpi;
import imlui.theme.fluent_colors;
import imlui.theme.icons;
import imlui.theme.typography;
import imlui.runtime.layout_box;
import imlui.widgets.anchored_popup;
import imlui.widgets.common;
import imlui.widgets.menu;

export namespace imlui::fluent {

/// Draws a menu row (md::menuItem's parameters); returns whether it was chosen.
bool menuItem(const Look& look, const char* id, std::string_view label, std::string_view leadingIcon,
              std::string_view trailing, bool selected, bool closeOnClick, bool reserveIcon);
/// Begins a menu-bar menu or a submenu with the flyout style (md::beginMenu's parameters); endMenu() after it
/// returned true.
bool beginMenu(const Look& look, const char* label, float minWidth);
void endMenu();
/// Begins a flyout anchored to [a, b] (md::beginAnchoredMenu's parameters); endAnchoredMenu() after it returned true.
bool beginAnchoredMenu(const Look& look, const char* popupId, ImVec2 a, ImVec2 b, float minWidth);
void endAnchoredMenu();

/// A menu row's height, pixels: the item and the list's gap.
[[nodiscard]] float menuRowHeight(const Look& look);
/// The gap between two items' highlights, dp (MenuList's).
inline constexpr float menuRowGap = 2.0f;
/// How far a row's highlight lies inside the menu's sides, dp (the popover's padding and border).
inline constexpr float menuRowInsetX = 5.0f;
/// The flyout's padding above the first row and below the last, dp: with the row's half gap, the popover's padding
/// and border.
inline constexpr float menuPaddingY = 4.0f;
/// The menu's minimum width, dp (MenuPopover's).
inline constexpr float menuMinWidth = 138.0f;

/// A menu row's colors in `state` (`selected`: neutralBackground1Selected at rest).
struct MenuRowColors {
    Color fill;      ///< the highlight
    Color text;      ///< the label
    Color icon;      ///< the icon and a submenu's chevron
    Color secondary; ///< the shortcut
};
[[nodiscard]] MenuRowColors menuRowColors(const Look& look, State state, bool selected);

} // namespace imlui::fluent

module :private;

namespace imlui::fluent {

namespace {

constexpr float rowExtra = 8.0f;     // dp over compactHeight: the item (32dp)
constexpr float itemPadding = 6.0f;  // dp inside the highlight (MenuItem's padding)
constexpr float contentPad = 2.0f;   // dp around the label and the shortcut
constexpr float iconGap = 4.0f;      // dp between the icon slot and the label
constexpr float shortcutGap = 24.0f; // dp between the label and the shortcut, at the least
constexpr float chevronSize = 20.0f; // dp: a submenu's indicator
constexpr float anchorGap = 2.0f;    // dp between the anchor and its flyout
constexpr int visibleRows = 8;       // an anchored menu's height before it scrolls

/// The flyout's padding: menuPaddingY above and below the rows, none at the sides.
ImVec2 menuPadding() { return {0, dp(menuPaddingY)}; }

/// The highlight of the row at `p`, `w` x `h`.
std::pair<ImVec2, ImVec2> highlight(ImVec2 p, float w, float h) {
    const float x = dp(menuRowInsetX), y = std::round(dp(menuRowGap) * 0.5f);
    return {{p.x + x, p.y + y}, {p.x + w - x, p.y + h - y}};
}

/// The row's width before the label: the item's padding, the icon slot when it has one, the label's padding.
float labelStart(const Look& look, bool lead) {
    return dp(itemPadding) + (lead ? dp(iconSize(look)) + dp(iconGap) : 0.0f) + dp(contentPad);
}

} // namespace

float menuRowHeight(const Look& look) {
    return compactHeight(look) + dp((rowExtra + menuRowGap) * look.tokens.density);
}

MenuRowColors menuRowColors(const Look& look, State state, bool selected) {
    const Colors& c = look.colors;
    switch (state) {
    case State::Hover:
        return {c.neutralBackground1Hover, c.neutralForeground2Hover, c.neutralForeground2BrandSelected,
                c.neutralForeground3Hover};
    case State::Pressed:
        return {c.neutralBackground1Pressed, c.neutralForeground2Pressed, c.neutralForeground2BrandSelected,
                c.neutralForeground3Pressed};
    case State::Disabled:
        return {selected ? c.neutralBackground1Selected : Color{0, 0, 0, 0}, c.neutralForegroundDisabled,
                c.neutralForegroundDisabled, c.neutralForegroundDisabled};
    case State::Rest: break;
    }
    return {selected ? c.neutralBackground1Selected : Color{0, 0, 0, 0}, c.neutralForeground2, c.neutralForeground2,
            c.neutralForeground3};
}

bool menuItem(const Look& look, const char* id, std::string_view label, std::string_view leadingIcon,
              std::string_view trailing, bool selected, bool closeOnClick, bool reserveIcon) {
    const float h = menuRowHeight(look);
    const bool lead = hasIcon(leadingIcon) || reserveIcon;
    const Content icon = content(look, {}, leadingIcon);
    const float trailW = trailing.empty() ? 0.0f : md::measure(captionStyle, trailing).x;
    const float inner = dp(itemPadding) + dp(contentPad); // the highlight's edge to the shortcut's
    float natural = 2.0f * dp(menuRowInsetX) + labelStart(look, lead) + md::measure(bodyStyle, label).x + inner;
    if (trailW > 0) natural += dp(shortcutGap) + trailW;
    natural = std::max(natural, dp(menuMinWidth));
    const float w = layout::claimWidth(natural);

    const ImVec2 p = ImGui::GetCursorScreenPos();
    // The row draws its own highlight and focus rectangle: ImGui's are hidden.
    constexpr ImVec4 none{0, 0, 0, 0};
    ImGui::PushStyleColor(ImGuiCol_Header, none);
    ImGui::PushStyleColor(ImGuiCol_HeaderHovered, none);
    ImGui::PushStyleColor(ImGuiCol_HeaderActive, none);
    ImGui::PushStyleColor(ImGuiCol_NavCursor, none);
    const bool clicked = ImGui::Selectable(
        id, selected, closeOnClick ? ImGuiSelectableFlags_None : ImGuiSelectableFlags_NoAutoClosePopups, {w, h});
    ImGui::PopStyleColor(4);
    const ItemState item = itemState();
    const MenuRowColors c = menuRowColors(look, stateOf(item), selected);

    ImDrawList* dl = ImGui::GetWindowDrawList();
    const auto [a, b] = highlight(p, w, h);
    const float radius = controlRadius(look);
    md::fillRoundRect(dl, a, b, radius, c.fill);
    const float cy = (a.y + b.y) * 0.5f;
    if (icon.iconPx > 0) drawContent(dl, icon, a.x + dp(itemPadding), cy, c.icon);
    md::drawText(dl, bodyStyle, {a.x + labelStart(look, lead), md::textTop(bodyStyle, cy)}, c.text, label);
    if (trailW > 0)
        md::drawText(dl, captionStyle, {b.x - inner - trailW, md::textTop(captionStyle, cy)}, c.secondary, trailing);
    if (item.focused) drawFocusRect(dl, a, b, radius, look);
    return clicked;
}

bool beginMenu(const Look& look, const char* label, float minWidth) {
    ImGuiWindow* parent = ImGui::GetCurrentContext()->CurrentWindow;
    if (parent->DC.MenuBarAppending) {
        // A menu bar's title: ImGui's item, the menu bar keeping its own item spacing.
        pushFlyoutStyle(look, menuPadding());
        const bool open = ImGui::BeginMenu(label);
        popFlyoutStyle();
        if (open) {
            windows::note(); // the submenu's window, the element's
            // ImGui's BeginMenu leaves the title's item as the last one.
            beginFlyoutSurface(look, ImGui::GetItemRectMin(), ImGui::GetItemRectMax());
            ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, {0, 0});
            md::pushMenuBox(minWidth);
        }
        return open;
    }

    // A submenu's row. ImGui's BeginMenu item is a selectable a line of text high; the item spacing, pushed for it,
    // grows its rect by half of it above and below, so with the cursor half of it lower the item covers the row.
    const float h = menuRowHeight(look);
    const std::string_view text = md::visibleLabel(label);
    const float natural =
        std::max(dp(menuMinWidth), 2.0f * dp(menuRowInsetX) + labelStart(look, false) + md::measure(bodyStyle, text).x +
                                       dp(shortcutGap) + dp(chevronSize) + dp(itemPadding));
    const float w = layout::claimWidth(natural);
    const ImVec2 p = ImGui::GetCursorScreenPos();
    const float extra = std::max(0.0f, h - ImGui::GetFontSize());
    const float maxY = parent->DC.CursorMaxPos.y;
    ImDrawList* dl = ImGui::GetWindowDrawList();
    ImGui::SetCursorScreenPos({p.x, p.y + std::trunc(extra * 0.5f)});
    pushFlyoutStyle(look, menuPadding());
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, {0, extra});
    constexpr ImVec4 none{0, 0, 0, 0};
    for (const ImGuiCol hidden :
         {ImGuiCol_Text, ImGuiCol_Header, ImGuiCol_HeaderHovered, ImGuiCol_HeaderActive, ImGuiCol_NavCursor})
        ImGui::PushStyleColor(hidden, none);
    const bool open = ImGui::BeginMenu(label);
    if (open) windows::note(); // the submenu's window, the element's
    ImGui::PopStyleColor(5);
    ImGui::PopStyleVar();
    popFlyoutStyle();
    // The row ends where the next one starts (the item spacing put the cursor half of it further).
    parent->DC.CursorPos.y = p.y + h;
    parent->DC.CursorMaxPos.y = std::max(maxY, p.y + h);

    // Open, the row stays highlighted (Fluent's submenuOpen: the hover colors); the item's state is then the child
    // menu's, not the row's.
    const ItemState item = open ? ItemState{} : itemState();
    const MenuRowColors c = menuRowColors(look, open ? State::Hover : stateOf(item), false);
    const auto [a, b] = highlight(p, w, h);
    const float radius = controlRadius(look);
    md::fillRoundRect(dl, a, b, radius, c.fill);
    const float cy = (a.y + b.y) * 0.5f;
    md::drawText(dl, bodyStyle, {a.x + labelStart(look, false), md::textTop(bodyStyle, cy)}, c.text, text);
    md::drawIcon(dl, "chevron_right", {b.x - dp(itemPadding) - dp(chevronSize) * 0.5f, cy}, chevronSize, c.icon);
    if (item.focused) drawFocusRect(dl, a, b, radius, look);

    if (open) {
        beginFlyoutSurface(look, a, b);
        ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, {0, 0});
        md::pushMenuBox(minWidth);
    }
    return open;
}

void endMenu() {
    md::popMenuBox();
    ImGui::PopStyleVar();
    endFlyoutSurface();
    ImGui::EndMenu();
}

bool beginAnchoredMenu(const Look& look, const char* popupId, ImVec2 a, ImVec2 b, float minWidth) {
    // beginFlyout's steps, with the rows' zero item spacing already set for BeginPopup (md's anchored menu sets it
    // there too: ImGui sizes a window's menu columns from it).
    const md::AnchoredPopup placed = placeFlyout(look, popupId, a, b, minWidth, dp(anchorGap));
    ImGui::SetNextWindowSizeConstraints({minWidth, 0},
                                        {md::hugeExtent, menuRowHeight(look) * visibleRows + 2.0f * dp(menuPaddingY)});
    pushFlyoutStyle(look, menuPadding());
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, {0, 0});
    const bool open = ImGui::BeginPopup(popupId, ImGuiWindowFlags_NoMove);
    if (open) windows::note(); // the menu's window, the element's
    ImGui::PopStyleVar();
    popFlyoutStyle();
    md::trackAnchoredPopup(placed, open);
    if (open) {
        beginFlyoutSurface(look, a, b);
        ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, {0, 0});
        md::pushMenuBox(minWidth);
    }
    return open;
}

void endAnchoredMenu() {
    md::popMenuBox();
    ImGui::PopStyleVar();
    endFlyoutSurface();
    ImGui::EndPopup();
}

} // namespace imlui::fluent
