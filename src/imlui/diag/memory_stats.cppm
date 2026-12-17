// The memory stats: what an imlui app holds now, in one call (memoryStats()) — the process's private memory, ImGui's
// windows, tables, state storage, textures and fonts, the live elements and ScriptObjects, the Lua heap and registry
// references, the image cache, and every store of the cache registry (imlui.diag.cache_registry) with its size and
// bound. Lua reads them through `native.memoryStats()` (pushMemoryStats); the dev overlay (imlui.diag.memory_overlay)
// graphs memoryCounters(), and its warnings (imlui.diag.memory_watch) and the leak suite check them.
//
// Also registers the DSL's own tables (the DSL's timers, watchers, connections, scopes, ...: `ui.__memory()`) as
// `lua.dsl.<name>` stores.
export module imlui.diag.memory_stats;

import std;

import lua;
import imgui;
import imlui.diag.cache_registry;
import imlui.lua.errors;
import imlui.platform.memory;
import imlui.types.element;
import imlui.types.script_object;

export namespace imlui {

/// What the app holds now. Counts of ImGui are the current context's (0 without one), of Lua the state given to
/// memoryStats() (0 without one).
struct MemoryStats {
    // The process (nullopt where the OS can't tell).
    std::optional<std::size_t> privateBytes;      ///< committed private memory (Task Manager's "commit size")
    std::optional<std::size_t> privateWorkingSet; ///< its part in physical memory (Task Manager's "memory")
    std::optional<std::size_t> heapBytes;         ///< allocated in the process's heaps (live blocks, no free space)

    // ImGui.
    int imguiWindows = 0;        ///< g.Windows: never deleted by ImGui itself (imlui.runtime.owned_windows deletes them)
    int imguiTables = 0;         ///< alive in the table pool
    int imguiTableIds = 0;       ///< the pool's ID map (a slot for every table ID it ever held)
    int imguiTabBars = 0;        ///< the tab bar pool's ID map
    int imguiStorageEntries = 0; ///< every window's state storage, together
    int imguiOpenPopups = 0;
    int imguiTextures = 0;          ///< the platform IO's texture list (the font atlas's and the images')
    int imguiFonts = 0;             ///< fonts in the atlas
    int imguiBakedFonts = 0;        ///< a font at one size, discarded ones excluded
    std::size_t fontAtlasBytes = 0; ///< the atlas texture's pixels

    // imlui.
    std::size_t elements = 0;      ///< live Element instances (Element::liveCount())
    std::size_t scriptObjects = 0; ///< live ScriptObjects, elements and singletons included

    // Lua.
    std::size_t luaHeapBytes = 0;    ///< the heap now, garbage not collected yet included
    std::size_t luaRegistryRefs = 0; ///< live registry references (LuaFunction handles, element links): freed slots not

    // The image caches (every one registered, together).
    std::size_t imageBytes = 0;    ///< decoded pixels
    std::size_t imageEntries = 0;  ///< decoded images
    std::size_t imageTextures = 0; ///< textures they hold, released ones waiting for the backend included

    /// Every registered store, in registration order.
    std::vector<diag::CacheInfo> caches;
    int frame = 0; ///< ImGui's frame count when taken
};

/// The stats now. `state`: the app's Lua state, for the Lua counts and the stores in Lua (null: they are 0). Costs a
/// walk of ImGui's windows, the Lua registry and the stores in Lua (their tables' entries): call it a few times a
/// second, not for every element.
[[nodiscard]] MemoryStats memoryStats(lua::State* state = nullptr);

/// One named value of the stats, as the overlay graphs it and the leak suite samples it.
struct MemoryCounter {
    std::string name; ///< "imgui.windows", "lua.heapBytes", "cache.<store>" (entries), "cache.<store>.bytes"
    double value = 0.0;
};
/// The stats as named values: the fields above, then each store's entries (and bytes when it knows them). A store
/// registered several times (two image caches) is summed.
[[nodiscard]] std::vector<MemoryCounter> memoryCounters(const MemoryStats& stats);

/// Pushes the stats as the Lua table `native.memoryStats()` returns (see docs/lua-api.md).
void pushMemoryStats(lua::State* state, const MemoryStats& stats);

} // namespace imlui

module :private;

namespace imlui {

namespace {

// ------------------------------------------------------------------ the DSL's tables

/// The stores `ui.__memory()` reports, by its names, with their bounds.
struct DslTable {
    const char* name;
    diag::Bound bound;
};
constexpr std::array<DslTable, 22> dslTables{{
    {"timers", diag::Bound::ownedByScript()},
    {"frameCallbacks", diag::Bound::ownedByScript()},
    {"lifecycleCallbacks", diag::Bound::ownedByScript()},
    {"watchers", diag::Bound::ownedByScript()},
    {"watchKeys", diag::Bound::ownedByScript()},
    {"stores", diag::Bound::ownedByScript()},
    {"connections", diag::Bound::ownedByElement()},
    {"modelConnections", diag::Bound::ownedByScript()},
    {"appModelHolds", diag::Bound::ownedByScript()},
    {"scopeModelHolds", diag::Bound::ownedByElement()},
    {"inherited", diag::Bound::ownedByElement()},
    {"scopeOf", diag::Bound::ownedByElement()},
    {"ownedFns", diag::Bound::ownedByElement()},
    {"unhandled", diag::Bound::drained()},
    {"tasks", diag::Bound::ownedByScript()},
    {"coScopes", diag::Bound::ownedByScript()},
    {"envCaches", diag::Bound::perState()},
    {"pinned", diag::Bound::drained()},
    {"scopes", diag::Bound::drained()},
    {"reloadStates", diag::Bound::perState()},
    {"uiStateKeys", diag::Bound::ownedByElement()},
    {"reportedProps", diag::Bound::perState()},
}};

/// What `ui.__memory()` returned for one snapshot: called once per snapshot, whichever of its stores asks first.
struct DslCounts {
    lua::State* state = nullptr;
    std::uint64_t snapshot = 0;
    std::vector<std::pair<std::string, std::size_t>> counts;
};
DslCounts dslCounts;          // main thread only
bool dslMemoryFailed = false; // reported once

std::size_t dslCount(const diag::CacheContext& c, std::string_view name) {
    if (!c.state) return 0;
    if (dslCounts.state != c.state || dslCounts.snapshot != c.snapshot || c.snapshot == 0) {
        dslCounts = {.state = c.state, .snapshot = c.snapshot, .counts = {}};
        lua::State* state = c.state;
        const int top = lua::gettop(state);
        bool called = false;
        if (lua::checkstack(state, 6) && lua::rawgetfield(state, lua::registryIndex, "_LOADED") == lua::Type::Table &&
            lua::rawgetfield(state, -1, "imlui") == lua::Type::Table &&
            lua::rawgetfield(state, -1, "__memory") == lua::Type::Function) {
            // It only counts, but it allocates its result: out of memory (or replaced by a script) it fails. Said once
            // (the overlay takes a snapshot a few times a second); the stores read 0 meanwhile.
            called = lua::pcall(state, 0, 1, 0) == lua::ok;
            if (!called && !dslMemoryFailed) {
                dslMemoryFailed = true;
                luaui::reportError("memory stats: ui.__memory() failed: " + lua::toStringAny(state, -1));
            }
        }
        if (called && lua::istable(state, -1)) {
            lua::pushnil(state);
            while (lua::next(state, -2)) {
                if (lua::type(state, -2) == lua::Type::String && lua::isnumber(state, -1))
                    dslCounts.counts.emplace_back(std::string{lua::tostring(state, -2)},
                                                  static_cast<std::size_t>(std::max(0.0, lua::tonumber(state, -1))));
                lua::pop(state);
            }
        }
        lua::settop(state, top);
    }
    for (const auto& [key, n] : dslCounts.counts)
        if (key == name) return n;
    return 0;
}

const bool registeredDsl = [] {
    for (const DslTable& t : dslTables) {
        diag::registerCache(std::string{"lua.dsl."} + t.name, t.bound, [name = t.name](const diag::CacheContext& c) {
            return diag::CacheSize{.entries = dslCount(c, name)};
        });
    }
    return true;
}();

void setField(lua::State* state, const char* key, double v) {
    lua::pushnumber(state, v);
    lua::setfield(state, -2, key);
}

template <class T>
double num(T v) {
    return static_cast<double>(v);
}

} // namespace

MemoryStats memoryStats(lua::State* state) {
    MemoryStats s;
    s.privateBytes = platform::privateBytes();
    s.privateWorkingSet = platform::privateWorkingSet();
    s.heapBytes = platform::heapBytes();
    if (const ImGuiContext* ctx = ImGui::GetCurrentContext()) {
        const ImGuiContext& g = *ctx;
        s.frame = g.FrameCount;
        s.imguiWindows = g.Windows.Size;
        s.imguiTables = g.Tables.GetAliveCount();
        s.imguiTableIds = g.Tables.GetMapSize();
        s.imguiTabBars = g.TabBars.GetMapSize();
        for (const ImGuiWindow* w : g.Windows)
            s.imguiStorageEntries += w->StateStorage.Data.Size;
        s.imguiOpenPopups = g.OpenPopupStack.Size;
        s.imguiTextures = g.PlatformIO.Textures.Size;
        if (const ImFontAtlas* atlas = g.IO.Fonts) {
            s.imguiFonts = atlas->Fonts.Size;
            if (const ImTextureData* tex = atlas->TexData)
                s.fontAtlasBytes = static_cast<std::size_t>(std::max(0, tex->Width)) *
                                   static_cast<std::size_t>(std::max(0, tex->Height)) *
                                   static_cast<std::size_t>(std::max(0, tex->BytesPerPixel));
        }
        s.imguiBakedFonts = imgui::bakedFontCount();
    }
    s.elements = Element::liveCount();
    s.scriptObjects = ScriptObject::liveCount();
    if (state) {
        s.luaHeapBytes = lua::heapBytes(state);
        s.luaRegistryRefs = lua::liveRefs(state);
    }
    s.caches = diag::cacheSnapshot({.state = state});
    for (const diag::CacheInfo& c : s.caches) {
        if (c.name == "image.cache") {
            s.imageBytes += c.size.bytes.value_or(0);
            s.imageEntries += c.size.entries;
        } else if (c.name == "image.textures") {
            s.imageTextures += c.size.entries;
        }
    }
    return s;
}

std::vector<MemoryCounter> memoryCounters(const MemoryStats& s) {
    std::vector<MemoryCounter> out{
        {"process.privateBytes", num(s.privateBytes.value_or(0))},
        {"process.privateWorkingSet", num(s.privateWorkingSet.value_or(0))},
        {"process.heapBytes", num(s.heapBytes.value_or(0))},
        {"imgui.windows", num(s.imguiWindows)},
        {"imgui.tables", num(s.imguiTables)},
        {"imgui.tableIds", num(s.imguiTableIds)},
        {"imgui.tabBars", num(s.imguiTabBars)},
        {"imgui.storageEntries", num(s.imguiStorageEntries)},
        {"imgui.openPopups", num(s.imguiOpenPopups)},
        {"imgui.textures", num(s.imguiTextures)},
        {"imgui.fonts", num(s.imguiFonts)},
        {"imgui.bakedFonts", num(s.imguiBakedFonts)},
        {"imgui.fontAtlasBytes", num(s.fontAtlasBytes)},
        {"imlui.elements", num(s.elements)},
        {"imlui.scriptObjects", num(s.scriptObjects)},
        {"lua.heapBytes", num(s.luaHeapBytes)},
        {"lua.registryRefs", num(s.luaRegistryRefs)},
        {"image.bytes", num(s.imageBytes)},
        {"image.entries", num(s.imageEntries)},
        {"image.textures", num(s.imageTextures)},
    };
    const std::size_t fixed = out.size();
    const auto add = [&](std::string name, double v) {
        const auto it = std::find_if(out.begin() + static_cast<std::ptrdiff_t>(fixed), out.end(),
                                     [&](const MemoryCounter& m) { return m.name == name; });
        if (it != out.end())
            it->value += v;
        else
            out.push_back({std::move(name), v});
    };
    for (const diag::CacheInfo& c : s.caches) {
        add("cache." + c.name, num(c.size.entries));
        if (c.size.bytes) add("cache." + c.name + ".bytes", num(*c.size.bytes));
    }
    return out;
}

void pushMemoryStats(lua::State* state, const MemoryStats& s) {
    lua::checkstack(state, 8);
    lua::createtable(state, 0, 8);

    lua::createtable(state, 0, 3);
    if (s.privateBytes) setField(state, "privateBytes", num(*s.privateBytes));
    if (s.privateWorkingSet) setField(state, "privateWorkingSet", num(*s.privateWorkingSet));
    if (s.heapBytes) setField(state, "heapBytes", num(*s.heapBytes));
    lua::setfield(state, -2, "process");

    lua::createtable(state, 0, 10);
    setField(state, "windows", num(s.imguiWindows));
    setField(state, "tables", num(s.imguiTables));
    setField(state, "tableIds", num(s.imguiTableIds));
    setField(state, "tabBars", num(s.imguiTabBars));
    setField(state, "storageEntries", num(s.imguiStorageEntries));
    setField(state, "openPopups", num(s.imguiOpenPopups));
    setField(state, "textures", num(s.imguiTextures));
    setField(state, "fonts", num(s.imguiFonts));
    setField(state, "bakedFonts", num(s.imguiBakedFonts));
    setField(state, "fontAtlasBytes", num(s.fontAtlasBytes));
    lua::setfield(state, -2, "imgui");

    setField(state, "elements", num(s.elements));
    setField(state, "scriptObjects", num(s.scriptObjects));

    lua::createtable(state, 0, 2);
    setField(state, "heapBytes", num(s.luaHeapBytes));
    setField(state, "registryRefs", num(s.luaRegistryRefs));
    lua::setfield(state, -2, "lua");

    lua::createtable(state, 0, 3);
    setField(state, "bytes", num(s.imageBytes));
    setField(state, "entries", num(s.imageEntries));
    setField(state, "textures", num(s.imageTextures));
    lua::setfield(state, -2, "images");

    // caches[name] = { entries, bytes?, bound, limit? }; a store registered several times is summed.
    lua::createtable(state, 0, static_cast<int>(s.caches.size()));
    for (const diag::CacheInfo& c : s.caches) {
        if (lua::rawgetfield(state, -1, c.name.c_str()) != lua::Type::Table) {
            lua::pop(state);
            lua::createtable(state, 0, 4);
            lua::pushstring(state, diag::boundName(c.bound.kind));
            lua::setfield(state, -2, "bound");
            setField(state, "entries", 0.0);
            lua::pushvalue(state, -1);
            lua::setfield(state, -3, c.name.c_str());
        }
        lua::rawgetfield(state, -1, "entries");
        const double entries = lua::tonumber(state, -1) + num(c.size.entries);
        lua::pop(state);
        setField(state, "entries", entries);
        if (c.size.bytes) {
            lua::rawgetfield(state, -1, "bytes");
            const double bytes = (lua::isnumber(state, -1) ? lua::tonumber(state, -1) : 0.0) + num(*c.size.bytes);
            lua::pop(state);
            setField(state, "bytes", bytes);
        }
        if (const std::optional<std::size_t> limit = diag::hardLimit(c)) setField(state, "limit", num(*limit));
        lua::pop(state);
    }
    lua::setfield(state, -2, "caches");

    setField(state, "frame", num(s.frame));
}

} // namespace imlui
