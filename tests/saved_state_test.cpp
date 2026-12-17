// savedState(file, defaults): a ui.state kept in a storage file. The defaults when there is no file, the file's values
// (a hand-written one too, integers and floats as written), a value of another type than its default, keys the
// defaults don't have, a malformed file set aside, the save after the delay on the simulated clock (and at most the
// longest delay after the first change), at quit, in the background and before a hot reload (fresh or not), nothing
// written without a change, a failed write tried again, the text it writes, the same file twice, and the errors.
// Literals as text (imlui.lua.literal) through storage.decode.
#include <gtest/gtest.h>

import std;

import imlui.lua.errors;
import imlui.runtime.frame_request;
import imlui.test.headless_frame;
import imlui.test.temp_dir;

using namespace imlui;
namespace fs = std::filesystem;

namespace {

/// The delays of src/resources/imlui/_dsl/scripts.lua (SAVE_DELAY_MS, SAVE_MAX_DELAY_MS), in seconds.
constexpr double saveDelay = 1.0;
constexpr double saveMaxDelay = 5.0;

class SavedStateTest : public ::testing::Test {
protected:
    void SetUp() override {
        luaui::clearErrors();
        // The warnings the DSL logs, kept for the test (native.log is looked up at each call).
        run(R"(logged = {}
               native.log = function(level, msg) logged[#logged + 1] = level .. ": " .. msg end
               ui.app { app = "SavedStateTest" }
               root = Column {})");
    }
    void TearDown() override { luaui::clearErrors(); }

    void run(std::string_view code) { ASSERT_EQ(m_h.run(code), "") << code; }
    void check(std::string_view condition) {
        EXPECT_EQ(m_h.run(std::format("assert({0}, [[failed: {0}]])", condition)), "");
    }
    /// Lets `seconds` pass on the simulated clock, then renders a frame (the timers run in it).
    void wait(double seconds) {
        m_h.advanceTime(seconds);
        m_h.renderFrame("root");
    }
    [[nodiscard]] std::optional<std::string> file(std::string_view name) const {
        std::ifstream in{m_dir.path() / name, std::ios::binary};
        if (!in) return std::nullopt;
        return std::string{std::istreambuf_iterator<char>{in}, {}};
    }
    void write(std::string_view name, std::string_view text) const { m_dir.write(name, text); }
    [[nodiscard]] bool loggedContains(std::string_view text) {
        return m_h.run(std::format("for _, l in ipairs(logged) do if l:find([[{}]], 1, true) then return end end "
                                   "error('not logged')",
                                   text)) == "";
    }

    test::TempDir m_dir;
    test::HeadlessFrame m_h{test::HeadlessFrame::Options{.builtins = true, .storageDir = m_dir.path()}};
};

} // namespace

TEST_F(SavedStateTest, WithoutAFileItHasTheDefaultsAndWritesNothing) {
    run(R"(s = savedState("settings.lua", { dark = false, size = 14, tabs = { "a" } }))");
    check(R"(s.dark == false and s.size == 14 and s.tabs[1] == "a")");
    wait(10.0);
    run("ui.__quit()");
    EXPECT_EQ(file("settings.lua"), std::nullopt);
}

TEST_F(SavedStateTest, AHandWrittenFileLoads) {
    // As an app wrote it with ui.storage.write before savedState.
    write("settings.lua", "{ width = 380, height = 640, zoom = 1.25, followMic = true, hidden = { \"a\", \"b\" } }\n");
    run(R"(s = savedState("settings.lua", { width = 760, height = 560, zoom = 1, followMic = false, hidden = {} }))");
    check(R"(s.width == 380 and math.type(s.width) == "integer" and s.height == 640)");
    check(R"(s.zoom == 1.25 and s.followMic == true and #s.hidden == 2 and s.hidden[2] == "b")");
    // A file that starts with `return` too.
    write("other.lua", "return { n = 2 }");
    check(R"(savedState("other.lua", { n = 1 }).n == 2)");
}

TEST_F(SavedStateTest, AValueOfAnotherTypeIsTheDefaultAndIntegersAndFloatsAreNumbers) {
    write("settings.lua", R"({ dark = "yes", size = 14.5, count = 3, name = 4, list = "x" })");
    run(R"(s = savedState("settings.lua", { dark = false, size = 14, count = 0.5, name = "n", list = {} }))");
    check(R"(s.dark == false and s.size == 14.5 and s.count == 3 and s.name == "n" and next(s.list) == nil)");
    EXPECT_TRUE(loggedContains("dark is a string, not a boolean like its default"));
    EXPECT_TRUE(loggedContains("name is a number, not a string"));
    EXPECT_TRUE(luaui::errors().empty()) << luaui::errors().front();
}

TEST_F(SavedStateTest, KeysTheDefaultsDontHaveAreKept) {
    // A newer version of the app wrote `font`; this one doesn't know it, and saves it back.
    write("settings.lua", R"({ dark = true, font = "Inter", recent = { "a.txt" } })");
    run(R"(s = savedState("settings.lua", { dark = false }))");
    check(R"(s.font == "Inter" and s.recent[1] == "a.txt")");
    run("s.dark = false");
    wait(saveDelay + 0.1);
    EXPECT_EQ(file("settings.lua"), "{\n    dark = false,\n    font = \"Inter\",\n    recent = { \"a.txt\" },\n}\n");
    // Set to nil, a key is dropped.
    run("s.font = nil");
    run("ui.__quit()");
    EXPECT_EQ(file("settings.lua"), "{\n    dark = false,\n    recent = { \"a.txt\" },\n}\n");
}

TEST_F(SavedStateTest, AMalformedFileIsSetAsideAndTheDefaultsUsed) {
    for (const std::string_view text :
         {std::string_view{"{ dark = "}, std::string_view{"{ dark = true } x"}, std::string_view{"42"},
          // Code doesn't run: a file is literals.
          std::string_view{"{ big = (\"x\"):rep(1e9) }"}, std::string_view{"(function() while true do end end)()"}}) {
        SCOPED_TRACE(text);
        test::TempDir dir;
        test::HeadlessFrame h{test::HeadlessFrame::Options{.builtins = true, .storageDir = dir.path()}};
        dir.write("settings.lua", text);
        ASSERT_EQ(h.run(R"(logged = {}
                           native.log = function(level, msg) logged[#logged + 1] = msg end
                           ui.app { app = "SavedStateTest" }
                           s = savedState("settings.lua", { dark = false })
                           assert(s.dark == false)
                           assert(logged[1]:find("is malformed", 1, true), logged[1])
                           assert(logged[1]:find("kept as \"settings.lua.broken\"", 1, true), logged[1])
                           s.dark = true
                           ui.__quit())"),
                  "");
        std::ifstream broken{dir.path() / "settings.lua.broken", std::ios::binary};
        EXPECT_EQ(std::string(std::istreambuf_iterator<char>{broken}, {}), text);
        std::ifstream saved{dir.path() / "settings.lua", std::ios::binary};
        EXPECT_EQ(std::string(std::istreambuf_iterator<char>{saved}, {}), "{\n    dark = true,\n}\n");
    }
}

TEST_F(SavedStateTest, AChangeIsSavedAfterTheDelay) {
    run(R"(s = savedState("settings.lua", { size = 14 }))");
    run("s.size = 16");
    wait(saveDelay / 2);
    EXPECT_EQ(file("settings.lua"), std::nullopt);
    run("s.size = 18"); // the delay starts again
    wait(saveDelay * 0.75);
    EXPECT_EQ(file("settings.lua"), std::nullopt);
    wait(saveDelay * 0.5);
    EXPECT_EQ(file("settings.lua"), "{\n    size = 18,\n}\n");
}

TEST_F(SavedStateTest, AValueThatKeepsChangingIsSavedWithinTheLongestDelay) {
    run(R"(s = savedState("settings.lua", { x = 0 }))");
    double waited = 0.0;
    for (int i = 1; !file("settings.lua") && waited < saveMaxDelay + 1.0; ++i) {
        run(std::format("s.x = {}", i));
        wait(saveDelay / 2);
        waited += saveDelay / 2;
    }
    EXPECT_TRUE(file("settings.lua"));
    EXPECT_LE(waited, saveMaxDelay + saveDelay / 2);
}

TEST_F(SavedStateTest, AnIdleAppGetsItsSaveWithoutRenderingOnAndOn) {
    run(R"(s = savedState("settings.lua", { size = 14 }))");
    m_h.renderFrame("root");
    run("s.size = 16");
    // The save's timer asked for the frame it is due in, not for frames until then.
    EXPECT_GT(secondsUntilFrame(), saveDelay / 2);
    wait(saveDelay);
    EXPECT_EQ(file("settings.lua"), "{\n    size = 16,\n}\n");
}

TEST_F(SavedStateTest, NothingIsWrittenWithoutAChange) {
    write("settings.lua", "{ size = 14 }");
    run(R"(s = savedState("settings.lua", { size = 12 }))");
    run("s.size = 14");              // the value it has
    run("s.size = 15; s.size = 14"); // and back before the save
    wait(saveDelay * 2);
    run("ui.__quit()");
    EXPECT_EQ(file("settings.lua"), "{ size = 14 }") << "not rewritten in its own form";
    run("s.size = 16");
    wait(saveDelay);
    EXPECT_EQ(file("settings.lua"), "{\n    size = 16,\n}\n");
    fs::remove(m_dir.path() / "settings.lua");
    run("ui.__quit()");
    run(R"(native.injectLifecycle("background"))");
    m_h.advanceTime(0.0);
    EXPECT_EQ(file("settings.lua"), std::nullopt) << "saved already: nothing to write";
}

TEST_F(SavedStateTest, QuitSavesWhatIsPendingAndWhatOnQuitChanged) {
    run(R"(s = savedState("settings.lua", { size = 14, closed = false })
           onQuit(function() s.closed = true end))");
    run("s.size = 20");
    run("ui.__quit()");
    EXPECT_EQ(file("settings.lua"), "{\n    closed = true,\n    size = 20,\n}\n");
}

TEST_F(SavedStateTest, TheBackgroundSavesWhatIsPending) {
    run(R"(s = savedState("settings.lua", { size = 14 })
           onBackground(function() s.page = 3 end))");
    run("s.size = 20");
    run(R"(native.injectLifecycle("background"))");
    m_h.advanceTime(0.0);
    EXPECT_EQ(file("settings.lua"), "{\n    page = 3,\n    size = 20,\n}\n");
}

TEST_F(SavedStateTest, AnInPlaceChangeIsSavedAtQuit) {
    run(R"(s = savedState("settings.lua", { tabs = { "a" } }))");
    run(R"(table.insert(s.tabs, "b"))"); // not seen by the watchers
    wait(saveDelay * 2);
    EXPECT_EQ(file("settings.lua"), std::nullopt);
    run("ui.__quit()");
    EXPECT_EQ(file("settings.lua"), "{\n    tabs = { \"a\", \"b\" },\n}\n");
}

TEST_F(SavedStateTest, AFailedWriteIsLoggedAndTriedAgainAtTheNextChange) {
    run(R"(s = savedState("settings.lua", { size = 14 }))");
    fs::create_directory(m_dir.path() / "settings.lua"); // the write can't replace a folder
    run("s.size = 16");
    wait(saveDelay);
    EXPECT_TRUE(loggedContains("savedState \"settings.lua\": can't save it"));
    EXPECT_TRUE(luaui::errors().empty()) << luaui::errors().front();
    fs::remove(m_dir.path() / "settings.lua");
    run("s.size = 17");
    wait(saveDelay);
    EXPECT_EQ(file("settings.lua"), "{\n    size = 17,\n}\n");
}

TEST_F(SavedStateTest, AFileThatCantBeReadIsntReplaced) {
    fs::create_directory(m_dir.path() / "settings.lua"); // read fails: not a missing file
    run(R"(s = savedState("settings.lua", { size = 14 }))");
    check("s.size == 14");
    EXPECT_TRUE(loggedContains("can't read it"));
    run("s.size = 16");
    wait(saveDelay);
    run("ui.__quit()");
    EXPECT_TRUE(fs::is_directory(m_dir.path() / "settings.lua"));
}

TEST_F(SavedStateTest, ItBehavesAsAState) {
    run(R"(s = savedState("settings.lua", { dark = false })
           seen = {}
           watch(s, "dark", function(new, old) seen[#seen + 1] = tostring(old) .. ">" .. tostring(new) end)
           b = bind(s, "dark"))");
    run("s.dark = true");
    check(R"(seen[1] == "false>true")");
    check("ui.raw(s).dark == true and b.t[b.k] == true");
}

TEST_F(SavedStateTest, TheSameFileGivesTheSameState) {
    run(R"(a = savedState("settings.lua", { x = 1 })
           b = savedState("settings.lua", { y = 2 }))");
    check("a == b and b.x == 1 and b.y == nil");
}

TEST_F(SavedStateTest, ItWritesLiteralsItReadsBack) {
    run(R"(s = savedState("data.lua", {
               text = "a \"quoted\"\nline\\ with\ttab and \1 control",
               tenth = 0.1, third = 1 / 3, whole = 2.0, big = 1e300, neg = -7, min = math.mininteger,
               list = { 1, "two", false, { nested = { deeper = true } } },
               ["key with space"] = 1, ["end"] = 2, [5] = "five", [true] = "yes",
               sparse = { [1] = "a", [3] = "c", [0.5] = "half" },
           }))");
    run(R"(s.text = s.text .. "!")");
    run("ui.__quit()");
    const std::optional<std::string> text = file("data.lua");
    ASSERT_TRUE(text);
    EXPECT_TRUE(text->contains("    tenth = 0.1,\n")) << *text;
    EXPECT_TRUE(text->contains("    whole = 2.0,\n")) << *text;
    EXPECT_TRUE(text->contains("    [\"key with space\"] = 1,\n")) << *text;
    EXPECT_TRUE(text->contains("    [\"end\"] = 2,\n")) << *text;
    // A new Lua state reads the same values back.
    test::HeadlessFrame h{test::HeadlessFrame::Options{.builtins = true, .storageDir = m_dir.path()}};
    ASSERT_EQ(h.run(R"(ui.app { app = "SavedStateTest" }
                       local s = savedState("data.lua", {})
                       assert(s.text == "a \"quoted\"\nline\\ with\ttab and \1 control!")
                       assert(s.tenth == 0.1 and s.third == 1 / 3 and math.type(s.whole) == "float")
                       assert(s.big == 1e300 and s.neg == -7 and s.min == math.mininteger)
                       assert(s.list[2] == "two" and s.list[3] == false and s.list[4].nested.deeper == true)
                       assert(s["key with space"] == 1 and s["end"] == 2 and s[5] == "five" and s[true] == "yes")
                       assert(s.sparse[1] == "a" and s.sparse[3] == "c" and s.sparse[0.5] == "half"))"),
              "");
}

TEST_F(SavedStateTest, WhatIsntPlainDataIsLeftOutWithAWarning) {
    run(R"(s = savedState("settings.lua", { size = 14 })
           s.fn = print
           s.inf = math.huge
           s.loop = {}
           s.loop.self = s.loop
           s.size = 15
           ui.__quit())");
    EXPECT_EQ(file("settings.lua"), "{\n    size = 15,\n}\n");
    EXPECT_TRUE(loggedContains("fn isn't saved: it holds a function"));
    EXPECT_TRUE(loggedContains("inf isn't saved: it holds a number that isn't finite"));
    EXPECT_TRUE(loggedContains("loop isn't saved: it holds a table that contains itself"));
}

TEST_F(SavedStateTest, ArgumentsAndAMissingAppRaiseAtTheCaller) {
    EXPECT_NE(m_h.run("local x\nsavedState(42, {})").find("test:2: savedState: the file must be a storage name"),
              std::string::npos);
    EXPECT_NE(m_h.run("savedState('a/b', {})").find("test:1: savedState: the name \"a/b\" has a '/'"),
              std::string::npos);
    EXPECT_NE(m_h.run("savedState('x.lua')").find("savedState: the defaults must be a plain table, got nil"),
              std::string::npos);
    EXPECT_NE(m_h.run("savedState('x.lua', state {})").find("the defaults must be a plain table"), std::string::npos);
    test::HeadlessFrame h{test::HeadlessFrame::Options{.builtins = true, .storageDir = m_dir.path()}};
    EXPECT_NE(h.run("savedState('x.lua', {})").find("test:1: savedState: the app has no storage folder yet"),
              std::string::npos);
}

TEST(SavedStateReload, AReloadKeepsTheValuesAndLosesNoPendingSave) {
    for (const bool fresh : {false, true}) {
        SCOPED_TRACE(fresh ? "fresh" : "carried");
        luaui::clearErrors();
        test::TempDir dir;
        test::HeadlessFrame h{test::HeadlessFrame::Options{.builtins = true, .storageDir = dir.path()}};
        const std::string_view script = R"(ui.app { app = "SavedStateTest" }
                                           s = savedState("settings.lua", { size = 14 }))";
        ASSERT_EQ(h.run(script), "");
        ASSERT_EQ(h.run("s.size = 20"), "");
        if (fresh) ASSERT_EQ(h.run("ui.reload { fresh = true }"), "");
        // Before the delay: the old state saves, the new one reads the file (or takes the old values).
        ASSERT_EQ(h.reload(script), "");
        ASSERT_EQ(h.run("assert(s.size == 20, s.size)"), "");
        std::ifstream saved{dir.path() / "settings.lua", std::ios::binary};
        EXPECT_EQ(std::string(std::istreambuf_iterator<char>{saved}, {}), "{\n    size = 20,\n}\n");
        EXPECT_TRUE(luaui::errors().empty()) << luaui::errors().front();
    }
}

TEST(SavedStateReload, TwoLuaStatesDontShareTheirStates) {
    test::TempDir a;
    test::TempDir b;
    test::HeadlessFrame ha{test::HeadlessFrame::Options{.builtins = true, .storageDir = a.path()}};
    test::HeadlessFrame hb{test::HeadlessFrame::Options{.builtins = true, .storageDir = b.path()}};
    ASSERT_EQ(ha.run(R"(ui.app { app = "A" }; s = savedState("settings.lua", { n = 1 }); s.n = 2; ui.__quit())"), "");
    ASSERT_EQ(hb.run(R"(ui.app { app = "B" }; s = savedState("settings.lua", { n = 1 })
                        assert(s.n == 1); ui.__quit())"),
              "");
    EXPECT_TRUE(fs::exists(a.path() / "settings.lua"));
    EXPECT_FALSE(fs::exists(b.path() / "settings.lua"));
}
