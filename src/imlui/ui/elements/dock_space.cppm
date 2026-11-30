// DockSpace: an area that Windows dock into (ImGui's dock space), with an optional initial split layout, which it can
// save (the user's arrangement, as data) and load again.
export module imlui.ui.elements.dock_space;

import std;
import lua;

import imgui;
import imlui.lua.errors;
import imlui.lua.node;
import imlui.types.element;
import imlui.types.frame;
import imlui.types.results;
import imlui.types.type_builder;
import imlui.ui.dock_layout;
import imlui.ui.docking;

export namespace imlui {

/// A dock space: Windows dragged onto it dock there, as tabs or side by side, and `Window { dock = ... }` docks one
/// from the start. Needs `ApplicationWindow { docking = true }`.
///
/// Props:   name = "dockspace" (what Windows dock to; app-wide), resizable = true (the splitters move),
///          splittable = true (a window can be docked beside another, not only as a tab), autoHideTabBar = false
/// Raw:     layout (the initial split: an area name, an area { area, windows, selected }, or
///          { split = "left"|"right"|"up"|"down", ratio = 0.5, a, b }; DockLayout), width (size, default fill),
///          height (size, default: the remaining height)
/// Methods: resetLayout() (builds the layout again on the next frame, and docks the Windows that name an area anew),
///          saveLayout() (the current arrangement as a layout table), saveLayoutText() (the same as text),
///          loadLayout(layout) (builds a saved layout on the next frame; a malformed one changes nothing and returns
///          false and why, unreported: the `layout` prop's errors are reported)
/// Signals: onLayoutChanged(self, layout) (the user changed the arrangement; at the end of a drag)
///
/// The layout is built on the first frame the element renders (so again after a reload), and by resetLayout().
/// Its area names, and `name` itself (the central area), are what `Window { dock }` names. A layout may also put
/// Windows (by layoutName, else title) into its areas as tabs, and leave some floating: a saved layout does.
class DockSpace final : public Element {
public:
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

    /// Builds the layout again on the next frame.
    void resetLayout();
    /// The current arrangement in `layout`'s form; nullopt before the dock space first rendered.
    [[nodiscard]] std::optional<DockLayoutText> saveLayout() const;
    /// The same as text (a Lua table constructor that loadLayout reads back).
    [[nodiscard]] std::optional<std::string> saveLayoutText() const;
    /// Builds `layout` (a saved one) on the next frame instead of the `layout` prop: true. A layout with errors changes
    /// nothing and isn't reported (a stored layout gone stale is the caller's to handle): false and its errors, joined
    /// by "; ".
    Results<bool, std::optional<std::string>> loadLayout(DockLayout layout);

    /// The areas of the layout built last (name, dock node), `name`'s not included.
    [[nodiscard]] const std::vector<std::pair<std::string, ImGuiID>>& areas() const;

private:
    /// The tabs a layout puts into an area: ordered and selected on the frames after the build (settleTabs).
    struct Tabs {
        ImGuiID node = 0;
        std::vector<std::string> windows;
        std::string selected;
    };

    void build(const Frame& frame, ImGuiID space, ImVec2 size);
    void buildNode(const DockLayout::Node& node, ImGuiID id);
    /// Orders the tabs of the areas the last build filled and selects the selected ones.
    void settleTabs();
    /// Writes the current arrangement's text form to `out`. False (nothing written) before the dock space exists.
    bool writeLayout(std::string& out) const;
    void writeNode(const ImGuiDockNode* node, const ImGuiDockNode* central, std::string_view inherited, bool root,
                   std::string& out) const;
    /// The area name the last build gave `node` ("": none).
    [[nodiscard]] std::string_view areaName(ImGuiID node) const;
    /// Whether `name` is this DockSpace's name or one of its areas'.
    [[nodiscard]] bool names(std::string_view name) const;
    /// Emits onLayoutChanged when the arrangement changed since it was last told (not while a mouse button is down,
    /// nor for a build or a resize of the dock space).
    void trackChanges(ImVec2 size);

    std::string m_name{"dockspace"};
    bool m_resizable = true;
    bool m_splittable = true;
    bool m_autoHideTabBar = false;
    bool m_built = false;
    std::string m_builtName; ///< the name the layout was built for: a new name builds it again
    std::uint64_t m_generation = 0;
    std::vector<std::pair<std::string, ImGuiID>> m_areas;
    std::optional<DockLayout> m_loaded;                        ///< loadLayout's, built on the next frame
    std::vector<std::pair<std::string, ImGuiID>> m_placements; ///< Window layoutName or title, dock node (0: floating)
    std::vector<Tabs> m_tabs;
    int m_settle = 0; ///< frames left to settle the tabs after a build
    int m_quiet = 0;  ///< frames left whose changes aren't the user's (a build, a resize)
    ImVec2 m_lastSize{};
    std::string m_text;     ///< this frame's arrangement (text form), a buffer reused
    std::string m_lastText; ///< the arrangement last told (onLayoutChanged) or settled
    mutable std::vector<std::pair<std::size_t, const docking::NamedWindow*>> m_scratch; ///< writeNode's windows
};

} // namespace imlui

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

bool contains(const ImGuiDockNode* node, const ImGuiDockNode* target) {
    if (!node || !target) return false;
    if (node == target) return true;
    return contains(node->ChildNodes[0], target) || contains(node->ChildNodes[1], target);
}

/// The layoutName (else the title) of the named Window whose ImGui window is `window`, in this context ("": none).
std::string_view windowKey(const ImGuiWindow* window) {
    if (!window) return {};
    const ImGuiContext* context = ImGui::GetCurrentContext();
    for (const docking::NamedWindow& w : docking::namedWindows())
        if (w.context == context && w.window == window->ID) return w.key;
    return {};
}

void appendNames(std::string& out, std::span<const std::pair<std::size_t, const docking::NamedWindow*>> windows) {
    out += "{ ";
    for (std::size_t i = 0; i < windows.size(); ++i) {
        if (i) out += ", ";
        appendLuaString(out, windows[i].second->key);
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
        .method("resetLayout", &DockSpace::resetLayout)
        .doc("Builds `layout` again on the next frame, undocking every window, and docks the `Window`s that name an "
             "area of it again.")
        .method("saveLayout", &DockSpace::saveLayout)
        .doc("The current arrangement, in `layout`'s form: the splits and their ratios, each area's name and its "
             "`Window`s (by `layoutName`, else `title`) in tab order with the selected one, and the `floating` windows "
             "that name an area "
             "of it in `dock`. `nil` before the DockSpace first rendered.")
        .method("saveLayoutText", &DockSpace::saveLayoutText)
        .doc("`saveLayout()` as text (a Lua table constructor), to store; `loadLayout` reads it back.")
        .method("loadLayout", &DockSpace::loadLayout, {"layout"})
        .doc("Builds `layout` (a table, or the text of `saveLayoutText()`) on the next frame instead of the `layout` "
             "prop, and docks the `Window`s it names where it says. A window it doesn't name docks at its `dock`; an "
             "area name of the `layout` prop it lacks is the central area; a window it names that doesn't exist is "
             "ignored. Returns `true`; a malformed layout changes nothing and returns `false` and why (a message naming "
             "where: `loadLayout.split must be ...`), without reporting it: a stored layout that no longer reads is "
             "the app's to handle (`if not ok then log.warn(why) end`).")
        .signal<DockLayoutText>("onLayoutChanged", {"layout"})
        .doc("The user changed the arrangement (moved a splitter, docked, undocked or moved a window, selected a "
             "tab): `layout` is `saveLayout()`'s. Told once the mouse button is up, not while dragging; not for a "
             "build (the first frame, `resetLayout`, `loadLayout`) nor for a resize of the DockSpace.");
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
    const ImGuiID space = docking::spaceId(m_name);
    if (!m_built || m_builtName != m_name) build(frame, space, size);
    ImGuiDockNodeFlags flags = ImGuiDockNodeFlags_None;
    if (!m_resizable) flags |= ImGuiDockNodeFlags_NoResize;
    if (!m_splittable) flags |= ImGuiDockNodeFlags_NoDockingSplit;
    if (m_autoHideTabBar) flags |= ImGuiDockNodeFlags_AutoHideTabBar;
    // The splitters between its areas are the gaps between docked windows. ImGui draws them in the Border color
    // (ResizeGripHovered / ResizeGripActive while hovered or dragged): transparent, the background shows through
    // until one is grabbed.
    ImGui::PushStyleColor(ImGuiCol_Border, ImVec4{0, 0, 0, 0});
    ImGui::DockSpace(space, size, flags);
    ImGui::PopStyleColor();
    if (m_settle > 0) {
        settleTabs();
        --m_settle;
    }

    const ImGuiDockNode* central = ImGui::DockBuilderGetCentralNode(space);
    if (!docking::publish(m_name, space, central ? central->ID : space, m_generation, this))
        luaui::reportError(std::format("DockSpace: the name \"{}\" is used twice", m_name));
    for (const auto& [name, node] : m_areas)
        if (!docking::publish(name, space, node, m_generation, this))
            luaui::reportError(std::format("DockSpace: the name \"{}\" is used twice", name));
    for (const auto& [key, node] : m_placements)
        docking::place(key, space, node, m_generation, this); // a window two DockSpaces place: the first's
    trackChanges(size);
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
    m_areas.clear();
    m_placements.clear();
    m_tabs.clear();
    // A new node (the old one and its splits removed, its windows undocked), the layout's size, then the splits.
    ImGui::DockBuilderAddNode(space, ImGuiDockNodeFlags_DockSpace);
    ImGui::DockBuilderSetNodeSize(space, size);
    buildNode(layout.root, space);
    for (const std::string& key : layout.floating)
        m_placements.emplace_back(key, 0);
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
    if (!node.area.empty()) m_areas.emplace_back(node.area, id);
    for (const std::string& key : node.windows)
        m_placements.emplace_back(key, id);
    if (!node.windows.empty() || !node.selected.empty())
        m_tabs.push_back(Tabs{.node = id, .windows = node.windows, .selected = node.selected});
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

bool DockSpace::writeLayout(std::string& out) const {
    if (!m_built || !docking::enabled()) return false;
    const ImGuiID space = docking::spaceId(m_builtName);
    const ImGuiDockNode* root = ImGui::DockBuilderGetNode(space);
    if (!root) return false;
    writeNode(root, ImGui::DockBuilderGetCentralNode(space), {}, true, out);
    return true;
}

void DockSpace::writeNode(const ImGuiDockNode* node, const ImGuiDockNode* central, std::string_view inherited,
                          bool root, std::string& out) const {
    std::string_view area = areaName(node->ID);
    if (area.empty()) area = inherited;
    std::string_view sep = " ";
    if (node->IsSplitNode()) {
        // Written so the central node is always in `second` (DockBuilderSplitNode gives it the part opposite the
        // split side): a split towards the side of the child that doesn't hold it, at that child's share.
        const ImGuiDockNode* c0 = node->ChildNodes[0];
        const ImGuiDockNode* c1 = node->ChildNodes[1];
        const bool centralFirst = contains(c0, central);
        const ImGuiDockNode* first = centralFirst ? c1 : c0;
        const ImGuiDockNode* second = centralFirst ? c0 : c1;
        const bool x = node->SplitAxis == ImGuiAxis_X;
        const std::string_view split = x ? (centralFirst ? "right" : "left") : (centralFirst ? "down" : "up");
        const float avail = (x ? node->Size.x : node->Size.y) - ImGui::GetStyle().DockingSeparatorSize;
        const float part = x ? first->Size.x : first->Size.y;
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
        const ImGuiContext* context = ImGui::GetCurrentContext();
        m_scratch.clear();
        for (const docking::NamedWindow& w : docking::namedWindows()) {
            if (w.context != context) continue;
            const ImGuiWindow* window = ImGui::FindWindowByID(w.window);
            if (!window || window->DockId != node->ID) continue;
            auto rank = static_cast<std::size_t>(window->DockOrder < 0 ? 0x8000 : window->DockOrder) + 0x10000;
            if (node->TabBar)
                for (int i = 0; i < node->TabBar->Tabs.Size; ++i)
                    if (node->TabBar->Tabs[i].Window == window) rank = static_cast<std::size_t>(i);
            m_scratch.emplace_back(rank, &w);
        }
        std::ranges::stable_sort(m_scratch, {}, &std::pair<std::size_t, const docking::NamedWindow*>::first);
        const ImGuiID selectedTab = node->TabBar ? node->TabBar->SelectedTabId : node->SelectedTabId;
        std::string_view selected;
        for (const auto& [rank, w] : m_scratch)
            if (const ImGuiWindow* window = ImGui::FindWindowByID(w->window); window && window->TabId == selectedTab)
                selected = w->key;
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
        const ImGuiContext* context = ImGui::GetCurrentContext();
        bool any = false;
        for (const docking::NamedWindow& w : docking::namedWindows()) {
            if (w.context != context || w.dock.empty() || !names(w.dock)) continue;
            const ImGuiWindow* window = ImGui::FindWindowByID(w.window);
            if (!window || window->DockId != 0) continue;
            if (!any) {
                out += std::exchange(sep, ", ");
                out += "floating = { ";
                any = true;
            } else {
                out += ", ";
            }
            appendLuaString(out, w.key);
        }
        if (any) out += " }";
    }
    out += sep == " " ? "}" : " }";
}

void DockSpace::trackChanges(ImVec2 size) {
    m_text.clear();
    if (!writeLayout(m_text)) return;
    if (size.x != m_lastSize.x || size.y != m_lastSize.y) m_quiet = std::max(m_quiet, 2);
    m_lastSize = size;
    if (m_quiet > 0 || m_settle > 0) {
        // A build, or a resize (the ratios follow the size): not the user's change, the new arrangement to compare to.
        m_quiet = std::max(m_quiet - 1, 0);
        m_lastText = m_text;
        return;
    }
    if (m_text == m_lastText) return;
    // Mid-drag (a splitter, a window being docked): told at the drag's end.
    if (ImGui::IsMouseDown(ImGuiMouseButton_Left)) return;
    m_lastText = m_text;
    emit("onLayoutChanged", DockLayoutText{m_text});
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
    return {{true, std::nullopt}};
}

const std::string& DockSpace::name() const { return m_name; }
void DockSpace::setName(std::string name) { m_name = name.empty() ? std::string{"dockspace"} : std::move(name); }
bool DockSpace::resizable() const { return m_resizable; }
void DockSpace::setResizable(bool resizable) { m_resizable = resizable; }
bool DockSpace::splittable() const { return m_splittable; }
void DockSpace::setSplittable(bool splittable) { m_splittable = splittable; }
bool DockSpace::autoHideTabBar() const { return m_autoHideTabBar; }
void DockSpace::setAutoHideTabBar(bool autoHideTabBar) { m_autoHideTabBar = autoHideTabBar; }
void DockSpace::resetLayout() {
    m_built = false;
    m_loaded.reset();
}
const std::vector<std::pair<std::string, ImGuiID>>& DockSpace::areas() const { return m_areas; }

} // namespace imlui
