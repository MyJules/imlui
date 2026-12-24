// Window docking: what a Window asks of the docking feature (imlui.features.docking.window_dock fills it in), so the
// Window element stays in the core without the feature's code. A program that links the docking feature has a factory
// here (set when the feature registers its types); each Window that renders while docking is on takes a WindowDock of
// its own from it, which docks it where a DockSpace's layout places it or at its `dock`, names it for saved layouts and
// gives the dock look. Without the feature (no factory) a Window doesn't dock into DockSpaces: `dock` is warned about
// once, and ImGui's own docking (when a host turns it on itself) draws its own look.
export module imlui.ui.window_docking;

import std;

import imgui;
import imlui.color;

export namespace imlui::window_docking {

/// A Window as its WindowDock sees it on a frame.
struct WindowInfo {
    std::string_view title;     ///< its `title` (for messages)
    std::string_view layoutKey; ///< what a saved layout names it by: its layoutName, else its title
    bool namedLayout = false;   ///< layoutKey is a layoutName (unique)
    ImGuiID windowId = 0;       ///< its ImGui window's ID
    std::string_view dock;      ///< its `dock`: a DockSpace's name or area (empty: none)
};

/// One Window's docking. Destroyed with the Window, it forgets the Window's name for saved layouts.
class WindowDock {
public:
    virtual ~WindowDock() = default;
    /// Before the Window's Begin, on each frame it shows while docking is on: names it for saved layouts (a layoutName
    /// used twice is reported) and returns the dock node it docks into on this frame (where a layout places it, else
    /// its `dock` area, once per layout build), or 0.
    virtual ImGuiID beforeBegin(const WindowInfo& w) = 0;
    /// Takes the docked ImGui window `window` out of its area, before it docks into `node` (beforeBegin()'s): the node
    /// to dock into, another one when ImGui merged that area with the one left empty.
    [[nodiscard]] virtual ImGuiID leaveArea(ImGuiID window, ImGuiID node) const = 0;
    /// Installs the dock look in the current ImGui context (once; a docked Window calls it).
    virtual void installChrome() const = 0;
    /// The surface a docked Window lies on: its area's pane.
    [[nodiscard]] virtual Color pane() const = 0;
};

/// Makes the WindowDock of the Window `window` (its element, a key).
using Factory = std::unique_ptr<WindowDock> (*)(const void* window);

/// Sets the factory (the docking feature's, when it registers its types; nullptr: none).
void setFactory(Factory factory);
/// A WindowDock for the Window `window` from the factory; nullptr when the program doesn't link the docking feature.
[[nodiscard]] std::unique_ptr<WindowDock> make(const void* window);

} // namespace imlui::window_docking

module :private;

namespace imlui::window_docking {

namespace {

Factory current = nullptr;

} // namespace

void setFactory(Factory factory) { current = factory; }

std::unique_ptr<WindowDock> make(const void* window) { return current ? current(window) : nullptr; }

} // namespace imlui::window_docking
