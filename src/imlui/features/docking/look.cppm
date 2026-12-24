// The docking feature's skin interface (docs/extending.md, "Feature looks"): what a skin implements to draw the dock
// areas its own way, DockLook, a FeatureLook (imlui.features.linked). The skins imlui ships have one each
// (looks/material.cppm, looks/fluent.cppm, linked when a program has both the docking and that skin); a skin without
// one draws with its base's (imlui_skin(<name> BASE <base>)), else with the neutral look
// (imlui.features.docking.neutral).
//
// The look of the areas Windows dock into (ImGui's dock nodes, a DockSpace's and a floating group's) and of their tab
// bars. ImGui still lays them out, moves the splitters and handles the tabs; imlui.features.docking.dock_chrome makes
// ImGui's own drawing of them transparent and draws this look instead, at the end of each frame. Sizes are pixels.
export module imlui.features.docking.look;

import std;

import imgui;
import imlui.color;
import imlui.features.linked;

export namespace imlui::docking {

/// The feature's name, what FEATURES takes and what its looks are registered under.
inline constexpr std::string_view featureName = "docking";

/// A dock area's look.
struct DockChrome {
    Color pane;             ///< an area's surface: its tab bar and its docked window lie on it
    float paneRounding = 0; ///< the pane's corner radius
    Color background;       ///< under a floating group's areas, its gaps
    /// Under a DockSpace's areas, its gaps; none: they show what is under the DockSpace (the app's background).
    std::optional<Color> dockSpace;
    Color divider;                ///< the line along the bottom of a tab bar, the pane's width
    float dividerSize = 0;        ///< its thickness; 0: none
    Color indicator;              ///< the selected tab's line along the bottom of its tab
    float indicatorSize = 0;      ///< its thickness
    float indicatorInset = 0;     ///< how far inside the tab's sides it ends (at most a quarter of the tab)
    float indicatorRounding = 0;  ///< its corner radius
    Color handle;                 ///< a hovered splitter's handle: a pill in the middle of the gap
    Color handleActive;           ///< a dragged splitter's
    float handleSize = 0;         ///< the pill's thickness, across the gap
    float handleLength = 0;       ///< its length along the gap, hovered
    float handleActiveLength = 0; ///< dragged
    float gap = 0;                ///< between two areas; 0: the style's (DockingSeparatorSize)
    ImVec2 cell{};                ///< every area is a multiple of it large, for a look drawn in characters; 0: any size
};

/// One tab of a dock area's tab bar, as DockLook::tab() draws it. ImGui's tab is there (it takes the clicks and drags),
/// drawn transparent.
struct DockTab {
    ImGuiID id = 0;                   ///< the tab's ImGui ID (a key for its animations)
    ImVec2 min, max;                  ///< the tab
    std::string_view label;           ///< its window's title (the part ImGui shows)
    float labelMin = 0, labelMax = 0; ///< the x range its label lies in (inside the padding, before a close button)
    bool selected = false;            ///< the tab whose window the area shows
    bool hovered = false;             ///< the mouse is over it (or its close button)
    bool pressed = false;             ///< held: clicked, or being dragged
    bool focused = false;             ///< has the keyboard focus, with ImGui's nav cursor showing
    bool closeButton = false;         ///< its close button shows (a closable Window's tab: selected, or hovered)
    bool closeHovered = false, closePressed = false;
    ImVec2 closeMin, closeMax; ///< the close button (ImGui's: the font size square)
    bool areaFocused = false;  ///< the keyboard focus is in the area, on the tab or in its window
};

/// The gap between two areas, as DockLook::gaps() draws it.
struct DockGap {
    ImVec2 min, max;
    bool sideBySide = false; ///< the areas lie beside each other: the gap runs down between them, else across
    bool hovered = false, dragged = false;
};

/// How a skin draws the dock areas.
class DockLook : public FeatureLook {
public:
    /// The areas' look.
    [[nodiscard]] virtual DockChrome chrome() const = 0;
    /// Draws a dock tab's look over ImGui's transparent tab, in its tab bar's draw list: what changes with its state
    /// (a state layer, the label, the close button's glyph, a focus ring). The selected tab's indicator is drawn after
    /// it, from chrome().
    virtual void tab(ImDrawList* dl, const DockTab& tab) const = 0;
    /// Draws what sets a floating group of dock areas (the rect [a, b], corner radius `radius`, pixels) apart from what
    /// is under it, as a floating Window is: into its draw list, over its areas' panes (a shadow draws only outside the
    /// rect).
    virtual void floatingFrame(ImDrawList* dl, ImVec2 a, ImVec2 b, float radius) const = 0;
    /// Draws the gaps of one dock tree, all at once so that lines in them can meet. `frame`: for a floating group whose
    /// floatingFrame() was drawn, the rect that was given (it is called then with no gaps too), so that the lines can
    /// meet the frame; else nullopt. Nothing by default: they show the background, and a hovered splitter chrome()'s
    /// handle.
    virtual void gaps(ImDrawList*, std::span<const DockGap>, std::optional<ImRect> /*frame*/) const {}
};

} // namespace imlui::docking
