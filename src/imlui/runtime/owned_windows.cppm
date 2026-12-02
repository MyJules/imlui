// Owned ImGui state: what ImGui keeps for an element by an ID made from the element's instance (its windows, its
// tables, its entries in a window's state storage), deleted once the element is gone. ImGui never deletes any of it,
// and an element's IDs are made from its instance's id, which is never reused (Renderer::elementImGuiId): what a dead
// element made is never submitted again, yet it would stay for the rest of the run. A view that builds its elements
// again (a ListView whose rows are regrouped as the window is resized, a Repeater over a changing model) would grow
// without bound: a grid of 36 cards resized back and forth left ~330 child windows per sweep, a few KB each; each dead
// `Window` left its top-level window (~9 KB of draw buffers), each dead `Table` or `Grid` its ImGuiTable, each dead
// `TextField` its focus flag in its window's state storage.
//
// Every element has an Owner (Element::ownedState()), current while the element renders (Scope, set by the type
// registry around Element::render()). What opens a window or a table, or writes a window's state storage under an
// element's ID, notes it there: note() right after the window began (the current window: a child window, a popup, a
// menu, a dialog, a Window), noteTable() right after BeginTable(), noteStorage(key) with the key it writes. Outside an
// element's render (a widget drawn by a test, the Engine's own windows) they do nothing. The Owner, destroyed with the
// element, hands what it noted over, and collect(), between frames, deletes it: the windows with the child windows
// under them (imgui::discardWindows) and the tables once none of them is in use (drawn in the current or the previous
// frame, focused, hovered, ...: an element may die in the middle of the frame that drew it), retrying on later frames
// until then; the storage entries at once (nothing reads them any more).
// What an element that lives on made is never touched: a hidden page, a branch an If switched off, a collapsed
// section keep their windows (their scroll position, their auto-fitted size) and their state for when they come back.
export module imlui.runtime.owned_windows;

import std;

import imgui;
import imlui.diag.cache_registry;
import imlui.platform.leak_report;

export namespace imlui::windows {

/// What one element made in ImGui. A member of the element: notes what it makes, and releases it when destroyed.
class Owner {
public:
    Owner() = default;
    ~Owner();
    Owner(const Owner&) = delete;
    Owner& operator=(const Owner&) = delete;
    Owner(Owner&&) = delete;
    Owner& operator=(Owner&&) = delete;

    /// Records the current window (a child window, a popup or a window just begun) as one of the element's. Cheap when
    /// it is the last thing noted (the common case).
    void note();
    /// Records the current table (just begun) as one of the element's, with its inner window when it scrolls.
    void noteTable();
    /// Records `key` of the current window's state storage as one of the element's.
    void noteStorage(ImGuiID key);
    /// Records the child windows the current window began since it had `before` of them (DC.ChildWindows.Size): the
    /// windows ImGui opens inside a widget (a multiline input's).
    void noteChildWindowsSince(int before);
    /// The windows noted (for tests).
    [[nodiscard]] std::vector<ImGuiID> ids() const;
    /// How many things were noted (for tests).
    [[nodiscard]] std::size_t size() const;

    /// What was noted: a window (`window`), a table (`key`), or a storage entry (`key` in `window`'s storage).
    enum class Kind : std::uint8_t { Window, Table, Storage };
    struct Item {
        Kind kind;
        ImGuiID window;
        ImGuiID key;
        friend bool operator==(const Item&, const Item&) = default;
    };

private:
    void add(const Item& item);
    std::vector<Item> m_items;
};

/// Makes `owner` current (what note(), noteTable() and noteStorage() note into) for its lifetime; the one current
/// before comes back after it. The type registry sets the element's around Element::render().
class Scope {
public:
    explicit Scope(Owner& owner);
    ~Scope();
    Scope(const Scope&) = delete;
    Scope& operator=(const Scope&) = delete;
    Scope(Scope&&) = delete;
    Scope& operator=(Scope&&) = delete;

private:
    Owner* m_previous;
};

/// The current Owner's note(), noteTable(), noteStorage(); nothing without one.
void note();
void noteTable();
void noteStorage(ImGuiID key);
void noteChildWindowsSince(int before);

/// Deletes what the elements destroyed so far made, but the windows and tables still in use (see the module comment).
/// Call between frames, with the context they are in current; the engine does it after presenting each frame. Returns
/// how many windows were deleted (child windows under them included).
std::size_t collect();
/// Windows, tables and storage entries released by destroyed elements and not deleted yet (in use, or collect() hasn't
/// run).
[[nodiscard]] std::size_t pendingCount();
/// Forgets what was released without deleting it (its context is going away).
void clear();

} // namespace imlui::windows

module :private;

namespace imlui::windows {

namespace {

/// What destroyed elements released, waiting for collect(), main thread only (like all ImGui code). Allocated once and
/// never destroyed: an element's Owner may be destroyed during static destruction (a host whose Engine is static
/// closes its Lua state then), maybe after this file's statics.
std::vector<Owner::Item>& released() {
    static auto* const items = platform::newUntilExit<std::vector<Owner::Item>>(); // never deleted, see above
    return *items;
}

Owner* current = nullptr; // main thread only

} // namespace

Owner::~Owner() {
    if (m_items.empty()) return;
    try {
        std::vector<Item>& out = released();
        out.insert(out.end(), m_items.begin(), m_items.end());
    } catch (...) { // NOLINT(bugprone-empty-catch): out of memory in a destructor: ImGui keeps them, as it would
    }
}

void Owner::add(const Item& item) {
    if (!m_items.empty() && m_items.back() == item) return;
    if (const auto it = std::ranges::find(m_items, item); it != m_items.end()) {
        std::iter_swap(it, m_items.end() - 1); // the next note of it is the cheap one
        return;
    }
    m_items.push_back(item);
}

void Owner::note() {
    const ImGuiContext* ctx = ImGui::GetCurrentContext();
    if (!ctx || !ctx->CurrentWindow) return;
    add({Kind::Window, ctx->CurrentWindow->ID, 0});
}

void Owner::noteTable() {
    const ImGuiContext* ctx = ImGui::GetCurrentContext();
    if (!ctx || !ctx->CurrentTable) return;
    const ImGuiTable* t = ctx->CurrentTable;
    add({Kind::Table, 0, t->ID});
    // A scrolling table draws its rows in a child window of its own (made from the table's ID).
    if (t->InnerWindow && t->InnerWindow != t->OuterWindow) add({Kind::Window, t->InnerWindow->ID, 0});
}

void Owner::noteStorage(ImGuiID key) {
    const ImGuiContext* ctx = ImGui::GetCurrentContext();
    if (!ctx || !ctx->CurrentWindow) return;
    add({Kind::Storage, ctx->CurrentWindow->ID, key});
}

void Owner::noteChildWindowsSince(int before) {
    const ImGuiContext* ctx = ImGui::GetCurrentContext();
    if (!ctx || !ctx->CurrentWindow) return;
    const auto& children = ctx->CurrentWindow->DC.ChildWindows;
    for (int i = std::max(0, before); i < children.Size; ++i)
        add({Kind::Window, children[i]->ID, 0});
}

std::vector<ImGuiID> Owner::ids() const {
    std::vector<ImGuiID> out;
    for (const Item& item : m_items)
        if (item.kind == Kind::Window) out.push_back(item.window);
    return out;
}

std::size_t Owner::size() const { return m_items.size(); }

Scope::Scope(Owner& owner) : m_previous{current} { current = &owner; }
Scope::~Scope() { current = m_previous; }

void note() {
    if (current) current->note();
}
void noteTable() {
    if (current) current->noteTable();
}
void noteStorage(ImGuiID key) {
    if (current) current->noteStorage(key);
}
void noteChildWindowsSince(int before) {
    if (current) current->noteChildWindowsSince(before);
}

std::size_t collect() {
    // A window that left a dock area during the frame (inside its Begin) may have left a dock root pointing at a
    // deleted node, which the next NewFrame may read before ImGui updates the root (imgui::repairDockRoots).
    if (ImGui::GetCurrentContext() && !ImGui::GetCurrentContext()->WithinFrameScope) imgui::repairDockRoots();
    std::vector<Owner::Item>& items = released();
    if (items.empty() || !ImGui::GetCurrentContext() || ImGui::GetCurrentContext()->WithinFrameScope) return 0;
    const ImGuiContext& g = *ImGui::GetCurrentContext();

    // Storage entries: out of their windows' storage, all of one window's in one pass. A window that is gone took them.
    std::vector<std::pair<ImGuiID, ImGuiID>> storage; // (window, key)
    for (const Owner::Item& item : items)
        if (item.kind == Owner::Kind::Storage) storage.emplace_back(item.window, item.key);
    std::ranges::sort(storage);
    for (auto first = storage.begin(); first != storage.end();) {
        const auto last = std::find_if(first, storage.end(), [&](const auto& e) { return e.first != first->first; });
        if (ImGuiWindow* w = ImGui::FindWindowByID(first->first)) {
            auto& data = w->StateStorage.Data;
            int out = 0;
            for (int i = 0; i < data.Size; ++i) {
                const std::pair key{first->first, data[i].key};
                if (!std::binary_search(first, last, key)) data[out++] = data[i];
            }
            data.resize(out);
        }
        first = last;
    }

    // Tables: removed from ImGui's pool unless drawn in the current or the previous frame.
    std::vector<Owner::Item> kept;
    bool removedTable = false;
    for (const Owner::Item& item : items) {
        if (item.kind != Owner::Kind::Table) continue;
        ImGuiTable* t = ImGui::TableFindByID(item.key);
        if (!t) continue;
        if (t->LastFrameActive >= g.FrameCount - 1) {
            kept.push_back(item);
            continue;
        }
        ImGui::TableRemove(t);
        removedTable = true;
    }
    if (removedTable) imgui::compactPoolMaps();

    // Windows: those still in use are kept to try again.
    std::vector<ImGuiID> ids;
    for (const Owner::Item& item : items)
        if (item.kind == Owner::Kind::Window) ids.push_back(item.window);
    std::size_t deleted = 0;
    std::size_t at = 0;
    while (at < ids.size()) {
        int count = static_cast<int>(std::min<std::size_t>(ids.size() - at, std::numeric_limits<int>::max()));
        deleted += static_cast<std::size_t>(imgui::discardWindows(ids.data() + at, &count));
        for (int i = 0; i < count; ++i)
            kept.push_back({Owner::Kind::Window, ids[at + static_cast<std::size_t>(i)], 0});
        at += static_cast<std::size_t>(std::min<std::size_t>(ids.size() - at, std::numeric_limits<int>::max()));
    }
    items = std::move(kept);
    return deleted;
}

std::size_t pendingCount() { return released().size(); }

void clear() { released().clear(); }

namespace {

// The cache registry (imlui.diag.cache_registry): its size and bound.
const bool registeredPending =
    diag::registerCache("windows.pending", diag::Bound::drained(),
                        [](const diag::CacheContext&) { return diag::CacheSize{.entries = pendingCount()}; });

} // namespace

} // namespace imlui::windows
