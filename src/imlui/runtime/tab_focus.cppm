// Tab always moves to a control. ImGui's goes on from the item with the focus, and nowhere when there is none (Escape
// dropped it) or it didn't come by (hidden, disabled, removed, built again by a hot reload), until an arrow key or the
// mouse gives the focus anew. The Renderer runs both functions, around the tree; without a Tab they do nothing.
export module imlui.runtime.tab_focus;

import imgui;

export namespace imlui::tab_focus {

/// Before the tree: a Tab without a focus goes on from the one the window had last, and one in a view with no control
/// left from that view, in the window around it.
void beginFrame();
/// After the tree: a Tab that didn't meet its starting point goes to the window's first control. (Shift+Tab goes to the
/// last one by itself.)
void finishFrame();

} // namespace imlui::tab_focus

module :private;

namespace imlui::tab_focus {

namespace {

/// Whether Tab was pressed for this frame. (A SetKeyboardFocusHere() moves the same way, but to its own item or none.)
bool pressed(const ImGuiContext& g) {
    return g.NavWindow && g.NavMoveSubmitted && (g.NavMoveFlags & ImGuiNavMoveFlags_IsTabbing) != 0 &&
           (g.NavMoveFlags & ImGuiNavMoveFlags_FocusApi) == 0;
}

} // namespace

void beginFrame() {
    ImGuiContext& g = *ImGui::GetCurrentContext();
    if (!pressed(g)) return;
    // The controls of the last frame: the window hasn't begun yet.
    while ((g.NavWindow->Flags & ImGuiWindowFlags_ChildWindow) != 0 &&
           (g.NavWindow->Flags & ImGuiWindowFlags_Popup) == 0 && g.NavWindow->DC.NavLayersActiveMaskNext == 0) {
        const ImGuiID view = g.NavWindow->ChildId;
        const ImGuiDir clip = g.NavMoveClipDir;
        const ImGuiNavMoveFlags move = g.NavMoveFlags;
        const ImGuiScrollFlags scroll = g.NavMoveScrollFlags;
        ImGui::FocusWindow(g.NavWindow->ParentWindow); // drops the move
        g.NavId = view;
        ImGui::NavMoveRequestSubmit(ImGuiDir_None, clip, move, scroll);
        g.NavTabbingCounter = -1; // as ImGui starts one
    }
    if (g.NavId == 0 && g.NavTabbingDir != 0) g.NavId = g.NavWindow->NavLastIds[g.NavLayer];
}

void finishFrame() {
    ImGuiContext& g = *ImGui::GetCurrentContext();
    if (pressed(g) && g.NavTabbingDir > 0 && g.NavMoveResultLocal.ID == 0)
        g.NavTabbingDir = 0; // as ImGui's first Tab: to NavTabbingResultFirst
}

} // namespace imlui::tab_focus
