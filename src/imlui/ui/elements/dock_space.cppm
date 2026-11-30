// DockSpace: an area that Windows dock into (ImGui's dock space), with an optional initial split layout.
export module imlui.ui.elements.dock_space;

import std;
import lua;

import imgui;
import imlui.lua.errors;
import imlui.lua.node;
import imlui.types.element;
import imlui.types.frame;
import imlui.types.type_builder;
import imlui.ui.docking;

export namespace imlui {

/// A dock space: Windows dragged onto it dock there, as tabs or side by side, and `Window { dock = ... }` docks one
/// from the start. Needs `ApplicationWindow { docking = true }`.
///
/// Props:   name = "dockspace" (what Windows dock to; app-wide), resizable = true (the splitters move),
///          splittable = true (a window can be docked beside another, not only as a tab), autoHideTabBar = false
/// Raw:     layout (the initial split: an area name, or { split = "left"|"right"|"up"|"down", ratio = 0.5, a, b }),
///          width (size, default fill), height (size, default: the remaining height)
/// Methods: resetLayout() (builds the layout again on the next frame, and docks the Windows that name an area anew)
///
/// The layout is built on the first frame the element renders (so again after a reload), and by resetLayout().
/// Its area names, and `name` itself (the central area), are what `Window { dock }` names.
class DockSpace final : public Element {
public:
    static void declare(TypeBuilder<DockSpace>& type);

    void render(Frame& frame) override;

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

    /// The areas of the layout built last (name, dock node), `name`'s not included.
    [[nodiscard]] const std::vector<std::pair<std::string, ImGuiID>>& areas() const;

private:
    void build(const Frame& frame, ImGuiID space, ImVec2 size);

    std::string m_name{"dockspace"};
    bool m_resizable = true;
    bool m_splittable = true;
    bool m_autoHideTabBar = false;
    bool m_built = false;
    std::string m_builtName; ///< the name the layout was built for: a new name builds it again
    std::uint64_t m_generation = 0;
    std::vector<std::pair<std::string, ImGuiID>> m_areas;
};

} // namespace imlui

module :private;

namespace imlui {
namespace {

/// Splits nested deeper than this are reported (a layout that refers to itself through a metatable, ...).
constexpr int maxDepth = 32;

std::optional<ImGuiDir> parseDir(std::string_view s) {
    if (s == "left") return ImGuiDir_Left;
    if (s == "right") return ImGuiDir_Right;
    if (s == "up") return ImGuiDir_Up;
    if (s == "down") return ImGuiDir_Down;
    return std::nullopt;
}

/// Splits `node` as the layout value at stack index `idx` says, recording the area names in `out`. `path` names the
/// value in error messages ("layout", "layout[2]", ...).
void splitNode(lua::State* state, int idx, ImGuiID node, const std::string& path, int depth,
               std::vector<std::pair<std::string, ImGuiID>>& out) {
    const lua::Type t = lua::type(state, idx);
    if (t == lua::Type::String) {
        out.emplace_back(std::string{lua::tostring(state, idx)}, node);
        return;
    }
    if (t == lua::Type::Nil) return; // an area without a name
    if (t != lua::Type::Table) {
        luaui::reportError(std::format("DockSpace: {} must be an area name or a split table", path));
        return;
    }
    if (depth >= maxDepth) {
        luaui::reportError(std::format("DockSpace: {} nests deeper than {} splits", path, maxDepth));
        return;
    }
    const luaui::Node n{state, idx};
    const std::string splitName = n.string("split", "");
    const std::optional<ImGuiDir> dir = parseDir(splitName);
    if (!dir) {
        luaui::reportError(std::format("DockSpace: {}.split must be \"left\", \"right\", \"up\" or \"down\" (got \"{}\")",
                                       path, splitName));
        return;
    }
    double ratio = n.number("ratio", 0.5);
    if (!(ratio > 0.0 && ratio < 1.0)) {
        luaui::reportError(std::format("DockSpace: {}.ratio must be between 0 and 1 (got {})", path, ratio));
        ratio = 0.5;
    }
    ImGuiID first = 0, second = 0;
    ImGui::DockBuilderSplitNode(node, *dir, static_cast<float>(ratio), &first, &second);
    const int table = n.index(); // absolute
    lua::rawgeti(state, table, 1);
    splitNode(state, -1, first, path + "[1]", depth + 1, out);
    lua::pop(state, 1);
    lua::rawgeti(state, table, 2);
    splitNode(state, -1, second, path + "[2]", depth + 1, out);
    lua::pop(state, 1);
}

} // namespace

void DockSpace::declare(TypeBuilder<DockSpace>& type) {
    type.doc("A dock space: `Window`s dragged onto it dock there, as tabs or side by side, and "
             "`Window { dock = \"<area>\" }` docks one from the start. Needs `ApplicationWindow { docking = true }`.\n"
             "Natural size: fills the available width and the remaining height (an `ApplicationWindow { padding = 0 "
             "}` makes it the whole window).\n"
             "Windows docked in it show only while it renders: a hidden DockSpace hides them.");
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
             "area of it again.");
    type.rawProperty("layout", "string|table")
        .doc("The initial layout, built on the first frame (so again after a reload) and by `resetLayout()`: an "
             "area name, or `{ split = \"left\"|\"right\"|\"up\"|\"down\", ratio = 0.5, first, second }`, which splits "
             "the area in two: `first` on the `split` side, taking `ratio` of it, `second` the rest; each an area "
             "name or another split. `Window { dock }` names an area.");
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

    const ImGuiDockNode* central = ImGui::DockBuilderGetCentralNode(space);
    if (!docking::publish(m_name, space, central ? central->ID : space, m_generation, this))
        luaui::reportError(std::format("DockSpace: the name \"{}\" is used twice", m_name));
    for (const auto& [name, node] : m_areas)
        if (!docking::publish(name, space, node, m_generation, this))
            luaui::reportError(std::format("DockSpace: the name \"{}\" is used twice", name));
}

void DockSpace::build(const Frame& frame, ImGuiID space, ImVec2 size) {
    m_built = true;
    m_builtName = m_name;
    m_generation = docking::nextGeneration();
    m_areas.clear();
    // A new node (the old one and its splits removed, its windows undocked), the layout's size, then the splits.
    ImGui::DockBuilderAddNode(space, ImGuiDockNodeFlags_DockSpace);
    ImGui::DockBuilderSetNodeSize(space, size);
    const luaui::Node& n = frame.node();
    lua::State* state = n.state();
    n.push("layout");
    splitNode(state, -1, space, "layout", 0, m_areas);
    lua::pop(state, 1);
    ImGui::DockBuilderFinish(space);
}

const std::string& DockSpace::name() const { return m_name; }
void DockSpace::setName(std::string name) { m_name = name.empty() ? std::string{"dockspace"} : std::move(name); }
bool DockSpace::resizable() const { return m_resizable; }
void DockSpace::setResizable(bool resizable) { m_resizable = resizable; }
bool DockSpace::splittable() const { return m_splittable; }
void DockSpace::setSplittable(bool splittable) { m_splittable = splittable; }
bool DockSpace::autoHideTabBar() const { return m_autoHideTabBar; }
void DockSpace::setAutoHideTabBar(bool autoHideTabBar) { m_autoHideTabBar = autoHideTabBar; }
void DockSpace::resetLayout() { m_built = false; }
const std::vector<std::pair<std::string, ImGuiID>>& DockSpace::areas() const { return m_areas; }

} // namespace imlui
