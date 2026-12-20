// A Window's docking (imlui.ui.window_docking's WindowDock, made for each Window that renders while docking is on): it
// names the Window for saved layouts (docking::nameWindow), docks it where a DockSpace's layout places it or at its
// `dock` area (once per layout build), tells a Window that renders before its DockSpace, and gives the dock look (its
// install and the pane a docked Window lies on). The factory is set when the feature registers its types (linked.cpp).
export module imlui.features.docking.window_dock;

import std;

import imgui;
import imlui.color;
import imlui.features.docking.dock_chrome;
import imlui.features.docking.docking;
import imlui.features.docking.neutral;
import imlui.log;
import imlui.lua.errors;
import imlui.ui.window_docking;

export namespace imlui::docking {

/// Makes the WindowDock of the Window `window` (window_docking::Factory).
[[nodiscard]] std::unique_ptr<window_docking::WindowDock> makeWindowDock(const void* window);

} // namespace imlui::docking

module :private;

namespace imlui::docking {

namespace {

class WindowDockImpl final : public window_docking::WindowDock {
public:
    explicit WindowDockImpl(const void* window) : m_window(window) {}
    ~WindowDockImpl() override { forgetWindow(m_window); }
    WindowDockImpl(const WindowDockImpl&) = delete;
    WindowDockImpl& operator=(const WindowDockImpl&) = delete;

    ImGuiID beforeBegin(const window_docking::WindowInfo& w) override {
        if (!nameWindow(m_window, w.layoutKey, w.namedLayout, w.windowId, w.dock))
            luaui::reportError(std::format("Window \"{}\": the layoutName \"{}\" is used twice", w.title, w.layoutKey));
        // Docked in a DockSpace that isn't rendered on this frame (hidden, culled): it stays docked, hidden with it.
        if (const ImGuiWindow* window = ImGui::FindWindowByID(w.windowId); window && window->DockNode) {
            const ImGuiDockNode* root = window->DockNode;
            while (root->ParentNode)
                root = root->ParentNode;
            keepSpaceAlive(root->ID);
        }
        return dockIfDue(w);
    }

    ImGuiID nodeNow(const window_docking::WindowInfo& w) const override {
        if (m_dockFromLayout) {
            const std::optional<Placement> placed = placement(w.layoutKey);
            return placed ? placed->node : 0;
        }
        const std::optional<Area> area = find(w.dock);
        return area ? area->node : 0;
    }

    void installChrome() const override { dock_chrome::install(); }

    Color pane() const override { return dockLook().chrome().pane; }

private:
    /// Docks the window on this frame where a DockSpace's layout places it (a saved layout), else into its `dock` area,
    /// when it hasn't been yet for that layout build. The node it docks into on this frame, or 0.
    ImGuiID dockIfDue(const window_docking::WindowInfo& w) {
        if (const int frame = ImGui::GetFrameCount(); m_orderCheck >= 0 && frame > m_orderCheck) {
            // On that frame its area had been published on the frame before only. Published on that frame after all,
            // its DockSpace renders after this window, and ImGui would undock the window again at once; not, the
            // DockSpace wasn't rendered then (culled at the edge of the view, hidden): the window floated for a frame.
            const int checked = std::exchange(m_orderCheck, -1);
            if (m_orderCheckPlaced) {
                if (const std::optional<Placement> p = placement(w.layoutKey); p && p->frame == checked)
                    luaui::reportError(
                        std::format("Window \"{}\": the DockSpace that places it must render before it", w.title));
            } else if (const std::optional<Area> a = find(m_dockedTo); a && a->frame == checked) {
                luaui::reportError(
                    std::format("Window \"{}\": its DockSpace (\"{}\") must render before it", w.title, m_dockedTo));
            }
        }
        std::optional<Area> area;
        if (!w.dock.empty()) {
            if (m_firstFrame < 0 || w.dock != m_dockedTo) {
                // A new `dock`: looked for from this frame.
                if (w.dock != m_dockedTo) m_dockedGeneration = 0;
                m_firstFrame = ImGui::GetFrameCount();
                m_dockedTo = w.dock;
                m_warnedDock = false;
            }
            area = find(w.dock);
        } else if (!m_dockedTo.empty()) {
            // No `dock` any more: the same one set again later is a new one, and docks the window anew.
            m_dockedTo.clear();
            m_dockedGeneration = 0;
        }
        // A layout that places the window by its layoutName or title (a saved one) comes first, once per build.
        if (const std::optional<Placement> placed = placement(w.layoutKey);
            placed && placed->generation != m_placedGeneration) {
            if (!placed->current) { // its DockSpace renders later in the frame, or not on this one: see m_orderCheck
                m_orderCheck = ImGui::GetFrameCount();
                m_orderCheckPlaced = true;
                return 0;
            }
            m_placedGeneration = placed->generation;
            // The same build as its `dock` area's: that one is done (the layout put the window elsewhere, or left it
            // floating).
            if (area && area->generation == placed->generation) m_dockedGeneration = area->generation;
            if (placed->floating) return 0;
            m_dockFromLayout = true;
            return placed->node;
        }
        if (w.dock.empty()) return 0;
        if (!area) {
            // Not there yet (its DockSpace renders later in the frame, or on a later page): the window floats until it
            // is. Logged once, after a frame: a misspelled name.
            if (!m_warnedDock && ImGui::GetFrameCount() > m_firstFrame + 1) {
                log::warn("Window \"{}\": no DockSpace area \"{}\" is rendered", w.title, w.dock);
                m_warnedDock = true;
            }
            return 0;
        }
        if (area->generation == m_dockedGeneration) return 0;
        if (!area->current) {
            // Its DockSpace renders later in the frame (ImGui would undock the window again at once), or not on this
            // frame: told on the next (m_orderCheck).
            m_orderCheck = ImGui::GetFrameCount();
            m_orderCheckPlaced = false;
            return 0;
        }
        m_dockedGeneration = area->generation;
        m_dockFromLayout = false;
        return area->node;
    }

    const void* m_window;                 ///< the Window element
    std::string m_dockedTo;               ///< the `dock` it docked to last
    std::uint64_t m_dockedGeneration = 0; ///< that area's layout generation then
    std::uint64_t m_placedGeneration = 0; ///< the layout build that placed it last (docking::placement)
    bool m_dockFromLayout = false;        ///< dockIfDue() docked it where a layout placed it (else at `dock`)
    int m_firstFrame = -1;                ///< the ImGui frame it first tried to dock on
    bool m_warnedDock = false;            ///< an area not found was logged
    /// A frame its area (or the layout placing it) was published on the frame before only: told on the next frame
    /// whether its DockSpace rendered after it (an error) or not at all (culled, hidden). -1: none.
    int m_orderCheck = -1;
    bool m_orderCheckPlaced = false; ///< m_orderCheck is about a layout's placement (else the `dock` area)
};

} // namespace

std::unique_ptr<window_docking::WindowDock> makeWindowDock(const void* window) {
    return std::make_unique<WindowDockImpl>(window);
}

} // namespace imlui::docking
