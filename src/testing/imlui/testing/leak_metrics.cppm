// The leak suite's counters (tests/leak_churn_test.cpp) as a family of functions any test can sample: what ImGui, imlui
// and Lua hold, each counter with how much it may grow between two samples. imlui's leak suite samples them between its
// churn cycles (with the process's heap, which it reads itself), and the skin test kit (imlui.testing.skin_tests)
// around its theme switches. Part of imlui_testing.
//
// What sampleLeakCounters() reads:
//   - ImGui: windows, tables (alive, and the pool's ID map), tab bars, settings, every window's state storage entries
//     and vertex capacity, dock nodes, viewports, open popups, the text input's buffer, textures, the font atlas, its
//     fonts and baked fonts;
//   - imlui, through the memory stats: live elements and ScriptObjects, the image cache, the font checks, and every
//     store of the cache registry (`cache.<name>`), each allowed to grow as its bound says (storeSlack());
//   - Lua: the stack, and what leakLuaProbe() returns: the heap after a full collection, the registry, every table a
//     function of the DSL keeps in an upvalue, and every reachable object (by root, printed to pinpoint, not checked).
//     The probe needs the whole `debug` library (HeadlessFrame::Options::fullDebug).
//
// The samples compare what is live, so take them settled: Lua's garbage collected with frames rendered until its heap
// stops shrinking, and a long idle stretch passed (the leak suite's settle() and age()).
export module imlui.testing.leak_metrics;

import std;

import lua;
import imgui;
import imlui.diag.cache_registry;
import imlui.diag.memory_stats;
import imlui.image.image_cache;
import imlui.theme.font_library;

export namespace imlui::testing {

/// A sampled value and how much it may grow between two samples.
struct LeakMetric {
    std::string name;
    double value = 0.0;
    double slack = 0.0;    ///< growth allowed whatever the cycle count
    double perCycle = 0.0; ///< growth allowed per cycle on top (bytes: allocator noise)
};
using LeakSample = std::vector<LeakMetric>;

/// The Lua side, as one chunk that returns a table of counters by name (`lua.heapBytes`, `lua.registry`,
/// `lua.<upvalue>`, `lua.objects`, ...). Needs the whole `debug` library.
[[nodiscard]] std::string_view leakLuaProbe();

/// How much a registered store may grow between two samples, by its bound: a swept store up to twice what lives, an
/// aged or LRU one by what an age sweep happened to leave, a capped one up to its cap; one owned by its elements or the
/// script, or drained, by a few. Bytes of a budget: none; the bytes of another store: unchecked (infinity).
[[nodiscard]] double storeSlack(const diag::CacheInfo& c, double value, bool bytes);

/// The registered stores over their declared hard bound (a cap, an LRU cap, a budget), each described.
[[nodiscard]] std::vector<std::string> boundViolations(const MemoryStats& stats);

/// Appends ImGui's, imlui's and Lua's counters (see above) to `out`, reading Lua through `state` (its stack left as
/// it was) and the image cache `images`. What can't be read, and every store over its bound, is added to `problems`.
void sampleLeakCounters(LeakSample& out, lua::State* state, const ImageCache& images,
                        std::vector<std::string>& problems);

/// A counter that grew past its allowance between two samples.
struct LeakGrowth {
    std::string name;
    double before = 0.0;
    double after = 0.0;
    double allowed = 0.0;
};
/// The counters of `after` that grew past their allowance since `before` (their slack plus perCycle per cycle, over
/// `cycles` cycles); a counter `before` lacks counts from 0.
[[nodiscard]] std::vector<LeakGrowth> leakGrowth(const LeakSample& before, const LeakSample& after, int cycles);

} // namespace imlui::testing

module :private;

namespace imlui::testing {

namespace {

constexpr std::string_view leakProbeSource = R"(
    collectgarbage(); collectgarbage()
    local out = { ["lua.heapBytes"] = collectgarbage("count") * 1024 }
    local n = 0
    for _ in next, debug.getregistry() do n = n + 1 end
    out["lua.registry"] = n
    local seen, named = {}, {}
    local function count(t) local c = 0 for _ in next, t do c = c + 1 end return c end
    local visit
    local function scanFunction(f, depth)
        if seen[f] then return end
        seen[f] = true
        for i = 1, 255 do
            local name, v = debug.getupvalue(f, i)
            if not name then break end
            if type(v) == "table" and not seen[v] and name:match("^%l") then
                seen[v] = true
                local key = "lua." .. name
                while named[key] do key = key .. "'" end
                named[key] = v
                if depth > 0 then visit(v, depth - 1) end
            elseif type(v) == "function" and depth > 0 then
                scanFunction(v, depth - 1)
            end
        end
    end
    visit = function(t, depth)
        for _, v in next, t do
            if type(v) == "function" then scanFunction(v, depth) end
        end
    end
    local ui = require("imlui")
    seen[ui] = true
    visit(ui, 2)
    -- Each table's entries, and those of the tables inside it two levels down (a watcher's records under its proxy
    -- and key), each table counted once.
    local counted = {}
    local function deep(t, depth)
        if counted[t] then return 0 end
        counted[t] = true
        local c = 0
        for k, v in next, t do
            c = c + 1
            if depth > 0 and type(v) == "table" and not seen[v] then c = c + deep(v, depth - 1) end
            if depth > 0 and type(k) == "table" and not seen[k] then c = c + deep(k, depth - 1) end
        end
        return c
    end
    for key, t in next, named do out[key] = count(t); out[key .. ".deep"] = deep(t, 2) end
    -- The registry's tables (the C++ side's: the element links, the listeners, the models), by their string keys; the
    -- tables under integer keys (references) together.
    local refs = 0
    for k, v in next, debug.getregistry() do
        if type(v) == "table" and not seen[v] then
            if type(k) == "string" then out["lua.registry." .. k] = deep(v, 2) else refs = refs + deep(v, 2) end
        end
    end
    out["lua.registry.refs"] = refs
    -- Everything reachable, each object counted under the first root that reaches it: the named upvalue tables, then
    -- the registry's entries. What grows and isn't in a table counted above (closures, coroutines, strings, userdata)
    -- shows up here, under the root that holds it.
    local reached = {}
    local running = coroutine.running()
    local function reach(root)
        local n, stack = 0, { root }
        while #stack > 0 do
            local o = table.remove(stack)
            local t = type(o)
            if (t == "table" or t == "function" or t == "userdata" or t == "thread" or t == "string") and not reached[o] then
                reached[o] = true
                n = n + 1
                if t == "table" then
                    for k, v in next, o do stack[#stack + 1] = k; stack[#stack + 1] = v end
                    stack[#stack + 1] = getmetatable(o)
                elseif t == "function" then
                    for i = 1, 255 do
                        local name, v = debug.getupvalue(o, i)
                        if not name then break end
                        stack[#stack + 1] = v
                    end
                elseif t == "userdata" then
                    stack[#stack + 1] = debug.getmetatable(o)
                    stack[#stack + 1] = debug.getuservalue(o)
                elseif t == "thread" and o ~= running then
                    for level = 0, 200 do
                        if not debug.getinfo(o, level, "l") then break end
                        for i = 1, 255 do
                            local name, v = debug.getlocal(o, level, i)
                            if not name then break end
                            stack[#stack + 1] = v
                        end
                    end
                end
            end
        end
        return n
    end
    reached[out] = true; reached[seen] = true; reached[named] = true; reached[counted] = true
    local total = 0
    for key, t in next, named do out[key .. ".reach"] = reach(t); total = total + out[key .. ".reach"] end
    for k, v in next, debug.getregistry() do
        local key = "lua.reach." .. (type(k) == "string" and k or type(k))
        local n = reach(v)
        out[key] = (out[key] or 0) + n
        total = total + n
    end
    out["lua.objects"] = total
    return out)";

} // namespace

std::string_view leakLuaProbe() { return leakProbeSource; }

double storeSlack(const diag::CacheInfo& c, double value, bool bytes) {
    if (bytes && c.bound.kind != diag::BoundKind::Budget) return std::numeric_limits<double>::infinity();
    switch (c.bound.kind) {
    case diag::BoundKind::Swept: return std::max(static_cast<double>(c.bound.limit), value) + 16.0;
    case diag::BoundKind::Lru:
    case diag::BoundKind::Age: return 64.0;
    case diag::BoundKind::Cap: return std::max(4.0, static_cast<double>(c.bound.limit));
    case diag::BoundKind::Budget: return bytes ? 0.0 : 4.0;
    case diag::BoundKind::PerState: return 8.0;
    default: return c.name.starts_with("lua.") ? 8.0 : 4.0;
    }
}

std::vector<std::string> boundViolations(const MemoryStats& stats) {
    std::vector<std::string> out;
    for (const diag::CacheInfo& c : stats.caches)
        if (diag::overBound(c))
            out.push_back(std::format("cache {} holds {} over its {} bound of {}", c.name, diag::boundedSize(c),
                                      diag::boundName(c.bound.kind), diag::hardLimit(c).value_or(0)));
    return out;
}

void sampleLeakCounters(LeakSample& out, lua::State* state, const ImageCache& images,
                        std::vector<std::string>& problems) {
    const auto add = [&](std::string name, double value, double slack = 4.0, double perCycle = 0.0) {
        out.push_back({std::move(name), value, slack, perCycle});
    };
    ImGuiContext& g = *ImGui::GetCurrentContext();
    add("imgui.windows", g.Windows.Size);
    add("imgui.windowsById", g.WindowsById.Data.Size);
    add("imgui.tables", g.Tables.GetAliveCount());
    // ImPool keeps a map slot (8 bytes) for every table ID it ever held, deleted ones too: grows by the IDs of the
    // tables made and deleted (an ImGui limit, tiny), so allowed up to a few per cycle.
    add("imgui.tableIdMap", g.Tables.GetMapSize(), 4.0, 8.0);
    add("imgui.tabBars", g.TabBars.GetMapSize());
    int settings = 0;
    for (auto* w = g.SettingsWindows.begin(); w; w = g.SettingsWindows.next_chunk(w))
        ++settings;
    add("imgui.settingsWindows", settings);
    settings = 0;
    for (auto* t = g.SettingsTables.begin(); t; t = g.SettingsTables.next_chunk(t))
        ++settings;
    add("imgui.settingsTables", settings);
    int storage = 0;
    int drawCapacity = 0;
    for (ImGuiWindow* w : g.Windows) {
        storage += w->StateStorage.Data.Size;
        drawCapacity += w->DrawList->VtxBuffer.Capacity;
    }
    add("imgui.windowStorage", storage, 16.0);
    add("imgui.windowVertexCapacity", drawCapacity, 64.0 * 1024);
    add("imgui.dockNodes", g.DockContext.Nodes.Data.Size);
    add("imgui.viewports", g.Viewports.Size);
    add("imgui.openPopups", g.OpenPopupStack.Size);
    add("imgui.inputTextCapacity", g.InputTextState.TextA.Capacity, 4096.0);
    add("imgui.textures", ImGui::GetPlatformIO().Textures.Size);
    ImFontAtlas* atlas = g.IO.Fonts;
    add("font.atlasPixels",
        atlas->TexData ? static_cast<double>(atlas->TexData->Width) * static_cast<double>(atlas->TexData->Height) : 0.0,
        4.0 * 1024 * 1024);
    add("font.atlasFonts", atlas->Fonts.Size);
    add("font.baked", imgui::bakedFontCount(), 32.0);

    // imlui, through the memory stats: the live objects, and every store of the cache registry (a new store is sampled
    // as soon as it registers), each allowed to grow as its bound says.
    const MemoryStats stats = memoryStats(state);
    add("imlui.elements", static_cast<double>(stats.elements));
    add("imlui.scriptObjects", static_cast<double>(stats.scriptObjects));
    add("imlui.images", static_cast<double>(images.names().size()));
    add("imlui.imageBytes", static_cast<double>(stats.imageBytes), 0.0);
    add("imlui.imageTextures", static_cast<double>(stats.imageTextures));
    add("imlui.fontChecks", static_cast<double>(fontCheckCount()));
    std::map<std::string, const diag::CacheInfo*> stores;
    for (const diag::CacheInfo& c : stats.caches)
        stores.emplace(c.name, &c);
    for (const MemoryCounter& c : memoryCounters(stats)) {
        if (!c.name.starts_with("cache.")) continue;
        const bool bytes = c.name.ends_with(".bytes");
        const std::string store = c.name.substr(6, bytes ? c.name.size() - 12 : std::string::npos);
        const auto it = stores.find(store);
        if (it == stores.end()) continue;
        add(c.name, c.value, storeSlack(*it->second, c.value, bytes));
    }
    std::ranges::move(boundViolations(stats), std::back_inserter(problems));

    // Printed to pinpoint what grows, not checked.
    constexpr double info = std::numeric_limits<double>::infinity();
    if (!state) return;
    const int top = lua::gettop(state);
    add("lua.stackTop", top, 0.0); // a C++ caller that leaves values on the state's stack
    if (lua::loadbuffer(state, leakProbeSource, "=leak probe") == lua::ok && lua::pcall(state, 0, 1, 0) == lua::ok) {
        std::vector<std::pair<std::string, double>> values;
        lua::pushnil(state);
        while (lua::next(state, -2)) {
            values.emplace_back(std::string{lua::tostring(state, -2)}, lua::tonumber(state, -1));
            lua::pop(state);
        }
        std::ranges::sort(values);
        for (auto& [name, value] : values) {
            if (name == "lua.heapBytes")
                add(name, value, 128.0 * 1024, 128.0);
            else if (name == "lua.objects")
                add(name, value, 64.0);
            else if (name.ends_with(".deep") || name.ends_with(".reach") || name.starts_with("lua.registry.") ||
                     name.starts_with("lua.reach."))
                add(name, value, info); // which root an object counts under depends on the traversal order
            else
                add(name, value, 8.0);
        }
    } else {
        problems.push_back(std::format("the Lua probe failed: {}", lua::toStringAny(state, -1)));
    }
    lua::settop(state, top);
}

std::vector<LeakGrowth> leakGrowth(const LeakSample& before, const LeakSample& after, int cycles) {
    std::vector<LeakGrowth> out;
    for (const LeakMetric& m : after) {
        const auto it = std::ranges::find(before, m.name, &LeakMetric::name);
        const double start = it == before.end() ? 0.0 : it->value;
        const double allowed = m.slack + m.perCycle * cycles;
        if (m.value - start > allowed) out.push_back({m.name, start, m.value, allowed});
    }
    return out;
}

} // namespace imlui::testing
