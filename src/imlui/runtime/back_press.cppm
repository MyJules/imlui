// Back: Android's Back button or gesture (SDL delivers it as the key AC_BACK, ImGuiKey_AppBack), or a keyboard's
// Browser Back key on a desktop. One press does one thing, the first that applies, innermost first:
//
//   1. a shortcut("AppBack", fn) the app bound takes it before anything else (ui.shortcut, at the start of the frame),
//      and so does a Shortcut element on AppBack that would fire (imlui.ui.shortcuts): it matches the press after the
//      tree, so the frame before reserves it (reserveNext()) and the surfaces below leave it meanwhile;
//   2. while the tree renders, the top-most surface that closes on Escape closes: a Dialog
//   (widgets::modalCloseRequested),
//      a ModalNavigationDrawer (widgets::beginModalDrawerWindow), a BottomSheet (widgets::beginBottomSheetWindow), each
//      through dismissPressed(), with the same conditions as for Escape (no popup over it, not inert), and not while a
//      text field is being typed in;
//   3. at the end of the frame (finishFrame(), the host calls it after the tree and the overlays): an active text
//      field stops being edited, else the top popup closes if it isn't modal (a menu, a ComboBox's list, a flyout),
//      as ImGui's Escape does; a modal popup left open (a dialog that can't close now) keeps the press;
//   4. what is left goes to the app: the host calls ui.__back, which runs the onBack handlers, newest first, until
//      one returns true, and else the platform's default (Android: minimizeWindow(), the task goes to the background
//      as for a root activity; a desktop: nothing).
//
// A press is taken once (take()): the first that takes it handles it, the others see none. Per ImGui frame: a press
// is only "pressed" on the frame its key went down. Main thread only, like ImGui.
export module imlui.runtime.back_press;

import std;

import imgui;
import imlui.runtime.context_key;

export namespace imlui::back {

/// Back went down this frame and nothing took it yet.
[[nodiscard]] bool pending();
/// Takes this frame's Back press: true for the first caller on the frame it went down, false for every other call,
/// and false while it is reserved for a Shortcut element (reserveNext()).
bool take();
/// The next frame's Back press, if there is one, is a Shortcut element's (imlui.ui.shortcuts, at the end of this
/// frame): take() leaves it on that frame, so a Dialog or a drawer doesn't close on it.
void reserveNext();
/// take() for the Shortcut element that reserved the press: takes it also while reserved.
bool takeReserved();
/// What closes a surface that closes on Escape: Escape pressed (`repeat`: ImGui::IsKeyPressed's), or else this
/// frame's Back, taken, unless a text field is being typed in (Back stops the typing first, finishFrame()). Call it
/// last in a condition: it takes the press.
bool dismissPressed(bool repeat = true);
/// After the tree and the overlays (the host): a Back nothing took stops an active text field, or closes the top
/// popup unless it is modal, or is kept by a modal one. Returns true when it is still pending: the host then calls
/// the app's handlers (ui.__back).
bool finishFrame();

} // namespace imlui::back

module :private;

namespace imlui::back {

namespace {

// The ImGui frame whose Back was taken, and its context's key: frame counts start again in each context (the tests make
// one per harness).
std::uint64_t takenIn = 0;
int takenFrame = -1;
// The frame whose Back press is reserved for a Shortcut element (reserveNext()), and its context's key.
std::uint64_t reservedIn = 0;
int reservedFrame = -1;

bool pressed() { return ImGui::IsKeyPressed(ImGuiKey_AppBack, false); }

bool reserved() { return reservedIn == contextKey() && reservedFrame == ImGui::GetFrameCount(); }

} // namespace

bool pending() { return pressed() && (takenIn != contextKey() || takenFrame != ImGui::GetFrameCount()); }

bool takeReserved() {
    if (!pending()) return false;
    takenIn = contextKey();
    takenFrame = ImGui::GetFrameCount();
    return true;
}

bool take() { return !reserved() && takeReserved(); }

void reserveNext() {
    reservedIn = contextKey();
    reservedFrame = ImGui::GetFrameCount() + 1;
}

bool dismissPressed(bool repeat) {
    if (ImGui::IsKeyPressed(ImGuiKey_Escape, repeat)) return true;
    return !ImGui::GetIO().WantTextInput && take();
}

bool finishFrame() {
    if (!pending()) return false;
    // A text field being typed in: Back stops it (its text stays). On Android the soft keyboard takes the press that
    // hides it before the app sees one, so this is a hardware keyboard's Back, or a press after the keyboard hid.
    if (ImGui::GetIO().WantTextInput && ImGui::GetActiveID() != 0) {
        take();
        ImGui::ClearActiveID();
        return false;
    }
    const ImGuiContext& g = *ImGui::GetCurrentContext();
    if (g.OpenPopupStack.Size > 0) {
        take();
        const ImGuiPopupData& top = g.OpenPopupStack.back();
        // A menu, a list, a flyout: closed as ImGui's Escape closes it (NavUpdateCancelRequest). A modal one (a
        // Dialog that didn't take the press: a popup over it a frame ago, inert while it leaves) keeps it: Back never
        // reaches the app under a modal dialog.
        if (top.Window != nullptr && (top.Window->Flags & ImGuiWindowFlags_Modal) == 0)
            ImGui::ClosePopupToLevel(g.OpenPopupStack.Size - 1, true);
        return false;
    }
    return true;
}

} // namespace imlui::back
