// The window remembered between runs (imlui.app.window_memory, ApplicationWindow { persist }): which saved sizes make
// sense, the file read back (malformed, other types, the zoom clamped), and WindowMemory's saves on a simulated clock:
// none for the window as it first showed or without a change, one saveDelaySeconds after the last change, at once on
// save() and saveNow() (the background), none while off, a failed write tried again. The Engine's part (applied before
// the window shows, the frames noting the window) needs a window: smoke.persist.
#include <gtest/gtest.h>

import std;

import lua;
import imlui.app.window_memory;
import imlui.runtime.clock;
import imlui.runtime.main_timers;
import imlui.runtime.save_hooks;
import imlui.storage;
import imlui.test.temp_dir;

using namespace imlui;
namespace fs = std::filesystem;

namespace {

constexpr double limit = 100000.0;

class WindowMemoryTest : public ::testing::Test {
protected:
    void SetUp() override {
        clearMainTimers();
        setClockSource([this] { return m_now; });
        ASSERT_EQ(m_storage.setApp("", "WindowMemoryTest"), "");
    }
    void TearDown() override {
        clearMainTimers();
        setClockSource({});
    }

    void advance(double seconds) {
        m_now += seconds;
        runDueMainTimers();
    }
    [[nodiscard]] std::optional<std::string> file() { return m_storage.read(WindowMemory::file); }

    double m_now = 100.0;
    test::TempDir m_dir;
    Storage m_storage{m_dir.path()};
    WindowMemory m_memory{[this] { return &m_storage; }};
};

struct LuaState {
    lua::State* state = lua::newstate();
    ~LuaState() { lua::close(state); }
};

} // namespace

TEST(SavedWindow, SizesThatMakeNoSenseAreNone) {
    EXPECT_EQ(savedWindowSize(800, 600, limit), (std::pair{800, 600}));
    EXPECT_EQ(savedWindowSize(800.7, 1, limit), (std::pair{800, 1}));
    EXPECT_EQ(savedWindowSize(limit, limit, limit), (std::pair{100000, 100000}));
    const double nan = std::numeric_limits<double>::quiet_NaN();
    const double inf = std::numeric_limits<double>::infinity();
    const std::pair<double, double> wrong[] = {{0, 600},    {800, 0},         {-800, 600}, {800, -1},
                                               {0.5, 600},  {nan, 600},       {800, nan},  {inf, 600},
                                               {800, -inf}, {limit + 1, 600}, {800, 1e300}};
    for (const auto& [w, h] : wrong)
        EXPECT_EQ(savedWindowSize(w, h, limit), std::nullopt) << w << " x " << h;
}

TEST(SavedWindow, TheFileReadsBack) {
    LuaState lua;
    const SavedWindow window{.width = 1024, .height = 700, .maximized = true, .fullscreen = false, .zoom = 1.25f};
    std::string error;
    EXPECT_EQ(readSavedWindow(lua.state, writeSavedWindow(window), limit, error), window) << error;
    EXPECT_EQ(writeSavedWindow(window),
              "{ width = 1024, height = 700, maximized = true, fullscreen = false, zoom = 1.25 }\n");
    EXPECT_EQ(lua::gettop(lua.state), 0);
}

TEST(SavedWindow, WhatIsWrongIsLeftAtItsDefault) {
    LuaState lua;
    std::string error;
    const auto read = [&](std::string_view text) { return readSavedWindow(lua.state, text, limit, error); };
    EXPECT_EQ(read("{ width = 0, height = 600, maximized = 1, fullscreen = 'yes', zoom = 'big' }"), SavedWindow{});
    EXPECT_EQ(read("{ width = 800, height = 1e9, zoom = 10 }"), (SavedWindow{.zoom = 3.0f}));
    EXPECT_EQ(read("{ width = -800, height = 600, zoom = 0.1 }"), (SavedWindow{.zoom = 0.5f}));
    EXPECT_EQ(read("{}"), SavedWindow{});
    EXPECT_EQ(read("{ width = 800, height = 600, extra = { 1, 2 } }"), (SavedWindow{.width = 800, .height = 600}));
    for (const std::string_view bad : {"", "{ width = ", "42", "{ zoom = nan }", "{ width = 800 } x", "os.exit()"}) {
        error.clear();
        EXPECT_EQ(read(bad), std::nullopt) << bad;
        EXPECT_NE(error, "") << bad;
    }
    EXPECT_EQ(lua::gettop(lua.state), 0);
}

TEST_F(WindowMemoryTest, TheWindowAsItFirstShowedIsNoChange) {
    m_memory.setEnabled(true);
    m_memory.note({.width = 800, .height = 600});
    m_memory.note({.width = 800, .height = 600});
    advance(WindowMemory::saveDelaySeconds * 2);
    m_memory.save();
    EXPECT_EQ(file(), std::nullopt);
}

TEST_F(WindowMemoryTest, AChangeIsSavedOnceTheWindowIsLeftAlone) {
    m_memory.setEnabled(true);
    m_memory.note({.width = 800, .height = 600});
    m_memory.note({.width = 900, .height = 600}); // a drag
    advance(WindowMemory::saveDelaySeconds / 2);
    m_memory.note({.width = 1000, .height = 650});
    advance(WindowMemory::saveDelaySeconds * 0.75);
    EXPECT_EQ(file(), std::nullopt) << "still being dragged";
    advance(WindowMemory::saveDelaySeconds / 2);
    EXPECT_EQ(file(), writeSavedWindow({.width = 1000, .height = 650}));
    // Back as it was saved: nothing to write.
    m_memory.note({.width = 1000, .height = 650, .zoom = 1.5f});
    m_memory.note({.width = 1000, .height = 650});
    ASSERT_EQ(m_storage.remove(WindowMemory::file), "");
    advance(WindowMemory::saveDelaySeconds * 2);
    m_memory.save();
    EXPECT_EQ(file(), std::nullopt);
}

TEST_F(WindowMemoryTest, QuitAndTheBackgroundSaveAtOnce) {
    m_memory.setEnabled(true);
    m_memory.note({.width = 800, .height = 600});
    m_memory.note({.width = 800, .height = 600, .maximized = true});
    m_memory.save(); // quit
    EXPECT_EQ(file(), writeSavedWindow({.width = 800, .height = 600, .maximized = true}));
    m_memory.note({.width = 800, .height = 600, .fullscreen = true});
    saveNow(); // the background
    EXPECT_EQ(file(), writeSavedWindow({.width = 800, .height = 600, .fullscreen = true}));
    EXPECT_EQ(mainTimerCount(), 0U);
}

TEST_F(WindowMemoryTest, OffItSavesNothing) {
    m_memory.note({.width = 800, .height = 600});
    m_memory.note({.width = 900, .height = 600});
    m_memory.save();
    m_memory.setEnabled(true);
    m_memory.note({.width = 800, .height = 600});
    m_memory.note({.width = 900, .height = 600});
    m_memory.setEnabled(false); // a reload without persist: the waiting save goes
    EXPECT_EQ(mainTimerCount(), 0U);
    advance(WindowMemory::saveDelaySeconds * 2);
    saveNow();
    EXPECT_EQ(file(), std::nullopt);
}

TEST_F(WindowMemoryTest, RestoreReadsWhatTheLastRunSaved) {
    LuaState lua;
    EXPECT_EQ(m_memory.restore(lua.state, limit), std::nullopt) << "no file";
    ASSERT_EQ(m_storage.write(WindowMemory::file, writeSavedWindow({.width = 1200, .height = 800, .zoom = 1.25f})), "");
    WindowMemory next{[this] { return &m_storage; }};
    next.setEnabled(true);
    EXPECT_EQ(next.restore(lua.state, limit), (SavedWindow{.width = 1200, .height = 800, .zoom = 1.25f}));
    // The window as restored is no change; another size is.
    ASSERT_EQ(m_storage.remove(WindowMemory::file), "");
    next.note({.width = 1200, .height = 800, .zoom = 1.25f});
    next.save();
    EXPECT_EQ(file(), std::nullopt);
    next.note({.width = 1100, .height = 800, .zoom = 1.25f});
    next.save();
    EXPECT_EQ(file(), writeSavedWindow({.width = 1100, .height = 800, .zoom = 1.25f}));
    // A malformed file isn't used.
    ASSERT_EQ(m_storage.write(WindowMemory::file, "{ width ="), "");
    WindowMemory broken{[this] { return &m_storage; }};
    EXPECT_EQ(broken.restore(lua.state, limit), std::nullopt);
    // Without an app named, nothing is read.
    Storage unnamed{m_dir.path()};
    WindowMemory none{[&] { return &unnamed; }};
    EXPECT_EQ(none.restore(lua.state, limit), std::nullopt);
    none.setEnabled(true);
    none.note({.width = 1, .height = 1});
    none.note({.width = 2, .height = 2});
    none.save();
}

TEST_F(WindowMemoryTest, AFailedWriteIsTriedAgain) {
    m_memory.setEnabled(true);
    m_memory.note({.width = 800, .height = 600});
    fs::create_directory(m_dir.path() / WindowMemory::file); // a folder where the file goes: the write fails
    m_memory.note({.width = 900, .height = 600});
    m_memory.save();
    EXPECT_TRUE(fs::is_directory(m_dir.path() / WindowMemory::file));
    fs::remove(m_dir.path() / WindowMemory::file);
    m_memory.save();
    EXPECT_EQ(file(), writeSavedWindow({.width = 900, .height = 600}));
}
