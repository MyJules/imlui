// The date and the time of day as the scripts see them: what Lua's os.date says, so a picker's "today" is the app's own
// (a UI test pins os.date, imlui:/uitest/clock.lua, and the calendar follows; so does an app that replaces it).
export module imlui.lua.wall_clock;

import std;

import lua;
import lua.stack_guard;
import imlui.calendar;

export namespace imlui::luaui {

struct WallClock {
    calendar::Date date{};
    calendar::Time time{};
    /// Seconds until the date changes, at most an hour: the clock may be set, or the zone's offset change, meanwhile.
    [[nodiscard]] double secondsToCheck() const;
};

/// Now in `state`'s local time: os.date("%Y-%m-%d %H:%M:%S"), or the system clock in UTC when the script's os.date is
/// gone, raises or answers something else. Doesn't raise. Main thread only.
[[nodiscard]] WallClock wallClock(lua::State* state);

} // namespace imlui::luaui

module :private;

namespace imlui::luaui {

double WallClock::secondsToCheck() const { return std::min(24 * 3600 - time.seconds(), 3600); }

WallClock wallClock(lua::State* state) {
    const lua::StackGuard guard{state};
    lua::checkstack(state, 4);
    // Compiled code rather than field reads here: those could raise (an `os` with an __index of the app's own).
    constexpr std::string_view code = "return os.date('%Y-%m-%d %H:%M:%S')";
    if (lua::loadbuffer(state, code, "=imlui.wallClock") == lua::ok && lua::pcall(state, 0, 1, 0) == lua::ok &&
        lua::type(state, -1) == lua::Type::String) {
        const std::string_view text = lua::tostring(state, -1);
        if (text.size() == 19) {
            const auto date = calendar::parseIsoDate(text.substr(0, 10));
            const auto time = calendar::parseIsoTime(text.substr(11));
            if (date) return {*date, time.value_or(calendar::Time{})};
        }
    }
    const auto now = std::chrono::floor<std::chrono::seconds>(std::chrono::system_clock::now());
    const auto day = std::chrono::floor<std::chrono::days>(now);
    const auto s = static_cast<int>((now - day).count());
    return {calendar::Date{day}, {s / 3600, s / 60 % 60, s % 60}};
}

} // namespace imlui::luaui
