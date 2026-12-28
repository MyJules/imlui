// Material menus: popup styling, menu rows, dividers and anchored (dropdown-style) menus, in the core's menu box
// (imlui.widgets.menu).
export module imlui.skin.material.menu;

import std;

import imgui;
import imlui.color;
import imlui.controls;
import imlui.runtime.frame_request;
import imlui.runtime.layout_box;
import imlui.runtime.owned_windows;
import imlui.theme.dpi;
import imlui.theme.icons;
import imlui.theme.scheme;
import imlui.theme.typography;
import imlui.widgets.anchored_popup;
import imlui.skin.material.common;
import imlui.widgets.menu;

export namespace imlui::md {

/// One menu row (controlHeight + 8dp, 48dp; 64dp with a `supportingText` line). Must be inside a popup/menu. Returns
/// true when chosen. Every row is as wide as the widest (layout::claimWidth in the menu's shrink-to-fit box), so the
/// menu shrinks back when its rows get shorter. Material has no checkmark column of its own: a checkable row shows its
/// check in the leading icon slot (instead of the icon while checked), and while the menu has a checkable row every
/// row keeps that slot.
bool menuItem(const char* id, const MenuItemOptions& o);
/// The same with the options spelled out.
bool menuItem(const char* id, std::string_view label, std::string_view leadingIcon = {}, std::string_view trailing = {},
              bool selected = false, bool closeOnClick = true, bool reserveIcon = false);
/// A submenu's row split in two (Fluent's MenuSplitGroup): the label part is a row that is chosen like a menuItem
/// (the menu closes; `clicked`), then a divider and a chevron part that opens the submenu (`open`: endMenu() after
/// it). In a menu bar it is beginMenu() (never `clicked`).
SplitMenuResult beginSplitMenu(const char* label, float minWidth);
/// Full-width divider between menu rows.
void menuDivider();
/// Begins a menu-bar menu (`label` is its title) or, inside a menu, a submenu, with the menu styling; its content is
/// in a menu box at least `minWidth` wide. A submenu's row is a menuItem() row with a trailing arrow (Material Web's
/// sub-menu: 24dp, onSurfaceVariant), which keeps its hover layer while the submenu is open. The menu bar keeps its own
/// item spacing. Returns true while open; then call endMenu().
bool beginMenu(const char* label, float minWidth);
void endMenu();
/// Begins a dropdown-style popup anchored to [a, b] (below it, kept inside the main viewport), at least `minWidth`
/// wide. Returns true while open; then call endAnchoredMenu(). Its content is in a shrink-to-fit layout box
/// (pushMenuBox()).
bool beginAnchoredMenu(const char* popupId, ImVec2 a, ImVec2 b, float minWidth);
void endAnchoredMenu();

} // namespace imlui::md

module :private;

namespace imlui::md {

/// Push before BeginPopup/BeginMenu so the popup gets Material menu styling.
void pushMenuStyle();
void popMenuStyle();

namespace {

/// A menu's elevation, Material 3's level 2 at every level (Material Web: `md.comp.menu.container.elevation`, a
/// sub-menu's menu too); placeAnchoredPopup() draws the same.
constexpr float menuElevation = 2.0f;

/// The shadow of the menu whose window just began (a menu bar's or a submenu), under everything the window draws: its
/// draw commands go to the front of the window's. So it follows the window on the same frame, and lies over the menu
/// the submenu opens from.
void menuShadow() {
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const ImVec2 a = ImGui::GetWindowPos(), size = ImGui::GetWindowSize();
    dl->PushClipRectFullScreen();
    if (dl->CmdBuffer.back().ElemCount != 0) dl->AddDrawCmd();
    const int first = dl->CmdBuffer.Size - 1;
    draw::drawShadow(dl, a, {a.x + size.x, a.y + size.y}, dp(widgets::shape().extraSmall), menuElevation);
    dl->PopClipRect(); // the current command is a new one, the last
    ImDrawCmd* commands = dl->CmdBuffer.Data;
    if (const int last = dl->CmdBuffer.Size - 1; last > first) std::rotate(commands, commands + first, commands + last);
}

/// A menu row's leading icon slot, with the space after it: a row's label starts there while the menu has a checkable
/// row (or the row an icon).
float leadWidth() { return dp(24) + dp(12); }

/// The part of the row at `p`, `w` x `h`, that opens a submenu: from `x0` (0: the whole row) to the row's end. ImGui's
/// BeginMenu (`label`) under it is invisible, with the menu styling; the part's state layer, its arrow, `pad` from the
/// row's end, and its focus ring are drawn here (`dis`: the row is disabled). The submenu's top is at the
/// row's (Material Web's sub-menu: its start corner at the row's end corner). Leaves the parent's cursor at the next
/// row; returns whether the submenu is open.
bool submenuPart(const char* label, ImVec2 p, float x0, float w, float h, float pad, bool dis) {
    const Scheme& s = widgets::scheme();
    const ImGuiContext& g = *ImGui::GetCurrentContext();
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const ImVec2 a{p.x + x0, p.y}, b{p.x + w, p.y + h};
    const ImGuiID hoveredBefore = g.HoveredId;

    pushMenuStyle();
    ImGui::PopStyleVar(); // beginSubmenuOver() has its own item spacing
    const bool open = widgets::beginSubmenuOver(label, a, b, p.y, submenuGap(), x0 > 0.0f);
    if (open) {
        windows::note(); // the submenu's window, the element's
        menuShadow();
    }
    ImGui::PopStyleVar(3);
    ImGui::PopStyleColor(2);

    // Open, the part keeps its hover layer; the last item is then the child menu, not the part. BeginMenu never holds
    // its item active: pressed is the button down over it.
    const bool pressed = g.HoveredId != 0 && g.HoveredId != hoveredBefore && ImGui::IsMouseHoveringRect(a, b, false) &&
                         ImGui::IsMouseDown(ImGuiMouseButton_Left);
    const bool hovered = open || ImGui::IsItemHovered();
    const bool focused = !open && widgets::focusVisible();
    if ((hovered || pressed) && !dis)
        draw::fillRoundRect(dl, a, b, 0.0f,
                            s.onSurface.withAlpha(pressed ? look().pressedOpacity : look().hoverOpacity));
    draw::drawIcon(dl, "chevron_right", {b.x - pad - dp(12), p.y + h * 0.5f}, 24.0f,
                   dis ? md::disabledContent() : s.onSurfaceVariant);
    if (focused) {
        const float in = focusRingOffset() + focusRingWidth();
        focusRing(dl, {a.x + in, a.y + in}, {b.x - in, b.y - in}, 0.0f);
    }
    return open;
}

/// The content of a menu that opened: its rows touch, in a menu box at least `minWidth` wide.
void beginMenuContent(float minWidth) {
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, {0, 0});
    widgets::pushMenuBox(minWidth);
}

} // namespace

void pushMenuStyle() {
    const Scheme& s = widgets::scheme();
    ImGui::PushStyleColor(ImGuiCol_PopupBg, s.surfaceContainer.vec4());
    ImGui::PushStyleColor(ImGuiCol_Border, s.outlineVariant.withAlpha(0.5f).vec4());
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, {0, dp(8)});
    ImGui::PushStyleVar(ImGuiStyleVar_PopupRounding, dp(widgets::shape().extraSmall));
    ImGui::PushStyleVar(ImGuiStyleVar_PopupBorderSize, surfaceOutline());
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, {0, 0});
}

void popMenuStyle() {
    ImGui::PopStyleVar(4);
    ImGui::PopStyleColor(2);
}

bool menuItem(const char* id, std::string_view label, std::string_view leadingIcon, std::string_view trailing,
              bool selected, bool closeOnClick, bool reserveIcon) {
    MenuItemOptions o;
    o.label = label;
    o.icon = leadingIcon;
    o.keys = trailing;
    o.reserveIcon = reserveIcon;
    o.selected = selected;
    o.closeOnClick = closeOnClick;
    return menuItem(id, o);
}

bool menuItem(const char* id, const MenuItemOptions& o) {
    const Scheme& s = widgets::scheme();
    if (o.checkable) widgets::noteMenuCheck();
    const bool two = !o.supporting.empty();
    const float h = controlHeight(two ? 24 : 8), pad = controlPadding(12);
    const bool lead = showsIcon(o.icon) || o.reserveIcon || o.checkable || widgets::menuHasChecks();
    const std::string_view icon = o.checkable && o.checked ? std::string_view{"check"} : o.icon;
    const float textW = std::max(draw::measure(TextStyle::BodyLarge, o.label).x,
                                 two ? draw::measure(TextStyle::BodyMedium, o.supporting).x : 0.0f);
    float natural = pad + (lead ? leadWidth() : 0.0f) + textW + pad;
    if (!o.keys.empty()) natural += dp(32) + draw::measure(TextStyle::LabelLarge, o.keys).x;
    natural = std::max(natural, dp(160));
    const float w = layout::claimWidth(natural);
    ImVec2 p = ImGui::GetCursorScreenPos();
    ImGui::PushStyleColor(ImGuiCol_Header, s.secondaryContainer.vec4());
    ImGui::PushStyleColor(ImGuiCol_HeaderHovered, s.onSurface.withAlpha(look().hoverOpacity).vec4());
    ImGui::PushStyleColor(ImGuiCol_HeaderActive, s.onSurface.withAlpha(look().pressedOpacity).vec4());
    // The row draws its own focus ring (focusRing()), like every md control: ImGui's nav rectangle is hidden.
    ImGui::PushStyleColor(ImGuiCol_NavCursor, ImVec4{0, 0, 0, 0});
    bool clicked = ImGui::Selectable(
        id, o.selected, o.closeOnClick ? ImGuiSelectableFlags_None : ImGuiSelectableFlags_NoAutoClosePopups, {w, h});
    ImGui::PopStyleColor(4);
    const bool dis = widgets::itemDisabled();
    const bool focused = widgets::focusVisible();
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const float cy = p.y + h * 0.5f;
    float x = p.x + pad;
    Color fg = dis ? md::disabledContent() : (o.selected ? s.onSecondaryContainer : s.onSurface);
    const Color secondary = dis ? md::disabledContent() : s.onSurfaceVariant;
    if (lead) {
        draw::drawIcon(dl, icon, {x + dp(12), cy}, 24.0f,
                       dis ? md::disabledContent() : (o.selected ? fg : s.onSurfaceVariant));
        x += leadWidth();
    }
    if (two) {
        // The label and its supporting text (bodyMedium, onSurfaceVariant) as one block, centered in the row.
        const float l1 = lineAdvance(TextStyle::BodyLarge), l2 = lineAdvance(TextStyle::BodyMedium);
        const float top = std::round(cy - (l1 + l2) * 0.5f);
        draw::drawTextV(dl, TextStyle::BodyLarge, x, top + l1 * 0.5f, fg, o.label);
        draw::drawTextV(dl, TextStyle::BodyMedium, x, top + l1 + l2 * 0.5f, secondary, o.supporting);
    } else {
        draw::drawTextV(dl, TextStyle::BodyLarge, x, cy, fg, o.label);
    }
    if (!o.keys.empty()) {
        float tw = draw::measure(TextStyle::LabelLarge, o.keys).x;
        draw::drawTextV(dl, TextStyle::LabelLarge, p.x + w - pad - tw, cy, secondary, o.keys);
    }
    // Inside the row: the rows touch, and the menu has no side padding, so a ring outside it would be cut off and
    // painted over by the next row.
    if (focused) {
        const float in = focusRingOffset() + focusRingWidth();
        focusRing(dl, {p.x + in, p.y + in}, {p.x + w - in, p.y + h - in}, 0.0f);
    }
    return clicked;
}

SplitMenuResult beginSplitMenu(const char* label, float minWidth) {
    if (ImGui::GetCurrentContext()->CurrentWindow->DC.MenuBarAppending) return {beginMenu(label, minWidth), false};
    const Scheme& s = widgets::scheme();
    const float h = controlHeight(8), pad = controlPadding(12);
    // The chevron part: the 24dp chevron with the row's padding on each side, after a 1dp divider.
    const float trigger = dp(24) + 2.0f * pad, line = dp(1);
    const std::string_view text = widgets::visibleLabel(label);
    const float start = pad + (widgets::menuHasChecks() ? leadWidth() : 0.0f);
    const float natural = std::max(dp(160), start + draw::measure(TextStyle::BodyLarge, text).x + pad + line + trigger);
    const float w = layout::claimWidth(natural);
    const float mainW = w - trigger - line;
    const ImVec2 p = ImGui::GetCursorScreenPos();
    ImDrawList* dl = ImGui::GetWindowDrawList();

    ImGui::PushStyleColor(ImGuiCol_Header, s.secondaryContainer.vec4());
    ImGui::PushStyleColor(ImGuiCol_HeaderHovered, s.onSurface.withAlpha(look().hoverOpacity).vec4());
    ImGui::PushStyleColor(ImGuiCol_HeaderActive, s.onSurface.withAlpha(look().pressedOpacity).vec4());
    ImGui::PushStyleColor(ImGuiCol_NavCursor, ImVec4{0, 0, 0, 0});
    const bool clicked = widgets::splitLabel(label, {mainW, h});
    ImGui::PopStyleColor(4);
    const bool dis = widgets::itemDisabled();
    const bool mainFocused = widgets::focusVisible();
    const bool open = submenuPart(label, p, mainW + line, w, h, pad, dis);

    const float cy = p.y + h * 0.5f;
    draw::drawTextV(dl, TextStyle::BodyLarge, p.x + start, cy, dis ? md::disabledContent() : s.onSurface, text);
    draw::vLine(dl, p.x + mainW, cy - dp(12), cy + dp(12), dis ? md::disabledContent() : s.outlineVariant, line);
    const float in = focusRingOffset() + focusRingWidth();
    if (mainFocused) focusRing(dl, {p.x + in, p.y + in}, {p.x + mainW - in, p.y + h - in}, 0.0f);

    if (open) beginMenuContent(minWidth);
    return {open, clicked};
}

void menuDivider() {
    const Scheme& s = widgets::scheme();
    ImVec2 p = ImGui::GetCursorScreenPos();
    const float w = layout::availableWidth();
    ImGui::Dummy({w, dp(17)});
    draw::hLine(ImGui::GetWindowDrawList(), p.x, p.x + w, p.y + dp(8), s.outlineVariant, dp(1));
}

bool beginMenu(const char* label, float minWidth) {
    if (ImGui::GetCurrentContext()->CurrentWindow->DC.MenuBarAppending) {
        pushMenuStyle();
        ImGui::PopStyleVar(); // keep the menubar's own item spacing
        // ImGui draws the title: the text verbatim, a "##" in it too.
        const bool open = widgets::beginBarMenu(label);
        if (open) windows::note(); // the menu's window, the element's
        ImGui::PopStyleVar(3);
        ImGui::PopStyleColor(2);
        if (open) {
            menuShadow();
            beginMenuContent(minWidth);
        }
        return open;
    }

    // A submenu's row: a menuItem() row that opens the submenu, with an arrow at its end.
    const float h = controlHeight(8), pad = controlPadding(12);
    const std::string_view text = widgets::visibleLabel(label);
    const float start = pad + (widgets::menuHasChecks() ? leadWidth() : 0.0f);
    const float natural = std::max(dp(160), start + draw::measure(TextStyle::BodyLarge, text).x + pad + dp(24) + pad);
    const float w = layout::claimWidth(natural);
    const ImVec2 p = ImGui::GetCursorScreenPos();
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const bool dis = (ImGui::GetCurrentContext()->CurrentItemFlags & ImGuiItemFlags_Disabled) != 0;
    const bool open = submenuPart(label, p, 0.0f, w, h, pad, dis);
    draw::drawTextV(dl, TextStyle::BodyLarge, p.x + start, p.y + h * 0.5f,
                    dis ? md::disabledContent() : widgets::scheme().onSurface, text);
    if (open) beginMenuContent(minWidth);
    return open;
}

void endMenu() {
    widgets::popMenuBox();
    ImGui::PopStyleVar();
    ImGui::EndMenu();
}

bool beginAnchoredMenu(const char* popupId, ImVec2 a, ImVec2 b, float minWidth) {
    const widgets::AnchoredPopup popup = widgets::placeAnchoredPopup(popupId, a, b, minWidth, dp(2));
    ImGui::SetNextWindowSizeConstraints({minWidth, 0}, {draw::hugeExtent, controlHeight(8) * 8 + dp(16)}); // 8 rows
    pushMenuStyle();
    bool open = ImGui::BeginPopup(popupId, ImGuiWindowFlags_NoMove);
    if (open) windows::note(); // the menu's window, the element's
    popMenuStyle();
    widgets::trackAnchoredPopup(popup, open);
    if (open) beginMenuContent(minWidth);
    return open;
}

void endAnchoredMenu() {
    widgets::popMenuBox();
    ImGui::PopStyleVar();
    ImGui::EndPopup();
}

} // namespace imlui::md
