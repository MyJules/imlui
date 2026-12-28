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

export namespace imlui::widgets {

/// Whether the current menu (its menu box) keeps a checkmark column: one of its rows was checkable on the last frame.
/// False outside a menu box.
[[nodiscard]] bool menuHasChecks();
/// Tells the current menu that a row of it is checkable (menuHasChecks() from the next frame on). A checkable row's
/// menuItem() calls it; nothing outside a menu box.
void noteMenuCheck();

/// Pushes the layout box of a menu's content, right after its popup began (endAnchoredMenu() pops it; a
/// BeginMenu() caller calls popMenuBox()): the menu takes its content's width, at least `minWidth`, and a fill (a
/// row, a divider) is the widest row, never the menu's current width.
void pushMenuBox(float minWidth);
void popMenuBox();

/// ImGui::BeginMenu(`label`) for a menu bar's title, closed under BeginDisabled(): ImGui's own opens on hover while
/// another menu of the bar is open, and with the arrow keys when it has the focus.
bool beginBarMenu(const char* label);
/// ImGui::BeginMenu(`label`) for a submenu's row (not a menu bar's title), its item ending at the screen x `right`, the
/// row's end. ImGui's own ends at the menu window's current edge, and an element's group is as wide as its last item:
/// the row would hold the menu at any width it once had (at a larger zoom, or another menu's: ImGui reuses the windows
/// by depth), its submenu opening at that far edge.
///
/// The submenu lies beside the menu, `gap` whole pixels from its edge (a skin's `submenuGap` token; 0: edge to edge),
/// at its left when the right has no room: ImGui's own covers the menu's last ItemInnerSpacing.x, and its scrollbar.
/// The submenu of a submenu goes on to the side that one opened at while it has room there: ImGui's own always tries
/// the right first, over the menu before when that one had to open at the left.
/// The pointer crosses the gap freely: ImGui closes a submenu only while the pointer is over its menu and not on the
/// way to it, and in the gap it is over neither.
///
/// Under BeginDisabled() it stays closed, as beginBarMenu()'s.
bool beginSubmenu(const char* label, float right, float gap);
/// The same for a row the skin draws itself: BeginMenu's item is invisible and covers [a, b] (screen pixels), the
/// submenu's top edge is at the screen y `top` (ImGui's own is the window padding above the item's text). The style
/// of the submenu's window is the caller's to push, its padding included. Leaves the menu's cursor below the row, and
/// the menu no wider than it.
///
/// `split`: it is the arrow part of a split row, right after the row's splitLabel() of the same `label`.
bool beginSubmenuOver(const char* label, ImVec2 a, ImVec2 b, float top, float gap, bool split = false);
/// The label part of a split row, `size` pixels: an ImGui::Selectable that closes the menu; true when chosen. Its
/// colors are the caller's to push.
///
/// The arrow keys go through a split row as in Fluent UI React v9's MenuSplitGroup, whose parts are two items of the
/// menu, one after the other: down from the row above to the label, then to the arrow, then to the row below, up the
/// other way round; right and left go from one part to the other (and right on the arrow opens the submenu). ImGui
/// alone goes to the nearest item, which was the arrow from either side: BeginMenu's item is higher than its row
/// (beginSubmenuOver()).
bool splitLabel(const char* label, ImVec2 size);
/// The width ImGui gives a submenu's row of `label` (its label and mark columns), for a skin that lets ImGui draw it.
[[nodiscard]] float submenuRowWidth(const char* label);

} // namespace imlui::widgets

module :private;

namespace imlui::widgets {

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

/// ImGui::BeginMenu(`label`) with the border the menu's style has (PopupBorderSize) at every level: ImGui makes a
/// submenu of a menu it began with BeginMenu a child window, with a child's border.
bool beginMenuWindow(const char* label, bool enabled = true) {
    ImGui::PushStyleVar(ImGuiStyleVar_ChildBorderSize, ImGui::GetStyle().PopupBorderSize);
    const bool open = ImGui::BeginMenu(imguiLabel(label).c_str(), enabled);
    ImGui::PopStyleVar();
    return open;
}

/// beginMenuWindow(`label`), closed while the item is disabled: ImGui opens one on hover under BeginDisabled() alone,
/// and with an arrow key even when BeginMenu itself is told it is disabled (it had the focus as that changed).
bool beginEnabledMenu(const char* label) {
    ImGuiContext& g = *ImGui::GetCurrentContext();
    if ((g.CurrentItemFlags & ImGuiItemFlags_Disabled) == 0) return beginMenuWindow(label);
    const ImGuiDir move = std::exchange(g.NavMoveDir, ImGuiDir_None);
    const bool open = beginMenuWindow(label, false);
    g.NavMoveDir = move;
    return open;
}

/// The open submenu of `label` in the submenu `parent` tries the side `parent` opened at first. ImGui tries the side a
/// menu's window had on the last frame before the others, and has no public way to say which (BeginMenu sets the
/// window's position itself).
void preferParentsSide(const ImGuiWindow* parent, ImGuiID popup) {
    const ImGuiContext& g = *ImGui::GetCurrentContext();
    const ImGuiDir side = parent->AutoPosLastDirection; // a menu bar's menu: down
    if ((parent->Flags & ImGuiWindowFlags_ChildMenu) == 0 || (side != ImGuiDir_Left && side != ImGuiDir_Right)) return;
    if (g.OpenPopupStack.Size <= g.BeginPopupStack.Size) return;
    const ImGuiPopupData& open = g.OpenPopupStack[g.BeginPopupStack.Size];
    if (open.PopupId == popup && open.Window) open.Window->AutoPosLastDirection = side;
}

/// What the arrow key pressed this frame does with a part of the split row of `label`.
struct PartMove {
    bool skip = false; ///< passes it by
    bool land = false; ///< goes to it
};
enum class SplitPart { Label, Arrow };

/// Asked before the part's item is submitted, in the menu's window.
PartMove partMove(const char* label, SplitPart part) {
    const ImGuiContext& g = *ImGui::GetCurrentContext();
    ImGuiWindow* menu = g.CurrentWindow;
    if (!g.NavMoveScoringItems || g.NavWindow != menu || (g.CurrentItemFlags & ImGuiItemFlags_Disabled) != 0) return {};
    // Home, End, the page keys and going round from the menu's other end start elsewhere than at the focused item.
    const bool fromItem = (g.NavMoveFlags & (ImGuiNavMoveFlags_AllowCurrentNavId | ImGuiNavMoveFlags_Forwarded)) == 0;
    const bool fromLabel = fromItem && g.NavId == ImHashStr("##main", 0, menu->GetID(label));
    const bool fromArrow = fromItem && g.NavId == menu->GetID(imguiLabel(label).c_str());
    const bool ofLabel = part == SplitPart::Label;
    switch (g.NavMoveDir) {
    case ImGuiDir_Down: return ofLabel ? PartMove{.skip = fromArrow} : PartMove{.skip = !fromArrow, .land = fromLabel};
    case ImGuiDir_Up: // without a focused item ImGui goes to the menu's first
        return ofLabel ? PartMove{.skip = g.NavId != 0 && !fromLabel, .land = fromArrow} : PartMove{.skip = fromLabel};
    case ImGuiDir_Right: return {.land = !ofLabel && fromLabel};
    case ImGuiDir_Left: return {.land = ofLabel && fromArrow};
    default: return {};
    }
}

/// The next item isn't one the arrow keys go to.
void skipNextItem() { ImGui::GetCurrentContext()->NextItemData.ItemFlagsSet |= ImGuiItemFlags_NoNav; }

/// The arrow key goes to the last item, one of `menu`'s (BeginMenu leaves an open submenu's window current).
void landOnLastItem(ImGuiWindow* menu) {
    ImGuiContext& g = *ImGui::GetCurrentContext();
    ImGuiWindow* current = std::exchange(g.CurrentWindow, menu);
    ImGui::NavMoveRequestResolveWithLastItem(&g.NavMoveResultLocal);
    g.CurrentWindow = current;
}

} // namespace

bool menuHasChecks() { return !menuChecks.empty() && menuChecks.back().kept; }

void noteMenuCheck() {
    if (!menuChecks.empty()) menuChecks.back().seen = true;
}

void pushMenuBox(float minWidth) {
    // The menu style has no horizontal window padding: the content is the menu's width.
    layout::pushBox(layout::shrinkToFitBox(minWidth, draw::hugeExtent));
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

bool beginBarMenu(const char* label) { return beginEnabledMenu(label); }

bool beginSubmenu(const char* label, float right, float gap) {
    ImGuiWindow* parent = ImGui::GetCurrentWindow();
    const float workRight = parent->WorkRect.Max.x, scrollbar = parent->ScrollbarSizes.x;
    parent->WorkRect.Max.x = std::min(workRight, right);
    // ImGui places the submenu beside the menu's rect less the scrollbar, and less ItemInnerSpacing.x at each side: a
    // negative one is a gap. Only the placement reads it here (a menu's window has no title bar).
    parent->ScrollbarSizes.x = 0.0f;
    preferParentsSide(parent, parent->GetID(imguiLabel(label).c_str()));
    ImGui::PushStyleVar(ImGuiStyleVar_ItemInnerSpacing, {-gap, ImGui::GetStyle().ItemInnerSpacing.y});
    const bool open = beginEnabledMenu(label);
    ImGui::PopStyleVar();
    parent->ScrollbarSizes.x = scrollbar;
    parent->WorkRect.Max.x = workRight;
    return open;
}

bool beginSubmenuOver(const char* label, ImVec2 a, ImVec2 b, float top, float gap, bool split) {
    ImGuiWindow* parent = ImGui::GetCurrentWindow();
    const ImVec2 max = parent->DC.CursorMaxPos;
    const ImRect clip = parent->ClipRect;
    // BeginMenu's item is a line of text high, and the item spacing grows it by half of it above and below: enough of
    // it to reach both ends of the row from where the text has to be for `top`, and the row's rect cuts the rest off.
    const float text = top + ImGui::GetStyle().WindowPadding.y;
    const float reach = std::ceil(std::max({0.0f, text - a.y, b.y - text - ImGui::GetFontSize()}));
    ImGui::SetCursorScreenPos({a.x, text});
    ImGui::PushClipRect(a, b, true);
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, {0.0f, 2.0f * reach});
    constexpr std::array hidden{ImGuiCol_Text, ImGuiCol_Header, ImGuiCol_HeaderHovered, ImGuiCol_HeaderActive,
                                ImGuiCol_NavCursor};
    for (const ImGuiCol color : hidden)
        ImGui::PushStyleColor(color, ImVec4{0, 0, 0, 0});
    const PartMove move = split ? partMove(label, SplitPart::Arrow) : PartMove{};
    if (move.skip) skipNextItem();
    const bool open = beginSubmenu(label, b.x, gap);
    if (move.land) landOnLastItem(parent);
    ImGui::PopStyleColor(static_cast<int>(hidden.size()));
    ImGui::PopStyleVar();
    // ImGui::PopClipRect() would pop the submenu's, the current window now.
    parent->DrawList->PopClipRect();
    parent->ClipRect = clip;
    // The spacing put the cursor further, and ImGui's menu columns (the hidden label's width) the menu's content.
    parent->DC.CursorPos.y = b.y;
    parent->DC.CursorMaxPos = {std::max(max.x, b.x), std::max(max.y, b.y)};
    return open;
}

bool splitLabel(const char* label, ImVec2 size) {
    const PartMove move = partMove(label, SplitPart::Label);
    // The label's ID is in the row's scope: the arrow is BeginMenu's item of the title, so the submenu keeps a plain
    // one's ID (and its popup ID stack: BeginMenu leaves the submenu's window current).
    ImGui::PushID(label);
    if (move.skip) skipNextItem();
    const bool clicked = ImGui::Selectable("##main", false, ImGuiSelectableFlags_None, size);
    if (move.land) landOnLastItem(ImGui::GetCurrentWindow());
    ImGui::PopID();
    return clicked;
}

float submenuRowWidth(const char* label) {
    // As ImGui's BeginMenu declares its columns; declaring them twice changes nothing.
    const float text = ImGui::CalcTextSize(imguiLabel(label).c_str(), nullptr, true).x;
    const float mark = std::trunc(ImGui::GetFontSize() * 1.2f);
    return ImGui::GetCurrentWindow()->DC.MenuColumns.DeclColumns(0.0f, text, 0.0f, mark);
}

} // namespace imlui::widgets
