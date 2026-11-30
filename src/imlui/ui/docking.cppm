// Docking: the named dock areas DockSpace elements publish and Window { dock } looks up.
//
// One name space for the whole app: a DockSpace's `name` and the area names of its `layout`. A DockSpace publishes its
// names on every frame it renders; a name is found while it was published on this frame or the last, in the same
// ImGui context. A Window must render after its DockSpace in the frame (ImGui undocks a window submitted before its
// dock space's host window): `Area::current` tells. Each layout build has a new generation: a Window docks again when
// its area's generation is not the one it docked at (the layout was built again: a reset, a reload).
export module imlui.ui.docking;

import std;

import imgui;

export namespace imlui::docking {

/// The ImGui ID of the dock space named `name`: the same wherever it is hashed (not the ID stack's).
[[nodiscard]] ImGuiID spaceId(std::string_view name);

/// Whether docking is on (ApplicationWindow { docking = true }: ImGuiConfigFlags_DockingEnable).
[[nodiscard]] bool enabled();

/// A new layout generation (never 0).
[[nodiscard]] std::uint64_t nextGeneration();

/// A published area.
struct Area {
    ImGuiID node = 0;            ///< the dock node windows dock into
    std::uint64_t generation = 0; ///< the layout build that made it
    bool current = false;         ///< published on this frame (else on the last: its DockSpace renders later)
};

/// Publishes `name` for this frame: `node` in the dock space `space` (whose central node stands in when `node` is
/// gone: the user merged it away), built at `generation`, by `owner` (a DockSpace). False when another owner published
/// the name on this frame (a duplicate: the first stays).
bool publish(std::string_view name, ImGuiID space, ImGuiID node, std::uint64_t generation, const void* owner);

/// The area `name`, if it was published on this frame or the last.
[[nodiscard]] std::optional<Area> find(std::string_view name);

} // namespace imlui::docking

module :private;

namespace imlui::docking {
namespace {

struct Entry {
    ImGuiID space = 0;
    ImGuiID node = 0;
    std::uint64_t generation = 0;
    const void* owner = nullptr;
    const ImGuiContext* context = nullptr;
    int frame = -1;
};

std::map<std::string, Entry, std::less<>>& entries() {
    static std::map<std::string, Entry, std::less<>> map;
    return map;
}

} // namespace

ImGuiID spaceId(std::string_view name) {
    // A seed of its own, so a dock space's ID can't be another item's.
    static const ImGuiID seed = ImHashStr("imlui.dockspace", 0, 0);
    return ImHashStr(name.data(), name.size(), seed);
}

bool enabled() { return (ImGui::GetIO().ConfigFlags & ImGuiConfigFlags_DockingEnable) != 0; }

std::uint64_t nextGeneration() {
    static std::uint64_t generation = 0;
    return ++generation;
}

bool publish(std::string_view name, ImGuiID space, ImGuiID node, std::uint64_t generation, const void* owner) {
    const ImGuiContext* context = ImGui::GetCurrentContext();
    const int frame = ImGui::GetFrameCount();
    auto& map = entries();
    auto it = map.find(name);
    if (it == map.end()) it = map.emplace(std::string{name}, Entry{}).first;
    Entry& e = it->second;
    if (e.owner != owner && e.context == context && e.frame == frame) return false;
    e = Entry{.space = space, .node = node, .generation = generation, .owner = owner, .context = context, .frame = frame};
    return true;
}

std::optional<Area> find(std::string_view name) {
    const auto& map = entries();
    const auto it = map.find(name);
    if (it == map.end()) return std::nullopt;
    const Entry& e = it->second;
    if (e.context != ImGui::GetCurrentContext() || e.frame < ImGui::GetFrameCount() - 1) return std::nullopt;
    ImGuiID node = e.node;
    if (!ImGui::DockBuilderGetNode(node)) {
        // The user emptied the area and ImGui merged it into its sibling: its dock space's central node instead.
        const ImGuiDockNode* central = ImGui::DockBuilderGetCentralNode(e.space);
        node = central ? central->ID : e.space;
    }
    return Area{.node = node, .generation = e.generation, .current = e.frame == ImGui::GetFrameCount()};
}

} // namespace imlui::docking
