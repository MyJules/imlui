// Tests for imlui.lua.wall_clock: the date and time as the script's os.date says, which the pickers read every frame.
#include <gtest/gtest.h>

import std;

import lua;
import imlui.calendar;
import imlui.lua.wall_clock;

using namespace imlui;

namespace {

/// A state with the standard libraries, closed afterwards.
struct WallClockState {
    lua::State* state = lua::newstate();
    WallClockState() { lua::openlibs(state); }
    ~WallClockState() { lua::close(state); }
    WallClockState(const WallClockState&) = delete;
    WallClockState& operator=(const WallClockState&) = delete;

    void run(std::string_view code) const {
        ASSERT_EQ(lua::loadbuffer(state, code, "=test"), lua::ok);
        ASSERT_EQ(lua::pcall(state, 0, 0, 0), lua::ok) << lua::tostring(state, -1);
    }
    /// How many functions compiled from wallClock's call the registry holds.
    [[nodiscard]] lua::Integer compiled() const {
        constexpr std::string_view code = R"(
            local n = 0
            for _, v in pairs(debug.getregistry()) do
                if type(v) == 'function' and debug.getinfo(v, 'S').source == '=imlui.wallClock' then n = n + 1 end
            end
            return n)";
        EXPECT_EQ(lua::loadbuffer(state, code, "=count"), lua::ok);
        EXPECT_EQ(lua::pcall(state, 0, 1, 0), lua::ok);
        const lua::Integer n = lua::tointeger(state, -1);
        lua::pop(state);
        return n;
    }
};

} // namespace

// Compiled once per state, and still following the script's os.date as it changes (a UI test pins it).
TEST(WallClock, CompiledOncePerStateAndFollowsOsDate) {
    const WallClockState s;
    EXPECT_EQ(s.compiled(), 0);
    s.run("os.date = function() return '2024-02-29 13:45:07' end");
    luaui::WallClock now = luaui::wallClock(s.state);
    EXPECT_EQ(calendar::isoDate(now.date), "2024-02-29");
    EXPECT_EQ(now.time.hour, 13);
    EXPECT_EQ(now.time.second, 7);
    EXPECT_EQ(s.compiled(), 1);
    s.run("os.date = function() return '2025-01-02 03:04:05' end");
    now = luaui::wallClock(s.state);
    EXPECT_EQ(calendar::isoDate(now.date), "2025-01-02");
    EXPECT_EQ(s.compiled(), 1) << "not compiled again";
    EXPECT_EQ(lua::gettop(s.state), 0);

    // Another state (a reload's) compiles its own.
    const WallClockState other;
    other.run("os.date = function() return '2030-06-15 00:00:00' end");
    EXPECT_EQ(calendar::isoDate(luaui::wallClock(other.state).date), "2030-06-15");
    EXPECT_EQ(other.compiled(), 1);
}

// os.date gone, raising or answering something else: the system clock, no error.
TEST(WallClock, FallsBackToTheSystemClock) {
    const WallClockState s;
    for (const std::string_view code : {"os.date = nil", "os.date = function() error('no') end",
                                        "os.date = function() return 42 end", "os = nil"}) {
        s.run(code);
        const luaui::WallClock now = luaui::wallClock(s.state);
        EXPECT_GT(static_cast<int>(now.date.year()), 2000) << code;
        EXPECT_EQ(lua::gettop(s.state), 0) << code;
    }
}
