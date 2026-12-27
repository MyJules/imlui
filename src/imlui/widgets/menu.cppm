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
/// The pointer crosses the gap freely: ImGui closes a submenu only while the pointer is over its menu and not on the
/// way to it, and in the gap it is over neither.
///
/// Under BeginDisabled() it stays closed, as beginBarMenu()'s.
bool beginSubmenu(const char* label, float right, float gap);
/// The same for a row the skin draws itself: BeginMenu's item is invisible and covers [a, b] (screen pixels), the
/// submenu's top edge is at the screen y `top` (ImGui's own is the window padding above the item's text). The style
/// of the submenu's window is the caller's to push, its padding included. Leaves the menu's cursor below the row, and
/// the menu no wider than it.
bool beginSubmenuOver(const char* label, ImVec2 a, ImVec2 b, float top, float gap);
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

/// ImGui::BeginMenu(`label`), closed while the item is disabled: ImGui opens one on hover under BeginDisabled() alone,
/// and with an arrow key even when BeginMenu itself is told it is disabled (it had the focus as that changed).
bool beginEnabledMenu(const char* label) {
    ImGuiContext& g = *ImGui::GetCurrentContext();
    if ((g.CurrentItemFlags & ImGuiItemFlags_Disabled) == 0) return ImGui::BeginMenu(imguiLabel(label).c_str());
    const ImGuiDir move = std::exchange(g.NavMoveDir, ImGuiDir_None);
    const bool open = ImGui::BeginMenu(imguiLabel(label).c_str(), false);
    g.NavMoveDir = move;
    return open;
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
    ImGui::PushStyleVar(ImGuiStyleVar_ItemInnerSpacing, {-gap, ImGui::GetStyle().ItemInnerSpacing.y});
    const bool open = beginEnabledMenu(label);
    ImGui::PopStyleVar();
    parent->ScrollbarSizes.x = scrollbar;
    parent->WorkRect.Max.x = workRight;
    return open;
}

bool beginSubmenuOver(const char* label, ImVec2 a, ImVec2 b, float top, float gap) {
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
    const bool open = beginSubmenu(label, b.x, gap);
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

float submenuRowWidth(const char* label) {
    // As ImGui's BeginMenu declares its columns; declaring them twice changes nothing.
    const float text = ImGui::CalcTextSize(imguiLabel(label).c_str(), nullptr, true).x;
    const float mark = std::trunc(ImGui::GetFontSize() * 1.2f);
    return ImGui::GetCurrentWindow()->DC.MenuColumns.DeclColumns(0.0f, text, 0.0f, mark);
}

} // namespace imlui::widgets
