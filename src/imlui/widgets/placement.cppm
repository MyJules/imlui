// Where a widget places itself: its width in the layout box, and the work area what its window places stays inside.
export module imlui.widgets.placement;

import std;

import imgui;
import imlui.runtime.item_size;
import imlui.runtime.layout_box;

export namespace imlui::md {

/// Resolves a requested width against the available width of the layout box (resolveSize): > 0 fixed, -1 fill, < -1 fill minus
/// |requested|, 0 natural.
[[nodiscard]] float itemWidth(float requested, float natural);

/// The work area (min, max, in ImGui's coordinates) that what the current window places (its popups, its own growth)
/// stays inside: the app window's work area while the window is in it, and the work area of the monitor it is on
/// while it is an OS window of its own (dragged out, with multi-viewports on), whose own viewport is only as large
/// as the window itself.
std::pair<ImVec2, ImVec2> windowWorkArea();

} // namespace imlui::md

module :private;

namespace imlui::md {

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

} // namespace imlui::md
