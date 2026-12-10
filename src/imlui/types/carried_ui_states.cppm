// The UI states of the elements that keep theirs over a hot reload (an `id`, and `keepUiState`), carried from
// the old Lua state's elements to the new state's.
//
// Opting in is the DSL's (src/resources/imlui/_dsl/elements.lua, "UI state across a hot reload"): it gives such an
// element a key that stays the same from one load of the script to the next (its id and the path of id scopes it was
// built in: each component instance or delegate by its function's script and its own id, key or index), records it
// in the registry's "imlui.uiStateKeys" (key -> the element that last kept its state under it, weak values), and
// calls `imlui.types.keepUiState(element, key)`, which hands the new element its predecessor's state (restore()).
//
// What is carried is plain values (UiState: a scroll offset, an open state, a selected tab), copied out of the old
// elements (Element::saveUiState) before the new script loads and applied by the new ones on their first render
// (Element::restoreUiState). Nothing ImGui made for an old element is handed over: its windows, tables and storage
// entries go with it as every dead element's do (imlui.runtime.owned_windows), and the new element's ImGui IDs are
// made from its own instance as always, so the hand-off touches no ID and can leak nothing ImGui keeps. A failed load
// leaves the old elements as they were (take() only reads them) and drops the pending states. What no new element
// takes is dropped at the new load's third frame (tick()): the pending store is drained.
// Main thread only.
export module imlui.types.carried_ui_states;

import std;

import lua;
import imlui.diag.cache_registry;
import imlui.platform.leak_report;
import imlui.types.element;
import imlui.types.instance_box;
import imlui.types.type_info;
import imlui.types.ui_state;

export namespace imlui {

class CarriedUiStates {
public:
    /// The UI states of `from`'s elements that keep theirs (the DSL's "imlui.uiStateKeys"), each with its type: their
    /// saveUiState(), the elements that have none left out. Reads `from` (idle, between frames) and changes nothing;
    /// runs no Lua.
    [[nodiscard]] static CarriedUiStates take(lua::State* from);
    /// Makes these the states the next load's elements take theirs from (restore()), replacing any still pending,
    /// until that load's third frame (tick()). Call it before the load.
    void give() &&;
    /// Drops the pending states: the load they were given to failed (its elements, which took theirs, went with it).
    static void drop();
    /// The new element `element`, of type `type`, keeps its UI state under `key`: gives it the pending state of the key
    /// when it was saved from an element of the same type (Element::restoreUiState). The state is taken either way,
    /// so a second element of the key gets none.
    static void restore(Element& element, std::string_view type, std::string_view key);
    /// Once per frame (imlui.types' tick, at the start of each): at the third one since give(), what no element took
    /// is dropped.
    static void tick();
    /// The states pending now (given and not taken yet).
    [[nodiscard]] static std::size_t pendingCount();

    [[nodiscard]] std::size_t size() const { return m_entries.size(); }

private:
    struct Entry {
        std::string type;
        UiState state;
    };
    std::map<std::string, Entry, std::less<>> m_entries;
};

} // namespace imlui

module :private;

namespace imlui {

namespace {

constexpr const char* keysKey = "imlui.uiStateKeys";
/// Frames (ticks) the pending states wait for their elements: the load's first two frames, in which the delegates the
/// first layout builds (a Repeater's, a ListView's rows in view) are made too.
constexpr int pendingFrames = 3;

struct Pending {
    CarriedUiStates states;
    int framesLeft = 0;
};

/// Never destroyed, like the other stores elements reach: a host whose Engine is static reloads and closes its Lua state
/// during static destruction, maybe after this file's statics.
Pending& pendingStates() {
    static auto* const p = platform::newUntilExit<Pending>(); // never deleted, see above
    return *p;
}

const bool uiStatesRegistered =
    diag::registerCache("uistate.pending", diag::Bound::drained(), [](const diag::CacheContext&) {
        return diag::CacheSize{.entries = CarriedUiStates::pendingCount()};
    });

} // namespace

CarriedUiStates CarriedUiStates::take(lua::State* from) {
    CarriedUiStates out;
    if (from == nullptr || !lua::checkstack(from, 4)) return out;
    const int top = lua::gettop(from);
    if (lua::getfield(from, lua::registryIndex, keysKey) == lua::Type::Table) {
        const int keys = lua::gettop(from);
        lua::pushnil(from);
        while (lua::next(from, keys) != 0) {
            // A string key and an element table: the element that last kept its state under the key.
            if (lua::type(from, -2) == lua::Type::String && lua::istable(from, -1)) {
                const registry_detail::Box* b = registry_detail::selfBox(from, lua::gettop(from));
                if (b && b->element && b->type) {
                    if (std::optional<UiState> state = b->element->saveUiState())
                        out.m_entries.insert_or_assign(std::string{lua::tostring(from, -2)},
                                                       Entry{b->type->name(), std::move(*state)});
                }
            }
            lua::pop(from);
        }
    }
    lua::settop(from, top);
    return out;
}

void CarriedUiStates::give() && {
    Pending& p = pendingStates();
    p.states = std::move(*this);
    p.framesLeft = pendingFrames;
}

void CarriedUiStates::drop() { pendingStates().states.m_entries.clear(); }

void CarriedUiStates::restore(Element& element, std::string_view type, std::string_view key) {
    auto& entries = pendingStates().states.m_entries;
    const auto it = entries.find(key);
    if (it == entries.end()) return;
    const Entry entry = std::move(it->second);
    entries.erase(it);
    // Another type under the key (a ScrollView made a ListView): its state means nothing to this one.
    if (entry.type == type) element.restoreUiState(entry.state);
}

void CarriedUiStates::tick() {
    Pending& p = pendingStates();
    if (p.states.m_entries.empty()) return;
    if (--p.framesLeft <= 0) p.states.m_entries.clear();
}

std::size_t CarriedUiStates::pendingCount() { return pendingStates().states.m_entries.size(); }

} // namespace imlui
