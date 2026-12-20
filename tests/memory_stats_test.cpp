// The memory stats (imlui.diag.memory_stats, native.memoryStats), the cache registry (imlui.diag.cache_registry), the
// dev overlay (imlui.diag.memory_overlay) and its leak warnings (imlui.diag.memory_watch).
#include <gtest/gtest.h>

import std;

import lua;
import imgui;
import imlui.types.lua_function;
import imlui.diag.cache_registry;
import imlui.diag.memory_overlay;
import imlui.diag.memory_stats;
import imlui.diag.memory_watch;
import imlui.lua.errors;
import imlui.platform.memory;
import imlui.runtime.clock;
import imlui.runtime.frame_request;
import imlui.test.headless_frame;

using namespace imlui;

namespace {

/// A page of `n` cards with text, built (again on every frame) while `s.on`; the Loader drops it once `s.on` is false.
/// (Under an `If` on `s.on` it wouldn't: the hidden Loader doesn't run, and keeps the item it showed last.)
constexpr std::string_view page = R"(
    s = state { on = true, n = 50 }
    root = ApplicationWindow { Loader { item = function()
        if not s.on then return nil end
        return Column { Repeater { model = function() local t = {} for i = 1, s.n do t[i] = i end return t end,
                                   delegate = function(i) return Card { width = 40, height = 20, Text { "c" .. i } } end } }
    end } })";

const diag::CacheInfo* findCache(const MemoryStats& s, std::string_view name) {
    const auto it = std::ranges::find(s.caches, name, &diag::CacheInfo::name);
    return it == s.caches.end() ? nullptr : &*it;
}

double counter(const std::vector<MemoryCounter>& counters, std::string_view name) {
    const auto it = std::ranges::find(counters, name, &MemoryCounter::name);
    return it == counters.end() ? -1.0 : it->value;
}

} // namespace

TEST(MemoryStatsTest, ValuesAreSane) {
    test::HeadlessFrame h{test::HeadlessFrame::Options{.builtins = true}};
    ASSERT_EQ(h.run(page), "");
    h.renderFrames("root", 3);
    // Measured without the pages of the earlier frames (garbage the collector may or may not have freed yet, by how its
    // steps fell): the live page only, which the drop below must free.
    ASSERT_EQ(h.run("collectgarbage(); collectgarbage()"), "");
    const MemoryStats s = memoryStats(h.state());
#if defined(_WIN32)
    ASSERT_TRUE(s.privateBytes);
    EXPECT_GT(*s.privateBytes, std::size_t{1} << 20);
    ASSERT_TRUE(s.privateWorkingSet);
    EXPECT_GT(*s.privateWorkingSet, std::size_t{1} << 20);
    ASSERT_TRUE(s.heapBytes); // what the heaps hold: less than the process commits
    // Under AddressSanitizer (the clang-asan presets) malloc and new are ASan's allocator, not the process heaps: those
    // then hold only what bypasses it (the OS's, the drivers'), a few hundred KB.
#if defined(__has_feature)
#if __has_feature(address_sanitizer)
#define IMLUI_TEST_ASAN 1
#endif
#endif
#ifndef IMLUI_TEST_ASAN
    EXPECT_GT(*s.heapBytes, std::size_t{1} << 20);
#else
    EXPECT_GT(*s.heapBytes, std::size_t{0});
#endif
    EXPECT_LT(*s.heapBytes, *s.privateBytes);
#elif defined(__linux__)
    // /proc/self/status (RssAnon, VmSwap). heapBytes() is glibc's count (mallinfo2), compared with nothing: malloc's
    // bytes in use include blocks it mapped and the program hasn't touched yet, which RssAnon doesn't count.
    ASSERT_TRUE(s.privateBytes);
    EXPECT_GT(*s.privateBytes, std::size_t{1} << 20);
    ASSERT_TRUE(s.privateWorkingSet);
    EXPECT_GT(*s.privateWorkingSet, std::size_t{1} << 20);
    // Not s's two: each is a read of the file, privateBytes first, and the process's other threads (the background
    // pool's, a sanitizer's) may touch pages between them (12 KB more RssAnon in the second read, seen under ASan). The
    // working set read first, the other can only have grown since.
    const auto workingSet = platform::privateWorkingSet();
    const auto committed = platform::privateBytes();
    ASSERT_TRUE(workingSet && committed);
    EXPECT_GE(*committed, *workingSet);
#endif
    EXPECT_GE(s.elements, 100u); // 50 cards and their texts
    EXPECT_GE(s.scriptObjects, s.elements);
    EXPECT_GT(s.imguiWindows, 50); // a card is a child window
    // Every window's state storage, together: one more entry in one window's storage counts once.
    {
        ImGuiStorage& storage = ImGui::GetCurrentContext()->Windows.back()->StateStorage;
        const ImGuiID key = 0x5EED1234;
        const auto find = [&] {
            return std::ranges::find_if(storage.Data, [&](const ImGuiStoragePair& p) { return p.key == key; });
        };
        ASSERT_EQ(find(), storage.Data.end()) << "the key is free";
        storage.SetInt(key, 1);
        EXPECT_EQ(memoryStats(h.state()).imguiStorageEntries, s.imguiStorageEntries + 1);
        storage.Data.erase(find());
    }
    EXPECT_GT(s.imguiFonts, 0);
    EXPECT_GT(s.imguiBakedFonts, 0);
    EXPECT_GT(s.fontAtlasBytes, 0u);
    EXPECT_GT(s.luaHeapBytes, std::size_t{100} << 10);
    EXPECT_GT(s.luaRegistryRefs, 0u);
    EXPECT_GT(s.frame, 0);
    const diag::CacheInfo* layout = findCache(s, "layout.cache");
    ASSERT_TRUE(layout);
    EXPECT_EQ(layout->bound.kind, diag::BoundKind::Lru);
    EXPECT_GT(layout->size.entries, 50u);
    const diag::CacheInfo* anchors = findCache(s, "lua.anchors");
    ASSERT_TRUE(anchors);
    EXPECT_GE(anchors->size.entries, 100u);

    // The counters hold the same values, each store once.
    const std::vector<MemoryCounter> counters = memoryCounters(s);
    EXPECT_EQ(counter(counters, "imlui.elements"), static_cast<double>(s.elements));
    EXPECT_EQ(counter(counters, "imgui.windows"), s.imguiWindows);
    EXPECT_EQ(counter(counters, "cache.layout.cache"), static_cast<double>(layout->size.entries));
    EXPECT_GE(counter(counters, "cache.image.cache.bytes"), 0.0);

    // The page dropped (the Loader's item turns nil) and collected: the elements and their windows go.
    ASSERT_EQ(h.run("s.on = false"), "");
    for (int i = 0; i < 6; ++i) {
        ASSERT_EQ(h.run("collectgarbage(); collectgarbage()"), "");
        h.renderFrames("root", 3);
    }
    const MemoryStats after = memoryStats(h.state());
    EXPECT_LT(after.elements + 90, s.elements);
    EXPECT_LT(after.imguiWindows + 40, s.imguiWindows);
    EXPECT_LT(findCache(after, "lua.anchors")->size.entries + 90, anchors->size.entries);

    // Without a Lua state, the Lua counts are 0.
    const MemoryStats noLua = memoryStats();
    EXPECT_EQ(noLua.luaHeapBytes, 0u);
    EXPECT_EQ(findCache(noLua, "lua.anchors")->size.entries, 0u);
}

// Lua 5.5's luaL_unref leaves the freed slot holding the next free one (an integer): the count skips those and the
// registry's reserved slots, so it goes back down when the references go.
TEST(MemoryStatsTest, RegistryRefsCountsOnlyLiveReferences) {
    lua::State* state = lua::newstate();
    ASSERT_TRUE(state);
    lua::openlibs(state);
    const std::size_t baseline = memoryStats(state).luaRegistryRefs;
    std::vector<int> refs;
    for (int i = 0; i < 100; ++i) {
        lua::createtable(state, 0, 0);
        refs.push_back(lua::ref(state));
    }
    EXPECT_EQ(memoryStats(state).luaRegistryRefs, baseline + 100);
    for (std::size_t i = 0; i < 50; ++i) // every other one: the free list isn't in order
        lua::unref(state, refs[i * 2]);
    EXPECT_EQ(memoryStats(state).luaRegistryRefs, baseline + 50);
    for (std::size_t i = 0; i < 50; ++i)
        lua::unref(state, refs[i * 2 + 1]);
    EXPECT_EQ(memoryStats(state).luaRegistryRefs, baseline);
    // A reference to an integer is live, though it looks like a free slot.
    lua::pushinteger(state, 7);
    const int r = lua::ref(state);
    EXPECT_EQ(memoryStats(state).luaRegistryRefs, baseline + 1);
    lua::unref(state, r);
    EXPECT_EQ(memoryStats(state).luaRegistryRefs, baseline);
    lua::close(state);
}

// A failing `ui.__memory()` (out of memory, or replaced) is reported as a script error once, and its stores read 0.
TEST(MemoryStatsTest, FailingDslMemoryIsReportedOnce) {
    test::HeadlessFrame h{test::HeadlessFrame::Options{.builtins = true}};
    ASSERT_EQ(h.run(page), "");
    h.renderFrames("root", 2);
    luaui::clearErrors();
    ASSERT_EQ(h.run(R"(require("imlui").__memory = function() error("no memory today", 0) end)"), "");
    for (int i = 0; i < 3; ++i) {
        const MemoryStats s = memoryStats(h.state());
        const diag::CacheInfo* timers = findCache(s, "lua.dsl.timers");
        ASSERT_TRUE(timers);
        EXPECT_EQ(timers->size.entries, 0u);
    }
    std::size_t reports = 0;
    for (const std::string& e : luaui::errors())
        if (e.find("ui.__memory() failed: no memory today") != std::string::npos) ++reports;
    EXPECT_EQ(reports, 1u);
    luaui::clearErrors();
}

TEST(MemoryStatsTest, NativeMemoryStatsReturnsATable) {
    test::HeadlessFrame h{test::HeadlessFrame::Options{.builtins = true}};
    ASSERT_EQ(h.run(page), "");
    h.renderFrames("root", 2);
    ASSERT_EQ(h.run(R"(
        local native = require("imlui.native")
        local m = native.memoryStats()
        assert(m.elements >= 100, "elements " .. tostring(m.elements))
        assert(m.scriptObjects >= m.elements)
        assert(m.imgui.windows > 50 and m.imgui.storageEntries >= 0 and m.imgui.fontAtlasBytes > 0)
        assert(m.imgui.tables >= 0 and m.imgui.tableIds >= 0 and m.imgui.tabBars >= 0 and m.imgui.openPopups == 0)
        assert(m.lua.heapBytes > 100000 and m.lua.registryRefs > 0)
        assert(m.images.bytes == 0 and m.images.entries == 0 and m.images.textures == 0)
        assert(m.frame > 0)
        local layout = m.caches["layout.cache"]
        assert(layout.bound == "lru" and layout.limit == 16384 and layout.entries > 50)
        assert(m.caches["image.cache"].bound == "budget" and m.caches["image.cache"].bytes == 0)
        assert(m.caches["lua.dsl.timers"].bound == "ownedByScript")
        assert(m.caches["animation.values"].limit == nil)
        for name, c in pairs(m.caches) do
            assert(type(name) == "string" and type(c.entries) == "number" and type(c.bound) == "string", name)
        end
        -- The DSL's own tables are counted: a timer set is one more.
        local before = m.caches["lua.dsl.timers"].entries
        local id = setTimeout(function() end, 100000)
        assert(native.memoryStats().caches["lua.dsl.timers"].entries == before + 1)
        clearTimer(id)
        assert(native.memoryStats().caches["lua.dsl.timers"].entries == before)
    )"),
              "");
}

TEST(MemoryStatsTest, RegistryCoversTheCaches) {
    test::HeadlessFrame h{test::HeadlessFrame::Options{.builtins = true, .fullDebug = true}};
    h.start();
    lua::pushcfunction(h.state(), [](lua::State*) { return 0; });
    const LuaFunction fn{h.state(), -1}; // a state's lua.functionsHeld registers with its first handle
    lua::pop(h.state());
    const std::vector<std::string> names = diag::cacheNames();
    for (const char* expected : {
             "layout.cache",
             "cull.pins",
             "presence.states",
             "transition.tables",
             "props.memos",
             "animation.values",
             "draw.capCenters",
             "draw.fittedTexts",
             "fluent.shadowMeshes",
             "painter.colorSpecs",
             "font.library",
             "font.named",
             "font.checked",
             "font.loggedErrors",
             "font.warnedNames",
             "windows.pending",
             "uistate.pending",
             "mainTimers",
             "posted",
             "backgroundTasks",
             "touch.gesture",
             "pointer.pending",
             "frame.requests",
             "docking.names",
             "docking.windows",
             "slider.reportedFormats",
             "errors.recorded",
             "fluent.pendingMotion",
             "bottomSheet.open",
             "lua.functionsOwned",
             "lua.functionsOrphaned",
             "lua.functionsWeak",
             "lua.functionsHeld",
             "lua.functionsLife",
             "lua.objects",
             "lua.anchors",
             "lua.parents",
             "lua.propNames",
             "scriptObjects",
             "element.ticking",
             "element.tickingOrder",
             "renderer.childMemos",
             "renderer.cullMemos",
             "renderer.tracked",
             "windowDrag.areas",
             "image.cache",
             "image.textures",
             "image.failures",
             "image.released",
             "listModel.listeningStates",
         })
        EXPECT_TRUE(std::ranges::binary_search(names, std::string{expected})) << expected;

    // Every table ui.__memory() reports is a registered `lua.dsl.<name>` store, and each one it registers is reported.
    lua::State* state = h.state();
    ASSERT_EQ(lua::loadbuffer(state, "return require('imlui').__memory()", "=memory"), lua::ok);
    ASSERT_EQ(lua::pcall(state, 0, 1, 0), lua::ok) << lua::toStringAny(state, -1);
    std::vector<std::string> reported;
    lua::pushnil(state);
    while (lua::next(state, -2)) {
        reported.emplace_back("lua.dsl." + std::string{lua::tostring(state, -2)});
        lua::pop(state);
    }
    lua::pop(state);
    EXPECT_GE(reported.size(), 18u);
    for (const std::string& name : reported)
        EXPECT_TRUE(std::ranges::binary_search(names, name)) << name << " is not registered";
    for (const std::string& name : names)
        if (name.starts_with("lua.dsl."))
            EXPECT_NE(std::ranges::find(reported, name), reported.end()) << name << " is not reported";
}

TEST(MemoryStatsTest, RegistrationsLiveWithTheirOwner) {
    const auto count = [] { return std::ranges::count(diag::cacheSnapshot(), "test.store", &diag::CacheInfo::name); };
    EXPECT_EQ(count(), 0);
    {
        diag::CacheRegistration a{"test.store", diag::Bound::cap(4),
                                  [](const diag::CacheContext&) { return diag::CacheSize{.entries = 3}; }};
        diag::CacheRegistration b{"test.store", diag::Bound::cap(4),
                                  [](const diag::CacheContext&) { return diag::CacheSize{.entries = 9}; }};
        EXPECT_EQ(count(), 2);
        diag::CacheRegistration moved = std::move(b);
        EXPECT_EQ(count(), 2);
        // Stores of one name registered twice are summed into one counter.
        const std::vector<MemoryCounter> counters = memoryCounters(memoryStats());
        EXPECT_EQ(counter(counters, "cache.test.store"), 12.0);
        const std::vector<diag::CacheInfo> snapshot = diag::cacheSnapshot();
        std::vector<bool> over;
        for (const diag::CacheInfo& c : snapshot)
            if (c.name == "test.store") over.push_back(diag::overBound(c));
        EXPECT_EQ(over, (std::vector<bool>{false, true}));
    }
    EXPECT_EQ(count(), 0);
}

TEST(MemoryStatsTest, Bounds) {
    const auto info = [](diag::Bound bound, std::size_t entries, std::optional<std::size_t> bytes = {},
                         std::optional<std::size_t> limit = {}) {
        return diag::CacheInfo{"x", bound, {.entries = entries, .bytes = bytes, .limit = limit}};
    };
    EXPECT_FALSE(diag::overBound(info(diag::Bound::cap(10), 10)));
    EXPECT_TRUE(diag::overBound(info(diag::Bound::cap(10), 11)));
    EXPECT_FALSE(diag::overBound(info(diag::Bound::cap(10), 19), 2.0));
    EXPECT_TRUE(diag::overBound(info(diag::Bound::lru(10, 60, 1.0), 21), 2.0));
    EXPECT_TRUE(diag::overBound(info(diag::Bound::budget(100), 1, 101)));
    EXPECT_FALSE(diag::overBound(info(diag::Bound::budget(100), 1000, 100)));
    EXPECT_FALSE(diag::overBound(info(diag::Bound::budget(100), 1, 500, 0)));   // a budget of 0: no limit
    EXPECT_FALSE(diag::overBound(info(diag::Bound::budget(100), 1, 150, 200))); // the limit it reports wins
    EXPECT_FALSE(diag::overBound(info(diag::Bound::ownedByElement(), 1000000)));
    EXPECT_FALSE(diag::overBound(info(diag::Bound::swept(256), 1000000)));
    EXPECT_FALSE(diag::hardLimit(info(diag::Bound::age(600), 5)));
    EXPECT_EQ(diag::boundName(diag::BoundKind::Lru), "lru");
    EXPECT_EQ(diag::boundName(diag::BoundKind::OwnedByElement), "ownedByElement");
}

TEST(MemoryStatsTest, HotkeyParses) {
    EXPECT_EQ(MemoryOverlay::parseHotkey("Ctrl+Shift+M"), ImGuiMod_Ctrl | ImGuiMod_Shift | ImGuiKey_M);
    EXPECT_EQ(MemoryOverlay::parseHotkey(" ctrl + alt + f12 "), ImGuiMod_Ctrl | ImGuiMod_Alt | ImGuiKey_F12);
    EXPECT_EQ(MemoryOverlay::parseHotkey("F9"), ImGuiKey_F9);
    EXPECT_EQ(MemoryOverlay::parseHotkey(""), 0);
    EXPECT_EQ(MemoryOverlay::parseHotkey("Ctrl+Shift"), 0); // no key
    EXPECT_EQ(MemoryOverlay::parseHotkey("Ctrl+Bogus"), 0); // unknown key
}

namespace {

/// A headless app with the memory overlay drawn after its tree, as the Engine does.
class MemoryOverlayTest : public ::testing::Test {
protected:
    void SetUp() override {
        ASSERT_EQ(m_h.run(page), "");
        m_h.renderFrames("root", 2);
    }
    void TearDown() override { luaui::clearErrors(); }

    /// A frame with `keys` held (pressed on it), and the frame requests the overlay left.
    void frame(std::initializer_list<ImGuiKeyChord> keys = {}) {
        ImGuiIO& io = ImGui::GetIO();
        for (const ImGuiKeyChord k : keys)
            io.AddKeyEvent(static_cast<ImGuiKey>(k), true);
        m_h.renderFrame("root");
        for (const ImGuiKeyChord k : keys)
            io.AddKeyEvent(static_cast<ImGuiKey>(k), false);
    }
    void press() { frame({ImGuiMod_Ctrl, ImGuiMod_Shift, ImGuiKey_M}); }
    static bool overlayShown() {
        const ImGuiWindow* w = ImGui::FindWindowByName("imlui memory###imlui.memoryOverlay");
        return w && w->Active;
    }

    std::optional<MemoryOverlay> m_overlay{MemoryOverlayOptions{}};
    test::HeadlessFrame m_h{test::HeadlessFrame::Options{.builtins = true, .afterTree = [this] {
                                                             // What the app asked for is forgotten here, so the
                                                             // requests left after the frame are the overlay's.
                                                             clearFrameRequests();
                                                             m_overlay->frame(m_h.state(), clockTime());
                                                         }}};
};

} // namespace

TEST_F(MemoryOverlayTest, TogglesAndAsksForFramesOnlyWhileOpen) {
    // Closed: nothing drawn, no frame asked for, no sample taken.
    for (int i = 0; i < 5; ++i) {
        frame();
        EXPECT_FALSE(m_overlay->isOpen());
        EXPECT_FALSE(overlayShown());
        EXPECT_EQ(secondsUntilFrame(), std::numeric_limits<double>::infinity()) << "frame " << i;
    }
    EXPECT_EQ(m_overlay->sampleCount(), 0u);

    // The hotkey opens it: it samples, draws its window and asks for the next sample's frame.
    frame(); // let go of everything first
    press();
    ASSERT_TRUE(m_overlay->isOpen());
    EXPECT_EQ(m_overlay->sampleCount(), 1u);
    frame();
    EXPECT_TRUE(overlayShown());
    EXPECT_LE(secondsUntilFrame(), 0.25);
    const std::size_t samples = m_overlay->sampleCount();
    m_h.advanceTime(0.3);
    frame();
    EXPECT_GT(m_overlay->sampleCount(), samples);

    // Again: closed, and quiet again.
    press();
    EXPECT_FALSE(m_overlay->isOpen());
    for (int i = 0; i < 3; ++i) {
        frame();
        EXPECT_FALSE(overlayShown());
        EXPECT_EQ(secondsUntilFrame(), std::numeric_limits<double>::infinity());
    }
}

TEST_F(MemoryOverlayTest, NoHotkeyNoToggle) {
    m_overlay.emplace(MemoryOverlayOptions{.hotkey = ""});
    frame();
    press();
    EXPECT_FALSE(m_overlay->isOpen());
    m_overlay->setOpen(true);
    frame();
    EXPECT_TRUE(overlayShown());
}

TEST(MemoryWatchTest, WarnsOncePerThresholdAndAgainWhenDoubled) {
    MemoryWatch watch{MemoryThresholds{.imguiWindows = 100}};
    MemoryStats s;
    s.imguiWindows = 50;
    EXPECT_TRUE(watch.check(s, 0.0).empty());
    s.imguiWindows = 101;
    const std::vector<std::string> first = watch.check(s, 1.0);
    ASSERT_EQ(first.size(), 1u);
    EXPECT_TRUE(first[0].starts_with("possible leak: imgui.windows")) << first[0];
    for (int w = 102; w < 201; w += 10) {
        s.imguiWindows = w;
        EXPECT_TRUE(watch.check(s, 2.0).empty()) << w; // once, not every check
    }
    s.imguiWindows = 202; // doubled since the warning
    EXPECT_EQ(watch.check(s, 3.0).size(), 1u);
    EXPECT_EQ(watch.warnings().size(), 2u);
}

TEST(MemoryWatchTest, WarnsAboutACacheOverTwiceItsBound) {
    MemoryWatch watch;
    MemoryStats s;
    s.caches.push_back({"test.capped", diag::Bound::cap(10), {.entries = 20}});
    EXPECT_TRUE(watch.check(s, 0.0).empty()); // twice is allowed
    s.caches[0].size.entries = 21;
    const std::vector<std::string> w = watch.check(s, 1.0);
    ASSERT_EQ(w.size(), 1u);
    EXPECT_NE(w[0].find("cache test.capped"), std::string::npos) << w[0];
    EXPECT_TRUE(watch.check(s, 2.0).empty());
}

TEST(MemoryWatchTest, WarnsAboutElementsThatKeepGrowing) {
    MemoryWatch watch{MemoryThresholds{.growthSeconds = 60.0, .growthSampleSeconds = 10.0, .growthMinimum = 50.0}};
    MemoryStats s;
    std::size_t warnings = 0;
    // Growing, then flat: no warning before a minute of growth, one after, none while it stays.
    for (int i = 0; i <= 12; ++i) {
        s.elements = 1000 + static_cast<std::size_t>(i) * 20;
        warnings += watch.check(s, 10.0 * i).size();
        if (i < 6) EXPECT_EQ(warnings, 0u) << i;
    }
    EXPECT_EQ(warnings, 1u);
    // Growth that stops (a sample no bigger) starts over: a page that comes and goes doesn't warn.
    MemoryWatch other{MemoryThresholds{.growthSeconds = 60.0, .growthSampleSeconds = 10.0, .growthMinimum = 50.0}};
    for (int i = 0; i <= 20; ++i) {
        s.elements = 1000 + static_cast<std::size_t>(i % 4) * 100;
        EXPECT_TRUE(other.check(s, 10.0 * i).empty()) << i;
    }
}

namespace {

/// The frame's draw data rasterized on the CPU (a windowless screenshot): each triangle, clipped to its command's
/// rectangle, colored by its vertices and its texture (the font atlas; other textures white), blended over the last.
/// Returns RGBA rows of `w` x `h` pixels.
std::vector<std::uint8_t> rasterize(const ImDrawData& data, int w, int h) {
    std::vector<std::uint8_t> px(static_cast<std::size_t>(w) * static_cast<std::size_t>(h) * 4, 0);
    const auto sample = [](const ImTextureData* tex, float u, float v, float out[4]) {
        out[0] = out[1] = out[2] = out[3] = 1.0f;
        if (!tex || !tex->Pixels) return;
        const int x = std::clamp(static_cast<int>(u * static_cast<float>(tex->Width)), 0, tex->Width - 1);
        const int y = std::clamp(static_cast<int>(v * static_cast<float>(tex->Height)), 0, tex->Height - 1);
        const auto* p =
            static_cast<const std::uint8_t*>(tex->Pixels) +
            (static_cast<std::size_t>(y) * static_cast<std::size_t>(tex->Width) + static_cast<std::size_t>(x)) *
                static_cast<std::size_t>(tex->BytesPerPixel);
        if (tex->Format == ImTextureFormat_RGBA32) {
            for (int i = 0; i < 4; ++i)
                out[i] = static_cast<float>(p[i]) / 255.0f;
        } else {
            out[3] = static_cast<float>(p[0]) / 255.0f;
        }
    };
    for (const ImDrawList* list : data.CmdLists) {
        for (const ImDrawCmd& cmd : list->CmdBuffer) {
            if (cmd.UserCallback) continue;
            const ImTextureData* tex = cmd.TexRef._TexData;
            for (unsigned i = 0; i + 2 < cmd.ElemCount; i += 3) {
                const ImDrawVert* v[3];
                for (unsigned k = 0; k < 3; ++k)
                    v[k] = &list->VtxBuffer[static_cast<int>(cmd.VtxOffset +
                                                             list->IdxBuffer[static_cast<int>(cmd.IdxOffset + i + k)])];
                const float area = (v[1]->pos.x - v[0]->pos.x) * (v[2]->pos.y - v[0]->pos.y) -
                                   (v[2]->pos.x - v[0]->pos.x) * (v[1]->pos.y - v[0]->pos.y);
                if (area == 0.0f) continue;
                const int x0 =
                    std::max({0, static_cast<int>(std::floor(std::min({v[0]->pos.x, v[1]->pos.x, v[2]->pos.x}))),
                              static_cast<int>(cmd.ClipRect.x)});
                const int y0 =
                    std::max({0, static_cast<int>(std::floor(std::min({v[0]->pos.y, v[1]->pos.y, v[2]->pos.y}))),
                              static_cast<int>(cmd.ClipRect.y)});
                const int x1 =
                    std::min({w, static_cast<int>(std::ceil(std::max({v[0]->pos.x, v[1]->pos.x, v[2]->pos.x}))),
                              static_cast<int>(cmd.ClipRect.z)});
                const int y1 =
                    std::min({h, static_cast<int>(std::ceil(std::max({v[0]->pos.y, v[1]->pos.y, v[2]->pos.y}))),
                              static_cast<int>(cmd.ClipRect.w)});
                for (int y = y0; y < y1; ++y) {
                    for (int x = x0; x < x1; ++x) {
                        const float fx = static_cast<float>(x) + 0.5f, fy = static_cast<float>(y) + 0.5f;
                        float b[3];
                        for (int k = 0; k < 3; ++k) {
                            const ImDrawVert& p = *v[(k + 1) % 3];
                            const ImDrawVert& q = *v[(k + 2) % 3];
                            b[k] = ((q.pos.x - p.pos.x) * (fy - p.pos.y) - (q.pos.y - p.pos.y) * (fx - p.pos.x)) / area;
                        }
                        if (b[0] < 0.0f || b[1] < 0.0f || b[2] < 0.0f) continue;
                        float t[4];
                        sample(tex, b[0] * v[0]->uv.x + b[1] * v[1]->uv.x + b[2] * v[2]->uv.x,
                               b[0] * v[0]->uv.y + b[1] * v[1]->uv.y + b[2] * v[2]->uv.y, t);
                        float c[4];
                        for (int ch = 0; ch < 4; ++ch) {
                            float sum = 0.0f;
                            for (int k = 0; k < 3; ++k)
                                sum += b[k] * static_cast<float>((v[k]->col >> (8 * ch)) & 0xFF) / 255.0f;
                            c[ch] = sum * t[ch];
                        }
                        std::uint8_t* d = &px[(static_cast<std::size_t>(y) * static_cast<std::size_t>(w) +
                                               static_cast<std::size_t>(x)) *
                                              4];
                        for (int ch = 0; ch < 3; ++ch)
                            d[ch] = static_cast<std::uint8_t>(std::clamp(
                                c[ch] * 255.0f * c[3] + static_cast<float>(d[ch]) * (1.0f - c[3]), 0.0f, 255.0f));
                        d[3] = 255;
                    }
                }
            }
        }
    }
    return px;
}

} // namespace

// A tool, not a test (disabled, so ctest never runs it): the overlay over a page whose cards come and go, rendered
// headless and written to IMLUI_OVERLAY_SHOT=<file> as raw RGBA (a "w h\n" header, then the rows), for a look at it
// without a window. Run it by hand (docs/development.md, "Memory stats, the overlay and leak warnings"):
//   IMLUI_OVERLAY_SHOT=overlay.rgba imlui_tests --gtest_also_run_disabled_tests
//       --gtest_filter=MemoryOverlayTest.DISABLED_Screenshot
TEST_F(MemoryOverlayTest, DISABLED_Screenshot) {
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wdeprecated-declarations"
    const char* out = std::getenv("IMLUI_OVERLAY_SHOT");
#pragma clang diagnostic pop
    ASSERT_TRUE(out && *out) << "set IMLUI_OVERLAY_SHOT to the file to write";
    m_overlay->setOpen(true);
    for (int i = 0; i < 120; ++i) {
        // A step as if 200 KiB were allocated (Lua 5.5's step size is in bytes, 5.4's was in KiB).
        ASSERT_EQ(m_h.run("s.n = " + std::to_string(20 + (i * 7) % 60) + "; collectgarbage('step', 204800)"), "");
        m_h.advanceTime(0.25);
        frame();
    }
    const ImDrawData* data = ImGui::GetDrawData();
    ASSERT_TRUE(data);
    const int w = static_cast<int>(ImGui::GetIO().DisplaySize.x), h = static_cast<int>(ImGui::GetIO().DisplaySize.y);
    const std::vector<std::uint8_t> px = rasterize(*data, w, h);
    std::ofstream file{out, std::ios::binary};
    file << w << ' ' << h << '\n';
    file.write(reinterpret_cast<const char*>(px.data()), static_cast<std::streamsize>(px.size()));
}
