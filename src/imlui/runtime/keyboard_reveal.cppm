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
// ImGui's own scrolling applies there; but right after a rotation or a resize, a field the new layout left out of view
// (in a child window ImGui then skips, a Card) is scrolled back to, so its editing doesn't end. Main thread only, like
// ImGui.
export module imlui.runtime.keyboard_reveal;

import std;

import imgui;
import imlui.runtime.context_key;
import imlui.input.keyboard;
import imlui.theme.dpi;

export namespace imlui::keyboard {

/// The whole field of the text input being edited, this frame (screen coordinates): kept in view rather than only the
/// caret's line. Call after the field's input was submitted, while it is active.
void fieldBounds(ImVec2 min, ImVec2 max);
/// After the tree (the host): scrolls the active text input's windows to keep it in view above the keyboard (see the
/// top of this file). Right after the work rect changed (a rotation) it also holds an input being edited that the new
/// layout's first frames left out, with the keyboard it asked for, and scrolls back to it (the keyboard down too: a
/// rotation puts it down), so its editing doesn't end. Returns true when it asked a window to scroll or held the input
/// (the host renders another frame).
bool keepActiveInputInView();
/// The margin kept above and below the field, in dp.
inline constexpr float revealMargin = 16.0f;

} // namespace imlui::keyboard

module :private;

namespace imlui::keyboard {

namespace {

ImRect field;
int fieldFrame = -1;
std::uint64_t fieldIn = 0; ///< its context's key (contextKey())
/// The window the field was drawn in (its ImGuiWindow::ID: a window an element made goes with it), and its origin then
/// (its position less its scroll): where the field is now when a frame leaves it out. It may be a child window of the
/// one the input was activated in (g.ActiveIdWindow): a Dialog's content that began to scroll in a region of its own.
ImGuiID fieldWindow = 0;
ImVec2 fieldOrigin{};

/// What the last reveal was for: the input, the window its field was in, and the bottom of the room it had.
ImGuiID revealedId = 0;
ImGuiID revealedWindow = 0;
float revealedBottom = 0.0f;
std::uint64_t revealedIn = 0;

/// The main viewport's work rect on the last frame (its size: the display's less the system bars and the keyboard),
/// and the frame it last changed on (a rotation, a resize, the bars or the keyboard moving).
ImRect lastWork{};
int workChangedFrame = -1000;
std::uint64_t workIn = 0;
/// Frames after a change of the work rect the input being edited is held through.
constexpr int resizeHoldFrames = 4;

/// The room the field has: the bottom of the main viewport's work rect, or the keyboard's top when it is higher.
float roomBottom() {
    const ImGuiViewport* vp = ImGui::GetMainViewport();
    const float keyboardTop = vp->Pos.y + vp->Size.y - inset();
    return std::min(keyboardTop, vp->WorkPos.y + vp->WorkSize.y);
}

/// The scroll that brings [top, bottom] into [visTop, visBottom]: the top wins when it doesn't fit.
float scrollDelta(float top, float bottom, float visTop, float visBottom) {
    if (bottom - top > visBottom - visTop) return top - visTop;
    if (bottom > visBottom) return bottom - visBottom;
    if (top < visTop) return top - visTop;
    return 0.0f;
}

/// Scrolls `from` and each window it is a child of so that `target` (screen coordinates) is in view above `bottom`,
/// with the margin; `line` (the caret's) instead when the target doesn't fit, if there is one. True when it asked a
/// window to scroll.
bool scrollIntoView(ImGuiWindow* from, ImRect target, std::optional<ImRect> line, float bottom) {
    const float margin = dp(revealMargin);
    bool asked = false;
    for (ImGuiWindow* w = from; w != nullptr;) {
        ImRect visible = w->InnerClipRect;
        visible.Max.y = std::min(visible.Max.y, bottom);
        const float visTop = visible.Min.y + margin, visBottom = visible.Max.y - margin;
        // A field taller than the room: its caret's line instead.
        if (line && target.GetHeight() > visBottom - visTop) target = *line;
        const float delta = scrollDelta(target.Min.y, target.Max.y, visTop, visBottom);
        if (delta != 0.0f && w->ScrollMax.y > 0.0f) {
            const float scroll = std::clamp(w->Scroll.y + delta, 0.0f, w->ScrollMax.y);
            const float moved = scroll - w->Scroll.y;
            if (moved != 0.0f) {
                ImGui::SetScrollY(w, scroll);
                target.Translate({0.0f, -moved});
                if (line) line->Translate({0.0f, -moved});
                asked = true;
            }
        }
        w = (w->Flags & ImGuiWindowFlags_ChildWindow) ? w->ParentWindow : nullptr;
    }
    return asked;
}

/// A rotation can leave the input being edited out of a frame or two while the new layout settles (on Android the
/// frames as the bars, the keyboard and the window's size change), or for good: Android puts the keyboard down as the
/// window turns, so nothing reveals the field, and in the new layout it may be out of view inside a child window
/// (a Card) ImGui then skips whole. ImGui would end its editing (an active item not submitted is dropped), and the
/// backend's IME callback would stop the text input and put the keyboard down. Right after the work rect changed,
/// such an input is kept alive, the IME data and the keyboard it asked for held as they were, and the windows it is in
/// scrolled to where the field was (relative to its window) so the next frames draw it. True when it held one
/// (another frame is wanted).
bool holdThroughResize(ImGuiContext& g, ImGuiID id) {
    const int frame = ImGui::GetFrameCount();
    const ImGuiViewport* vp = ImGui::GetMainViewport();
    const ImRect work{vp->WorkPos, {vp->WorkPos.x + vp->WorkSize.x, vp->WorkPos.y + vp->WorkSize.y}};
    if (workIn != contextKey()) {
        workIn = contextKey();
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
    // The field's keyboard, for the frames it isn't drawn: else the text input would switch to a plain one.
    if (const std::optional<Options> asked = requested()) request(*asked);
    // Only from a window placed on this frame (one culled keeps its old place, which a scroll already asked for
    // doesn't move).
    if (ImGuiWindow* w = fieldIn == contextKey() ? ImGui::FindWindowByID(fieldWindow) : nullptr;
        w != nullptr && g.ActiveIdWindow != nullptr && w->RootWindow == g.ActiveIdWindow->RootWindow &&
        w->LastFrameActive == frame) {
        // Where the field is now: where it was in its window, which has moved with the layout. The caret's line (the
        // held IME data's, drawn with the field) moves with it.
        const ImVec2 moved{w->Pos.x - w->Scroll.x - fieldOrigin.x, w->Pos.y - w->Scroll.y - fieldOrigin.y};
        ImRect target = field;
        target.Translate(moved);
        std::optional<ImRect> line;
        if (g.PlatformImeData.WantVisible) {
            const ImVec2 caret = g.PlatformImeData.InputPos;
            line = ImRect{caret, {caret.x + 1.0f, caret.y + g.PlatformImeData.InputLineHeight}};
            line->Translate(moved);
        }
        scrollIntoView(w, target, line, roomBottom());
    }
    return true;
}

} // namespace

void fieldBounds(ImVec2 min, ImVec2 max) {
    field = {min, max};
    fieldFrame = ImGui::GetFrameCount();
    fieldIn = contextKey();
    const ImGuiWindow* w = ImGui::GetCurrentContext()->CurrentWindow;
    fieldWindow = w ? w->ID : 0;
    fieldOrigin = w ? ImVec2{w->Pos.x - w->Scroll.x, w->Pos.y - w->Scroll.y} : ImVec2{};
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
    // The keyboard's top, or the work rect's bottom (the same while the keyboard is higher than the bars).
    const float bottom = roomBottom();
    // The field drawn on this frame: from the window it is in (a child window of the one it was activated in, which
    // it may have moved to: a Dialog's content that began to scroll), revealed again when that changed.
    const bool haveField = fieldIn == contextKey() && fieldFrame == ImGui::GetFrameCount();
    ImGuiWindow* window = haveField ? ImGui::FindWindowByID(fieldWindow) : nullptr;
    if (!window || window->RootWindow != g->ActiveIdWindow->RootWindow) window = g->ActiveIdWindow;
    const bool fresh = revealedIn != contextKey() || revealedId != id || revealedWindow != window->ID;
    if (!fresh && revealedBottom == bottom && !g->ActiveIdHasBeenEditedThisFrame) return false;
    revealedId = id;
    // A window on its first frame doesn't know how far it scrolls yet: revealed again on the next.
    revealedWindow = window->Appearing ? 0 : window->ID;
    revealedBottom = bottom;
    revealedIn = contextKey();

    // The caret's line, where ImGui places the IME (this frame's, the input set it as it was drawn).
    const ImVec2 caret = g->PlatformImeData.InputPos;
    const ImRect line{caret, {caret.x + 1.0f, caret.y + g->PlatformImeData.InputLineHeight}};
    return scrollIntoView(window, haveField ? field : line, haveField ? std::optional{line} : std::nullopt, bottom);
}

} // namespace imlui::keyboard
