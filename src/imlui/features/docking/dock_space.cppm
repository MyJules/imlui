// DockSpace: an area that Windows dock into (ImGui's dock space), with an optional initial split layout, which it can
// save (the user's arrangement, as data) and load again.
export module imlui.features.docking.dock_space;

import std;
import lua;

import imgui;
import imlui.runtime.context_key;
import imlui.runtime.frame_request;
import imlui.log;
import imlui.lua.errors;
import imlui.lua.node;
import imlui.lua.storage;
import imlui.runtime.save_hooks;
import imlui.storage;
import imlui.theme.dpi;
import imlui.types.element;
import imlui.types.frame;
import imlui.types.lua_convert;
import imlui.types.results;
import imlui.types.type_builder;
import imlui.features.docking.areas;
import imlui.features.docking.dock_chrome;
import imlui.features.docking.dock_layout;
import imlui.features.docking.docking;

export namespace imlui {

/// A dock space: Windows dragged onto it dock there, as tabs or side by side, and `Window { dock = ... }` docks one
/// from the start. Needs `ApplicationWindow { docking = true }`.
///
/// Props:   name = "dockspace" (what Windows dock to; app-wide), resizable = true (the splitters move),
///          splittable = true (a window can be docked beside another, not only as a tab), autoHideTabBar = false,
///          persist = unset (a ui.storage name: the arrangement is restored from it at the first build and saved to it
///          on every change of the user's; resetLayout() deletes it)
/// Raw:     layout (the initial split: an area name, an area { area, windows, selected }, or
///          { split = "left"|"right"|"up"|"down", ratio = 0.5, a, b }; DockLayout), width (size, default fill),
///          height (size, default: the remaining height)
/// Methods: resetLayout() (builds the layout again on the next frame, and docks the Windows that name an area anew),
///          saveLayout() (the current arrangement as a layout table), saveLayoutText() (the same as text),
///          loadLayout(layout) (builds a saved layout on the next frame; a malformed one changes nothing and returns
///          false and why, unreported: the `layout` prop's errors are reported), and for the keyboard, each telling
///          whether it did anything: focusArea(to), selectTab(to), resizeArea(side, by), moveWindow(side)
/// Signals: onLayoutChanged(self, layout) (the user changed the arrangement; at the end of a drag)
///
/// The layout is built on the first frame the element renders (so again after a reload), and by resetLayout().
/// Its area names, and `name` itself (the central area), are what `Window { dock }` names. A layout may also put
/// Windows (by layoutName, else title) into its areas as tabs, and leave some floating: a saved layout does.
///
/// With `persist`, the saved arrangement is the app's own file (Storage, `ui.storage`): one that can't be read or is
/// malformed (an older version's, a cut-short one) is logged as a warning and `layout` is built, never reported as a
/// script error. A `persist` name storage refuses (no `ApplicationWindow { app }`, an invalid name) is reported.
class DockSpace final : public Element {
public:
    /// Where an area, its border or its window goes.
    enum class Side { Left, Right, Up, Down };
    enum class AreaStep { Left, Right, Up, Down, Next, Previous };
    enum class TabStep { Next, Previous };

    static void declare(TypeBuilder<DockSpace>& type);

    void render(Frame& frame) override;
    void destroyed() override; ///< withdraws its names and places (docking::withdraw)

    [[nodiscard]] const std::string& name() const;
    void setName(std::string name);
    [[nodiscard]] bool resizable() const;
    void setResizable(bool resizable);
    [[nodiscard]] bool splittable() const;
    void setSplittable(bool splittable);
    [[nodiscard]] bool autoHideTabBar() const;
    void setAutoHideTabBar(bool autoHideTabBar);
    /// The storage name the arrangement persists in ("": none).
    [[nodiscard]] const std::string& persist() const;
    void setPersist(std::string persist);

    /// Builds the layout again on the next frame; with `persist`, deletes the saved arrangement.
    void resetLayout();
    /// The current arrangement in `layout`'s form; nullopt before the dock space first rendered.
    [[nodiscard]] std::optional<DockLayoutText> saveLayout() const;
    /// The same as text (a Lua table constructor that loadLayout reads back).
    [[nodiscard]] std::optional<std::string> saveLayoutText() const;
    /// Builds `layout` (a saved one) on the next frame instead of the `layout` prop: true. A layout with errors changes
    /// nothing and isn't reported (a stored layout gone stale is the caller's to handle): false and its errors, joined
    /// by "; ".
    Results<bool, std::optional<std::string>> loadLayout(DockLayout layout);

    /// Gives the keyboard focus to the area beside the one that has it, or the next one, round the end. With the focus
    /// outside the DockSpace: to the area that had it last.
    bool focusArea(AreaStep to);
    /// Shows the focused area's next tab, round the end, and focuses its window.
    bool selectTab(TabStep to);
    /// Moves the focused area's border on `side` outwards by `by` dp (16); without one there, its other one that way.
    bool resizeArea(Side side, std::optional<double> by);
    /// Moves the focused area's window: out of an area it shares, into one of its own on that side; else, into the area
    /// there, as a tab.
    bool moveWindow(Side side);

    /// The areas of the layout built last (name, dock node), `name`'s not included.
    [[nodiscard]] const std::vector<std::pair<std::string, ImGuiID>>& areas() const;

private:
    /// The tabs a layout puts into an area: ordered and selected on the frames after the build (settleTabs).
    struct Tabs {
        ImGuiID node = 0;
        std::vector<std::string> windows;
        std::string selected;
    };
    /// Where the layout built last puts a Window.
    struct Place {
        std::string window; ///< its layoutName, else its title
        ImGuiID node = 0;   ///< the dock node (0: floating)
        bool shown = false; ///< it has shown since the build: where it is now counts
    };
    /// An unsplit area of the dock space, as followAreas() saw it last.
    struct Leaf {
        ImGuiID node = 0;
        bool central = false;
        std::vector<ImGuiID> above;   ///< the nodes it is a part of, the nearest first
        std::vector<ImGuiID> windows; ///< docked there, the closed ones too
    };
    /// A named Window as followScript() saw it last.
    struct Known {
        docking::NamedWindow window;
        bool shown = false;    ///< it rendered (not closed)
        bool dockable = false; ///< its `dockable` prop
        int changed = 0;       ///< the ImGui frame one of these changed on, or it came
        int seen = 0;          ///< the ImGui frame it was listed on last
    };

    void build(const Frame& frame, ImGuiID space, ImVec2 size);
    void buildNode(const DockLayout::Node& node, ImGuiID id);
    /// Keeps the areas' names, the places and the closed windows with what they were given to when the user splits an
    /// area or empties one. ImGui's node IDs don't: a split area's stays with the two halves together, both areas' go
    /// when one is merged into the other, and the next new area gets the first free one. Right after ImGui updated the
    /// tree.
    void followAreas(ImGuiID space);
    /// Gives `window` (docked here) the focus, with its cursor showing.
    void focus(ImGuiWindow* window);
    /// A window just focused that never had the focus, or whose content comes with the next frames: its first control.
    void settleFocus();
    /// Orders the tabs of the areas the last build filled and selects the selected ones.
    void settleTabs();
    /// Writes the current arrangement's text form to `out`. False (nothing written) before the dock space exists.
    bool writeLayout(std::string& out) const;
    /// Whether nothing is left in the area `node`, or in those it is split into: no name, no Window docked, closed or
    /// placed there, not the central area.
    [[nodiscard]] bool isLeftover(const ImGuiDockNode* node, const ImGuiDockNode* central) const;
    void writeNode(const ImGuiDockNode* node, const ImGuiDockNode* central, std::string_view inherited, bool root,
                   std::string& out) const;
    /// Writes to `out` every value writeLayout()'s text depends on (the nodes, their sizes and tabs, the named Windows'
    /// docking, the areas' names), cheaply: the same words, the same text. False when writeLayout() would be.
    bool layoutSignature(std::vector<std::uint64_t>& out) const;
    /// The area name the last build gave `node` ("": none).
    [[nodiscard]] std::string_view areaName(ImGuiID node) const;
    /// Whether `name` is this DockSpace's name or one of its areas'.
    [[nodiscard]] bool names(std::string_view name) const;
    /// Whether the Window `place` is about has shown since the build.
    [[nodiscard]] bool shown(const Place& place) const;
    /// The dock node the Window `w` is in (0: it floats), or docks into when it opens if it has been closed since
    /// before the build. nullopt: neither, or m_placements tells.
    [[nodiscard]] std::optional<ImGuiID> nodeOf(const docking::NamedWindow& w, const ImGuiDockNode* central) const;
    /// Emits onLayoutChanged when the user changed the arrangement since it was last told (not while a mouse button is
    /// down, nor for a build, a resize of the dock space or what the script did to its Windows), and saves it with
    /// `persist`.
    void trackChanges(lua::State* state, ImVec2 size);
    /// Notes the Windows that came, went, opened, closed or got another name, `dock` or `dockable` since the last
    /// frame. Whether one did within the last `scriptFrames`: what that does to the arrangement still shows.
    bool followScript();
    /// Whether m_text differs from m_lastText only by what the script did: not by where the Windows it left alone are,
    /// nor their order, with no border the user moves, tab they select or window they close.
    [[nodiscard]] bool onlyTheScripts(lua::State* state) const;
    /// Before the first build: takes the state's Storage, deletes the saved arrangement after a resetLayout(), and
    /// otherwise loads it into m_loaded (unless loadLayout() gave one).
    void restore(lua::State* state);
    /// m_storage when `persist` is set and storage takes it; reports why not (once per reason) otherwise.
    Storage* persistStorage();
    /// Saves `text` under `persist` (a failure is logged).
    void persistText(std::string_view text);
    /// m_saveHook's function (saveNow(): the app goes to the background): saves at once what would be saved on a later
    /// frame, so it isn't lost if the OS kills the app there: the deletion a resetLayout() asked for, an arrangement
    /// loadLayout() built that hasn't settled, a change the user is still dragging. Nothing else (a built `layout` the
    /// user didn't change stays unsaved, as on any frame).
    void savePending();

    std::string m_name{"dockspace"};
    bool m_resizable = true;
    bool m_splittable = true;
    bool m_autoHideTabBar = false;
    std::string m_persist;
    Storage* m_storage = nullptr;  ///< the state's (luaui::storageOf), taken at the first render
    bool m_restored = false;       ///< restore() ran
    bool m_forget = false;         ///< resetLayout(): delete the saved arrangement on the next frame
    bool m_saveAfterBuild = false; ///< loadLayout(): save what it built once that settled
    SaveHook m_saveHook;           ///< savePending(), registered at the first render (the element no longer moves)
    std::string m_persistProblem;  ///< the reason persistStorage() reported last ("": none)
    bool m_built = false;
    std::string m_builtName; ///< the name the layout was built for: a new name builds it again
    std::uint64_t m_generation = 0;
    std::vector<std::pair<std::string, ImGuiID>> m_areas;
    std::optional<DockLayout> m_loaded; ///< loadLayout's, built on the next frame
    std::vector<Place> m_placements;
    int m_builtFrame = 0; ///< the ImGui frame of the last build
    std::vector<Leaf> m_leaves;
    std::uint64_t m_leavesHash = 0; ///< of what followAreas() looks at: the same, nothing to follow
    ImGuiID m_moved = 0;            ///< the window moveWindow() takes out of its area
    std::vector<Tabs> m_tabs;
    int m_settle = 0;      ///< frames left to settle the tabs after a build
    ImGuiID m_focused = 0; ///< focus()'s window, while m_focusing
    int m_focusing = 0;    ///< frames left to find its first control
    int m_quiet = 0;       ///< frames left whose changes aren't the user's (a build, a resize)
    ImVec2 m_lastSize{};
    std::string m_text; ///< this frame's arrangement (text form), a buffer reused
    /// What m_text was written from (layoutSignature()): trackChanges() writes it again only when this frame's differs,
    /// since writing it looks up every named Window for every area. Empty: m_text isn't written.
    std::vector<std::uint64_t> m_textSignature;
    std::vector<std::uint64_t> m_signature; ///< this frame's, a buffer reused
    std::string m_lastText; ///< the arrangement last told (onLayoutChanged) or settled, with the script's changes since
    bool m_pending = false; ///< the user changed it since, not told yet: a mouse button is down
    int m_userFrame = -100; ///< the ImGui frame the user last moved a border, selected a tab or closed a window on
    int m_scriptFrame = -100; ///< the ImGui frame followScript() last found a change on
    std::vector<Known> m_known;
    mutable std::vector<std::pair<std::size_t, std::string_view>> m_scratch; ///< writeNode's windows: rank, name
};

} // namespace imlui

template <>
struct imlui::EnumNames<imlui::DockSpace::Side> {
    static constexpr std::pair<imlui::DockSpace::Side, std::string_view> values[] = {
        {imlui::DockSpace::Side::Left, "left"},
        {imlui::DockSpace::Side::Right, "right"},
        {imlui::DockSpace::Side::Up, "up"},
        {imlui::DockSpace::Side::Down, "down"},
    };
};

template <>
struct imlui::EnumNames<imlui::DockSpace::AreaStep> {
    static constexpr std::pair<imlui::DockSpace::AreaStep, std::string_view> values[] = {
        {imlui::DockSpace::AreaStep::Left, "left"}, {imlui::DockSpace::AreaStep::Right, "right"},
        {imlui::DockSpace::AreaStep::Up, "up"},     {imlui::DockSpace::AreaStep::Down, "down"},
        {imlui::DockSpace::AreaStep::Next, "next"}, {imlui::DockSpace::AreaStep::Previous, "previous"},
    };
};

template <>
struct imlui::EnumNames<imlui::DockSpace::TabStep> {
    static constexpr std::pair<imlui::DockSpace::TabStep, std::string_view> values[] = {
        {imlui::DockSpace::TabStep::Next, "next"},
        {imlui::DockSpace::TabStep::Previous, "previous"},
    };
};

module :private;

namespace imlui {
namespace {

ImGuiDir toDir(DockLayout::Split split) {
    switch (split) {
    case DockLayout::Split::Left: return ImGuiDir_Left;
    case DockLayout::Split::Right: return ImGuiDir_Right;
    case DockLayout::Split::Up: return ImGuiDir_Up;
    case DockLayout::Split::Down: return ImGuiDir_Down;
    case DockLayout::Split::None: break;
    }
    return ImGuiDir_None;
}

ImGuiDir toDir(DockSpace::Side side) {
    switch (side) {
    case DockSpace::Side::Left: return ImGuiDir_Left;
    case DockSpace::Side::Right: return ImGuiDir_Right;
    case DockSpace::Side::Up: return ImGuiDir_Up;
    case DockSpace::Side::Down: return ImGuiDir_Down;
    }
    return ImGuiDir_None;
}

bool contains(const ImGuiDockNode* node, const ImGuiDockNode* target) {
    if (!node || !target) return false;
    if (node == target) return true;
    return contains(node->ChildNodes[0], target) || contains(node->ChildNodes[1], target);
}

/// An area deeper than this isn't saved for Windows alone that a layout placed there and that never showed: they may be
/// gone for good, and a layout nested deeper than 32 can't be read again.
constexpr int maxPlacedDepth = 24;

int depthOf(const ImGuiDockNode* node) {
    int depth = 0;
    while ((node = node->ParentNode))
        ++depth;
    return depth;
}

void mixHash(std::uint64_t& hash, std::uint64_t value) { hash = (hash ^ value) * 0x100000001B3; } // FNV-1a's step

void hashTree(const ImGuiDockNode* node, std::uint64_t& hash) {
    mixHash(hash, node->ID);
    mixHash(hash, node->IsSplitNode() ? 1 : 2);
    for (const ImGuiDockNode* child : node->ChildNodes)
        if (child) hashTree(child, hash);
}

/// Writes what DockSpace::writeNode() reads of `node` and the nodes under it to `out` (layoutSignature()).
void signDockNode(const ImGuiDockNode* node, std::vector<std::uint64_t>& out) {
    out.push_back(node->ID);
    out.push_back(std::bit_cast<std::uint32_t>(node->Size.x));
    out.push_back(std::bit_cast<std::uint32_t>(node->Size.y));
    out.push_back(std::bit_cast<std::uint32_t>(node->SizeRef.x));
    out.push_back(std::bit_cast<std::uint32_t>(node->SizeRef.y));
    out.push_back(node->IsVisible);
    if (node->IsSplitNode()) {
        out.push_back(static_cast<std::uint64_t>(static_cast<std::int64_t>(node->SplitAxis) + 2));
        signDockNode(node->ChildNodes[0], out);
        signDockNode(node->ChildNodes[1], out);
        return;
    }
    out.push_back(0); // a leaf
    out.push_back(node->TabBar ? node->TabBar->SelectedTabId : node->SelectedTabId);
    const int tabs = node->TabBar ? node->TabBar->Tabs.Size : 0;
    out.push_back(static_cast<std::uint64_t>(tabs));
    for (int i = 0; i < tabs; ++i) {
        const ImGuiWindow* window = node->TabBar->Tabs[i].Window;
        out.push_back(window ? window->ID : 0u);
    }
}

/// The layoutName (else the title) of the named Window whose ImGui window is `window`, in this context ("": none).
std::string_view windowKey(const ImGuiWindow* window) {
    if (!window) return {};
    const std::uint64_t context = contextKey();
    for (const docking::NamedWindow& w : docking::namedWindows())
        if (w.context == context && w.window == window->ID) return w.key;
    return {};
}

/// Whether the Window whose ImGui window is `window` left its area for another since the last frame's DockSpace.
bool justLeft(ImGuiID window) {
    return std::ranges::any_of(docking::namedWindows(), [&](const docking::NamedWindow& w) {
        return w.window == window && w.left >= ImGui::GetFrameCount() - 1 && w.context == contextKey();
    });
}

/// The frames a Window that opens, closes or docks takes until its tab, and the selection, are what they stay.
constexpr int scriptFrames = 3;

/// Whether the user moves a border under `node`, holds a tab there (a press selects it), or has just closed a window
/// with its close button (it goes on the next frame).
bool userActs(const ImGuiDockNode* node) {
    if (!node) return false;
    if (node->WantCloseAll || node->WantCloseTabId) return true;
    const ImGuiContext& g = *ImGui::GetCurrentContext();
    if (node->IsSplitNode() && g.ActiveId && g.ActiveId == dock_chrome::splitterId(*node) &&
        (g.IO.MouseDelta.x != 0.0f || g.IO.MouseDelta.y != 0.0f))
        return true;
    if (node->TabBar && g.ActiveId && std::ranges::contains(node->TabBar->Tabs, g.ActiveId, &ImGuiTabItem::ID))
        return true;
    return userActs(node->ChildNodes[0]) || userActs(node->ChildNodes[1]);
}

/// The arrangement of the windows `left` alone (their areas, sides and order), as text to compare; takes them out of
/// `left` (a name may be there twice: a Window dropped and not collected yet has the one of its new one).
std::string outline(const DockLayout::Node& node, std::vector<std::string_view>& left) {
    if (!node.children.empty()) {
        const std::string first = outline(node.children[0], left);
        const std::string second = outline(node.children[1], left);
        if (first.empty() || second.empty()) return first + second;
        return std::format("({}{}|{})", static_cast<int>(node.split), first, second);
    }
    std::string out;
    for (const std::string& name : node.windows)
        if (std::erase(left, name)) appendLuaString(out, name);
    return out;
}

void appendNames(std::string& out, std::span<const std::pair<std::size_t, std::string_view>> windows) {
    out += "{ ";
    for (std::size_t i = 0; i < windows.size(); ++i) {
        if (i) out += ", ";
        appendLuaString(out, windows[i].second);
    }
    out += " }";
}

void collectAreas(const DockLayout::Node& node, std::vector<std::string>& out) {
    if (!node.area.empty()) out.push_back(node.area);
    for (const DockLayout::Node& child : node.children)
        collectAreas(child, out);
}

} // namespace

void DockSpace::declare(TypeBuilder<DockSpace>& type) {
    type.doc("A dock space: `Window`s dragged onto it dock there, as tabs or side by side, and "
             "`Window { dock = \"<area>\" }` docks one from the start. Needs `ApplicationWindow { docking = true }`.\n"
             "Natural size: fills the available width and the remaining height (an `ApplicationWindow { padding = 0 "
             "}` makes it the whole window).\n"
             "Windows docked in it show only while it renders: a hidden DockSpace hides them.\n"
             "The arrangement the user makes can be saved (`saveLayout`, `onLayoutChanged`) and loaded again "
             "(`loadLayout`): windows are named by their `layoutName`, else their `title`.");
    type.fillsWidth(); // an unset width fills
    type.property("name", &DockSpace::name, &DockSpace::setName)
        .doc("The name `Window { dock }` refers to (the central area), app-wide: two DockSpaces can't share it, nor "
             "an area name. `\"dockspace\"` by default.")
        .property("resizable", &DockSpace::resizable, &DockSpace::setResizable)
        .doc("The splitters between docked windows move (`true`).")
        .property("splittable", &DockSpace::splittable, &DockSpace::setSplittable)
        .doc("A window can be docked beside another, splitting the area, not only as a tab (`true`).")
        .property("autoHideTabBar", &DockSpace::autoHideTabBar, &DockSpace::setAutoHideTabBar)
        .doc("An area holding a single window shows no tab bar (`false`).")
        .property("persist", &DockSpace::persist, &DockSpace::setPersist)
        .doc("A `ui.storage` name (`\"layout.lua\"`): the arrangement is restored from it when the DockSpace is first "
             "built (instead of `layout`), saved to it whenever the user changes it (and after `loadLayout`), and "
             "`resetLayout()` deletes it. Needs `ApplicationWindow { app }`. A saved arrangement that can't be read or "
             "is malformed is logged and `layout` is built instead.")
        .method("resetLayout", &DockSpace::resetLayout)
        .doc("Builds `layout` again on the next frame, undocking every window, and docks the `Window`s that name an "
             "area of it again. With `persist`, deletes the saved arrangement, so the reset holds at the next start.")
        .method("saveLayout", &DockSpace::saveLayout)
        .doc("The current arrangement, in `layout`'s form: the splits and their ratios, each area's name and its "
             "`Window`s (by `layoutName`, else `title`) in tab order with the selected one, and the `floating` windows "
             "that name an area "
             "of it in `dock`. `nil` before the DockSpace first rendered.")
        .method("saveLayoutText", &DockSpace::saveLayoutText)
        .doc("`saveLayout()` as text (a Lua table constructor), to store; `loadLayout` reads it back.")
        .method("loadLayout", &DockSpace::loadLayout, {"layout"})
        .doc(
            "Builds `layout` (a table, or the text of `saveLayoutText()`) on the next frame instead of the `layout` "
            "prop, and docks the `Window`s it names where it says. A window it doesn't name docks at its `dock`; an "
            "area name of the `layout` prop it lacks is the central area; a window it names that doesn't exist is "
            "ignored. Returns `true`; a malformed layout changes nothing and returns `false` and why (a message naming "
            "where: `loadLayout.split must be ...`), without reporting it: a stored layout that no longer reads is "
            "the app's to handle (`if not ok then log.warn(why) end`).")
        .method("focusArea", &DockSpace::focusArea, {"to"})
        .doc("Gives the keyboard focus to the area on that side of the one that has it, or to the `\"next\"` or "
             "`\"previous\"` one, round the end; with the focus outside the DockSpace, to the area that had it last. "
             "Returns whether there was one. For a shortcut: `Shortcut { \"Alt+LeftArrow\", onActivated = "
             "function() dock:focusArea(\"left\") end }`.")
        .method("selectTab", &DockSpace::selectTab, {"to"})
        .doc("Shows the `\"next\"` or `\"previous\"` tab of the area that has the keyboard focus (or had it last), "
             "round "
             "the end, and focuses its window. Returns whether there was another.")
        .method("resizeArea", &DockSpace::resizeArea, {"side", "by"})
        .doc(
            "Moves the border on `side` of the area that has the keyboard focus (or had it last) outwards by `by` (dp, "
            "16); at the DockSpace's edge, its opposite border the same way. Returns whether it moved: not past the "
            "smallest size of an area, nor with `resizable = false`.")
        .method("moveWindow", &DockSpace::moveWindow, {"side"})
        .doc("Moves the window shown in the area that has the keyboard focus (or had it last). Out of an area with "
             "other tabs, it gets an area of its own on `side` of it (with `splittable`); one alone in its area joins "
             "the area on that side as a tab. Returns whether it moved.")
        .signal<DockLayoutText>("onLayoutChanged", {"layout"})
        .doc("The user changed the arrangement (moved a splitter, docked, undocked or moved a window, selected a "
             "tab): `layout` is `saveLayout()`'s. Told once the mouse button is up, not while dragging; not for a "
             "build (the first frame, `resetLayout`, `loadLayout`) nor for a resize of the DockSpace, nor for "
             "`Window`s the script adds, drops, opens, closes or docks elsewhere (`layout` has them).");
    type.rawProperty<DockLayout>("layout").doc(
        "The initial layout, built on the first frame (so again after a reload) and by `resetLayout()`: an "
        "area name, or `{ split = \"left\"|\"right\"|\"up\"|\"down\", ratio = 0.5, first, second }`, which splits "
        "the area in two: `first` on the `split` side, taking `ratio` of it, `second` the rest; each an area "
        "name or another split. An area may also be `{ area = \"name\", windows = { names }, selected = "
        "\"name\" }`: the `Window`s docked there as tabs. `Window { dock }` names an area.");
}

void DockSpace::render(Frame& frame) {
    const float w = frame.resolvedWidth();
    const float h = frame.resolvedHeight(std::max(frame.available().y, 1.0f));
    const ImVec2 size{std::max(w, 1.0f), std::max(h, 1.0f)};
    if (!docking::enabled()) {
        luaui::reportError("DockSpace: docking is off (ApplicationWindow { docking = true } turns it on)");
        ImGui::Dummy(size);
        return;
    }
    if (docking::publishedByAnother(m_name, this)) {
        // Another DockSpace's name (or one of its areas'): with the same name they would be one ImGui dock space,
        // submitted twice in a frame. The first stays, this one shows nothing.
        luaui::reportError(std::format("DockSpace: the name \"{}\" is used twice", m_name));
        ImGui::Dummy(size);
        return;
    }
    const ImGuiID space = docking::spaceId(m_name);
    imgui::repairDockRoots(); // a window that left an area earlier on this frame (imgui::repairDockRoots)
    if (!m_restored || m_forget) restore(frame.node().state());
    if (!m_saveHook.active()) m_saveHook = SaveHook{[this] { savePending(); }};
    if (!m_built || m_builtName != m_name) build(frame, space, size);
    ImGuiDockNodeFlags flags = ImGuiDockNodeFlags_None;
    if (!m_resizable) flags |= ImGuiDockNodeFlags_NoResize;
    if (!m_splittable) flags |= ImGuiDockNodeFlags_NoDockingSplit;
    if (m_autoHideTabBar) flags |= ImGuiDockNodeFlags_AutoHideTabBar;
    // The skin's dock look draws its areas (panes, tab bars, splitter handles) at the end of the frame
    // (imlui.features.docking.dock_chrome); ImGui's own drawing of them is transparent, so its gaps show what is under the DockSpace.
    dock_chrome::install();
    dock_chrome::pushHostStyle();
    {
        const dock_chrome::CellFit fit{space, size};
        ImGui::DockSpace(space, size, flags);
    }
    dock_chrome::popHostStyle();
    followAreas(space);
    if (m_settle > 0) {
        settleTabs();
        --m_settle;
    }
    settleFocus();

    const ImGuiDockNode* central = ImGui::DockBuilderGetCentralNode(space);
    if (!docking::publish(m_name, space, central ? central->ID : space, m_generation, this))
        luaui::reportError(std::format("DockSpace: the name \"{}\" is used twice", m_name));
    for (const auto& [name, node] : m_areas)
        if (!docking::publish(name, space, node, m_generation, this))
            luaui::reportError(std::format("DockSpace: the name \"{}\" is used twice", name));
    for (Place& p : m_placements) {
        docking::place(p.window, space, p.node, m_generation, this); // a window two DockSpaces place: the first's
        p.shown = shown(p);
    }
    trackChanges(frame.node().state(), size);
    if (m_settle > 0 || m_focusing > 0 || m_quiet > 0) requestFrame(); // each counts down
}

void DockSpace::destroyed() { docking::withdraw(this); }

void DockSpace::build(const Frame& frame, ImGuiID space, ImVec2 size) {
    const luaui::Node& n = frame.node();
    lua::State* state = n.state();
    const bool loaded = m_loaded.has_value();
    DockLayout layout;
    if (loaded) {
        layout = std::move(*m_loaded);
        m_loaded.reset();
    } else {
        n.push("layout");
        layout = readDockLayout(state, -1, "layout");
        lua::pop(state, 1);
        for (const std::string& e : layout.errors)
            luaui::reportError("DockSpace: " + e);
    }
    m_built = true;
    m_builtName = m_name;
    m_generation = docking::nextGeneration();
    m_builtFrame = ImGui::GetFrameCount();
    docking::claimSpace(this, space);
    m_areas.clear();
    m_placements.clear();
    m_tabs.clear();
    m_leaves.clear();
    m_leavesHash = 0;
    // A new node (the old one and its splits removed, its windows undocked), the layout's size, then the splits.
    docking::undockClosed(space);
    ImGui::DockBuilderAddNode(space, ImGuiDockNodeFlags_DockSpace);
    ImGui::DockBuilderSetNodeSize(space, size);
    buildNode(layout.root, space);
    for (const std::string& key : layout.floating)
        m_placements.push_back({.window = key});
    if (loaded) {
        // The `layout` prop's areas the loaded layout lacks (the user merged them away, or the app added them since):
        // the central area, so a Window docking there doesn't float.
        n.push("layout");
        const DockLayout declared = readDockLayout(state, -1, "layout");
        lua::pop(state, 1);
        std::vector<std::string> declaredAreas;
        collectAreas(declared.root, declaredAreas);
        for (std::string& name : declaredAreas)
            if (name != m_name && !names(name)) m_areas.emplace_back(std::move(name), 0);
    }
    ImGui::DockBuilderFinish(space);
    // The windows dock on this frame and their tabs appear on the next: ordered then (and once more, for late comers).
    m_settle = m_tabs.empty() ? 0 : 3;
    m_quiet = 3;
}

void DockSpace::buildNode(const DockLayout::Node& node, ImGuiID id) {
    if (node.split != DockLayout::Split::None && node.children.size() == 2) {
        ImGuiID first = 0, second = 0;
        ImGui::DockBuilderSplitNode(id, toDir(node.split), static_cast<float>(node.ratio), &first, &second);
        buildNode(node.children[0], first);
        buildNode(node.children[1], second);
        return;
    }
    if (!node.area.empty()) {
        // A name twice in the layout, or the DockSpace's own (its central area's): the first stays, this area has none.
        if (names(node.area))
            luaui::reportError(std::format("DockSpace: the name \"{}\" is used twice", node.area));
        else
            m_areas.emplace_back(node.area, id);
    }
    for (const std::string& key : node.windows)
        m_placements.push_back({.window = key, .node = id});
    if (!node.windows.empty() || !node.selected.empty())
        m_tabs.push_back(Tabs{.node = id, .windows = node.windows, .selected = node.selected});
}

void DockSpace::followAreas(ImGuiID space) {
    const ImGuiDockNode* root = ImGui::DockBuilderGetNode(space);
    if (!root) return;
    const auto& windows = ImGui::GetCurrentContext()->Windows;
    std::uint64_t hash = 0;
    hashTree(root, hash);
    for (const ImGuiWindow* w : windows) {
        if (!w->DockId) continue;
        mixHash(hash, w->ID);
        mixHash(hash, w->DockId);
        mixHash(hash, w->DockNode != nullptr);
    }
    if (hash == m_leavesHash) return;
    m_leavesHash = hash;

    struct Move {
        ImGuiID from = 0, to = 0;
        std::size_t rank = std::numeric_limits<std::size_t>::max(); ///< the lowest one's name is `to`'s
    };
    std::vector<Move> moves;
    const ImGuiDockNode* central = ImGui::DockBuilderGetCentralNode(space);
    const ImGuiID fallback = central ? central->ID : space;
    for (const Leaf& leaf : m_leaves) {
        // The node itself, now split, or the nearest one it was a part of that is still there, which took it in.
        const ImGuiDockNode* at = ImGui::DockBuilderGetNode(leaf.node);
        for (auto above = leaf.above.begin(); !contains(root, at); ++above) // the last one is the root
            at = ImGui::DockBuilderGetNode(*above);
        if (at->ID == leaf.node && at->IsLeafNode()) {
            moves.push_back({leaf.node, leaf.node, 0});
            continue;
        }
        Move move{.from = leaf.node};
        const auto offer = [&](ImGuiID node, std::size_t rank) {
            if (rank < move.rank) move = {leaf.node, node, rank};
        };
        constexpr std::size_t last = std::numeric_limits<std::size_t>::max() - 1;
        if (leaf.central) offer(fallback, 0);
        if (leaf.windows.empty() && at->IsLeafNode()) offer(at->ID, last);
        for (const ImGuiID id : leaf.windows) {
            const ImGuiWindow* w = ImGui::FindWindowByID(id);
            if (!w || id == m_moved || justLeft(id)) continue;
            // Where its windows are. The ones an area took in come after its own.
            if (contains(at, w->DockNode)) {
                const auto& there = w->DockNode->Windows;
                offer(w->DockNode->ID, 1 + static_cast<std::size_t>(std::ranges::find(there, w) - there.begin()));
            } else if (!w->DockNode && w->DockId == leaf.node && at->IsLeafNode()) {
                offer(at->ID, last);
            }
        }
        for (const ImGuiID id : leaf.windows)
            if (ImGuiWindow* w = ImGui::FindWindowByID(id); w && !w->DockNode && w->DockId == leaf.node)
                w->DockId = move.to ? move.to : fallback;
        moves.push_back(move);
    }
    m_moved = 0;
    const auto follow = [&](ImGuiID& node, bool name) {
        const auto move = std::ranges::find(moves, node, &Move::from);
        if (!node || move == moves.end()) return;
        const bool taken = name && std::ranges::any_of(moves, [&](const Move& other) {
                               return other.to == move->to && other.rank < move->rank;
                           });
        node = taken ? 0 : move->to; // 0: an area the user emptied, whose name is the central area's
        if (!node && !name) node = fallback;
    };
    for (auto& [name, node] : m_areas)
        follow(node, true);
    for (Place& p : m_placements)
        follow(p.node, false);
    for (Tabs& t : m_tabs)
        follow(t.node, false);

    m_leaves.clear();
    const auto collect = [&](this const auto& self, const ImGuiDockNode* node) -> void {
        if (node->IsSplitNode()) {
            self(node->ChildNodes[0]);
            self(node->ChildNodes[1]);
            return;
        }
        Leaf& leaf = m_leaves.emplace_back();
        leaf.node = node->ID;
        leaf.central = node->IsCentralNode();
        for (const ImGuiDockNode* above = node->ParentNode; above; above = above->ParentNode)
            leaf.above.push_back(above->ID);
        for (const ImGuiWindow* w : windows)
            if (w->DockId == node->ID) leaf.windows.push_back(w->ID);
    };
    collect(root);
}

void DockSpace::settleTabs() {
    const ImGuiContext* context = ImGui::GetCurrentContext();
    for (const Tabs& t : m_tabs) {
        ImGuiDockNode* node = ImGui::DockBuilderGetNode(t.node);
        if (!node || !node->TabBar) continue;
        ImGuiTabBar* bar = node->TabBar;
        const auto rank = [&](const ImGuiTabItem& tab) {
            const std::string_view key = windowKey(tab.Window);
            const auto it = std::ranges::find(t.windows, key);
            return key.empty() ? t.windows.size() : static_cast<std::size_t>(it - t.windows.begin());
        };
        std::stable_sort(bar->Tabs.begin(), bar->Tabs.end(),
                         [&](const ImGuiTabItem& a, const ImGuiTabItem& b) { return rank(a) < rank(b); });
        if (t.selected.empty()) continue;
        for (const ImGuiTabItem& tab : bar->Tabs) {
            if (!tab.Window || windowKey(tab.Window) != t.selected) continue;
            bar->SelectedTabId = bar->NextSelectedTabId = node->SelectedTabId = tab.ID;
            // ImGui selects the focused window's tab, and the window that appeared last has the focus.
            const ImGuiWindow* focused = context->NavWindow ? context->NavWindow->RootWindow : nullptr;
            if (focused && focused != tab.Window && focused->DockNode == node) ImGui::FocusWindow(tab.Window);
            break;
        }
    }
}

std::string_view DockSpace::areaName(ImGuiID node) const {
    for (const auto& [name, id] : m_areas)
        if (id == node) return name;
    return {};
}

bool DockSpace::names(std::string_view name) const {
    return name == m_name || std::ranges::find(m_areas, name, &std::pair<std::string, ImGuiID>::first) != m_areas.end();
}

bool DockSpace::shown(const Place& place) const {
    return place.shown || std::ranges::any_of(docking::namedWindows(), [&](const docking::NamedWindow& w) {
               return w.frame >= m_builtFrame && w.key == place.window && w.context == contextKey();
           });
}

std::optional<ImGuiID> DockSpace::nodeOf(const docking::NamedWindow& w, const ImGuiDockNode* central) const {
    if (w.frame >= m_builtFrame) {
        const ImGuiWindow* window = ImGui::FindWindowByID(w.window);
        return window ? std::optional{window->DockId} : std::nullopt;
    }
    if (!names(w.dock) || std::ranges::contains(m_placements, w.key, &Place::window)) return std::nullopt;
    const auto area = std::ranges::find(m_areas, w.dock, &std::pair<std::string, ImGuiID>::first);
    if (area != m_areas.end() && area->second) return area->second;
    return central ? std::optional{central->ID} : std::nullopt;
}

bool DockSpace::writeLayout(std::string& out) const {
    if (!m_built || !docking::enabled()) return false;
    const ImGuiID space = docking::spaceId(m_builtName);
    const ImGuiDockNode* root = ImGui::DockBuilderGetNode(space);
    if (!root) return false;
    writeNode(root, ImGui::DockBuilderGetCentralNode(space), {}, true, out);
    return true;
}

bool DockSpace::layoutSignature(std::vector<std::uint64_t>& out) const {
    if (!m_built || !docking::enabled()) return false;
    const ImGuiID space = docking::spaceId(m_builtName);
    const ImGuiDockNode* root = ImGui::DockBuilderGetNode(space);
    if (!root) return false;
    const auto text = [&](std::string_view s) { out.push_back(std::hash<std::string_view>{}(s)); };
    const ImGuiDockNode* central = ImGui::DockBuilderGetCentralNode(space);
    out.push_back(central ? central->ID : 0);
    out.push_back(std::bit_cast<std::uint32_t>(dock_chrome::gap()));
    text(m_name);
    out.push_back(m_areas.size());
    for (const auto& [name, id] : m_areas) {
        text(name);
        out.push_back(id);
    }
    for (const Place& p : m_placements)
        out.push_back(p.shown);
    signDockNode(root, out);
    const std::uint64_t context = contextKey();
    for (const docking::NamedWindow& w : docking::namedWindows()) {
        if (w.context != context) continue;
        out.push_back(w.window);
        text(w.key);
        text(w.dock);
        out.push_back(w.frame >= m_builtFrame);
        const ImGuiWindow* window = ImGui::FindWindowByID(w.window);
        out.push_back(window != nullptr);
        if (!window) continue;
        out.push_back(window->DockId);
        out.push_back(static_cast<std::uint64_t>(static_cast<std::int64_t>(window->DockOrder)));
        out.push_back(window->TabId);
    }
    return true;
}

bool DockSpace::isLeftover(const ImGuiDockNode* node, const ImGuiDockNode* central) const {
    if (node == central || node->Windows.Size > 0 || !areaName(node->ID).empty()) return false;
    if (node->IsSplitNode())
        return isLeftover(node->ChildNodes[0], central) && isLeftover(node->ChildNodes[1], central);
    const std::uint64_t context = contextKey();
    return std::ranges::none_of(
               docking::namedWindows(),
               [&](const docking::NamedWindow& w) { return w.context == context && nodeOf(w, central) == node->ID; }) &&
           (depthOf(node) > maxPlacedDepth ||
            std::ranges::none_of(m_placements, [&](const Place& p) { return p.node == node->ID && !shown(p); }));
}

void DockSpace::writeNode(const ImGuiDockNode* node, const ImGuiDockNode* central, std::string_view inherited,
                          bool root, std::string& out) const {
    std::string_view area = areaName(node->ID);
    if (area.empty()) area = inherited;
    std::string_view sep = " ";
    if (node->IsSplitNode()) {
        // ImGui keeps an area whose windows closed, also when they are gone for good: the other one alone, then.
        for (const int i : {0, 1})
            if (isLeftover(node->ChildNodes[i], central))
                return writeNode(node->ChildNodes[1 - i], central, area, root, out);
        // Written so the central node is always in `second` (DockBuilderSplitNode gives it the part opposite the
        // split side): a split towards the side of the child that doesn't hold it, at that child's share.
        const ImGuiDockNode* c0 = node->ChildNodes[0];
        const ImGuiDockNode* c1 = node->ChildNodes[1];
        const bool centralFirst = contains(c0, central);
        const ImGuiDockNode* first = centralFirst ? c1 : c0;
        const ImGuiDockNode* second = centralFirst ? c0 : c1;
        const bool x = node->SplitAxis == ImGuiAxis_X;
        const std::string_view split = x ? (centralFirst ? "right" : "left") : (centralFirst ? "down" : "up");
        const auto along = [&](const ImVec2& size) { return x ? size.x : size.y; };
        float avail = along(node->Size) - dock_chrome::gap();
        float part = along(first->Size);
        if (!first->IsVisible || !second->IsVisible) {
            // One hidden (its windows are closed): the other has the whole size now. As ImGui shares it once both show:
            // the central side takes what the first leaves, else both by their SizeRef.
            part = along(first->SizeRef);
            if (!contains(second, central)) avail = part + along(second->SizeRef);
        }
        const double ratio = avail > 0.0f ? std::clamp(static_cast<double>(part / avail), 0.01, 0.99) : 0.5;
        out += "{ split = ";
        appendLuaString(out, split);
        out += ", ratio = ";
        appendDockRatio(out, ratio);
        out += ", ";
        writeNode(first, central, {}, false, out);
        out += ", ";
        writeNode(second, central, area, false, out); // a named area the user split: its name stays with the rest
        sep = ", ";
    } else {
        // The named Windows docked here (also closed ones: they keep their dock node), in tab order.
        const std::uint64_t context = contextKey();
        const ImGuiID selectedTab = node->TabBar ? node->TabBar->SelectedTabId : node->SelectedTabId;
        std::string_view selected;
        m_scratch.clear();
        for (const docking::NamedWindow& w : docking::namedWindows()) {
            if (w.context != context || nodeOf(w, central) != node->ID) continue;
            const ImGuiWindow* window = ImGui::FindWindowByID(w.window);
            if (!window) continue;
            auto rank = static_cast<std::size_t>(window->DockOrder < 0 ? 0x8000 : window->DockOrder) + 0x10000;
            if (node->TabBar)
                for (int i = 0; i < node->TabBar->Tabs.Size; ++i)
                    if (node->TabBar->Tabs[i].Window == window) rank = static_cast<std::size_t>(i);
            m_scratch.emplace_back(rank, w.key);
            if (window->TabId == selectedTab) selected = w.key;
        }
        for (const Place& p : m_placements) // not shown yet: where the layout puts them
            if (p.node == node->ID && !shown(p)) m_scratch.emplace_back(0x20000, p.window);
        std::ranges::stable_sort(m_scratch, {}, &std::pair<std::size_t, std::string_view>::first);
        if (!root && m_scratch.empty() && !area.empty()) {
            appendLuaString(out, area);
            return;
        }
        out += '{';
        if (!area.empty()) {
            out += std::exchange(sep, ", ");
            out += "area = ";
            appendLuaString(out, area);
        }
        if (!m_scratch.empty()) {
            out += std::exchange(sep, ", ");
            out += "windows = ";
            appendNames(out, m_scratch);
        }
        if (!selected.empty()) {
            out += std::exchange(sep, ", ");
            out += "selected = ";
            appendLuaString(out, selected);
        }
    }
    if (root) {
        // The floating Windows that would dock here: left floating when the layout is loaded.
        const std::uint64_t context = contextKey();
        m_scratch.clear();
        for (const docking::NamedWindow& w : docking::namedWindows()) {
            if (w.context != context || w.dock.empty() || !names(w.dock)) continue;
            if (nodeOf(w, central) == 0u) m_scratch.emplace_back(0, w.key);
        }
        for (const Place& p : m_placements)
            if (p.node == 0 && !shown(p)) m_scratch.emplace_back(0, p.window);
        if (!m_scratch.empty()) {
            out += std::exchange(sep, ", ");
            out += "floating = ";
            appendNames(out, m_scratch);
        }
    }
    out += sep == " " ? "}" : " }";
}

bool DockSpace::followScript() {
    const int frame = ImGui::GetFrameCount();
    const std::uint64_t context = contextKey();
    // The Windows that are there from the first build settle with it (m_quiet).
    const int changed = m_known.empty() && m_quiet > 1 ? frame - scriptFrames : frame;
    for (const docking::NamedWindow& w : docking::namedWindows()) {
        if (w.context != context) continue;
        const ImGuiWindow* window = ImGui::FindWindowByID(w.window);
        const bool shown = w.frame >= frame - 1; // its Window renders after this
        const bool dockable = !window || (window->Flags & ImGuiWindowFlags_NoDocking) == 0;
        auto known = std::ranges::find(m_known, w.owner, [](const Known& k) { return k.window.owner; });
        if (known == m_known.end()) known = m_known.insert(known, Known{});
        const docking::NamedWindow& was = known->window;
        if (was.owner != w.owner || was.window != w.window || was.key != w.key || was.dock != w.dock ||
            known->shown != shown || known->dockable != dockable) {
            *known = {.window = w, .shown = shown, .dockable = dockable, .changed = changed};
            m_scriptFrame = changed;
        }
        known->seen = frame;
    }
    if (std::erase_if(m_known, [&](const Known& k) { return k.seen != frame; })) m_scriptFrame = frame;
    return frame - m_scriptFrame < scriptFrames;
}

bool DockSpace::onlyTheScripts(lua::State* state) const {
    const int frame = ImGui::GetFrameCount();
    if (frame - m_userFrame < scriptFrames) return false;
    std::vector<std::string_view> kept;
    for (const Known& k : m_known)
        if (k.shown && frame - k.changed >= scriptFrames) kept.push_back(k.window.key);
    const auto read = [&](std::string_view text) {
        const DockLayout layout = readDockLayoutText(state, text, "layout");
        std::vector<std::string_view> left = kept;
        std::string out = outline(layout.root, left);
        for (const std::string& name : layout.floating)
            if (std::erase(left, name)) appendLuaString(out, name);
        return out;
    };
    return read(m_lastText) == read(m_text);
}

void DockSpace::trackChanges(lua::State* state, ImVec2 size) {
    const bool script = followScript();
    if (script) requestFrame();
    if (userActs(ImGui::DockBuilderGetNode(docking::spaceId(m_builtName)))) m_userFrame = ImGui::GetFrameCount();
    m_signature.clear();
    if (!layoutSignature(m_signature)) {
        m_textSignature.clear();
        return;
    }
    if (m_signature != m_textSignature) {
        m_text.clear();
        if (!writeLayout(m_text)) {
            m_textSignature.clear();
            return;
        }
        std::swap(m_signature, m_textSignature);
    }
    if (size.x != m_lastSize.x || size.y != m_lastSize.y) m_quiet = std::max(m_quiet, 2);
    m_lastSize = size;
    if (m_quiet > 0 || m_settle > 0) {
        // A build, or a resize (the ratios follow the size): not the user's change, the new arrangement to compare to.
        m_quiet = std::max(m_quiet - 1, 0);
        m_lastText = m_text;
        m_pending = false;
        // A layout the script loaded is the arrangement now: saved once it settled, as the user's changes are.
        if (m_quiet == 0 && m_settle == 0 && std::exchange(m_saveAfterBuild, false)) persistText(m_text);
        return;
    }
    if (m_text == m_lastText) {
        m_pending = false;
        return;
    }
    if (script && !m_pending && onlyTheScripts(state)) {
        m_lastText = m_text;
        return;
    }
    // Mid-drag (a splitter, a window being docked): told at the drag's end.
    m_pending = ImGui::IsMouseDown(ImGuiMouseButton_Left);
    if (m_pending) return;
    m_lastText = m_text;
    persistText(m_text); // before the signal: a handler may change the arrangement or the element
    emit("onLayoutChanged", DockLayoutText{m_text});
}

void DockSpace::restore(lua::State* state) {
    if (!m_restored) m_storage = luaui::storageOf(state);
    m_restored = true;
    Storage* storage = persistStorage();
    if (!storage) {
        m_forget = false;
        return;
    }
    if (std::exchange(m_forget, false)) {
        if (const std::string error = storage->remove(m_persist); !error.empty())
            log::warn("DockSpace: can't delete the saved layout \"{}\": {}", m_persist, error);
        return;
    }
    if (m_loaded) return; // loadLayout() before the first frame wins
    std::string error;
    const std::optional<std::string> text = storage->read(m_persist, &error);
    if (!text) {
        if (!error.empty())
            log::warn("DockSpace: can't read the saved layout \"{}\" ({}): building `layout`", m_persist, error);
        return;
    }
    // The app's own file, not the script: whatever is wrong with it (an older version's, a cut-short one, edited by
    // hand) is a warning, and the declared layout is built.
    DockLayout layout = readDockLayoutText(state, *text, m_persist);
    if (!layout.errors.empty()) {
        log::warn("DockSpace: the saved layout \"{}\" is malformed ({}): building `layout`", m_persist,
                  layout.errors.front());
        return;
    }
    m_loaded = std::move(layout);
}

Storage* DockSpace::persistStorage() {
    if (m_persist.empty()) return nullptr;
    std::string problem = m_storage ? m_storage->problem(m_persist) : std::string{"this host has no ui.storage"};
    if (problem.empty()) {
        m_persistProblem.clear();
        return m_storage;
    }
    if (problem != m_persistProblem)
        luaui::reportError(std::format("DockSpace: persist = \"{}\": {}", m_persist, problem));
    m_persistProblem = std::move(problem);
    return nullptr;
}

void DockSpace::persistText(std::string_view text) {
    Storage* storage = persistStorage();
    if (!storage) return;
    if (const std::string error = storage->write(m_persist, text); !error.empty())
        log::warn("DockSpace: can't save the layout to \"{}\": {}", m_persist, error);
}

void DockSpace::savePending() {
    if (!m_restored || m_persist.empty()) return;
    if (std::exchange(m_forget, false)) {
        if (Storage* storage = persistStorage())
            if (const std::string error = storage->remove(m_persist); !error.empty())
                log::warn("DockSpace: can't delete the saved layout \"{}\": {}", m_persist, error);
        return;
    }
    if (m_loaded) return; // a layout loaded and not built yet: what is there now isn't it
    std::string text;
    if (!writeLayout(text)) return;
    // A user's change not told yet (a drag in progress): saved, and still told (and saved again) when it ends.
    if (!m_pending && !std::exchange(m_saveAfterBuild, false)) return;
    persistText(text);
}

std::optional<DockLayoutText> DockSpace::saveLayout() const {
    std::string text;
    if (!writeLayout(text)) return std::nullopt;
    return DockLayoutText{std::move(text)};
}

std::optional<std::string> DockSpace::saveLayoutText() const {
    std::string text;
    if (!writeLayout(text)) return std::nullopt;
    return text;
}

Results<bool, std::optional<std::string>> DockSpace::loadLayout(DockLayout layout) {
    if (!layout.errors.empty()) {
        // Not reported: the caller gets the reason and decides (a stale saved layout is expected, not a script error).
        std::string why;
        for (const std::string& e : layout.errors)
            why += (why.empty() ? "" : "; ") + e;
        return {{false, std::move(why)}};
    }
    m_loaded = std::move(layout);
    m_built = false;
    m_saveAfterBuild = true;
    requestFrame();
    return {{true, std::nullopt}};
}

bool DockSpace::focusArea(AreaStep to) {
    if (!m_built || !docking::enabled()) return false;
    const ImGuiID space = docking::spaceId(m_builtName);
    ImGuiDockNode* area = docking::focusedArea(space);
    if (!area) return false;
    if (docking::hasFocus(space)) switch (to) {
        case AreaStep::Left: area = docking::neighbour(space, *area, ImGuiDir_Left, true); break;
        case AreaStep::Right: area = docking::neighbour(space, *area, ImGuiDir_Right, true); break;
        case AreaStep::Up: area = docking::neighbour(space, *area, ImGuiDir_Up, true); break;
        case AreaStep::Down: area = docking::neighbour(space, *area, ImGuiDir_Down, true); break;
        case AreaStep::Next: area = docking::following(space, *area, 1); break;
        case AreaStep::Previous: area = docking::following(space, *area, -1); break;
        }
    if (!area) return false;
    focus(docking::shownWindow(*area));
    return true;
}

bool DockSpace::selectTab(TabStep to) {
    if (!m_built || !docking::enabled()) return false;
    const ImGuiDockNode* area = docking::focusedArea(docking::spaceId(m_builtName));
    ImGuiWindow* window = area ? docking::followingTab(*area, to == TabStep::Next ? 1 : -1) : nullptr;
    if (!window) return false;
    area->TabBar->NextSelectedTabId = window->TabId;
    m_userFrame = ImGui::GetFrameCount();
    focus(window);
    return true;
}

bool DockSpace::resizeArea(Side side, std::optional<double> by) {
    if (!m_built || !m_resizable || !docking::enabled()) return false;
    ImGuiDockNode* area = docking::focusedArea(docking::spaceId(m_builtName));
    if (!area || !docking::moveBorder(*area, toDir(side), dp(static_cast<float>(by.value_or(16.0))))) return false;
    m_userFrame = ImGui::GetFrameCount();
    requestFrame();
    return true;
}

bool DockSpace::moveWindow(Side side) {
    if (!m_built || !docking::enabled()) return false;
    const ImGuiID space = docking::spaceId(m_builtName);
    const ImGuiDockNode* area = docking::focusedArea(space);
    ImGuiWindow* window = area ? docking::shownWindow(*area) : nullptr;
    if (!window) return false;
    if (m_splittable && area->Windows.Size > 1) {
        dock_chrome::moveWindow(window->ID, area->ID, toDir(side));
    } else {
        const ImGuiDockNode* target = docking::neighbour(space, *area, toDir(side), false);
        if (!target) return false;
        dock_chrome::moveWindow(window->ID, target->ID, ImGuiDir_None);
    }
    m_moved = window->ID;
    focus(window);
    return true;
}

void DockSpace::focus(ImGuiWindow* window) {
    if (!window) return;
    ImGui::FocusWindow(window, ImGuiFocusRequestFlags_RestoreFocusedChild);
    ImGui::SetNavCursorVisible(true);
    m_focused = window->ID;
    m_focusing = 4;
    requestFrame();
}

void DockSpace::settleFocus() {
    if (m_focusing == 0) return;
    const ImGuiContext& g = *ImGui::GetCurrentContext();
    if (!g.NavWindow || g.NavWindow->RootWindow->ID != m_focused || g.NavId != 0) { // there, or taken elsewhere
        m_focusing = 0;
        return;
    }
    --m_focusing;
    if (!g.NavAnyRequest) ImGui::NavInitWindow(g.NavWindow, true);
}

const std::string& DockSpace::name() const { return m_name; }
void DockSpace::setName(std::string name) { m_name = name.empty() ? std::string{"dockspace"} : std::move(name); }
bool DockSpace::resizable() const { return m_resizable; }
void DockSpace::setResizable(bool resizable) { m_resizable = resizable; }
bool DockSpace::splittable() const { return m_splittable; }
void DockSpace::setSplittable(bool splittable) { m_splittable = splittable; }
bool DockSpace::autoHideTabBar() const { return m_autoHideTabBar; }
void DockSpace::setAutoHideTabBar(bool autoHideTabBar) { m_autoHideTabBar = autoHideTabBar; }
const std::string& DockSpace::persist() const { return m_persist; }
void DockSpace::setPersist(std::string persist) { m_persist = std::move(persist); }
void DockSpace::resetLayout() {
    m_built = false;
    m_loaded.reset();
    m_saveAfterBuild = false;
    requestFrame();
    // The saved arrangement goes too, so the reset holds at the next start: deleted on the next frame, where the
    // storage is known (restore()).
    m_forget = !m_persist.empty();
}
const std::vector<std::pair<std::string, ImGuiID>>& DockSpace::areas() const { return m_areas; }

} // namespace imlui
