// A phone's app lifecycle (imlui.app.lifecycle) in the headless harness, driven by native.injectLifecycle: the script's
// onBackground / onForeground / onLowMemory hooks in order, the pending saves flushed on the background and when
// terminating (SaveHook), ui.storage written from a hook, and what low memory releases (the cache registry's trim
// functions: the layout cache, the image cache; a full Lua collection). The Engine's part (the events through SDL's
// event watch, no frame while in the background, a frame when back) is the smoke test's: smoke.lifecycle.
#include <gtest/gtest.h>

import std;

import imlui.diag.cache_registry;
import imlui.lua.errors;
import imlui.resources.directory_mount;
import imlui.runtime.layout_cache;
import imlui.runtime.save_hooks;
import imlui.test.headless_frame;
import imlui.test.temp_dir;

using namespace imlui;

namespace {

class LifecycleTest : public ::testing::Test {
protected:
    void SetUp() override { luaui::clearErrors(); }
    void TearDown() override { luaui::clearErrors(); }

    void run(std::string_view code) { ASSERT_EQ(m_h.run(code), "") << code; }
    void check(std::string_view condition) {
        EXPECT_EQ(m_h.run(std::format("assert({0}, [[failed: {0}]])", condition)), "");
    }
    /// Injects `event` and lets the loop iteration it belongs to run (the harness runs it with the due main timers).
    void inject(std::string_view event) {
        run(std::format("native.injectLifecycle('{}')", event));
        m_h.advanceTime(0.0);
    }
    [[nodiscard]] bool hasError(std::string_view text) const {
        return std::ranges::any_of(luaui::errors(), [&](const std::string& e) { return e.contains(text); });
    }

    test::TempDir m_dir;
    test::HeadlessFrame m_h{test::HeadlessFrame::Options{.builtins = true, .storageDir = m_dir.path()}};
};

} // namespace

TEST_F(LifecycleTest, HooksRunPerEventInOrderAndAFailureDoesntStopTheOthers) {
    run(R"(
        seen = {}
        onBackground(function() seen[#seen + 1] = "bg1" end)
        ui.onBackground(function() error("background exploded") end)
        local stop = onBackground(function() seen[#seen + 1] = "removed" end)
        onBackground(function() seen[#seen + 1] = "bg2" end)
        onForeground(function() seen[#seen + 1] = "fg" end)
        ui.onLowMemory(function() seen[#seen + 1] = "low" end)
        onQuit(function() seen[#seen + 1] = "quit" end)
        stop(); stop() -- a second stop does nothing
        root = Column {})");
    m_h.renderFrames("root", 2);
    check("#seen == 0"); // frames don't run them
    run("native.injectLifecycle('background')");
    check("#seen == 0"); // not inside the call: at the loop iteration (here: the harness's due main timers)
    m_h.advanceTime(0.0);
    check("table.concat(seen, ',') == 'bg1,bg2'");
    EXPECT_TRUE(hasError("background exploded"));
    inject("lowMemory");
    inject("foreground");
    inject("terminating"); // no script hook: the Engine runs onQuit then, not the harness
    check("table.concat(seen, ',') == 'bg1,bg2,low,fg'");
}

TEST_F(LifecycleTest, AnEventCanComeAfterADelay) {
    run(R"(seen = {}
           onForeground(function() seen[#seen + 1] = ui.time() end)
           root = Column {})");
    m_h.renderFrame("root");
    run("native.injectLifecycle('foreground', 500)");
    m_h.advanceTime(0.4);
    check("#seen == 0");
    m_h.advanceTime(0.2);
    check("#seen == 1");
}

TEST_F(LifecycleTest, RejectsWhatItDoesntKnow) {
    EXPECT_NE(m_h.run("native.injectLifecycle('sleep')").find("injectLifecycle: unknown event 'sleep'"),
              std::string::npos);
    EXPECT_NE(m_h.run("native.injectLifecycle('background', -1)").find("the delay must be a finite number >= 0"),
              std::string::npos);
    EXPECT_NE(m_h.run("onBackground(42)").find("onBackground: a function expected, got number"), std::string::npos);
    EXPECT_NE(m_h.run("onForeground()").find("onForeground: a function expected, got nil"), std::string::npos);
    EXPECT_NE(m_h.run("onLowMemory('x')").find("onLowMemory: a function expected, got string"), std::string::npos);
}

// What waits to be saved (a SaveHook) is saved when the app goes to the background and when it is terminating; the
// app's own hook writes ui.storage synchronously.
TEST_F(LifecycleTest, TheBackgroundFlushesThePendingSaves) {
    int saves = 0;
    std::optional<SaveHook> hook{std::in_place, [&] { ++saves; }};
    const std::size_t hooks = saveHookCount();
    run(R"(ui.app { app = "LifecycleTest" }
           onBackground(function() assert(ui.storage.write("state.lua", "{ page = 3 }")) end)
           root = Column {})");
    m_h.renderFrame("root");
    inject("background");
    EXPECT_EQ(saves, 1);
    std::ifstream in{m_dir.path() / "state.lua", std::ios::binary};
    EXPECT_EQ(std::string(std::istreambuf_iterator<char>{in}, {}), "{ page = 3 }");
    inject("foreground");
    inject("lowMemory");
    EXPECT_EQ(saves, 1) << "only the background and terminating save";
    inject("terminating");
    EXPECT_EQ(saves, 2);

    // Moved, it is still one registration; destroyed, it is gone.
    SaveHook moved{std::move(*hook)};
    EXPECT_FALSE(hook->active());
    EXPECT_TRUE(moved.active());
    EXPECT_EQ(saveHookCount(), hooks);
    EXPECT_EQ(saveNow(), hooks);
    EXPECT_EQ(saves, 3);
    hook.reset();
    { SaveHook gone{std::move(moved)}; }
    EXPECT_EQ(saveHookCount(), hooks - 1);
}

// Low memory: the app's hook drops its own data first, then the caches drop what they can rebuild and a full
// collection frees what was let go of.
TEST_F(LifecycleTest, LowMemoryTrimsTheCachesAndCollectsGarbage) {
    m_h.resources().mount("app:/", std::make_shared<DirectoryMount>(IMLUI_TEST_DATA_DIR));
    run(R"(
        s = state { big = true }
        junk = {}
        for i = 1, 100000 do junk[i] = { i } end
        onLowMemory(function() junk = nil end)
        root = Column {
            If { condition = function() return s.big end,
                 Image { source = "rgba_4x2.png" },
                 Repeater { model = 300, delegate = function(i) return Text { text = "row " .. i } end } },
        })");
    m_h.renderFrames("root", 3);
    EXPECT_EQ(m_h.images().names().size(), 1u);
    run("s.big = false");
    m_h.renderFrames("root", 3); // gone from the page; still cached (the layout cache keeps them 600 frames)
    const std::size_t layoutBefore = layout::cacheEntries();
    EXPECT_GT(layoutBefore, 300u);
    EXPECT_EQ(m_h.images().names().size(), 1u);
    run("before = collectgarbage('count')");

    inject("lowMemory");
    EXPECT_LT(layout::cacheEntries(), 50u) << "was " << layoutBefore;
    EXPECT_EQ(m_h.images().names().size(), 0u);
    check("junk == nil and collectgarbage('count') < before - 1024"); // over a MiB of tables gone
    m_h.renderFrames("root", 2);                                      // the page still renders, laid out anew
    EXPECT_TRUE(luaui::errors().empty()) << luaui::errors().front();
}

// A store's trim function, called by diag::trimCaches with its size before and after; one without isn't called. Without
// an ImGui context (none here), the built-in stores' trims do nothing (and don't crash).
TEST(CacheTrim, TrimCachesCallsTheTrimFunctionsAndReportsTheSizes) {
    std::size_t entries = 10;
    int untrimmed = 0;
    const diag::CacheRegistration trimmable{"test.trimmable", diag::Bound::cap(100),
                                            [&](const diag::CacheContext&) { return diag::CacheSize{entries}; },
                                            [&] { entries = 2; }};
    const diag::CacheRegistration plain{"test.plain", diag::Bound::cap(100), [&](const diag::CacheContext&) {
                                            ++untrimmed;
                                            return diag::CacheSize{};
                                        }};
    const std::vector<diag::CacheTrim> trimmed = diag::trimCaches();
    const auto it = std::ranges::find(trimmed, "test.trimmable", &diag::CacheTrim::name);
    ASSERT_NE(it, trimmed.end());
    EXPECT_EQ(it->before.entries, 10u);
    EXPECT_EQ(it->after.entries, 2u);
    EXPECT_EQ(std::ranges::count(trimmed, "test.plain", &diag::CacheTrim::name), 0);
    EXPECT_EQ(untrimmed, 0);
    for (const std::string_view name : {"layout.cache", "fluent.shadowMeshes"})
        EXPECT_EQ(std::ranges::count(trimmed, name, &diag::CacheTrim::name), 1) << name;
}
