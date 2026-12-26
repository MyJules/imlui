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

/// ImGui::BeginMenu(`label`) for a submenu's row (not a menu bar's title), its item ending at the screen x `right`, the
/// row's end. ImGui's own ends at the menu window's current edge, and an element's group is as wide as its last item:
/// the row would hold the menu at any width it once had (at a larger zoom, or another menu's: ImGui reuses the windows
/// by depth), its submenu opening at that far edge.
bool beginSubmenu(const char* label, float right);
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

bool beginSubmenu(const char* label, float right) {
    ImGuiWindow* parent = ImGui::GetCurrentWindow();
    const float workRight = parent->WorkRect.Max.x;
    parent->WorkRect.Max.x = std::min(workRight, right);
    const bool open = ImGui::BeginMenu(imguiLabel(label).c_str());
    parent->WorkRect.Max.x = workRight;
    return open;
}

float submenuRowWidth(const char* label) {
    // As ImGui's BeginMenu declares its columns; declaring them twice changes nothing.
    const float text = ImGui::CalcTextSize(imguiLabel(label).c_str(), nullptr, true).x;
    const float mark = std::trunc(ImGui::GetFontSize() * 1.2f);
    return ImGui::GetCurrentWindow()->DC.MenuColumns.DeclColumns(0.0f, text, 0.0f, mark);
}

} // namespace imlui::widgets
