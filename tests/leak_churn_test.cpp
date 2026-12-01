// The leak suite (ctest label `leak`): churn scenarios that build and drop the same kind of UI over and over, sample
// every structure that could grow with it after a warm-up and again at the end, and fail when one kept growing. What
// is sampled (sample()): the process's heap (the debug CRT's live bytes in a debug build, else the private bytes), the
// ImGui context (windows, tables, tab bars, settings, window storage, dock nodes, textures, the font atlas and its
// baked fonts), imlui through the memory stats (live elements and ScriptObjects, the image cache, and every store of the
// cache registry: the layout, culling, presence and transition caches, the main timers and posts, the windows waiting
// for deletion, the font library, ..., each also checked against its declared bound) and Lua (the heap after a full
// collection, the registry, and every table the DSL keeps in an upvalue: timers, watchers, connections, tasks, ...).
//
// Each scenario runs `warm` cycles, samples, runs `cycles` more and samples again; a count may grow by its slack, a
// byte count by its slack plus a few bytes per cycle (allocator noise, a vector that doubled once). The samples are
// printed, so `ctest -L leak -V` shows what each scenario holds. The default run is short (a few seconds a
// scenario); IMLUI_LEAK_CYCLES=<n> runs n cycles per scenario instead (the long mode: say 2000), which a slow leak
// (bytes per cycle) can't hide from.
//
// The scenarios: elements of every built-in type created and destroyed (If, Loader, Repeater, ListView, TabBar) under
// both designs and both modes; popups, menus, tooltips, snackbars, dialogs and drawers opened and closed; hover, press
// and focus on elements that then die; windows created, docked, reset and destroyed; zoom, fontScale and theme
// switches; window resizes, scrolling, touch flings and pinches; hot reloads, failed ones too, with a singleton; and
// futures, timers, watchers, connections and storage made and dropped in bulk.
#include <gtest/gtest.h>

#if defined(_WIN32) && defined(_DEBUG)
#define IMLUI_LEAK_TRACE 1
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <crtdbg.h>
#include <windows.h>
#include <dbghelp.h>
#pragma comment(lib, "dbghelp.lib")
#endif
// Under AddressSanitizer (the clang-asan presets) the process's memory says nothing about the heap: freed blocks wait
// in ASan's quarantine (up to 256 MiB) and every allocation has shadow memory, so the byte measurements are skipped.
#if defined(__has_feature)
#if __has_feature(address_sanitizer)
#define IMLUI_TEST_ASAN 1
#endif
#endif
#ifndef IMLUI_TEST_ASAN
#define IMLUI_TEST_ASAN 0
#endif

import std;

import lua;
import imgui;
import imlui.diag.cache_registry;
import imlui.diag.memory_stats;
import imlui.lua.errors;
import imlui.platform.memory;
import imlui.theme.dpi;
import imlui.theme.font_library;
import imlui.theme.theme;
import imlui.types.future;
import imlui.types.script_object;
import imlui.types.type_builder;
import imlui.ui.background;
import imlui.ui.culling;
import imlui.ui.layout_cache;
import imlui.ui.main_thread;
import imlui.ui.main_timers;
import imlui.ui.owned_windows;
import imlui.ui.presence;
import imlui.ui.transition;
import imlui.test.headless_frame;
import imlui.test.temp_dir;

using namespace imlui;

namespace {

// ------------------------------------------------------------------ samples

/// The cycles a scenario runs after its warm-up: IMLUI_LEAK_CYCLES when set (the long mode), else `defaultCycles`.
int cycleCount(int defaultCycles) {
    // getenv is deprecated by MSVC's CRT; the tests touch the environment from one thread only.
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wdeprecated-declarations"
    const char* env = std::getenv("IMLUI_LEAK_CYCLES");
#pragma clang diagnostic pop
    const int n = env ? std::atoi(env) : 0;
    return n > 0 ? n : defaultCycles;
}

/// A sampled value and how much it may grow between the samples.
struct Metric {
    std::string name;
    double value = 0.0;
    double slack = 0.0;    ///< growth allowed whatever the cycle count
    double perCycle = 0.0; ///< growth allowed per cycle on top (bytes: allocator noise)
};
using Sample = std::vector<Metric>;

/// IMLUI_LEAK_TRACE=1 (debug builds on Windows): the allocations a scenario's second half made and didn't free are
/// grouped by their call stacks, and the biggest groups printed with their source lines: where a growth comes from.
/// A debug CRT allocation hook records each allocation's request number, size and stack in a fixed table (it must not
/// allocate), and forgets it when it is freed.
class AllocationTrace {
public:
    static bool enabled() {
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wdeprecated-declarations"
        const char* env = std::getenv("IMLUI_LEAK_TRACE");
#pragma clang diagnostic pop
        return env && *env == '1';
    }
#if IMLUI_LEAK_TRACE
    /// Allocates the record table (~60 MB) before the samples, so they don't count it.
    static void prepare() { (void)table(); }
    static void start() {
        auto& t = table();
        std::ranges::fill(t.slots, Slot{});
        t.dropped = 0;
        t.previous = _CrtSetAllocHook(&hook);
        t.on = true;
    }
    /// Stops recording and prints the `top` biggest groups of what is still allocated.
    static void stopAndReport(int top) {
        auto& t = table();
        t.on = false;
        _CrtSetAllocHook(t.previous);
        struct Group {
            std::size_t bytes = 0;
            std::size_t count = 0;
            const Slot* sample = nullptr;
        };
        std::map<std::uint64_t, Group> groups;
        for (const Slot& slot : t.slots) {
            if (slot.request <= 0) continue;
            Group& g = groups[slot.hash];
            g.bytes += slot.size;
            ++g.count;
            g.sample = &slot;
        }
        std::vector<Group> sorted;
        for (auto& [hash, g] : groups)
            sorted.push_back(g);
        std::ranges::sort(sorted, std::greater<>{}, &Group::bytes);
        HANDLE process = GetCurrentProcess();
        SymSetOptions(SYMOPT_LOAD_LINES | SYMOPT_UNDNAME | SYMOPT_DEFERRED_LOADS);
        SymInitialize(process, nullptr, TRUE);
        std::printf("[leak] trace: %zu allocations left by the second half (%zu not recorded: table full)\n",
                    std::ranges::count_if(t.slots, [](const Slot& x) { return x.request > 0; }), t.dropped);
        for (int i = 0; i < top && i < static_cast<int>(sorted.size()); ++i) {
            std::printf("[leak] trace: %zu bytes in %zu blocks\n", sorted[std::size_t(i)].bytes,
                        sorted[std::size_t(i)].count);
            const Slot& slot = *sorted[std::size_t(i)].sample;
            int shown = 0;
            for (int f = 0; f < slot.frames && shown < 10; ++f) {
                alignas(SYMBOL_INFO) char buffer[sizeof(SYMBOL_INFO) + 256]{};
                auto* symbol = reinterpret_cast<SYMBOL_INFO*>(buffer);
                symbol->SizeOfStruct = sizeof(SYMBOL_INFO);
                symbol->MaxNameLen = 255;
                const auto address = reinterpret_cast<DWORD64>(slot.stack[f]);
                if (!SymFromAddr(process, address, nullptr, symbol)) continue;
                const std::string_view name{symbol->Name};
                if (name.starts_with("_malloc") || name.starts_with("_calloc") || name.starts_with("_realloc") ||
                    name.starts_with("heap_alloc") || name.starts_with("operator new") || name.starts_with("malloc") ||
                    name.starts_with("realloc") || name.find("AllocationTrace") != std::string_view::npos)
                    continue;
                IMAGEHLP_LINE64 line{};
                line.SizeOfStruct = sizeof line;
                DWORD offset = 0;
                if (SymGetLineFromAddr64(process, address, &offset, &line))
                    std::printf("[leak] trace:     %s (%s:%lu)\n", symbol->Name, line.FileName, line.LineNumber);
                else
                    std::printf("[leak] trace:     %s\n", symbol->Name);
                ++shown;
            }
        }
        SymCleanup(process);
        std::fflush(stdout);
    }

private:
    static constexpr int maxFrames = 24;
    struct Slot {
        long request = 0; ///< 0: free; -1: freed (a tombstone)
        std::size_t size = 0;
        std::uint64_t hash = 0;
        int frames = 0;
        void* stack[maxFrames]{};
    };
    static constexpr std::size_t slotCount = std::size_t{1} << 18;
    struct Table {
        std::vector<Slot> slots = std::vector<Slot>(slotCount);
        std::atomic_flag lock;
        bool on = false;
        std::size_t dropped = 0;
        _CRT_ALLOC_HOOK previous = nullptr;
    };
    static Table& table() {
        static auto* const t = new Table; // never deleted
        return *t;
    }
    static std::size_t slotOf(long request) { return (static_cast<std::size_t>(request) * 0x9E3779B1u) % slotCount; }

    static void record(long request, std::size_t size) {
        auto& t = table();
        Slot slot;
        slot.request = request;
        slot.size = size;
        slot.frames = CaptureStackBackTrace(2, maxFrames, slot.stack, nullptr);
        for (int f = 0; f < slot.frames; ++f)
            slot.hash = (slot.hash ^ reinterpret_cast<std::uintptr_t>(slot.stack[f])) * 0x100000001B3ull;
        while (t.lock.test_and_set(std::memory_order_acquire)) {}
        std::size_t i = slotOf(request);
        std::size_t probes = 0;
        while (t.slots[i].request > 0 && probes++ < slotCount)
            i = (i + 1) % slotCount;
        if (probes < slotCount)
            t.slots[i] = slot;
        else
            ++t.dropped;
        t.lock.clear(std::memory_order_release);
    }
    static void forget(void* data) {
        long request = 0;
        if (!data || !_CrtIsMemoryBlock(data, static_cast<unsigned>(_msize_dbg(data, _NORMAL_BLOCK)), &request, nullptr,
                                        nullptr))
            return;
        auto& t = table();
        while (t.lock.test_and_set(std::memory_order_acquire)) {}
        std::size_t i = slotOf(request);
        for (std::size_t probes = 0; t.slots[i].request != 0 && probes < slotCount; ++probes) {
            if (t.slots[i].request == request) {
                t.slots[i].request = -1;
                break;
            }
            i = (i + 1) % slotCount;
        }
        t.lock.clear(std::memory_order_release);
    }
    static int __cdecl hook(int type, void* data, std::size_t size, int blockType, long request, const unsigned char*,
                            int) {
        if (!table().on || blockType == _CRT_BLOCK) return TRUE;
        if (type == _HOOK_FREE || type == _HOOK_REALLOC) forget(data);
        if (type == _HOOK_ALLOC || type == _HOOK_REALLOC) record(request, size);
        return TRUE;
    }
#else
    static void prepare() {}
    static void start() {}
    static void stopAndReport(int) {}
#endif
};

/// The heap's live bytes: the debug CRT's count of its blocks (exact) in a debug build, else the private bytes.
double heapBytes() {
#if defined(_WIN32) && defined(_DEBUG)
    _CrtMemState state{};
    _CrtMemCheckpoint(&state);
    std::size_t bytes = 0;
    for (const std::size_t size : state.lSizes)
        bytes += size;
    return static_cast<double>(bytes);
#else
    return static_cast<double>(platform::privateBytes().value_or(0));
#endif
}

/// The Lua side, as one script: the heap after a full collection, the registry's entries, and the entries of each
/// table an imlui.lua function keeps in an upvalue (found from the `ui` table, through the functions' upvalues and
/// the functions in those tables, two levels down), by its local name. Needs the whole debug library (fullDebug).
constexpr std::string_view luaProbe = R"(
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

/// How much a registered store may grow over a scenario's second half, by its bound: a swept store up to twice what
/// lives, an aged or LRU one by what an age sweep happened to leave, a capped one up to its cap; one owned by its
/// elements or the script, or drained, by a few (what the samples' frames happened to hold). Bytes of a budget: none.
double storeSlack(const diag::CacheInfo& c, double value, bool bytes) {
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

/// The registered stores over their declared hard bound (a cap, an LRU cap, a budget): each one a failure, whatever
/// the scenario.
std::vector<std::string> boundViolations(const MemoryStats& stats) {
    std::vector<std::string> out;
    for (const diag::CacheInfo& c : stats.caches)
        if (diag::overBound(c))
            out.push_back(std::format("cache {} holds {} over its {} bound of {}", c.name, diag::boundedSize(c),
                                      diag::boundName(c.bound.kind), diag::hardLimit(c).value_or(0)));
    return out;
}

/// A singleton that survives the reloads: a property, a signal, a method with a future.
class Service final : public ScriptObject {
public:
    static void declare(TypeBuilder<Service>& type) {
        type.property("count", &Service::count).signal("onTick").method("later", &Service::later);
    }
    Future<int> later(int x) {
        auto [promise, future] = makePromise<int>();
        m_promises.push_back(std::move(promise)); // pending until the singleton lets it go
        if (m_promises.size() > 4) m_promises.erase(m_promises.begin());
        (void)x;
        return future;
    }
    [[nodiscard]] int count() const { return m_count; }
    void tick() {
        ++m_count;
        notify("count");
        emit("onTick", m_count);
    }

private:
    int m_count = 0;
    std::vector<Promise<int>> m_promises;
};

class LeakChurnTest : public ::testing::Test {
protected:
    void SetUp() override {
        ImGui::GetIO().ConfigFlags |= ImGuiConfigFlags_DockingEnable;
        m_h.types().registerSingleton("service", m_service);
        m_h.start();
    }
    void TearDown() override {
        setZoom(1.0f);
        setContentScale(1.0f);
        setTheme(Theme{});
        applyPendingTheme();
    }

    void run(std::string_view code) { ASSERT_EQ(m_h.run(code), "") << code; }

    /// One frame as the Engine renders it: the pending theme (and a changed scale) applied first.
    void frame(int count = 1) {
        for (int i = 0; i < count; ++i) {
            runPosted(); // the functions posted to the main thread, as the Engine's loop runs them between frames
            if (!applyPendingTheme() && dpiScale() != m_themeScale) reapplyTheme();
            m_themeScale = dpiScale();
            m_h.renderFrame("root");
        }
    }

    /// Lua's garbage collected and frames rendered until the Lua heap stops shrinking: what the last cycle dropped
    /// dies, and its windows go. It takes rounds: a collection destroys the elements whose tables died (finalizers),
    /// and what they held (their children's tables, released by the C++ side) dies at the next one.
    void settle(int frames = 2) {
        lua::State* state = m_h.state();
        double last = -1.0;
        for (int round = 0; round < 32; ++round) {
            run("collectgarbage(); collectgarbage()");
            frame(frames);
            run("collectgarbage(); collectgarbage()");
            double now = -2.0;
            if (lua::loadbuffer(state, "return collectgarbage('count')", "=heap") == lua::ok &&
                lua::pcall(state, 0, 1, 0) == lua::ok)
                now = lua::tonumber(state, -1);
            lua::pop(state);
            if (now == last) break;
            last = now;
        }
    }

    /// A long idle stretch passes: 1000 frames and a minute go by (the frame counters moved on, the clock advanced),
    /// and a few frames are rendered. The caches that keep what was used within so many frames and seconds (the
    /// layout cache, the animated values, ImGui's compaction of unused windows) drop what died, so the samples
    /// compare what is live, not where an age sweep happened to be.
    void age() {
        ImGuiContext& g = *ImGui::GetCurrentContext();
        g.FrameCount += 1000;
        g.FrameCountEnded += 1000;
        g.FrameCountRendered += 1000;
        m_h.advanceTime(61.0);
        frame(3);
    }

    Sample sample() {
        settle();
        age();
        settle();
        Sample s;
        const auto add = [&](std::string name, double value, double slack = 4.0, double perCycle = 0.0) {
            s.push_back({std::move(name), value, slack, perCycle});
        };
#if !IMLUI_TEST_ASAN
        add("heap.bytes", heapBytes(), 256.0 * 1024, 256.0);
        add("process.privateBytes", static_cast<double>(platform::privateBytes().value_or(0)), 4.0 * 1024 * 1024,
            4096.0);
#endif

        ImGuiContext& g = *ImGui::GetCurrentContext();
        add("imgui.windows", g.Windows.Size);
        add("imgui.windowsById", g.WindowsById.Data.Size);
        add("imgui.tables", g.Tables.GetAliveCount());
        // ImPool keeps a map slot (8 bytes) for every table ID it ever held, deleted ones too: grows by the IDs of
        // the tables made and deleted (an ImGui limit, tiny), so allowed up to a few per cycle.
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
        add("font.atlasPixels", atlas->TexData ? double(atlas->TexData->Width) * atlas->TexData->Height : 0.0,
            4.0 * 1024 * 1024);
        add("font.atlasFonts", atlas->Fonts.Size);
        add("font.baked", imgui::bakedFontCount(), 32.0);

        // imlui, through the memory stats: the live objects, and every store of the cache registry (a new store is
        // sampled as soon as it registers), each allowed to grow as its bound says.
        const MemoryStats stats = memoryStats(m_h.state());
        add("imlui.elements", static_cast<double>(stats.elements));
        add("imlui.scriptObjects", static_cast<double>(stats.scriptObjects));
        add("imlui.images", static_cast<double>(m_h.images().names().size()));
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
        for (const std::string& v : boundViolations(stats))
            ADD_FAILURE() << m_scenario << ": " << v;

        // Printed to pinpoint what grows, not checked.
        constexpr double info = std::numeric_limits<double>::infinity();
        lua::State* state = m_h.state();
        const int top = lua::gettop(state);
        add("lua.stackTop", top, 0.0); // a C++ caller that leaves values on the state's stack
        if (lua::loadbuffer(state, luaProbe, "=leak probe") == lua::ok && lua::pcall(state, 0, 1, 0) == lua::ok) {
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
            ADD_FAILURE() << "the Lua probe failed: " << lua::toStringAny(state, -1);
        }
        lua::settop(state, top);
        return s;
    }

    /// Runs `step` (one cycle: build, drop, render) `warm` times, samples, runs it `cycles()` more times, samples
    /// again, prints both and fails for every metric that grew past its allowance. `scale` multiplies the slack of the
    /// counts (a scenario whose steady state moves more).
    void churn(std::string_view scenario, int warm, int defaultCycles, const std::function<void(int)>& step) {
        m_scenario = scenario;
        if (AllocationTrace::enabled()) AllocationTrace::prepare();
        int i = 0;
        for (; i < warm; ++i)
            step(i);
        const Sample first = sample();
        const int half = std::max(1, cycleCount(defaultCycles) / 2);
        for (int end = i + half; i < end; ++i)
            step(i);
        const Sample mid = sample();
        const bool trace = AllocationTrace::enabled();
        if (trace) AllocationTrace::start();
        for (int end = i + half; i < end; ++i)
            step(i);
        const Sample last = sample();
        if (trace) AllocationTrace::stopAndReport(30);
        report(scenario, half, first, mid, last);
        for (const std::string& e : luaui::errors())
            ADD_FAILURE() << scenario << ": script error: " << e;
    }

    /// Prints the three samples and checks the growth over the second half: a cache that fills during the first half
    /// and stays (a font baked at each zoom, an IdMap that doubled) passes, a leak grows in both halves. A metric in
    /// m_known is printed as KNOWN instead of failing.
    void report(std::string_view scenario, int half, const Sample& first, const Sample& mid, const Sample& last) {
        std::printf("[leak] %.*s: 2 x %d cycles\n", int(scenario.size()), scenario.data(), half);
        std::printf("[leak]   %-34s %14s %14s %14s %12s\n", "metric", "warm", "mid", "end", "per cycle");
        const auto valueIn = [](const Sample& s, const std::string& name) {
            const auto it = std::ranges::find(s, name, &Metric::name);
            return it == s.end() ? 0.0 : it->value;
        };
        for (const Metric& m : mid) {
            const double start = valueIn(first, m.name);
            const double end = valueIn(last, m.name);
            const double growth = end - m.value;
            const double allowed = m.slack + m.perCycle * half;
            const auto known = m_known.find(m.name);
            const bool failing = growth > allowed;
            std::printf("[leak]   %-34s %14.0f %14.0f %14.0f %12.2f%s\n", m.name.c_str(), start, m.value, end,
                        growth / half, failing ? (known != m_known.end() ? "  KNOWN" : "  GROWS") : "");
            if (failing && known == m_known.end())
                ADD_FAILURE() << scenario << ": " << m.name << " grew from " << m.value << " to " << end << " over "
                              << half << " cycles (" << growth / half << " per cycle; " << start << " at the warm-up)";
        }
        for (const auto& [name, why] : m_known)
            std::printf("[leak]   known: %s: %s\n", name.c_str(), why.c_str());
        std::fflush(stdout);
    }

    /// Metrics that grow for a reason reported but not fixed yet: name -> why (printed with the samples).
    std::map<std::string, std::string> m_known;
    /// Destroyed after m_h: drops what closing its state posted (a promise's cancellation), as the Engine's shutdown
    /// does, so the exit-time leak report finds nothing queued.
    struct DropPosts {
        DropPosts() = default;
        ~DropPosts() { clearPosted(); }
        DropPosts(const DropPosts&) = delete;
        DropPosts& operator=(const DropPosts&) = delete;
        DropPosts(DropPosts&&) = delete;
        DropPosts& operator=(DropPosts&&) = delete;
    } m_dropPosts;
    std::string m_scenario; ///< churn()'s, for the bound check's failures
    test::TempDir m_storage;
    test::HeadlessFrame m_h{test::HeadlessFrame::Options{
        .builtins = true, .fullDebug = true, .storageDir = m_storage.path(), .textureBackend = true}};
    float m_themeScale = 0.0f;
    std::shared_ptr<Service> m_service = std::make_shared<Service>(); ///< `service`, outlives the reloads
};

/// The designs and modes the element scenarios run under.
struct Look {
    const char* name;
    const char* theme;
};
constexpr std::array<Look, 4> looks{{
    {"material light", R"(theme { design = "material", dark = false })"},
    {"material dark", R"(theme { design = "material", dark = true })"},
    {"fluent light", R"(theme { design = "fluent", dark = false })"},
    {"fluent dark", R"(theme { design = "fluent", dark = true })"},
}};

/// A page with an element of every built-in visual type (and Timer), its ids and data made from `s.gen`, so each
/// generation is new elements with new IDs.
constexpr std::string_view everyElement = R"(
    s = state { gen = 0, on = true, tab = 1, page = 1, value = 0.5, text = "abc" }
    local function g(x) return x .. "#" .. s.gen end
    function page()
        local gen = s.gen
        return Column {
            Row { Text { g("text") }, Label { text = g("label") }, Icon { "home" }, Link { text = g("link") },
                  Spacer {}, Divider {}, Separator {} },
            Row { Button { text = g("button") }, IconButton { icon = "add" }, Checkbox { text = g("check") },
                  Switch { text = "sw" }, RadioGroup { model = { "a", "b" } }, RadioButton { text = "r" },
                  Chip { text = g("chip") }, SegmentedButton { model = { "x", "y" } } },
            Row { Slider { value = bind(s, "value") }, SpinBox { value = gen % 10 },
                  ComboBox { model = { g("one"), g("two") } }, ColorPicker { color = "#336699" } },
            Row { TextField { text = bind(s, "text"), label = g("field") }, TextArea { label = g("area"), height = 60 } },
            Row { ProgressBar { value = 0.3 }, CircularProgress { value = 0.6 }, BusyIndicator {},
                  Timer { interval = 1000, running = true } },
            Grid { columns = 3, Card { width = 60, height = 30 }, Card { width = 60, height = 30 },
                   Box { width = 60, height = 30 } },
            ScrollView { height = 80, Column { height = 300, Text { g("scrolled") } } },
            ListView { height = 120,
                       model = function() local t = {} for i = 1, 20 do t[i] = gen * 100 + i end return t end,
                       key = function(n) return n end,
                       delegate = function(n) return ListItem { text = tostring(n), supportingText = "row" } end },
            TabBar { currentIndex = bind(s, "tab"),
                     Tab { title = g("one"), Text { g("first") } }, Tab { title = g("two"), Button { text = g("b") } } },
            Section { title = g("section"), expanded = true, Text { "inside" } },
            TreeNode { text = g("tree"), Text { "leaf" } },
            TopAppBar { title = g("bar") },
            NavigationBar { NavigationItem { text = "a", icon = "home" }, NavigationItem { text = "b", icon = "add" } },
            Row { NavigationRail { NavigationItem { text = "a", icon = "home" } },
                  MenuBar { Menu { text = g("file"), MenuItem { text = "open" } } } },
            Plot { height = 60, values = { gen % 7, 3, 1, 4, 1, 5 } },
            Table { columns = { "A", "B" }, rows = { { g("a"), 1 }, { g("b"), 2 } }, height = 100 },
            Canvas { width = 100, height = 40, onPaint = function(_, p) p:line(0, 0, 100, 40, "primary", 1) end },
            Image { source = "imlui:/icon/icon.png", width = 32, height = 32 },
        }
    end)";

} // namespace

// ------------------------------------------------------------------ 1. create / destroy every element type

// An If over a page of every type: each cycle drops the page and builds the next generation (new elements, new IDs).
TEST_F(LeakChurnTest, EveryElementTypeBuiltAndDroppedUnderEveryLook) {
    run(everyElement);
    run(R"(root = ApplicationWindow { If { condition = function() return s.on end, Loader { item = page } } })");
    for (const Look& look : looks) {
        run(look.theme);
        churn(look.name, 6, 30, [&](int) {
            run("s.on = false");
            frame();
            run("s.gen = s.gen + 1; s.on = true; collectgarbage(); collectgarbage()");
            frame(2);
        });
    }
}

// A Repeater and a ListView over models whose keys change every cycle, a TabBar switching between tabs built anew, a
// Loader switching pages.
TEST_F(LeakChurnTest, DynamicChildrenRebuilt) {
    run(R"(
        s = state { gen = 0, tab = 1, page = 1 }
        local pages = {
            function() return Column { Text { "p1 " .. s.gen }, Button { text = "b" } } end,
            function() return Row { Card { width = 40, height = 40, Text { "p2" } }, Slider {} } end,
            function() return ScrollView { height = 50, Column { height = 200, TextField { label = "f" .. s.gen } } } end,
        }
        root = ApplicationWindow { Column {
            Repeater { model = function() local t = {} for i = 1, 12 do t[i] = s.gen * 100 + i end return t end,
                       delegate = function(n) return Card { width = 50, height = 20, Text { tostring(n) } } end },
            ListView { height = 200,
                       model = function() local t = {} for i = 1, 40 do t[i] = { id = s.gen .. ":" .. i } end return t end,
                       key = function(r) return r.id end,
                       delegate = function(r) return ListItem { text = r.id, selected = r.id:sub(-1) == "1" } end },
            TabBar { currentIndex = bind(s, "tab"),
                     Repeater { model = function() return { s.gen, s.gen + 1, s.gen + 2 } end,
                                delegate = function(n) return Tab { title = "tab " .. n, Text { "content " .. n } } end } },
            Loader { item = function() return pages[s.page]() end },
        } })");
    churn("dynamic children", 10, 60, [&](int i) {
        run("s.gen = s.gen + 1; s.tab = " + std::to_string(i % 3 + 1) + "; s.page = " + std::to_string(i % 3 + 1));
        frame(2);
    });
}

// ------------------------------------------------------------------ popups, overlays, windows

// Dialogs, menus, combo boxes, the color picker, drawers, tooltips and snackbars opened and closed; each cycle's
// popups are new elements (an If builds them again).
TEST_F(LeakChurnTest, PopupsOpenedAndClosed) {
    run(R"(
        s = state { gen = 0, dialog = false, drawer = false }
        root = ApplicationWindow { If { condition = function() return true end, Loader { item = function()
            local gen = s.gen
            return Column {
                Button { text = "menu " .. gen, menu = Menu { MenuItem { text = "a" .. gen },
                                                                                MenuItem { text = "b" } } },
                Button { text = "tip", tooltip = "tooltip " .. gen },
                ComboBox { model = { "x" .. gen, "y" } },
                Dialog { open = bind(s, "dialog"), title = "dialog " .. gen, Text { "body" } },
                ModalNavigationDrawer { open = bind(s, "drawer"), NavigationItem { text = "n", icon = "home" } },
            }
        end } } })");
    frame(2);
    churn("popups", 10, 60, [&](int i) {
        run("s.gen = s.gen + 1; s.dialog = true");
        frame(3);
        run("s.dialog = false; s.drawer = true");
        frame(3);
        run("s.drawer = false; snackbar('message " + std::to_string(i) + "', { action = 'Undo' })");
        m_h.click("root", 40, 20, 2); // the menu button: its menu opens
        run("ui.native.injectMouse(400, 500)");
        m_h.click("root", 600, 500, 2);       // outside: it closes
        run("ui.native.injectMouse(40, 60)"); // over the tooltip's button
        frame(40);                            // the tooltip's delay
        m_h.advanceTime(5.0);                 // the snackbar's time out
        frame(2);
    });
}

// Windows with new names each cycle, docked into a DockSpace, the layout reset and the windows dropped.
TEST_F(LeakChurnTest, WindowsCreatedDockedAndDestroyed) {
    run(R"(
        s = state { gen = 0 }
        root = ApplicationWindow { padding = 0, scrollable = false,
            DockSpace { id = "ds", name = "editor", layout = { split = "left", ratio = 0.3, "side", "main" } },
            Repeater { model = function() return { s.gen, s.gen + 1, s.gen + 2 } end,
                       delegate = function(n)
                           return Window { title = "window " .. n, dock = n % 2 == 0 and "side" or "main",
                                           Text { "in " .. n }, Button { text = "b" } }
                       end },
            Window { id = "floating", title = "Floating", Text { "free" } },
        })");
    frame(3);
    churn("windows", 10, 60, [&](int i) {
        run("s.gen = s.gen + 3");
        frame(2);
        if (i % 3 == 0) run("ds:resetLayout()");
        if (i % 5 == 0) run("local saved = ds:saveLayoutText(); if saved then ds:loadLayout(saved) end");
        frame(2);
    });
}

// ------------------------------------------------------------------ 2. hover, press and focus on dying elements

TEST_F(LeakChurnTest, HoverPressAndFocusOnElementsThatDie) {
    run(R"(
        s = state { gen = 0 }
        root = ApplicationWindow { Column {
            Repeater { model = function() return { s.gen } end, delegate = function(n) return Column {
                Button { text = "button " .. n, transition = { opacity = 100 }, enter = { opacity = 0 } },
                Switch { text = "switch " .. n },
                TextField { label = "field " .. n, text = "text " .. n },
                TextArea { label = "area " .. n, height = 60 },
                Card { width = 200, height = 40, hovered = false, onClicked = function() end },
                Slider { value = 0.5 },
            } end },
        } })");
    frame(3);
    churn("hover press focus", 10, 60, [&](int i) {
        for (float y = 10; y < 300; y += 25) { // the pointer over every control
            run("ui.native.injectMouse(60, " + std::to_string(y) + ")");
            frame();
        }
        m_h.click("root", 60, 20);   // press the button
        m_h.click("root", 100, 105); // focus the text field
        run("ui.native.injectKey('A', true); ui.native.injectKey('A', false)");
        frame(2);
        m_h.click("root", 100, 170); // focus the text area
        run("ui.native.injectKey('B', true); ui.native.injectKey('B', false)");
        frame(2);
        run("s.gen = s.gen + 1"); // everything focused, hovered and pressed dies
        (void)i;
        frame(3);
    });
}

// ------------------------------------------------------------------ 3. zoom, fontScale and theme switches

TEST_F(LeakChurnTest, ZoomFontScaleAndThemeSwitches) {
    run(everyElement);
    run("root = ApplicationWindow { Loader { item = page } }");
    frame(2);
    constexpr std::array zooms{0.5f, 0.67f, 0.8f, 1.0f, 1.25f, 1.5f, 2.0f, 1.1f};
    constexpr std::array scales{"0.8", "1.0", "1.3", "2.0"};
    constexpr std::array seeds{"#6750A4", "#336699", "#AA2200", "#00AA88", "#FFCC00"};
    const auto step = [&](int i) {
        setZoom(zooms[std::size_t(i) % zooms.size()]);
        run(std::format(R"(theme {{ design = "{}", dark = {}, seed = "{}", fontScale = {},
                                    tokens = {{ controlRadius = {} }} }})",
                        i % 2 ? "fluent" : "material", i % 3 ? "true" : "false", seeds[std::size_t(i) % seeds.size()],
                        scales[std::size_t(i) % scales.size()], 2 + i % 5));
        frame(2);
    };
    // Every zoom, font scale, design and mode was seen in the warm-up: what it baked stays (bounded by the set).
    churn("zoom fontScale theme", 40, 80, step);
}

// ------------------------------------------------------------------ 4. resizes, scrolling, touch

TEST_F(LeakChurnTest, ResizeScrollAndTouch) {
    run(R"(
        s = state { zoom = 1 }
        root = ApplicationWindow { Column {
            ScrollView { id = "sv", height = 200, zoomable = true, zoom = bind(s, "zoom"),
                         Column { height = 2000, Repeater { model = function() local t = {} for i = 1, 60 do t[i] = i end return t end,
                                                             delegate = function(n) return Text { "line " .. n } end } } },
            ListView { id = "lv", height = 200,
                       model = function() local t = {} for i = 1, 500 do t[i] = i end return t end,
                       delegate = function(n) return ListItem { text = "row " .. n } end },
        } })");
    frame(3);
    churn("resize scroll touch", 10, 40, [&](int i) {
        m_h.setSize(500.0f + float(i % 7) * 70.0f, 400.0f + float(i % 5) * 60.0f);
        frame(2);
        // The wheel over each view.
        run("ui.native.injectMouse(100, 100, false, -3)");
        frame(2);
        run("ui.native.injectMouse(100, 330, false, -5)");
        frame(2);
        // A fling on the list.
        run("ui.native.injectTouch(1, 'down', 100, 380)");
        frame();
        for (int y = 370; y > 250; y -= 30) {
            run("ui.native.injectTouch(1, 'move', 100, " + std::to_string(y) + ")");
            frame();
        }
        run("ui.native.injectTouch(1, 'up', 100, 250)");
        frame(10);
        // A pinch on the scroll view.
        run("ui.native.injectTouch(2, 'down', 80, 100); ui.native.injectTouch(3, 'down', 120, 100)");
        frame();
        for (int d = 0; d < 40; d += 10) {
            run(std::format("ui.native.injectTouch(2, 'move', {}, 100); ui.native.injectTouch(3, 'move', {}, 100)",
                            80 - d, 120 + d));
            frame();
        }
        run("ui.native.injectTouch(2, 'up', 40, 100); ui.native.injectTouch(3, 'up', 160, 100)");
        frame(3);
    });
}

// ------------------------------------------------------------------ 5. hot reload

TEST_F(LeakChurnTest, HotReloadsWithASingleton) {
    const std::string script = R"(
        s = state { n = 0 }
        connect(service, "onTick", function(n) s.n = n end)
        watch(s, "n", function() end)
        setInterval(function() end, 1000)
        pending = service:later(1):next(function() end)
        root = ApplicationWindow { Column {
            Text { text = function() return "count " .. service.count end },
            Repeater { model = function() local t = {} for i = 1, 30 do t[i] = i end return t end,
                       delegate = function(n) return Button { text = "b" .. n } end },
        } })";
    run(script);
    frame(2);
    churn("hot reload", 6, 40, [&](int i) {
        if (i % 3 == 2) {
            EXPECT_NE(m_h.reload(script + "\nerror('broken')"), ""); // a failed reload: the old state stays
        } else {
            ASSERT_EQ(m_h.reload(script), "");
        }
        m_service->tick();
        frame(2);
    });
}

// ------------------------------------------------------------------ 6. futures, timers, storage

TEST_F(LeakChurnTest, FuturesTimersWatchersAndStorageInBulk) {
    run(R"(
        ui.app { app = "LeakChurn" }
        s = state { n = 0 }
        root = ApplicationWindow { Text { text = function() return tostring(s.n) end } }
        function bulk(gen)
            local made = {}
            for i = 1, 50 do
                local f = future()
                local chained = f:next(function(v) return v end):catch(function() end)
                if i % 3 == 0 then f:resolve(i) elseif i % 3 == 1 then f:cancel() else made[#made + 1] = f end
                local slept = sleep(10000)
                if i % 2 == 0 then slept:cancel() end
                local task = async(function() await(sleep(1)); s.n = s.n + 1 end)()
                local stuck = async(function() await(future()) end)()
                stuck:cancel()
                local t = timeout(future(), 5)
                local r = race({ sleep(5), future() })
                local a = all({ sleep(2), 3 })
                local id = setTimeout(function() end, 100000)
                clearTimer(id)
                local iv = setInterval(function() end, 1000)
                clearTimer(iv)
                setTimeout(function() s.n = s.n + 1 end, 1)
                local stop = onFrame(function() end)
                stop()
                local unwatch = watch(s, "n", function() end)
                unwatch()
                local button = Button { text = "b" .. i }
                local disconnect = connect(button, "onClicked", function() end)
                disconnect()
            end
            for _, f in ipairs(made) do f:reject("dropped") end
            for i = 1, 20 do
                ui.storage.write("file" .. (i % 5) .. ".txt", string.rep("x", 100 + gen % 50))
                assert(ui.storage.read("file" .. (i % 5) .. ".txt"))
            end
            ui.storage.list()
            ui.storage.remove("file0.txt")
        end)");
    frame(2);
    churn("futures timers storage", 6, 40, [&](int i) {
        run("bulk(" + std::to_string(i) + ")");
        frame(2);
        m_h.advanceTime(0.05); // the sleeps, timeouts and races come due
        frame(2);
        luaui::clearErrors(); // the rejected futures nobody handles are reported: expected
    });
}

// ------------------------------------------------------------------ the findings of the leak audit, minimal

namespace {

/// The entries of every window's StateStorage.
int storageEntries() {
    int n = 0;
    for (ImGuiWindow* w : ImGui::GetCurrentContext()->Windows)
        n += w->StateStorage.Data.Size;
    return n;
}

} // namespace

// Text fields, spin boxes and combo boxes built again and again (a Loader whose item builds new ones each frame) leave
// no state entries in the host window's storage under the dead elements' IDs.
TEST_F(LeakChurnTest, DeadFieldsLeaveNoStateStorage) {
    run(R"(root = ApplicationWindow { Loader { item = function()
        return Column { TextField { label = "f" }, SpinBox {}, ComboBox { model = { "a" } } } end } })");
    settle();
    const int before = storageEntries();
    for (int i = 0; i < 50; ++i)
        frame();
    settle();
    EXPECT_LE(storageEntries(), before + 8);
}

// An open Dialog and an open drawer built again on every frame: each dead instance's top-level window goes.
TEST_F(LeakChurnTest, ADeadDialogsAndDrawersWindowsGo) {
    run(R"(root = ApplicationWindow { Loader { item = function()
        return Column { Dialog { open = true, title = "t", Text { "x" } },
                        ModalNavigationDrawer { open = true, NavigationItem { text = "n", icon = "home" } } } end } })");
    settle();
    const int before = imgui::windowCount();
    for (int i = 0; i < 50; ++i)
        frame();
    settle();
    EXPECT_LE(imgui::windowCount(), before + 4);
}

// Window elements made and dropped (new instances): their ImGui windows go with them.
TEST_F(LeakChurnTest, ADeadWindowElementsWindowGoes) {
    run(R"(
        s = state { gen = 0 }
        root = ApplicationWindow { Repeater { model = function() return { s.gen } end,
                                              delegate = function(n) return Window { title = "w" .. n } end } })");
    settle();
    const int before = imgui::windowCount();
    for (int i = 0; i < 50; ++i) {
        run("s.gen = s.gen + 1");
        frame(2);
    }
    settle();
    EXPECT_LE(imgui::windowCount(), before + 2);
}

// Elements made and dropped faster than the collector runs: after a full collection the Lua heap is back where it was
// (the weak side tables, imlui.anchors and the rest, give back the room their dead entries took: compactSideTables).
TEST_F(LeakChurnTest, WeakSideTablesKeepNoCapacity) {
    run("root = ApplicationWindow { Text { 'a' } }");
    const auto heap = [&] {
        settle();
        lua::State* state = m_h.state();
        double kb = 0.0;
        if (lua::loadbuffer(state, "return collectgarbage('count')", "=heap") == lua::ok &&
            lua::pcall(state, 0, 1, 0) == lua::ok)
            kb = lua::tonumber(state, -1);
        lua::pop(state);
        return kb;
    };
    const auto churnBoxes = [&](int rounds) {
        for (int i = 0; i < rounds; ++i) {
            run("for i = 1, 50 do x = Box {} end"); // no full collection in between, as in an app
            frame(3);
        }
    };
    churnBoxes(20);
    const double before = heap();
    churnBoxes(80);
    EXPECT_LE(heap(), before + 16.0) << "KiB after a full collection";
}

// Element boxes finalized (elements built and collected): the debug CRT's heap is back where it was (an empty Box,
// which clearBox() leaves in a finalized userdata, allocates nothing).
TEST_F(LeakChurnTest, FinalizedBoxesLeaveNothing) {
#if IMLUI_TEST_ASAN
    GTEST_SKIP() << "a heap measurement: meaningless under ASan";
#endif
    run("root = ApplicationWindow { Text { 'a' } }");
    const auto churnBoxes = [&] {
        for (int i = 0; i < 20; ++i) {
            run("for i = 1, 100 do x = Box {} end");
            settle(1);
        }
    };
    churnBoxes();
    settle();
    const double before = heapBytes();
    churnBoxes();
    settle();
    EXPECT_LE(heapBytes(), before + 4096.0) << "2000 boxes finalized";
}

// ------------------------------------------------------------------ the cache registry

// Every registered store is sampled, with the slack its bound gives it: a store registered later (a new cache) is
// checked by every scenario without a change here.
TEST_F(LeakChurnTest, RegisteredStoresAreSampled) {
    run("root = ApplicationWindow { Text { 'a' } }");
    frame();
    std::size_t growing = 7;
    const diag::CacheRegistration store{"test.growing", diag::Bound::ownedByElement(), [&](const diag::CacheContext&) {
                                            return diag::CacheSize{.entries = growing, .bytes = growing * 100};
                                        }};
    const Sample s = sample();
    const auto find = [&](std::string_view name) { return std::ranges::find(s, name, &Metric::name); };
    for (const std::string& name : diag::cacheNames())
        EXPECT_NE(find("cache." + name), s.end()) << name << " isn't sampled";
    ASSERT_NE(find("cache.test.growing"), s.end());
    EXPECT_EQ(find("cache.test.growing")->value, 7.0);
    EXPECT_EQ(find("cache.test.growing")->slack, 4.0);
    EXPECT_EQ(find("cache.test.growing.bytes")->value, 700.0);
    EXPECT_GT(find("cache.layout.cache")->slack, 4.0); // an aged store moves with the age sweeps
}

// The bound check every sample runs: a registered store over its declared hard bound (a cap, an LRU cap, a budget)
// fails the scenario; one at its bound, or bounded otherwise, doesn't.
TEST_F(LeakChurnTest, BoundCheckCatchesAStoreOverItsBound) {
    EXPECT_TRUE(boundViolations(memoryStats(m_h.state())).empty());
    std::size_t entries = 4;
    const diag::CacheRegistration capped{"test.capped", diag::Bound::cap(4), [&](const diag::CacheContext&) {
                                             return diag::CacheSize{.entries = entries};
                                         }};
    const diag::CacheRegistration owned{"test.owned", diag::Bound::ownedByElement(),
                                        [](const diag::CacheContext&) { return diag::CacheSize{.entries = 1000000}; }};
    EXPECT_TRUE(boundViolations(memoryStats(m_h.state())).empty());
    entries = 5;
    const std::vector<std::string> v = boundViolations(memoryStats(m_h.state()));
    ASSERT_EQ(v.size(), 1u);
    EXPECT_EQ(v[0], "cache test.capped holds 5 over its cap bound of 4");
}
