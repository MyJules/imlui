// The drag areas of a window without the system title bar: the rects of the elements with `windowDrag = true` (a
// TitleBar is one), noted by the renderer while it renders them, and published with the pointer's probe when the
// frame's tree is done, for the window's hit test (imlui.platform.window_hit: windowHitTest). The hit test runs inside
// the OS's event pump, between frames, so it reads only what publish() left: the last frame's areas and whether
// something there took the pointer (an item hovered or held inside the area, or a window over it).
//
// What is noted is kept for one frame and then dropped (the cache registry's `windowDrag.areas`, drained): an element
// that stops rendering stops being a drag area at the next frame.
// Main thread only.
export module imlui.ui.window_drag;

import std;

import imgui;
import imlui.diag.cache_registry;
import imlui.platform.window_hit;

export namespace imlui::window_drag {

/// Notes the rect [min, max] (ImGui's screen coordinates) of an element with `windowDrag = true`, drawn in ImGui's
/// current window: a drag area of this frame. Areas noted on an earlier frame that wasn't published are dropped.
void note(ImVec2 min, ImVec2 max);
/// Publishes this frame's areas, in window coordinates (from the main viewport's top-left), and the probe: where the
/// pointer is in this frame and whether something took it there (an item hovered, or held while a button is down; a
/// window over the area: a popup, a menu, a later window). Call after everything the frame renders and before the
/// next frame begins (the Engine: after its overlays). A frame that doesn't know the pointer (it left the window, or
/// the OS took it into a title bar drag) keeps the last probe: the OS asks about the point the pointer stopped at.
void publish();
/// Where a left press on a drag area reached the app instead of the OS (window coordinates), once: the hit test didn't
/// know the point yet (the pointer moved there and pressed within a frame), and the published frame that got the press
/// found nothing there that took it. The Engine hands it to the OS as a title bar's (Window::dragFromPress).
[[nodiscard]] std::optional<ImVec2> takePress();
/// What the last publish() left: what the hit test reads.
[[nodiscard]] const platform::HitAreas& areas();
/// Forgets every area and the probe (a new window, the tests).
void clear();

} // namespace imlui::window_drag

module :private;

namespace imlui::window_drag {

namespace {

struct Noted {
    platform::HitRect rect;
    ImGuiWindow* window = nullptr; ///< the window it was drawn in (valid until the frame ends)
};

struct Store {
    int frame = -1; ///< the ImGui frame `noted` belongs to
    std::vector<Noted> noted;
    platform::HitAreas published;
    std::optional<ImVec2> press; ///< takePress()
};

Store& store() {
    static Store s;
    return s;
}

const bool registered = diag::registerCache("windowDrag.areas", diag::Bound::drained(), [](const diag::CacheContext&) {
    return diag::CacheSize{.entries = store().noted.size() + store().published.drag.size()};
});

/// Whether the pointer, over `window` (ImGui's hovered window), is over one of the drag areas' own windows, or a child
/// window inside one (a ScrollView in a TitleBar): not a popup or a later window drawn over them.
bool overAreaWindow(const ImGuiWindow* hovered, const std::vector<Noted>& noted) {
    for (const ImGuiWindow* w = hovered; w; w = w->ParentWindow) {
        for (const Noted& n : noted)
            if (n.window == w) return true;
        // A popup's (a menu's, a combo box's) ParentWindow is the window that opened it: it is over the area, not in
        // it.
        if ((w->Flags & ImGuiWindowFlags_ChildWindow) == 0 || (w->Flags & ImGuiWindowFlags_Popup) != 0) return false;
    }
    return false;
}

} // namespace

void note(ImVec2 min, ImVec2 max) {
    Store& s = store();
    const int frame = ImGui::GetFrameCount();
    if (s.frame != frame) {
        s.noted.clear();
        s.frame = frame;
    }
    // What shows of it: a part scrolled or clipped away isn't the area.
    ImGuiWindow* window = ImGui::GetCurrentWindow();
    const ImRect clip = window->ClipRect;
    min = {std::max(min.x, clip.Min.x), std::max(min.y, clip.Min.y)};
    max = {std::min(max.x, clip.Max.x), std::min(max.y, clip.Max.y)};
    if (!(max.x > min.x && max.y > min.y)) return;
    s.noted.push_back({{min.x, min.y, max.x, max.y}, window});
}

void publish() {
    Store& s = store();
    const ImGuiContext& g = *ImGui::GetCurrentContext();
    if (s.frame != g.FrameCount) s.noted.clear(); // noted on a frame that was never published
    const ImVec2 origin = ImGui::GetMainViewport()->Pos;
    platform::HitAreas& out = s.published;
    out.drag.clear();
    for (const Noted& n : s.noted)
        out.drag.push_back(
            {n.rect.minX - origin.x, n.rect.minY - origin.y, n.rect.maxX - origin.x, n.rect.maxY - origin.y});
    const ImVec2 mouse = ImGui::GetIO().MousePos;
    // ImGui::IsMousePosValid's test (the wrapper doesn't export it): an invalid position is -FLT_MAX.
    if (mouse.x >= -256000.0f && mouse.y >= -256000.0f) {
        out.probed = true;
        out.probeX = mouse.x - origin.x;
        out.probeY = mouse.y - origin.y;
        // An item hovered (a control inside the area: a Button, a TextField; also a disabled one, which ImGui reports
        // hovered too) or one held by the pointer (a drag under way) takes the pointer; so does a window over the
        // areas. A text field that merely has the focus (active, the button up) doesn't keep the bar from dragging.
        const bool held = g.ActiveId != 0 && ImGui::IsAnyMouseDown();
        out.probeBlocked = g.HoveredId != 0 || held || !overAreaWindow(g.HoveredWindow, s.noted);
        if (ImGui::IsMouseClicked(ImGuiMouseButton_Left) && !out.probeBlocked &&
            std::ranges::any_of(out.drag, [&](const platform::HitRect& r) { return r.contains(out.probeX, out.probeY); }))
            s.press = ImVec2{out.probeX, out.probeY};
    }
    s.noted.clear();
    s.frame = -1;
}

std::optional<ImVec2> takePress() { return std::exchange(store().press, std::nullopt); }

const platform::HitAreas& areas() { return store().published; }

void clear() {
    Store& s = store();
    s.noted.clear();
    s.frame = -1;
    s.published = {};
    s.press.reset();
}

} // namespace imlui::window_drag
