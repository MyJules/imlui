// What the type registry's `imlui.types` library does every frame (imlui.types.registry): tick(now), which syncs and
// ticks the ticking elements (Element::setTicking), compacts the registry's weak side tables once per collector
// cycle and drains the UI states a hot reload carried (CarriedUiStates::tick), and ticking(out), the ticking
// elements' tables.
//
// Internal to the registry's modules, in namespace imlui::registry_detail; `import imlui;` doesn't export it.
// Main thread only.
export module imlui.types.ticking;

import std;

import lua;
import imlui.lua.errors;
import imlui.types.script_object;
import imlui.types.element;
import imlui.types.instance_box;
import imlui.types.property_sync;
import imlui.types.instances;
import imlui.types.carried_ui_states;

export namespace imlui::registry_detail {

/// tick(now): calls Element::tick(now) on the ticking elements of this state, each synced first, so a Timer
/// on a page that isn't rendered still fires and sees its current property values. ui.__tick calls it at
/// the start of every frame.
int libTick(lua::State* state);

/// ticking(out): puts the tables of this state's ticking elements in `out` (a list: what it held past them is
/// cleared) and returns how many. After a container dropped children, ui.__tick looks for the dropped ones among
/// their ancestors, and collects garbage only when it finds one (a dropped Timer then stops right away).
int libTicking(lua::State* state);

/// dropped(el): tells the ticking element whose table is `el` that a container dropped it (Element::dropped()), when
/// ui.__tick found it in a dropped element's tree. Nothing for a table that isn't a ticking element's.
int libDropped(lua::State* state);

} // namespace imlui::registry_detail

module :private;

namespace imlui::registry_detail {

namespace {

/// The loop of libTick. An exception from a tick() is reported, and the other elements still tick.
void tickElements(lua::State* state, double now) {
    // The ids are taken once, so an element that starts ticking in this loop ticks from the next frame on. They go into
    // a buffer kept between frames; a nested call (a tick() that runs imlui.types.tick) finds it taken (moved out,
    // empty) and uses its own.
    static std::vector<std::uint64_t> scratch;
    std::vector<std::uint64_t> ids = std::move(scratch);
    Element::tickingElements(ids);
    lua::State* const main = lua::mainthread(state);
    for (const std::uint64_t id : ids) {
        // A handler that ran in this loop may have destroyed this element (or a GC step collected it), and created
        // another one at its address: the id finds only this element, alive and still ticking.
        Element* e = Element::findTicking(id);
        if (!e || e->luaState() != main) continue;
        const int top = lua::gettop(state);
        if (!e->pushSelf(state)) continue; // the element table is being collected
        // The table is on the stack now, so the element can't be collected while it syncs and ticks.
        Box* b = selfBox(state, top + 1);
        if (b && b->element == e) {
            const InUse inUse{*b};
            syncInstance(state, top + 1, *b);
            if (b->element == e && Element::findTicking(id) == e)
                luaui::reportCxx([e, now] { e->tick(now); }, b->type->name(), ".tick()");
        }
        lua::settop(state, top);
    }
    // Not on an exception (catchCxx reports it): the next frame then allocates a buffer again.
    scratch = std::move(ids);
}

/// Registry key of a weak-valued table whose [1] is a fresh empty table: gone once the collector finished a cycle
/// (it cleared the weak tables' dead entries then). compactSideTables() looks once per cycle.
constexpr const char* cycleSentinelKey = "imlui.gc.cycle";

/// Whether the collector finished a cycle since the last call (true on the first), planting a new sentinel then.
bool collectorCycled(lua::State* state) {
    if (lua::getfield(state, lua::registryIndex, cycleSentinelKey) != lua::Type::Table) {
        lua::pop(state);
        lua::newtable(state);
        lua::createtable(state, 0, 1);
        lua::pushstring(state, "v");
        lua::setfield(state, -2, "__mode");
        lua::setmetatable(state, -2);
        lua::pushvalue(state, -1);
        lua::setfield(state, lua::registryIndex, cycleSentinelKey);
    }
    const bool cycled = lua::rawgeti(state, -1, 1) == lua::Type::Nil;
    lua::pop(state);
    if (cycled) {
        lua::newtable(state);
        lua::rawseti(state, -2, 1);
    }
    lua::pop(state);
    return cycled;
}

/// Shrinks the registry's weak side tables (the element tables' anchors and parents, the objects' links) when their
/// hash parts hold far fewer entries than they have room for. An entry goes when the collector clears it, but Lua
/// shrinks a hash part only when an insertion finds it full: elements made faster than the collector runs (a Loader
/// whose item builds a new page each frame) crowd the table with dead ones, its hash part grows to that crowd, and the
/// next crowd, under a heap made bigger by it, is bigger still. Measured: imlui.anchors at 4096 slots for 4 entries,
/// the Lua heap after a full collection growing by ~12 KB per cycle of the leak suite's popup scenario. Looked at once
/// per collector cycle (right after it cleared the dead entries): a walk over each table's slots, resized only below a
/// quarter full.
void compactSideTables(lua::State* state) {
    if (!collectorCycled(state)) return;
    for (const char* key : {anchorsKey, parentsKey, ScriptObject::linksRegistryKey()}) {
        if (lua::getfield(state, lua::registryIndex, key) == lua::Type::Table) lua::compactHash(state, -1);
        lua::pop(state);
    }
}

} // namespace

int libTick(lua::State* state) {
    const double now = lua::tonumber(state, 1);
    luaui::catchCxx(state, [&] { tickElements(state, now); }, "imlui.types.tick");
    CarriedUiStates::tick(); // the UI states a hot reload carried and no element took go at the load's third frame
    compactSideTables(state);
    return 0;
}

int libDropped(lua::State* state) {
    Box* b = lua::istable(state, 1) ? selfBox(state, 1) : nullptr;
    Element* e = b ? b->element : nullptr;
    if (!e || !e->isTicking()) return 0;
    const InUse inUse{*b};
    luaui::reportCxx([e] { e->dropped(); }, b->type->name(), ".dropped()");
    return 0;
}

int libTicking(lua::State* state) {
    if (!lua::istable(state, 1)) lua::error(state, "imlui.types.ticking: table expected");
    static std::vector<std::uint64_t> scratch; // kept between frames, like tickElements'; this one calls no Lua
    Element::tickingElements(scratch);
    lua::State* const main = lua::mainthread(state);
    lua::Integer n = 0;
    for (const std::uint64_t id : scratch) {
        const Element* e = Element::findTicking(id);
        if (!e || e->luaState() != main || !e->pushSelf(state)) continue;
        lua::rawseti(state, 1, ++n);
    }
    for (lua::Integer i = n + 1; lua::rawgeti(state, 1, i) != lua::Type::Nil; ++i) {
        lua::pop(state);
        lua::pushnil(state);
        lua::rawseti(state, 1, i);
    }
    lua::pop(state);
    lua::pushinteger(state, n);
    return 1;
}

} // namespace imlui::registry_detail
