// How the user writes dates and times: the order of a numeric date and the 12 or 24-hour clock
// (imlui.platform.os_services), and the first day of the week: the user's setting on Windows, elsewhere the custom of the
// country in the preferred locale.
module;

#if defined(_WIN32)
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h> // GetLocaleInfoEx
#endif

export module imlui.platform.date_preferences;

import std;

export import imlui.platform.os_services;

export namespace imlui::platform {

/// Reads them now. It may be slow: call it when they may have changed, not every frame.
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
    // Tags: "en-US".
    std::optional<int> day;
    for (const std::string& tag : osLanguages())
        if (const std::size_t dash = tag.rfind('-'); !day && dash != std::string::npos)
            day = firstWeekdayOf(std::string_view{tag}.substr(dash + 1));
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
    DatePreferences p = osDates();
    p.firstWeekday = firstWeekday();
    return p;
}

} // namespace imlui::platform
