// How dates, times and date locales cross into and out of Lua: LuaConvert of DateValue ("2026-12-07") and TimeValue
// ("14:30", "14:30:15"), the values of the DatePicker, the Calendar and the TimePicker, and the table of a
// calendar::LocaleOptions (DateLocale in the Lua definitions).
//
// A date is an ISO 8601 string: a script compares, sorts, stores and prints it as it is, it has no time zone to shift
// it by a day, and "" is an empty one (nil would leave a hole in a state table: the field would be gone, not empty).
export module imlui.types.calendar_convert;

import std;

import lua;
import imlui.calendar;
import imlui.calendar.locale;
import imlui.types.lua_convert;
import imlui.types.lua_types;

export namespace imlui {

/// A date or none.
struct DateValue {
    std::optional<calendar::Date> date;
    friend bool operator==(const DateValue&, const DateValue&) = default;
};

/// A time of day or none. `seconds`: written with its seconds.
struct TimeValue {
    std::optional<calendar::Time> time;
    bool seconds = false;
    friend bool operator==(const TimeValue&, const TimeValue&) = default;
};

/// "YYYY-MM-DD", or "" for none. Any other string (February 30th too) is a mistake.
template <>
struct LuaConvert<DateValue> {
    static constexpr std::string_view name = "a date \"YYYY-MM-DD\" or \"\"";
    static std::string luaType() { return "string"; }
    static void push(lua::State* s, const DateValue& v);
    static bool check(lua::State* s, int idx);
    static DateValue get(lua::State* s, int idx);
    static std::string mismatch(lua::State* s, int idx);
};

/// "HH:MM" or "HH:MM:SS", or "" for none.
template <>
struct LuaConvert<TimeValue> {
    static constexpr std::string_view name = "a time \"HH:MM\" or \"HH:MM:SS\" (00:00 to 23:59:59), or \"\"";
    static std::string luaType() { return "string"; }
    static void push(lua::State* s, const TimeValue& v);
    static bool check(lua::State* s, int idx);
    static TimeValue get(lua::State* s, int idx);
    static std::string mismatch(lua::State* s, int idx);
};

/// A table of what a script sets: DateLocale in the Lua definitions.
template <>
struct LuaConvert<calendar::LocaleOptions> {
    static constexpr std::string_view name = "DateLocale";
    static std::string luaType(LuaTypes& types);
    static void push(lua::State* s, const calendar::LocaleOptions& v);
    static bool check(lua::State* s, int idx);
    static calendar::LocaleOptions get(lua::State* s, int idx);
    static std::string mismatch(lua::State* s, int idx);
};

} // namespace imlui

template <>
struct imlui::EnumNames<imlui::calendar::Weekday> {
    static constexpr std::string_view name = "Weekday";
    static constexpr std::string_view doc = "A day of the week.";
    static constexpr std::pair<imlui::calendar::Weekday, std::string_view> values[] = {
        {imlui::calendar::Weekday::Sunday, "sunday"},     {imlui::calendar::Weekday::Monday, "monday"},
        {imlui::calendar::Weekday::Tuesday, "tuesday"},   {imlui::calendar::Weekday::Wednesday, "wednesday"},
        {imlui::calendar::Weekday::Thursday, "thursday"}, {imlui::calendar::Weekday::Friday, "friday"},
        {imlui::calendar::Weekday::Saturday, "saturday"},
    };
};

module :private;

namespace imlui {

/// What the table converts to: LuaFields of it, rather than of the LocaleOptions itself, because the compiler (clang
/// 22) crashes where a tuple of that many fields is read in a module that imports it.
struct LocaleTable : calendar::LocaleOptions {};

} // namespace imlui

template <>
struct imlui::LuaFields<imlui::LocaleTable> {
    using O = imlui::LocaleTable;
    static constexpr std::string_view name = "DateLocale";
    static constexpr std::string_view doc =
        "How dates and times are written: `dateLocale { ... }` for the app, a picker's `locale` for that one. A field "
        "left out keeps the app's (the app's: the OS's preference, else English).";
    static constexpr std::tuple fields{
        field("firstDayOfWeek", &O::firstDayOfWeek)
            .doc("The first column of a calendar: `\"monday\"`, `\"sunday\"`..."),
        field("dateFormat", &O::dateFormat)
            .doc("A date in a field, and the order it is typed in: `d`, `dd`, `M`, `MM`, `MMM`, `MMMM`, `yy`, `yyyy`, "
                 "`EEE`, `EEEE`, text in 'quotes'. English: `\"MM/dd/yyyy\"`."),
        field("monthFormat", &O::monthFormat).doc("A calendar's heading, in the same letters: `\"MMMM yyyy\"`."),
        field("hour24", &O::hour24).doc("The 24-hour clock; `false`: AM and PM."),
        field("timeSeparator", &O::timeSeparator).doc("Between hours and minutes: `\":\"`."),
        field("months", &O::months).doc("12 names, from January."),
        field("monthsShort", &O::monthsShort)
            .doc("12 short names. With `months` alone: their first 3 characters, more where two begin the same."),
        field("weekdays", &O::weekdays).doc("7 names, from Sunday (as `os.date(\"*t\").wday` counts)."),
        field("weekdaysShort", &O::weekdaysShort)
            .doc("7 short names, from Sunday. With `weekdays` alone: their first 3 characters."),
        field("weekdaysNarrow", &O::weekdaysNarrow)
            .doc("A calendar's column heads, from Sunday. With `weekdays` alone: their first character."),
        field("am", &O::am).doc("`\"AM\"`."),
        field("pm", &O::pm).doc("`\"PM\"`."),
        field("ok", &O::ok).doc("The button that takes the choice: `\"OK\"`."),
        field("cancel", &O::cancel).doc("The button that drops it: `\"Cancel\"`."),
        field("clear", &O::clear).doc("The button that empties the field: `\"Clear\"`."),
        field("goToToday", &O::goToToday).doc("Fluent's link to today: `\"Go to today\"`."),
        field("enterTime", &O::enterTime).doc("The heading of Material's time picker: `\"Enter time\"`."),
        field("hour", &O::hour).doc("Under its hour box: `\"Hour\"`."),
        field("minute", &O::minute).doc("Under its minute box: `\"Minute\"`."),
        field("second", &O::second).doc("Under its second box: `\"Second\"`."),
    };
};

namespace imlui {

namespace {

/// "<expected> expected, got string "2026-02-30"", or the value's type.
std::string expected(std::string_view what, lua::State* s, int idx) {
    const bool string = lua::type(s, idx) == lua::Type::String;
    return std::string{what} + " expected, got " +
           (string ? "\"" + std::string{lua::tostring(s, idx)}.substr(0, 40) + "\""
                   : std::string{lua::typeName(s, idx)});
}

} // namespace

void LuaConvert<DateValue>::push(lua::State* s, const DateValue& v) {
    lua::pushstring(s, v.date ? calendar::isoDate(*v.date) : std::string{});
}
bool LuaConvert<DateValue>::check(lua::State* s, int idx) {
    if (lua::type(s, idx) != lua::Type::String) return false;
    const std::string_view text = lua::tostring(s, idx);
    return text.empty() || calendar::parseIsoDate(text).has_value();
}
DateValue LuaConvert<DateValue>::get(lua::State* s, int idx) { return {calendar::parseIsoDate(lua::tostring(s, idx))}; }
std::string LuaConvert<DateValue>::mismatch(lua::State* s, int idx) { return expected(name, s, idx); }

void LuaConvert<TimeValue>::push(lua::State* s, const TimeValue& v) {
    lua::pushstring(s, v.time ? calendar::isoTime(*v.time, v.seconds) : std::string{});
}
bool LuaConvert<TimeValue>::check(lua::State* s, int idx) {
    if (lua::type(s, idx) != lua::Type::String) return false;
    const std::string_view text = lua::tostring(s, idx);
    return text.empty() || calendar::parseIsoTime(text).has_value();
}
TimeValue LuaConvert<TimeValue>::get(lua::State* s, int idx) {
    const std::string_view text = lua::tostring(s, idx);
    return {calendar::parseIsoTime(text), text.size() == 8};
}
std::string LuaConvert<TimeValue>::mismatch(lua::State* s, int idx) { return expected(name, s, idx); }

std::string LuaConvert<calendar::LocaleOptions>::luaType(LuaTypes& types) {
    return LuaConvert<LocaleTable>::luaType(types);
}
void LuaConvert<calendar::LocaleOptions>::push(lua::State* s, const calendar::LocaleOptions& v) {
    LuaConvert<LocaleTable>::push(s, {v});
}
bool LuaConvert<calendar::LocaleOptions>::check(lua::State* s, int idx) {
    return LuaConvert<LocaleTable>::check(s, idx);
}
calendar::LocaleOptions LuaConvert<calendar::LocaleOptions>::get(lua::State* s, int idx) {
    return LuaConvert<LocaleTable>::get(s, idx);
}
std::string LuaConvert<calendar::LocaleOptions>::mismatch(lua::State* s, int idx) {
    return LuaConvert<LocaleTable>::mismatch(s, idx);
}

} // namespace imlui
