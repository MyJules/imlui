// The layers keys go to, for the Shortcut elements (imlui.ui.shortcuts). The content of each OS window (an ImGui
// viewport: the app window, a Window dragged out of it) is a layer. Over it, each open modal surface is a layer of its
// own: a Dialog (an ImGui modal popup), a BottomSheet and a ModalNavigationDrawer (top-level windows over the app,
// which say so with noteModal(): ImGui doesn't know them as modal), imlui's own dialogs (the file picker is a Dialog).
// An open menu, a ComboBox's list or a flyout (a non-modal popup) is a layer on top too, so the keys of what is under
// it are quiet while it is open. A layer is named by an ImGuiID: the popup's or the surface's window, or the viewport.
//
// What renders belongs to the layer of the window it renders in: its root window (a child window's, a Card's, is the
// window around it) is a popup, a noted modal surface, or else part of its viewport's content. Main thread only.
export module imlui.runtime.key_layers;

import std;

import imgui;
import imlui.diag.cache_registry;
import imlui.runtime.context_key;

export namespace imlui::key_layers {

/// A layer: the ID of the popup's or the modal surface's window, or of the viewport for an OS window's content.
using Layer = ImGuiID;

/// The current window, just begun, is an open modal surface on this frame (a BottomSheet's, a ModalNavigationDrawer's
/// window): a layer of its own over its OS window's content. Not while it slides out, closed.
void noteModal();
/// The layer of what renders now, in the current window.
[[nodiscard]] Layer current();
/// The layer on top now, for the OS window with the keyboard focus (the viewport of ImGui's focused window, else the
/// app window): the top-most popup begun on this frame, else the front-most modal surface noted on it in that OS
/// window, else that OS window's content. Call it after the tree and the overlays rendered.
[[nodiscard]] Layer top();

} // namespace imlui::key_layers

module :private;

namespace imlui::key_layers {

namespace {

/// The modal surfaces noted on a frame (noteModal()), of one ImGui context: a few windows, emptied every frame.
struct ModalSurfaces {
    std::uint64_t context = 0;
    int frame = -1;
    std::vector<ImGuiWindow*> windows;
};
ModalSurfaces keyLayerModals;

const bool keyLayersRegistered =
    diag::registerCache("keyLayers.modals", diag::Bound::drained(),
                        [](const auto&) { return diag::CacheSize{.entries = keyLayerModals.windows.size()}; });

/// This frame's modal surfaces: a list from another frame or context is emptied first.
std::vector<ImGuiWindow*>& modalsNow() {
    ModalSurfaces& m = keyLayerModals;
    const int frame = ImGui::GetFrameCount();
    if (m.context != contextKey() || m.frame != frame) {
        m.context = contextKey();
        m.frame = frame;
        m.windows.clear();
    }
    return m.windows;
}

ImGuiID viewportOf(const ImGuiWindow* window) {
    if (window != nullptr && window->Viewport != nullptr) return window->Viewport->ID;
    return ImGui::GetMainViewport()->ID;
}

} // namespace

void noteModal() {
    ImGuiWindow* window = ImGui::GetCurrentContext()->CurrentWindow;
    if (window == nullptr) return;
    std::vector<ImGuiWindow*>& modals = modalsNow();
    if (std::ranges::find(modals, window->RootWindow) == modals.end()) modals.push_back(window->RootWindow);
}

Layer current() {
    const ImGuiWindow* window = ImGui::GetCurrentContext()->CurrentWindow;
    if (window == nullptr) return ImGui::GetMainViewport()->ID;
    const ImGuiWindow* root = window->RootWindow;
    if ((root->Flags & ImGuiWindowFlags_Popup) != 0) return root->ID;
    const std::vector<ImGuiWindow*>& modals = modalsNow();
    if (std::ranges::find(modals, root) != modals.end()) return root->ID;
    return viewportOf(root);
}

Layer top() {
    const ImGuiContext& g = *ImGui::GetCurrentContext();
    // A popup open but not begun on this frame (its owner didn't render) shows nothing: the one under it is on top.
    for (int i = g.OpenPopupStack.Size - 1; i >= 0; --i)
        if (const ImGuiWindow* w = g.OpenPopupStack[i].Window; w != nullptr && w->Active) return w->ID;
    const ImGuiID focused = viewportOf(g.NavWindow != nullptr ? g.NavWindow->RootWindow : nullptr);
    const ImGuiWindow* front = nullptr;
    int frontIndex = -1;
    for (ImGuiWindow* w : modalsNow()) {
        if (viewportOf(w) != focused) continue;
        const int index = ImGui::FindWindowDisplayIndex(w);
        if (index > frontIndex) {
            front = w;
            frontIndex = index;
        }
    }
    return front != nullptr ? front->ID : focused;
}

} // namespace imlui::key_layers
