// How the app writes dates and times (calendar::Locale): the built-in English one, what the OS prefers over it, what
// the script set for the app over that (dateLocale { ... }), and an element's own settings (its `locale`) last.
//
// The OS gives only what a user sets there: the first day of the week, the order of a numeric date and the 12 or
// 24-hour clock (imlui.platform.date_preferences, read by the Engine at the start, when the OS says they changed and
// when the app comes back to the foreground); the names stay the script's, as imlui has no translations. Without an
// Engine (the headless harness) there are none; the UI tests pin them (native.injectDatePreferences). Main thread only.
export module imlui.calendar.locale;

import std;

import imlui.calendar;

export namespace imlui::calendar {

enum class Weekday { Sunday, Monday, Tuesday, Wednesday, Thursday, Friday, Saturday };

/// What a script sets of a Locale; unset keeps what it is over.
struct LocaleOptions {
    /// 12 names each. Short ones not given with the full ones are their first three characters, more where two months
    /// begin the same.
    std::optional<std::vector<std::string>> months, monthsShort;
    /// 7 names each, from Sunday. Short and narrow ones not given with the full ones are their first three characters
    /// and their first.
    std::optional<std::vector<std::string>> weekdays, weekdaysShort, weekdaysNarrow;
    std::optional<Weekday> firstDayOfWeek;
    std::optional<std::string> dateFormat, monthFormat;
    std::optional<bool> hour24;
    std::optional<std::string> timeSeparator, am, pm;
    std::optional<std::string> ok, cancel, clear, goToToday, enterTime, hour, minute, second;

    friend bool operator==(const LocaleOptions&, const LocaleOptions&) = default;
};

/// What is wrong with `o`, one message a field ("months: 12 names expected, got 3"); applied() leaves such a field out.
[[nodiscard]] std::vector<std::string> problemsOf(const LocaleOptions& o);
/// `base` with what `o` sets.
[[nodiscard]] Locale applied(Locale base, const LocaleOptions& o);

/// What the OS prefers; unset: it doesn't say.
struct Preferences {
    std::optional<Weekday> firstDayOfWeek;
    std::optional<std::string> dateFormat;
    std::optional<bool> hour24;

    friend bool operator==(const Preferences&, const Preferences&) = default;
};

/// The OS's preferences, read by the platform; kept but not used while injected ones are (injectPreferences()). True
/// when the app's locale changed.
bool setPlatformPreferences(Preferences p);
/// Replaces the OS's preferences, for tests; nullopt: the OS's again.
bool injectPreferences(std::optional<Preferences> p);

/// The script's settings for the app ({}: none, a new Lua state's). True when the app's locale changed.
bool setAppLocale(LocaleOptions o);
/// The script's settings for the app, as setAppLocale() last set them (a failed reload puts them back).
[[nodiscard]] const LocaleOptions& appLocaleOptions();
/// The app's locale, and a count that moves whenever it changes.
[[nodiscard]] const Locale& appLocale();
[[nodiscard]] std::uint64_t appLocaleGeneration();

} // namespace imlui::calendar

module :private;

namespace imlui::calendar {

namespace {

Preferences platform;
std::optional<Preferences> injected;
LocaleOptions app;
Locale current;
std::uint64_t generation = 1;

bool update() {
    const Preferences& p = injected ? *injected : platform;
    LocaleOptions system;
    system.firstDayOfWeek = p.firstDayOfWeek;
    system.dateFormat = p.dateFormat;
    system.hour24 = p.hour24;
    Locale next = applied(applied(Locale{}, system), app);
    if (next == current) return false;
    current = std::move(next);
    ++generation;
    return true;
}

/// The first `count` characters of `s`.
std::string firstCharacters(std::string_view s, int count) {
    std::size_t i = 0;
    while (i < s.size()) {
        if ((static_cast<unsigned char>(s[i]) & 0xC0) != 0x80 && count-- == 0) break;
        ++i;
    }
    return std::string{s.substr(0, i)};
}

template <std::size_t N>
void setNames(std::array<std::string, N>& out, const std::optional<std::vector<std::string>>& names) {
    if (names && names->size() == N) std::ranges::copy(*names, out.begin());
}

/// The first three characters of each month, more where another begins the same ("juin" and "juil").
void setShortMonths(std::array<std::string, 12>& out, const std::vector<std::string>& full) {
    if (full.size() != out.size()) return;
    for (std::size_t i = 0; i < out.size(); ++i) {
        const auto same = [&](const std::string& other) { return &other != &full[i] && other.starts_with(out[i]); };
        int count = 3;
        do
            out[i] = firstCharacters(full[i], count++);
        while (out[i] != full[i] && std::ranges::any_of(full, same));
    }
}

/// setNames(), or when they aren't given while the full ones are: the first `count` characters of those.
template <std::size_t N>
void setShortNames(std::array<std::string, N>& out, const std::optional<std::vector<std::string>>& names,
                   const std::optional<std::vector<std::string>>& full, int count) {
    if (!names && full && full->size() == N)
        std::ranges::transform(*full, out.begin(), [&](const std::string& s) { return firstCharacters(s, count); });
    setNames(out, names);
}

template <class T>
void set(T& out, const std::optional<T>& v) {
    if (v) out = *v;
}

} // namespace

std::vector<std::string> problemsOf(const LocaleOptions& o) {
    std::vector<std::string> out;
    const auto names = [&](std::string_view field, const auto& v, std::size_t n) {
        if (v && v->size() != n) out.push_back(std::format("{}: {} names expected, got {}", field, n, v->size()));
    };
    names("months", o.months, 12);
    names("monthsShort", o.monthsShort, 12);
    names("weekdays", o.weekdays, 7);
    names("weekdaysShort", o.weekdaysShort, 7);
    names("weekdaysNarrow", o.weekdaysNarrow, 7);
    return out;
}

Locale applied(Locale base, const LocaleOptions& o) {
    setNames(base.months, o.months);
    if (o.months && !o.monthsShort) setShortMonths(base.monthsShort, *o.months);
    setNames(base.monthsShort, o.monthsShort);
    setNames(base.weekdays, o.weekdays);
    setShortNames(base.weekdaysShort, o.weekdaysShort, o.weekdays, 3);
    setShortNames(base.weekdaysNarrow, o.weekdaysNarrow, o.weekdays, 1);
    if (o.firstDayOfWeek) base.firstDayOfWeek = static_cast<int>(*o.firstDayOfWeek);
    set(base.dateFormat, o.dateFormat);
    set(base.monthFormat, o.monthFormat);
    set(base.hour24, o.hour24);
    set(base.timeSeparator, o.timeSeparator);
    set(base.am, o.am);
    set(base.pm, o.pm);
    set(base.ok, o.ok);
    set(base.cancel, o.cancel);
    set(base.clear, o.clear);
    set(base.goToToday, o.goToToday);
    set(base.enterTime, o.enterTime);
    set(base.hour, o.hour);
    set(base.minute, o.minute);
    set(base.second, o.second);
    return base;
}

bool setPlatformPreferences(Preferences p) {
    platform = std::move(p);
    return update();
}

bool injectPreferences(std::optional<Preferences> p) {
    injected = std::move(p);
    return update();
}

bool setAppLocale(LocaleOptions o) {
    app = std::move(o);
    return update();
}

const LocaleOptions& appLocaleOptions() { return app; }

const Locale& appLocale() { return current; }
std::uint64_t appLocaleGeneration() { return generation; }

} // namespace imlui::calendar
