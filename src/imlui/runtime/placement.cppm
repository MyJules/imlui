// Where a widget places itself: its width in the layout box, and the work area what its window places stays inside.
export module imlui.runtime.placement;

import std;

import imgui;
import imlui.runtime.context_key;
import imlui.runtime.item_size;
import imlui.runtime.layout_box;

export namespace imlui::layout {

/// Resolves a requested width against the available width of the layout box (resolveSize): > 0 fixed, -1 fill, < -1 fill minus
/// |requested|, 0 natural.
[[nodiscard]] float itemWidth(float requested, float natural);

/// The work area (min, max, in ImGui's coordinates) that what the current window places (its popups, its own growth)
/// stays inside: the app window's work area while the window is in it, and the work area of the monitor it is on
/// while it is an OS window of its own (dragged out, with multi-viewports on), whose own viewport is only as large
/// as the window itself.
std::pair<ImVec2, ImVec2> windowWorkArea();

/// The sides of a bar that may reach through the safe area's insets (bleedIntoSafeArea).
struct SafeAreaEdges {
    bool top = false, right = false, bottom = false, left = false;
};

/// The rect [min, max] of a bar (in the app window), grown through the safe area's insets on each side of `edges` where
/// it lies against the safe area's edge (within a pixel): a bottom NavigationBar's background goes on under the
/// gesture bar, a TopAppBar's under the status bar, while their contents stay inside. {min, max} itself on a desktop
/// (no insets) and in a window dragged out of the app window.
[[nodiscard]] std::pair<ImVec2, ImVec2> bleedIntoSafeArea(ImVec2 min, ImVec2 max, SafeAreaEdges edges);

/// Bottom-anchored navigation (a NavigationBar along the safe area's bottom edge) records its top edge this frame:
/// snackbars and toasts sit above it rather than over it (overlayBottom()).
void reserveBottomEdge(float top);
/// The bottom edge that overlays anchored to the app window's bottom (snackbars, toasts) sit above: the main
/// viewport's work area's bottom (the safe area's), or the top of the bottom-anchored navigation recorded this frame
/// or the last (reserveBottomEdge), when that is higher.
[[nodiscard]] float overlayBottom();

} // namespace imlui::layout

module :private;

namespace imlui::layout {

float itemWidth(float requested, float natural) {
    return resolveSize(requested, layout::availableWidth(), natural);
}

std::pair<ImVec2, ImVec2> windowWorkArea() {
    const ImGuiViewport* main = ImGui::GetMainViewport();
    const ImGuiViewport* vp = ImGui::GetWindowViewport();
    if (vp != main) {
        // The monitor holding the window's center (ImGui keeps its own choice internal).
        const ImVec2 c{vp->Pos.x + vp->Size.x * 0.5f, vp->Pos.y + vp->Size.y * 0.5f};
        for (const ImGuiPlatformMonitor& m : ImGui::GetPlatformIO().Monitors) {
            if (c.x >= m.MainPos.x && c.y >= m.MainPos.y && c.x < m.MainPos.x + m.MainSize.x &&
                c.y < m.MainPos.y + m.MainSize.y)
                return {m.WorkPos, {m.WorkPos.x + m.WorkSize.x, m.WorkPos.y + m.WorkSize.y}};
        }
    } else {
        vp = main;
    }
    return {vp->WorkPos, {vp->WorkPos.x + vp->WorkSize.x, vp->WorkPos.y + vp->WorkSize.y}};
}

namespace {

/// reserveBottomEdge()'s record: the highest top edge reserved on `frame` of `context` (its contextKey()).
struct BottomReserve {
    std::uint64_t context = 0;
    int frame = -1;
    float top = 0.0f;
};
BottomReserve bottomReserve;

} // namespace

std::pair<ImVec2, ImVec2> bleedIntoSafeArea(ImVec2 min, ImVec2 max, SafeAreaEdges edges) {
    const ImGuiViewport* vp = ImGui::GetMainViewport();
    if (ImGui::GetWindowViewport() != vp) return {min, max};
    const ImVec2 lo = vp->WorkPos, hi{vp->WorkPos.x + vp->WorkSize.x, vp->WorkPos.y + vp->WorkSize.y};
    const ImVec2 outerLo = vp->Pos, outerHi{vp->Pos.x + vp->Size.x, vp->Pos.y + vp->Size.y};
    constexpr float near = 1.0f;
    if (edges.top && lo.y > outerLo.y && min.y <= lo.y + near) min.y = outerLo.y;
    if (edges.left && lo.x > outerLo.x && min.x <= lo.x + near) min.x = outerLo.x;
    if (edges.bottom && hi.y < outerHi.y && max.y >= hi.y - near) max.y = outerHi.y;
    if (edges.right && hi.x < outerHi.x && max.x >= hi.x - near) max.x = outerHi.x;
    return {min, max};
}

void reserveBottomEdge(float top) {
    const std::uint64_t context = contextKey();
    const int frame = ImGui::GetFrameCount();
    if (bottomReserve.context == context && bottomReserve.frame == frame) {
        bottomReserve.top = std::min(bottomReserve.top, top);
        return;
    }
    bottomReserve = {context, frame, top};
}

float overlayBottom() {
    const ImGuiViewport* vp = ImGui::GetMainViewport();
    const float bottom = vp->WorkPos.y + vp->WorkSize.y;
    // This frame's record, or the last frame's when the navigation renders after the overlay.
    const int frame = ImGui::GetFrameCount();
    const BottomReserve& r = bottomReserve;
    if (r.context != contextKey() || (r.frame != frame && r.frame != frame - 1)) return bottom;
    return std::min(bottom, std::max(r.top, vp->WorkPos.y));
}

} // namespace imlui::layout
