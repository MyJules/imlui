// Docking: the named dock areas DockSpace elements publish and Window { dock } looks up.
//
// One name space for the whole app: a DockSpace's `name` and the area names of its `layout`. A DockSpace publishes its
// names on every frame it renders; a name is found while it was published on this frame or the last, in the same
// ImGui context. A Window must render after its DockSpace in the frame (ImGui undocks a window submitted before its
// dock space's host window): `Area::current` tells. Each layout build has a new generation: a Window docks again when
// its area's generation is not the one it docked at (the layout was built again: a reset, a reload).
//
// A layout may also place Windows by name (a saved layout, `layout`'s `windows`): a DockSpace publishes those places
// like its areas, and a Window docks at its place once per generation, before its `dock`. Windows name themselves here
// (their layoutName or title, ImGui window and `dock`) while they live, so a DockSpace can tell which Window is docked
// where when it saves its layout.
export module imlui.features.docking.docking;

import std;

import imgui;
import imlui.runtime.context_key;
import imlui.diag.cache_registry;
import imlui.platform.leak_report;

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
    int frame = 0;                ///< the ImGui frame it was published on
};

/// Publishes `name` for this frame: `node` in the dock space `space` (whose central node stands in when `node` is
/// gone: the user merged it away), built at `generation`, by `owner` (a DockSpace). False when another owner published
/// the name on this frame (a duplicate: the first stays).
bool publish(std::string_view name, ImGuiID space, ImGuiID node, std::uint64_t generation, const void* owner);

/// Whether another owner than `owner` published `name` on this frame: a second DockSpace with the name of one that
/// rendered already (its dock space would be ImGui's a second time).
[[nodiscard]] bool publishedByAnother(std::string_view name, const void* owner);

/// The area `name`, if it was published on this frame or the last.
[[nodiscard]] std::optional<Area> find(std::string_view name);

/// Withdraws what `owner` (a DockSpace being destroyed) published: its names and places, and its dock space
/// (claimSpace). A later DockSpace, maybe at the same address in a new ImGui context at the same frame count (a
/// test's), doesn't find them as its own.
void withdraw(const void* owner);

/// `owner` (a DockSpace) has built the dock space `space`, its only one: it lives until withdraw(), or until its owner
/// claims another (it was renamed), also on the frames its DockSpace doesn't render (hidden, culled).
void claimSpace(const void* owner, ImGuiID space);

/// Removes the dock spaces no DockSpace claims any more from the current ImGui context: their nodes (the windows docked
/// there float) and the window ImGui drew them in. Between frames (the dock look's NewFrame hook calls it).
void collectSpaces();

/// Keeps the windows docked in the dock space `space` docked on this frame, when a living DockSpace has it
/// (claimSpace) and didn't render yet: ImGui undocks, for good, a window that begins on a frame its dock space wasn't
/// submitted on. Called by a docked Window before its Begin; hidden with its DockSpace, it comes back with it.
void keepSpaceAlive(ImGuiID space);

/// Undocks the closed windows of the dock space `space`, before its nodes go (ImGui undocks the others): each keeps the
/// ID of the node it was in, which ImGui gives to a new one. Also one whose node is gone already.
void undockClosed(ImGuiID space);

/// Where a layout puts a Window.
struct Placement {
    ImGuiID node = 0;             ///< the dock node it docks into (0 when floating)
    bool floating = false;        ///< the layout leaves it floating: it isn't docked, also not at its `dock`
    std::uint64_t generation = 0; ///< the layout build that placed it
    bool current = false;         ///< published on this frame (else on the last: its DockSpace renders later)
    int frame = 0;                ///< the ImGui frame it was published on
};

/// Publishes for this frame that the layout of the dock space `space` built at `generation` (by `owner`) puts the
/// Window titled `key` into `node` (a node gone falls back to the central one), or leaves it floating (`node` 0).
/// False when another owner placed the same Window on this frame (the first stays).
bool place(std::string_view key, ImGuiID space, ImGuiID node, std::uint64_t generation, const void* owner);

/// Where the Window named `key` (its layoutName, else its title) is placed, if a DockSpace published it on this frame
/// or the last.
[[nodiscard]] std::optional<Placement> placement(std::string_view key);

/// A Window as layouts know it.
struct NamedWindow {
    const void* owner = nullptr;           ///< the Window element
    std::uint64_t context = 0;             ///< the key of the ImGui context it renders in (contextKey())
    std::string key;                       ///< its layoutName, else its title: what a saved layout names it by
    bool named = false;                    ///< `key` is a layoutName (unique: a second one is refused)
    ImGuiID window = 0;                    ///< its ImGui window's ID
    std::string dock;                      ///< its `dock` prop
    int frame = -1;                        ///< the ImGui frame it named itself on last (a closed Window doesn't)
    int left = -1;                         ///< the ImGui frame it left its area on for another (leaveArea)
};

/// Names the Window `owner` (on every frame it renders): `key` (its layoutName when `named`, else its title), the ImGui
/// window `window`, docking at `dock`. False when `named` and another Window of this context has that layoutName and
/// named itself on this frame (a duplicate: reported by the caller; the first in the frame keeps it). One that didn't
/// (a Window closed, or dropped from the tree and not collected yet: the one this was built again for) loses it to
/// this.
bool nameWindow(const void* owner, std::string_view key, bool named, ImGuiID window, std::string_view dock);

/// Takes the docked ImGui window `window` out of its area, before it docks into `node`: where `node` is then. An area
/// that empties is merged with the one beside it into their parent; the names and places published for that one on this
/// frame follow it there.
ImGuiID leaveArea(ImGuiID window, ImGuiID node);

/// Forgets the Window `owner` (it is destroyed).
void forgetWindow(const void* owner);

/// The named Windows (of every context: check `context`), in the order they were first named.
[[nodiscard]] const std::vector<NamedWindow>& namedWindows();

} // namespace imlui::docking

module :private;

namespace imlui::docking {
namespace {

struct Entry {
    ImGuiID space = 0;
    ImGuiID node = 0;
    std::uint64_t generation = 0;
    const void* owner = nullptr;
    std::uint64_t context = 0; ///< the ImGui context's key (contextKey())
    int frame = -1;
};

using Entries = std::map<std::string, Entry, std::less<>>;

// Allocated once and never destroyed, like windows() below: withdraw() may run during static destruction.
Entries& entries() {
    static auto* const map = platform::newUntilExit<Entries>(); // never deleted; emptied before the exit leak report
    return *map;
}

Entries& placements() {
    static auto* const map = platform::newUntilExit<Entries>(); // never deleted; emptied before the exit leak report
    return *map;
}

/// Allocated once and never destroyed: a Window's destroyed() reads it, maybe during static destruction (a host that
/// keeps its Engine in static storage closes its Lua state then), after this file's statics.
std::vector<NamedWindow>& windows() {
    static auto* const list = platform::newUntilExit<std::vector<NamedWindow>>(); // never deleted, see above
    return *list;
}

struct Space {
    const void* owner = nullptr;
    std::uint64_t context = 0;
    ImGuiID space = 0;
    ImGuiID host = 0; ///< the window ImGui draws it in (collectSpaces())
};

/// The dock spaces of the living DockSpaces (claimSpace): one each, gone with it.
std::vector<Space>& spaces() {
    static auto* const list = platform::newUntilExit<std::vector<Space>>(); // never deleted, see windows()
    return *list;
}

/// The ones they have left, for collectSpaces(). `owner` isn't used.
std::vector<Space>& leftSpaces() {
    static auto* const list = platform::newUntilExit<std::vector<Space>>(); // never deleted, see windows()
    return *list;
}

bool isClaimed(ImGuiID space, std::uint64_t context) {
    return std::ranges::any_of(spaces(), [&](const Space& s) { return s.space == space && s.context == context; });
}

/// A map is swept of its stale entries once it has grown to this many, and then each time it doubled.
constexpr std::size_t minNameSweep = 64;
std::size_t entriesSweepAt = minNameSweep;
std::size_t placementsSweepAt = minNameSweep;

/// Publishes `name` in `map` (see publish()). A name its owner no longer publishes (a DockSpace whose layout was built
/// again without it: a reset, a loaded layout that placed other windows) stays in the map until a sweep: each time the
/// map doubled, the entries not published on this frame or the last (in this context) go, as find() ignores them
/// anyway. Without it, a live DockSpace that loads layouts naming ever new windows kept every name for good.
bool publishIn(Entries& map, std::size_t& sweepAt, std::string_view name, ImGuiID space, ImGuiID node,
               std::uint64_t generation, const void* owner) {
    const std::uint64_t context = contextKey();
    const int frame = ImGui::GetFrameCount();
    auto it = map.find(name);
    if (it == map.end()) {
        if (map.size() >= sweepAt) {
            std::erase_if(map,
                          [&](const auto& e) { return e.second.context != context || e.second.frame < frame - 1; });
            sweepAt = std::max(minNameSweep, map.size() * 2);
        }
        it = map.emplace(std::string{name}, Entry{}).first;
    }
    Entry& e = it->second;
    if (e.owner != owner && e.context == context && e.frame == frame) return false;
    e = Entry{
        .space = space, .node = node, .generation = generation, .owner = owner, .context = context, .frame = frame};
    return true;
}

/// `name`'s entry in `map` when it was published on this frame or the last, in this context.
const Entry* findIn(const Entries& map, std::string_view name) {
    const auto it = map.find(name);
    if (it == map.end()) return nullptr;
    const Entry& e = it->second;
    if (e.context != contextKey() || e.frame < ImGui::GetFrameCount() - 1) return nullptr;
    return &e;
}

/// `node`, or when the user merged it away (or it is 0), the central node of the dock space `space`.
ImGuiID nodeOrCentral(ImGuiID node, ImGuiID space) {
    if (node && ImGui::DockBuilderGetNode(node)) return node;
    const ImGuiDockNode* central = ImGui::DockBuilderGetCentralNode(space);
    return central ? central->ID : space;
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
    return publishIn(entries(), entriesSweepAt, name, space, node, generation, owner);
}

bool publishedByAnother(std::string_view name, const void* owner) {
    const auto it = entries().find(name);
    if (it == entries().end()) return false;
    const Entry& e = it->second;
    return e.owner != owner && e.context == contextKey() && e.frame == ImGui::GetFrameCount();
}

std::optional<Area> find(std::string_view name) {
    const Entry* e = findIn(entries(), name);
    if (!e) return std::nullopt;
    // The user emptied the area and ImGui merged it into its sibling: its dock space's central node instead.
    return Area{.node = nodeOrCentral(e->node, e->space),
                .generation = e->generation,
                .current = e->frame == ImGui::GetFrameCount(),
                .frame = e->frame};
}

void withdraw(const void* owner) {
    std::erase_if(entries(), [&](const auto& e) { return e.second.owner == owner; });
    std::erase_if(placements(), [&](const auto& e) { return e.second.owner == owner; });
    std::erase_if(spaces(), [&](const Space& s) {
        if (s.owner == owner) leftSpaces().push_back(s);
        return s.owner == owner;
    });
}

void claimSpace(const void* owner, ImGuiID space) {
    auto& list = spaces();
    const auto it = std::ranges::find(list, owner, &Space::owner);
    if (it == list.end()) {
        list.push_back(Space{.owner = owner, .context = contextKey(), .space = space});
        return;
    }
    if (it->space != space) leftSpaces().push_back(*it);
    it->context = contextKey();
    it->space = space;
}

void collectSpaces() {
    const std::uint64_t context = contextKey();
    // Of another context (most likely gone), or claimed again, by the DockSpace a reload made.
    std::erase_if(leftSpaces(), [&](const Space& s) { return s.context != context || isClaimed(s.space, context); });
    for (Space& s : leftSpaces()) {
        const ImGuiDockNode* node = ImGui::DockBuilderGetNode(s.space);
        if (!node) continue;
        s.host = node->HostWindow ? node->HostWindow->ID : 0;
        undockClosed(s.space);
        ImGui::DockBuilderRemoveNode(s.space);
        // ImGui keeps an entry for every ID it had a node for: a space's, made from its name, isn't used again.
        auto& nodes = ImGui::GetCurrentContext()->DockContext.Nodes.Data;
        nodes.resize(static_cast<int>(
            std::remove_if(nodes.begin(), nodes.end(), [](const ImGuiStoragePair& n) { return !n.val_p; }) -
            nodes.begin()));
    }
    std::erase_if(leftSpaces(), [](const Space& s) {
        ImGuiID host = s.host;
        int left = 1; // the window stays for a frame or two after it was drawn last
        imgui::discardWindows(&host, &left);
        return left == 0;
    });
}

void keepSpaceAlive(ImGuiID space) {
    const ImGuiDockNode* node = ImGui::DockBuilderGetNode(space);
    if (!node || node->LastFrameAlive >= ImGui::GetFrameCount()) return;
    if (!isClaimed(space, contextKey())) return;
    ImGui::DockSpace(space, {}, node->SharedFlags | ImGuiDockNodeFlags_KeepAliveOnly);
}

void undockClosed(ImGuiID space) {
    for (ImGuiWindow* window : ImGui::GetCurrentContext()->Windows) {
        if (window->DockNode || !window->DockId) continue;
        const ImGuiDockNode* root = ImGui::DockBuilderGetNode(window->DockId);
        while (root && root->ParentNode)
            root = root->ParentNode;
        if (!root || root->ID == space) window->DockId = 0;
    }
}

bool place(std::string_view key, ImGuiID space, ImGuiID node, std::uint64_t generation, const void* owner) {
    return publishIn(placements(), placementsSweepAt, key, space, node, generation, owner);
}

std::optional<Placement> placement(std::string_view key) {
    const Entry* e = findIn(placements(), key);
    if (!e) return std::nullopt;
    return Placement{.node = e->node ? nodeOrCentral(e->node, e->space) : 0,
                     .floating = e->node == 0,
                     .generation = e->generation,
                     .current = e->frame == ImGui::GetFrameCount(),
                     .frame = e->frame};
}

bool nameWindow(const void* owner, std::string_view key, bool named, ImGuiID window, std::string_view dock) {
    const std::uint64_t context = contextKey();
    const int frame = ImGui::GetFrameCount();
    auto& list = windows();
    if (named) {
        const auto other = std::ranges::find_if(list, [&](const NamedWindow& w) {
            return w.owner != owner && w.named && w.context == context && w.key == key;
        });
        if (other != list.end()) {
            if (other->frame == frame) {
                // Both show: this one goes by nothing (it is neither saved nor placed).
                std::erase_if(list, [&](const NamedWindow& w) { return w.owner == owner; });
                return false;
            }
            list.erase(other);
        }
    }
    auto it = std::ranges::find(list, owner, &NamedWindow::owner);
    if (it == list.end()) {
        list.push_back(NamedWindow{.owner = owner,
                                   .context = context,
                                   .key = std::string{key},
                                   .named = named,
                                   .window = window,
                                   .dock = std::string{dock},
                                   .frame = frame});
        return true;
    }
    // Every frame: assigned only when changed (no allocation while it stays).
    it->context = context;
    it->window = window;
    it->named = named;
    it->frame = frame;
    if (it->key != key) it->key = key;
    if (it->dock != dock) it->dock = dock;
    return true;
}

ImGuiID leaveArea(ImGuiID window, ImGuiID node) {
    const ImGuiDockNode* from = ImGui::FindWindowByID(window)->DockNode;
    const ImGuiDockNode* parent = from->ParentNode;
    const ImGuiID merged = parent ? parent->ID : 0;
    const ImGuiID beside = parent ? parent->ChildNodes[parent->ChildNodes[0] == from ? 1 : 0]->ID : 0;
    imgui::undockWindow(window);
    for (NamedWindow& w : windows())
        if (w.window == window && w.context == contextKey()) w.left = ImGui::GetFrameCount();
    if (!beside || ImGui::DockBuilderGetNode(beside)) return node;
    for (Entries* map : {&entries(), &placements()})
        for (auto& [name, e] : *map)
            if (e.node == beside && e.context == contextKey()) e.node = merged;
    return node == beside ? merged : node;
}

void forgetWindow(const void* owner) {
    std::erase_if(windows(), [&](const NamedWindow& w) { return w.owner == owner; });
}

const std::vector<NamedWindow>& namedWindows() { return windows(); }

namespace {

// The cache registry (imlui.diag.cache_registry): its size and bound.
/// The dock spaces' areas and window places published by name (swept of the names no longer published: publishIn),
/// and the Windows that go by a name (each forgets its own when it dies).
const bool registeredEntries =
    diag::registerCache(
        "docking.names", diag::Bound::swept(2 * minNameSweep),
        [](const diag::CacheContext&) { return diag::CacheSize{.entries = entries().size() + placements().size()}; }) &&
    diag::registerCache("docking.windows", diag::Bound::ownedByElement(),
                        [](const diag::CacheContext&) { return diag::CacheSize{.entries = windows().size()}; }) &&
    diag::registerCache("docking.spaces", diag::Bound::ownedByElement(),
                        [](const diag::CacheContext&) { return diag::CacheSize{.entries = spaces().size()}; }) &&
    diag::registerCache("docking.leftSpaces", diag::Bound::drained(),
                        [](const diag::CacheContext&) { return diag::CacheSize{.entries = leftSpaces().size()}; });

} // namespace

} // namespace imlui::docking
