// The keyboard focus a script asks for (`element:focus()`): one element at a time, the last one asked for. It takes the
// focus when it renders, through ImGui::SetKeyboardFocusHere(), so for the first control it draws: its own, or one of an
// element inside it. The Renderer runs it (begin(), inner(), end() around an element's render); a control that does
// more than ImGui would (a text field being edited, imlui.widgets.text_field) takes it itself with take().
// Main thread only.
export module imlui.runtime.focus_request;

import std;

import imgui;
import imlui.runtime.context_key;
import imlui.runtime.frame_request;

export namespace imlui::focus {

/// Element `id` (ScriptObject::objectId()) takes the focus once it renders, instead of one asked for before.
void request(std::uint64_t id);
/// Element `id` is gone.
void forget(std::uint64_t id);

/// The element that takes the focus, 0 for none.
inline std::uint64_t pending = 0;

/// The element `pending` names is about to render its controls, inside its disabled scope: aims the focus at the next
/// control. False when it doesn't: it is disabled (the request is dropped), not shown yet, or behind a modal dialog
/// (it takes the focus once that is closed). end() follows when true.
[[nodiscard]] bool begin();
/// An element renders between begin() and end(): one in a window of its own (a Card's child) is aimed at there.
void inner();
/// The element rendered: without a control in it, the focus stays where it was.
void end();
/// Whether an element between begin() and end() is being rendered.
inline bool aiming = false;

/// For a control about to submit its item: whether the focus goes to it. It then takes it on its own.
[[nodiscard]] bool take();

/// Whether elements out of view must render (imlui.ui.culling): the one asked for may be among them. For a few frames
/// only, as it may not be in the tree at all.
[[nodiscard]] bool searching();

} // namespace imlui::focus

module :private;

namespace imlui::focus {

namespace {

/// The frame of the request (it may come after the element's turn) and the next; after the focus was given, the one it
/// lands on, and the one its item is known to be focused on (what keeps it from being culled).
constexpr int searchFrames = 2;

std::uint64_t searchContext = 0; ///< the contextKey() `searchUntil` counts frames of
int searchUntil = -1;
ImGuiWindow* before = nullptr; ///< the focused window at begin()
ImGuiWindow* aimed = nullptr;  ///< the window the next control is looked for in

void search() {
    if (!ImGui::GetCurrentContext()) return;
    searchContext = contextKey();
    searchUntil = ImGui::GetFrameCount() + searchFrames;
}

void aim() {
    ImGuiContext& g = *ImGui::GetCurrentContext();
    aimed = g.CurrentWindow;
    ImGui::SetKeyboardFocusHere();
    // A focus without its ring would be one Space and Enter don't work on. (A text field hides it again.)
    g.NavMoveFlags &= ~ImGuiNavMoveFlags_NoSetNavCursorVisible;
}

/// No control took the focus yet.
bool open() { return aiming && ImGui::GetCurrentContext()->NavMoveScoringItems; }

} // namespace

void request(std::uint64_t id) {
    pending = id;
    search();
    requestFrame();
}

void forget(std::uint64_t id) {
    if (pending == id) pending = 0;
}

bool begin() {
    const ImGuiContext& g = *ImGui::GetCurrentContext();
    ImGuiWindow* window = g.CurrentWindow;
    if (aiming || window->SkipItems) return false;
    if (ImGuiWindow* modal = ImGui::GetTopMostPopupModal(); modal && !ImGui::IsWindowWithinBeginStackOf(window, modal))
        return false;
    pending = 0;
    if ((g.CurrentItemFlags & ImGuiItemFlags_Disabled) != 0) return false;
    before = g.NavWindow;
    aiming = true;
    aim();
    return true;
}

void inner() {
    if (open() && ImGui::GetCurrentContext()->CurrentWindow != aimed) aim();
}

void end() {
    if (open())
        ImGui::SetNavWindow(before); // drops the request
    else
        search();
    aiming = false;
    before = aimed = nullptr;
    requestFrame(); // where it lands
}

bool take() {
    if (!open()) return false;
    ImGui::SetNavWindow(ImGui::GetCurrentContext()->CurrentWindow);
    return true;
}

bool searching() {
    return searchUntil >= 0 && ImGui::GetFrameCount() <= searchUntil && searchContext == contextKey();
}

} // namespace imlui::focus
