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
/// The file picker a terminal shows (the filedialogs feature's picker.lua), and why a folder or a name doesn't do (its
/// folders.cppm).
inline constexpr std::array<std::string_view, 35> filePickerTexts{
    "Open a file",
    "Open files",
    "Save as",
    "Choose a folder",
    "Open",
    "Save",
    "Choose",
    "Cancel",
    "Name",
    "Home",
    "{key} hidden files",
    "Reading...",
    "An empty folder",
    "No folders in here",
    "No files for \"{filter}\"",
    "Only hidden ones ({key} shows them)",
    "There is nothing at {path}",
    "There is no folder {path}",
    "That is a file",
    "Replace the file?",
    "{name} is already in that folder.",
    "Replace",
    "There is no such folder",
    "You have no access to this folder",
    "This is not a folder",
    "The drive is empty or not ready",
    "The network folder can't be reached",
    "The drive isn't answering",
    "Too many drives aren't answering",
    "Type a name or a path",
    "There is no home folder",
    "This is not a path",
    "This is a device's name",
    "A name can't have a line break or a tab in it",
    "The name is too long"};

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
    add(filePickerTexts);
    add(monthNames);
    add(shortMonthNames);
    add(weekdayNames);
    add(shortWeekdayNames);
    return all;
}

} // namespace imlui::language
