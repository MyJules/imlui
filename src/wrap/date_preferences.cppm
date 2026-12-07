// Module wrapper around what the OS says about writing dates and times: the order of a numeric date and the 12 or
// 24-hour clock (SDL_GetDateTimeLocalePreferences, which reads the user's settings on Windows, Android and macOS, and
// the C locale on Linux), and the first day of the week, which SDL doesn't have: the user's setting on Windows,
// elsewhere the custom of the country in the preferred locale (SDL_GetPreferredLocales).
module;

#include <SDL3/SDL.h>
#if defined(_WIN32)
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h> // GetLocaleInfoEx
#endif

export module imlui.platform.date_preferences;

import std;

export namespace imlui::platform {

/// The user's preferences; unset: the OS doesn't say.
struct DatePreferences {
    std::optional<int> firstWeekday; ///< 0: Sunday
    /// The order of a numeric date.
    enum class Order { YearMonthDay, DayMonthYear, MonthDayYear };
    std::optional<Order> order;
    std::optional<bool> hour24;
};

/// Reads them now. SDL says it may be slow: call it when they may have changed, not every frame.
[[nodiscard]] DatePreferences readDatePreferences();

/// The first day of the week (0: Sunday) where the ISO 3166 country `country` ("US") begins it on another day than
/// Monday; Monday for every other.
[[nodiscard]] int firstWeekdayOf(std::string_view country);

} // namespace imlui::platform

module :private;

namespace imlui::platform {

namespace {

std::optional<int> firstWeekday() {
#if defined(_WIN32)
    // 0 is Monday here. LOCALE_RETURN_NUMBER writes a DWORD where the characters would go.
    DWORD monday0 = 0;
    if (GetLocaleInfoEx(LOCALE_NAME_USER_DEFAULT, LOCALE_IFIRSTDAYOFWEEK | LOCALE_RETURN_NUMBER,
                        reinterpret_cast<LPWSTR>(&monday0), sizeof monday0 / sizeof(wchar_t)) != 0 &&
        monday0 < 7)
        return static_cast<int>(monday0 + 1) % 7;
#endif
    int count = 0;
    SDL_Locale** locales = SDL_GetPreferredLocales(&count);
    if (!locales) return std::nullopt;
    std::optional<int> day;
    for (int i = 0; i < count && !day; ++i)
        if (locales[i]->country) day = firstWeekdayOf(locales[i]->country);
    SDL_free(locales);
    return day;
}

} // namespace

int firstWeekdayOf(std::string_view country) {
    // Unicode CLDR's weekData (supplementalData.xml, firstDay).
    constexpr std::string_view sunday = "AG AS AU BD BR BS BT BW BZ CA CO DM DO ET GT GU HK HN ID IL IN JM JP KE KH KR "
                                        "LA MH MM MO MT MX MZ NI NP PA PE "
                                        "PH PK PR PT PY SA SG SV TH TT TW UM US VE VI WS YE ZA ZW ";
    constexpr std::string_view saturday = "AE AF BH DJ DZ EG IQ IR JO KW LY OM QA SD SY ";
    if (country.size() != 2) return 1;
    const auto in = [&](std::string_view list) { return list.contains(std::string{country} + " "); };
    return in(sunday) ? 0 : in(saturday) ? 6 : country == "MV" ? 5 : 1;
}

DatePreferences readDatePreferences() {
    DatePreferences p;
    SDL_DateFormat date{};
    SDL_TimeFormat time{};
    if (SDL_GetDateTimeLocalePreferences(&date, &time)) {
        p.order = date == SDL_DATE_FORMAT_YYYYMMDD   ? DatePreferences::Order::YearMonthDay
                  : date == SDL_DATE_FORMAT_DDMMYYYY ? DatePreferences::Order::DayMonthYear
                                                     : DatePreferences::Order::MonthDayYear;
        p.hour24 = time == SDL_TIME_FORMAT_24HR;
    }
    p.firstWeekday = firstWeekday();
    return p;
}

} // namespace imlui::platform
