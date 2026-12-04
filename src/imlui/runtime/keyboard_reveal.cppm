// The text input being edited stays in view above the on-screen keyboard.
//
// While the keyboard is up (imlui.input.keyboard), the main viewport's work rect ends above it
// (imlui.runtime.safe_area), so the content lays out in what the keyboard leaves: a ScrollView that filled the screen
// is shorter, and the field being edited may now be below its visible part, or under the keyboard in a window that
// isn't sized by the work rect. After the tree, keepActiveInputInView() scrolls the windows the active text input is in
// (its own, then each parent window, as ImGui's ScrollToRect does) so that its field is in view with a margin above and
// below: the whole field (fieldBounds(), which TextField and SpinBox report: the container and its supporting text)
// when it fits, else the caret's line (ImGui's IME position). A window's visible part is its inner clip rect, cut at
// the keyboard's top. It does so when the input becomes active, when the room above the keyboard changes (the keyboard
// came up, slid, changed height, the window turned) and when the text is edited (the caret moved down a line), not on
// other frames: the user may scroll the field out of view while typing. Nothing while the keyboard is down (a desktop):
// ImGui's own scrolling applies there. Main thread only, like ImGui.
export module imlui.runtime.keyboard_reveal;

import std;

import imgui;
import imlui.input.keyboard;
import imlui.theme.dpi;

export namespace imlui::keyboard {

/// The whole field of the text input being edited, this frame (screen coordinates): kept in view rather than only the
/// caret's line. Call after the field's input was submitted, while it is active.
void fieldBounds(ImVec2 min, ImVec2 max);
/// After the tree (the host): scrolls the active text input's windows to keep it in view above the keyboard (see the
/// top of this file). Right after the work rect changed (a rotation) it also holds an input being edited that the new
/// layout's first frames left out, so its editing doesn't end. Returns true when it asked a window to scroll or
/// held the input (the host renders another frame).
bool keepActiveInputInView();
/// The margin kept above and below the field, in dp.
inline constexpr float revealMargin = 16.0f;

} // namespace imlui::keyboard

module :private;

namespace imlui::keyboard {

namespace {

ImRect field;
int fieldFrame = -1;
const ImGuiContext* fieldIn = nullptr;

/// What the last reveal was for: the input, and the bottom of the room it had.
ImGuiID revealedId = 0;
float revealedBottom = 0.0f;
const ImGuiContext* revealedIn = nullptr;

/// The main viewport's work rect on the last frame (its size: the display's less the system bars and the keyboard),
/// and the frame it last changed on (a rotation, a resize, the bars or the keyboard moving).
ImRect lastWork{};
int workChangedFrame = -1000;
const ImGuiContext* workIn = nullptr;
/// Frames after a change of the work rect the input being edited is held through.
constexpr int resizeHoldFrames = 4;

/// A rotation can leave the input being edited out of a frame or two while the new layout settles (on Android the
/// frames as the bars, the keyboard and the window's size change): ImGui would end its editing (an active item not
/// submitted is dropped), and the backend's IME callback would stop the text input and put the keyboard down. Right
/// after the work rect changed, such an input is kept alive and the IME data held as it was. True when it held one
/// (another frame is wanted).
bool holdThroughResize(ImGuiContext& g, ImGuiID id) {
    const int frame = ImGui::GetFrameCount();
    const ImGuiViewport* vp = ImGui::GetMainViewport();
    const ImRect work{vp->WorkPos, {vp->WorkPos.x + vp->WorkSize.x, vp->WorkPos.y + vp->WorkSize.y}};
    if (workIn != &g) {
        workIn = &g;
        lastWork = work;
        workChangedFrame = -1000;
    } else if (lastWork.Min.x != work.Min.x || lastWork.Min.y != work.Min.y || lastWork.Max.x != work.Max.x ||
               lastWork.Max.y != work.Max.y) {
        lastWork = work;
        workChangedFrame = frame;
    }
    if (id == 0 || g.ActiveIdIsAlive == id || frame - workChangedFrame > resizeHoldFrames ||
        ImGui::GetInputTextState(id) == nullptr)
        return false;
    ImGui::KeepAliveID(id);
    g.PlatformImeData = g.PlatformImeDataPrev;
    return true;
}

/// The scroll that brings [top, bottom] into [visTop, visBottom]: the top wins when it doesn't fit.
float scrollDelta(float top, float bottom, float visTop, float visBottom) {
    if (bottom - top > visBottom - visTop) return top - visTop;
    if (bottom > visBottom) return bottom - visBottom;
    if (top < visTop) return top - visTop;
    return 0.0f;
}

} // namespace

void fieldBounds(ImVec2 min, ImVec2 max) {
    field = {min, max};
    fieldFrame = ImGui::GetFrameCount();
    fieldIn = ImGui::GetCurrentContext();
}

bool keepActiveInputInView() {
    ImGuiContext* g = ImGui::GetCurrentContext();
    if (!g) return false;
    const ImGuiID id = ImGui::GetActiveID();
    if (holdThroughResize(*g, id)) return true;
    if (!visible() || ImGui::GetInputTextState(id) == nullptr || g->ActiveIdWindow == nullptr ||
        !g->PlatformImeData.WantVisible) {
        revealedId = 0;
        return false;
    }
    const ImGuiViewport* vp = ImGui::GetMainViewport();
    // The keyboard's top, and the work rect's bottom (the same while the keyboard is higher than the bars).
    const float keyboardTop = vp->Pos.y + vp->Size.y - inset();
    const float roomBottom = std::min(keyboardTop, vp->WorkPos.y + vp->WorkSize.y);
    const bool fresh = revealedIn != g || revealedId != id;
    if (!fresh && revealedBottom == roomBottom && !g->ActiveIdHasBeenEditedThisFrame) return false;
    revealedId = id;
    revealedBottom = roomBottom;
    revealedIn = g;

    const float margin = dp(revealMargin);
    // The caret's line, where ImGui places the IME (this frame's, the input set it as it was drawn).
    const ImVec2 caret = g->PlatformImeData.InputPos;
    ImRect line{caret, {caret.x + 1.0f, caret.y + g->PlatformImeData.InputLineHeight}};
    const bool haveField = fieldIn == g && fieldFrame == ImGui::GetFrameCount();
    ImRect target = haveField ? field : line;
    bool asked = false;
    for (ImGuiWindow* w = g->ActiveIdWindow; w != nullptr;) {
        ImRect visible = w->InnerClipRect;
        visible.Max.y = std::min(visible.Max.y, roomBottom);
        const float visTop = visible.Min.y + margin, visBottom = visible.Max.y - margin;
        // A field taller than the room: its caret's line instead.
        if (haveField && target.GetHeight() > visBottom - visTop) target = line;
        const float delta = scrollDelta(target.Min.y, target.Max.y, visTop, visBottom);
        if (delta != 0.0f && w->ScrollMax.y > 0.0f) {
            const float scroll = std::clamp(w->Scroll.y + delta, 0.0f, w->ScrollMax.y);
            const float moved = scroll - w->Scroll.y;
            if (moved != 0.0f) {
                ImGui::SetScrollY(w, scroll);
                target.Translate({0.0f, -moved});
                line.Translate({0.0f, -moved});
                asked = true;
            }
        }
        w = (w->Flags & ImGuiWindowFlags_ChildWindow) ? w->ParentWindow : nullptr;
    }
    return asked;
}

} // namespace imlui::keyboard
