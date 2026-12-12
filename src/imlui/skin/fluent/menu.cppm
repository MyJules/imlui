// Fluent menus: Fluent 2's Menu (MenuPopover, MenuList, MenuItem, MenuDivider), for Skin::menuItem,
// Skin::beginMenu/endMenu and Skin::beginAnchoredMenu/endAnchoredMenu.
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
// The checkmark slot (MenuItemCheckbox, MenuItemRadio): while any row of the menu is checkable
// (widgets::menuHasChecks(), v9's hasCheckmarks), every row, a submenu's included, has a 16dp column with v9's 4dp gap
// before its icon slot; a checked row shows the 16dp `checkmark` there (v9's Checkmark16Filled; the bundled icons are
// Regular), in the icon's color. The icon slot stays the item's own, so a checkable row can have an icon too.
//
// `subText` (v9's MenuItem subText): a second line under the label, in the caption style (caption1: imlui maps no
// Regular caption2, v9's) and neutralForeground3 (Hover / Pressed; disabled neutralForegroundDisabled). The row grows
// by the caption's line (48dp); the label keeps its place on the first line, with the checkmark and the icon beside
// it, and the shortcut and a chevron are centered in the row (v9's multiline item).
//
// A split row (v9's MenuSplitGroup, a Menu with `split`): the main part is a row as wide as the menu less the trigger,
// its highlight square at the right; the trigger is 31dp: a 1dp neutralStroke1 divider 24dp high at its left (v9's
// ::before), 4dp, the chevron, 6dp, its highlight square at the left. The main part is chosen like a MenuItem (the
// menu closes); the trigger opens the submenu (hover, a click, the arrow keys: ImGui's BeginMenu under it).
//
// A submenu's row (a Menu inside a menu) is a row like the others with a chevron (`chevron_right`, 20dp) at its right,
// highlighted while its submenu is open; ImGui's BeginMenu does its behavior (hovering opens it, the arrow keys, the
// child menu's place) under the row, invisible. A menu-bar menu keeps ImGui's title item.
//
// A Divider in a menu is Fluent's MenuDivider (fluent::divider): a 1dp neutralStroke2 line across the whole menu with
// 4dp and the list's gap around it.
//
// The behavior is md's: the same ImGui popups and IDs, ImGui::Selectable rows (closing the menu unless
// `closeOnClick` is false), the same shrink-to-fit menu box (widgets::pushMenuBox) and the anchored placement (below
// the anchor, kept inside the main viewport; at most 8 rows high, then scrolling).
export module imlui.skin.fluent.menu;

import std;

import imgui;
import imlui.runtime.owned_windows;
import imlui.color;
import imlui.controls;
import imlui.skin.fluent.colors;
import imlui.skin.fluent.common;
import imlui.theme.dpi;
import imlui.theme.icons;
import imlui.theme.typography;
import imlui.runtime.layout_box;
import imlui.widgets.anchored_popup;
import imlui.widgets.common;
import imlui.widgets.menu;

export namespace imlui::fluent {

/// Draws a menu row (Skin::menuItem's options); returns whether it was chosen.
bool menuItem(const Look& look, const char* id, const MenuItemOptions& o);
/// Begins a menu-bar menu or a submenu with the flyout style (Skin::beginMenu's parameters); endMenu() after it
/// returned true.
bool beginMenu(const Look& look, const char* label, float minWidth);
/// Begins a split submenu row (Skin::beginSplitMenu's parameters); endMenu() after it returned `open`.
SplitMenuResult beginSplitMenu(const Look& look, const char* label, float minWidth);
void endMenu();
/// Begins a flyout anchored to [a, b] (Skin::beginAnchoredMenu's parameters); endAnchoredMenu() after it returned true.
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
/// The checkmark slot's width, dp (v9's checkmark: 16px), and the gap after it (the item's 4px column gap).
inline constexpr float menuCheckSize = 16.0f;
inline constexpr float menuCheckGap = 4.0f;
/// A split row's trigger, dp: the 1dp divider, 4dp, the 20dp chevron and 6dp of padding.
inline constexpr float menuSplitTriggerWidth = 31.0f;
/// A menu row's height with a subText line, pixels: menuRowHeight() and the caption's line.
[[nodiscard]] float menuRowHeightWithSubText(const Look& look);

/// A menu row's colors in `state` (`selected`: neutralBackground1Selected at rest).
struct MenuRowColors {
    Color fill;      ///< the highlight
    Color text;      ///< the label
    Color icon;      ///< the icon and a submenu's chevron
    Color secondary; ///< the shortcut
};

} // namespace imlui::fluent

module :private;

namespace imlui::fluent {

[[nodiscard]] MenuRowColors menuRowColors(const Look& look, State state, bool selected);

namespace {

constexpr float menuRowExtra = 8.0f; // dp over compactHeight: the item (32dp)
constexpr float itemPadding = 6.0f;  // dp inside the highlight (MenuItem's padding)
constexpr float contentPad = 2.0f;   // dp around the label and the shortcut
constexpr float menuIconGap = 4.0f;  // dp between the icon slot and the label
constexpr float shortcutGap = 24.0f; // dp between the label and the shortcut, at the least
constexpr float chevronSize = 20.0f; // dp: a submenu's indicator
constexpr float anchorGap = 2.0f;    // dp between the anchor and its flyout
constexpr float splitLine = 24.0f;   // dp: a split row's divider
constexpr int visibleRows = 8;       // an anchored menu's height before it scrolls

/// The flyout's padding: menuPaddingY above and below the rows, none at the sides.
ImVec2 menuPadding() { return {0, dp(menuPaddingY)}; }

/// The highlight of the row at `p`, `w` x `h`.
std::pair<ImVec2, ImVec2> highlight(ImVec2 p, float w, float h) {
    const float x = dp(menuRowInsetX), y = std::round(dp(menuRowGap) * 0.5f);
    return {{p.x + x, p.y + y}, {p.x + w - x, p.y + h - y}};
}

/// The row's width before the checkmark slot's end: the item's padding, the slot and its gap when the menu has one.
float checkEnd(bool checks) { return dp(itemPadding) + (checks ? dp(menuCheckSize) + dp(menuCheckGap) : 0.0f); }

/// The row's width before the label: the item's padding, the checkmark slot and the icon slot when it has them, the
/// label's padding.
float labelStart(const Look& look, bool lead, bool checks) {
    return checkEnd(checks) + (lead ? dp(iconSize(look)) + dp(menuIconGap) : 0.0f) + dp(contentPad);
}

/// A submenu row's ImGui BeginMenu (`label`), an invisible item over [p.x + x0, p.x + w] x [p.y, p.y + h] with the
/// flyout style. ImGui's BeginMenu item is a selectable a line of text high, spanning to the menu's right edge; the
/// item spacing, pushed for it, grows its rect by half of it above and below, so with the cursor half of it lower the
/// item covers the row. Leaves the parent's cursor at the next row.
bool beginMenuItemOver(const Look& look, const char* label, ImVec2 p, float x0, float w, float h) {
    ImGuiWindow* parent = ImGui::GetCurrentContext()->CurrentWindow;
    const float extra = std::max(0.0f, h - ImGui::GetFontSize());
    const float maxX = parent->DC.CursorMaxPos.x, maxY = parent->DC.CursorMaxPos.y;
    ImGui::SetCursorScreenPos({p.x + x0, p.y + std::trunc(extra * 0.5f)});
    pushFlyoutStyle(look, menuPadding());
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, {0, extra});
    constexpr ImVec4 none{0, 0, 0, 0};
    for (const ImGuiCol hidden :
         {ImGuiCol_Text, ImGuiCol_Header, ImGuiCol_HeaderHovered, ImGuiCol_HeaderActive, ImGuiCol_NavCursor})
        ImGui::PushStyleColor(hidden, none);
    const bool open = ImGui::BeginMenu(widgets::imguiLabel(label).c_str());
    if (open) windows::note(); // the submenu's window, the element's
    ImGui::PopStyleColor(5);
    ImGui::PopStyleVar();
    popFlyoutStyle();
    // The row ends where the next one starts (the item spacing put the cursor half of it further), and ImGui's menu
    // columns (the hidden label's width) don't widen the menu past the row.
    parent->DC.CursorPos.y = p.y + h;
    parent->DC.CursorMaxPos.x = std::max(maxX, p.x + w);
    parent->DC.CursorMaxPos.y = std::max(maxY, p.y + h);
    return open;
}

/// After an open submenu's row: the flyout surface and the rows' layout.
void openSubmenu(const Look& look, ImVec2 a, ImVec2 b, float minWidth) {
    beginFlyoutSurface(look, a, b);
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, {0, 0});
    widgets::pushMenuBox(minWidth);
}

} // namespace

float menuRowHeight(const Look& look) {
    return compactHeight(look) + dp((menuRowExtra + menuRowGap) * look.tokens.density);
}

float menuRowHeightWithSubText(const Look& look) { return menuRowHeight(look) + lineAdvance(captionStyle); }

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

bool menuItem(const Look& look, const char* id, const MenuItemOptions& o) {
    if (o.checkable) widgets::noteMenuCheck();
    const bool two = !o.subText.empty();
    const float h = two ? menuRowHeightWithSubText(look) : menuRowHeight(look);
    const bool lead = showsIcon(o.icon) || o.reserveIcon;
    const bool checks = o.checkable || widgets::menuHasChecks();
    const Content icon = content(look, {}, o.icon);
    const float trailW = o.shortcut.empty() ? 0.0f : draw::measure(captionStyle, o.shortcut).x;
    const float inner = dp(itemPadding) + dp(contentPad); // the highlight's edge to the shortcut's
    const float textW =
        std::max(draw::measure(bodyStyle, o.label).x, two ? draw::measure(captionStyle, o.subText).x : 0.0f);
    float natural = 2.0f * dp(menuRowInsetX) + labelStart(look, lead, checks) + textW + inner;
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
        id, o.selected, o.closeOnClick ? ImGuiSelectableFlags_None : ImGuiSelectableFlags_NoAutoClosePopups, {w, h});
    ImGui::PopStyleColor(4);
    const ItemState item = itemState();
    const MenuRowColors c = menuRowColors(look, stateOf(item), o.selected);

    ImDrawList* dl = ImGui::GetWindowDrawList();
    const auto [a, b] = highlight(p, w, h);
    const float radius = controlRadius(look);
    draw::fillRoundRect(dl, a, b, radius, c.fill);
    // The label's line: the row's middle, or with a subText the first line's (the single row's middle).
    const float cy = (a.y + b.y) * 0.5f;
    const float labelCy = two ? a.y + (menuRowHeight(look) - dp(menuRowGap)) * 0.5f : cy;
    if (o.checkable && o.checked)
        draw::drawIcon(dl, "checkmark", {a.x + dp(itemPadding) + dp(menuCheckSize) * 0.5f, labelCy}, menuCheckSize,
                       c.icon);
    if (icon.iconPx > 0) drawContent(dl, icon, a.x + checkEnd(checks), labelCy, c.icon);
    const float x = a.x + labelStart(look, lead, checks);
    draw::drawText(dl, bodyStyle, {x, draw::textTop(bodyStyle, labelCy)}, c.text, o.label);
    if (two) {
        const float subCy = labelCy + lineAdvance(bodyStyle) * 0.5f + lineAdvance(captionStyle) * 0.5f;
        draw::drawText(dl, captionStyle, {x, draw::textTop(captionStyle, subCy)}, c.secondary, o.subText);
    }
    if (trailW > 0)
        draw::drawText(dl, captionStyle, {b.x - inner - trailW, draw::textTop(captionStyle, cy)}, c.secondary,
                       o.shortcut);
    if (item.focused) drawFocusRect(dl, a, b, radius, look);
    return clicked;
}

bool beginMenu(const Look& look, const char* label, float minWidth) {
    ImGuiWindow* parent = ImGui::GetCurrentContext()->CurrentWindow;
    if (parent->DC.MenuBarAppending) {
        // A menu bar's title: ImGui's item, the menu bar keeping its own item spacing.
        pushFlyoutStyle(look, menuPadding());
        // ImGui draws the title: the text verbatim, a "##" in it too.
        const bool open = ImGui::BeginMenu(widgets::imguiLabel(label).c_str());
        popFlyoutStyle();
        if (open) {
            windows::note(); // the submenu's window, the element's
            // ImGui's BeginMenu leaves the title's item as the last one.
            beginFlyoutSurface(look, ImGui::GetItemRectMin(), ImGui::GetItemRectMax());
            ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, {0, 0});
            widgets::pushMenuBox(minWidth);
        }
        return open;
    }

    // A submenu's row.
    const float h = menuRowHeight(look);
    const std::string_view text = widgets::visibleLabel(label);
    const bool checks = widgets::menuHasChecks();
    const float natural = std::max(dp(menuMinWidth), 2.0f * dp(menuRowInsetX) + labelStart(look, false, checks) +
                                                         draw::measure(bodyStyle, text).x + dp(shortcutGap) +
                                                         dp(chevronSize) + dp(itemPadding));
    const float w = layout::claimWidth(natural);
    const ImVec2 p = ImGui::GetCursorScreenPos();
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const bool open = beginMenuItemOver(look, label, p, 0.0f, w, h);

    // Open, the row stays highlighted (Fluent's submenuOpen: the hover colors); the item's state is then the child
    // menu's, not the row's.
    const ItemState item = open ? ItemState{} : itemState();
    const MenuRowColors c = menuRowColors(look, open ? State::Hover : stateOf(item), false);
    const auto [a, b] = highlight(p, w, h);
    const float radius = controlRadius(look);
    draw::fillRoundRect(dl, a, b, radius, c.fill);
    const float cy = (a.y + b.y) * 0.5f;
    draw::drawText(dl, bodyStyle, {a.x + labelStart(look, false, checks), draw::textTop(bodyStyle, cy)}, c.text, text);
    draw::drawIcon(dl, "chevron_right", {b.x - dp(itemPadding) - dp(chevronSize) * 0.5f, cy}, chevronSize, c.icon);
    if (item.focused) drawFocusRect(dl, a, b, radius, look);

    if (open) openSubmenu(look, a, b, minWidth);
    return open;
}

SplitMenuResult beginSplitMenu(const Look& look, const char* label, float minWidth) {
    if (ImGui::GetCurrentContext()->CurrentWindow->DC.MenuBarAppending)
        return {beginMenu(look, label, minWidth), false};
    const float h = menuRowHeight(look);
    const std::string_view text = widgets::visibleLabel(label);
    const bool checks = widgets::menuHasChecks();
    const float trigger = dp(menuSplitTriggerWidth);
    const float natural =
        std::max(dp(menuMinWidth), 2.0f * dp(menuRowInsetX) + labelStart(look, false, checks) +
                                       draw::measure(bodyStyle, text).x + dp(contentPad) + dp(itemPadding) + trigger);
    const float w = layout::claimWidth(natural);
    const ImVec2 p = ImGui::GetCursorScreenPos();
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const auto [a, b] = highlight(p, w, h);
    const float split = b.x - trigger; // the divider's x: the main part's end, the trigger's start

    ImGui::PushID(label);
    constexpr ImVec4 none{0, 0, 0, 0};
    ImGui::PushStyleColor(ImGuiCol_Header, none);
    ImGui::PushStyleColor(ImGuiCol_HeaderHovered, none);
    ImGui::PushStyleColor(ImGuiCol_HeaderActive, none);
    ImGui::PushStyleColor(ImGuiCol_NavCursor, none);
    const bool triggered = ImGui::Selectable("##main", false, ImGuiSelectableFlags_None, {split - p.x, h});
    ImGui::PopStyleColor(4);
    const ItemState main = itemState();
    ImGui::PopID();
    // The trigger is ImGui's BeginMenu item of the title, as a plain submenu's (BeginMenu leaves the child menu's
    // window current, with its own ID stack).
    const bool open = beginMenuItemOver(look, label, p, split - p.x, w, h);
    const ItemState part =
        open ? ItemState{.id = 0, .hovered = false, .pressed = false, .disabled = main.disabled, .focused = false}
             : itemState();

    const float radius = controlRadius(look);
    const MenuRowColors mc = menuRowColors(look, stateOf(main), false);
    const MenuRowColors tc = menuRowColors(look, open ? State::Hover : stateOf(part), false);
    draw::fillRoundRect(dl, a, {split, b.y}, radius, mc.fill, ImDrawFlags_RoundLeft);
    draw::fillRoundRect(dl, {split, a.y}, b, radius, tc.fill, ImDrawFlags_RoundRight);
    const float cy = (a.y + b.y) * 0.5f;
    draw::drawText(dl, bodyStyle, {a.x + labelStart(look, false, checks), draw::textTop(bodyStyle, cy)}, mc.text, text);
    const Color line = main.disabled ? look.colors.neutralForegroundDisabled : look.colors.neutralStroke1;
    draw::vLine(dl, split, std::round(cy - dp(splitLine) * 0.5f), std::round(cy + dp(splitLine) * 0.5f), line,
                strokeWidth(look));
    draw::drawIcon(dl, "chevron_right", {b.x - dp(itemPadding) - dp(chevronSize) * 0.5f, cy}, chevronSize, tc.icon);
    if (main.focused) drawFocusRect(dl, a, {split, b.y}, radius, look);
    if (part.focused) drawFocusRect(dl, {split, a.y}, b, radius, look);

    if (open) openSubmenu(look, a, b, minWidth);
    return {open, triggered};
}

void endMenu() {
    widgets::popMenuBox();
    ImGui::PopStyleVar();
    endFlyoutSurface();
    ImGui::EndMenu();
}

bool beginAnchoredMenu(const Look& look, const char* popupId, ImVec2 a, ImVec2 b, float minWidth) {
    // beginFlyout's steps, with the rows' zero item spacing already set for BeginPopup (md's anchored menu sets it
    // there too: ImGui sizes a window's menu columns from it).
    const widgets::AnchoredPopup placed = placeFlyout(look, popupId, a, b, minWidth, dp(anchorGap));
    ImGui::SetNextWindowSizeConstraints(
        {minWidth, 0}, {draw::hugeExtent, menuRowHeight(look) * visibleRows + 2.0f * dp(menuPaddingY)});
    pushFlyoutStyle(look, menuPadding());
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, {0, 0});
    const bool open = ImGui::BeginPopup(popupId, ImGuiWindowFlags_NoMove);
    if (open) windows::note(); // the menu's window, the element's
    ImGui::PopStyleVar();
    popFlyoutStyle();
    widgets::trackAnchoredPopup(placed, open);
    if (open) {
        beginFlyoutSurface(look, a, b);
        ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, {0, 0});
        widgets::pushMenuBox(minWidth);
    }
    return open;
}

void endAnchoredMenu() {
    widgets::popMenuBox();
    ImGui::PopStyleVar();
    endFlyoutSurface();
    ImGui::EndPopup();
}

} // namespace imlui::fluent
