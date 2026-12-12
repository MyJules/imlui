// The texts imlui itself shows, in English: what an app's translations (translations/<language>.lua) may translate next
// to the app's own. In the library the resource tools link too (imlui_glob): imlui_rc --translations knows them.
export module imlui.language.own_texts;

import std;

export namespace imlui::language {

/// A text's menu (a selectable Text), the title bar's buttons, the color picker's field.
inline constexpr std::array<std::string_view, 7> controlTexts{"Copy",  "Select all", "Minimize", "Maximize",
                                                              "Close", "Restore Down", "Hex"};
/// The date and time pickers' words, and the names they write dates with (a calendar::Locale's). "May" is the month's
/// full and its short name.
inline constexpr std::array<std::string_view, 12> monthNames{"January",   "February", "March",    "April",
                                                             "May",       "June",     "July",     "August",
                                                             "September", "October",  "November", "December"};
inline constexpr std::array<std::string_view, 12> shortMonthNames{"Jan", "Feb", "Mar", "Apr", "May", "Jun",
                                                                  "Jul", "Aug", "Sep", "Oct", "Nov", "Dec"};
inline constexpr std::array<std::string_view, 7> weekdayNames{"Sunday",   "Monday", "Tuesday", "Wednesday",
                                                              "Thursday", "Friday", "Saturday"};
inline constexpr std::array<std::string_view, 7> shortWeekdayNames{"Sun", "Mon", "Tue", "Wed", "Thu", "Fri", "Sat"};
inline constexpr std::array<std::string_view, 10> pickerTexts{"OK",          "Cancel",     "Clear", "AM",
                                                              "PM",          "Go to today", "Enter time", "Hour",
                                                              "Minute",      "Second"};

/// All of them, each once.
[[nodiscard]] std::vector<std::string_view> ownTexts();

} // namespace imlui::language

module :private;

namespace imlui::language {

std::vector<std::string_view> ownTexts() {
    std::vector<std::string_view> all;
    const auto add = [&](const auto& texts) {
        for (const std::string_view t : texts)
            if (std::ranges::find(all, t) == all.end()) all.push_back(t);
    };
    add(controlTexts);
    add(pickerTexts);
    add(monthNames);
    add(shortMonthNames);
    add(weekdayNames);
    add(shortWeekdayNames);
    return all;
}

} // namespace imlui::language
