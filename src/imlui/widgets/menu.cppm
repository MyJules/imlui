// Material menus: popup styling, menu rows, dividers and anchored (dropdown-style) menus.
//
// A menu keeps a checkmark column while any of its rows is checkable (Fluent's MenuList hasCheckmarks): the rows tell
// the menu box they're checkable (noteMenuCheck()) as they draw, and the box remembers it for the next frame in its
// window's state storage (the window's, noted as the element's), so every row of the menu, the ones above the first
// checkable one too, leaves the room and the labels line up. When that changes it asks for a frame. A menu opens
// hidden for a frame (ImGui sizes an auto-sized popup first), so the first frame shown has the column right.
export module imlui.widgets.menu;

import std;

import imgui;
import imlui.controls;
import imlui.runtime.frame_request;
import imlui.runtime.owned_windows;
import imlui.color;
import imlui.theme.dpi;
import imlui.theme.scheme;
import imlui.theme.typography;
import imlui.theme.icons;
import imlui.widgets.common;
import imlui.widgets.anchored_popup;
import imlui.runtime.layout_box;

export namespace imlui::md {

/// Push before BeginPopup/BeginMenu so the popup gets Material menu styling.
void pushMenuStyle();
void popMenuStyle();

/// One menu row (controlHeight + 8dp, 48dp; 64dp with a `subText` line). Must be inside a popup/menu. Returns true
/// when chosen. Every row is as wide as the widest (layout::claimWidth in the menu's shrink-to-fit box), so the menu
/// shrinks back when its rows get shorter. Material has no checkmark column of its own: a checkable row shows its
/// check in the leading icon slot (instead of the icon while checked), and while the menu has a checkable row every
/// row keeps that slot.
bool menuItem(const char* id, const MenuItemOptions& o);
/// The same with the options spelled out.
bool menuItem(const char* id, std::string_view label, std::string_view leadingIcon = {}, std::string_view trailing = {},
              bool selected = false, bool closeOnClick = true, bool reserveIcon = false);
/// A submenu's row split in two (Fluent's MenuSplitGroup): the label part is a row that is chosen like a menuItem
/// (the menu closes; `triggered`), then a divider and a chevron part that opens the submenu (`open`: endMenu() after
/// it). In a menu bar it is beginMenu() (never `triggered`).
SplitMenuResult beginSplitMenu(const char* label, float minWidth);

/// Whether the current menu (its menu box) keeps a checkmark column: one of its rows was checkable on the last frame.
/// False outside a menu box.
[[nodiscard]] bool menuHasChecks();
/// Tells the current menu that a row of it is checkable (menuHasChecks() from the next frame on). A checkable row's
/// menuItem() calls it; nothing outside a menu box.
void noteMenuCheck();

/// Full-width divider between menu rows.
void menuDivider();
/// Begins a menu-bar menu (`label` is its title) or, inside a menu, a submenu, with the menu styling; its content is
/// in a menu box at least `minWidth` wide. The menu bar keeps its own item spacing. Returns true while open; then call
/// endMenu().
bool beginMenu(const char* label, float minWidth);
void endMenu();

/// Begins a dropdown-style popup anchored to [a, b] (below it, kept inside the main viewport), at least `minWidth`
/// wide. Returns true while open; then call endAnchoredMenu(). Its content is in a shrink-to-fit layout box
/// (pushMenuBox()).
bool beginAnchoredMenu(const char* popupId, ImVec2 a, ImVec2 b, float minWidth);
void endAnchoredMenu();

/// Pushes the layout box of a menu's content, right after its popup began (endAnchoredMenu() pops it; a
/// BeginMenu() caller calls popMenuBox()): the menu takes its content's width, at least `minWidth`, and a fill (a
/// row, a divider) is the widest row, never the menu's current width.
void pushMenuBox(float minWidth);
void popMenuBox();

} // namespace imlui::md

module :private;

namespace imlui::md {

void pushMenuStyle() {
    const Scheme& s = scheme();
    ImGui::PushStyleColor(ImGuiCol_PopupBg, s.surfaceContainer.vec4());
    ImGui::PushStyleColor(ImGuiCol_Border, s.outlineVariant.withAlpha(0.5f).vec4());
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, {0, dp(8)});
    ImGui::PushStyleVar(ImGuiStyleVar_PopupRounding, dp(shape().extraSmall));
    ImGui::PushStyleVar(ImGuiStyleVar_PopupBorderSize, 0.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, {0, 0});
}

void popMenuStyle() {
    ImGui::PopStyleVar(4);
    ImGui::PopStyleColor(2);
}

namespace {

/// A menu box's checkmark column: whether it is kept (the last frame's rows) and whether a row asked for it this frame.
struct MenuChecks {
    ImGuiID key = 0; ///< in the menu window's state storage
    bool kept = false;
    bool seen = false;
    int frame = 0; ///< the ImGui frame it was pushed in
};
/// One per open menu box, innermost last: as deep as the menus are nested.
std::vector<MenuChecks> menuChecks;

/// A submenu row's ImGui BeginMenu (`label`), as an invisible item over [p.x + x0, p.x + w] x [p.y, p.y + h]: the menu
/// styling, ImGui's own drawing hidden. Leaves the parent's cursor at the next row.
bool beginMenuItemOver(const char* label, ImVec2 p, float x0, float w, float h) {
    ImGuiWindow* parent = ImGui::GetCurrentContext()->CurrentWindow;
    // ImGui's BeginMenu item is a selectable a line of text high, spanning to the menu's right edge; the item spacing,
    // pushed for it, grows its rect by half of it above and below, so with the cursor half of it lower the item covers
    // the row.
    const float extra = std::max(0.0f, h - ImGui::GetFontSize());
    const float maxX = parent->DC.CursorMaxPos.x, maxY = parent->DC.CursorMaxPos.y;
    ImGui::SetCursorScreenPos({p.x + x0, p.y + std::trunc(extra * 0.5f)});
    pushMenuStyle();
    ImGui::PopStyleVar();
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, {0, extra});
    constexpr ImVec4 none{0, 0, 0, 0};
    for (const ImGuiCol hidden :
         {ImGuiCol_Text, ImGuiCol_Header, ImGuiCol_HeaderHovered, ImGuiCol_HeaderActive, ImGuiCol_NavCursor})
        ImGui::PushStyleColor(hidden, none);
    const bool open = ImGui::BeginMenu(label);
    if (open) windows::note(); // the submenu's window, the element's
    ImGui::PopStyleColor(5);
    ImGui::PopStyleVar(4);
    ImGui::PopStyleColor(2);
    // The row ends where the next one starts (the item spacing put the cursor half of it further), and ImGui's menu
    // columns (the hidden label's width) don't widen the menu past the row.
    parent->DC.CursorPos.y = p.y + h;
    parent->DC.CursorMaxPos.x = std::max(maxX, p.x + w);
    parent->DC.CursorMaxPos.y = std::max(maxY, p.y + h);
    return open;
}

} // namespace

bool menuHasChecks() { return !menuChecks.empty() && menuChecks.back().kept; }

void noteMenuCheck() {
    if (!menuChecks.empty()) menuChecks.back().seen = true;
}

bool menuItem(const char* id, std::string_view label, std::string_view leadingIcon, std::string_view trailing,
              bool selected, bool closeOnClick, bool reserveIcon) {
    MenuItemOptions o;
    o.label = label;
    o.icon = leadingIcon;
    o.shortcut = trailing;
    o.reserveIcon = reserveIcon;
    o.selected = selected;
    o.closeOnClick = closeOnClick;
    return menuItem(id, o);
}

bool menuItem(const char* id, const MenuItemOptions& o) {
    const Scheme& s = scheme();
    if (o.checkable) noteMenuCheck();
    const bool two = !o.subText.empty();
    const float h = controlHeight(two ? 24 : 8), pad = controlPadding(12);
    const bool lead = showsIcon(o.icon) || o.reserveIcon || o.checkable || menuHasChecks();
    const std::string_view icon = o.checkable && o.checked ? std::string_view{"check"} : o.icon;
    const float textW =
        std::max(measure(TextStyle::BodyLarge, o.label).x, two ? measure(TextStyle::BodyMedium, o.subText).x : 0.0f);
    float natural = pad + (lead ? dp(24) + dp(12) : 0.0f) + textW + pad;
    if (!o.shortcut.empty()) natural += dp(32) + measure(TextStyle::LabelLarge, o.shortcut).x;
    natural = std::max(natural, dp(160));
    const float w = layout::claimWidth(natural);
    ImVec2 p = ImGui::GetCursorScreenPos();
    ImGui::PushStyleColor(ImGuiCol_Header, s.secondaryContainer.vec4());
    ImGui::PushStyleColor(ImGuiCol_HeaderHovered, s.onSurface.withAlpha(0.08f).vec4());
    ImGui::PushStyleColor(ImGuiCol_HeaderActive, s.onSurface.withAlpha(0.10f).vec4()); // Material 3: pressed 10%
    // The row draws its own focus ring (focusRing()), like every md control: ImGui's nav rectangle is hidden.
    ImGui::PushStyleColor(ImGuiCol_NavCursor, ImVec4{0, 0, 0, 0});
    bool clicked = ImGui::Selectable(
        id, o.selected, o.closeOnClick ? ImGuiSelectableFlags_None : ImGuiSelectableFlags_NoAutoClosePopups, {w, h});
    ImGui::PopStyleColor(4);
    const bool dis = itemDisabled();
    const bool focused = focusVisible();
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const float cy = p.y + h * 0.5f;
    float x = p.x + pad;
    Color fg = dis ? disabledContent() : (o.selected ? s.onSecondaryContainer : s.onSurface);
    const Color secondary = dis ? disabledContent() : s.onSurfaceVariant;
    if (lead) {
        drawIcon(dl, icon, {x + dp(12), cy}, 24.0f, dis ? disabledContent() : (o.selected ? fg : s.onSurfaceVariant));
        x += dp(24) + dp(12);
    }
    if (two) {
        // The label and its supporting text (bodyMedium, onSurfaceVariant) as one block, centered in the row.
        const float l1 = lineAdvance(TextStyle::BodyLarge), l2 = lineAdvance(TextStyle::BodyMedium);
        const float top = std::round(cy - (l1 + l2) * 0.5f);
        drawTextV(dl, TextStyle::BodyLarge, x, top + l1 * 0.5f, fg, o.label);
        drawTextV(dl, TextStyle::BodyMedium, x, top + l1 + l2 * 0.5f, secondary, o.subText);
    } else {
        drawTextV(dl, TextStyle::BodyLarge, x, cy, fg, o.label);
    }
    if (!o.shortcut.empty()) {
        float tw = measure(TextStyle::LabelLarge, o.shortcut).x;
        drawTextV(dl, TextStyle::LabelLarge, p.x + w - pad - tw, cy, secondary, o.shortcut);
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
    const Scheme& s = scheme();
    const float h = controlHeight(8), pad = controlPadding(12);
    // The chevron part: the 24dp chevron with the row's padding on each side, after a 1dp divider.
    const float trigger = dp(24) + 2.0f * pad, line = dp(1);
    const std::string_view text = visibleLabel(label);
    const bool lead = menuHasChecks();
    const float natural = std::max(
        dp(160), pad + (lead ? dp(24) + dp(12) : 0.0f) + measure(TextStyle::BodyLarge, text).x + pad + line + trigger);
    const float w = layout::claimWidth(natural);
    const float mainW = w - trigger - line;
    const ImVec2 p = ImGui::GetCursorScreenPos();
    ImDrawList* dl = ImGui::GetWindowDrawList();

    // The main part's ID in the row's scope; the chevron part is ImGui's BeginMenu item of the title, so the submenu
    // keeps a plain submenu's ID (and its popup ID stack: BeginMenu leaves the child menu's window current).
    ImGui::PushID(label);
    ImGui::PushStyleColor(ImGuiCol_Header, s.secondaryContainer.vec4());
    ImGui::PushStyleColor(ImGuiCol_HeaderHovered, s.onSurface.withAlpha(0.08f).vec4());
    ImGui::PushStyleColor(ImGuiCol_HeaderActive, s.onSurface.withAlpha(0.10f).vec4()); // Material 3: pressed 10%
    ImGui::PushStyleColor(ImGuiCol_NavCursor, ImVec4{0, 0, 0, 0});
    const bool triggered = ImGui::Selectable("##main", false, ImGuiSelectableFlags_None, {mainW, h});
    ImGui::PopStyleColor(4);
    const bool dis = itemDisabled();
    const bool mainFocused = focusVisible();
    ImGui::PopID();
    const bool open = beginMenuItemOver(label, p, mainW + line, w, h);
    // Open, the chevron part keeps its hover layer; the last item is then the child menu, not the part.
    const bool partHovered = open || ImGui::IsItemHovered();
    const bool partFocused = !open && focusVisible();

    const float cy = p.y + h * 0.5f;
    const ImVec2 t{p.x + mainW + line, p.y};
    if (partHovered && !dis) fillRoundRect(dl, t, {p.x + w, p.y + h}, 0.0f, s.onSurface.withAlpha(0.08f));
    const Color fg = dis ? disabledContent() : s.onSurface;
    const float x = p.x + pad + (lead ? dp(24) + dp(12) : 0.0f);
    drawTextV(dl, TextStyle::BodyLarge, x, cy, fg, text);
    vLine(dl, p.x + mainW, cy - dp(12), cy + dp(12), dis ? disabledContent() : s.outlineVariant, line);
    drawIcon(dl, "chevron_right", {t.x + trigger * 0.5f, cy}, 24.0f, dis ? disabledContent() : s.onSurfaceVariant);
    const float in = focusRingOffset() + focusRingWidth();
    if (mainFocused) focusRing(dl, {p.x + in, p.y + in}, {p.x + mainW - in, p.y + h - in}, 0.0f);
    if (partFocused) focusRing(dl, {t.x + in, p.y + in}, {p.x + w - in, p.y + h - in}, 0.0f);

    if (open) {
        ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, {0, 0});
        pushMenuBox(minWidth);
    }
    return {open, triggered};
}

void menuDivider() {
    const Scheme& s = scheme();
    ImVec2 p = ImGui::GetCursorScreenPos();
    const float w = layout::availableWidth();
    ImGui::Dummy({w, dp(17)});
    hLine(ImGui::GetWindowDrawList(), p.x, p.x + w, p.y + dp(8), s.outlineVariant, dp(1));
}

bool beginMenu(const char* label, float minWidth) {
    pushMenuStyle();
    ImGui::PopStyleVar(); // keep the menubar's own item spacing
    const bool open = ImGui::BeginMenu(label);
    if (open) windows::note(); // the submenu's window, the element's
    ImGui::PopStyleVar(3);
    ImGui::PopStyleColor(2);
    if (open) {
        ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, {0, 0});
        pushMenuBox(minWidth);
    }
    return open;
}

void endMenu() {
    popMenuBox();
    ImGui::PopStyleVar();
    ImGui::EndMenu();
}

bool beginAnchoredMenu(const char* popupId, ImVec2 a, ImVec2 b, float minWidth) {
    const AnchoredPopup popup = placeAnchoredPopup(popupId, a, b, minWidth, dp(2));
    ImGui::SetNextWindowSizeConstraints({minWidth, 0}, {hugeExtent, controlHeight(8) * 8 + dp(16)}); // 8 rows
    pushMenuStyle();
    bool open = ImGui::BeginPopup(popupId, ImGuiWindowFlags_NoMove);
    if (open) windows::note(); // the menu's window, the element's
    popMenuStyle();
    trackAnchoredPopup(popup, open);
    if (open) {
        ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, {0, 0});
        pushMenuBox(minWidth);
    }
    return open;
}

void endAnchoredMenu() {
    popMenuBox();
    ImGui::PopStyleVar();
    ImGui::EndPopup();
}

void pushMenuBox(float minWidth) {
    // The menu style has no horizontal window padding: the content is the menu's width.
    layout::pushBox(layout::shrinkToFitBox(minWidth, hugeExtent));
    // Every frame ends with no menu box open, unless a render pass threw past a popMenuBox(): drop what it left.
    const int frame = ImGui::GetFrameCount();
    if (!menuChecks.empty() && menuChecks.front().frame != frame) menuChecks.clear();
    const ImGuiID key = ImGui::GetID("##menuChecks");
    menuChecks.push_back({key, ImGui::GetStateStorage()->GetBool(key), false, frame});
}

void popMenuBox() {
    if (!menuChecks.empty()) {
        const MenuChecks c = menuChecks.back();
        menuChecks.pop_back();
        if (c.seen != c.kept) {
            ImGui::GetStateStorage()->SetBool(c.key, c.seen);
            windows::noteStorage(c.key); // the menu window's entry, the element's
            requestFrame();
        }
    }
    layout::popBox();
}

} // namespace imlui::md
